#include "duilib/UIlib.h"
#include "ui_components/presets/path_picker.h"
#include "ui_components/presets/validation_field.h"
#include <commdlg.h>
#include <dlgs.h>
#include <shlobj.h>
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "Preset inputs: %s\n", what); std::exit(1); }
}

class FormWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimPresetInputRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="430,310" shadowattached="false">
            <Class name="test_browse" width="83"/>
            <Class name="test_help" height="23"/>
            <VBox name="form">
              <ValidationField name="field" label="Project" help="A short name" helpclass="test_help" required="true" requiredmessage="Missing project">
                <RichEdit name="editor" multiline="false" wanttab="false"/>
              </ValidationField>
              <ValidationField name="pathfield" label="File" required="true" requiredmessage="Missing file">
                <PathPicker name="picker" path="initial.xml" mode="open" filter="XML|*.xml|All|*.*" buttonclass="test_browse"/>
              </ValidationField>
              <ValidationField name="hidden" required="true" visible="false"><RichEdit/></ValidationField>
            </VBox></Window>)";
    }
};

// Opt in on a private desktop with NIM_TEST_PICKER_DIALOGS=1. All actions target
// only the native modal owned by this specific test window. No desktop input.
struct NativeAction {
    HWND owner;
    bool accept, folder, close_owner;
    std::wstring selection;
    DWORD start;
    int ticks;
    bool saw_dialog;
};
NativeAction* active = nullptr;

BOOL CALLBACK FindFileNameEdit(HWND child, LPARAM result) {
    wchar_t type[16] = {};
    ::GetClassNameW(child, type, 16);
    if (wcscmp(type, L"Edit") == 0 &&
        (::GetDlgCtrlID(child) == cmb13 || ::GetDlgCtrlID(child) == edt1)) {
        *reinterpret_cast<HWND*>(result) = child;
        return FALSE;
    }
    return TRUE;
}

void CALLBACK DriveDialog(HWND, UINT, UINT_PTR, DWORD) {
    if (!active) return;
    auto& a = *active;
    if (::GetTickCount() - a.start > 12000) Require(false, "native dialog timed out");
    HWND dialog = ::GetLastActivePopup(a.owner);
    wchar_t type[64] = {};
    if (!dialog || ::GetWindow(dialog, GW_OWNER) != a.owner ||
        !::GetClassNameW(dialog, type, 64) || wcscmp(type, L"#32770") != 0 || !::IsWindowVisible(dialog)) return;
    a.saw_dialog = true;
    if (++a.ticks == 1) {
        if (a.close_owner) { ::PostMessageW(a.owner, WM_CLOSE, 0, 0); return; }
        if (a.accept && !a.selection.empty()) {
            if (a.folder)
                ::SendMessageW(dialog, BFFM_SETSELECTIONW, TRUE, reinterpret_cast<LPARAM>(a.selection.c_str()));
            else {
                // Explorer common dialogs use cmb13 for the file-name combo on modern Windows.
                HWND edit = nullptr;
                ::EnumChildWindows(dialog, FindFileNameEdit, reinterpret_cast<LPARAM>(&edit));
                if (edit) ::SetWindowTextW(edit, a.selection.c_str());
                else ::SendMessageW(dialog, CDM_SETCONTROLTEXT, edt1, reinterpret_cast<LPARAM>(a.selection.c_str()));
            }
        }
    }
    if (a.ticks >= 3 && ::IsWindowEnabled(::GetDlgItem(dialog, a.accept ? IDOK : IDCANCEL)))
        ::PostMessageW(dialog, WM_COMMAND, a.accept ? IDOK : IDCANCEL, 0);
}

bool Browse(ui::PathPicker& picker, bool accept, bool folder = false, const std::wstring& selection = L"",
            bool close_owner = false) {
    NativeAction a = {picker.GetWindow()->GetHWND(), accept, folder, close_owner, selection, ::GetTickCount(), 0, false};
    active = &a;
    const UINT_PTR timer = ::SetTimer(nullptr, 0, 100, DriveDialog);
    Require(timer != 0, "set dialog timer");
    const bool accepted = picker.Browse();
    ::KillTimer(nullptr, timer);
    active = nullptr;
    Require(a.saw_dialog, "dialog has the correct owner");
    return accepted;
}

