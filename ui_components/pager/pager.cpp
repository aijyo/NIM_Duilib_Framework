#include "stdafx.h"
#include "pager.h"
#include "../input_popup.h"
#include <algorithm>
#include <cerrno>
#include <climits>

namespace ui {
namespace {
int PageCount(int total, int size)
{
    return total == 0 ? 0 : 1 + (total - 1) / size;
}

bool ReadNumber(const std::wstring& value, int& number)
{
    const std::wstring text = nbase::StringTrim(value.c_str());
    wchar_t* end = nullptr;
    errno = 0;
    long parsed = std::wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end || parsed < 0 || errno == ERANGE) return false;
    number = static_cast<int>(parsed);
    return true;
}

std::wstring ReplaceNumber(std::wstring text, const std::wstring& token, int number)
{
    const std::wstring value = std::to_wstring(number);
    for (size_t pos = text.find(token); pos != std::wstring::npos; pos = text.find(token, pos + value.size()))
        text.replace(pos, token.size(), value);
    return text;
}

void StyleButton(Button* button, int width)
{
    button->SetFixedWidth(width);
    button->SetFixedHeight(28);
    button->SetAttribute(L"valign", L"center");
    button->SetBorderRound(CSize(4, 4));
    button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    button->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(L"#89978e"));
    button->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    button->SetStateColor(kControlStatePushed, input_detail::SkinColor(L"#cee5d8"));
    button->SetAttribute(L"cursortype", L"hand");
}
} // namespace

Pager::Pager() : summary_(new Label), previous_(new Button), next_(new Button), size_button_(new Button)
{
    SetFixedHeight(34);
    SetAttribute(L"childmargin", L"4");
    summary_->SetFixedWidth(DUI_LENGTH_STRETCH);
    summary_->SetFixedHeight(DUI_LENGTH_STRETCH);
    summary_->SetTextStyle(DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    summary_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
    summary_->SetMouseEnabled(false);
    StyleButton(previous_, 58);
    StyleButton(next_, 58);
    StyleButton(size_button_, 104);
    size_button_->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMist));
    previous_->SetText(L"上一页");
    next_->SetText(L"下一页");
    Add(summary_);
    Add(size_button_);
    Add(previous_);
    Add(next_);
    previous_->AttachClick([this](EventArgs*) { RequestPage(page_ - 1, page_size_); return true; });
    next_->AttachClick([this](EventArgs*) {
        if (page_ < GetPageCount()) RequestPage(page_ + 1, page_size_);
        return true;
    });
    size_button_->AttachClick([this](EventArgs*) { OpenSizes(); return true; });
    Refresh();
}

int Pager::GetPageCount() const { return PageCount(total_, page_size_); }

void Pager::SetState(int total, int page, int pageSize)
{
    if (total < 0 || pageSize < 1 || page < 0) return;
    ++state_revision_;
    total_ = total;
    page_size_ = pageSize;
    requested_page_ = page;
    page_ = (std::min)(GetPageCount(), (std::max)(1, page));
    Refresh();
}

void Pager::SetPageSizes(const std::vector<int>& sizes)
{
    std::vector<int> distinct;
    for (int size : sizes) {
        if (size <= 0) return;
        if (std::find(distinct.begin(), distinct.end(), size) == distinct.end()) distinct.push_back(size);
    }
    menu_.Close();
    sizes_.swap(distinct);
    Refresh();
}

bool Pager::RequestPage(int page, int pageSize)
{
    if (!IsEnabled() || pageSize < 1 || page < 0) return false;
    const int target = (std::min)(PageCount(total_, pageSize), (std::max)(1, page));
    if (target == page_ && pageSize == page_size_) return true;
    const auto revision = state_revision_;
    const auto alive = GetWeakFlag();
    const auto request = request_;
    if (request && !request(target, pageSize)) return false;
    // A synchronous provider can replace the total/page (e.g. deletion on the server).
    if (!alive.expired() && revision == state_revision_) SetState(total_, target, pageSize);
    return true;
}

