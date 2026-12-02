#include "stdafx.h"
#include "search_combo.h"
#include "../input_popup.h"

namespace ui {

class SearchComboBox::Editor : public RichEdit {
public:
    explicit Editor(SearchComboBox* owner) : owner_(owner) {}
    bool composing = false;

    void HandleMessage(EventArgs& event) override {
        if (event.Type == kEventImeStartComposition) {
            composing = true;
            owner_->CloseDropDown();
        }
        if (event.Type == kEventImeEndComposition) {
            RichEdit::HandleMessage(event);
            composing = false;
            owner_->OnEditChanged();
            return;
        }
        RichEdit::HandleMessage(event);
    }
    void OnKeyDown(EventArgs& event) override {
        if (composing || !owner_->HandleKey(event.wParam)) RichEdit::OnKeyDown(event);
    }
    void OnChar(EventArgs& event) override {
        if (!composing && (event.wParam == VK_RETURN || event.wParam == VK_ESCAPE)) return;
        RichEdit::OnChar(event);
    }
private:
    SearchComboBox* owner_;
};

SearchComboBox::SearchComboBox() : edit_(new Editor(this)), arrow_(new input_detail::ChevronButton(input_detail::ChevronButton::Down))
{
    input_detail::ConfigureField(edit_, arrow_, this);
    row_highlight_ = input_detail::SkinColor(input_detail::kMist);
    row_text_ = input_detail::SkinColor(input_detail::kInk);
    row_background_ = input_detail::SkinColor(input_detail::kSurface);
    edit_->AttachTextChange([this](EventArgs*) { return OnEditChanged(); });
    edit_->AttachKillFocus([this](EventArgs*) { CloseDropDown(); RestoreSelection(); return true; });
    arrow_->AttachClick([this](EventArgs*) { OpenDropDown(); return true; });
}

SearchComboBox::~SearchComboBox() { CloseDropDown(); }
RichEdit* SearchComboBox::GetEditor() const { return edit_; }

void SearchComboBox::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

void SearchComboBox::SetItems(const std::vector<std::wstring>& items)
{
    CloseDropDown();
    items_ = items;
    const int initial = initial_selection_;
    SelectItem(initial >= 0 && initial < static_cast<int>(items_.size()) ? initial : -1, false);
    if (!GetParent()) initial_selection_ = initial;
}

std::vector<int> SearchComboBox::FindMatches(const std::wstring& query) const
{
    std::vector<int> result;
    for (size_t i = 0; i < items_.size(); ++i) {
        const std::wstring& item = items_[i];
        if (query.empty()) { result.push_back(static_cast<int>(i)); continue; }
        for (size_t pos = 0; pos + query.size() <= item.size(); ++pos) {
            if (::CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE,
                    item.data() + pos, static_cast<int>(query.size()),
                    query.data(), static_cast<int>(query.size())) == CSTR_EQUAL) {
                result.push_back(static_cast<int>(i));
                break;
            }
        }
    }
    return result;
}

void SearchComboBox::RestoreSelection()
{
    writing_ = true;
    edit_->SetText(selected_ < 0 ? std::wstring() : items_[selected_]);
    writing_ = false;
}

bool SearchComboBox::SelectItem(int index, bool notify)
{
    if (index < -1 || index >= static_cast<int>(items_.size())) return false;
    initial_selection_ = -1;
    const int old = selected_;
    selected_ = index;
    CloseDropDown();
    RestoreSelection();
    if (old != index && notify && GetWindow())
        GetWindow()->SendNotify(this, kEventSelect, index, old);
    return true;
}

void SearchComboBox::DoInit()
{
    HBox::DoInit();
    initial_selection_ = -1;
}

void SearchComboBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"items") {
        std::vector<std::wstring> items;
        size_t start = 0;
        while (start < value.size()) {
            size_t end = value.find(L'|', start);
            items.push_back(value.substr(start, end - start));
            if (end == std::wstring::npos) break;
            start = end + 1;
        }
        SetItems(items);
    } else if (name == L"selectedindex") {
        const int index = _wtoi(value.c_str());
        SelectItem(index, false);
        if (!GetParent()) initial_selection_ = index;
    }
    else if (name == L"emptytext") empty_text_ = value;
    else if (name == L"emptytextid") empty_text_id_ = value;
    else if (name == L"dropselectioncolor") row_highlight_ = input_detail::SkinColor(value);
    else if (name == L"droptextcolor") row_text_ = input_detail::SkinColor(value);
    else if (name == L"dropbkcolor") row_background_ = input_detail::SkinColor(value);
    else if (name == L"editclass") input_detail::SetPartClass(edit_, this, value);
    else if (name == L"buttonclass") input_detail::SetPartClass(arrow_, this, value);
    else if (name == L"prompttext" || name == L"prompttextid" || name == L"font" ||
             name == L"normaltextcolor" || name == L"promptcolor") edit_->SetAttribute(name, value);
    else HBox::SetAttribute(name, value);
}

