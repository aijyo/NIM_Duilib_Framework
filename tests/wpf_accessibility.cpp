#include "ui_components/accessibility/accessible_window.h"
#include "ui_components/data_grid/data_grid.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "WPF accessibility: %s\n", message); std::exit(1); }
}

class AccessibleTestWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimAccessibleWindowTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"xml(<Window size="320,180" shadowattached="false"><VBox>
         <HBox height="40"><Button name="close" width="48" height="40"/><Button name="secondary" width="48" height="40"/>
         <RichEdit name="entry" width="100" height="40"/></HBox>
         <DataGrid name="grid" columns="Theme,185" editors="0:combo(One|Two)"
                   headercolor="workspace_panel" editorbkcolor="workspace_panel" dropbkcolor="workspace_panel"/>
         </VBox></Window>)xml";
    }
};

void ExpectName(IAccessible* root, VARIANT id, const wchar_t* expected)
{
    BSTR out = nullptr;
    Check(root->get_accName(id, &out) == S_OK && out && std::wstring(out) == expected, "localized MSAA name");
    SysFreeString(out);
}

void CheckTheme(AccessibleTestWindow& window, DWORD restored)
{
    const std::wstring resources = ui::GlobalManager::GetResourcePath();
    auto* grid = static_cast<ui::DataGrid*>(window.FindControl(L"grid"));
    grid->SetRows({{L"Two"}});
    Check(grid->BeginEdit(0, 0), "open grid combo");
    HWND popup = nullptr;
    while ((popup = ::FindWindowExW(nullptr, popup, L"ListBox", nullptr)) && ::GetWindow(popup, GW_OWNER) != window.GetHWND()) {}
    Check(popup != nullptr, "native popup mounted");
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(320, 180);
    auto paint = [&](DWORD expected) {
        COLORREF rgb = RGB((expected >> 16) & 255, (expected >> 8) & 255, expected & 255);
        grid->PaintText(render.get());
        const auto header = grid->GetVisibleCellRect(-1, 0);
        Check(::GetPixel(render->GetDC(), header.right - 6, header.top + 5) == rgb, "grid paints active palette");
        const auto editor = grid->GetActiveEditor()->GetPos();
        grid->PaintChild(render.get(), grid->GetPos());
        Check(::GetPixel(render->GetDC(), editor.left + 14, editor.top + 4) == rgb, "inline editor paints same palette");
        DRAWITEMSTRUCT draw = {};
        draw.CtlType = ODT_LISTBOX;
        draw.itemID = 0;
        draw.hwndItem = popup;
        draw.hDC = render->GetDC();
        draw.rcItem = {0, 0, 160, 28};
        ::SendMessage(window.GetHWND(), WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&draw));
        Check(::GetPixel(draw.hDC, 155, 8) == rgb, "open native popup paints same palette");
    };
    paint(0xff114477);
    ui::GlobalManager::ReloadSkin(resources);
    paint(restored);
    Check(grid->IsEditing() && grid->GetEditorText() == L"Two" && ::IsWindow(popup), "skin reload preserves active selection");
    grid->CancelEdit();
}
}

