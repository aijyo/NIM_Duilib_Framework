#include "duilib/UIlib.h"
#include "ui_components/advanced_controls.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "Interactive controls: %s\n", message);
        std::exit(1);
    }
}

void ClickAt(ui::Window* window, int x, int y, bool dbl = false)
{
    HWND hwnd = window->GetHWND();
    LPARAM pt = MAKELPARAM(x, y);
    if (dbl) {
        ::SendMessage(hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, pt);
        ::SendMessage(hwnd, WM_LBUTTONUP, 0, pt);
    } else {
        ::SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pt);
        ::SendMessage(hwnd, WM_LBUTTONUP, 0, pt);
    }
}

class InteractiveTestWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimInteractiveControlsTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return L"<Window size=\"520,460\" shadowattached=\"false\">"
               L"<Class name=\"t_node\" height=\"28\" font=\"system_12\" normaltextcolor=\"workspace_ink\"/>"
               L"<Class name=\"s_edit\" font=\"system_12\" normaltextcolor=\"workspace_ink\"/>"
               L"<Class name=\"s_btn\" normaltextcolor=\"workspace_accent\" hotcolor=\"workspace_tint\"/>"
               L"<Class name=\"spin_init\" _value=\"1.25\"/>"
               L"<VBox>"
               L"<TreeView name=\"tree\" height=\"160\" checkable=\"true\" cascadecheck=\"true\" indent=\"16\" "
               L"  checkboxsize=\"16\" checkboxcheckedcolor=\"workspace_accent\" "
               L"  checkboxindeterminatecolor=\"workspace_forest\" nodeclass=\"t_node\">"
               L"  <TreeNode name=\"p1\" text=\"Group1\">"
               L"    <TreeNode name=\"c1\" text=\"Leaf1\" height=\"31\" checked=\"true\"/>"
               L"    <TreeNode name=\"c2\" text=\"Leaf2\"/>"
               L"  </TreeNode>"
               L"  <TreeNode name=\"p2\" text=\"Group2\">"
               L"    <TreeNode name=\"c3\" text=\"Leaf3\" checked=\"true\"/>"
               L"    <TreeNode name=\"c4\" text=\"Leaf4\" checked=\"true\"/>"
               L"  </TreeNode>"
               L"</TreeView>"
               L"<HBox height=\"40\" childmargin=\"8\">"
               L"  <SpinBox class=\"spin_init\" name=\"spin_dec\" width=\"160\" min=\"0.50\" max=\"2.00\" step=\"0.25\" decimals=\"2\" "
               L"    suffix=\"x\" editclass=\"s_edit\" buttonclass=\"s_btn\" focusbordercolor=\"workspace_accent\"/>"
               L"  <SpinBox name=\"spin_wrap\" width=\"160\" min=\"-10\" max=\"10\" step=\"5\" value=\"10\" "
               L"    wrap=\"true\" buttonlayout=\"sides\" prefix=\"#\" suffix=\"px\"/>"
               L"</HBox>"
               L"<DataGrid name=\"grid\" height=\"220\" columns=\"ID,60;Name,140;Qty,70;State,100;Op,80\" "
               L"  rowheight=\"32\" headerheight=\"28\" editable=\"true\" "
               L"  editors=\"1:text;2:number;3:combo(Open|Busy|Done);4:action(Reset)\" "
               L"  editorbordercolor=\"workspace_accent\" editorerrorbordercolor=\"preset_error_ink\"/>"
               L"</VBox></Window>";
    }
};

