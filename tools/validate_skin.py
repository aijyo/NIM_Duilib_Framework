"""Validate a NIM Duilib theme using the control factory in this checkout (Python 3.8+)."""

import argparse
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
import re
import sys
from xml.parsers import expat


REPO = Path(__file__).resolve().parents[1]
DEFAULT_THEME = REPO / "bin/resources/themes/default"
# These controls are registered by the particular sample application / component.
SAMPLE_FACTORIES = {
    "cef/cef.xml": "CefControl",
    "controls/web_gallery.xml": "WebView2",
    "controls/catalog.xml": "CatalogPreviewButton",
    "video_meeting/main.xml": "VideoStageBox",
    "menu/settings_menu.xml": "MenuElement",
    "multi_browser/multi_browser.xml": "CustomTabBox",
    "multi_browser/browser_box.xml": "CefControl",
    "multi_browser/drag_form.xml": "BitmapControl",
}
DEFINITIONS = {"Class", "TextColor", "Font"}
EVENT = {"Event", "BubbledEvent"}
# These built-in types cannot own visual children. Event nodes are metadata.
LEAVES = {"Control", "Label", "Button", "AttentionButton", "Option", "CheckBox", "Progress",
          "CircleProgress", "Slider", "ScrollBar", "SchemaField"}
QUOTED_TAG = re.compile(rb"""<(?:[^'"><]|"[^"]*"|'[^']*')*>""")
ATTR = re.compile(rb"""\s+([^\s=/>]+)\s*=\s*(["'])(.*?)\2""", re.S)
ATTRIBUTE_LIST = re.compile(r'[\w:]+="[^"]*"(?: [\w:]+="[^"]*")* ?')
STYLE_ATTR = re.compile(r'([\w:]+)="([^"]*)"')
IMAGE_FILE = re.compile(r"(?:^|\s)(?:file|res)='([^']*)'")
IMAGE_KEYS = {"bkimage", "normalimage", "hotimage", "pushedimage", "disabledimage"}


def cpp(file):
    # Identifiers and XML tag literals in these legacy C++ files are ASCII.
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", (REPO / file).read_bytes().decode("latin1"), flags=re.S)


def cpp_vocabulary():
    defines = dict(re.findall(r'#define\s+(\w+)\s+\(_T\("([^"]+)"\)\)', cpp("duilib/Core/Define.h")))
    registered = re.findall(r"\bstrControlClass\s*==\s*(DUI_CTR_\w+)", cpp("duilib/Core/WindowBuilder.cpp"))
    handled = re.findall(r"\bmessageType\s*==\s*(EVENTSTR_\w+)", cpp("duilib/Core/Define.cpp"))
    if not registered or not handled:
        raise ValueError("cannot read the control / event vocabulary from the framework source")
    return {defines[k] for k in registered}, {defines[k] for k in handled}


@dataclass
class Node:
    tag: str
    attrs: dict
    line: int
    children: list = field(default_factory=list)


class SkinError(ValueError):
    pass


