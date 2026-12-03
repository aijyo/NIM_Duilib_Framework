"""Run from the repository root with python -B -m unittest discover -s tests -p test_validate_skin.py."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/validate_skin.py"


class SkinValidationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.theme = Path(self.temp.name) / "themes/default"
        self.theme.mkdir(parents=True)
        self.write("global.xml", '<Global><Class name="ui" width="40"/></Global>')
        self.skin = self.theme / "main/page.xml"

    def write(self, name, contents):
        path = self.theme / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents, encoding="utf-8")
        return path

    def cli(self, *args, default=False):
        command = [sys.executable, str(TOOL)]
        if not default:
            command.extend(["--theme", str(self.theme)])
        return subprocess.run(command + [str(a) for a in args], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, encoding="utf-8",
                              env=dict(os.environ, PYTHONIOENCODING="utf-8"))

    def test_repository_theme(self):
        result = self.cli("--strict", default=True)
        self.assertEqual(result.returncode, 0, result.stdout)
        expected = len(list((ROOT / "bin/resources/themes/default").rglob("*.xml")))
        self.assertIn(f"Checked {expected} XML files, 0 errors, 0 warnings.", result.stdout)

    def test_cpp_factory_and_custom_registration(self):
        self.write("main/page.xml", '<Window><VBox><Text indicator="left"/><CefControl/><Button/>'
                   '<AttentionButton attention="true"/></VBox></Window>')
        result = self.cli(self.skin)
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.count("[unknown-tag]"), 2, result.stdout)
        self.assertEqual(self.cli(self.skin, "--strict").returncode, 1)
        result = self.cli(self.skin, "--custom-tag", "Text", "--custom-tag", "CefControl", "--strict")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.write("main/page.xml", "<Window><VBox><button/></VBox></Window>")
        self.assertIn("'button' needs a C++ factory", self.cli(self.skin).stdout)

    def test_xml_errors_and_line_numbers(self):
        self.write("main/page.xml", "<Window>\n<Box>\n<Button></Box>\n</Window>")
        result = self.cli(self.skin)
        self.assertEqual(result.returncode, 1)
        self.assertIn("page.xml:3: error [xml]", result.stdout)
        self.write("main/page.xml", "<Window><VBox>\n<Button\n text='a'/></VBox></Window>")
        self.assertIn("page.xml:3: error [quote]", self.cli(self.skin).stdout)
        self.skin.write_bytes(b"<Window>\n<Label>\xff</Label></Window>")
        self.assertIn("page.xml:2: error [encoding]", self.cli(self.skin).stdout)
        self.write("main/page.xml", "<!DOCTYPE Window [<!ENTITY ignored 'x'>]><Window><Box/></Window>")
        self.assertIn("error [xml]", self.cli(self.skin).stdout)

    def test_control_tree_and_event_contract(self):
        self.write("main/page.xml", """<Window>
<Box>
<Button name="apply" class="ui"><Label/></Button>
<Button><Event receiver="absent" type="typo" applyattribute="visible=&quot;true&quot;"/></Button>
</Box></Window>""")
        result = self.cli(self.skin)
        for rule in ("class-order", "leaf", "event-order", "event-type", "receiver"):
            self.assertIn(f"[{rule}]", result.stdout)
        self.write("main/page.xml", "<Window><Control/></Window>")
        self.assertIn("error [root-control]", self.cli(self.skin).stdout)
        self.write("main/page.xml", "<Window><Box><AttentionButton><Label/></AttentionButton></Box></Window>")
        self.assertIn("error [leaf]", self.cli(self.skin).stdout)
        self.write("main/page.xml", """<Window><Box><Box name="panel"/>
<Button><Event type="buttonup" receiver="panel" applyattribute="visible=&quot;true&quot;"/></Button>
</Box></Window>""")
        self.assertEqual(self.cli(self.skin, "--strict").returncode, 0)
        self.write("main/page.xml", """<Window><Box><Label name="sibling"/>
<Button><Event type="buttonup" receiver="./sibling" applyattribute="visible=&quot;true&quot;"/></Button>
</Box></Window>""")
        self.assertIn("error [receiver-scope]", self.cli(self.skin).stdout)
        self.write("main/page.xml", """<Window><Box><Label name="sibling"/>
<Box><BubbledEvent type="buttonup" receiver="./sibling" applyattribute="visible=&quot;true&quot;"/></Box>
</Box></Window>""")
        self.assertIn("warning [receiver-scope]", self.cli(self.skin).stdout)

    def test_host_advanced_factory(self):
        self.write("main/page.xml", '<Window><WrapPanel><RichTextBlock><RichTextRun text="ok"/></RichTextBlock>'
                   "<TreeGrid/><LogView/></WrapPanel></Window>")
        self.assertIn("[unknown-tag]", self.cli(self.skin, "--strict").stdout)
        result = self.cli(self.skin, "--advanced", "--strict")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.write("main/page.xml", "<Window><VBox><NotRegistered/></VBox></Window>")
        self.assertIn("[unknown-tag]", self.cli(self.skin, "--advanced", "--strict").stdout)

    def test_grid_templates_and_schema_fields(self):
        self.write("main/page.xml", '<Window><VBox><DataGrid columns="X,40;Y,70" '
                   'editors="0:check;1:hotkey"/><CollectionEditor><SchemaField key="x"/>'
                   '</CollectionEditor></VBox></Window>')
        result = self.cli(self.skin, "--advanced", "--strict")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.write("main/page.xml", '<Window><VBox><DataGrid columns="X,20" editors="1:check;0:wrong"/>'
                   '<SchemaForm><SchemaField/></SchemaForm><Label padding="8,0,0,0"/></VBox></Window>')
        result = self.cli(self.skin, "--advanced", "--strict")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("[field-key]", result.stdout)
        self.assertIn("[label-padding]", result.stdout)
        self.assertEqual(result.stdout.count("[grid-editor]"), 2)

    def test_class_inheritance_and_window_image_dir(self):
        self.write("global.xml", """<Global>