void CheckDialogs(ui::PathPicker& picker, int& changes) {
    const auto project = ui::GlobalManager::GetCurrentPath();
    const auto existing = project + L"\\bin\\resources\\themes\\default\\controls\\controls.xml";
    const auto folder = project + L"\\bin";
    picker.SetAttribute(L"mode", L"open");
    picker.SetPath(existing, false);
    const int before = changes;
    Require(!Browse(picker, false) && picker.GetPath() == existing && picker.GetEditor()->GetToolTipText() == existing &&
            changes == before, "cancel open retains full path tooltip");
    Require(Browse(picker, true) && picker.GetPath() == existing && changes == before, "accept current file once");
    const auto other = project + L"\\bin\\resources\\themes\\default\\controls\\advanced.xml";
    Require(Browse(picker, true, false, other) && picker.GetPath() == other && changes == before + 1,
            "accept another file once");
    picker.SetAttribute(L"mode", L"folder");
    picker.SetPath(project, false);
    Require(!Browse(picker, false, true) && picker.GetPath() == project && changes == before + 1, "cancel folder");
    Require(Browse(picker, true, true, folder) && picker.GetPath() == folder && changes == before + 2,
            "accept another folder once");
    picker.SetAttribute(L"mode", L"save");
    picker.SetAttribute(L"defaultext", L"xml");
    const auto filename = project + L"\\tmp\\preset-dialog-" + std::to_wstring(::GetCurrentProcessId());
    picker.SetPath(filename, false);
    Require(!Browse(picker, false) && picker.GetPath() == filename && changes == before + 2, "cancel save");
    Require(Browse(picker, true) && picker.GetPath() == filename + L".xml" && changes == before + 3,
            "save dialog appends the selected extension");
}

std::vector<COLORREF> PickerPixels(ui::PathPicker& picker, const ui::UiRect& sample) {
    const auto pos = picker.GetPos();
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(pos.right + 1, pos.bottom + 1);
    render->DrawColor(pos, 0xffffffff);
    picker.AlphaPaint(render.get(), pos);
    std::vector<COLORREF> pixels;
    for (int y = sample.top; y < sample.bottom; ++y)
        for (int x = sample.left; x < sample.right; ++x) pixels.push_back(::GetPixel(render->GetDC(), x, y));
    return pixels;
}

void CheckPathPresentation(ui::PathPicker& picker, ui::Control& other) {
    auto* editor = picker.GetEditor();
    auto* button = dynamic_cast<ui::Button*>(picker.GetItemAt(1));
    Require(button && !button->GetToolTipText().empty(), "accessible browse button tooltip");
    const auto original = picker.GetPath();
    const auto prefix = std::wstring(L"C:\\workspace\\") + std::wstring(100, L'W');
    const auto selected = prefix + L"\\part-a\\publication.pdf";
    picker.SetPath(selected, false);
    other.SetFocus();
    const auto text = editor->GetPaddingPos();
    const auto preview = PickerPixels(picker, text);
    picker.SetPath(prefix + L"\\part-b\\publication.pdf", false);
    Require(preview == PickerPixels(picker, text), "blurred long path omits its middle");
    picker.SetPath(prefix + L"\\part-b\\publication.txt", false);
    Require(preview != PickerPixels(picker, text), "blurred long path retains the file name");
    const auto original_bounds = picker.GetPos();
    auto measure = ui::GlobalManager::CreateRenderContext();
    measure->Resize(400, 80);
    const std::wstring leaf = L"publication-review-notes.pdf";
    // At these exact widths there is room for the file name (optionally with
    // an ellipsis), but not for the preceding separator. Compare real pixels.
    const std::wstring fitting[] = {L"\u2026" + leaf, leaf};
    for (const auto& expected : fitting) {
        const int width = measure->MeasureText(expected, editor->GetFont(), DT_SINGLELINE).GetWidth();
        auto bounds = original_bounds;
        bounds.right += width - text.GetWidth();
        picker.SetPos(bounds);
        const auto narrow = editor->GetPaddingPos();
        Require(narrow.GetWidth() == width, "narrow editor test layout");
        picker.SetPath(prefix + L"\\" + leaf, false);
        const auto shortened = PickerPixels(picker, narrow);
        picker.SetPath(expected, false);
        Require(shortened == PickerPixels(picker, narrow), "keep the entire fitting leaf before truncating its stem");
    }
    picker.SetPos(original_bounds);
    picker.SetPath(selected, false);
    Require(editor->GetText() == selected && editor->GetToolTipText() == selected, "preview retains full value and tooltip");

    picker.SetAttribute(L"focusbordercolor", L"#b63467");
    const auto pos = picker.GetPos();
    const int cx = (pos.left + pos.right) / 2;
    const ui::UiRect edge(cx - 2, pos.top, cx + 2, pos.top + 2);
    const auto neutral = PickerPixels(picker, edge);
    editor->SetFocus();
    editor->SetSel(3, 12);
    const auto focused = PickerPixels(picker, edge);
    Require(focused != neutral, "editor focus changes the existing outer border");
    button->SetFocus();
    Require(PickerPixels(picker, edge) == focused, "browse focus keeps the outer border");
    other.SetFocus();
    Require(PickerPixels(picker, edge) == neutral, "leaving the picker restores the border");
    editor->SetFocus();
    long start = -1, end = -1;
    editor->GetSel(start, end);
    Require(start == 3 && end == 12 && editor->GetText() == selected, "focus switches preserve rich edit selection");
    other.SetFocus();

    picker.SetAttribute(L"browsebuttontext", L"");
    const auto b = button->GetPos();
    const auto icon = PickerPixels(picker, b);
    picker.SetAttribute(L"showbrowseicon", L"false");
    Require(icon != PickerPixels(picker, b), "icon-only browse draws the folder glyph");
    picker.SetAttribute(L"browsebuttontext", L"Browse");
    Require(icon != PickerPixels(picker, b), "text-only browse remains available");
    picker.SetAttribute(L"showbrowseicon", L"true");
    picker.SetPath(original, false);
}
}

