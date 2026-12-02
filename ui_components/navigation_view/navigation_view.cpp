#include "stdafx.h"
#include "navigation_view.h"
#include "../input_popup.h"

namespace ui {
namespace {
// Keep the selected visual on repeated activation of the current destination.
class NavigationLink : public CheckBox {
public:
    NavigationLink()
    {
        SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SetTextPadding(UiRect(10, 0, 4, 0));
    }
    void Activate() override { Button::Activate(); }
    bool compact = false;

    void PaintText(IRenderContext* render) override
    {
        // In compact mode center the glyph. Keep the expanded XML alignment and padding.
        if (!compact) { CheckBox::PaintText(render); return; }
        auto style = m_uTextStyle;
        auto padding = m_rcTextPadding;
        m_uTextStyle = (style & ~(DT_LEFT | DT_RIGHT)) | DT_CENTER;
        m_rcTextPadding = UiRect();
        CheckBox::PaintText(render);
        m_uTextStyle = style;
        m_rcTextPadding = padding;
    }
};
}

void NavigationPage::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"title") title_ = value;
    else if (name == L"icon") icon_ = value;
    else { VBox::SetAttribute(name, value); return; }
    if (owner_) owner_->RefreshItem(owner_->GetItemIndex(this));
}

NavigationView::NavigationView()
    : pane_(new VBox), back_(new Button), links_(new ScrollableBox(new VLayout)),
      pages_(new PageTransitionBox), back_text_(L"\u8fd4\u56de")
{
    pane_->SetFixedWidth(pane_width_);
    pane_->SetBkColor(input_detail::SkinColor(L"#f1f5f2"));
    pane_->SetAttribute(L"padding", L"6,8,6,8");
    pane_->GetLayout()->SetChildMargin(8);
    back_->SetFixedWidth(DUI_LENGTH_STRETCH);
    back_->SetFixedHeight(34);
    back_->SetText(L"\u2190  " + back_text_);
    back_->SetToolTipText(back_text_);
    back_->SetCursorType(kCursorHand);
    back_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    back_->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(L"#98a69c"));
    back_->SetEnabled(false);
    back_->AttachClick([this](EventArgs*) { GoBack(); return true; });
    links_->GetLayout()->SetChildMargin(4);
    links_->EnableScrollBar(true, false);
    pane_->Add(back_);
    pane_->Add(links_);
    HBox::Add(pane_);
    HBox::Add(pages_);
}

NavigationView::~NavigationView()
{
    for (int i = 0; i < GetCount(); ++i) ReleasePage(GetItemAt(i));
}

NavigationPage* NavigationView::GetItemAt(std::size_t index) const
{
    return static_cast<NavigationPage*>(pages_->GetItemAt(index));
}

bool NavigationView::AddAt(Control* child, std::size_t index)
{
    auto page = dynamic_cast<NavigationPage*>(child);
    if (!page || page->owner_ || index > static_cast<std::size_t>(GetCount())) return false;
    if (!pages_->AddAt(page, index)) return false;
    page->owner_ = this;
    auto item = new NavigationLink;
    item->SetFixedHeight(38);
    item->SetFixedWidth(DUI_LENGTH_STRETCH);
    item->SetBorderRound(CSize(6, 6));
    item->SetCursorType(kCursorHand);
    item->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    item->SetStateColor(kControlStateHot, input_detail::SkinColor(L"#e6ede8"));
    item->SetSelectedStateColor(kControlStateNormal, input_detail::SkinColor(L"#d5e9de"));
    item->SetSelectedTextColor(input_detail::SkinColor(input_detail::kAccent));
    if (!item_class_.empty()) input_detail::SetPartClass(item, this, item_class_);
    item->AttachClick([this, page](EventArgs*) { SelectItem(GetItemIndex(page)); return true; });
    links_->AddAt(item, index);
    page->SetVisible_(false);
    RefreshItem(static_cast<int>(index));
    if (pending_index_ >= 0 && pending_index_ < GetCount()) {
        page = GetItemAt(pending_index_);
        pending_index_ = -1;
        ShowPage(page, GetCurSel());
    } else if (!selected_) {
        ShowPage(page, -1);
    }
    return true;
}

void NavigationView::RefreshItem(int index)
{
    auto page = GetItemAt(index);
    auto item = static_cast<NavigationLink*>(links_->GetItemAt(index));
    if (!page || !item) return;
    const auto& title = page->title_.empty() ? page->GetName() : page->title_;
    const auto& icon = page->icon_;
    item->compact = compact_;
    item->SetText(compact_ ? (icon.empty() ? title.substr(0, 1) : icon)
                           : (icon.empty() ? title : icon + L"   " + title));
    item->SetToolTipText(title);
    item->Selected(selected_ == page, false);
}

