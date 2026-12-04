#include "duilib/UIlib.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

struct NumberFilterProbe : ui::NumberEdit {
    using ui::RichEdit::FilterNumberText;
};

void CheckNumberFilter()
{
    // The remaining text excludes the selected range.
    Check(NumberFilterProbe::FilterNumberText(L"-.8ab.9", false, true, L"-1.34", 2) == L"89",
          "keep the existing minus and decimal point");
    Check(NumberFilterProbe::FilterNumberText(L"-.8ab.9", false, true, L"-134", 2) == L".89",
          "allow replacing the selected decimal point");
    Check(NumberFilterProbe::FilterNumberText(L"-.5", false, true, L"", 0) == L"-0.5",
          "normalize a leading decimal in an empty selection");
    Check(NumberFilterProbe::FilterNumberText(L"-.8ab.9", true, false, L"", 0) == L"89",
          "keep only digits in integer mode");
    Check(NumberFilterProbe::FilterNumberText(L"1", false, true, L"-5", 0).empty(),
          "do not place digits before an existing minus");
}

class InputWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimDuilibInputRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return L"<Window size=\"200,160\" shadowattached=\"false\"><VBox>"
               L"<NumberEdit name=\"number\" height=\"24\" allownegative=\"true\"/>"
               L"<ListBox name=\"scroller\" width=\"110\" height=\"110\" hscrollbar=\"true\" vscrollbar=\"true\">"
               L"<Slider name=\"slider\" width=\"210\" height=\"210\" thumbsize=\"10,10\"/>"
               L"</ListBox></VBox></Window>";
    }
};

void CheckNumericTyping(InputWindow* window)
{
    auto edit = dynamic_cast<ui::NumberEdit*>(window->FindControl(L"number"));
    Check(edit != nullptr, "create numeric input");
    edit->SetFocus();
    auto type = [window](wchar_t ch) { window->SendMessage(WM_CHAR, ch, 1); };
    edit->SetText(L"-12.34");
    edit->SetSel(2, 4);  // replace "2."
    type(L'.');
    Check(edit->GetText() == L"-1.34", "typing a decimal can replace the selected decimal");
    Check(edit->Undo() && edit->GetText() == L"-12.34", "typed replacement can be undone");
    edit->SetSel(0, 2);
    type(L'-');
    Check(edit->GetText() == L"-2.34", "typing a sign can replace a selected leading sign");
    edit->SetSel(0, 0);
    type(L'9');
    Check(edit->GetText() == L"-2.34", "a digit must not displace a retained sign");
    edit->SetSel(2, 2);
    type(L'.');
    type(L'-');
    Check(edit->GetText() == L"-2.34", "keep a retained decimal and leading sign");
    edit->SetSel(0, -1);
    type(L'.');
    Check(edit->GetText() == L"-2.34", "a typed decimal needs an integer");
    type(L'8');
    type(L'7');
    window->SendMessage(WM_KEYDOWN, VK_BACK, 1);
    type(VK_BACK);
    window->SendMessage(WM_KEYUP, VK_BACK, 1);
    Check(edit->GetText() == L"8", "one backspace removes one digit");
    edit->SetIntOnly(true);
    edit->SetAllowNegative(false);
    edit->SetSel(0, -1);
    type(L'-');
    type(L'.');
    Check(edit->GetText() == L"8", "integer mode rejects sign and decimal without erasing selection");
    edit->SetReadOnly(true);
    type(L'9');
    Check(edit->GetText() == L"8", "typed edits respect read-only state");
}

