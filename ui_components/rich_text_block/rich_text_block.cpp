#include "stdafx.h"
#include "rich_text_block.h"

namespace ui {
namespace {
COLORREF NativeColor(DWORD argb)
{
    return RGB(GetBValue(argb), GetGValue(argb), GetRValue(argb));
}

// Windowless RichEdit addresses paragraph breaks as one UTF-16 code unit.
std::wstring Paragraphs(const std::wstring& text)
{
    std::wstring result;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') ++i;
        result += text[i] == L'\n' ? L'\r' : text[i];
    }
    return result;
}
} // namespace

RichTextRun::RichTextRun()
{
    SetVisible(false); // A run is document metadata, rendered and hit-tested by its block.
}

void RichTextRun::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"text") text_ = Paragraphs(value);
    else if (name == L"color") color_ = value;
    else if (name == L"highlight") highlight_ = value;
    else if (name == L"link") link_ = value;
    else if (name == L"bold") bold_ = value == L"true";
    else { Control::SetAttribute(name, value); return; }
    if (auto block = dynamic_cast<RichTextBlock*>(GetParent())) block->MarkDirty();
}

RichTextBlock::RichTextBlock()
{
    SetFixedHeight(DUI_LENGTH_AUTO);
    SetRich(true);
    RichEdit::SetAttribute(L"multiline", L"true");
    SetWordWrap(true);
    RichEdit::SetAttribute(L"readonly", L"true");
    SetNoCaretReadonly();
    SetMouseChildEnabled(false);
}

RichTextBlock::~RichTextBlock()
{
    if (!IsAutoDestroy() || IsDelayedDestroy())
        for (auto item : m_items) item->SetWindow(nullptr, nullptr, false);
}

void RichTextBlock::MarkDirty()
{
    dirty_ = true;
    pressed_ = -1;
    SetReEstimateSize(true);
    ArrangeAncestor();
    Invalidate();
}

std::wstring RichTextBlock::GetPlainText() const
{
    std::wstring result = prefix_;
    for (auto item : m_items) result += static_cast<RichTextRun*>(item)->text_;
    return result;
}

void RichTextBlock::SetText(const std::wstring& text)
{
    prefix_ = Paragraphs(text);
    MarkDirty();
}

bool RichTextBlock::Add(Control* control) { return AddAt(control, m_items.size()); }

bool RichTextBlock::AddAt(Control* control, size_t index)
{
    if (!dynamic_cast<RichTextRun*>(control) || index > m_items.size() || !Box::AddAt(control, index)) return false;
    MarkDirty();
    return true;
}

bool RichTextBlock::Remove(Control* control)
{
    if (GetItemIndex(control) < 0) return false;
    if (!IsAutoDestroy() || IsDelayedDestroy()) control->SetWindow(nullptr, nullptr, false);
    if (!Box::Remove(control)) return false;
    MarkDirty();
    return true;
}

bool RichTextBlock::RemoveAt(size_t index)
{
    return index < m_items.size() && Remove(m_items[index]);
}

void RichTextBlock::RemoveAll()
{
    if (!IsAutoDestroy() || IsDelayedDestroy())
        for (auto item : m_items) item->SetWindow(nullptr, nullptr, false);
    Box::RemoveAll();
    MarkDirty();
}

bool RichTextBlock::SetItemIndex(Control* control, size_t index)
{
    if (index >= m_items.size() || !Box::SetItemIndex(control, index)) return false;
    MarkDirty();
    return true;
}

void RichTextBlock::DoInit()
{
    RichEdit::DoInit();
    SyncDocument();
}

void RichTextBlock::SyncDocument()
{
    if ((!dirty_ && version_ == GlobalManager::GetSkinVersion()) || !GetTextServices()) return;
    dirty_ = false;
    version_ = GlobalManager::GetSkinVersion();
    links_.clear();
    active_ = pressed_ = -1;
    const auto text = GetPlainText();
    const DWORD mask = GetEventMask();
    SetEventMask(0);
    GetTextServices()->TxSetText(text.c_str());
    CHARFORMAT2 format{};
    GetDefaultCharFormat(format);
    SetSel(0, -1);
    SetSelectionCharFormat(format);
    long offset = static_cast<long>(prefix_.size());
    for (auto item : m_items) {
        const auto run = static_cast<RichTextRun*>(item);
        const long end = offset + static_cast<long>(run->text_.size());
        if (end == offset) continue;
        CHARFORMAT2 style{};
        if (run->bold_) { style.dwMask |= CFM_BOLD; style.dwEffects |= CFE_BOLD; }
        if (!run->link_.empty()) {
            links_.push_back({offset, end, run->link_});
            style.dwMask |= CFM_COLOR | CFM_UNDERLINE;
            style.dwEffects |= CFE_UNDERLINE;
            style.crTextColor = NativeColor(GlobalManager::GetDefaultLinkFontColor());
        }
        if (!run->color_.empty()) {
            style.dwMask |= CFM_COLOR;
            style.crTextColor = NativeColor(GlobalManager::GetTextColor(run->color_));
        }
        if (!run->highlight_.empty()) {
            style.dwMask |= CFM_BACKCOLOR;
            style.crBackColor = NativeColor(GlobalManager::GetTextColor(run->highlight_));
        }
        if (style.dwMask) {
            SetSel(offset, end);
            SetSelectionCharFormat(style);
        }
        offset = end;
    }
    SetSel(0, 0);
    if (IsFocused() && !links_.empty()) SelectLink(0);
    SetEventMask(mask);
}