void RunWpfAccessibilityTests()
{
    const DWORD restored = ui::GlobalManager::GetTextColor(L"workspace_panel");
    ui::GlobalManager::AddTextColor(L"workspace_panel", L"#ff114477");
    auto* window = new AccessibleTestWindow;
    HWND hwnd = window->Create(nullptr, L"Commands", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create shared HWND");
    window->ShowWindow(true, false);
    ::UpdateWindow(hwnd);
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 320, 180));
    auto* close = static_cast<ui::Button*>(window->FindControl(L"close"));
    auto* secondary = static_cast<ui::Button*>(window->FindControl(L"secondary"));
    ui::AccessibleWindow mapping(*window);
    Check(mapping.Add(*close, L"Close command", ROLE_SYSTEM_PUSHBUTTON, L"Press") &&
          mapping.Add(*secondary, L"More", ROLE_SYSTEM_PUSHBUTTON, L"Press") &&
          !mapping.Add(*close, L"Duplicate", ROLE_SYSTEM_PUSHBUTTON), "register unique commands");
    IAccessible* root = nullptr;
    Check(AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, IID_IAccessible, reinterpret_cast<void**>(&root)) == S_OK && root,
          "system client obtains provider via WM_GETOBJECT");
    VARIANT children[2] = {};
    long count = 0;
    Check(AccessibleChildren(root, 0, 2, children, &count) == S_OK && count == 2 &&
          children[0].vt == VT_I4 && children[1].vt == VT_I4, "enumerate native accessible children");
    ExpectName(root, children[0], L"Close command");
    BSTR buttonValue = nullptr;
    Check(root->get_accValue(children[0], &buttonValue) == S_FALSE && !buttonValue, "non-text commands have no value");
    VARIANT role, state;
    Check(root->get_accRole(children[0], &role) == S_OK && role.lVal == ROLE_SYSTEM_PUSHBUTTON, "command role");
    long x, y, w, h;
    VARIANT hit;
    Check(root->accLocation(&x, &y, &w, &h, children[0]) == S_OK && w && h &&
          root->accHitTest(x + w / 2, y + h / 2, &hit) == S_OK && hit.lVal == children[0].lVal,
          "screen bounds round trip through hit testing");
    int presses = 0;
    close->AttachClick([&](ui::EventArgs*) { ++presses; return true; });
    Check(root->accSelect(SELFLAG_TAKEFOCUS, children[0]) == S_OK &&
          root->get_accFocus(&hit) == S_OK && hit.lVal == children[0].lVal, "accessibility focus");
    Check(root->accDoDefaultAction(children[0]) == S_OK && presses == 1, "invoke registered Duilib command");
    close->SetEnabled(false);
    Check(root->get_accState(children[0], &state) == S_OK && (state.lVal & STATE_SYSTEM_UNAVAILABLE) &&
          root->accDoDefaultAction(children[0]) == S_FALSE && presses == 1, "disabled command rejects action");
    Check(mapping.Remove(*close) && root->get_accChildCount(&count) == S_OK && count == 1 &&
          root->accDoDefaultAction(children[0]) == E_INVALIDARG, "removed identifier cannot invoke its neighbor");
    ExpectName(root, children[1], L"More");
    static_cast<ui::Box*>(secondary->GetParent())->Remove(secondary);
    Check(root->get_accChildCount(&count) == S_OK && count == 0, "deleted controls disappear from live provider");
    BSTR value = nullptr;
    auto* edit = static_cast<ui::RichEdit*>(window->FindControl(L"entry"));
    Check(edit && mapping.Add(*edit, L"Profile", ROLE_SYSTEM_TEXT), "register ordinary text input");
    VARIANT self = {}, field = {};
    self.vt = VT_I4; self.lVal = CHILDID_SELF;
    Check(root->accNavigate(NAVDIR_FIRSTCHILD, self, &field) == S_OK, "locate text input");
    edit->SetText(L"Caption");
    Check(root->get_accValue(field, &value) == S_OK && value && std::wstring(value) == L"Caption",
          "read current plain text");
    SysFreeString(value);
    edit->SetText(L"");
    Check(root->get_accValue(field, &value) == S_OK && value && !SysStringLen(value), "empty text is a valid value");
    SysFreeString(value);
    edit->SetPassword(true);
    edit->SetText(L"test fixture");
    Check(root->get_accState(field, &state) == S_OK && (state.lVal & STATE_SYSTEM_PROTECTED) &&
          root->get_accValue(field, &value) == E_ACCESSDENIED && !value, "password state denies value access");
    edit->SetPassword(false);
    edit->SetReadOnly(true);
    Check(root->get_accState(field, &state) == S_OK && (state.lVal & STATE_SYSTEM_READONLY) &&
          !(state.lVal & STATE_SYSTEM_PROTECTED), "state tracks changes to native edit semantics");
    CheckTheme(*window, restored);
    ::DestroyWindow(hwnd);
    Check(FAILED(root->get_accChildCount(&count)), "COM reference outlives native window safely");
    root->Release();
}