void CheckScrolledSlider(InputWindow* window)
{
    auto slider = dynamic_cast<ui::Slider*>(window->FindControl(L"slider"));
    auto scroller = dynamic_cast<ui::ListBox*>(window->FindControl(L"scroller"));
    Check(slider && scroller, "create scrolled slider");
    scroller->SetPos(ui::UiRect(0, 24, 110, 134));
    scroller->SetScrollPos(ui::CSize(32, 40));
    Check(scroller->GetScrollPos().cx == 32 && scroller->GetScrollPos().cy == 40, "scroll both axes");
    const ui::UiRect rect = slider->GetPosWithScrollOffset();
    int notifications = 0;
    slider->AttachValueChange([&notifications](ui::EventArgs*) { ++notifications; return true; });
    auto send = [slider](ui::EventType type, int x, int y) {
        ui::EventArgs event;
        event.Type = type;
        event.pSender = slider;
        event.ptMouse = ui::CPoint(x, y);
        slider->HandleMessageTemplate(event);
    };
    slider->SetValue(50);
    send(ui::kEventMouseButtonDown, rect.left + 105, rect.top + 105);
    send(ui::kEventMouseMove, rect.left + 125, rect.top + 105);
    Check(slider->GetValue() == 60 && notifications == 0, "horizontal drag uses content coordinates");
    send(ui::kEventMouseButtonUp, rect.left + 145, rect.top + 105);
    Check(slider->GetValue() == 70 && notifications == 1, "horizontal release commits once");

    slider->SetHorizontal(false);
    slider->SetValue(50);
    send(ui::kEventPointDown, rect.left + 105, rect.top + 105);
    send(ui::kEventPointMove, rect.left + 105, rect.top + 85);
    Check(slider->GetValue() == 60 && notifications == 1, "vertical pointer drag uses content coordinates");
    send(ui::kEventPointUp, rect.left + 105, rect.top + 65);
    Check(slider->GetValue() == 70 && notifications == 2, "vertical release commits once");
    slider->SetHorizontal(true);
    slider->SetMinValue(INT_MIN);
    slider->SetMaxValue(INT_MAX);
    slider->SetValue(0);
    Check(slider->GetThumbRect().left == slider->GetPos().left + 100, "full integer range has a centered thumb");
    slider->SetMinValue(INT_MAX);
    Check(slider->GetThumbRect().left == slider->GetPos().left, "zero-length range has a stable thumb before paint");

}

void CheckNestedScroll(InputWindow* window)
{
    auto outer = new ui::ListBox;
    auto inner = new ui::ListBox;
    auto slider = new ui::Slider;
    auto overlay = new ui::Button;
    overlay->SetFloat(true);
    overlay->SetFixedWidth(18);
    overlay->SetFixedHeight(16);
    outer->EnableScrollBar(false, true);
    inner->EnableScrollBar(false, true);
    inner->SetFixedWidth(300);
    inner->SetFixedHeight(130);
    slider->SetFixedWidth(410);
    slider->SetFixedHeight(120);
    inner->Add(slider);
    inner->Add(overlay);
    outer->Add(inner);
    window->AttachDialog(outer);
    outer->SetPos(ui::UiRect(0, 0, 180, 150));
    outer->SetScrollPosX(60);
    inner->SetScrollPosX(20);
    Check(slider->GetScrollOffset().x == 80 && overlay->GetScrollOffset().x == 60,
          "nested content accumulates both offsets, floating children skip their own container");
    slider->SetValue(50);
    const auto thumb = slider->GetThumbRect();
    const int x = (thumb.left + thumb.right) / 2 - 80, y = (thumb.top + thumb.bottom) / 2;
    const LPARAM pos = MAKELPARAM(x, y);
    Check(window->FindControl(ui::CPoint(x, y)) == slider, "nested slider receives the pointer");
    window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, pos);
    window->SendMessage(WM_LBUTTONUP, 0, pos);
    Check(slider->GetValue() == 50, "clicking the nested slider thumb preserves its value");
}

void CheckGroupOpacity(InputWindow* window)
{
    auto* group = new ui::Box;
    auto* inner = new ui::Box;
    auto* leaf = new ui::Control;
    group->SetBkColor(L"black");
    group->SetAlpha(128);
    leaf->SetBkColor(L"white");
    inner->SetFixedWidth(12, false);
    inner->SetFixedHeight(12, false);
    inner->Add(leaf);
    group->Add(inner);
    auto* root = dynamic_cast<ui::Box*>(window->GetRoot());
    Check(root && root->Add(group), "attach the alpha group to the test window");
    group->SetPos(ui::UiRect(8, 8, 40, 36));

    ui::RenderContext_GdiPlus canvas;
    canvas.Resize(48, 48);
    const ui::UiRect bounds(0, 0, 48, 48);
    canvas.DrawColor(bounds, 0xff0000ff);
    group->AlphaPaint(&canvas, ui::UiRect(10, 10, 36, 30));
    const COLORREF background = ::GetPixel(canvas.GetDC(), 32, 24);
    const COLORREF content = ::GetPixel(canvas.GetDC(), 14, 14);
    Check(GetRValue(background) == 0 && GetGValue(background) == 0 &&
          GetBValue(background) >= 126 && GetBValue(background) <= 128,
          "half-opacity group background blends over the blue destination");
    Check(GetRValue(content) >= 127 && GetRValue(content) <= 129 &&
          GetGValue(content) == GetRValue(content) && GetBValue(content) >= 254,
          "opaque grandchild and its parent are composited together before alpha blending");
    Check(::GetPixel(canvas.GetDC(), 9, 9) == RGB(0, 0, 255),
          "group opacity leaves pixels outside the requested dirty rectangle intact");
}

