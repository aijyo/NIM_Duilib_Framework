#include "stdafx.h"
#include "data_grid.h"
#include "../input_popup.h"
#include "../hot_key_box/hot_key_box.h"
#include <algorithm>
#include <climits>
#include <numeric>
#include <iterator>
#include <stdexcept>
#include <shlwapi.h>

#pragma comment(lib, "shlwapi.lib")

namespace ui {
namespace {
// Leave headroom for client coordinates and the two scrollbar gutters.
const int MaxExtent = INT_MAX / 2;

void AppendTsvField(std::wstring& text, const std::wstring& field)
{
    if (field.find_first_of(L"\t\r\n\"") == std::wstring::npos) {
        text += field;
        return;
    }
    text += L'"';
    for (wchar_t ch : field) {
        if (ch == L'"') text += L'"';
        text += ch;
    }
    text += L'"';
}

int Pixels(int logical)
{
    return DpiManager::GetInstance()->ScaleInt(logical);
}

UiRect CheckRect(const UiRect& cell)
{
    const int edge = (std::max)(0, (std::min)(Pixels(16), (std::min)(cell.GetWidth(), cell.GetHeight()) - Pixels(4)));
    const int x = cell.left + (cell.GetWidth() - edge) / 2;
    const int y = cell.top + (cell.GetHeight() - edge) / 2;
    return UiRect(x, y, x + edge, y + edge);
}

bool CheckedValue(const std::wstring& text)
{
    return text == L"1" || _wcsicmp(text.c_str(), L"true") == 0;
}

void PaintIcon(IRenderContext* render, UiRect& text, const std::shared_ptr<ImageInfo>& image)
{
    if (!image || image->nX <= 0 || image->nY <= 0 || !image->GetFrameCount()) return;
    const int size = (std::min)(Pixels(16), (std::min)(text.GetWidth(), text.GetHeight()));
    if (size <= 0) return;
    const int longest = (std::max)(image->nX, image->nY);
    const int w = (std::max)(1, MulDiv(size, image->nX, longest));
    const int h = (std::max)(1, MulDiv(size, image->nY, longest));
    const int x = text.left + (size - w) / 2, y = text.top + (text.GetHeight() - h) / 2;
    render->DrawImage(text, image->GetHBitmap(0), image->IsAlpha(), UiRect(x, y, x + w, y + h),
                      UiRect(0, 0, image->nX, image->nY), UiRect(0, 0, 0, 0));
    text.left += size + Pixels(4);
}

int ClampWidth(int width)
{
    return (std::max)(24, (std::min)(width, 65535));
}

bool ParseSize(const std::wstring& text, int& result)
{
    wchar_t* end = nullptr;
    long value = wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end || value <= 0 || value > 65535)
        return false;
    result = static_cast<int>(value);
    return true;
}

bool ParseNonNegInt(const std::wstring& text, int& result)
{
    wchar_t* end = nullptr;
    long value = wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end || value < 0 || value > 65535)
        return false;
    result = static_cast<int>(value);
    return true;
}

bool ParseColumns(const std::wstring& value, std::vector<DataGrid::Column>& columns)
{
    size_t from = 0;
    while (from < value.size()) {
        size_t end = value.find(L';', from);
        std::wstring item = value.substr(from, end - from);
        size_t comma = item.rfind(L',');
        int width = 0;
        if (comma == std::wstring::npos || !ParseSize(item.substr(comma + 1), width))
            return false;
        columns.push_back({item.substr(0, comma), width});
        if (end == std::wstring::npos) break;
        from = end + 1;
    }
    return true;
}

std::vector<std::wstring> SplitPipe(const std::wstring& value)
{
    std::vector<std::wstring> items;
    if (value.empty()) return items;
    size_t from = 0;
    while (from <= value.size()) {
        size_t end = value.find(L'|', from);
        items.push_back(value.substr(from, end - from));
        if (end == std::wstring::npos) break;
        from = end + 1;
    }
    return items;
}

COLORREF ToColorRef(DWORD color)
{
    return RGB((color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff);
}

COLORREF NativeSkinColor(const std::wstring& name, DWORD fallback)
{
    input_detail::EnsurePalette();
    DWORD c = name.empty() ? fallback : GlobalManager::GetTextColor(name);
    if (!c) c = fallback;
    return ToColorRef(c);
}

void AddRoundRectPath(IPath* path, const UiRect& rc, int radius)
{
    if (!path || rc.GetWidth() <= 0 || rc.GetHeight() <= 0) return;
    const int r = (std::max)(0, (std::min)(radius, (std::min)(rc.GetWidth(), rc.GetHeight()) / 2));
    if (r <= 0) {
        path->AddRect(rc);
        return;
    }
    const int d = r * 2;
    path->AddArc(rc.left, rc.top, d, d, 180.0f, 90.0f);
    path->AddArc(rc.right - d, rc.top, d, d, 270.0f, 90.0f);
    path->AddArc(rc.right - d, rc.bottom - d, d, d, 0.0f, 90.0f);
    path->AddArc(rc.left, rc.bottom - d, d, d, 90.0f, 90.0f);
    path->CloseFigure();
}

// Fit a rounded background to the measured label, with room for the same
// ellipsis handling as ordinary cells when the user narrows its column.
void PaintPill(IRenderContext* render, UiRect& cell, const std::wstring& text,
               const std::wstring& font, DWORD fill)
{
    const UiRect label = render->MeasureText(text, font, DT_SINGLELINE);
    const int pad = (std::min)(Pixels(8), cell.GetWidth() / 4);
    const int width = (std::min)(cell.GetWidth(), label.GetWidth() + pad * 2);
    const int height = (std::min)(width, (std::min)(cell.GetHeight(), label.GetHeight() + Pixels(4)));
    if (height < 1) return;
    const int top = cell.top + (cell.GetHeight() - height) / 2;
    const int right = cell.left + width;
    auto path = GlobalManager::CreatePath();
    auto brush = GlobalManager::CreateBrush(fill);
    path->AddArc(cell.left, top, height, height, 90, 180);
    path->AddArc(right - height, top, height, height, 270, 180);
    path->CloseFigure();
    render->FillPath(path.get(), brush.get());
    cell.left += pad;
    cell.right = right - pad;
}

template <typename Base>
class GridTextEditor : public Base {
public:
    GridTextEditor(std::function<bool()> onCommit,
                   std::function<void()> onCancel,
                   std::function<void(int)> onTab,
                   std::function<void()> onDirty)
        : on_commit_(std::move(onCommit)),
          on_cancel_(std::move(onCancel)),
          on_tab_(std::move(onTab)),
          on_dirty_(std::move(onDirty))
    {
        this->AttachTextChange([this](EventArgs*) {
            if (on_dirty_) on_dirty_();
            return true;
        });
    }

    void OnKeyDown(EventArgs& event) override {
        if (event.wParam == VK_RETURN) {
            auto cb = on_commit_;
            if (cb) cb();
            return;
        }
        if (event.wParam == VK_ESCAPE) {
            auto cb = on_cancel_;
            if (cb) cb();
            return;
        }
        if (event.wParam == VK_TAB) {
            const int dir = (::GetKeyState(VK_SHIFT) < 0) ? -1 : 1;
            auto cb = on_tab_;
            if (cb) cb(dir);
            return;
        }
        Base::OnKeyDown(event);
    }

    void OnChar(EventArgs& event) override {
        if (event.wParam == VK_TAB) {
            const int dir = (::GetKeyState(VK_SHIFT) < 0) ? -1 : 1;
            auto cb = on_tab_;
            if (cb) cb(dir);
            return;
        }
        if (event.wParam == VK_RETURN || event.wParam == VK_ESCAPE) return;
        Base::OnChar(event);
    }

private:
    std::function<bool()> on_commit_;
    std::function<void()> on_cancel_;
    std::function<void(int)> on_tab_;
    std::function<void()> on_dirty_;
};

// Retired editors kept alive until the next paint/edit/destruction to prevent
// synchronous self-deletion inside KeyDown/KillFocus/ListProc handlers.
std::map<DataGrid*, std::vector<std::unique_ptr<Control>>>& RetiredPools()
{
    static std::map<DataGrid*, std::vector<std::unique_ptr<Control>>> pools;
    return pools;
}

std::vector<std::unique_ptr<Control>>& RetiredPool(DataGrid* key)
{
    return RetiredPools()[key];
}

void FlushRetired(DataGrid* key)
{
    auto& pools = RetiredPools();
    auto it = pools.find(key);
    if (it != pools.end()) it->second.clear();
}

void EraseRetiredPool(DataGrid* key)
{
    RetiredPools().erase(key);
}

} // namespace

// ============================================================================
// InlineComboEditor
// ============================================================================

class DataGrid::InlineComboEditor : public HBox {
public:
    InlineComboEditor(DataGrid* grid,
                      const std::vector<std::wstring>& options,
                      const std::wstring& initialValue)
        : grid_(grid),
          options_(options),
          label_(new Label),
          arrow_(new input_detail::ChevronButton(input_detail::ChevronButton::Down)),
          value_(initialValue)
    {
        SetMouseEnabled(true);
        SetKeyboardEnabled(true);
        SetBorderSize(2);
        SetBorderRound(CSize(4, 4));
        SetAttribute(L"padding", L"2,2,2,2");

        label_->SetMouseEnabled(false);
        label_->SetFixedWidth(DUI_LENGTH_STRETCH);
        label_->SetFixedHeight(DUI_LENGTH_STRETCH);
        label_->SetSingleLine(true);
        label_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        label_->SetAttribute(L"textpadding", L"8,0,4,0");
        label_->SetText(value_);

        arrow_->SetFixedWidth(24);
        arrow_->SetFixedHeight(DUI_LENGTH_STRETCH);
        arrow_->SetMouseEnabled(false);

        Add(label_);
        Add(arrow_);

        for (size_t i = 0; i < options_.size(); ++i) {
            if (options_[i] == value_) {
                selected_ = static_cast<int>(i);
                break;
            }
        }
    }

    ~InlineComboEditor() override { ClosePopup(); }

    const std::wstring& GetValue() const { return value_; }

    void SetValue(const std::wstring& val) {
        value_ = val;
        label_->SetText(val);
        selected_ = -1;
        for (size_t i = 0; i < options_.size(); ++i) {
            if (options_[i] == val) {
                selected_ = static_cast<int>(i);
                break;
            }
        }
        if (list_ && selected_ >= 0) {
            ::SendMessage(list_, LB_SETCURSEL, selected_, 0);
        }
        Invalidate();
    }

    void ApplyStyle(const std::wstring& font, const std::wstring& textColor,
                    const std::wstring& bkColor, const std::wstring& borderColor,
                    const std::wstring& dropBk, const std::wstring& dropText, const std::wstring& dropSel) {
        font_ = font;
        drop_bk_ = dropBk;
        drop_text_ = dropText;
        drop_sel_ = dropSel;
        if (!font.empty()) label_->SetFont(font);
        label_->SetStateTextColor(kControlStateNormal, textColor);
        SetBkColor(bkColor);
        SetBorderColor(borderColor);
    }