def parse_skin(path, report):
    """Expat supplies well-formedness, attribute order and physical line numbers."""
    parser = expat.ParserCreate("UTF-8")
    parser.ordered_attributes = True
    stack = []
    root = None
    raw = path.read_bytes()
    try:
        raw.decode("utf-8-sig")
    except UnicodeDecodeError as exc:
        report(path, 1 + raw[:exc.start].count(b"\n"), "error", "encoding", "expected a UTF-8 skin")
        return None

    def unsupported(*_):
        raise SkinError("CMarkup does not support DTD or CDATA sections")

    def start(tag, items):
        nonlocal root
        line = parser.CurrentLineNumber
        attrs = dict(zip(items[::2], items[1::2]))
        if any("-" in key or "." in key for key in [tag, *attrs]):
            report(path, line, "error", "identifier", "CMarkup names cannot contain '-' or '.'")
        if len(attrs) > 64:
            report(path, line, "error", "attribute-limit", "CMarkup reads only the first 64 attributes")
        match = QUOTED_TAG.match(raw, parser.CurrentByteIndex)
        if match:
            token = match.group()
            for attr in ATTR.finditer(token):
                offset = line + token.count(b"\n", 0, attr.start(2))
                if attr[2] == b"'":
                    report(path, offset, "error", "quote", "CMarkup requires double-quoted attributes")
                if b"&#" in attr[3]:
                    report(path, offset, "warning", "character-reference", "CMarkup leaves numeric XML references literal")
        node = Node(tag, attrs, line)
        if stack:
            stack[-1].children.append(node)
        else:
            root = node
        stack.append(node)

    parser.StartElementHandler = start
    parser.EndElementHandler = lambda _: stack.pop()
    parser.StartDoctypeDeclHandler = unsupported
    parser.StartCdataSectionHandler = unsupported
    try:
        if b"\x00" in raw:
            raise SkinError("expected a UTF-8 skin without NUL characters")
        parser.Parse(raw, True)
    except (expat.ExpatError, SkinError) as exc:
        report(path, getattr(exc, "lineno", parser.CurrentLineNumber), "error", "xml", str(exc))
        return None
    return root


def walk(root):
    todo = [root]
    while todo:
        node = todo.pop()
        yield node
        todo.extend(reversed(node.children))


def style_attrs(node, path, report):
    # WindowBuilder appends raw 'value' verbatim and inserts a space before ordinary attributes.
    parts = []
    for key, value in node.attrs.items():
        if key == "value":
            parts.append(value)
        elif key != "name":
            parts.append(f' {"value" if key == "_value" else key}="{value}"')
    attributes = "".join(parts).lstrip()
    if attributes and not ATTRIBUTE_LIST.fullmatch(attributes):
        report(path, node.line, "error", "style-value", 'expected name="value" pairs separated by single spaces')
    return dict(STYLE_ATTR.findall(attributes))