void CheckTreeView(InteractiveTestWindow* window)
{
    auto* tree = dynamic_cast<ui::TreeView*>(window->FindControl(L"tree"));
    auto* p1 = dynamic_cast<ui::TreeNode*>(window->FindControl(L"p1"));
    auto* c1 = dynamic_cast<ui::TreeNode*>(window->FindControl(L"c1"));
    auto* c2 = dynamic_cast<ui::TreeNode*>(window->FindControl(L"c2"));
    auto* p2 = dynamic_cast<ui::TreeNode*>(window->FindControl(L"p2"));
    auto* c3 = dynamic_cast<ui::TreeNode*>(window->FindControl(L"c3"));
    auto* c4 = dynamic_cast<ui::TreeNode*>(window->FindControl(L"c4"));
    Require(tree && p1 && c1 && c2 && p2 && c3 && c4, "create nested XML TreeView and TreeNodes");
    int explicitHeight = 31, inheritedHeight = 28;
    Require(c1->GetFixedHeight() == ui::DpiManager::GetInstance()->ScaleInt(explicitHeight) &&
            c2->GetFixedHeight() == ui::DpiManager::GetInstance()->ScaleInt(inheritedHeight),
            "explicit XML height overrides the inherited node class at any depth");
    Require(p1->GetChildNodeCount() == 2 && p2->GetChildNodeCount() == 2, "XML nesting builds tree hierarchy");
    Require(p1->GetCheckState() == ui::TreeCheckState::Indeterminate, "partial checked leaves make parent indeterminate");
    Require(p2->GetCheckState() == ui::TreeCheckState::Checked, "all checked leaves make parent checked");
    Require(tree->GetCheckedNodes(true).size() == 3, "count checked leaves");

    window->GetRoot()->SetPos(ui::UiRect(0, 0, 520, 460));

    // Render and verify checkbox pixels reflect indeterminate vs checked vs unchecked
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(520, 460);
    render->DrawColor(tree->GetPos(), 0xffffffff);
    tree->AlphaPaint(render.get(), tree->GetPos());
    ui::UiRect p1cb = p1->GetCheckBoxRect();
    ui::UiRect c2cb = c2->GetCheckBoxRect();
    Require(!p1cb.IsRectEmpty() && !c2cb.IsRectEmpty(), "checkbox rects are laid out");
    COLORREF indetFill = ::GetPixel(render->GetDC(), p1cb.left + 2, p1cb.top + 2);
    COLORREF uncheckedFill = ::GetPixel(render->GetDC(), c2cb.left + c2cb.GetWidth() / 2, c2cb.top + c2cb.GetHeight() / 2);
    Require(indetFill != uncheckedFill, "indeterminate and unchecked checkboxes paint distinctly");

    // Clicking expand icon collapses Group1 WITHOUT toggling check state
    int checkEvents = 0;
    tree->AttachCheckChange([&checkEvents](ui::EventArgs*) { ++checkEvents; return true; });
    ui::UiRect p1ex = p1->GetExpandRect();
    ClickAt(window, p1ex.left + p1ex.GetWidth() / 2, p1ex.top + p1ex.GetHeight() / 2);
    Require(!p1->IsExpand() && !c1->IsVisible() && p1->GetCheckState() == ui::TreeCheckState::Indeterminate && checkEvents == 0,
            "clicking expand icon toggles expand without changing check state");
    ClickAt(window, p1ex.left + p1ex.GetWidth() / 2, p1ex.top + p1ex.GetHeight() / 2);
    Require(p1->IsExpand() && c1->IsVisible(), "clicking expand icon again expands children");

    // Clicking Leaf2 checkbox checks Leaf2 -> Group1 transitions from Indeterminate to Checked
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 520, 460));
    c2cb = c2->GetCheckBoxRect();
    ClickAt(window, c2cb.left + c2cb.GetWidth() / 2, c2cb.top + c2cb.GetHeight() / 2);
    Require(c2->IsChecked() && p1->IsChecked() && checkEvents == 1,
            "checking remaining leaf promotes indeterminate parent to checked");

    // Clicking Group1 checkbox unchecks Group1 and cascades down to Leaf1 and Leaf2
    p1cb = p1->GetCheckBoxRect();
    ClickAt(window, p1cb.left + p1cb.GetWidth() / 2, p1cb.top + p1cb.GetHeight() / 2);
    Require(!p1->IsChecked() && !p1->IsIndeterminate() && !c1->IsChecked() && !c2->IsChecked() && checkEvents == 2,
            "unchecking parent cascades to all descendants");

    // Keyboard Space on selected leaf toggles check and updates parent to indeterminate
    tree->SelectItem(c1->GetIndex(), false, false);
    tree->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_SPACE, 0);
    Require(c1->IsChecked() && p1->IsIndeterminate() && checkEvents == 3,
            "Space key toggles selected node check and updates ancestor indeterminate");

    // Clicking an indeterminate parent checks it and all its children
    ClickAt(window, p1cb.left + p1cb.GetWidth() / 2, p1cb.top + p1cb.GetHeight() / 2);
    Require(p1->IsChecked() && c1->IsChecked() && c2->IsChecked(),
            "clicking indeterminate parent checks entire subtree");

    // SetAllChecked(false) clears all
    tree->SetAllChecked(false);
    Require(tree->GetCheckedNodes(false).empty() && !p1->IsChecked() && !p2->IsChecked(),
            "SetAllChecked(false) unchecks all nodes");
}