    void OpenPopup() {
        if (options_.empty() || !GetWindow() || !GetWindow()->GetHWND()) return;
        HWND host = GetWindow()->GetHWND();
        if (!list_) {
            list_ = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"LISTBOX", nullptr,
                WS_POPUP | WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_HASSTRINGS | LBS_OWNERDRAWFIXED,
                0, 0, 0, 0, host, nullptr, ::GetModuleHandle(nullptr), nullptr);
            if (!list_) return;
            owner_ = host;
            if (!::SetWindowSubclass(list_, ListProc, 1, reinterpret_cast<DWORD_PTR>(this)) ||
                !::SetWindowSubclass(host, OwnerProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this))) {
                ClosePopup();
                return;
            }
            SetPopupFont();
            ::SendMessage(list_, LB_SETITEMHEIGHT, 0, input_detail::Scaled(30));
        }
        ::SendMessage(list_, WM_SETREDRAW, FALSE, 0);
        ::SendMessage(list_, LB_RESETCONTENT, 0, 0);
        for (const auto& item : options_) {
            ::SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
        }
        ::SendMessage(list_, LB_SETCURSEL, selected_ >= 0 ? selected_ : 0, 0);
        ::SendMessage(list_, WM_SETREDRAW, TRUE, 0);

        const int visibleRows = (std::max)(1, (std::min)(static_cast<int>(options_.size()), 8));
        const int height = static_cast<int>(::SendMessage(list_, LB_GETITEMHEIGHT, 0, 0)) * visibleRows
            + 2 * ::GetSystemMetrics(SM_CYBORDER);
        const int width = (std::max)(GetPos().GetWidth(), input_detail::Scaled(96));
        UiRect rc = input_detail::PopupRect(this, width, height);
        ::SetWindowPos(list_, HWND_TOP, rc.left, rc.top, rc.GetWidth(), rc.GetHeight(), SWP_SHOWWINDOW | SWP_NOACTIVATE);
        input_detail::RoundPopup(list_, rc.GetWidth(), rc.GetHeight());
        ::InvalidateRect(list_, nullptr, TRUE);
    }

    void ClosePopup() {
        if (owner_) ::RemoveWindowSubclass(owner_, OwnerProc, reinterpret_cast<UINT_PTR>(this));
        owner_ = nullptr;
        if (list_) ::DestroyWindow(list_);
        list_ = nullptr;
    }

    bool IsPopupOpen() const { return list_ != nullptr; }

    UINT GetControlFlags() const override {
        return UIFLAG_TABSTOP;
    }

    void HandleMessage(EventArgs& event) override {
        if (event.Type == kEventMouseButtonDown) {
            SetFocus();
            if (list_) ClosePopup();
            else OpenPopup();
            return;
        }
        if (event.Type == kEventKeyDown) {
            if (event.chKey == VK_ESCAPE) {
                ClosePopup();
                if (grid_) grid_->CancelEdit();
                return;
            }
            if (event.chKey == VK_RETURN) {
                if (list_ && !options_.empty()) {
                    int row = static_cast<int>(::SendMessage(list_, LB_GETCURSEL, 0, 0));
                    if (row >= 0 && row < static_cast<int>(options_.size())) {
                        SetValue(options_[row]);
                    }
                }
                ClosePopup();
                if (grid_) grid_->CommitEdit();
                return;
            }
            if (event.chKey == VK_TAB) {
                const int dir = (::GetKeyState(VK_SHIFT) < 0) ? -1 : 1;
                ClosePopup();
                if (grid_) grid_->MoveEditByTab(dir);
                return;
            }
            if ((event.chKey == VK_DOWN || event.chKey == VK_UP) && !options_.empty()) {
                int idx = selected_;
                if (idx < 0) idx = 0;
                else idx = (std::max)(0, (std::min)(static_cast<int>(options_.size()) - 1,
                                                    idx + (event.chKey == VK_DOWN ? 1 : -1)));
                SetValue(options_[idx]);
                if (!list_) OpenPopup();
                return;
            }
            if (event.chKey == VK_F4 || event.chKey == VK_SPACE) {
                if (list_) ClosePopup();
                else OpenPopup();
                return;
            }
        }
        if (event.Type == kEventInternalKillFocus) {
            ClosePopup();
        }
        HBox::HandleMessage(event);
    }

private:
    void DrawRow(const DRAWITEMSTRUCT& draw) const {
        const int row = static_cast<int>(draw.itemID);
        HDC dc = draw.hDC;
        int saved = ::SaveDC(dc);
        RECT rect = draw.rcItem;
        ::SetDCBrushColor(dc, NativeSkinColor(drop_bk_, 0xfffffefa));
        ::FillRect(dc, &rect, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
        if (row >= 0 && row < static_cast<int>(options_.size())) {
            const bool active = ((draw.itemState & ODS_SELECTED) != 0) || row == hovered_row_;
            if (active) {
                RECT fill = rect;
                ::InflateRect(&fill, -input_detail::Scaled(4), -input_detail::Scaled(2));
                ::SelectObject(dc, ::GetStockObject(NULL_PEN));
                ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
                ::SetDCBrushColor(dc, NativeSkinColor(drop_sel_, 0xffe4f1e9));
                ::RoundRect(dc, fill.left, fill.top, fill.right, fill.bottom,
                            input_detail::Scaled(8), input_detail::Scaled(8));
            }
            rect.left += input_detail::Scaled(10);
            rect.right -= input_detail::Scaled(8);
            ::SelectObject(dc, GlobalManager::GetFont(font_));
            ::SetBkMode(dc, TRANSPARENT);
            ::SetTextColor(dc, NativeSkinColor(drop_text_, 0xff213832));
            const auto& label = options_[row];
            ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &rect,
                        DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        ::RestoreDC(dc, saved);
    }

    void SetPopupFont() {
        popup_skin_version_ = GlobalManager::GetSkinVersion();
        ::SendMessage(list_, WM_SETFONT, reinterpret_cast<WPARAM>(GlobalManager::GetFont(font_)), FALSE);
    }

    static LRESULT CALLBACK ListProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto* self = reinterpret_cast<InlineComboEditor*>(data);
        // A synchronous font query or repaint can precede the posted skin notification.
        if ((msg == WM_GETFONT || msg == WM_PAINT || msg == WM_PRINT || msg == WM_PRINTCLIENT) &&
            self->popup_skin_version_ != GlobalManager::GetSkinVersion())
            self->SetPopupFont();
        if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE) {
            DWORD hit = DWORD(::SendMessage(hwnd, LB_ITEMFROMPOINT, 0, lp));
            int row = (msg == WM_MOUSELEAVE || HIWORD(hit)) ? -1 : LOWORD(hit);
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
            input_detail::PaintPopupBorder(hwnd, NativeSkinColor(self->GetBorderColor(), 0xffcddbd3));
            return 0;
        }
        if (msg == WM_PAINT || msg == WM_VSCROLL || msg == WM_MOUSEWHEEL || msg == LB_SETCURSEL) {
            LRESULT res = ::DefSubclassProc(hwnd, msg, wp, lp);
            input_detail::PaintPopupBorder(hwnd, NativeSkinColor(self->GetBorderColor(), 0xffcddbd3));
            return res;
        }
        if (msg == WM_PRINT) {
            LRESULT res = ::DefSubclassProc(hwnd, msg, wp, lp);
            if (wp) {
                RECT rc = {};
                ::GetWindowRect(hwnd, &rc);
                input_detail::PaintPopupBorderToDC(reinterpret_cast<HDC>(wp), rc.right - rc.left, rc.bottom - rc.top,
                                                   NativeSkinColor(self->GetBorderColor(), 0xffcddbd3));
            }
            return res;
        }
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) return 0;
        if (msg == WM_LBUTTONUP) {
            DWORD hit = DWORD(::SendMessage(hwnd, LB_ITEMFROMPOINT, 0, lp));
            if (!HIWORD(hit)) {
                int row = LOWORD(hit);
                if (row >= 0 && row < static_cast<int>(self->options_.size())) {
                    self->SetValue(self->options_[row]);
                    self->ClosePopup();
                    if (self->grid_) self->grid_->CommitEdit();
                }
            }
            return 0;
        }
        if (msg == WM_NCDESTROY) {
            self->list_ = nullptr;
            ::RemoveWindowSubclass(hwnd, ListProc, id);
        }
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK OwnerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto* self = reinterpret_cast<InlineComboEditor*>(data);
        if (msg == GlobalManager::GetSkinChangedMessage() && self->list_) {
            if (self->popup_skin_version_ != GlobalManager::GetSkinVersion()) self->SetPopupFont();
            ::RedrawWindow(self->list_, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE);
        }
        if (msg == WM_DRAWITEM) {
            auto* draw = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
            if (draw && draw->hwndItem == self->list_) {
                self->DrawRow(*draw);
                return TRUE;
            }
        }
        if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) ||
            msg == WM_MOVE || msg == WM_SIZE || msg == WM_NCDESTROY) {
            self->ClosePopup();
        }
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    }

    DataGrid* grid_;
    std::vector<std::wstring> options_;
    Label* label_;
    Button* arrow_;
    HWND list_ = nullptr;
    HWND owner_ = nullptr;
    uint64_t popup_skin_version_ = 0;
    std::wstring value_;
    std::wstring font_;
    std::wstring drop_bk_, drop_text_, drop_sel_;
    int selected_ = -1;
    int hovered_row_ = -1;
};

// ============================================================================
// DataGrid
// ============================================================================

DataGrid::DataGrid()
    : ScrollableBox(new Layout), row_count_(0), row_height_(Pixels(28)),
      header_height_(Pixels(34)), focus_(-1), focus_column_(-1), anchor_(-1), sort_column_(-1),
      ascending_(true), pressed_column_(-1), drag_column_(-1), drag_x_(0), drag_width_(0),
      header_color_(0xffeef1f5), selection_color_(0xffd7e9ff),
      text_color_(0xff253243), line_color_(0xffe4e8ee), header_text_color_(0),
      hover_row_color_(0), active_cell_border_color_(0xff186653),
      editor_bk_color_(0xffffffff), editor_border_color_(0xff186653),
      editor_error_border_color_(0xffc63535), editor_error_bk_color_(0xfffbeae7),
      editor_error_text_color_(0xff973d31),
      action_text_color_(0xff186653), action_bk_color_(0xffe4f1e9),
      action_hot_color_(0xffc4e8d3), action_pushed_color_(0xffa9dcc0),
      action_border_color_(0xffb7d7c5),
      cell_padding_(Pixels(6)), vertical_lines_(true), stretch_column_(-1),
      natural_width_(0), drag_neighbor_width_(0),
      editable_(false), editable_explicit_(false), edit_trigger_(EditTrigger::DoubleClick),
      active_editor_(nullptr), active_text_editor_(nullptr), active_combo_editor_(nullptr),
      active_editor_type_(EditorType::None), edit_row_(-1), edit_column_(-1),
      closing_editor_(false), hover_row_(-1), hover_action_row_(-1), hover_action_col_(-1),
      pressed_action_row_(-1), pressed_action_col_(-1)
{
    SetMouseChildEnabled(false);
    EnableScrollBar(true, true);
    SetScrollBarFloat(false);
    SetVerScrollUnitPixels(28);
    AttachScrollChange([this](EventArgs*) {
        UpdateEditorPos();
        return true;
    });
}

DataGrid::~DataGrid()
{
    if (gesture_window_ && !gesture_window_life_.expired()) gesture_window_->RemoveMessageFilter(this);
    CancelEdit();
    EraseRetiredPool(this);
}

void DataGrid::SetColumns(std::vector<Column> columns)
{
    CancelEdit();
    int64_t width = 0;
    for (auto& column : columns) {
        column.width = ClampWidth(column.width);
        width += Pixels(column.width);
    }
    if (width > MaxExtent)
        throw std::length_error("DataGrid columns exceed the Windows scrolling range");
    ResetPointerGesture();
    ++binding_version_;
    columns_ = std::move(columns);
    column_order_.resize(columns_.size());
    std::iota(column_order_.begin(), column_order_.end(), 0);
    // XML attributes may be specified before the schema. A frozen list must
    // refer to one complete, valid configuration for that schema.
    if (!columns_.empty() && std::any_of(frozen_columns_.begin(), frozen_columns_.end(),
        [this](int index) { return index >= static_cast<int>(columns_.size()); }))
        frozen_columns_.clear();
    ApplyFrozenOrder();
    anchor_column_ = selection_column_ = -1;
    if (focus_column_ >= static_cast<int>(columns_.size())) focus_column_ = -1;
    sort_column_ = -1;
    if (!pending_editors_.empty()) {
        std::wstring spec = pending_editors_;
        ApplyEditorsSpec(spec);
    }
    RefreshView();
}

void DataGrid::SetColumnWidth(int column, int width)
{
    if (column < 0 || column >= static_cast<int>(columns_.size())) return;
    width = ClampWidth(width);
    if (columns_[column].width == width) return;
    const int64_t total = int64_t(natural_width_) + Pixels(width) - Pixels(columns_[column].width);
    if (total > MaxExtent) return;
    columns_[column].width = width;
    UpdateColumnMetrics();
    UpdateExtent();
    UpdateEditorPos();
}

int DataGrid::GetColumnDisplayIndex(int sourceColumn) const
{
    return sourceColumn >= 0 && sourceColumn < static_cast<int>(display_indices_.size())
        ? display_indices_[sourceColumn] : -1;
}

bool DataGrid::IsColumnFrozen(int sourceColumn) const
{
    const int position = GetColumnDisplayIndex(sourceColumn);
    return position >= 0 && position < static_cast<int>(frozen_columns_.size());
}

bool DataGrid::SetFrozenColumns(const std::vector<int>& sourceColumns)
{
    std::set<int> seen;
    for (int column : sourceColumns) {
        if (column < 0 || (!columns_.empty() && column >= static_cast<int>(columns_.size())) ||
            !seen.insert(column).second) return false;
    }
    ResetPointerGesture();
    frozen_columns_ = sourceColumns;
    ApplyFrozenOrder();
    UpdateEditorPos();
    Invalidate();
    return true;
}

void DataGrid::ApplyFrozenOrder()
{
    if (!columns_.empty()) {
        std::vector<int> order = frozen_columns_;
        std::vector<bool> frozen(columns_.size(), false);
        for (int column : frozen_columns_) frozen[column] = true;
        for (int column : column_order_)
            if (!frozen[column]) order.push_back(column);
        column_order_.swap(order);
    }
    UpdateColumnMetrics();
}

