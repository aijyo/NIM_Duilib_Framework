#include "stdafx.h"
#include "auto_suggest_box.h"
#include "../input_popup.h"
#include <unordered_set>

namespace ui {
namespace {

// Selection marks the keyboard highlight. A click always submits, including on
// the highlighted row, without toggling its state before the popup closes.
class SuggestionRow : public CheckBox {
public:
    void Activate() override { Button::Activate(); }
    int index = -1;
};

int LogicalPixels(int value)
{
    return ::MulDiv(value, 100, DpiManager::GetInstance()->GetScale());
}

} // namespace

class AutoSuggestBox::SuggestionLayout : public VLayout {
public:
    explicit SuggestionLayout(AutoSuggestBox& owner) : owner_(owner) {}

    CSize ArrangeChild(const std::vector<Control*>& rows, UiRect rc) override {
        const int total = static_cast<int>(owner_.items_.size());
        if (rows.empty() || total < static_cast<int>(rows.size())) return CSize(0, 0);
        const int stride = owner_.row_stride_;
        const int first = (std::min<int>)(owner_.rows_->GetScrollPos().cy / stride,
                                     total - static_cast<int>(rows.size()));
        for (int slot = 0; slot < static_cast<int>(rows.size()); ++slot) {
            auto row = static_cast<SuggestionRow*>(rows[slot]);
            row->index = first + slot;
            row->SetText(owner_.items_[row->index].label);
            if (row->IsSelected() != (row->index == owner_.highlighted_))
                row->Selected(row->index == owner_.highlighted_);
        }
        rc.Offset(0, first * stride);
        CSize size = VLayout::ArrangeChild(rows, rc);
        size.cy = total * stride - GetChildMargin();
        return size;
    }
private:
    AutoSuggestBox& owner_;
};

AutoSuggestBox::AutoSuggestBox()
    : row_layout_(new SuggestionLayout(*this)), rows_(new ListBox(row_layout_)), popup_(false)
{
    rows_->SetAttribute(L"padding", L"4,4,4,4");
    rows_->EnableScrollBar(true);
    rows_->SetScrollSelect(false);
    rows_->AttachScrollChange([this](EventArgs*) {
        rows_->SetPos(rows_->GetPos());
        return true;
    });
    popup_.Add(rows_);
    popup_.AttachClosed([this] { pending_ = 0; highlighted_ = -1; });
    GetEditor()->AttachAllEvents([this](EventArgs* event) { return HandleEditorEvent(event); });
}

AutoSuggestBox::~AutoSuggestBox()
{
    if (owner_) ::RemoveWindowSubclass(owner_, OwnerProc, reinterpret_cast<UINT_PTR>(this));
}

void AutoSuggestBox::SetQueryCallback(QueryCallback callback)
{
    CloseDropDown();
    query_ = std::move(callback);
}

void AutoSuggestBox::CloseDropDown()
{
    pending_ = 0;
    highlighted_ = -1;
    open_direction_ = 0;
    popup_.Close();
}

bool AutoSuggestBox::CanQuery() const
{
    auto window = GetWindow();
    return query_ && window && IsVisible() && IsEnabled() && !IsComposing() &&
        GetText().size() >= static_cast<size_t>(min_query_length_) &&
        window->GetFocus() == GetEditor() && ::GetFocus() == window->GetHWND();
}

void AutoSuggestBox::OnQueryUpdated(bool notify)
{
    CloseDropDown();
    // A text-change handler can set another query or destroy the control.
    const auto revision = ++generation_;
    auto live = GetWeakFlag();
    SearchBox::OnQueryUpdated(notify);
    if (!live.expired() && notify && generation_ == revision) RequestSuggestions();
}

void AutoSuggestBox::RequestSuggestions()
{
    if (!CanQuery()) return;
    HWND owner = GetWindow()->GetHWND();
    if (owner != owner_) {
        if (owner_) ::RemoveWindowSubclass(owner_, OwnerProc, reinterpret_cast<UINT_PTR>(this));
        owner_ = nullptr;
        if (!::SetWindowSubclass(owner, OwnerProc, reinterpret_cast<UINT_PTR>(this),
                                 reinterpret_cast<DWORD_PTR>(this))) return;
        owner_ = owner;
    }
    pending_ = ++generation_;
    // Copies keep both arguments and the callable valid during a reentrant callback.
    auto callback = query_;
    const std::wstring text = GetText();
    callback(pending_, text);
}

bool AutoSuggestBox::SetSuggestions(RequestId request, const std::vector<Item>& suggestions)
{
    if (!request || request != pending_ || !CanQuery()) return false;
    if (suggestions.size() > INT_MAX) return false;
    std::unordered_set<std::wstring> keys;
    keys.reserve(suggestions.size());
    for (const auto& item : suggestions)
        if (item.key.empty() || !keys.insert(item.key).second) return false;

    rows_->SetScrollPosY(0);
    pending_ = 0;
    highlighted_ = -1;
    const int direction = open_direction_;
    open_direction_ = 0;
    items_ = suggestions;
    if (rebuild_rows_ || items_.empty()) {
        rows_->RemoveAll();
        rebuild_rows_ = false;
    }
    if (items_.empty()) { popup_.Close(); return true; }

    if (!popup_class_.empty()) input_detail::SetPartClass(rows_, this, popup_class_);
    if (!rows_->GetCount()) AddSuggestionRow();
    auto first = rows_->GetItemAt(0);
    const auto margin = first->GetMargin();
    const auto padding = row_layout_->GetPadding();
    const int gap = row_layout_->GetChildMargin();
    const int rowHeight = (std::max)(1, first->GetFixedHeight());
    row_stride_ = (std::max)(1L, rowHeight + margin.top + margin.bottom + gap);
    const int total = static_cast<int>(items_.size());
    if (total > INT_MAX / row_stride_) {
        items_.clear();
        rows_->RemoveAll();
        popup_.Close();
        return false;
    }
    const int monitorHeight = input_detail::PopupRect(this, 1, INT_MAX).GetHeight();
    const int visible = (std::min)((std::min)(total, max_visible_), monitorHeight / row_stride_ + 1);
    const int poolSize = visible < total ? visible + 1 : visible;
    while (rows_->GetCount() < poolSize) AddSuggestionRow();
    while (rows_->GetCount() > poolSize) rows_->RemoveAt(rows_->GetCount() - 1);

    const int height = LogicalPixels(padding.top + padding.bottom + visible * row_stride_ - gap) + 2;
    const int width = popup_width_ > 0 ? popup_width_ : LogicalPixels(GetPos().GetWidth());
    popup_.SetPopupSize((std::max)(1, width), height);
    if (!popup_.ShowAt(this)) return false;
    rows_->SetPos(rows_->GetPos());
    if (direction != 0) Highlight(direction > 0 ? 0 : total - 1);
    return true;
}

void AutoSuggestBox::AddSuggestionRow()
{
    auto row = new SuggestionRow;
    row->SetFixedHeight(item_height_);
    row->SetTextPadding(UiRect(9, 0, 9, 0));
    row->SetTextStyle(DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
    row->SetBorderRound(CSize(4, 4));
    row->SetStateTextColor(kControlStateNormal, input_detail::kInk);
    row->SetStateColor(kControlStateHot, input_detail::kMist);
    row->SetSelectedStateColor(kControlStateNormal, input_detail::kMist);
    row->SetSelectedTextColor(input_detail::kAccent);
    if (!row_class_.empty()) input_detail::SetPartClass(row, this, row_class_);
    row->AttachClick([this, row](EventArgs*) { Submit(row->index); return true; });
    rows_->Add(row);
}

void AutoSuggestBox::Highlight(int row)
{
    highlighted_ = row;
    ::UpdateWindow(popup_.GetPopupHWND());
    UiRect target = rows_->GetPos();
    target.top += row_layout_->GetPadding().top + row * row_stride_;
    target.bottom = target.top + row_stride_ - row_layout_->GetChildMargin();
    rows_->EnsureVisible(target);
    rows_->SetPos(rows_->GetPos());
}

void AutoSuggestBox::Submit(int row)
{
    const bool chose = popup_.IsOpen() && row >= 0 && row < static_cast<int>(items_.size());
    const Item item = chose ? items_[row] : Item{L"", GetText()};
    CloseDropDown();
    if (chose) {
        SetText(item.label, false);
        const long end = GetEditor()->GetTextLength();
        GetEditor()->SetSel(end, end);
    }
    auto callback = submit_;
    auto live = GetWeakFlag();
    if (callback) callback(item.label, item.key);
    if (!live.expired() && GetWindow()) GetWindow()->SendNotify(this, kEventReturn);
}

bool AutoSuggestBox::HandleEditorEvent(EventArgs* event)
{
    if (event->Type == kEventImeStartComposition || event->Type == kEventKillFocus) CloseDropDown();
    if (event->Type == kEventChar && event->wParam == VK_ESCAPE && !IsComposing()) return false;
    if (event->Type != kEventKeyDown || IsComposing()) return true;
    switch (event->wParam) {
    case VK_ESCAPE:
        if (!pending_ && !popup_.IsOpen()) return true;
        CloseDropDown();
        return false;
    case VK_RETURN:
        Submit(highlighted_);
        return false;
    case VK_DOWN:
    case VK_UP: {
        if (!popup_.IsOpen()) {
            if (!CanQuery()) return true;
            open_direction_ = event->wParam == VK_DOWN ? 1 : -1;
            if (!pending_) RequestSuggestions();
            return false;
        }
        const int last = static_cast<int>(items_.size()) - 1;
        int next = event->wParam == VK_DOWN ? (std::min)(last, highlighted_ + 1) :
                   (highlighted_ < 0 ? last : (std::max)(0, highlighted_ - 1));
        if (next >= 0) Highlight(next);
        return false;
    }
    default: return true;
    }
}

LRESULT CALLBACK AutoSuggestBox::OwnerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                           UINT_PTR id, DWORD_PTR data)
{
    auto self = reinterpret_cast<AutoSuggestBox*>(data);
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) ||
        (msg == WM_SHOWWINDOW && !wp) || (msg == WM_SIZE && wp == SIZE_MINIMIZED)) {
        self->CloseDropDown();
    } else if (msg == WM_NCDESTROY) {
        self->owner_ = nullptr;
        self->pending_ = 0;
        ::RemoveWindowSubclass(hwnd, OwnerProc, id);
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

void AutoSuggestBox::SetVisible(bool visible)
{
    if (!visible) CloseDropDown();
    SearchBox::SetVisible(visible);
}

void AutoSuggestBox::SetInternVisible(bool visible)
{
    if (!visible) CloseDropDown();
    SearchBox::SetInternVisible(visible);
}

void AutoSuggestBox::SetEnabled(bool enabled)
{
    if (!enabled) CloseDropDown();
    SearchBox::SetEnabled(enabled);
}

void AutoSuggestBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    const int number = _wtoi(value.c_str());
    if (name == L"itemclass") { row_class_ = value; rebuild_rows_ = true; }
    else if (name == L"popupclass") popup_class_ = value;
    else if (name == L"itemheight") { if (number > 0 && item_height_ != number) { item_height_ = number; rebuild_rows_ = true; } }
    else if (name == L"maxvisible") { if (number > 0) max_visible_ = number; }
    else if (name == L"minquerylength") min_query_length_ = (std::max)(0, number);
    else if (name == L"popupwidth") popup_width_ = (std::max)(0, number);
    else SearchBox::SetAttribute(name, value);
}

} // namespace ui
