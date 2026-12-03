#include "stdafx.h"
#include "path_picker.h"
#include "../input_popup.h"
#include <commdlg.h>
#include <cderr.h>
#include <shlobj.h>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")

namespace ui {
namespace {

std::wstring CompactPath(const std::wstring& path, int width, IRenderContext* render, const std::wstring& font) {
    const auto fits = [&](const std::wstring& text) {
        return render->MeasureText(text, font, DT_SINGLELINE).GetWidth() <= width;
    };
    if (width <= 0) return L"";
    if (fits(path)) return path;
    const std::wstring ellipsis = L"…";
    if (!fits(ellipsis)) return L"";
    const size_t end = path.find_last_not_of(L"\\/");
    const size_t slash = end == std::wstring::npos ? end : path.find_last_of(L"\\/", end);
    std::wstring head, tail;
    if (slash != std::wstring::npos && fits(ellipsis + path.substr(slash))) {
        head = path.substr(0, slash);
        tail = path.substr(slash);
    } else {
        // A file name can exceed the whole field. Keep its extension (or its final
        // characters for a folder), and use the remaining space for its beginning.
        const std::wstring leaf = path.substr(slash == std::wstring::npos ? 0 : slash + 1);
        if (slash != std::wstring::npos) {
            if (fits(ellipsis + leaf)) return ellipsis + leaf;
            if (fits(leaf)) return leaf;
        }
        const size_t dot = leaf.find_last_of(L'.');
        size_t cut = dot != std::wstring::npos && dot > 0 ? dot : leaf.size() / 2;
        size_t high = leaf.size();
        while (cut < high) {
            const size_t mid = cut + (high - cut) / 2;
            if (fits(ellipsis + leaf.substr(mid))) high = mid;
            else cut = mid + 1;
        }
        if (cut < leaf.size() && IS_LOW_SURROGATE(leaf[cut])) ++cut;
        head = leaf.substr(0, cut);
        tail = leaf.substr(cut);
    }
    size_t low = 0, high = head.size();
    while (low < high) {
        const size_t mid = low + (high - low + 1) / 2;
        if (fits(head.substr(0, mid) + ellipsis + tail)) low = mid;
        else high = mid - 1;
    }
    if (low && IS_HIGH_SURROGATE(head[low - 1])) --low;
    return head.substr(0, low) + ellipsis + tail;
}

class PathEditor : public RichEdit {
public:
    explicit PathEditor(const PathPicker& picker) : picker_(picker) {}
protected:
    void Paint(IRenderContext* render, const UiRect& dirty) override {
        const auto& path = picker_.GetPath();
        if (IsFocused() || path.empty()) { RichEdit::Paint(render, dirty); return; }
        Control::Paint(render, dirty);
        const UiRect text_rect = GetPaddingPos();
        const int width = text_rect.GetWidth();
        const HFONT font = GlobalManager::GetFont(GetFont());
        if (width != width_ || font != font_ || path != full_) {
            width_ = width;
            font_ = font;
            full_ = path;
            display_ = CompactPath(path, width, render, GetFont());
        }
        render->DrawText(text_rect, display_, GlobalManager::GetTextColor(GetTextColor()),
                         GetFont(), DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
    void PaintStatusImage(IRenderContext* render) override {
        if (!picker_.GetPath().empty() || !m_bAllowPrompt || GetPromptText().empty()) {
            RichEdit::PaintStatusImage(render);
            return;
        }
        Control::PaintStatusImage(render);
        render->DrawText(GetPaddingPos(), GetPromptText(), GlobalManager::GetTextColor(m_sPromptColor),
                         GetFont(), DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
private:
    const PathPicker& picker_;
    std::wstring full_, display_;
    int width_ = -1;
    HFONT font_ = nullptr;
};

std::wstring NativeFilter(const std::wstring& specification) {
    // Win32 expects label/pattern pairs separated by NUL and a final empty element.
    std::wstring result = specification;
    size_t separators = std::count(result.begin(), result.end(), L'|');
    if (result.empty() || separators % 2 != 1 || result.front() == L'|' ||
        result.back() == L'|' || result.find(L"||") != std::wstring::npos)
        result = L"所有文件|*.*";
    std::replace(result.begin(), result.end(), L'|', L'\0');
    result.push_back(L'\0');
    return result;
}

int CALLBACK InitFolder(HWND dialog, UINT message, LPARAM, LPARAM data) {
    if (message == BFFM_INITIALIZED && data)
        ::SendMessageW(dialog, BFFM_SETSELECTIONW, TRUE, data);
    return 0;
}

bool ChooseFolder(HWND owner, const std::wstring& title, std::wstring& path) {
    BROWSEINFOW info = {};
    info.hwndOwner = owner;
    info.lpszTitle = title.empty() ? nullptr : title.c_str();
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    info.lpfn = InitFolder;
    info.lParam = path.empty() ? 0 : reinterpret_cast<LPARAM>(path.c_str());
    LPITEMIDLIST selected = ::SHBrowseForFolderW(&info);
    if (!selected) return false;
    wchar_t folder[MAX_PATH] = {};
    const BOOL ok = ::SHGetPathFromIDListW(selected, folder);
    ::CoTaskMemFree(selected);
    if (ok) path = folder;
    return ok != FALSE;
}

bool ChooseFile(HWND owner, bool save, const std::wstring& filter, const std::wstring& title,
                const std::wstring& extension, std::wstring& path) {
    std::vector<wchar_t> buffer(32768);
    if (path.size() < buffer.size()) std::copy(path.begin(), path.end(), buffer.begin());
    OPENFILENAMEW info = {};
    info.lStructSize = sizeof(info);
    info.hwndOwner = owner;
    info.lpstrTitle = title.empty() ? nullptr : title.c_str();
    info.lpstrFilter = filter.c_str();
    info.nFilterIndex = 1;
    info.lpstrDefExt = extension.empty() ? nullptr : extension.c_str();
    info.lpstrFile = buffer.data();
    info.nMaxFile = static_cast<DWORD>(buffer.size());
    info.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY |
                 (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    auto show = save ? ::GetSaveFileNameW : ::GetOpenFileNameW;
    if (!show(&info)) {
        if (path.empty() || ::CommDlgExtendedError() != FNERR_INVALIDFILENAME) return false;
        buffer.front() = 0;
        if (!show(&info)) return false;
    }
    path = buffer.data();
    return true;
}
}

class PathPicker::BrowseButton : public Button {
public:
    void ShowIcon(bool show) {
        if (show == icon_) return;
        icon_ = show;
        ArrangeAncestor();
        Invalidate();
    }
protected:
    CSize EstimateText(CSize available, bool& reestimate) override {
        CSize size = Button::EstimateText(available, reestimate);
        if (icon_ && GetFixedWidth() == DUI_LENGTH_AUTO) {
            const UiRect padding = GetTextPadding();
            size.cx += input_detail::Scaled(16) + (GetText().empty() ? padding.left + padding.right : input_detail::Scaled(5));
        }
        return size;
    }
    void PaintText(IRenderContext* render) override {
        if (!icon_) { Button::PaintText(render); return; }
        UiRect area = GetPos();
        const auto padding = GetTextPadding();
        area.Deflate(padding);
        if (area.GetWidth() <= 0 || area.GetHeight() <= 0) return;
        const auto text = GetText();
        const int icon = (std::min)(input_detail::Scaled(16), (std::min)(area.GetWidth(), area.GetHeight()));
        const int gap = text.empty() ? 0 : input_detail::Scaled(5);
        const int text_width = text.empty() ? 0 : render->MeasureText(text, GetFont(), DT_SINGLELINE).GetWidth();
        const int group = (std::min)(area.GetWidth(), icon + gap + text_width);
        const int x = area.left + (area.GetWidth() - group) / 2;
        const int y = area.top + (area.GetHeight() - icon) / 2;
        auto name = GetStateTextColor(GetState());
        if (name.empty()) name = GetStateTextColor(kControlStateNormal);
        DWORD color = GlobalManager::GetTextColor(name);
        // Draw a tabbed folder on a 16-unit grid; the same pen colors both icon and caption.
        const CPoint shape[] = {{1,4}, {1,3}, {6,3}, {8,5}, {14,5}, {15,6}, {15,12}, {14,13}, {2,13}, {1,12}, {1,4}};
        CPoint points[_countof(shape)];
        for (size_t i = 0; i < _countof(shape); ++i)
            points[i] = CPoint(x + MulDiv(shape[i].x, icon, 16), y + MulDiv(shape[i].y, icon, 16));
        auto outline = GlobalManager::CreatePath();
        outline->AddLines(points, _countof(points));
        auto pen = GlobalManager::CreatePen(color, input_detail::Scaled(1));
        render->DrawPath(outline.get(), pen.get());
        if (!text.empty() && group > icon + gap) {
            const UiRect caption(x + icon + gap, area.top, x + group, area.bottom);
            render->DrawText(caption, text, color, GetFont(), DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }
private:
    bool icon_ = true;
};

PathPicker::PathPicker() : editor_(new PathEditor(*this)), button_(new BrowseButton) {
    input_detail::ConfigureField(editor_, button_, this);
    SetFixedHeight(38);
    SetAttribute(L"padding", L"3,3,3,3");
    focus_border_ = input_detail::SkinColor(input_detail::kAccent);
    editor_->SetAttribute(L"padding", L"8,0,6,0");
    editor_->SetAttribute(L"disabledtextcolor", input_detail::SkinColor(L"#84928b"));
    button_->SetFixedWidth(DUI_LENGTH_AUTO, false);
    button_->SetAttribute(L"textpadding", L"9,0,9,0");
    button_->SetSingleLine(true);
    button_->SetText(L"浏览");
    button_->SetToolTipText(L"浏览");
    button_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
    button_->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(L"#84928b"));
    button_->SetBkColor(input_detail::SkinColor(input_detail::kMist));
    button_->SetStateColor(kControlStateHot, input_detail::SkinColor(L"#d4e9df"));
    button_->SetStateColor(kControlStatePushed, input_detail::SkinColor(L"#bedbcf"));
    button_->SetStateColor(kControlStateDisabled, input_detail::SkinColor(L"#f1f3f1"));
    button_->SetBorderRound(CSize(5, 5));
    AttachBubbledEvent(kEventSetFocus, [this](EventArgs*) { Invalidate(); return true; });
    AttachBubbledEvent(kEventKillFocus, [this](EventArgs*) { Invalidate(); return true; });
    button_->AttachClick([this](EventArgs*) { Browse(); return true; });
    editor_->AttachTextChange([this](EventArgs*) {
        if (!writing_) {
            const auto value = editor_->GetText();
            if (value != path_) {
                path_ = value;
                editor_->SetToolTipText(path_);
                SetToolTipText(path_);
                if (GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
            }
        }
        return true;
    });
}

void PathPicker::Paint(IRenderContext* render, const UiRect& rect) {
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

void PathPicker::PaintBorder(IRenderContext* render) {
    const bool highlight = !focus_border_.empty() && (editor_->IsFocused() || button_->IsFocused());
    if (highlight) m_strBorderColor.swap(focus_border_);
    HBox::PaintBorder(render);
    if (highlight) m_strBorderColor.swap(focus_border_);
}

void PathPicker::SetPath(const std::wstring& path, bool notify) {
    if (path == path_) return;
    path_ = path;
    editor_->SetToolTipText(path_);
    SetToolTipText(path_);
    writing_ = true;
    auto alive = GetWeakFlag();
    editor_->SetText(path_);
    if (alive.expired()) return;
    writing_ = false;
    if (notify && GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
}

bool PathPicker::Browse() {
    HWND owner = GetWindow() ? GetWindow()->GetHWND() : nullptr;
    if (!owner || ::GetWindowThreadProcessId(owner, nullptr) != ::GetCurrentThreadId()) return false;
    auto alive = GetWeakFlag();
    auto path = path_;
    const auto& translate = MutiLanSupport::GetInstance()->GetDisplayTranslator();
    const auto title = translate ? translate(title_) : title_;
    const auto filter = translate ? translate(filter_) : filter_;
    const auto extension = extension_;
    const bool accepted = mode_ == Mode::Folder ? ChooseFolder(owner, title, path) :
        ChooseFile(owner, mode_ == Mode::Save, NativeFilter(filter), title, extension, path);
    if (!accepted || alive.expired()) return false;
    SetPath(path);
    return true;
}

void PathPicker::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"mode") {
        if (value == L"open") mode_ = Mode::Open;
        else if (value == L"save") mode_ = Mode::Save;
        else if (value == L"folder") mode_ = Mode::Folder;
    } else if (name == L"path") SetPath(value, false);
    else if (name == L"filter") filter_ = value;
    else if (name == L"title") title_ = value;
    else if (name == L"defaultext") extension_ = value;
    else if (name == L"browsebuttontext") button_->SetText(value);
    else if (name == L"showbrowseicon") button_->ShowIcon(value == L"true");
    else if (name == L"focusbordercolor") { focus_border_ = input_detail::SkinColor(value); Invalidate(); }
    else if (name == L"editclass") input_detail::SetPartClass(editor_, this, value);
    else if (name == L"buttonclass") input_detail::SetPartClass(button_, this, value);
    else if (name == L"prompttext" || name == L"prompttextid") editor_->SetAttribute(name, value);
    else HBox::SetAttribute(name, value);
}

} // namespace ui