bool DataGrid::MoveColumn(int sourceColumn, int targetDisplayIndex)
{
    const int from = GetColumnDisplayIndex(sourceColumn);
    if (from < 0 || targetDisplayIndex < 0 || targetDisplayIndex >= static_cast<int>(columns_.size()) ||
        IsColumnFrozen(sourceColumn) != IsColumnFrozen(column_order_[targetDisplayIndex])) return false;
    if (from == targetDisplayIndex) return true;
    ResetPointerGesture();
    column_order_.erase(column_order_.begin() + from);
    column_order_.insert(column_order_.begin() + targetDisplayIndex, sourceColumn);
    std::copy_n(column_order_.begin(), frozen_columns_.size(), frozen_columns_.begin());
    UpdateColumnMetrics();
    UpdateEditorPos();
    Invalidate();
    return true;
}

void DataGrid::UpdateColumnMetrics()
{
    column_offsets_.resize(column_order_.size() + 1);
    display_indices_.resize(column_order_.size());
    column_offsets_[0] = 0;
    for (size_t position = 0; position < column_order_.size(); ++position) {
        const int source = column_order_[position];
        display_indices_[source] = static_cast<int>(position);
        column_offsets_[position + 1] = column_offsets_[position] + Pixels(columns_[source].width);
    }
    natural_width_ = column_offsets_.back();
}

void DataGrid::SetColumnEditor(int column, EditorType type,
                               std::vector<std::wstring> options,
                               const std::wstring& actionText)
{
    if (column < 0 || static_cast<size_t>(column) >= columns_.size()) return;
    if (edit_column_ == column) CancelEdit();
    ++binding_version_;
    ResetPointerGesture();
    columns_[column].editor = type;
    columns_[column].options = std::move(options);
    columns_[column].actionText = actionText;
    if (type != EditorType::None && !editable_explicit_) {
        editable_ = true;
    }
    Invalidate();
}

bool DataGrid::SetColumnTemplate(int column, CellTemplate value)
{
    if (column < 0 || column >= static_cast<int>(columns_.size())) return false;
    const bool custom = static_cast<bool>(value.createEditor);
    if (custom != static_cast<bool>(value.readEditor) || custom != static_cast<bool>(value.writeEditor))
        return false;
    if (edit_column_ == column) CancelEdit();
    ++binding_version_;
    ResetPointerGesture();
    auto& schema = columns_[column];
    if (custom) {
        schema.editor = EditorType::Custom;
        if (!editable_explicit_) editable_ = true;
    } else if (schema.editor == EditorType::Custom) schema.editor = EditorType::None;
    schema.cellTemplate = std::move(value);
    Invalidate();
    return true;
}

void DataGrid::SetEditable(bool editable)
{
    editable_ = editable;
    editable_explicit_ = true;
    if (!editable_) CancelEdit();
    Invalidate();
}

void DataGrid::ApplyEditorsSpec(const std::wstring& spec)
{
    if (columns_.empty()) return;
    size_t from = 0;
    while (from < spec.size()) {
        size_t end = spec.find(L';', from);
        std::wstring entry = nbase::StringTrim(spec.substr(from, end - from).c_str());
        size_t colon = entry.find(L':');
        if (colon != std::wstring::npos) {
            int col = -1;
            if (ParseNonNegInt(nbase::StringTrim(entry.substr(0, colon).c_str()), col) &&
                col < static_cast<int>(columns_.size())) {
                std::wstring kind = nbase::StringTrim(entry.substr(colon + 1).c_str());
                std::wstring args;
                size_t lp = kind.find(L'(');
                if (lp != std::wstring::npos && kind.back() == L')') {
                    args = kind.substr(lp + 1, kind.size() - lp - 2);
                    kind = nbase::StringTrim(kind.substr(0, lp).c_str());
                }
                if (kind == L"text") SetColumnEditor(col, EditorType::Text);
                else if (kind == L"check") SetColumnEditor(col, EditorType::Check);
                else if (kind == L"hotkey") SetColumnEditor(col, EditorType::HotKey);
                else if (kind == L"number") SetColumnEditor(col, EditorType::Number);
                else if (kind == L"combo") SetColumnEditor(col, EditorType::Combo, SplitPipe(args));
                else if (kind == L"action") SetColumnEditor(col, EditorType::Action, {}, args);
                else if (kind == L"none") SetColumnEditor(col, EditorType::None);
            }
        }
        if (end == std::wstring::npos) break;
        from = end + 1;
    }
}

void DataGrid::SetRows(std::vector<Row> rows)
{
    if (projected_) return;
    if (!committing_) FlushRetired(this);
    CancelEdit();
    if (rows.size() > static_cast<size_t>((MaxExtent - header_height_) / row_height_))
        throw std::length_error("DataGrid rows exceed the Windows scrolling range");
    rows_ = std::move(rows);
    reader_ = nullptr;
    ResetRows(static_cast<int>(rows_.size()));
}

void DataGrid::SetVirtualRows(int count, CellText reader)
{
    if (projected_) return;
    if (!committing_) FlushRetired(this);
    CancelEdit();
    if (count < 0 || (count && !reader))
        throw std::invalid_argument("DataGrid requires a cell reader for virtual rows");
    if (count > (MaxExtent - header_height_) / row_height_)
        throw std::length_error("DataGrid rows exceed the Windows scrolling range");
    rows_.clear();
    reader_ = std::move(reader);
    ResetRows(count);
}

void DataGrid::ResetRows(int count)
{
    ++binding_version_;
    source_count_ = count;
    page_ = 1;
    append_ = nullptr;
    remove_ = nullptr;
    selection_ = RowSelection();
    focus_ = focus_column_ = anchor_ = sort_column_ = -1;
    SetScrollPosY(0);
    RebuildView(-1, -1);
}

void DataGrid::SetProjectionReader(CellText reader)
{
    SetVirtualRows(0, std::move(reader));
    projected_ = true;
}

int DataGrid::MaxProjectedRows() const
{
    return (MaxExtent - header_height_) / row_height_;
}

void DataGrid::RefreshProjectedRows(int count, const std::vector<int>* selected, int focus, int anchor)
{
    if (!reader_ || count < 0 || count > MaxProjectedRows())
        throw std::length_error("Invalid virtual grid projection");
    if (selected) ++binding_version_;
    source_count_ = filtered_count_ = count;
    order_.clear();
    if (selected) {
        selection_ = RowSelection();
        for (int row : *selected)
            if (row >= 0 && row < count) selection_.Add(row, row + 1);
    }
    UpdatePage(1, focus, anchor);
}

void DataGrid::SetVirtualRowMutators(RowAppender append, RowRemover remove)
{
    if (projected_) return;
    append_ = std::move(append);
    remove_ = std::move(remove);
}

int DataGrid::AppendRow(Row row)
{
    if (source_count_ >= (MaxExtent - header_height_) / row_height_) return -1;
    if (reader_ && !append_) return -1;
    if (IsEditing() && !CommitEdit()) return -1;
    const int focus = GetSourceRow(focus_), anchor = GetSourceRow(anchor_);
    if (reader_) {
        if (!append_(row)) return -1;
    } else {
        rows_.push_back(std::move(row));
    }
    const int source = source_count_++;
    RebuildView(focus, anchor);
    return source;
}

bool DataGrid::RemoveRows(std::set<int> sources)
{
    if (sources.empty() || *sources.begin() < 0 || *sources.rbegin() >= source_count_) return false;
    if (reader_ && !remove_) return false;
    const bool deletingDraft = IsEditing() && sources.count(GetSourceRow(edit_row_)) != 0;
    if (IsEditing() && !deletingDraft && !CommitEdit()) return false;
    if (reader_) {
        if (!remove_(sources)) return false;
    } else {
        size_t index = 0;
        auto end = std::remove_if(rows_.begin(), rows_.end(), [&](const Row&) {
            return sources.count(static_cast<int>(index++)) != 0;
        });
        rows_.erase(end, rows_.end());
    }
    ++binding_version_;
    if (deletingDraft) CancelEdit();
    const std::vector<int> removed(sources.begin(), sources.end());
    auto remap = [&](int source) -> int {
        if (source < 0 || sources.count(source)) return -1;
        return source - static_cast<int>(std::lower_bound(removed.begin(), removed.end(), source) - removed.begin());
    };
    const int focus = remap(GetSourceRow(focus_)), anchor = remap(GetSourceRow(anchor_));
    RowSelection kept;
    for (const auto& run : selection_.ranges) {
        auto first = std::lower_bound(removed.begin(), removed.end(), run.first);
        auto end = std::lower_bound(first, removed.end(), run.second);
        const int mappedFirst = run.first - static_cast<int>(first - removed.begin());
        const int mappedEnd = run.second - static_cast<int>(end - removed.begin());
        if (mappedFirst < mappedEnd) kept.Add(mappedFirst, mappedEnd);
    }
    selection_ = std::move(kept);
    source_count_ -= static_cast<int>(sources.size());
    RebuildView(focus, anchor);
    return true;
}

int DataGrid::FindFilteredRow(int source) const
{
    if (source < 0 || source >= source_count_ || filtered_count_ == 0) return -1;
    if (order_.empty()) return source;
    auto it = std::find(order_.begin(), order_.end(), source);
    return it == order_.end() ? -1 : static_cast<int>(it - order_.begin());
}

int DataGrid::GetDisplayRow(int source) const
{
    if (source < 0 || source >= source_count_ || row_count_ == 0) return -1;
    if (order_.empty())
        return source >= page_start_ && source - page_start_ < row_count_ ? source - page_start_ : -1;
    auto first = order_.begin() + page_start_;
    auto end = first + row_count_;
    auto it = std::find(first, end, source);
    return it == end ? -1 : static_cast<int>(it - first);
}

bool DataGrid::SetPage(int page, int pageSize)
{
    if (projected_) return page == 1 && pageSize == 0;
    if (page < 0 || pageSize < 0) return false;
    if (pageSize == page_size_ && page == GetPage()) return true;
    if (IsEditing() && !CommitEdit()) {
        if (active_editor_) active_editor_->SetFocus();
        return false;
    }
    const int focus = GetSourceRow(focus_), anchor = GetSourceRow(anchor_);
    page_size_ = pageSize;
    SetScrollPosY(0);
    UpdatePage(page, focus, anchor);
    return true;
}

bool DataGrid::ShowSourceRow(int source)
{
    if (IsEditing() && !CommitEdit()) return false;
    const int rank = FindFilteredRow(source);
    if (rank < 0) return false;
    if (page_size_ && !SetPage(1 + rank / page_size_, page_size_)) return false;
    EnsureRowVisible(rank - page_start_);
    return true;
}

bool DataGrid::SetFilterText(const std::wstring& query)
{
    if (projected_) return query.empty();
    const std::wstring text = nbase::StringTrim(query.c_str());
    if (text == filter_) return true;
    if (IsEditing() && !CommitEdit()) return false;
    const int focus = GetSourceRow(focus_), anchor = GetSourceRow(anchor_);
    filter_ = text;
    page_ = 1;
    SetScrollPosY(0);
    RebuildView(focus, anchor);
    return true;
}

void DataGrid::RefreshView()
{
    if (IsEditing() && !CommitEdit()) return;
    RebuildView(GetSourceRow(focus_), GetSourceRow(anchor_));
}

void DataGrid::RebuildView(int focusedSource, int anchorSource)
{
    order_.clear();
    filtered_count_ = source_count_;
    if (!filter_.empty()) {
        RowSelection visibleSelection;
        for (int row = 0; row < source_count_; ++row) {
            for (int col = 0; col < static_cast<int>(columns_.size()); ++col) {
                if (columns_[col].editor == EditorType::Action) continue;
                if (::StrStrIW(ReadSourceCell(row, col).c_str(), filter_.c_str())) {
                    order_.push_back(row);
                    if (selection_.Contains(row)) visibleSelection.Add(row, row + 1);
                    break;
                }
            }
        }
        filtered_count_ = static_cast<int>(order_.size());
        selection_ = std::move(visibleSelection);
    }
    if (sort_column_ >= 0) SortView();
    UpdatePage(page_, focusedSource, anchorSource);
}

void DataGrid::UpdatePage(int page, int focusedSource, int anchorSource)
{
    const int last = page_size_ && filtered_count_ ? 1 + (filtered_count_ - 1) / page_size_ : 1;
    page_ = (std::max)(1, (std::min)(page, last));
    page_start_ = (page_ - 1) * page_size_;
    row_count_ = page_size_ ? (std::min)(page_size_, filtered_count_ - page_start_) : filtered_count_;
    if (page_size_ && selection_.count) {
        RowSelection onPage;
        if (order_.empty()) {
            for (const auto& run : selection_.ranges) {
                const int first = (std::max)(run.first, page_start_);
                const int end = (std::min)(run.second, page_start_ + row_count_);
                if (first < end) onPage.Add(first, end);
            }
        } else {
            for (int row = 0; row < row_count_; ++row) {
                const int source = GetSourceRow(row);
                if (selection_.Contains(source)) onPage.Add(source, source + 1);
            }
        }
        selection_ = std::move(onPage);
    }
    UpdateSelectedRows();
    focus_ = GetDisplayRow(focusedSource);
    anchor_ = GetDisplayRow(anchorSource);
    if (!selection_.count) anchor_column_ = selection_column_ = -1;
    hover_row_ = hover_action_row_ = hover_action_col_ = -1;
    pressed_action_row_ = pressed_action_col_ = -1;
    UpdateExtent();
}