bool SearchComboBox::OnEditChanged()
{
    if (!writing_ && !edit_->composing && GetWindow() && GetWindow()->GetFocus() == edit_)
        ShowMatches(edit_->GetText());
    return true;
}

void SearchComboBox::OpenDropDown()
{
    if (!GetWindow() || !IsVisible() || !IsEnabled()) return;
    edit_->SetFocus();
    edit_->SetSelAll();
    ShowMatches(L"");
}

void SearchComboBox::ShowMatches(const std::wstring& query)
{
    matches_ = FindMatches(query);
    hovered_row_ = -1;
    HWND host = GetWindow()->GetHWND();
    if (!list_) {
        list_ = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"LISTBOX", nullptr,
            WS_POPUP | WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_HASSTRINGS | LBS_OWNERDRAWFIXED,
            0, 0, 0, 0, host, nullptr, ::GetModuleHandle(nullptr), nullptr);
        if (!list_) return;
        owner_ = host;
        if (!::SetWindowSubclass(list_, ListProc, 1, reinterpret_cast<DWORD_PTR>(this)) ||
            !::SetWindowSubclass(host, OwnerProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this))) {
            CloseDropDown();
            return;
        }
        SetPopupFont();
        ::SendMessage(list_, LB_SETITEMHEIGHT, 0, input_detail::Scaled(32));
    }
    ::SendMessage(list_, WM_SETREDRAW, FALSE, 0);
    ::SendMessage(list_, LB_RESETCONTENT, 0, 0);
    ::EnableWindow(list_, !matches_.empty());
    if (matches_.empty()) {
        std::wstring hint = empty_text_id_.empty() ? empty_text_ :
            MutiLanSupport::GetInstance()->GetStringViaID(empty_text_id_);
        ::SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(hint.c_str()));
    } else {
        for (int index : matches_)
            ::SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items_[index].c_str()));
        auto selected = std::find(matches_.begin(), matches_.end(), selected_);
        int row = query.empty() && selected != matches_.end() ? int(selected - matches_.begin()) : 0;
        ::SendMessage(list_, LB_SETCURSEL, row, 0);
    }
    ::SendMessage(list_, WM_SETREDRAW, TRUE, 0);
    int visible_rows = (std::max)(1, (std::min)(int(matches_.size()), 8));
    int height = int(::SendMessage(list_, LB_GETITEMHEIGHT, 0, 0)) * visible_rows
        + 2 * ::GetSystemMetrics(SM_CYBORDER);
    UiRect rc = input_detail::PopupRect(this, GetPos().GetWidth(), height);
    ::SetWindowPos(list_, HWND_TOP, rc.left, rc.top, rc.GetWidth(), rc.GetHeight(), SWP_SHOWWINDOW | SWP_NOACTIVATE);
    input_detail::RoundPopup(list_, rc.GetWidth(), rc.GetHeight());
    ::InvalidateRect(list_, nullptr, TRUE);
}

void SearchComboBox::CloseDropDown()
{
    if (owner_) ::RemoveWindowSubclass(owner_, OwnerProc, reinterpret_cast<UINT_PTR>(this));
    owner_ = nullptr;
    if (list_) ::DestroyWindow(list_);
    list_ = nullptr;
}

bool SearchComboBox::HandleKey(WPARAM key)
{
    if (key == VK_F4) {
        if (list_) CloseDropDown(); else OpenDropDown();
        return true;
    }
    if (key == VK_ESCAPE) { CloseDropDown(); RestoreSelection(); return true; }
    if (key == VK_DOWN || key == VK_UP) {
        if (!list_) { OpenDropDown(); return true; }
        if (matches_.empty()) return true;
        int row = int(::SendMessage(list_, LB_GETCURSEL, 0, 0));
        row = (std::max)(0, (std::min)(int(matches_.size()) - 1, row + (key == VK_DOWN ? 1 : -1)));
        ::SendMessage(list_, LB_SETCURSEL, row, 0);
        return true;
    }
    if (key == VK_RETURN) {
        if (list_) AcceptMatch(int(::SendMessage(list_, LB_GETCURSEL, 0, 0)));
        else RestoreSelection();
        return true;
    }
    return false;
}

void SearchComboBox::AcceptMatch(int row)
{
    if (row >= 0 && row < int(matches_.size())) SelectItem(matches_[row]);
}

static COLORREF NativeColor(const std::wstring& name)
{
    input_detail::EnsurePalette();
    DWORD c = GlobalManager::GetTextColor(name);
    return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
}