class Validator:
    def __init__(self, theme, window_dir=None, custom_tags=(), language=None, advanced=False):
        self.theme = theme.resolve()
        self.window_dir = window_dir.resolve() if window_dir else None
        self.builtins, self.events = cpp_vocabulary()
        self.controls = self.builtins | set(custom_tags)
        self.advanced = set(re.findall(r'name == L"([^"]+)"', cpp("ui_components/advanced_controls.cpp")))
        self.studio_controls = set(re.findall(r'\btype\s*==\s*L"([^"]+)"', cpp("examples/controls/studio_controls.cpp")))
        if advanced:
            self.controls.update(self.advanced)
        self.resource_tags = self.builtins | self.advanced | {"Window", "WebView2"}
        self.documents = {}
        self.checked = set()
        self.issues = set()
        self.globals = {}
        self.colors = set()
        self.fonts = set()
        self.strings = None
        language = language or (self.theme.parent.parent / "lang/zh_CN/gdstrings.ini")
        if language.is_file():
            self.strings = set()
            for line in language.read_text(encoding="utf-8-sig").splitlines():
                parts = line.split("=")
                if len(parts) == 2 and ";" not in parts[0]:
                    self.strings.add(parts[0].strip())

    def report(self, path, line, level, rule, message):
        self.issues.add((path, max(line, 1), level, rule, message))

    def load(self, path):
        if path not in self.documents:
            try:
                self.documents[path] = parse_skin(path, self.report)
            except OSError as exc:
                self.report(path, 1, "error", "read", str(exc))
                self.documents[path] = None
        return self.documents[path]

    def global_style(self):
        path = self.theme / "global.xml"
        if not path.is_file():
            self.report(path, 1, "warning", "global", "theme has no global.xml; runtime definitions may be needed")
            return
        root = self.load(path)
        if root is None:
            return
        if root.tag != "Global":
            self.report(path, root.line, "error", "global", "expected <Global> in the theme's global.xml")
            return
        for node in root.children:
            name = node.attrs.get("name")
            if node.tag == "Class" and name:
                self.globals[name] = style_attrs(node, path, self.report)
            elif node.tag == "Font" and "id" in node.attrs:
                self.fonts.add(node.attrs["id"])
            elif node.tag == "TextColor" and name:
                self.colors.add(name)
                if not re.fullmatch(r"#[a-fA-F0-9]{8}", node.attrs.get("value", "")):
                    self.report(path, node.line, "warning", "color-value", "expected #AARRGGBB for TextColor")
            elif node.tag in DEFINITIONS:
                self.report(path, node.line, "warning", "definition", f"incomplete {node.tag} definition")

    def layout_target(self, path, node, ref, chain):
        if ref.replace("\\", "/").startswith("//") or "://" in ref:
            self.report(path, node.line, "warning", "external-path", f"external layout path not checked: {ref!r}")
            return None
        target = (self.theme / ref.replace("\\", "/")).resolve()
        if not ref or not target.is_file():
            self.report(path, node.line, "error", "layout-path", f"layout not found: {ref!r} (theme root {self.theme})")
        elif target in chain or target == path:
            self.report(path, node.line, "error", "layout-cycle", f"recursive layout reference to {target}")
        else:
            return target
        return None

    def check_entry(self, path):
        names, pending = set(), []
        folder = self.window_dir or path.parent
        application = self.controls.copy()
        factory = set()
        if self.theme == DEFAULT_THEME.resolve() and self.theme in path.parents:
            relative = path.relative_to(self.theme)
            if relative.parts[0] in {"controls", "stock_chart"}:
                application.update(self.advanced)
            if relative.parts[0] == "controls":
                application.update(self.studio_controls)
            if relative.parts[0] == "flash":
                application.add("FlashPlayer")  # Registered by the standalone lesson player.
            if relative.parts[0] == "virtualbox":
                application.add("VirtualTileBox")  # Registered by that application's Startup.
            if relative.as_posix() in SAMPLE_FACTORIES:
                factory.add(SAMPLE_FACTORIES[relative.as_posix()])
        self.validate(path, folder, (), self.globals.copy(), application, factory, names, pending)
        for event_path, node, owner, subtree in pending:
            self.event(event_path, node, owner, subtree, names)

    def validate(self, path, folder, chain, styles, application, factory, names, pending,
                 include=False, has_window=True):
        path = path.resolve()
        self.checked.add(path)
        root = self.load(path)
        if root is None:
            return
        if root.tag == "Global":
            return
        if root.tag != "Window" and not include:
            self.report(path, root.line, "warning", "root", "expected the usual <Window> wrapper")
        visuals = [n for n in root.children if n.tag not in DEFINITIONS]
        if not include and (len(visuals) != 1 or visuals[0].tag in LEAVES | EVENT | {"Include"}):
            self.report(path, root.line, "error", "root-control", "Window needs one Box-derived visual root")

        for node in root.children:
            if has_window and root.tag == "Window" and node.tag == "Class" and node.attrs.get("name"):
                name = node.attrs["name"]
                if name in self.globals:
                    self.report(path, node.line, "error", "style-collision", f"window redefines global class {name!r}")
                styles[name] = style_attrs(node, path, self.report)

        parents = {id(child): parent for parent in walk(root) for child in parent.children}
        scopes = {id(parent): set() for parent in walk(root) if any(n.tag in EVENT for n in parent.children)}

        def add_names(node, found):
            names.update(found)
            while scopes and node is not None:
                if id(node) in scopes:
                    scopes[id(node)].update(found)
                node = parents.get(id(node))

        tags = application | factory
        for node in walk(root):
            if node is root:
                self.attributes(path, node, node.attrs, folder)
                continue
            if node.tag in DEFINITIONS:
                continue
            if node.tag in EVENT:
                owner = parents[id(node)]
                pending.append((path, node, owner, scopes[id(owner)]))
                continue
            if node.tag == "Include":
                count = re.match(r"\s*[+-]?\d+", node.attrs.get("count", "1"))
                if count and int(count[0]) > 0:
                    target = self.layout_target(path, node, node.attrs.get("source", ""), chain)
                    if target:
                        fragment_names = set()
                        self.validate(target, folder, chain + (path,), styles, application, factory,
                                      fragment_names, pending, include=True, has_window=has_window)
                        add_names(node, fragment_names)
                continue
            if node.tag not in tags:
                self.report(path, node.line, "warning", "unknown-tag", f"{node.tag!r} needs a C++ factory (declare with --custom-tag)")
            if node.tag in LEAVES and any(n.tag not in {"Event"} for n in node.children):
                self.report(path, node.line, "error", "leaf", f"{node.tag} cannot host child controls or BubbledEvent")
            values = {}
            if "class" in node.attrs:
                if next(iter(node.attrs)) != "class":
                    self.report(path, node.line, "error", "class-order", "class must be the first control attribute")
                self.apply_styles(node.attrs["class"], styles, values, node, path)
            values.update(node.attrs)
            if values.get("name"):
                add_names(node, {values["name"]})
            self.attributes(path, node, values, folder)
            if node.tag == "ChildBox" and values.get("xmlfile"):
                target = self.layout_target(path, node, values["xmlfile"], chain)
                if target:  # CreateBoxWithCache constructs the child without a Window or a per-window factory.
                    child_names = set()
                    self.validate(target, folder, chain + (path,), self.globals.copy(), application,
                                  set(), child_names, pending, has_window=False)
                    add_names(node, child_names)

    def apply_styles(self, classes, styles, values, node, path, chain=()):
        for name in classes.split():
            if name not in styles:
                self.report(path, node.line, "warning", "unknown-class", f"class {name!r} not found in XML definitions")
            elif name in chain:
                self.report(path, node.line, "error", "style-cycle", f"recursive style: {' -> '.join(chain + (name,))}")
            else:
                for key, value in styles[name].items():
                    if key == "class":
                        self.apply_styles(value, styles, values, node, path, chain + (name,))
                    else:
                        values[key] = value

    def event(self, path, node, owner, subtree, names):
        expected = ["type", "receiver", "applyattribute"]
        if list(node.attrs)[:3] != expected:
            self.report(path, node.line, "error", "event-order", "expected type, receiver, applyattribute in this order")
        elif any(not node.attrs[key].strip() for key in expected):
            self.report(path, node.line, "error", "event-value", "event type, receiver and attributes must have values")
        elif not ATTRIBUTE_LIST.fullmatch(node.attrs["applyattribute"]):
            self.report(path, node.line, "error", "event-value", 'expected name="value" pairs separated by spaces')
        for message in node.attrs.get("type", "").split():
            if message not in self.events:
                self.report(path, node.line, "error", "event-type", f"unregistered XML event {message!r}")
        for receiver in node.attrs.get("receiver", "").split():
            local = receiver[2:] if receiver.startswith(("./", ".\\")) else receiver
            if local != receiver and owner.tag in LEAVES:
                self.report(path, node.line, "error", "receiver-scope", f"{owner.tag} cannot search a Box subtree")
            elif local != receiver and local not in subtree:
                self.report(path, node.line, "warning", "receiver-scope", f"{receiver!r} not declared under the sending {owner.tag}")
            elif local not in names:
                self.report(path, node.line, "warning", "receiver", f"{receiver!r} not declared in the window or its XML templates")

    def attributes(self, path, node, values, folder):
        if node.tag == "DataGrid" and values.get("editors"):
            columns = values.get("columns", "").rstrip(";").split(";") if values.get("columns") else []
            for entry in values["editors"].rstrip(";").split(";"):
                match = re.fullmatch(r"\s*([0-9]+)\s*:\s*(text|number|combo|action|none|check|hotkey)\s*(?:\(.*\))?\s*", entry)
                index = (match[1].lstrip("0") or "0") if match else ""
                if not index or len(index) > 10 or int(index) > 2147483647 or (columns and int(index) >= len(columns)):
                    self.report(path, node.line, "error", "grid-editor", f"invalid source column or editor in {entry!r}")
        if node.tag == "Label" and "padding" in values:
            self.report(path, node.line, "error", "label-padding", "use textpadding for Label text insets")
        if node.tag == "SchemaField" and not values.get("key"):
            self.report(path, node.line, "error", "field-key", "SchemaField needs a nonempty key")
        for key, value in values.items():
            if not value:
                continue
            if key == "font" and value not in self.fonts:
                self.report(path, node.line, "warning", "font", f"unknown global font ID {value!r}")
            if key in {"textid", "tooltiptextid", "prompttextid"} and self.strings is not None and value not in self.strings:
                self.report(path, node.line, "warning", "string", f"unknown language ID {value!r} ({key})")
            if (key.endswith("color") and node.tag in self.resource_tags and value not in self.colors
                    and not re.fullmatch(r"#[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?", value)):
                self.report(path, node.line, "warning", "color", f"unknown global color ID {value!r} ({key})")
            if (key in IMAGE_KEYS or key.endswith("image") and node.tag in self.resource_tags
                    or node.tag == "CircleProgress" and key == "indicator"):
                match = IMAGE_FILE.search(value)
                image = match[1] if match else value
                if image.replace("\\", "/").startswith("//") or "://" in image:
                    self.report(path, node.line, "warning", "external-path", f"external image path not checked: {image!r}")
                elif image and not (folder / image.replace("\\", "/")).is_file():
                    self.report(path, node.line, "warning", "image-path", f"{key}: {image!r} not found from window directory {folder}")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="*", type=Path, help="skin XML file(s) or directories (recursive)")
    parser.add_argument("--theme", type=Path, default=DEFAULT_THEME, help="theme root containing global.xml")
    parser.add_argument("--window-dir", type=Path, help="host window skin directory for image references")
    parser.add_argument("--advanced", action="store_true", help="host registers nim_comp::CreateAdvancedControl")
    parser.add_argument("--custom-tag", action="append", default=[], help="registered application XML tag (repeatable)")
    parser.add_argument("--lang", type=Path, help="language file for text IDs (defaults to lang/zh_CN/gdstrings.ini if present)")
    parser.add_argument("--strict", action="store_true", help="fail on warnings as well as errors")
    args = parser.parse_args(argv)
    if not args.theme.is_dir():
        parser.error(f"theme directory not found: {args.theme}")
    if args.window_dir and not args.window_dir.is_dir():
        parser.error(f"window directory not found: {args.window_dir}")
    if args.lang and not args.lang.is_file():
        parser.error(f"language file not found: {args.lang}")
    files = set()
    explicit = set()
    for path in args.paths or [args.theme]:
        if path.is_dir():
            files.update(p.resolve() for p in path.rglob("*.xml") if p.is_file())
        else:
            files.add(path.resolve())
            explicit.add(path.resolve())
    if not files:
        parser.error("no XML files found")
    try:
        validator = Validator(args.theme, args.window_dir, args.custom_tag, args.lang, args.advanced)
    except (OSError, KeyError, ValueError) as exc:
        parser.error(str(exc))
    validator.global_style()
    # A directory may contain Include fragments with several leaf roots. Validate those
    # through their hosts, which also supply the local classes, image base and callbacks.
    fragments = set()
    for path in files:
        root = validator.load(path)
        if root:
            for node in walk(root):
                if node.tag == "Include":
                    ref = node.attrs.get("source", "").replace("\\", "/")
                    if ref and not ref.startswith("//") and "://" not in ref:
                        fragments.add((validator.theme / ref).resolve())
    for path in sorted(files - fragments | explicit):
        validator.check_entry(path)
    for path in sorted(files - validator.checked):
        if path not in validator.checked:  # An all-fragment cycle has no initial host.
            validator.check_entry(path)
    counts = Counter(item[2] for item in validator.issues)
    for path, line, level, rule, message in sorted(validator.issues):
        print(f"{path}:{line}: {level} [{rule}] {message}")
    print(f"Checked {len(validator.documents)} XML files, {counts['error']} errors, {counts['warning']} warnings.")
    return int(bool(counts["error"] or args.strict and counts["warning"]))


if __name__ == "__main__":
    sys.exit(main())