int DataGrid::GetSourceRow(int displayRow) const
{
    if (displayRow < 0 || displayRow >= row_count_) return -1;
    const int index = page_start_ + displayRow;
    return order_.empty() ? index : order_[index];
}

std::wstring DataGrid::ReadSourceCell(int row, int column) const
{
    if (reader_) return reader_(row, column);
    const Row& cells = rows_[row];
    return static_cast<size_t>(column) < cells.size() ? cells[column] : std::wstring();
}

std::wstring DataGrid::GetCellText(int displayRow, int column) const
{
    int source = GetSourceRow(displayRow);
    if (source < 0 || column < 0 || static_cast<size_t>(column) >= columns_.size()) return {};
    return ReadSourceCell(source, column);
}

void DataGrid::SetCellPresentation(CellPresentation callback)
{
    presentation_ = std::move(callback);
    Invalidate();
}

void DataGrid::SortByColumn(int column)
{
    if (projected_) return;
    if (column < 0 || static_cast<size_t>(column) >= columns_.size()) return;
    if (columns_[column].editor == EditorType::Action) return;
    if (page_size_ && IsEditing()) {
        if (!CommitEdit()) return;
    } else CancelEdit();
    const int focusedSource = GetSourceRow(focus_);
    const int anchorSource = GetSourceRow(anchor_);
    ascending_ = column != sort_column_ || !ascending_;
    sort_column_ = column;
    SortView();
    UpdatePage(page_, focusedSource, anchorSource);
    NotifySorted(column, ascending_);
}

void DataGrid::SortView()
{
    using Entry = std::pair<int, std::wstring>;
    std::vector<Entry> keys;
    keys.reserve(filtered_count_);
    for (int i = 0; i < filtered_count_; ++i) {
        const int source = order_.empty() ? i : order_[i];
        keys.emplace_back(source, ReadSourceCell(source, sort_column_));
    }
    std::stable_sort(keys.begin(), keys.end(), [this](const Entry& a, const Entry& b) {
        return ascending_ ? a.second < b.second : b.second < a.second;
    });
    order_.resize(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) order_[i] = keys[i].first;
}

void DataGrid::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"pagesize") {
        int size = 0;
        if (ParseNonNegInt(value, size)) SetPage(1, size);
    } else if (name == L"columns") {
        std::vector<Column> columns;
        if (ParseColumns(value, columns)) SetColumns(std::move(columns));
    } else if (name == L"frozencolumns") {
        std::vector<int> frozen;
        const auto list = nbase::StringTrim(value.c_str());
        if (!list.empty()) {
            size_t start = 0;
            for (;;) {
                const size_t end = list.find(L',', start);
                int index = 0;
                if (!ParseNonNegInt(nbase::StringTrim(list.substr(start, end - start).c_str()), index)) return;
                frozen.push_back(index);
                if (end == std::wstring::npos) break;
                start = end + 1;
            }
        }
        SetFrozenColumns(frozen);
    } else if (name == L"reorderable") {
        reorderable_ = value == L"true";
        if (!reorderable_ && pressed_column_ >= 0) ResetPointerGesture();
    } else if (name == L"editors") {
        pending_editors_ = value;
        ApplyEditorsSpec(value);
    } else if (name == L"editable") {
        SetEditable(value == L"true");
    } else if (name == L"edittrigger") {
        edit_trigger_ = (value == L"singleclick") ? EditTrigger::SingleClick : EditTrigger::DoubleClick;
    } else if (name == L"editorclass") {
        editor_class_ = value;
    } else if (name == L"comboeditorclass") {
        combo_editor_class_ = value;
    } else if (name == L"rowheight" || name == L"headerheight") {
        int size = 0;
        if (!ParseSize(value, size)) return;
        int height = (std::max)(1, Pixels(size));
        int row = name == L"rowheight" ? height : row_height_;
        int header = name == L"headerheight" ? height : header_height_;
        if (ReservedRows() > (MaxExtent - header) / row) return;
        row_height_ = row;
        header_height_ = header;
        if (name == L"rowheight") SetVerScrollUnitPixels(size);
        UpdateExtent();
        UpdateEditorPos();
    } else if (name == L"headercolor") skin_colors_.Set(header_color_, value);
    else if (name == L"selectioncolor") skin_colors_.Set(selection_color_, value);
    else if (name == L"textcolor") skin_colors_.Set(text_color_, value);
    else if (name == L"headertextcolor") skin_colors_.Set(header_text_color_, value);
    else if (name == L"gridlinecolor") skin_colors_.Set(line_color_, value);
    else if (name == L"hoverrowcolor") skin_colors_.Set(hover_row_color_, value);
    else if (name == L"activecellbordercolor") skin_colors_.Set(active_cell_border_color_, value);
    else if (name == L"editorbkcolor") skin_colors_.Set(editor_bk_color_, value);
    else if (name == L"editorbordercolor") skin_colors_.Set(editor_border_color_, value);
    else if (name == L"editorerrorbordercolor") skin_colors_.Set(editor_error_border_color_, value);
    else if (name == L"editorerrorbkcolor") skin_colors_.Set(editor_error_bk_color_, value);
    else if (name == L"editorerrortextcolor") skin_colors_.Set(editor_error_text_color_, value);
    else if (name == L"actiontextcolor") skin_colors_.Set(action_text_color_, value);
    else if (name == L"actionbkcolor") skin_colors_.Set(action_bk_color_, value);
    else if (name == L"actionhotcolor") skin_colors_.Set(action_hot_color_, value);
    else if (name == L"actionpushedcolor") skin_colors_.Set(action_pushed_color_, value);
    else if (name == L"actionbordercolor") skin_colors_.Set(action_border_color_, value);
    else if (name == L"dropselectioncolor") drop_selection_color_ = input_detail::SkinColor(value);
    else if (name == L"droptextcolor") drop_text_color_ = input_detail::SkinColor(value);
    else if (name == L"dropbkcolor") drop_bk_color_ = input_detail::SkinColor(value);
    else if (name == L"verticalgridlines") vertical_lines_ = value == L"true";
    else if (name == L"stretchlastcolumn") stretch_column_ = value == L"true" ? -2 : -1;
    else if (name == L"stretchcolumn") {
        int column = 0;
        if (value == L"-1") column = -1;
        else if (value != L"0" && !ParseSize(value, column)) return;
        stretch_column_ = column;
    }
    else if (name == L"headerfont") header_font_ = value;
    else if (name == L"cellpadding") {
        int padding = 0;
        if (value != L"0" && !ParseSize(value, padding)) return;
        cell_padding_ = Pixels(padding);
    }
    else if (name == L"font") font_ = value;
    else {
        ScrollableBox::SetAttribute(name, value);
        return;
    }
    Invalidate();
}

void DataGrid::UpdateExtent()
{
    if (GetWidth() > 0 && GetHeight() > 0) SetPos(GetPos());
    Invalidate();
}

void DataGrid::SetPos(UiRect rc)
{
    ScrollableBox::SetPos(rc);
    UpdateEditorPos();
}

void DataGrid::SetVisible(bool visible)
{
    if (!visible) { ResetPointerGesture(); CancelEdit(); }
    ScrollableBox::SetVisible(visible);
}

void DataGrid::SetInternVisible(bool visible)
{
    if (!visible) { ResetPointerGesture(); CancelEdit(); }
    ScrollableBox::SetInternVisible(visible);
}

void DataGrid::SetEnabled(bool enabled)
{
    if (!enabled) { ResetPointerGesture(); CancelEdit(); }
    ScrollableBox::SetEnabled(enabled);
}

CSize DataGrid::CalcRequiredSize(const UiRect& viewport)
{
    UpdateColumnMetrics();
    int width = natural_width_;
    int height = header_height_ + row_count_ * row_height_;
    if (!GetScrollBarFloat()) {
        int v = GetVerticalScrollBar() ? GetVerticalScrollBar()->GetFixedWidth() : 0;
        int h = GetHorizontalScrollBar() ? GetHorizontalScrollBar()->GetFixedHeight() : 0;
        bool needsV = height > viewport.GetHeight();
        bool needsH = width > viewport.GetWidth() - (needsV ? v : 0);
        needsV = height > viewport.GetHeight() - (needsH ? h : 0);
        if (needsV) width += v;
        if (needsH) height += h;
    }
    return CSize(width, height);
}

UiRect DataGrid::Viewport() const
{
    UiRect rc = GetPaddingPos();
    if (!GetScrollBarFloat()) {
        if (IsVScrollBarValid()) rc.right -= GetVerticalScrollBar()->GetFixedWidth();
        if (IsHScrollBarValid()) rc.bottom -= GetHorizontalScrollBar()->GetFixedHeight();
    }
    return rc;
}

UiRect DataGrid::GetCellRect(int displayRow, int column) const
{
    const int position = GetColumnDisplayIndex(column);
    if (displayRow < -1 || displayRow >= row_count_ || position < 0) return UiRect();
    const UiRect viewport = Viewport();
    const int width = viewport.GetWidth();
    int left = viewport.left + ColumnOffset(position, width);
    if (position >= FixedColumnCount(width)) left -= GetScrollPos().cx;
    const int right = left + ColumnWidth(column, width);
    if (displayRow == -1) return UiRect(left, viewport.top, right, viewport.top + header_height_);
    const int top = viewport.top + header_height_ + displayRow * row_height_ - GetScrollPos().cy;
    return UiRect(left, top, right, top + row_height_);
}

UiRect DataGrid::GetVisibleCellRect(int displayRow, int sourceColumn) const
{
    UiRect cell = GetCellRect(displayRow, sourceColumn);
    if (cell.IsRectEmpty()) return UiRect();
    UiRect band = ColumnBand(sourceColumn, Viewport());
    if (displayRow >= 0) band.top += header_height_;
    cell.Intersect(band);
    return cell;
}

UiRect DataGrid::ActionButtonRect(const UiRect& cell, const std::wstring& label, IRenderContext* render) const
{
    const int maxW = (std::max)(0, cell.GetWidth() - cell_padding_ * 2);
    const int maxH = (std::max)(0, cell.GetHeight() - Pixels(10));
    if (maxW < Pixels(24) || maxH < Pixels(16)) return UiRect();
    int textW = Pixels(44);
    if (render && !label.empty()) {
        textW = render->MeasureText(label, font_, DT_SINGLELINE).GetWidth();
    } else if (!label.empty()) {
        textW = static_cast<int>(label.size()) * Pixels(13);
    }
    const int btnW = (std::min)(maxW, (std::max)(Pixels(52), textW + Pixels(20)));
    const int btnH = (std::min)(maxH, Pixels(28));
    const int left = cell.left + (cell.GetWidth() - btnW) / 2;
    const int top = cell.top + (cell.GetHeight() - btnH) / 2;
    return UiRect(left, top, left + btnW, top + btnH);
}

void DataGrid::EnsureRowVisible(int row)
{
    if (row < 0 || row >= row_count_) return;
    const int height = (std::max)(1, Viewport().GetHeight() - header_height_);
    const int top = row * row_height_;
    const int scroll = GetScrollPos().cy;
    if (top < scroll) SetScrollPosY(top);
    else if (top + row_height_ > scroll + height)
        SetScrollPosY(top + (std::min)(0, row_height_ - height));
}

void DataGrid::EnsureColumnVisible(int column)
{
    const int position = GetColumnDisplayIndex(column);
    const UiRect viewport = Viewport();
    const int width = viewport.GetWidth();
    const int count = FixedColumnCount(width);
    if (position < count || width <= 0) return;
    const int frozen = ColumnOffset(count, width);
    const int left = ColumnOffset(position, width);
    const int right = ColumnOffset(position + 1, width);
    const int scroll = GetScrollPos().cx;
    if (left < scroll + frozen || right - left > width - frozen) SetScrollPosX(left - frozen);
    else if (right > scroll + width) SetScrollPosX(right - width);
}

bool DataGrid::RowSelection::Contains(int row) const
{
    auto next = ranges.upper_bound(row);
    return next != ranges.begin() && row < std::prev(next)->second;
}

void DataGrid::RowSelection::Add(int first, int end)
{
    auto next = ranges.upper_bound(first);
    auto run = next;
    if (next != ranges.begin() && std::prev(next)->second >= first)
        run = std::prev(next);
    else
        run = ranges.emplace_hint(next, first, first);
    if (run->second >= end) return;
    count += end - run->second;
    run->second = end;
    while (next != ranges.end() && next->first <= end) {
        count -= (std::min)(end, next->second) - next->first;
        run->second = (std::max)(end, next->second);
        next = ranges.erase(next);
    }
}