void CheckInsertedTreeNodes(InteractiveTestWindow* window)
{
    auto tree = static_cast<ui::TreeView*>(window->FindControl(L"tree"));
    ui::WindowBuilder builder;
    const auto fragment = LR"(<Window><TreeNode height="43"><TreeNode/></TreeNode></Window>)";
    auto branch = dynamic_cast<ui::TreeNode*>(builder.Create(fragment, {}, window, tree));
    Require(branch && branch->GetTreeView() == tree, "append XML nodes to an existing tree");
    // Reuse the parsed fragment under an attached node. Its tree provides the local class scope.
    auto nested = dynamic_cast<ui::TreeNode*>(builder.Create(ui::CreateControlCallback(), nullptr, branch));
    Require(nested && nested->GetParentNode() == branch, "append cached XML to an existing branch");
    int explicitHeight = 43, inheritedHeight = 28;
    ui::DpiManager::GetInstance()->ScaleInt(explicitHeight);
    ui::DpiManager::GetInstance()->ScaleInt(inheritedHeight);
    for (auto node : {branch, nested}) {
        Require(node->GetFixedHeight() == explicitHeight && node->GetChildNode(0) &&
                node->GetChildNode(0)->GetFixedHeight() == inheritedHeight,
                "host nodeclass supplies defaults before fragment instance attributes");
    }
}

void CheckSpinBox(InteractiveTestWindow* window)
{
    auto* dec = dynamic_cast<ui::SpinBox*>(window->FindControl(L"spin_dec"));
    auto* wrap = dynamic_cast<ui::SpinBox*>(window->FindControl(L"spin_wrap"));
    Require(dec && wrap, "create SpinBox controls from XML");
    Require(std::fabs(dec->GetValue() - 1.25) < 1e-6 && dec->GetEditor()->GetText() == L"1.25",
            "initial decimal SpinBox value and formatting");
    Require(wrap->GetIntValue() == 10 && wrap->GetButtonLayout() == ui::SpinBox::ButtonLayout::Sides,
            "sides layout and initial wrapped SpinBox value");

    dec->SetValue(1.0, false);
    int changes = 0;
    dec->AttachValueChange([&changes](ui::EventArgs*) { ++changes; return true; });

    // Up button click steps by 0.25 once (no double step)
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 520, 460));
    ui::UiRect upRc = dec->GetUpButton()->GetPos();
    ClickAt(window, upRc.left + upRc.GetWidth() / 2, upRc.top + upRc.GetHeight() / 2);
    Require(std::fabs(dec->GetValue() - 1.25) < 1e-6 && changes == 1,
            "clicking up button increments once by step");

    // Keyboard Up / Down / clamping
    dec->GetEditor()->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_UP, 0);
    Require(std::fabs(dec->GetValue() - 1.50) < 1e-6 && changes == 2, "VK_UP increments");
    window->SendMessage(WM_KEYDOWN, VK_PRIOR, 0);
    Require(std::fabs(dec->GetValue() - 2.00) < 1e-6 && !dec->GetUpButton()->IsEnabled(),
            "PageUp clamps to max and disables up button");
    window->SendMessage(WM_KEYDOWN, VK_DOWN, 0);
    Require(std::fabs(dec->GetValue() - 1.75) < 1e-6 && dec->GetUpButton()->IsEnabled(),
            "VK_DOWN steps down from max and re-enables up button");

    // Typing + Enter clamps; Escape restores
    dec->GetEditor()->SetText(L"0.1");
    window->SendMessage(WM_KEYDOWN, VK_RETURN, 0);
    Require(std::fabs(dec->GetValue() - 0.50) < 1e-6 && dec->GetEditor()->GetText() == L"0.50",
            "Enter clamps typed value to min");
    dec->GetEditor()->SetText(L"9.99");
    window->SendMessage(WM_KEYDOWN, VK_ESCAPE, 0);
    Require(std::fabs(dec->GetValue() - 0.50) < 1e-6 && dec->GetEditor()->GetText() == L"0.50",
            "Escape restores last committed value");

    // Wrap behavior on negative-capable sides SpinBox
    wrap->StepUp();
    Require(wrap->GetIntValue() == -10, "wrap=true wraps max+step to min");
    wrap->StepDown();
    Require(wrap->GetIntValue() == 10, "wrap=true wraps min-step to max");
}