void CheckRichEditAlpha(InputWindow* window)
{
    auto* edit = new ui::RichEdit;
    Check(static_cast<ui::Box*>(window->GetRoot())->Add(edit), "attach the text editor");
    const ui::UiRect bounds(24, 10, 180, 42);
    edit->SetPos(bounds);
    edit->SetText(L"A3/4 A3/8 A3/4");
    edit->SetFocus();

    ui::RenderContext_GdiPlus canvas;
    canvas.Resize(192, 48);
    canvas.SetRenderTransparent(true);
    const ui::CPoint origin(16, 5);
    canvas.SetWindowOrg(origin);
    const ui::UiRect dirty(32, 12, 160, 40);
    ui::UiRect deviceDirty(dirty);
    deviceDirty.Offset(-origin.x, -origin.y);
    int totalHoles = 0;
    auto paint = [&](bool selected, DWORD background) {
        edit->SetSel(0, selected ? -1 : 0);
        auto* pixels = reinterpret_cast<DWORD*>(canvas.GetBits());
        std::fill_n(pixels, canvas.GetWidth() * canvas.GetHeight(), background);
        ui::AutoClip clip(&canvas, dirty);
        edit->AlphaPaint(&canvas, dirty);
        ::GdiFlush();
        int ink = 0, holes = 0;
        for (int y = 0; y < canvas.GetHeight(); ++y) {
            for (int x = 0; x < canvas.GetWidth(); ++x) {
                const DWORD pixel = pixels[y * canvas.GetWidth() + x];
                if (!::PtInRect(&deviceDirty, POINT{x, y})) {
                    Check(pixel == background, "partial text repaint preserves surrounding pixels");
                    continue;
                }
                if ((pixel & 0xffffff) != (background & 0xffffff)) ++ink;
                if ((pixel >> 24) < (background >> 24)) ++holes;
            }
        }
        Check(ink > 0, "text services painted visible text");
        std::printf("RichEdit selected=%d background=%08lx ink=%d alpha holes=%d\n",
                    selected, background, ink, holes);
        totalHoles += holes;
        const int corner = (deviceDirty.bottom - 1) * canvas.GetWidth() + deviceDirty.right - 1;
        Check(pixels[corner] == background, "unpainted edit background retains its alpha");
        return ink;
    };
    const int glyphs = paint(false, 0xfff2f6f4);
    Check(paint(true, 0xfff2f6f4) > glyphs, "selection highlight covers more pixels than glyphs");
    paint(true, 0x40000000);
    Check(totalHoles == 0, "native text and selection preserve destination opacity");
}

void CheckInputWindow()
{
    Check(SUCCEEDED(::OleInitialize(nullptr)), "initialize text services");
    ui::GlobalManager::Startup(ui::GlobalManager::GetCurrentPath() + L"\\bin\\resources\\", ui::CreateControlCallback(), false);
    auto window = new InputWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create hidden input window");
    CheckNumericTyping(window);
    CheckScrolledSlider(window);
    CheckGroupOpacity(window);
    CheckRichEditAlpha(window);
    CheckNestedScroll(window);
    DestroyWindow(hwnd);
    ui::GlobalManager::Shutdown();
    ::OleUninitialize();
}