void SearchComboBox::DrawRow(const DRAWITEMSTRUCT& draw) const
{
    const int row = static_cast<int>(draw.itemID);
    HDC dc = draw.hDC;
    int saved = ::SaveDC(dc);
    RECT rect = draw.rcItem;
    ::SetDCBrushColor(dc, NativeColor(row_background_));
    ::FillRect(dc, &rect, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
    if (row >= 0) {
        bool active = !matches_.empty() && ((draw.itemState & ODS_SELECTED) || row == hovered_row_);
        if (active) {
            RECT fill = rect;
            ::InflateRect(&fill, -input_detail::Scaled(4), -input_detail::Scaled(2));
            ::SelectObject(dc, ::GetStockObject(NULL_PEN));
            ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
            ::SetDCBrushColor(dc, NativeColor(row_highlight_));
            ::RoundRect(dc, fill.left, fill.top, fill.right, fill.bottom,
                        input_detail::Scaled(10), input_detail::Scaled(10));
        }
        std::wstring label;
        if (matches_.empty()) label = empty_text_id_.empty() ? empty_text_ : MutiLanSupport::GetInstance()->GetStringViaID(empty_text_id_);
        else if (row < static_cast<int>(matches_.size())) label = items_[matches_[row]];
        rect.left += input_detail::Scaled(12);
        rect.right -= input_detail::Scaled(8);
        ::SelectObject(dc, GlobalManager::GetFont(edit_->GetFont()));
        ::SetBkMode(dc, TRANSPARENT);
        ::SetTextColor(dc, NativeColor(matches_.empty() ? input_detail::kMuted : row_text_));
        ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &rect,
                    DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    ::RestoreDC(dc, saved);
}

void SearchComboBox::SetPopupFont()
{
    popup_skin_version_ = GlobalManager::GetSkinVersion();
    ::SendMessage(list_, WM_SETFONT, reinterpret_cast<WPARAM>(GlobalManager::GetFont(edit_->GetFont())), FALSE);
}

LRESULT CALLBACK SearchComboBox::ListProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    auto self = reinterpret_cast<SearchComboBox*>(data);
    if ((msg == WM_GETFONT || msg == WM_PAINT || msg == WM_PRINT || msg == WM_PRINTCLIENT) &&
        self->popup_skin_version_ != GlobalManager::GetSkinVersion())
        self->SetPopupFont();
    if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE) {
        DWORD hit = DWORD(::SendMessage(hwnd, LB_ITEMFROMPOINT, 0, lp));
        int row = msg == WM_MOUSELEAVE || HIWORD(hit) ? -1 : LOWORD(hit);
        if (self->hovered_row_ != row) {
            self->hovered_row_ = row;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (msg == WM_MOUSEMOVE) {
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, hwnd };
            ::TrackMouseEvent(&track);
        }
    }
    if (msg == WM_NCPAINT) {
        ::DefSubclassProc(hwnd, msg, wp, lp);
        input_detail::PaintPopupBorder(hwnd, NativeColor(input_detail::kLine));
        return 0;
    }
    if (msg == WM_PAINT || msg == WM_VSCROLL || msg == WM_MOUSEWHEEL || msg == LB_SETCURSEL) {
        LRESULT res = ::DefSubclassProc(hwnd, msg, wp, lp);
        input_detail::PaintPopupBorder(hwnd, NativeColor(input_detail::kLine));
        return res;
    }
    if (msg == WM_PRINT) {
        LRESULT res = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (wp) {
            RECT rc = {};
            ::GetWindowRect(hwnd, &rc);
            input_detail::PaintPopupBorderToDC(reinterpret_cast<HDC>(wp), rc.right - rc.left, rc.bottom - rc.top,
                                               NativeColor(input_detail::kLine));
        }
        return res;
    }
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) return 0;
    if (msg == WM_LBUTTONUP) {
        DWORD hit = DWORD(::SendMessage(hwnd, LB_ITEMFROMPOINT, 0, lp));
        if (!HIWORD(hit)) self->AcceptMatch(LOWORD(hit));
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        self->list_ = nullptr;
        ::RemoveWindowSubclass(hwnd, ListProc, id);
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK SearchComboBox::OwnerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data)
{
    auto self = reinterpret_cast<SearchComboBox*>(data);
    if (msg >= 0xc000 && msg == GlobalManager::GetSkinChangedMessage() && self->list_) {
        if (self->popup_skin_version_ != GlobalManager::GetSkinVersion()) self->SetPopupFont();
        ::RedrawWindow(self->list_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
    }
    if (msg == WM_DRAWITEM) {
        auto draw = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        if (draw && draw->hwndItem == self->list_) { self->DrawRow(*draw); return TRUE; }
    }
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE)) {
        self->CloseDropDown();
        self->RestoreSelection();
    } else if (msg == WM_MOVE || msg == WM_SIZE || msg == WM_NCDESTROY) {
        self->CloseDropDown();
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

void SearchComboBox::SetInternVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetInternVisible(visible); }
void SearchComboBox::SetVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetVisible(visible); }
void SearchComboBox::SetEnabled(bool enabled) { if (!enabled) CloseDropDown(); HBox::SetEnabled(enabled); }

} // namespace ui