CSize RichTextBlock::EstimateSize(CSize available)
{
    SyncDocument();
    CSize size(GetFixedWidth(), GetFixedHeight());
    const UiRect pad = GetLayout()->GetPadding();
    const int horizontal = pad.left + pad.right;
    const int vertical = pad.top + pad.bottom;
    const int room = (std::max)(1L, (size.cx >= 0 ? size.cx : available.cx) - horizontal);
    if ((size.cx == DUI_LENGTH_AUTO || size.cy == DUI_LENGTH_AUTO) && GetTextHost()) {
        CSize natural = GetNaturalSize(room, 0);
        if (size.cx == DUI_LENGTH_AUTO) size.cx = (std::min)(static_cast<LONG>(room), natural.cx) + horizontal;
        if (size.cy == DUI_LENGTH_AUTO) size.cy = natural.cy + vertical;
    }
    return size;
}

void RichTextBlock::SetPos(UiRect rect)
{
    SyncDocument();
    RichEdit::SetPos(rect);
}

void RichTextBlock::Paint(IRenderContext* render, const UiRect& rect)
{
    SyncDocument();
    RichEdit::Paint(render, rect);
}

UINT RichTextBlock::GetControlFlags() const
{
    if (IsEnabled() && IsKeyboardEnabled()) {
        for (auto item : m_items) {
            auto run = static_cast<RichTextRun*>(item);
            if (!run->link_.empty() && !run->text_.empty()) return UIFLAG_TABSTOP;
        }
    }
    return UIFLAG_DEFAULT;
}

int RichTextBlock::LinkFromPoint(CPoint pt) const
{
    pt.Offset(GetScrollOffset());
    if (links_.empty() || !GetPos().IsPointIn(pt)) return -1;
    const LONG cp = CharFromPos(pt);
    if (cp < 0) return -1;
    const int line = LineFromChar(cp);
    const LONG first = LineIndex(line);
    const LONG next = LineIndex(line + 1);
    const CPoint pos = PosFromChar(first);
    HDC dc = GetWindow()->GetPaintDC();
    HGDIOBJ oldFont = ::SelectObject(dc, GlobalManager::GetFont(GetFont()));
    TEXTMETRIC tm{};
    ::GetTextMetrics(dc, &tm);
    int match = -1;
    for (size_t i = 0; i < links_.size(); ++i) {
        const auto& link = links_[i];
        const LONG start = (std::max)(first, link.first);
        const LONG end = next < 0 ? link.end : (std::min)(next, link.end);
        if (end <= start) continue;
        const CPoint left = PosFromChar(start);
        CPoint right = PosFromChar(end);
        if (right.y != left.y) {
            // The next insertion position starts a new visual line.
            CPoint last = PosFromChar(end - 1);
            SIZE glyph{};
            const auto text = GetTextRange(end - 1, end);
            ::GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &glyph);
            right.x = last.x + glyph.cx;
        }
        const int bottom = next < 0 ? pos.y + tm.tmHeight : PosFromChar(next).y;
        if (pt.y >= pos.y && pt.y < bottom && pt.x >= (std::min)(left.x, right.x) &&
            pt.x < (std::max)(left.x, right.x)) {
            match = static_cast<int>(i);
            break;
        }
    }
    ::SelectObject(dc, oldFont);
    return match;
}

void RichTextBlock::SelectLink(int index)
{
    active_ = index;
    if (index >= 0) SetSel(links_[index].first, links_[index].end);
    else SetSelNone();
    Invalidate();
}

void RichTextBlock::InvokeLink(int index)
{
    auto callback = callback_;
    const auto key = links_[index].key;
    if (callback) callback(key);
}

void RichTextBlock::HandleMessage(EventArgs& event)
{
    SyncDocument();
    const bool mouseDown = event.Type == kEventMouseButtonDown || event.Type == kEventPointDown;
    const bool mouseUp = event.Type == kEventMouseButtonUp || event.Type == kEventPointUp;
    if (IsEnabled() && IsMouseEnabled() && (mouseDown || mouseUp || event.Type == kEventSetCursor)) {
        const int link = LinkFromPoint(event.ptMouse);
        if (mouseDown) {
            pressed_ = link;
            if (link >= 0) { SelectLink(link); return; }
        } else if (mouseUp && pressed_ >= 0) {
            const int before = pressed_;
            pressed_ = -1;
            if (link == before) InvokeLink(before);
            return;
        } else if (event.Type == kEventSetCursor && link >= 0) {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return;
        }
    }
    if (event.Type == kEventInternalKillFocus) active_ = pressed_ = -1;
    if (event.Type == kEventInternalSetFocus && !links_.empty()) {
        RichEdit::HandleMessage(event);
        SelectLink(0);
        return;
    }
    if (IsEnabled() && IsKeyboardEnabled() && event.Type == kEventKeyDown && !links_.empty()) {
        const int n = static_cast<int>(links_.size());
        if (event.chKey == VK_LEFT || event.chKey == VK_RIGHT) {
            SelectLink((active_ + (event.chKey == VK_LEFT ? n - 1 : 1)) % n);
            return;
        }
        if (event.chKey == VK_RETURN || event.chKey == VK_SPACE) {
            InvokeLink(active_ >= 0 ? active_ : 0);
            return;
        }
    }
    RichEdit::HandleMessage(event);
}

} // namespace ui