<Class name="icon" bkimage="file='icon.png' corner='1,1,1,1'"/>
<Class name="base" value="width=&quot;40&quot;"/>
</Global>""")
        self.write("main/page.xml", """<Window>
<Class name="button_style" class="icon base"/>
<Box><Button class="button_style"/></Box>
</Window>""")
        folder = self.theme / "host"
        folder.mkdir()
        (folder / "icon.png").touch()
        self.assertIn("warning [image-path]", self.cli(self.skin).stdout)
        result = self.cli(self.skin, "--window-dir", folder, "--strict")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.write("main/page.xml", '<Window><Class name="base"/><Box/></Window>')
        self.assertIn("[style-collision]", self.cli(self.skin).stdout)
        self.write("main/page.xml", '<Window><Class name="loop" class="loop"/><Box class="loop"/></Window>')
        self.assertIn("error [style-cycle]", self.cli(self.skin).stdout)
        self.write("main/page.xml", """<Window><Class name="bad" value="width='40'"/>
<Box class="bad"/></Window>""")
        self.assertIn("error [style-value]", self.cli(self.skin).stdout)

    def test_language_font_and_color_references(self):
        lang = self.write("gdstrings.ini", "; ignore=test\nID=Hello\n")
        self.write("global.xml", '<Global><Font id="body" name="system"/><TextColor name="fg" value="#ff004488"/></Global>')
        xml = '<Window><Box><Label textid="ID" font="body" normaltextcolor="fg" hotcolor="#abcdef" pushedcolor="#00000000"/></Box></Window>'
        self.write("main/page.xml", xml)
        self.assertEqual(self.cli(self.skin, "--lang", lang, "--strict").returncode, 0)
        self.write("main/page.xml", xml.replace("ID", "missing").replace('"body"', '"absent"').replace('"fg"', '"unknown"'))
        result = self.cli(self.skin, "--lang", lang)
        for rule in ("string", "font", "color"):
            self.assertIn(f"warning [{rule}]", result.stdout)

    def test_advanced_control_color_references(self):
        self.write("global.xml", '<Global><TextColor name="header" value="#ff112233"/></Global>')
        xml = '<Window><Box><DataGrid headercolor="header" gridlinecolor="#00000000"/></Box></Window>'
        self.write("main/page.xml", xml)
        result = self.cli(self.skin, "--custom-tag", "DataGrid", "--strict")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.write("main/page.xml", xml.replace('="header"', '="typo"').replace("#00000000", "#12zz34"))
        result = self.cli(self.skin, "--custom-tag", "DataGrid", "--strict")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.count("[color]"), 2, result.stdout)

    def test_included_skin_uses_host_images(self):
        self.write("main/page.xml", '<Window><Box><Include source="parts/row.xml"/></Box></Window>')
        self.write("parts/row.xml", '<Window><Box><Control bkimage="row.png"/></Box></Window>')
        (self.skin.parent / "row.png").touch()
        result = self.cli(self.skin, "--strict")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("Checked 3 XML files", result.stdout)
        self.write("parts/row.xml", '<Window><Box><ChildBox xmlfile="main/page.xml"/></Box></Window>')
        self.assertIn("error [layout-cycle]", self.cli(self.skin).stdout)
        self.write("parts/row.xml", '<Window><Box><Include source="missing.xml"/></Box></Window>')
        self.assertIn("error [layout-path]", self.cli(self.skin).stdout)
        self.write("main/page.xml", """<Window><Box><Include source="parts/row.xml"/>
<Include count="0" source="absent.xml"/><Button class="from_fragment">
<Event type="buttonup" receiver="included" applyattribute="visible=&quot;true&quot;"/>
</Button></Box></Window>""")
        self.write("parts/row.xml", """<Window><Class name="from_fragment" width="20"/>
<Label name="included"/><Button bkimage="row.png"/></Window>""")
        result = self.cli("--strict")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.write("main/page.xml", """<Window><Class name="host" width="12"/>
<Class name="row" xmlfile="parts/row.xml"/><Box><ChildBox class="row"/></Box></Window>""")
        self.write("parts/row.xml", '<Window><Box class="host"/></Window>')
        self.assertIn("warning [unknown-class]", self.cli(self.skin).stdout)


if __name__ == "__main__":
    unittest.main()