void DataGrid::RowSelection::Toggle(int row)
{
    auto next = ranges.upper_bound(row);
    if (next == ranges.begin() || std::prev(next)->second <= row) {
        Add(row, row + 1);
        return;
    }
    auto run = std::prev(next);
    const int end = run->second;
    if (run->first == row) ranges.erase(run);
    else run->second = row;
    if (row + 1 < end) ranges.emplace_hint(next, row + 1, end);
    --count;
}

void DataGrid::UpdateSelectedRows() const
{
    if (!selected_rows_) return;
    // Preserve iterators to rows that remain selected when sorting or filtering the view.
    auto next = selected_rows_->begin();
    for (const auto& run : selection_.ranges) {
        while (next != selected_rows_->end() && *next < run.first) next = selected_rows_->erase(next);
        for (int row = run.first; row < run.second; ++row) {
            if (next != selected_rows_->end() && *next == row) ++next;
            else selected_rows_->emplace_hint(next, row);
        }
    }
    selected_rows_->erase(next, selected_rows_->end());
}

const std::set<int>& DataGrid::GetSelectedRows() const
{
    if (!selected_rows_) {
        selected_rows_ = std::make_unique<std::set<int>>();
        UpdateSelectedRows();
    }
    return *selected_rows_;
}

void DataGrid::SelectRow(int row, bool ctrl, bool shift)
{
    UpdateSelection(row, -1, ctrl, shift);
}

void DataGrid::SelectCell(int row, int column, bool ctrl, bool shift)
{
    if (column < 0 || static_cast<size_t>(column) >= columns_.size()) return;
    UpdateSelection(row, column, ctrl, shift);
}

void DataGrid::UpdateSelection(int row, int column, bool ctrl, bool shift)
{
    int source = GetSourceRow(row);
    if (source < 0) return;
    int previous = focus_;
    if (column >= 0 && !ctrl) {
        if (!shift || anchor_ < 0 || anchor_column_ < 0) {
            anchor_column_ = shift && previous >= 0 && focus_column_ >= 0 ? focus_column_ : column;
        }
        selection_column_ = column;
    } else {
        anchor_column_ = selection_column_ = -1;
    }
    if (column >= 0) focus_column_ = column;
    OnSelecting(ctrl, shift);
    if (!ctrl) selection_ = RowSelection();
    if (shift) {
        if (anchor_ < 0) anchor_ = previous < 0 ? row : previous;
        const int first = (std::min)(anchor_, row), last = (std::max)(anchor_, row);
        if (last - first + 1 == source_count_) {
            selection_.Add(0, source_count_);
        } else if (order_.empty()) {
            selection_.Add(GetSourceRow(first), GetSourceRow(last) + 1);
        } else {
            for (int i = first; i <= last; ++i) {
                const int selected = GetSourceRow(i);
                selection_.Add(selected, selected + 1);
            }
        }
    } else {
        anchor_ = row;
        selection_.Toggle(source);
    }
    if (selected_rows_ && ctrl && !shift) {
        if (selection_.Contains(source)) selected_rows_->insert(source);
        else selected_rows_->erase(source);
    } else {
        UpdateSelectedRows();
    }
    focus_ = row;
    EnsureRowVisible(row);
    if (column >= 0) EnsureColumnVisible(column);
    Invalidate();
    if (GetWindow()) GetWindow()->SendNotify(this, kEventSelect, row, previous);
}

bool DataGrid::IsCellSelected(int row, int column) const
{
    if (column < 0 || static_cast<size_t>(column) >= columns_.size() ||
        !selection_.Contains(GetSourceRow(row))) return false;
    if (!IsCellSelection()) return true;
    int first = GetColumnDisplayIndex(anchor_column_), last = GetColumnDisplayIndex(selection_column_);
    if (first > last) std::swap(first, last);
    const int index = GetColumnDisplayIndex(column);
    return first <= index && index <= last;
}

bool DataGrid::BuildSelectionText(std::wstring& text) const
{
    text.clear();
    if (!selection_.count || columns_.empty()) return false;
    const auto& visual = GetColumnOrder();
    int first = 0, last = static_cast<int>(visual.size()) - 1;
    const bool cellRange = IsCellSelection();
    if (cellRange) {
        first = GetColumnDisplayIndex(anchor_column_);
        last = GetColumnDisplayIndex(selection_column_);
        if (first < 0 || last < 0) return false;
        if (first > last) std::swap(first, last);
    }
    std::vector<int> copyColumns;
    for (int i = first; i <= last; ++i) {
        const int column = visual[i];
        if (cellRange || columns_[column].editor != EditorType::Action)
            copyColumns.push_back(column);
    }
    if (copyColumns.empty()) return false;

    bool firstRow = true;
    auto appendRow = [&](int source) {
        if (!firstRow) text += L"\r\n";
        firstRow = false;
        for (size_t i = 0; i < copyColumns.size(); ++i) {
            if (i) text += L'\t';
            const int column = copyColumns[i];
            if (columns_[column].editor != EditorType::Action)
                AppendTsvField(text, ReadSourceCell(source, column));
        }
    };
    if (order_.empty() || selection_.count == 1) {
        for (const auto& run : selection_.ranges)
            for (int source = run.first; source < run.second; ++source) appendRow(source);
    } else {
        size_t remaining = selection_.count;
        for (int row = 0; row < row_count_ && remaining; ++row) {
            const int source = GetSourceRow(row);
            if (selection_.Contains(source)) {
                appendRow(source);
                --remaining;
            }
        }
    }
    return !firstRow;
}

std::wstring DataGrid::GetSelectionText() const
{
    std::wstring text;
    BuildSelectionText(text);
    return text;
}

bool DataGrid::CopySelectionToClipboard() const
{
    std::wstring text;
    return GetWindow() && BuildSelectionText(text) && CopyTextToClipboard(text);
}

bool DataGrid::CopyTextToClipboard(const std::wstring& text) const
{
    HWND owner = GetWindow() ? GetWindow()->GetHWND() : nullptr;
    if (!owner) return false;
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL data = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!data) return false;
    void* buffer = ::GlobalLock(data);
    if (buffer) {
        memcpy(buffer, text.c_str(), bytes);
        ::GlobalUnlock(data);
        if (::OpenClipboard(owner)) {
            const bool transferred = ::EmptyClipboard() && ::SetClipboardData(CF_UNICODETEXT, data) != nullptr;
            ::CloseClipboard();
            if (transferred) return true;
        }
    }
    ::GlobalFree(data);
    return false;
}

bool DataGrid::IsStretchColumn(size_t column) const
{
    return stretch_column_ == static_cast<int>(column) ||
           (stretch_column_ == -2 && !column_order_.empty() && static_cast<int>(column) == column_order_.back());
}

int DataGrid::ColumnOffset(int displayIndex, int viewportWidth) const
{
    if (displayIndex == 0) return 0;
    const int stretch = stretch_column_ == -2 ? static_cast<int>(column_order_.size()) - 1
                                              : GetColumnDisplayIndex(stretch_column_);
    const int extra = stretch >= 0 && stretch < displayIndex ? (std::max)(0, viewportWidth - natural_width_) : 0;
    return column_offsets_[displayIndex] + extra;
}

// First display column whose right edge is beyond the given logical pixel.
int DataGrid::ColumnAtOffset(int offset, int viewportWidth) const
{
    int begin = 0, end = static_cast<int>(column_order_.size());
    while (begin < end) {
        const int mid = begin + (end - begin) / 2;
        if (ColumnOffset(mid + 1, viewportWidth) <= offset) begin = mid + 1;
        else end = mid;
    }
    return begin;
}

int DataGrid::FixedColumnCount(int viewportWidth) const
{
    if (frozen_columns_.empty() || column_order_.empty()) return 0;
    const int count = static_cast<int>(frozen_columns_.size());
    if (natural_width_ <= viewportWidth) return count;
    // If the configured frozen band itself is too wide, keep a prefix fixed
    // and allow scrolling through the rest. Resizing restores the full band.
    const int limit = (std::max)(0, viewportWidth - Pixels(24));
    return static_cast<int>(std::upper_bound(column_offsets_.begin(), column_offsets_.begin() + count + 1,
                                             limit) - column_offsets_.begin()) - 1;
}

UiRect DataGrid::ColumnBand(int sourceColumn, UiRect viewport) const
{
    const int count = FixedColumnCount(viewport.GetWidth());
    const int split = viewport.left + ColumnOffset(count, viewport.GetWidth());
    if (GetColumnDisplayIndex(sourceColumn) < count) viewport.right = split;
    else viewport.left = split;
    return viewport;
}

int DataGrid::ColumnWidth(size_t column, int viewportWidth) const
{
    int width = Pixels(columns_[column].width);
    if (IsStretchColumn(column)) width += (std::max)(0, viewportWidth - natural_width_);
    return width;
}

int DataGrid::ColumnAt(int x, bool divider) const
{
    const UiRect viewport = Viewport();
    if (x < viewport.left || x >= viewport.right) return -1;
    const int width = viewport.GetWidth();
    const int count = FixedColumnCount(width);
    const int split = viewport.left + ColumnOffset(count, width);
    const int tolerance = Pixels(4);
    if (divider && count && abs(x - split) <= tolerance) return column_order_[count - 1];
    const bool fixed = x < split;
    const int scroll = fixed ? 0 : GetScrollPos().cx;
    const int offset = x - viewport.left + scroll;
    const int pos = (std::max)(fixed ? 0 : count, ColumnAtOffset(offset - (divider ? tolerance + 1 : 0), width));
    if (pos >= (fixed ? count : static_cast<int>(columns_.size()))) return -1;
    if (divider) {
        const int edge = viewport.left + ColumnOffset(pos + 1, width) - scroll;
        if (abs(edge - x) > tolerance || edge <= (fixed ? viewport.left : split) || edge > viewport.right)
            return -1;
    }
    return column_order_[pos];
}

int DataGrid::RowAt(int y) const
{
    const UiRect viewport = Viewport();
    if (y < viewport.top + header_height_ || y >= viewport.bottom) return -1;
    int row = (y - viewport.top - header_height_ + GetScrollPos().cy) / row_height_;
    return (row >= 0 && row < row_count_) ? row : -1;
}

DataGrid::CellContext DataGrid::DescribeCell(int row, int column, const UiRect& bounds, const std::wstring* text) const
{
    return {GetSourceRow(row), column, bounds, text ? *text : GetCellText(row, column),
            IsCellSelected(row, column), row == focus_ && column == focus_column_,
            row == hover_action_row_ && column == hover_action_col_,
            row == pressed_action_row_ && column == pressed_action_col_};
}

std::wstring DataGrid::GetCellToolTip(int row, int column) const
{
    if (GetSourceRow(row) >= 0 && column >= 0 && column < static_cast<int>(columns_.size())) {
        const auto& tip = columns_[column].cellTemplate.toolTip;
        if (tip) return tip(DescribeCell(row, column, GetCellRect(row, column)));
    }
    return Control::GetToolTipText();
}

std::wstring DataGrid::GetToolTipText() const
{
    if (!GetWindow()) return Control::GetToolTipText();
    CPoint point(GetWindow()->GetLastMousePos());
    point.Offset(GetScrollOffset());
    return Viewport().IsPointIn(point) ? GetCellToolTip(RowAt(point.y), ColumnAt(point.x, false))
                                       : Control::GetToolTipText();
}

bool DataGrid::CanToggleCheck(int row, int column) const
{
    return IsEnabled() && editable_ && !projected_ && (!reader_ || on_commit_) &&
           (!can_edit_ || can_edit_(GetSourceRow(row), column));
}

bool DataGrid::HitCellAction(int row, int column, CPoint point) const
{
    if (row < 0 || column < 0) return false;
    const auto& schema = columns_[column];
    const UiRect cell = GetCellRect(row, column);
    if (schema.cellTemplate.invoke)
        return !schema.cellTemplate.hitTest || schema.cellTemplate.hitTest(DescribeCell(row, column, cell), point);
    if (schema.editor == EditorType::Check)
        return CheckRect(cell).IsPointIn(point) && CanToggleCheck(row, column);
    if (schema.editor != EditorType::Action) return false;
    return ActionButtonRect(cell, schema.actionText.empty() ? GetCellText(row, column) : schema.actionText).IsPointIn(point);
}

bool DataGrid::InvokeCell(int row, int column)
{
    if (GetSourceRow(row) < 0 || column < 0 || column >= static_cast<int>(columns_.size())) return false;
    auto invoke = columns_[column].cellTemplate.invoke;
    if (invoke) {
        invoke(DescribeCell(row, column, GetCellRect(row, column)));
        return true;
    }
    if (columns_[column].editor == EditorType::Check) {
        if (CanToggleCheck(row, column))
            StoreCellValue(GetSourceRow(row), column, CheckedValue(GetCellText(row, column)) ? L"false" : L"true");
        return true;
    }
    if (columns_[column].editor != EditorType::Action) return false;
    auto action = on_action_;
    if (action) action(GetSourceRow(row), column);
    return true;
}