void CheckEditableDataGrid(InteractiveTestWindow* window)
{
    auto* grid = dynamic_cast<ui::DataGrid*>(window->FindControl(L"grid"));
    Require(grid && grid->IsEditable() && grid->GetCount() == 0, "editable DataGrid starts virtual with zero children");

    struct RowData { std::wstring id, name, qty, state; };
    std::vector<RowData> data = {
        { L"1", L"Alpha", L"10", L"Open" },
        { L"2", L"Beta", L"20", L"Busy" },
        { L"3", L"Gamma", L"30", L"Done" },
    };

    grid->SetVirtualRows(static_cast<int>(data.size()), [&](int r, int c) -> std::wstring {
        switch (c) {
        case 0: return data[r].id;
        case 1: return data[r].name;
        case 2: return data[r].qty;
        case 3: return data[r].state;
        default: return L"Reset";
        }
    });
    grid->SetCellValidator([](int, int col, const std::wstring& val) -> std::wstring {
        if (col == 1 && val.empty()) return L"Name required";
        if (col == 2 && _wtoi(val.c_str()) <= 0) return L"Positive number required";
        return {};
    });
    int commitCount = 0;
    grid->SetCellCommitCallback([&](int sourceRow, int col, const std::wstring& val) {
        if (col == 1) data[sourceRow].name = val;
        else if (col == 2) data[sourceRow].qty = val;
        else if (col == 3) data[sourceRow].state = val;
        ++commitCount;
        return true;
    });
    int actionRow = -1;
    grid->SetCellActionCallback([&](int sourceRow, int) {
        actionRow = sourceRow;
        data[sourceRow].name = L"Restored";
    });

    window->GetRoot()->SetPos(ui::UiRect(0, 0, 520, 460));
    Require(grid->GetCount() == 0, "virtual rows still allocate zero children");

    // Double-click editable text cell (row 0, col 1)
    ui::UiRect nameCell = grid->GetCellRect(0, 1);
    ClickAt(window, nameCell.left + 12, nameCell.top + nameCell.GetHeight() / 2, true);
    Require(grid->IsEditing() && grid->GetEditingRow() == 0 && grid->GetEditingColumn() == 1 && grid->GetCount() == 1,
            "double-click opens inline text editor");

    // Validation failure keeps editor open with error message
    grid->SetEditorText(L"");
    Require(!grid->CommitEdit() && grid->IsEditing() && grid->GetEditError() == L"Name required",
            "validator blocks invalid commit and keeps editor open");

    // Paint with validation error banner to ensure no render crash
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(520, 460);
    grid->AlphaPaint(render.get(), grid->GetPos());

    // Valid edit commits and updates virtual data + clears child editor
    grid->SetEditorText(L"Renamed");
    window->SendMessage(WM_KEYDOWN, VK_RETURN, 0);
    Require(!grid->IsEditing() && grid->GetCount() == 0 && data[0].name == L"Renamed" && commitCount == 1,
            "Enter commits valid text edit and removes inline child");

    // Tab navigation jumps from Name (col 1) -> Qty (col 2) -> State combo (col 3)
    Require(grid->BeginEdit(1, 1), "begin edit on row 1 col 1");
    grid->SetEditorText(L"Beta2");
    window->SendMessage(WM_CHAR, VK_TAB, 0);
    Require(data[1].name == L"Beta2" && grid->IsEditing() && grid->GetEditingRow() == 1 && grid->GetEditingColumn() == 2,
            "Tab commits and advances to next editable column");
    grid->SetEditorText(L"42");
    window->SendMessage(WM_CHAR, VK_TAB, 0);
    Require(data[1].qty == L"42" && grid->IsEditing() && grid->GetEditingRow() == 1 && grid->GetEditingColumn() == 3,
            "Tab advances from number editor to combo editor");

    // Combo editor arrow down + Enter commits option
    window->SendMessage(WM_KEYDOWN, VK_DOWN, 0);
    window->SendMessage(WM_KEYDOWN, VK_RETURN, 0);
    Require(!grid->IsEditing() && data[1].state == L"Done" && grid->GetCount() == 0,
            "combo editor commits selected option on Enter");

    // Action button click works even after sorting
    grid->SortByColumn(0); // ascending: 1, 2, 3
    grid->SortByColumn(0); // descending: display row 0 is source row 2
    ui::UiRect opCell = grid->GetCellRect(0, 4);
    ClickAt(window, opCell.left + opCell.GetWidth() / 2, opCell.top + opCell.GetHeight() / 2);
    Require(actionRow == 2 && data[2].name == L"Restored",
            "action column button invokes callback with stable source row after sorting");

    // Cancel on Escape leaves data untouched
    Require(grid->BeginEdit(0, 1), "begin edit for Escape test");
    grid->SetEditorText(L"DiscardMe");
    window->SendMessage(WM_KEYDOWN, VK_ESCAPE, 0);
    Require(!grid->IsEditing() && data[2].name == L"Restored" && grid->GetCount() == 0,
            "Escape cancels inline edit without modifying backing data");
}

class TreeImageWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimTreeImageSkinRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="200,180" shadowattached="false"><TreeView checkable="true"
          checkedimage="state.png" uncheckedimage="state.png" indeterminateimage="state.png"
          expandexpandedimage="state.png" expandcollapsedimage="state.png">
          <TreeNode name="mixed" height="32"><TreeNode name="on" height="32" checked="true"/>
            <TreeNode name="off" height="32"/></TreeNode>
          <TreeNode name="closed" height="32" expanded="false"><TreeNode height="32"/></TreeNode>
        </TreeView></Window>)";
    }
};

void WriteTreeImageTheme(const std::wstring& path, const std::wstring& original, Gdiplus::ARGB color)
{
    Require(::CreateDirectoryW(path.c_str(), nullptr) != FALSE, "create temporary tree image skin");
    Require(::CopyFileW((original + L"global.xml").c_str(), (path + L"\\global.xml").c_str(), TRUE) != FALSE,
            "reuse the test suite palette and fonts");
    // GDI+ PNG encoder CLSID.
    CLSID encoder;
    Require(SUCCEEDED(::CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &encoder)), "get PNG encoder");
    Gdiplus::Bitmap bitmap(8, 8, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics paint(&bitmap);
        Require(paint.Clear(Gdiplus::Color(color)) == Gdiplus::Ok, "fill tree state bitmap");
    }
    Require(bitmap.Save((path + L"\\state.png").c_str(), &encoder) == Gdiplus::Ok, "write tree state bitmap");
}