void CheckDetachedTree()
{
    ui::TreeNode root;
    auto child = new ui::TreeNode;
    auto grandchild = new ui::TreeNode;
    auto childLife = child->GetWeakFlag();
    auto grandchildLife = grandchild->GetWeakFlag();
    Check(child->AddChildNode(grandchild) && root.AddChildNode(child), "build detached tree");
    Check(!grandchild->AddChildNode(&root) && !root.AddChildNode(child), "reject cycles and duplicate parents");
    Check(root.RemoveChildNode(child) && childLife.expired() && grandchildLife.expired(),
          "removing a detached subtree releases its descendants");
    root.SetAutoDestroy(false);
    child = new ui::TreeNode;
    Check(root.AddChildNode(child) && root.RemoveChildNode(child) && !child->GetParentNode(),
          "detaching a caller-owned node preserves it for reuse");
    delete child;
    ui::TreeNode retained;
    grandchild = new ui::TreeNode;
    retained.AddChildNode(grandchild);
    {
        ui::TreeView tree;
        tree.SetAutoDestroy(false);
        Check(tree.GetRootNode()->AddChildNode(&retained), "attach a retained subtree");
    }
    Check(!retained.GetTreeView() && !retained.GetParentNode() && retained.GetChildNode(0) == grandchild &&
          !grandchild->GetTreeView() && grandchild->GetParentNode() == &retained,
          "a caller-owned subtree survives tree destruction and can be attached again");
}

void CheckPages(bool fade)
{
    ui::Box first, second, inserted;
    ui::TabBox tabs;
    tabs.SetAutoDestroy(false);
    tabs.SetFadeSwitch(fade);
    Check(tabs.Add(&first) && tabs.Add(&second) && tabs.AddAt(&inserted, 0), "add tab pages");
    Check(tabs.GetCurSel() == 1 && tabs.GetItemAt(1) == &first, "insert should preserve selected page");
    Check(inserted.GetAlpha() == 0 && !inserted.IsMouseEnabled() && !inserted.IsMouseChildEnabled(),
          "inserted page should not cover the selected page");
    Check(inserted.IsVisible() == fade, "inserted page should follow fade visibility mode");
    Check(tabs.RemoveAt(1) && tabs.GetCurSel() == 0, "remove current tab");
    Check(inserted.IsVisible() && inserted.GetAlpha() == 255 && inserted.IsMouseEnabled()
          && inserted.IsMouseChildEnabled(), "replacement tab must be visible and interactive");
    Check(tabs.RemoveAt(0) && tabs.RemoveAt(0) && tabs.GetCurSel() == -1, "remove all tabs");
}

void CheckAnimatedMutation()
{
    ui::Box first, next, inserted;
    ui::TabBox tabs;
    tabs.SetAutoDestroy(false);
    tabs.SetFadeSwitch(true);
    tabs.Add(&first);
    tabs.Add(&next);
    tabs.SetPos(ui::UiRect(0, 0, 100, 50));
    Check(tabs.SelectItem(1) && tabs.AddAt(&inserted, 0), "switch then insert");
    MSG message;
    const DWORD start = GetTickCount();
    while (first.IsMouseEnabled() && GetTickCount() - start < 4000) {
        while (PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessage(&message);
        }
        Sleep(5);
    }
    Check(!first.IsMouseEnabled() && next.IsMouseEnabled(), "animation must hide the original leaving page");
    Check(tabs.Remove(&inserted) && tabs.SelectItem(0) && tabs.SelectItem(1), "reverse animated selection");
    Check(tabs.Remove(&next), "remove selected page during animation");
    Check(first.GetAlpha() == 255 && first.IsMouseEnabled() && first.GetRenderOffset().x == 0,
          "fallback cancels its outgoing slide and is immediately interactive");
}

