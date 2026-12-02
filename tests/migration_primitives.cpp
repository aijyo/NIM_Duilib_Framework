#include "ui_components/rich_text_block/rich_text_block.h"
#include "ui_components/wrap_panel/wrap_panel.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "Migration primitives: %s\n", message); std::exit(1); }
}

class PrimitivesWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimMigrationPrimitivesRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="460,370" shadowattached="false"><VBox>
          <WrapPanel name="flow" padding="4,2,4,2" childmargin="3">
            <Control name="a" width="50" height="12" margin="1,2,2,1"/>
            <Control name="b" width="70" height="20"/>
            <Control name="hidden" visible="false" width="100" height="70"/>
            <Control name="c" width="25" height="17"/>
            <Control name="overlay" float="true" width="10" height="10"/>
          </WrapPanel>
          <RichTextBlock name="text" padding="4,2,4,2">
            <RichTextRun text="Read " bold="true"/>
            <RichTextRun name="privacy" text="privacy" link="privacy-key" color="#226688" highlight="#eeee66"/>
            <RichTextRun text=" or "/>
            <RichTextRun text="terms" link="terms-key"/>
          </RichTextBlock>
          <CheckBox name="check" width="100" height="22" tristate="true" checkstate="indeterminate"/>
          <Option name="option" tristate="true" group="two"/>
          <Option name="otheroption" group="two"/>
        </VBox></Window>)";
    }
};

void CheckFlow(PrimitivesWindow& window)
{
    auto flow = dynamic_cast<ui::WrapPanel*>(window.FindControl(L"flow"));
    Require(flow && flow->GetCount() == 5, "XML flow with floating and hidden children");
    flow->SetPos(ui::UiRect(10, 15, 145, 100));
    const auto a = flow->GetItemAt(0)->GetPos(), b = flow->GetItemAt(1)->GetPos(), c = flow->GetItemAt(3)->GetPos();
    Require(a.left == 15 && a.top == 19 && b.left == 70 && b.top == 17, "child widths, margins, padding and gap");
    Require(c.left == 14 && c.top == 40 && flow->GetItemAt(4)->GetPos().top == 17, "wrap after second item; float takes no line space");
    Require(flow->EstimateSize(ui::CSize(135, 150)).cy == 44, "two-line intrinsic height");
    Require(flow->EstimateSize(ui::CSize(200, 150)).cy == 24, "resize back to one line");
    flow->SetFixedWidth(40);
    Require(flow->EstimateSize(ui::CSize(200, 150)).cy == 62, "fixed panel width and oversized items");
}