void CheckReloadedTreeImages()
{
    const std::wstring original = ui::GlobalManager::GetResourcePath();
    WCHAR temp[MAX_PATH], file[MAX_PATH];
    Require(::GetTempPathW(MAX_PATH, temp) && ::GetTempFileNameW(temp, L"dui", 0, file), "reserve temporary skin names");
    const std::wstring red = std::wstring(file) + L"_red", blue = std::wstring(file) + L"_blue";
    WriteTreeImageTheme(red, original, 0xffff0000);
    WriteTreeImageTheme(blue, original, 0xff0000ff);

    ui::GlobalManager::ReloadSkin(red);
    auto window = new TreeImageWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "open XML tree with all five image states");
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(200, 180);
    auto paint = [&](COLORREF expected) {
        const ui::UiRect area(0, 0, 200, 180);
        window->GetRoot()->SetPos(area);
        render->Clear();
        window->GetRoot()->AlphaPaint(render.get(), area);
        for (const auto* name : {L"on", L"off", L"mixed", L"closed"}) {
            auto node = dynamic_cast<ui::TreeNode*>(window->FindControl(name));
            Require(node != nullptr, "find tree item");
            auto matches = [&](const ui::UiRect& rc) {
                return !rc.IsRectEmpty() && ::GetPixel(render->GetDC(), rc.left + rc.GetWidth() / 2,
                                                       rc.top + rc.GetHeight() / 2) == expected;
            };
            if (!matches(node->GetCheckBoxRect()) || (node->GetChildNodeCount() && !matches(node->GetExpandRect())))
                return false;
        }
        return true;
    };
    const bool first = paint(RGB(255, 0, 0));
    ui::GlobalManager::ReloadSkin(blue);
    const bool second = paint(RGB(0, 0, 255));
    ::DestroyWindow(hwnd);
    ui::GlobalManager::ReloadSkin(original);
    for (const auto& path : {red, blue}) {
        ::DeleteFileW((path + L"\\state.png").c_str());
        ::DeleteFileW((path + L"\\global.xml").c_str());
        ::RemoveDirectoryW(path.c_str());
    }
    ::DeleteFileW(file);
    Require(first && second, "visible checked, unchecked, mixed, expanded and collapsed images follow ReloadSkin");
}

class DemoSkinWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimInteractiveSkinSmoke"; }
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"interactive.xml"; }
};

void CheckRealInteractiveSkin()
{
    auto* window = new DemoSkinWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "load real controls/interactive.xml skin");
    auto* tree = dynamic_cast<ui::TreeView*>(window->FindControl(L"module_tree"));
    auto* groupCore = dynamic_cast<ui::TreeNode*>(window->FindControl(L"group_core"));
    auto* groupData = dynamic_cast<ui::TreeNode*>(window->FindControl(L"group_data"));
    auto* groupTheme = dynamic_cast<ui::TreeNode*>(window->FindControl(L"group_theme"));
    auto* spinQty = dynamic_cast<ui::SpinBox*>(window->FindControl(L"spin_qty"));
    auto* spinScale = dynamic_cast<ui::SpinBox*>(window->FindControl(L"spin_scale"));
    auto* spinOffset = dynamic_cast<ui::SpinBox*>(window->FindControl(L"spin_offset"));
    auto* grid = dynamic_cast<ui::DataGrid*>(window->FindControl(L"edit_grid"));
    Require(tree && groupCore && groupData && groupTheme && spinQty && spinScale && spinOffset && grid,
            "all controls exist in controls/interactive.xml");
    Require(groupCore->IsIndeterminate() && groupData->IsChecked() && !groupTheme->IsChecked() && !groupTheme->IsIndeterminate(),
            "interactive.xml opens showing indeterminate, checked, and unchecked tree groups");
    Require(spinQty->GetIntValue() == 12 && std::fabs(spinScale->GetValue() - 1.0) < 1e-6 && spinOffset->GetIntValue() == 0,
            "interactive.xml SpinBoxes parse initial values");
    Require(grid->IsEditable() && grid->GetColumns().size() == 5,
            "interactive.xml editable DataGrid parses columns and editors");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 1080, 680));
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(1080, 680);
    window->GetRoot()->AlphaPaint(render.get(), ui::UiRect(0, 0, 1080, 680));
    ::DestroyWindow(hwnd);
}

} // namespace

void RunInteractiveControlTests()
{
    auto* window = new InteractiveTestWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create interactive test window");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 520, 460));
    CheckTreeView(window);
    CheckInsertedTreeNodes(window);
    CheckSpinBox(window);
    CheckEditableDataGrid(window);
    ::DestroyWindow(hwnd);
    CheckRealInteractiveSkin();
    CheckReloadedTreeImages();
    std::puts("PASS: tri-state TreeView, SpinBox precision/wrap/layout, editable DataGrid validation/combo/action, and interactive.xml");
}
