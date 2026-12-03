#include "stdafx.h"
#include "tab_view.h"
#include "../motion/motion.h"

namespace ui {
namespace {
const DWORD kTabAccent = 0xff17624e;

int Pixels(int logical)
{
    return DpiManager::GetInstance()->ScaleInt(logical);
}

class TabStrip : public ScrollableBox {
public:
    TabStrip() : ScrollableBox(new HLayout) {
        GlobalManager::AddDefaultTextColor(L"tab_rule", 0xffdce4e0);
        GlobalManager::AddDefaultTextColor(L"tab_hover", 0xffedf4ef);
        GlobalManager::AddDefaultTextColor(L"tab_focus", 0xfff3f7f4);
        GlobalManager::AddDefaultTextColor(L"tab_inactive_text", 0xff596963);
    }

    void PaintBkColor(IRenderContext* render) override
    {
        ScrollableBox::PaintBkColor(render);
        UiRect rule = GetPos();
        rule.top = (std::max)(rule.top, rule.bottom - Pixels(1));
        render->DrawColor(rule, GlobalManager::GetTextColor(L"tab_rule"));
    }
};

class TabButton : public Button {
public:
    explicit TabButton(bool closeButton) : close_(closeButton) { SetCursorType(kCursorHand); }

    bool HasHotState() override { return true; }

    void SetActive(bool active, const std::wstring& accent)
    {
        active_ = active;
        accent_ = &accent;
        Invalidate();
    }