void CheckTiles()
{
    ui::Control floating, hidden, shortItem, tallItem, last;
    ui::TileBox tiles;
    tiles.SetAutoDestroy(false);
    tiles.SetFixedWidth(110, false, false);
    tiles.SetFixedHeight(DUI_LENGTH_AUTO, false);
    auto layout = static_cast<ui::TileLayout*>(tiles.GetLayout());
    layout->SetPadding(ui::UiRect(3, 4, 5, 6), false);
    layout->SetChildMargin(4);
    layout->SetItemSize(ui::CSize(50, 0));
    floating.SetFloat(true);
    floating.SetFixedHeight(200, false);
    hidden.SetVisible(false);
    hidden.SetFixedHeight(150, false);
    shortItem.SetFixedHeight(10, false);
    shortItem.SetMaxHeight(12);
    tallItem.SetFixedHeight(10, false);
    tallItem.SetMinHeight(40);
    tallItem.SetMargin(ui::UiRect(0, 3, 0, 7), false);
    last.SetFixedHeight(11, false);
    tiles.Add(&floating);
    tiles.Add(&shortItem);
    tiles.Add(&hidden);
    tiles.Add(&tallItem);
    tiles.Add(&last);
    ui::CSize measured = tiles.EstimateSize(ui::CSize(300, 200));
    Check(measured.cy == 75 && layout->GetColumns() == 2, "tile auto-height must sum each row using its own child bounds");
    tiles.SetPos(ui::UiRect(0, 0, 110, measured.cy));
    Check(tallItem.GetPos().top == 7 && tallItem.GetPos().bottom == 47, "tile must respect both vertical margins");
    Check(last.GetPos().top == 58 && last.GetPos().bottom + 6 == measured.cy, "measured and arranged final row must agree");
}

struct Provider : ui::VirtualListInterface {
    int count = 30;
    ui::Control* CreateElement() override {
        ui::Control* row = new ui::Control;
        row->SetFixedHeight(20, false);
        return row;
    }
    void FillElement(ui::Control* row, int index) override {
        Check(index >= 0 && index < count, "provider received invalid index");
        row->SetDataID(std::to_wstring(index));
    }
    int GetElementtCount() override { return count; }
};

struct Rows : ui::VirtualListBox {
    using ui::VirtualListBox::SetPos;
};

void CheckRows()
{
    ui::GlobalManager::AddClass(L"vscrollbar", L"width=\"12\"");
    Provider provider;
    Rows rows;
    rows.SetDataProvider(&provider);
    rows.SetElementHeight(20);
    rows.InitElement(4);
    rows.SetPos(ui::UiRect(0, 0, 100, 160));
    rows.EnsureVisible(3);
    Check(rows.GetCount() == 4 && rows.GetItemAt(3)->GetPos().top == 60,
          "missing scrollbar and a viewport taller than the pool are supported");
    rows.EnableScrollBar(true, false);
    rows.SetPos(ui::UiRect(0, 0, 100, 40));
    std::vector<int> visible;
    rows.GetDisplayCollection(visible);
    Check(visible == std::vector<int>({0,1}), "exclude row on bottom edge");
    rows.SetScrollPosY(19);
    rows.GetDisplayCollection(visible);
    Check(visible == std::vector<int>({0,1,2}), "include partially visible rows");
    rows.EnsureVisible(29, true);
    Check(rows.GetScrollPos().cy == 560, "last row must scroll to the reachable endpoint");
    Check(rows.GetItemAt(3)->GetDataID() == L"29", "last pooled control is rebound to last record");
    rows.SetScrollPosY(219);
    rows.GetDisplayCollection(visible);
    Check(visible == std::vector<int>({10,11,12}), "scroll back to a partial viewport");
    for (int record : visible) {
        bool mapped = false;
        for (int i = 0; i < rows.GetCount(); ++i) {
            auto row = rows.GetItemAt(i);
            if (row->GetPos().top == record * 20 && row->GetDataID() == std::to_wstring(record))
                mapped = true;
        }
        Check(mapped, "visible rows must have a matching control");
    }
    provider.count = 2;
    rows.Refresh();
    rows.SetPos(ui::UiRect(0, 0, 100, 40));
    rows.GetDisplayCollection(visible);
    Check(rows.GetCount() == 2 && visible == std::vector<int>({0,1}), "return to default layout after shrinking");
}
}

void RunControlChecks()
{
    CheckNumberFilter();
    CheckInputWindow();
    CheckDetachedTree();
    CheckPages(false);
    CheckPages(true);
    CheckAnimatedMutation();
    CheckRows();
    CheckTiles();
    std::puts("PASS: numeric selection typing and scrolled sliders; tab insertion/removal and fade completion; virtual row layout, scrolling, refresh; mixed-height tiles");
}