void NavigationView::ShowPage(NavigationPage* page, int previous, Direction direction)
{
    auto old = selected_;
    selected_ = page;
    pages_->SwitchPage(old, page, direction);
    if (old && old != page) RefreshItem(GetItemIndex(old));
    if (page) RefreshItem(GetCurSel());
    back_->SetEnabled(IsEnabled() && CanGoBack());
    if (GetWindow()) GetWindow()->SendNotify(this, kEventSelect, GetCurSel(), previous);
}

bool NavigationView::SelectItem(int index)
{
    auto page = GetItemAt(index);
    if (!page) return false;
    pending_index_ = -1;
    if (selected_ != page) {
        if (selected_) history_.push_back(selected_);
        ShowPage(page, GetCurSel(), Direction::FromRight);
    }
    return true;
}

bool NavigationView::GoBack()
{
    if (!CanGoBack()) return false;
    auto page = history_.back();
    history_.pop_back();
    ShowPage(page, GetCurSel(), Direction::FromLeft);
    return true;
}

void NavigationView::ReleasePage(NavigationPage* page)
{
    page->owner_ = nullptr;
    if (!pages_->IsAutoDestroy()) {
        page->SetWindow(nullptr, nullptr, false);
        page->SetInternVisible(true);
        page->SetVisible_(true);
    }
}

bool NavigationView::RemoveAt(std::size_t index)
{
    auto page = GetItemAt(index);
    if (!page) return false;
    bool active = selected_ == page;
    if (active) pages_->StopTransition();
    history_.erase(std::remove(history_.begin(), history_.end(), page), history_.end());
    if (active) selected_ = nullptr;
    ReleasePage(page);
    links_->RemoveAt(index);
    pages_->RemoveAt(index);
    back_->SetEnabled(IsEnabled() && CanGoBack());
    if (active) {
        NavigationPage* next = nullptr;
        if (CanGoBack()) {
            next = history_.back();
            history_.pop_back();
        } else if (GetCount()) {
            next = GetItemAt((std::min)(static_cast<int>(index), GetCount() - 1));
        }
        ShowPage(next, static_cast<int>(index));
    }
    return true;
}

void NavigationView::RemoveAll()
{
    int previous = GetCurSel();
    pages_->StopTransition();
    for (int i = 0; i < GetCount(); ++i) ReleasePage(GetItemAt(i));
    history_.clear();
    pending_index_ = -1;
    selected_ = nullptr;
    links_->RemoveAll();
    pages_->RemoveAll();
    back_->SetEnabled(false);
    if (previous >= 0 && GetWindow()) GetWindow()->SendNotify(this, kEventSelect, -1, previous);
}

bool NavigationView::SetItemIndex(Control* page, std::size_t index)
{
    const int old = GetItemIndex(page);
    if (!pages_->SetItemIndex(page, index)) return false;
    return links_->SetItemIndex(links_->GetItemAt(old), index);
}

void NavigationView::RefreshPane(int availableWidth)
{
    bool compact = availableWidth > 0 && availableWidth < input_detail::Scaled(threshold_);
    pane_->SetFixedWidth(compact ? compact_width_ : pane_width_, false);
    if (compact_ == compact) return;
    compact_ = compact;
    back_->SetText(compact ? L"\u2190" : L"\u2190  " + back_text_);
    for (int i = 0; i < GetCount(); ++i) RefreshItem(i);
}

void NavigationView::SetPos(UiRect rect)
{
    RefreshPane(rect.GetWidth());
    HBox::SetPos(rect);
}

void NavigationView::SetEnabled(bool enabled)
{
    HBox::SetEnabled(enabled);
    back_->SetEnabled(enabled && CanGoBack());
}

void NavigationView::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (pages_->SetTransitionAttribute(name, value)) return;
    if (name == L"selectedindex") {
        const int index = _wtoi(value.c_str());
        if (!SelectItem(index)) pending_index_ = index;
    } else if (name == L"panewidth" || name == L"compactwidth" || name == L"compactthreshold") {
        int size = (std::max)(0, _wtoi(value.c_str()));
        if (name == L"panewidth") pane_width_ = size;
        else if (name == L"compactwidth") compact_width_ = size;
        else threshold_ = size;
        RefreshPane(GetPos().GetWidth());
        Arrange();
    } else if (name == L"paneclass") input_detail::SetPartClass(pane_, this, value);
    else if (name == L"contentclass") input_detail::SetPartClass(pages_, this, value);
    else if (name == L"backbuttonclass") input_detail::SetPartClass(back_, this, value);
    else if (name == L"itemclass") {
        item_class_ = value;
        for (int i = 0; i < links_->GetCount(); ++i)
            input_detail::SetPartClass(links_->GetItemAt(i), this, value);
    } else if (name == L"showback") back_->SetVisible_(value == L"true");
    else if (name == L"backtext") {
        back_text_ = value;
        back_->SetText(compact_ ? L"\u2190" : L"\u2190  " + value);
        back_->SetToolTipText(value);
    } else HBox::SetAttribute(name, value);
}

} // namespace ui