    void PaintText(IRenderContext* render) override
    {
        UiRect rect = GetPos();
        if (::IsRectEmpty(&rect)) return;
        const DWORD accent = accent_ && !accent_->empty() ? GlobalManager::GetTextColor(*accent_) : kTabAccent;
        bool hot = m_uButtonState == kControlStateHot || m_uButtonState == kControlStatePushed;
        int cx = rect.left + rect.GetWidth() / 2, cy = rect.top + rect.GetHeight() / 2;
        if (close_) {
            int half = (std::min)(Pixels(9), (std::min)(rect.GetWidth(), rect.GetHeight()) / 2);
            if (hot || IsFocused()) {
                render->FillEllipse(UiRect(cx - half, cy - half, cx + half, cy + half), 0xffe1ece6);
            }
            int r = (std::min)(Pixels(3), half);
            DWORD color = hot ? accent : 0xff73817a;
            render->DrawLine(UiRect(cx - r, cy - r, cx + r, cy + r), Pixels(1), color);
            render->DrawLine(UiRect(cx + r, cy - r, cx - r, cy + r), Pixels(1), color);
            return;
        }
        UiRect face = rect;
        face.Deflate(Pixels(3), 0);
        if (face.IsRectEmpty()) return;
        if (hot || IsFocused()) {
            UiRect hover = face;
            hover.Deflate(0, Pixels(5));
            if (!hover.IsRectEmpty())
                render->DrawColor(hover, GlobalManager::GetTextColor(hot ? L"tab_hover" : L"tab_focus"));
        }
        rect.Deflate(Pixels(5), 0);
        if (!rect.IsRectEmpty()) {
            DWORD color = IsEnabled() ? (active_ || hot ? accent : GlobalManager::GetTextColor(L"tab_inactive_text")) : 0xff8d9993;
            render->DrawText(rect, GetText(), color, GetFont(), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        if (active_) {
            UiRect line = face;
            line.top = (std::max)(line.top, line.bottom - Pixels(3));
            render->DrawColor(line, accent);
        }
    }

private:
    bool close_;
    bool active_ = false;
    const std::wstring* accent_ = nullptr; // Owned by the enclosing TabView.
};

class TabTitle : public TabButton {
public:
    TabTitle(TabView* tabs, TabPage* page) : TabButton(false), tabs_(tabs), page_(page) {}

    bool ButtonDown(EventArgs& e) override
    {
        pressed_x_ = e.ptMouse.x;
        dragged_ = false;
        return TabButton::ButtonDown(e);
    }

    void HandleMessage(EventArgs& e) override
    {
        if (tabs_->IsReorderable() && IsMouseFocused() &&
            (e.Type == kEventMouseMove || e.Type == kEventPointMove)) {
            if (std::abs(e.ptMouse.x - pressed_x_) >= ::GetSystemMetrics(SM_CXDRAG)) dragged_ = true;
            if (dragged_) {
                const auto strip = GetParent()->GetParent()->GetPosWithScrollOffset();
                if (e.ptMouse.x < strip.left + Pixels(8)) tabs_->ScrollHeader(-Pixels(12));
                else if (e.ptMouse.x >= strip.right - Pixels(8)) tabs_->ScrollHeader(Pixels(12));
                ::SetCursor(::LoadCursor(nullptr, IDC_SIZEWE));
            }
        }
        TabButton::HandleMessage(e);
    }

    bool ButtonUp(EventArgs& e) override
    {
        if (e.cancelled || !dragged_ || !IsMouseFocused() || !tabs_->IsReorderable()) return TabButton::ButtonUp(e);
        dragged_ = false;
        SetMouseFocused(false);
        m_uButtonState = kControlStateNormal;
        Invalidate();
        auto* strip = GetParent()->GetParent();
        if (!strip->GetPosWithScrollOffset().IsPointIn(e.ptMouse)) return true;
        // Header rectangles are in layout coordinates, including the scrolled-out tabs.
        const int x = e.ptMouse.x + strip->GetScrollOffset().x + tabs_->GetHeaderScrollPos();
        for (int i = 0; i < strip->GetCount(); ++i) {
            const auto rect = strip->GetItemAt(i)->GetPos();
            if (x >= rect.left && x < rect.right) {
                tabs_->SetItemIndex(page_, i);
                break;
            }
        }
        return true;
    }

private:
    TabView* tabs_;
    TabPage* page_;
    int pressed_x_ = 0;
    bool dragged_ = false;
};

class TabHeader : public HBox {
public:
    TabHeader(TabView* tabs, TabPage* page)
    {
        title = new TabTitle(tabs, page);
        close = new TabButton(true);
        title->SetFixedWidth(DUI_LENGTH_STRETCH);
        title->SetFixedHeight(DUI_LENGTH_STRETCH);
        close->SetFixedWidth(24);
        close->SetFixedHeight(DUI_LENGTH_STRETCH);
        close->SetText(L"\x00D7");
        Add(title);
        Add(close);
        title->AttachClick([tabs, page](EventArgs*) {
            return tabs->SelectItem(tabs->GetItemIndex(page));
        });
        close->AttachClick([tabs, page](EventArgs*) {
            tabs->ClosePage(tabs->GetItemIndex(page));
            return false;
        });
    }
    void SetAppearance(bool active, const std::wstring& accent, const std::wstring& font)
    {
        title->SetFont(font);
        title->SetActive(active, accent);
        close->SetActive(active, accent);
        Invalidate();
    }

    TabButton* title;
    TabButton* close;
};
}

void TabPage::SetTitle(const std::wstring& title)
{
    title_ = title;
    if (owner_) owner_->RefreshHeader(this);
}

void TabPage::SetClosable(bool closable)
{
    closable_ = closable;
    if (owner_) owner_->RefreshHeader(this);
}

void TabPage::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"title") SetTitle(value);
    else if (name == L"closable") SetClosable(value == L"true");
    else VBox::SetAttribute(name, value);
}

TabView::TabView()
{
    header_ = new TabStrip;
    pages_ = new PageTransitionBox;
    header_->SetFixedHeight(42);
    header_->EnableScrollBar(false, true);
    VBox::Add(header_);
    VBox::Add(pages_);
}

TabView::~TabView()
{
    // Externally owned pages can be attached to a different TabView after destruction.
    for (int i = 0; i < GetCount(); ++i) ReleasePage(GetItemAt(i));
}

int TabView::GetCount() const { return pages_->GetCount(); }

TabPage* TabView::GetItemAt(std::size_t index) const
{
    return static_cast<TabPage*>(pages_->GetItemAt(index));
}

int TabView::GetItemIndex(Control* page) const { return pages_->GetItemIndex(page); }
int TabView::GetCurSel() const { return GetItemIndex(selected_); }
bool TabView::IsAutoDestroy() const { return pages_->IsAutoDestroy(); }
void TabView::SetAutoDestroy(bool enabled) { pages_->SetAutoDestroy(enabled); }
bool TabView::IsDelayedDestroy() const { return pages_->IsDelayedDestroy(); }
void TabView::SetDelayedDestroy(bool enabled) { pages_->SetDelayedDestroy(enabled); }

bool TabView::Add(Control* page) { return AddAt(page, GetCount()); }

bool TabView::AddAt(Control* control, std::size_t index)
{
    TabPage* page = dynamic_cast<TabPage*>(control);
    if (!page || page->owner_ || index > static_cast<std::size_t>(GetCount())) return false;
    if (!pages_->AddAt(page, index)) return false;
    auto item = new TabHeader(this, page);
    item->SetFixedWidth(tab_width_);
    header_->AddAt(item, index);
    page->owner_ = this;
    Arrange();
    page->SetVisible_(false);
    RefreshHeader(page);
    if (pending_index_ >= 0 && pending_index_ < GetCount()) {
        int desired = pending_index_;
        pending_index_ = -1;
        SelectPage(desired, false);
    } else if (!selected_) {
        SelectPage(static_cast<int>(index), false);
    } else {
        reveal_ = true;
    }
    return true;
}

void TabView::RefreshHeader(TabPage* page)
{
    auto item = static_cast<TabHeader*>(header_->GetItemAt(GetItemIndex(page)));
    if (!item) return;
    item->title->SetText(page->GetTitle().empty() ? page->GetName() : page->GetTitle());
    item->title->SetToolTipText(item->title->GetText());
    item->close->SetVisible_(page->IsClosable());
    bool active = selected_ == page;
    item->SetBkColor(active ? selected_color_ : L"");
    item->SetAppearance(active, accent_color_, active ? active_font_ : tab_font_);
}

void TabView::NotifySelection(int previous)
{
    if (m_pWindow) m_pWindow->SendNotify(this, kEventSelect, GetCurSel(), previous);
}

bool TabView::SelectItem(int index)
{
    return SelectPage(index, true);
}

bool TabView::SelectPage(int index, bool animate)
{
    TabPage* page = GetItemAt(index);
    if (!page) return false;
    if (selected_ == page) { RevealSelected(); return true; }
    int previous = GetCurSel();
    TabPage* old = selected_;
    selected_ = page;
    using Direction = PageTransitionBox::Direction;
    auto direction = Direction::Immediate;
    if (animate) direction = index > previous ? Direction::FromRight : Direction::FromLeft;
    pages_->SwitchPage(old, page, direction);
    if (old) RefreshHeader(old);
    RefreshHeader(page);
    reveal_ = true;
    RevealSelected();
    NotifySelection(previous);
    return true;
}

bool TabView::ClosePage(std::size_t index)
{
    TabPage* page = GetItemAt(index);
    return page && page->IsClosable() && RemoveAt(index);
}

void TabView::ReleasePage(TabPage* page)
{
    page->owner_ = nullptr;
    if (!pages_->IsAutoDestroy()) {
        page->SetWindow(nullptr, nullptr, false);
        page->SetInternVisible(true);
        page->SetVisible_(true);
    }
}

bool TabView::Remove(Control* page) { return RemoveAt(GetItemIndex(page)); }

bool TabView::RemoveAt(std::size_t index)
{
    TabPage* page = GetItemAt(index);
    if (!page) return false;
    bool active = selected_ == page;
    if (active) pages_->StopTransition();
    ReleasePage(page);
    if (active) selected_ = nullptr;
    header_->RemoveAt(index);
    pages_->RemoveAt(index);
    Arrange();
    if (active && GetCount()) {
        selected_ = GetItemAt((std::min)(static_cast<int>(index), GetCount() - 1));
        selected_->SetVisible_(true);
        RefreshHeader(selected_);
    }
    reveal_ = true;
    if (active) NotifySelection(static_cast<int>(index));
    return true;
}

void TabView::RemoveAll()
{
    int previous = GetCurSel();
    pages_->StopTransition();
    for (int i = 0; i < GetCount(); ++i) ReleasePage(GetItemAt(i));
    selected_ = nullptr;
    pending_index_ = -1;
    header_->RemoveAll();
    pages_->RemoveAll();
    if (previous >= 0) NotifySelection(previous);
}

bool TabView::SetItemIndex(Control* page, std::size_t index)
{
    int old = GetItemIndex(page);
    if (old < 0 || index >= static_cast<std::size_t>(GetCount())) return false;
    header_->SetItemIndex(header_->GetItemAt(old), index);
    pages_->SetItemIndex(page, index);
    Arrange();
    reveal_ = true;
    return true;
}

void TabView::ScrollHeader(int deltaPixels)
{
    reveal_ = false;
    long long target = static_cast<long long>(GetHeaderScrollPos()) + deltaPixels;
    long long limit = header_->GetScrollRange().cx;
    target = (std::max)(0LL, (std::min)(target, limit));
    header_->SetScrollPosX(static_cast<int>(target));
}

int TabView::GetHeaderScrollPos() const { return header_->GetScrollPos().cx; }

void TabView::RevealSelected()
{
    Control* item = header_->GetItemAt(GetCurSel());
    if (!item) return;
    UiRect viewport = header_->GetPos();
    UiRect tab = item->GetPos();
    if (viewport.GetWidth() <= 0 || tab.GetWidth() <= 0) return;
    int scroll = GetHeaderScrollPos();
    if (tab.left < viewport.left + scroll) header_->SetScrollPosX(tab.left - viewport.left);
    else if (tab.right > viewport.right + scroll)
        header_->SetScrollPosX((std::min)(tab.left - viewport.left, tab.right - viewport.right));
}

void TabView::SetPos(UiRect rect)
{
    bool resized = rect.GetWidth() != GetPos().GetWidth();
    VBox::SetPos(rect);
    if (reveal_ || resized) {
        reveal_ = false;
        RevealSelected();
    }
}

void TabView::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (pages_->SetTransitionAttribute(name, value)) return;
    if (name == L"reorderable") SetReorderable(value == L"true");
    else if (name == L"selectedindex") {
        int index = _wtoi(value.c_str());
        pending_index_ = SelectItem(index) ? -1 : index;
    } else if (name == L"tabwidth") {
        tab_width_ = (std::max)(32, _wtoi(value.c_str()));
        for (int i = 0; i < header_->GetCount(); ++i) header_->GetItemAt(i)->SetFixedWidth(tab_width_);
        reveal_ = true;
    } else if (name == L"headerheight") {
        header_->SetFixedHeight((std::max)(16, _wtoi(value.c_str())));
    } else if (name == L"accentcolor" || name == L"tabfont" || name == L"activefont") {
        if (name == L"accentcolor") accent_color_ = value;
        else if (name == L"tabfont") tab_font_ = value;
        else active_font_ = value;
        for (int i = 0; i < GetCount(); ++i) RefreshHeader(GetItemAt(i));
    } else if (name == L"selectedcolor") {
        selected_color_ = value;
        if (selected_) RefreshHeader(selected_);
    } else VBox::SetAttribute(name, value);
}

}
