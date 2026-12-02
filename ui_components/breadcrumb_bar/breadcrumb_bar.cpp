#include "stdafx.h"
#include "breadcrumb_bar.h"
#include "../input_popup.h"
#include <set>

namespace ui {
namespace {

class PathButton : public Button {
public:
    PathButton() {
        SetCursorType(kCursorHand);
        SetFixedWidth(DUI_LENGTH_AUTO);
        SetTextPadding(UiRect(7, 0, 7, 0));
        SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
        SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
        SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
        SetStateColor(kControlStatePushed, input_detail::SkinColor(L"#d1e6db"));
        SetBorderRound(CSize(5, 5));
    }
    void OnKey(const EventCallback& callback) { OnEvent[kEventKeyDown] += callback; }
    void PaintBorder(IRenderContext* render) override {
        Button::PaintBorder(render);
        if (IsEnabled() && IsFocused()) {
            UiRect rect = GetPos();
            const int inset = input_detail::Scaled(1);
            rect.Deflate(inset, inset);
            render->DrawRoundRect(rect, GetBorderRound(), inset,
                                  GlobalManager::GetTextColor(GetStateTextColor(kControlStateNormal)));
        }
    }
};

// Include external margins and the inter-control gap so a skin can change padding and fonts.
int WidthWithGap(Label* part, int gap)
{
    int width = part->GetFixedWidth();
    if (width < 0) {
        const auto padding = part->GetTextPadding();
        auto render = part->GetWindow()->GetRenderContext();
        width = render->MeasureText(part->GetText(), part->GetFont(), DT_SINGLELINE).GetWidth()
                + padding.left + padding.right;
    }
    width = (std::max)(part->GetMinWidth(), (std::min)(part->GetMaxWidth(), width));
    return width + part->GetMargin().left + part->GetMargin().right + gap;
}

} // namespace

BreadcrumbBar::BreadcrumbBar()
{
    SetFixedHeight(32);
}

bool BreadcrumbBar::SetItems(const std::vector<Item>& items)
{
    std::set<std::wstring> keys;
    for (const auto& item : items)
        if (item.key.empty() || item.label.empty() || !keys.insert(item.key).second) return false;
    items_ = items;
    Rebuild();
    return true;
}

void BreadcrumbBar::Rebuild()
{
    menu_.Close();
    HBox::RemoveAll();
    crumbs_.clear();
    separators_.clear();
    overflow_ = nullptr;
    overflow_separator_ = nullptr;
    hidden_begin_ = hidden_end_ = 0;

    auto add_separator = [this]() {
        auto part = new Label;
        part->SetFixedWidth(DUI_LENGTH_AUTO);
        part->SetMouseEnabled(false);
        part->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        part->SetTextPadding(UiRect(2, 0, 2, 0));
        part->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
        if (!separator_class_.empty()) input_detail::SetPartClass(part, this, separator_class_);
        part->SetText(separator_);
        Add(part);
        return part;
    };
    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        Label* part;
        if (i + 1 == items_.size()) {
            part = new Label;
            part->SetMouseEnabled(false);
            part->SetFixedWidth(DUI_LENGTH_STRETCH);
            part->SetTextPadding(UiRect(7, 0, 7, 0));
            part->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            part->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
            if (!current_class_.empty()) input_detail::SetPartClass(part, this, current_class_);
        } else {
            auto button = new PathButton;
            button->SetMaxWidth(max_item_width_);
            if (!item_class_.empty()) input_detail::SetPartClass(button, this, item_class_);
            button->SetToolTipText(item.label);
            const std::wstring key = item.key;
            button->AttachClick([this, key](EventArgs*) { Navigate(key); return false; });
            part = button;
        }
        part->SetText(item.label);
        part->SetEnabled(IsEnabled());
        Add(part);
        crumbs_.push_back(part);
        if (i + 1 == items_.size()) break;
        separators_.push_back(add_separator());
        if (i != 0) continue;

        auto more = new PathButton;
        more->SetFixedWidth(32);
        more->SetText(L"\u2026");
        if (!overflow_class_.empty()) input_detail::SetPartClass(more, this, overflow_class_);
        more->SetEnabled(IsEnabled());
        more->SetVisible_(false);
        more->AttachButtonDown([this](EventArgs*) { menu_open_on_press_ = menu_.IsOpen(); return true; });
        more->AttachClick([this](EventArgs*) {
            const bool dismiss = menu_open_on_press_ || menu_.IsOpen();
            menu_open_on_press_ = false;
            if (dismiss) menu_.Close(); else OpenOverflow();
            return false;
        });
        more->OnKey([this](EventArgs* e) {
            if (e->wParam != VK_DOWN) return true;
            OpenOverflow();
            return false;
        });
        overflow_ = more;
        Add(more);
        overflow_separator_ = add_separator();
        overflow_separator_->SetVisible_(false);
    }
    ArrangeAncestor();
}