void CheckText(PrimitivesWindow& window)
{
    auto text = dynamic_cast<ui::RichTextBlock*>(window.FindControl(L"text"));
    Require(text && text->GetTextHost() && text->GetText() == L"Read privacy or terms", "native document from XML runs");
    Require(text->IsReadOnly() && (text->GetControlFlags() & UIFLAG_TABSTOP), "read-only and keyboard focusable");
    const auto large = text->EstimateSize(ui::CSize(350, 100)), narrow = text->EstimateSize(ui::CSize(68, 100));
    Require(large.cy > 4 && narrow.cy > large.cy, "text wraps and grows when width decreases");
    text->SetSel(0, 4);
    CHARFORMAT2 fmt{};
    text->GetSelectionCharFormat(fmt);
    Require((fmt.dwEffects & CFE_BOLD) != 0, "emphasis survives shaping");
    text->SetSel(5, 12);
    text->GetSelectionCharFormat(fmt);
    Require((fmt.dwEffects & CFE_UNDERLINE) && fmt.crBackColor == RGB(238,238,102) &&
            fmt.crTextColor == RGB(34,102,136), "inline link underline, highlight and foreground");
    std::wstring key;
    text->SetLinkCallback([&](const std::wstring& value) { key = value; });
    text->SetFocus();
    window.SendMessage(WM_CHAR, L'Z');
    Require(text->GetText() == L"Read privacy or terms", "native text is read-only when typing");
    window.SendMessage(WM_KEYDOWN, VK_RETURN);
    Require(key == L"privacy-key", "keyboard enters first link");
    window.SendMessage(WM_KEYDOWN, VK_RIGHT);
    window.SendMessage(WM_KEYDOWN, VK_SPACE);
    Require(key == L"terms-key", "keyboard moves to and activates second link");
    window.GetRoot()->SetPos(ui::UiRect(0, 0, 460, 370));
    const auto start = text->PosFromChar(6);
    ui::CPoint point(start.x + 1, start.y + 3);
    Require(window.FindControl(point) == text, "link text receives real hit tests");
    const LPARAM pos = MAKELPARAM(point.x, point.y);
    window.SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, pos);
    window.SendMessage(WM_LBUTTONUP, 0, pos);
    Require(key == L"privacy-key", "mouse activates a keyed link");
    auto run = dynamic_cast<ui::RichTextRun*>(text->GetItemAt(1));
    Require(run != nullptr, "XML link run");
    run->SetAttribute(L"text", L"policy");
    text->SetPos(text->GetPos());
    Require(text->GetText() == L"Read policy or terms", "runtime run update");
    Require(text->RemoveAt(1), "remove link run");
    text->SetPos(text->GetPos());
    Require(text->GetText() == L"Read  or terms", "native ranges rebuilt on removal");

    auto host = static_cast<ui::Box*>(window.GetRoot());
    ui::RichTextRun retained;
    auto borrowed = new ui::RichTextBlock;
    borrowed->SetAutoDestroy(false);
    host->Add(borrowed);
    borrowed->Add(&retained);
    borrowed->RemoveAll();
    Require(!retained.GetParent() && !retained.GetWindow(), "detached run can be reused");
    borrowed->Add(&retained);
    host->SetDelayedDestroy(false);
    host->Remove(borrowed);
    retained.SetAttribute(L"text", L"detached");
    Require(!retained.GetParent(), "externally owned run outlives its document");

    auto alive = text->GetWeakFlag();
    text->SetLinkCallback([&](const std::wstring& clicked) {
        Require(clicked == L"terms-key", "surviving link dispatches with a stable key");
        host->Remove(text);
    });
    text->SetFocus();
    window.SendMessage(WM_KEYDOWN, VK_RETURN);
    Require(alive.expired(), "link callback can synchronously remove the document");
}

void CheckStates(PrimitivesWindow& window)
{
    auto box = dynamic_cast<ui::CheckBox*>(window.FindControl(L"check"));
    auto option = dynamic_cast<ui::Option*>(window.FindControl(L"option"));
    auto other = dynamic_cast<ui::Option*>(window.FindControl(L"otheroption"));
    Require(box && option && other && box->GetCheckState() == ui::CheckState::Indeterminate && !box->IsSelected(),
            "XML half selection and old boolean getter");
    int values = 0, selects = 0, unselects = 0;
    box->AttachCheckStateChange([&](ui::EventArgs* e) {
        ++values; Require(e->wParam == static_cast<WPARAM>(box->GetCheckState()), "state event payload"); return true;
    });
    box->AttachSelect([&](ui::EventArgs*) { ++selects; return true; });
    box->AttachUnSelect([&](ui::EventArgs*) { ++unselects; return true; });
    box->SetFocus();
    for (int i = 0; i < 3; ++i) window.SendMessage(WM_KEYDOWN, VK_SPACE);
    Require(values == 3 && selects == 1 && unselects == 1 &&
            box->GetCheckState() == ui::CheckState::Indeterminate, "three-state keyboard cycle and legacy binary transitions");
    box->Selected(false);
    Require(box->GetCheckState() == ui::CheckState::Unchecked, "boolean setter clears half state silently");
    box->SetThreeState(false);
    box->Activate(); box->Activate();
    Require(!box->IsSelected() && values == 3 && selects == 2 && unselects == 2, "ordinary checkbox remains binary");
    option->SetCheckState(ui::CheckState::Indeterminate);
    Require(!option->IsThreeState() && option->GetCheckState() == ui::CheckState::Unchecked, "radio button rejects mixed state");
    option->Selected(true); other->Selected(true);
    Require(!option->IsSelected() && other->IsSelected(), "legacy radio group stays exclusive");
}
}

void RunMigrationPrimitiveTests()
{
    auto win = new PrimitivesWindow;
    HWND hwnd = win->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "construct XML window");
    win->GetRoot()->SetPos(ui::UiRect(0, 0, 460, 370));
    CheckFlow(*win);
    CheckText(*win);
    CheckStates(*win);
    ::DestroyWindow(hwnd);
    std::puts("PASS: variable wrap layout, inline rich text links, tri-state and binary compatibility");
}