bool DataGrid::CanEditCell(int displayRow, int column) const
{
    if (!editable_ || !IsEnabled()) return false;
    int source = GetSourceRow(displayRow);
    if (source < 0 || column < 0 || static_cast<size_t>(column) >= columns_.size()) return false;
    const EditorType type = columns_[column].editor;
    const auto& cellTemplate = columns_[column].cellTemplate;
    if (type == EditorType::Custom && (!cellTemplate.createEditor || !cellTemplate.readEditor || !cellTemplate.writeEditor))
        return false;
    if (type != EditorType::Text && type != EditorType::Number && type != EditorType::Combo &&
        type != EditorType::HotKey && type != EditorType::Custom) return false;
    if (can_edit_ && !can_edit_(source, column)) return false;
    return true;
}

void DataGrid::ClearEditError()
{
    if (!edit_error_.empty()) {
        edit_error_.clear();
        UpdateEditorBorder();
        Invalidate();
    }
}

void DataGrid::UpdateEditorBorder()
{
    if (!active_editor_) return;
    const DWORD& border = edit_error_.empty() ? editor_border_color_ : editor_error_border_color_;
    active_editor_->SetBorderColor(skin_colors_.Name(border));
}

void DataGrid::UpdateEditorPos()
{
    if (!active_editor_ || edit_row_ < 0 || edit_column_ < 0) return;
    UiRect cell = GetCellRect(edit_row_, edit_column_);
    UiRect body = ColumnBand(edit_column_, Viewport());
    body.top += header_height_;
    if (cell.bottom <= body.top || cell.top >= body.bottom ||
        cell.right <= body.left || cell.left >= body.right) {
        active_editor_->SetVisible(false);
        return;
    }
    UiRect placed = cell;
    placed.left = (std::max)(body.left, placed.left + Pixels(2));
    placed.right = (std::min)(body.right, placed.right - Pixels(2));
    placed.top = (std::max)(body.top, placed.top + Pixels(3));
    placed.bottom = (std::min)(body.bottom, placed.bottom - Pixels(3));
    if (placed.GetWidth() < Pixels(12) || placed.GetHeight() < Pixels(12)) {
        active_editor_->SetVisible(false);
        return;
    }
    active_editor_->SetVisible(true);
    active_editor_->SetPos(placed);
}

bool DataGrid::BeginEdit(int displayRow, int column)
{
    if (!CanEditCell(displayRow, column)) return false;
    skin_colors_.Refresh();
    if (active_editor_) {
        if (edit_row_ == displayRow && edit_column_ == column) return true;
        const int targetSource = GetSourceRow(displayRow);
        const auto version = binding_version_;
        const auto alive = GetWeakFlag();
        if (!CommitEdit() || alive.expired() || version != binding_version_) return false;
        displayRow = GetDisplayRow(targetSource);
        if (!CanEditCell(displayRow, column)) return false;
    }

    const auto version = binding_version_;
    const auto alive = GetWeakFlag();
    const int source = GetSourceRow(displayRow);
    SelectCell(displayRow, column);
    if (alive.expired() || version != binding_version_ || IsEditing()) return false;
    displayRow = GetDisplayRow(source);
    if (!CanEditCell(displayRow, column)) return false;

    const std::wstring current = GetCellText(displayRow, column);
    const EditorType type = columns_[column].editor;

    Control* editor = nullptr;
    RichEdit* textEditor = nullptr;
    InlineComboEditor* comboEditor = nullptr;

    if (type == EditorType::Text || type == EditorType::Number) {
        auto onCommit = [this]() { return CommitEdit(); };
        auto onCancel = [this]() { CancelEdit(); };
        auto onTab = [this](int dir) { MoveEditByTab(dir); };
        auto onDirty = [this]() { ClearEditError(); };

        if (type == EditorType::Number) {
            auto* num = new GridTextEditor<NumberEdit>(onCommit, onCancel, onTab, onDirty);
            num->SetIntOnly(false);
            num->SetAllowNegative(true);
            textEditor = num;
        } else {
            auto* txt = new GridTextEditor<RichEdit>(onCommit, onCancel, onTab, onDirty);
            txt->SetAttribute(L"multiline", L"false");
            txt->SetAttribute(L"autohscroll", L"true");
            txt->SetWantTab(false);
            textEditor = txt;
        }
        textEditor->SetBorderSize(2);
        textEditor->SetBorderRound(CSize(4, 4));
        textEditor->SetBkColor(skin_colors_.Name(editor_bk_color_));
        textEditor->SetBorderColor(skin_colors_.Name(editor_border_color_));
        textEditor->SetAttribute(L"padding", L"6,0,6,0");
        textEditor->SetAttribute(L"align", L"left,vcenter");
        textEditor->SetAttribute(L"normaltextcolor", skin_colors_.Name(text_color_));
        if (!font_.empty()) textEditor->SetFont(font_);
        if (!editor_class_.empty()) {
            input_detail::SetPartClass(textEditor, this, editor_class_);
        }
        textEditor->SetWantTab(true);
        textEditor->SetText(current);
        textEditor->AttachKillFocus([this](EventArgs*) {
            if (!closing_editor_) LeaveCell();
            return true;
        });
        editor = textEditor;
    } else if (type == EditorType::Combo) {
        comboEditor = new InlineComboEditor(this, columns_[column].options, current);
        comboEditor->ApplyStyle(font_, skin_colors_.Name(text_color_), skin_colors_.Name(editor_bk_color_),
                                skin_colors_.Name(editor_border_color_),
                                drop_bk_color_, drop_text_color_, drop_selection_color_);
        if (!combo_editor_class_.empty()) {
            input_detail::SetPartClass(comboEditor, this, combo_editor_class_);
        }
        comboEditor->AttachKillFocus([this](EventArgs*) {
            if (!closing_editor_) LeaveCell();
            return true;
        });
        editor = comboEditor;
    } else {
        if (type == EditorType::HotKey) {
            auto* hotkey = new HotKeyBox;
            if (!hotkey->SetValue(current)) { delete hotkey; return false; }
            hotkey->SetBkColor(skin_colors_.Name(editor_bk_color_));
            hotkey->SetBorderSize(1);
            editor = hotkey;
        } else {
            const auto& cellTemplate = columns_[column].cellTemplate;
            editor = cellTemplate.createEditor(DescribeCell(displayRow, column, GetCellRect(displayRow, column)));
            if (editor) cellTemplate.writeEditor(editor, current);
        }
        if (editor) editor->AttachKillFocus([this](EventArgs*) {
            if (!closing_editor_) LeaveCell();
            return true;
        });
    }

    if (!editor) return false;

    editor->SetFloat(true);
    edit_source_ = source;
    edit_row_ = displayRow;
    edit_column_ = column;
    edit_error_.clear();
    active_editor_ = editor;
    active_text_editor_ = textEditor;
    active_combo_editor_ = comboEditor;
    active_editor_type_ = type;

    SetMouseChildEnabled(true);
    Add(editor);
    UpdateEditorPos();
    if (GetWindow()) {
        editor->SetFocus();
        if (textEditor) textEditor->SetSelAll();
        if (comboEditor) comboEditor->OpenPopup();
    }
    Invalidate();
    return true;
}

std::wstring DataGrid::GetEditorText() const
{
    if (active_text_editor_) return active_text_editor_->GetText();
    if (active_combo_editor_) return active_combo_editor_->GetValue();
    if (active_editor_type_ == EditorType::HotKey) return static_cast<HotKeyBox*>(active_editor_)->GetValue();
    if (active_editor_type_ == EditorType::Custom) return columns_[edit_column_].cellTemplate.readEditor(active_editor_);
    return {};
}

void DataGrid::SetEditorText(const std::wstring& text)
{
    if (active_text_editor_) {
        active_text_editor_->SetText(text);
        ClearEditError();
    } else if (active_combo_editor_) {
        active_combo_editor_->SetValue(text);
        ClearEditError();
    } else if (active_editor_type_ == EditorType::HotKey) {
        if (static_cast<HotKeyBox*>(active_editor_)->SetValue(text)) ClearEditError();
    } else if (active_editor_type_ == EditorType::Custom) {
        columns_[edit_column_].cellTemplate.writeEditor(active_editor_, text);
        ClearEditError();
    }
}

void DataGrid::CloseEditor(bool restoreFocus)
{
    if (!active_editor_ || closing_editor_) return;
    closing_editor_ = true;
    OnClosingEditor();

    Control* editor = active_editor_;
    if (active_combo_editor_) active_combo_editor_->ClosePopup();

    active_editor_ = nullptr;
    active_text_editor_ = nullptr;
    active_combo_editor_ = nullptr;
    active_editor_type_ = EditorType::None;
    edit_source_ = edit_row_ = -1;
    edit_column_ = -1;
    edit_error_.clear();

    editor->SetVisible(false);
    SetAutoDestroy(false);
    Remove(editor);
    SetAutoDestroy(true);
    SetMouseChildEnabled(false);

    if (GetWindow()) {
        GetWindow()->ReapObjects(editor);
        if (restoreFocus) SetFocus();
    }
    editor->SetWindow(nullptr, nullptr, false);
    RetiredPool(this).emplace_back(editor);

    closing_editor_ = false;
    Invalidate();
}

bool DataGrid::CommitEdit()
{
    if (!active_editor_) return false;
    if (edit_source_ < 0 || GetSourceRow(edit_row_) != edit_source_) {
        CloseEditor(false);
        return false;
    }
    return StoreCellValue(edit_source_, edit_column_, GetEditorText());
}

bool DataGrid::StoreCellValue(int sourceRow, int column, const std::wstring& newValue)
{
    if (committing_) return false;
    const auto version = binding_version_;
    const auto alive = GetWeakFlag();
    const auto* editor = active_editor_;
    const auto validate = validator_;
    const auto commit = on_commit_;
    committing_ = true;
    std::wstring error;
    try {
        if (validate) error = validate(sourceRow, column, newValue);
        if (alive.expired()) return false;
        if (error.empty() && version == binding_version_ && editor == active_editor_ && commit &&
            !commit(sourceRow, column, newValue))
            error = L"Invalid value";
    } catch (...) {
        if (!alive.expired()) committing_ = false;
        throw;
    }
    if (alive.expired()) return false;
    committing_ = false;
    if (version != binding_version_ || editor != active_editor_) return false;
    if (!error.empty()) {
        edit_error_ = std::move(error);
        UpdateEditorBorder();
        Invalidate();
        return false;
    }

    if (!reader_ && static_cast<size_t>(sourceRow) < rows_.size()) {
        Row& row = rows_[sourceRow];
        if (row.size() <= static_cast<size_t>(column)) {
            row.resize(static_cast<size_t>(column) + 1);
        }
        row[column] = newValue;
    }

    if (active_editor_) CloseEditor(true);
    else { edit_error_.clear(); Invalidate(); }
    if (alive.expired() || version != binding_version_) return false;
    if (!filter_.empty() || column == sort_column_)
        RebuildView(GetSourceRow(focus_), GetSourceRow(anchor_));
    if (GetWindow()) {
        GetWindow()->SendNotify(this, kEventValueChange, static_cast<WPARAM>(sourceRow), static_cast<LPARAM>(column));
    }
    return true;
}

void DataGrid::CancelEdit()
{
    CloseEditor(true);
}

bool DataGrid::LeaveCell()
{
    if (!IsEditing() || CommitEdit()) return true;
    // The pager receives focus on mouse-down, before it requests a page on click.
    // Keep a rejected paged draft available for correction throughout that handoff.
    if (page_size_) return false;
    CancelEdit();
    return true;
}

void DataGrid::MoveEditByTab(int direction)
{
    const int curRow = edit_row_;
    const int source = GetSourceRow(curRow);
    const int curCol = edit_column_;
    if (curRow < 0 || curCol < 0) return;
    if (!CommitEdit()) return;

    const auto& order = GetColumnOrder();
    int r = GetDisplayRow(source);
    int display = GetColumnDisplayIndex(curCol);
    if (r < 0 || display < 0) return;
    while (true) {
        display += direction;
        if (display >= static_cast<int>(order.size())) { display = 0; ++r; }
        else if (display < 0) { display = static_cast<int>(order.size()) - 1; --r; }
        if (r < 0 || r >= row_count_) return;
        if (CanEditCell(r, order[display])) {
            BeginEdit(r, order[display]);
            return;
        }
    }
}

std::wstring DataGrid::GetHeaderText(int column) const
{
    return columns_[column].title;
}

DataGrid::SortIndicator DataGrid::GetSortIndicator(int column) const
{
    if (column != sort_column_) return SortIndicator::None;
    return ascending_ ? SortIndicator::Ascending : SortIndicator::Descending;
}