void RunPresetInputTests() {
    auto* win = new FormWindow;
    const HWND hwnd = win->Create(nullptr, L"Preset input tests", WS_POPUP, WS_EX_TOOLWINDOW, false);
    Require(hwnd != nullptr, "create form");
    auto* form = dynamic_cast<ui::Box*>(win->FindControl(L"form"));
    auto* field = dynamic_cast<ui::ValidationField*>(win->FindControl(L"field"));
    auto* location = dynamic_cast<ui::ValidationField*>(win->FindControl(L"pathfield"));
    auto* picker = dynamic_cast<ui::PathPicker*>(win->FindControl(L"picker"));
    Require(form && field && location && picker && field->GetEditor() == win->FindControl(L"editor") &&
            location->GetEditor() == picker->GetEditor(), "XML children and types");
    win->GetRoot()->SetPos(ui::UiRect(0, 0, 430, 310));
    auto* help = field->GetItemAt(2);
    auto* error = field->GetItemAt(3);
    Require(help->IsVisible() && !error->IsVisible() && help->GetFixedHeight() == 23 &&
            picker->GetItemAt(1)->GetFixedWidth() == 83 && field->GetEditor()->GetPos().GetHeight() > 0,
            "local part classes, editor layout, and initial help");
    CheckPathPresentation(*picker, *field->GetEditor());
    field->GetEditor()->SetText(L"  ");
    field->FocusEditor();
    picker->GetEditor()->SetFocus();
    Require(field->GetError() == L"Missing project" && error->IsVisible() && !help->IsVisible(), "blur required error");
    field->ClearError();
    Require(field->GetError().empty() && help->IsVisible() && !error->IsVisible(), "reset restores help");
    field->SetValidator([](const std::wstring& value) { return value == L"taken" ? L"Already exists" : L""; });
    int changes = 0;
    picker->AttachPathChange([&changes,picker](ui::EventArgs* e) { Require(e->pSender == picker, "path event sender"); ++changes; return true; });
    Require(picker->GetPath() == L"initial.xml" && picker->GetEditor()->GetText() == picker->GetPath(), "initial path");
    picker->SetPath(L"", false);
    field->GetEditor()->SetText(L"taken");
    Require(!ui::ValidationField::ValidateAll(form) && win->GetFocus() == field->GetEditor() &&
            field->GetError() == L"Already exists" && location->GetError() == L"Missing file", "all errors and first focus");
    field->GetEditor()->SetText(L"new");
    Require(field->GetError().empty() && !ui::ValidationField::ValidateAll(form) && win->GetFocus() == picker->GetEditor(),
            "correction and next invalid editor");
    picker->SetPath(L"one.xml"); picker->SetPath(L"one.xml");
    Require(changes == 1 && picker->GetEditor()->GetText() == L"one.xml", "same path is idempotent");
    picker->GetEditor()->SetSelAll();
    win->SendMessage(WM_CHAR, L'x');
    Require(changes == 2 && picker->GetPath() == L"x" && picker->GetEditor()->GetToolTipText() == L"x" &&
            ui::ValidationField::ValidateAll(form),
            "manual input and skipping hidden field");
    picker->SetPath(L"", false);
    picker->GetEditor()->SetEnabled(false);
    Require(ui::ValidationField::ValidateAll(form), "skip disabled editor on submission");
    picker->GetEditor()->SetEnabled(true);
    if (::GetEnvironmentVariableW(L"NIM_TEST_PICKER_DIALOGS", nullptr, 0)) {
        CheckDialogs(*picker, changes);
        picker->SetAttribute(L"mode", L"open");
        Require(!Browse(*picker, false, false, L"", true) && !::IsWindow(hwnd), "close owner during native modal loop");
    } else ::DestroyWindow(hwnd);
    std::puts("PASS: validation focus and first error, editable path changes and skin parts");
}