void BreadcrumbBar::SetPos(UiRect rect)
{
    if (overflow_ && GetWindow() && GetWindow()->GetRenderContext()) {
        const auto padding = GetLayout()->GetPadding();
        const int gap = GetLayout()->GetChildMargin();
        const int available = rect.GetWidth() - padding.left - padding.right + gap;
        std::vector<int> widths;
        int needed = WidthWithGap(crumbs_.back(), gap);
        for (size_t i = 0; i < separators_.size(); ++i) {
            widths.push_back(WidthWithGap(crumbs_[i], gap) + WidthWithGap(separators_[i], gap));
            needed += widths.back();
        }
        size_t first = 0, last = 0;
        if (needed > available) {
            needed += WidthWithGap(overflow_, gap) + WidthWithGap(overflow_separator_, gap);
            // Preserve the root and the nearest ancestors if they fit. On a very narrow
            // surface keep only the overflow menu and the (ellipsized) current location.
            first = last = 1;
            while (needed > available && last < widths.size()) needed -= widths[last++];
            if (needed > available) first = 0;
        }
        if (first != hidden_begin_ || last != hidden_end_) menu_.Close();
        hidden_begin_ = first;
        hidden_end_ = last;
        for (size_t i = 0; i < separators_.size(); ++i) {
            const bool show = i < first || i >= last;
            crumbs_[i]->SetVisible_(show);
            separators_[i]->SetVisible_(show);
        }
        overflow_->SetVisible_(last > first);
        overflow_separator_->SetVisible_(last > first);
    }
    HBox::SetPos(rect);
}

bool BreadcrumbBar::OpenOverflow()
{
    if (menu_.IsOpen()) return true;
    if (!IsEnabled() || !IsVisible() || !overflow_ || hidden_begin_ == hidden_end_) return false;
    auto content = menu_.GetContent();
    content->RemoveAll();
    auto list = new ListBox;
    list->EnableScrollBar(true);
    list->SetAttribute(L"padding", L"4,4,4,4");
    content->Add(list);
    int height = 10;
    for (size_t i = hidden_begin_; i < hidden_end_; ++i) {
        const auto& item = items_[i];
        auto row = new PathButton;
        row->SetFixedWidth(DUI_LENGTH_STRETCH);
        row->SetFixedHeight(32);
        row->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (!menu_item_class_.empty()) input_detail::SetPartClass(row, this, menu_item_class_);
        row->SetText(item.label);
        row->SetToolTipText(item.label);
        const std::wstring key = item.key;
        row->AttachClick([this, key](EventArgs*) { Navigate(key); return false; });
        const int index = list->GetCount();
        row->OnKey([list, index](EventArgs* e) {
            int target = index;
            switch (e->wParam) {
            case VK_UP: target = (index + list->GetCount() - 1) % list->GetCount(); break;
            case VK_DOWN: target = (index + 1) % list->GetCount(); break;
            case VK_HOME: target = 0; break;
            case VK_END: target = list->GetCount() - 1; break;
            default: return true;
            }
            auto item = list->GetItemAt(target);
            item->SetFocus();
            list->EnsureVisible(item->GetPos());
            return false;
        });
        list->Add(row);
        if (index < 8)
            height += ::MulDiv(row->GetFixedHeight(), 100, DpiManager::GetInstance()->GetScale());
    }
    menu_.SetPopupSize((std::max)(144, max_item_width_), height);
    if (!menu_.ShowAt(overflow_)) return false;
    list->GetItemAt(0)->SetFocus();
    return true;
}

void BreadcrumbBar::Navigate(const std::wstring& key)
{
    if (!IsEnabled() || !IsVisible()) return;
    auto callback = navigate_;
    const std::wstring target = key;
    auto life = GetWeakFlag();
    menu_.Close();
    if (!life.expired() && callback) callback(target);
}

void BreadcrumbBar::SetEnabled(bool enabled)
{
    if (!enabled) menu_.Close();
    HBox::SetEnabled(enabled);
}

void BreadcrumbBar::SetVisible_(bool visible)
{
    if (!visible) menu_.Close();
    HBox::SetVisible_(visible);
}

void BreadcrumbBar::SetInternVisible(bool visible)
{
    if (!visible) menu_.Close();
    HBox::SetInternVisible(visible);
}

void BreadcrumbBar::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"items") {
        std::vector<Item> items;
        for (const auto& entry : StringHelper::Split(value, L"|")) {
            const auto split = entry.find(L'=');
            if (split == std::wstring::npos) return;
            items.push_back({entry.substr(0, split), entry.substr(split + 1)});
        }
        SetItems(items);
        return;
    }
    if (name == L"itemclass") item_class_ = value;
    else if (name == L"currentclass") current_class_ = value;
    else if (name == L"separatorclass") separator_class_ = value;
    else if (name == L"overflowclass") overflow_class_ = value;
    else if (name == L"menuitemclass") menu_item_class_ = value;
    else if (name == L"separator") separator_ = value;
    else if (name == L"maxitemwidth") max_item_width_ = (std::max)(1, _wtoi(value.c_str()));
    else { HBox::SetAttribute(name, value); return; }
    Rebuild();
}

void BreadcrumbBar::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

} // namespace ui