void DataGrid::PaintCell(IRenderContext* render, const UiRect& fullCell, int row, int column)
{
    const bool header = row < 0;
    if (!header && IsCellSelection() && IsCellSelected(row, column))
        render->DrawColor(fullCell, selection_color_);
    const auto& cellTemplate = columns_[column].cellTemplate;
    if (!header && cellTemplate.paint) {
        AutoClip clip(render, fullCell);
        cellTemplate.paint(render, DescribeCell(row, column, fullCell));
    } else if (!header && columns_[column].editor == EditorType::Check) {
        const UiRect box = CheckRect(fullCell);
        if (!box.IsRectEmpty()) {
            const bool checked = CheckedValue(GetCellText(row, column));
            render->DrawColor(box, checked ? action_pushed_color_ : action_bk_color_);
            render->DrawRect(box, (std::max)(1, Pixels(1)), action_border_color_ ? action_border_color_ : text_color_);
            if (checked) {
                const int x = box.left, y = box.top, w = box.GetWidth(), h = box.GetHeight();
                auto pen = GlobalManager::CreatePen(action_text_color_, (std::max)(1, Pixels(2)));
                render->DrawLine(pen.get(), x + w / 5, y + h / 2, x + 2 * w / 5, y + 3 * h / 4);
                render->DrawLine(pen.get(), x + 2 * w / 5, y + 3 * h / 4, x + 4 * w / 5, y + h / 4);
            }
        }
    } else if (!header && columns_[column].editor == EditorType::Action) {
        std::wstring label = columns_[column].actionText.empty()
            ? GetCellText(row, column)
            : columns_[column].actionText;
        UiRect btn = ActionButtonRect(fullCell, label, render);
        if (!btn.IsRectEmpty()) {
            const bool pressed = (pressed_action_row_ == row && pressed_action_col_ == column);
            const bool hot = (hover_action_row_ == row && hover_action_col_ == column);
            const DWORD fill = pressed ? action_pushed_color_ : (hot ? action_hot_color_ : action_bk_color_);
            auto path = GlobalManager::CreatePath();
            AddRoundRectPath(path.get(), btn, Pixels(5));
            auto brush = GlobalManager::CreateBrush(fill);
            render->FillPath(path.get(), brush.get());
            if (action_border_color_) {
                auto pen = GlobalManager::CreatePen(action_border_color_, (std::max)(1, Pixels(1)));
                render->DrawPath(path.get(), pen.get());
            }
            if (!label.empty()) {
                render->DrawText(btn, label, action_text_color_, font_,
                                 DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        }
    } else {
        std::wstring text = header ? GetHeaderText(column) : GetCellText(row, column);
        UiRect cell = fullCell;
        cell.left += cell_padding_;
        cell.right -= cell_padding_;
        const auto& font = header && !header_font_.empty() ? header_font_ : font_;
        if (header) {
            const auto indicator = GetSortIndicator(column);
            const int half = Pixels(4);
            if (indicator != SortIndicator::None && cell.GetWidth() >= half * 2 && cell.GetHeight() >= half) {
                const int gap = Pixels(4);
                const int labelWidth = text.empty() ? 0 : render->MeasureText(text, font, DT_SINGLELINE).GetWidth();
                const int left = (std::min)(cell.right - half * 2, cell.left + labelWidth + (text.empty() ? 0 : gap));
                const int top = cell.top + (cell.GetHeight() - half) / 2;
                const int base = indicator == SortIndicator::Descending ? top : top + half;
                const int tip = indicator == SortIndicator::Descending ? top + half : top;
                auto path = GlobalManager::CreatePath();
                path->AddLine(left, base, left + half * 2, base);
                path->AddLine(left + half * 2, base, left + half, tip);
                path->CloseFigure();
                auto brush = GlobalManager::CreateBrush(header_text_color_ ? header_text_color_ : text_color_);
                render->FillPath(path.get(), brush.get());
                cell.right = left - gap;
            }
        }
        if (!header && !cell.IsRectEmpty()) PaintCellPrefix(render, row, column, cell, text_color_, font);
        if (!header && !cell.IsRectEmpty() && cellTemplate.icon) {
            auto context = DescribeCell(row, column, fullCell, &text);
            PaintIcon(render, cell, cellTemplate.icon(context));
        }
        if (!cell.IsRectEmpty() && !text.empty()) {
            CellStyle style = {header ? header_text_color_ : 0, 0};
            if (!header && presentation_)
                style = presentation_(GetSourceRow(row), column, text);
            if (style.pillColor) PaintPill(render, cell, text, font, style.pillColor);
            render->DrawText(cell, text, style.textColor ? style.textColor : text_color_,
                             font, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    if (!header && editable_ && row == focus_ && column == focus_column_ &&
        !active_editor_ && active_cell_border_color_) {
        UiRect focusRc = fullCell;
        focusRc.Deflate(Pixels(1), Pixels(1));
        if (!focusRc.IsRectEmpty()) {
            render->DrawRect(focusRc, (std::max)(1, Pixels(1)), active_cell_border_color_);
        }
    }
    if (vertical_lines_)
        render->DrawColor(UiRect(fullCell.right - 1, fullCell.top, fullCell.right, fullCell.bottom), line_color_);
}

void DataGrid::PaintLine(IRenderContext* render, const UiRect& line, int row)
{
    if (row < 0) render->DrawColor(line, header_color_);
    else if (!IsCellSelection() && selection_.Contains(GetSourceRow(row))) render->DrawColor(line, selection_color_);
    else if (hover_row_color_ && row == hover_row_) render->DrawColor(line, hover_row_color_);

    const int width = line.GetWidth();
    const int fixed = FixedColumnCount(width);
    const int split = line.left + ColumnOffset(fixed, width);
    auto paintBand = [&](UiRect band, int begin, int end, int scroll) {
        if (band.IsRectEmpty() || begin >= end) return;
        AutoClip clip(render, band, begin > 0 || end < static_cast<int>(columns_.size()));
        int position = (std::max)(begin, ColumnAtOffset(band.left - line.left + scroll, width));
        int left = line.left + ColumnOffset(position, width) - scroll;
        for (; position < end && left < band.right; ++position) {
            const int column = column_order_[position];
            const int right = left + ColumnWidth(column, width);
            PaintCell(render, UiRect(left, line.top, right, line.bottom), row, column);
            left = right;
        }
    };
    paintBand(UiRect(line.left, line.top, split, line.bottom), 0, fixed, 0);
    paintBand(UiRect(split, line.top, line.right, line.bottom), fixed, static_cast<int>(columns_.size()), GetScrollPos().cx);
    if (fixed > 0 && fixed < static_cast<int>(columns_.size())) {
        const int border = (std::max)(1, Pixels(2));
        render->DrawColor(UiRect(split - border, line.top, split, line.bottom), line_color_);
    }
    if (row >= 0 && row == focus_ && IsFocused())
        render->DrawColor(UiRect(line.left, line.top, line.left + Pixels(2), line.bottom), text_color_);
    render->DrawColor(UiRect(line.left, line.bottom - 1, line.right, line.bottom), line_color_);
}

void DataGrid::PaintText(IRenderContext* render)
{
    skin_colors_.Refresh();
    FlushRetired(this);
    UiRect viewport = Viewport();
    if (viewport.IsRectEmpty()) return;
    AutoClip clip(render, viewport);
    UiRect header = viewport;
    header.bottom = header.top + header_height_;
    PaintLine(render, header, -1);
    PaintColumnDropMarker(render);
    UiRect body = viewport;
    body.top = header.bottom;
    if (body.IsRectEmpty()) return;
    AutoClip bodyClip(render, body);
    const int offset = GetScrollPos().cy;
    int row = offset / row_height_;
    int top = body.top - offset % row_height_;
    for (; row < row_count_ && top < body.bottom; ++row, top += row_height_)
        PaintLine(render, UiRect(body.left, top, body.right, top + row_height_), row);
}

void DataGrid::PaintEditError(IRenderContext* render)
{
    if (!active_editor_ || !active_editor_->IsVisible() || edit_error_.empty()) return;
    const UiRect editorRc = active_editor_->GetPos();
    const UiRect viewport = ColumnBand(edit_column_, Viewport());
    const UiRect measured = render->MeasureText(edit_error_, font_, DT_SINGLELINE);
    const int padX = Pixels(10);
    const int padY = Pixels(4);
    const int w = (std::min)(viewport.GetWidth() - Pixels(8), measured.GetWidth() + padX * 2);
    if (w <= 0) return;
    const int h = (std::max)(Pixels(24), measured.GetHeight() + padY * 2);
    int left = (std::max)(viewport.left + Pixels(4), (std::min)(editorRc.left, viewport.right - w - Pixels(4)));
    int top = editorRc.bottom + Pixels(3);
    if (top + h > viewport.bottom - Pixels(2)) {
        top = (std::max)(viewport.top + header_height_ + Pixels(2), editorRc.top - h - Pixels(3));
    }
    UiRect tip(left, top, left + w, top + h);
    auto path = GlobalManager::CreatePath();
    AddRoundRectPath(path.get(), tip, Pixels(5));
    auto brush = GlobalManager::CreateBrush(editor_error_bk_color_);
    render->FillPath(path.get(), brush.get());
    auto pen = GlobalManager::CreatePen(editor_error_border_color_, (std::max)(1, Pixels(1)));
    render->DrawPath(path.get(), pen.get());
    UiRect textRc = tip;
    textRc.left += padX;
    textRc.right -= padX;
    render->DrawText(textRc, edit_error_, editor_error_text_color_, font_,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void DataGrid::PaintChild(IRenderContext* render, const UiRect& rcPaint)
{
    if (active_editor_ && active_editor_->IsVisible()) {
        UiRect body = Viewport();
        body.top += header_height_;
        if (!body.IsRectEmpty()) {
            AutoClip clip(render, body);
            active_editor_->AlphaPaint(render, rcPaint);
            PaintEditError(render);
        }
    }
    if (m_pHorizontalScrollBar && m_pHorizontalScrollBar->IsVisible()) {
        m_pHorizontalScrollBar->AlphaPaint(render, rcPaint);
    }
    if (m_pVerticalScrollBar && m_pVerticalScrollBar->IsVisible()) {
        m_pVerticalScrollBar->AlphaPaint(render, rcPaint);
    }
}

UINT DataGrid::GetControlFlags() const
{
    return IsKeyboardEnabled() && IsEnabled() ? UIFLAG_TABSTOP : UIFLAG_DEFAULT;
}

void DataGrid::SetWindow(Window* window, Box* parent, bool init)
{
    if (gesture_window_ != window) {
        ResetPointerGesture();
        if (gesture_window_ && !gesture_window_life_.expired()) gesture_window_->RemoveMessageFilter(this);
        gesture_window_ = window;
        if (window) {
            gesture_window_life_ = window->GetWeakFlag();
            window->AddMessageFilter(this);
        }
    }
    ScrollableBox::SetWindow(window, parent, init);
}

void DataGrid::ResetPointerGesture()
{
    const bool redraw = drop_display_index_ >= 0 || pressed_action_col_ >= 0;
    column_scroll_timer_.Cancel();
    column_scroll_step_ = 0;
    reordering_ = extending_cells_ = native_button_up_ = false;
    pressed_column_ = drag_column_ = drop_display_index_ = -1;
    pressed_action_row_ = pressed_action_col_ = -1;
    SetMouseFocused(false);
    if (redraw) Invalidate();
}

LRESULT DataGrid::MessageHandler(UINT message, WPARAM key, LPARAM, BOOL& handled)
{
    handled = FALSE;
    if (active_editor_ && (active_editor_type_ == EditorType::Custom || active_editor_type_ == EditorType::HotKey) &&
        GetWindow() && GetWindow()->GetFocus() == active_editor_ &&
        (message == WM_KEYDOWN || message == WM_CHAR) &&
        (key == VK_ESCAPE || key == VK_RETURN || key == VK_TAB) &&
        ::GetKeyState(VK_CONTROL) >= 0 && ::GetKeyState(VK_MENU) >= 0) {
        handled = TRUE;
        if (message == WM_KEYDOWN) {
            if (key == VK_ESCAPE) CancelEdit();
            else if (key == VK_RETURN) CommitEdit();
            else MoveEditByTab(::GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
        }
        return 0;
    }
    if (!IsMouseFocused()) return 0;
    // Window::ReleaseCapture runs inside WM_LBUTTONUP, before the grid receives
    // its normal mouse-up event. An external capture change cancels the gesture.
    if (message == WM_LBUTTONUP) native_button_up_ = true;
    else if ((message == WM_CAPTURECHANGED && !native_button_up_) || message == WM_CANCELMODE)
        ResetPointerGesture();
    return 0;
}

void DataGrid::UpdateColumnDrop(CPoint point)
{
    const UiRect view = Viewport();
    int target = -1;
    int scroll = 0;
    if (view.IsPointIn(point) && point.y < view.top + header_height_) {
        const int over = ColumnAt(point.x, false);
        if (over >= 0 && IsColumnFrozen(over) == IsColumnFrozen(pressed_column_)) {
            target = GetColumnDisplayIndex(over);
            // Keeping the pointer near a scrolling edge exposes further columns without
            // releasing the header. A frozen pane has its own stationary hit targets.
            if (target >= FixedColumnCount(view.GetWidth()) && GetWindow() && GetWindow()->IsCaptureControl(this)) {
                const UiRect band = ColumnBand(over, view);
                const int edge = (std::min)(Pixels(18), band.GetWidth() / 3);
                const int offset = GetScrollPos().cx;
                if (point.x < band.left + edge && offset > 0) scroll = -Pixels(16);
                else if (point.x >= band.right - edge && offset < GetScrollRange().cx) scroll = Pixels(16);
            }
        }
    }
    drop_point_ = point;
    if (scroll != column_scroll_step_) {
        column_scroll_timer_.Cancel();
        column_scroll_step_ = scroll;
        if (scroll) {
            auto life = column_scroll_timer_.GetWeakFlag();
            TimerManager::GetInstance()->AddCancelableTimer(life, [this, life]() {
                SetScrollPosX(GetScrollPos().cx + column_scroll_step_);
                if (!life.expired()) UpdateColumnDrop(drop_point_);
            }, 45, TimerManager::REPEAT_FOREVER);
        }
    }
    if (target != drop_display_index_) {
        drop_display_index_ = target;
        Invalidate();
    }
}

void DataGrid::PaintColumnDropMarker(IRenderContext* render)
{
    if (!reordering_ || !IsColumnReorderable() || drop_display_index_ < 0 ||
        drop_display_index_ >= static_cast<int>(GetColumnOrder().size())) return;
    const int from = GetColumnDisplayIndex(pressed_column_);
    if (from < 0 || from == drop_display_index_) return;
    UiRect marker = GetVisibleCellRect(-1, GetColumnOrder()[drop_display_index_]);
    if (marker.IsRectEmpty()) return;
    const int width = (std::min)(marker.GetWidth(), (std::max)(1, Pixels(3)));
    if (from < drop_display_index_) marker.left = marker.right - width;
    else marker.right = marker.left + width;
    render->DrawColor(marker, active_cell_border_color_ ? active_cell_border_color_ : text_color_);
}

bool DataGrid::HandleKey(TCHAR key, bool ctrl, bool shift)
{
    if (key == VK_ESCAPE && IsMouseFocused()) { ResetPointerGesture(); return true; }
    if (ctrl && key == 'C') { CopySelectionToClipboard(); return true; }
    if (!row_count_) return false;
    if (!ctrl && !shift && (key == VK_SPACE || key == VK_RETURN) &&
        focus_column_ >= 0 && focus_column_ < static_cast<int>(columns_.size()) &&
        (columns_[focus_column_].editor == EditorType::Check || columns_[focus_column_].cellTemplate.invoke) &&
        InvokeCell(focus_, focus_column_)) return true;
    if (editable_ && (key == VK_F2 || key == VK_RETURN)) {
        int row = focus_ < 0 ? 0 : focus_;
        int col = focus_column_;
        if (!CanEditCell(row, col)) {
            for (int sourceColumn : GetColumnOrder()) {
                if (CanEditCell(row, sourceColumn)) {
                    col = sourceColumn;
                    break;
                }
            }
        }
        if (CanEditCell(row, col)) {
            BeginEdit(row, col);
            return true;
        }
    }
    int row = focus_;
    int page = (std::max)(1, (Viewport().GetHeight() - header_height_) / row_height_);
    switch (key) {
    case VK_DOWN: ++row; break;
    case VK_UP: --row; break;
    case VK_HOME: row = 0; break;
    case VK_END: row = row_count_ - 1; break;
    case VK_PRIOR: row -= page; break;
    case VK_NEXT: row += page; break;
    case VK_SPACE: break;
    case VK_LEFT:
    case VK_RIGHT: {
        const auto& order = GetColumnOrder();
        if ((editable_ || shift || focus_column_ >= 0) && !order.empty()) {
            const int current = GetColumnDisplayIndex(focus_column_);
            const int next = current < 0 ? 0 : current + (key == VK_LEFT ? -1 : 1);
            const int index = (std::max)(0, (std::min)(next, static_cast<int>(order.size()) - 1));
            if (ctrl && !shift) {
                focus_column_ = order[index];
                EnsureColumnVisible(focus_column_);
                Invalidate();
            } else SelectCell((std::max)(0, row), order[index], ctrl, shift);
            return true;
        }
        if (key == VK_LEFT) LineLeft(); else LineRight();
        return true;
    }
    default: return false;
    }
    row = (std::max)(0, (std::min)(row, row_count_ - 1));
    if (ctrl && !shift && key != VK_SPACE) {
        focus_ = row;
        EnsureRowVisible(row);
        Invalidate();
    } else if (key == VK_SPACE || GetColumnOrder().empty()) {
        SelectRow(row, ctrl, shift);
    } else {
        SelectCell(row, focus_column_ >= 0 ? focus_column_ : GetColumnOrder().front(), ctrl, shift);
    }
    return true;
}

void DataGrid::HandleMessage(EventArgs& event)
{
    if (event.Type == kEventInternalKillFocus) ResetPointerGesture();
    if (!IsEnabled() || (!IsMouseEnabled() && event.Type > kEventMouseBegin && event.Type < kEventMouseEnd)) {
        ScrollableBox::HandleMessage(event);
        return;
    }
    if (event.Type == kEventKeyDown && IsKeyboardEnabled() && !active_editor_ &&
        HandleKey(event.chKey, GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0)) return;

    CPoint point(event.ptMouse);
    point.Offset(GetScrollOffset());
    UiRect viewport = Viewport();
    bool inside = viewport.IsPointIn(point);
    bool header = inside && point.y < viewport.top + header_height_;

    auto hitAction = [&](int& outRow, int& outCol) -> bool {
        outRow = -1;
        outCol = -1;
        if (!inside || header) return false;
        int r = RowAt(point.y);
        int c = ColumnAt(point.x, false);
        if (HitCellAction(r, c, point)) {
            outRow = r;
            outCol = c;
            return true;
        }
        return false;
    };

    if (event.Type == kEventSetCursor) {
        if (reordering_) {
            ::SetCursor(::LoadCursor(nullptr, drop_display_index_ >= 0 ? IDC_SIZEALL : IDC_NO));
            return;
        }
        if (drag_column_ >= 0 || (header && ColumnAt(point.x, true) >= 0)) {
            ::SetCursor(::LoadCursor(nullptr, IDC_SIZEWE));
            return;
        }
        int ar = -1, ac = -1;
        if (hitAction(ar, ac)) {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return;
        }
    }

    if (event.Type == kEventMouseLeave) {
        if (hover_row_ != -1 || hover_action_row_ != -1) {
            hover_row_ = hover_action_row_ = hover_action_col_ = -1;
            Invalidate();
        }
    }

    if (event.Type == kEventMouseMove && pressed_column_ >= 0 && IsColumnReorderable()) {
        if (!reordering_ && (abs(point.x - drag_x_) >= (std::max)(1, ::GetSystemMetrics(SM_CXDRAG)) ||
                             abs(point.y - header_press_y_) >= (std::max)(1, ::GetSystemMetrics(SM_CYDRAG)))) {
            reordering_ = true;
        }
        if (reordering_) UpdateColumnDrop(point);
        return;
    }

    if (event.Type == kEventMouseMove && extending_cells_) {
        const int row = RowAt(point.y);
        const int col = ColumnAt(point.x, false);
        if (inside && !header && row >= 0 && col >= 0 && (row != focus_ || col != focus_column_))
            SelectCell(row, col, false, true);
        return;
    }

    if (event.Type == kEventMouseMove && drag_column_ < 0) {
        const int newHoverRow = (inside && !header) ? RowAt(point.y) : -1;
        int ar = -1, ac = -1;
        hitAction(ar, ac);
        if (newHoverRow != hover_row_ || ar != hover_action_row_ || ac != hover_action_col_) {
            hover_row_ = newHoverRow;
            hover_action_row_ = ar;
            hover_action_col_ = ac;
            Invalidate();
        }
    }

    if (event.Type == kEventMouseButtonDown || event.Type == kEventInternalDoubleClick) {
        ResetPointerGesture();
        if (header) {
            if (!LeaveCell()) return;
            drag_x_ = point.x;
            header_press_y_ = point.y;
            drag_column_ = ColumnAt(point.x, true);
            if (drag_column_ >= 0) {
                drag_width_ = columns_[drag_column_].width;
                drag_neighbor_width_ = 0;
                if (IsStretchColumn(drag_column_) && viewport.GetWidth() > natural_width_) {
                    const int actualWidth = ColumnWidth(drag_column_, viewport.GetWidth());
                    drag_width_ = MulDiv(actualWidth, 100, DpiManager::GetInstance()->GetScale());
                    const int next = GetColumnDisplayIndex(drag_column_) + 1;
                    if (next < static_cast<int>(GetColumnOrder().size()))
                        drag_neighbor_width_ = columns_[GetColumnOrder()[next]].width;
                }
            } else pressed_column_ = ColumnAt(point.x, false);
            SetMouseFocused(true);
        } else if (inside) {
            const bool ctrl = (event.wParam & MK_CONTROL) != 0;
            const bool shift = (event.wParam & MK_SHIFT) != 0;
            int ar = -1, ac = -1;
            if (!ctrl && !shift && hitAction(ar, ac)) {
                const auto version = binding_version_;
                const auto alive = GetWeakFlag();
                if (active_editor_) {
                    const int targetSource = GetSourceRow(ar);
                    if (!LeaveCell() || alive.expired() || version != binding_version_) return;
                    ar = GetDisplayRow(targetSource);
                    if (ar < 0) return;
                }
                const int source = GetSourceRow(ar);
                SelectCell(ar, ac);
                if (alive.expired() || version != binding_version_ || GetSourceRow(ar) != source) return;
                pressed_action_row_ = ar;
                pressed_action_col_ = ac;
                SetMouseFocused(true);
                Invalidate();
                return;
            }
            int row = RowAt(point.y);
            const int col = ColumnAt(point.x, false);
            if (row >= 0) {
                const auto alive = GetWeakFlag();
                const auto version = binding_version_;
                if (active_editor_ && (row != edit_row_ || col != edit_column_)) {
                    const int targetSource = GetSourceRow(row);
                    if (!LeaveCell() || alive.expired() || version != binding_version_) return;
                    row = GetDisplayRow(targetSource);
                    if (row < 0) return;
                }
                const int source = GetSourceRow(row);
                if (col >= 0) SelectCell(row, col, ctrl, shift);
                else SelectRow(row, ctrl, shift);
                if (alive.expired() || version != binding_version_ || GetSourceRow(row) != source) return;
                const bool wantEdit = !ctrl && !shift && col >= 0 && CanEditCell(row, col) &&
                    (event.Type == kEventInternalDoubleClick || edit_trigger_ == EditTrigger::SingleClick);
                if (wantEdit) {
                    BeginEdit(row, col);
                } else if (!ctrl && col >= 0 && !active_editor_) {
                    extending_cells_ = true;
                    SetMouseFocused(true);
                }
            }
        }
        return;
    }

    if (event.Type == kEventMouseMove && drag_column_ >= 0) {
        int delta = MulDiv(point.x - drag_x_, 100, DpiManager::GetInstance()->GetScale());
        if (drag_neighbor_width_) {
            delta = (std::max)(columns_[drag_column_].width - drag_width_, delta);
            const int next = GetColumnDisplayIndex(drag_column_) + 1;
            if (next < static_cast<int>(GetColumnOrder().size()))
                SetColumnWidth(GetColumnOrder()[next], drag_neighbor_width_ - delta);
        } else SetColumnWidth(drag_column_, drag_width_ + delta);
        return;
    }

    if (event.Type == kEventMouseButtonUp) {
        if (event.cancelled) { ResetPointerGesture(); return; }
        int pressed = pressed_column_;
        bool reordered = reordering_;
        if (reordered) UpdateColumnDrop(point);
        int target = drop_display_index_;
        int paRow = pressed_action_row_;
        int paCol = pressed_action_col_;
        ResetPointerGesture();
        if (reordered) {
            if (IsColumnReorderable() && target >= 0) MoveColumn(pressed, target);
            return;
        }
        if (paRow >= 0 && paCol >= 0) {
            Invalidate();
            int ar = -1, ac = -1;
            if (hitAction(ar, ac) && ar == paRow && ac == paCol) InvokeCell(ar, ac);
            return;
        }
        if (header && pressed >= 0 && ColumnAt(point.x, false) == pressed)
            SortByColumn(pressed);
        return;
    }

    ScrollableBox::HandleMessage(event);
}

} // namespace ui