void Pager::Refresh()
{
    std::wstring summary = ReplaceNumber(summary_format_, L"{page}", page_);
    summary = ReplaceNumber(summary, L"{pages}", GetPageCount());
    summary_->SetText(ReplaceNumber(summary, L"{total}", total_));
    size_button_->SetText(ReplaceNumber(size_format_, L"{size}", page_size_) + L"  ▾");
    size_button_->SetEnabled(IsEnabled() && !sizes_.empty());
    previous_->SetEnabled(IsEnabled() && page_ > 1);
    next_->SetEnabled(IsEnabled() && page_ < GetPageCount());
}

void Pager::OpenSizes()
{
    if (menu_.IsOpen()) { menu_.Close(); return; }
    if (sizes_.empty() || !IsEnabled()) return;
    auto content = menu_.GetContent();
    content->RemoveAll();
    auto rows = new ListBox;
    rows->EnableScrollBar(true);
    rows->SetAttribute(L"padding", L"3,3,3,3");
    content->Add(rows);
    Button* current = nullptr;
    for (int size : sizes_) {
        auto choice = new Button;
        StyleButton(choice, DUI_LENGTH_STRETCH);
        choice->SetText(ReplaceNumber(size_format_, L"{size}", size));
        if (size == page_size_) {
            current = choice;
            choice->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMist));
        }
        if (!item_class_.empty()) input_detail::SetPartClass(choice, this, item_class_);
        choice->AttachClick([this, size](EventArgs*) {
            const auto alive = GetWeakFlag();
            menu_.Close();
            if (!alive.expired() && size != page_size_) RequestPage(1, size);
            return true;
        });
        rows->Add(choice);
    }
    const int width = MulDiv(size_button_->GetWidth(), 100, DpiManager::GetInstance()->GetScale());
    int height = 8;
    const size_t shown = (std::min)(static_cast<size_t>(7), sizes_.size());
    for (size_t i = 0; i < shown; ++i)
        height += MulDiv(rows->GetItemAt(i)->GetFixedHeight(), 100, DpiManager::GetInstance()->GetScale());
    menu_.SetPopupSize((std::max)(108, width), height);
    if (menu_.ShowAt(size_button_) && current) current->SetFocus();
}

void Pager::SetEnabled(bool enabled)
{
    if (!enabled) menu_.Close();
    HBox::SetEnabled(enabled);
    Refresh();
}

void Pager::SetVisible_(bool visible)
{
    if (!visible) menu_.Close();
    HBox::SetVisible_(visible);
}

void Pager::SetInternVisible(bool visible)
{
    if (!visible) menu_.Close();
    HBox::SetInternVisible(visible);
}

void Pager::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    int number = 0;
    if (name == L"total") {
        if (ReadNumber(value, number)) SetState(number, requested_page_, page_size_);
    } else if (name == L"page") {
        if (ReadNumber(value, number)) SetState(total_, number, page_size_);
    } else if (name == L"pagesize") {
        if (ReadNumber(value, number) && number > 0) SetState(total_, requested_page_, number);
    } else if (name == L"pagesizes") {
        std::vector<int> sizes;
        for (const auto& part : StringHelper::Split(value, L",")) {
            if (!ReadNumber(part, number) || number < 1) return;
            sizes.push_back(number);
        }
        SetPageSizes(sizes);
    } else if (name == L"buttonclass") {
        input_detail::SetPartClass(previous_, this, value);
        input_detail::SetPartClass(next_, this, value);
    } else if (name == L"sizeclass") input_detail::SetPartClass(size_button_, this, value);
    else if (name == L"summaryclass") input_detail::SetPartClass(summary_, this, value);
    else if (name == L"itemclass") item_class_ = value;
    else if (name == L"previoustext") previous_->SetText(value);
    else if (name == L"nexttext") next_->SetText(value);
    else if (name == L"summaryformat") { summary_format_ = value; Refresh(); }
    else if (name == L"sizeformat") { size_format_ = value; Refresh(); }
    else HBox::SetAttribute(name, value);
}

} // namespace ui
