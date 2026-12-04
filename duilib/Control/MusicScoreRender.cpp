#include "StdAfx.h"

namespace ui {
namespace {
// Engraving coordinates are logical pixels. The treble staff has 8 units
// between lines, with its bottom line (E4) at y = 0.
int StaffY(int pitch) { return (30 - pitch) * 4; }
int ShortLines(int duration)
{
    switch (duration) {
    case 8: return 1;
    case 16: return 2;
    case 32: return 3;
    default: return 0;
    }
}
int QuarterBeats(int duration, bool dotted)
{
    if (duration >= 4) return 1;
    const int beats = 4 / duration;
    return dotted ? beats + beats / 2 : beats;
}
int Logical(int pixels) { return MulDiv(pixels, 100, DpiManager::GetInstance()->GetScale()); }
int Pixels(int units) { return DpiManager::GetInstance()->ScaleInt(units); }

class ScorePainter {
public:
    ScorePainter(IRenderContext* target, int left, int top, float scale, DWORD ink,
                 const std::wstring& fontId)
        : graphics(target->GetDC()), pen(ink, 2.0f), brush(ink)
    {
        graphics.SetPageUnit(Gdiplus::UnitPixel);
        graphics.TranslateTransform(static_cast<float>(left), static_cast<float>(top));
        graphics.ScaleTransform(scale, scale);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        const auto* info = GlobalManager::GetTFontInfo(fontId);
        const float size = info->iSize * 100.0f / DpiManager::GetInstance()->GetScale();
        font.reset(new Gdiplus::Font(info->sFontName.c_str(), size,
            info->bBold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel));
    }
    void Fill(int x, int y, int width, int height, DWORD color)
    {
        Gdiplus::SolidBrush fill(color);
        graphics.FillRectangle(&fill, x, y, width, height);
    }
    void StaffLines(int axis, int width, DWORD color)
    {
        Gdiplus::Pen rule(color, 1.0f);
        for (int line = 0; line < 5; ++line)
            graphics.DrawLine(&rule, 5, axis - 8 * line, width - 5, axis - 8 * line);
    }
    void Line(int x1, int y1, int x2, int y2, int weight = 1)
    {
        pen.SetWidth(static_cast<float>(weight));
        graphics.DrawLine(&pen, x1, y1, x2, y2);
    }
    void Curve(int x1, int y1, int x2, int y2, int x3, int y3, int x4, int y4)
    {
        pen.SetWidth(2.0f);
        graphics.DrawBezier(&pen, x1, y1, x2, y2, x3, y3, x4, y4);
    }
    void Dot(int x, int y)
    {
        graphics.FillEllipse(&brush, x - 2, y - 2, 4, 4);
    }
    void Text(int x1, int y, int x2, const std::wstring& text)
    {
        Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
        format.SetAlignment(Gdiplus::StringAlignmentCenter);
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::RectF box(float(x1), float(y - 13), float(x2 - x1), 26.0f);
        graphics.DrawString(text.c_str(), static_cast<int>(text.size()), font.get(), box, &format, &brush);
    }
    void Clef(int x, int y)
    {
        // The central curl circles the G4 line, eight units above E4.
        Curve(x + 3,y - 4, x - 8,y - 11, x + 4,y - 23, x + 10,y - 12);
        Curve(x + 10,y - 12, x + 17,y + 3, x - 5,y + 5, x - 7,y - 6);
        Curve(x - 7,y - 6, x - 11,y - 17, x + 14,y - 27, x + 4,y - 43);
        Curve(x + 4,y - 43, x - 4,y - 38, x + 1,y - 21, x + 3,y - 10);
        Curve(x + 3,y - 10, x + 6,y + 6, x + 9,y + 18, x - 1,y + 13);
        Dot(x - 1, y + 11);
    }
    void Sign(int x, int y, int accidental)
    {
        if (accidental < 0) {
            Line(x - 2,y - 10,x - 2,y + 4);
            Curve(x - 2,y + 4, x + 8,y - 1, x + 3,y - 7, x - 2,y - 2);
        } else {
            const bool sharp = accidental > 0;
            Line(x - 2, y - 9, x - 2, y + (sharp ? 8 : 4));
            Line(x + 2, y - (sharp ? 9 : 4), x + 2, y + 8);
            const int reach = sharp ? 5 : 2;
            Line(x - reach, y - 1, x + reach, y - 4, 2);
            Line(x - reach, y + 4, x + reach, y + 1, 2);
        }
    }
    void Head(int x, int y, bool filled)
    {
        Gdiplus::GraphicsPath head;
        head.AddBezier(x - 5, y + 2, x - 6, y - 3, x + 4, y - 6, x + 5, y - 2);
        head.AddBezier(x + 5, y - 2, x + 6, y + 3, x - 4, y + 6, x - 5, y + 2);
        head.CloseFigure();
        pen.SetWidth(2.0f);
        if (filled) graphics.FillPath(&brush, &head);
        else graphics.DrawPath(&pen, &head);
    }
    void Ink(DWORD color) { pen.SetColor(color); brush.SetColor(color); }
    void LedgerLines(int x, int axis, int lowest, int highest)
    {
        for (int line = 8; line <= StaffY(lowest); line += 8) Line(x - 9,axis + line,x + 9,axis + line);
        for (int line = -40; line >= StaffY(highest); line -= 8) Line(x - 9,axis + line,x + 9,axis + line);
    }
    void Stem(int x, int axis, int lowest, int highest, int duration, int direction)
    {
        if (duration != 1) {
            const int stemX = x - direction * 5;
            const int y = axis + StaffY(direction < 0 ? lowest : highest);
            const int end = axis + StaffY(direction < 0 ? highest : lowest) + direction * 27;
            Line(stemX, y - direction, stemX, end);
            for (int flag = 0; flag < ShortLines(duration); ++flag) {
                const int start = end - direction * flag * 6;
                Curve(stemX,start, stemX + 2,start - direction * 7,
                    stemX + 13,start - direction * 7, stemX + 7,start - direction * 16);
            }
        }
    }
    void Rest(int x, int axis, int duration, bool dotted)
    {
        int y = axis - 16;
        if (duration <= 2) {
            const int edge = duration == 1 ? axis - 24 : y - 4;
            graphics.FillRectangle(&brush, x - 5, edge, 10, 4);
        } else if (duration == 4) {
            Line(x - 3,y - 11,x + 3,y - 5,2);
            Line(x + 3,y - 5,x - 2,y + 1,3);
            Line(x - 2,y + 1,x + 3,y + 5,2);
            Curve(x + 3,y + 5, x - 4,y + 1, x - 8,y + 7, x,y + 11);
        } else {
            const int flags = ShortLines(duration);
            const int start = y - 4 * flags;
            Line(x + 5,start - 1,x - 1,start + 10 + 5 * (flags - 1),2);
            for (int i = 0; i < flags; ++i) {
                int hook = start + i * 5;
                Dot(x - 3 - i, hook);
                Curve(x - 3 - i,hook, x - 3 - i,hook + 4, x + 1 - i,hook + 4, x + 4 - i,hook);
            }
        }
        if (dotted) Dot(x + 11, y - 4);
    }
    void Number(int x, int y, int degree, int octave, int duration, bool dotted, bool rhythm = true)
    {
        Text(x - 9, y, x + 9, std::wstring(1, wchar_t(L'0' + degree)));
        const int lines = rhythm ? ShortLines(duration) : 0;
        for (int i = 0; i < lines; ++i) Line(x - 7,y + 11 + i * 3,x + 7,y + 11 + i * 3);
        if (degree) {
            for (int i = 0; i < abs(octave - 4); ++i)
                Dot(x, octave > 4 ? y - 14 - 5 * i : y + 14 + 3 * lines + 5 * i);
        }
        if (!rhythm) return;
        for (int beat = 1; beat < QuarterBeats(duration, dotted); ++beat) {
            const int next = x + 18 * beat;
            if (degree) Line(next - 5,y,next + 5,y,2);
            else Text(next - 8,y,next + 8,L"0");
        }
        if (dotted && duration >= 4) Dot(x + 12, y);
    }
private:
    Gdiplus::Graphics graphics;
    Gdiplus::Pen pen;
    Gdiplus::SolidBrush brush;
    std::unique_ptr<Gdiplus::Font> font;
};
} // namespace

int MusicScore::HeaderWidth() const { return beats_ ? 90 : 50; }

int MusicScore::NumberGap(const Pitch& lower, const Pitch& upper)
{
    return 26 + 5 * ((std::max)(0, lower.step / 7 - 4) + (std::max)(0, 4 - upper.step / 7));
}

std::vector<int> MusicScore::AccidentalColumns(const Note& note)
{
    // Reserve slots for natural signs too: they depend on the preceding measure.
    std::vector<int> lastStep, columns;
    for (const auto& pitch : note.pitches) {
        size_t col = 0;
        while (col < lastStep.size() && pitch.step - lastStep[col] < 5) ++col;
        if (col == lastStep.size()) lastStep.push_back(pitch.step);
        else lastStep[col] = pitch.step;
        columns.push_back(static_cast<int>(col));
    }
    return columns;
}

int MusicScore::AnchorOffset(const Note& note) const
{
    if (note.kind == Note::Bar) return 7;
    if (note.pitches.size() < 2) return 18;
    const auto columns = AccidentalColumns(note);
    return 28 + 10 * *std::max_element(columns.begin(), columns.end());
}

int MusicScore::CellWidth(const Note& note) const
{
    if (note.kind == Note::Bar) return 15;
    return AnchorOffset(note) + (note.duration >= 8 ? 19 : 25) +
        18 * (QuarterBeats(note.duration, note.dotted) - 1) + (note.pitches.size() > 1 ? 4 : 0);
}

std::vector<MusicScore::SymbolMetrics> MusicScore::GetSymbolMetrics() const
{
    std::vector<SymbolMetrics> result;
    result.reserve(Notes().size());
    for (const auto& note : Notes()) {
        const int before = AnchorOffset(note);
        result.push_back({note.Ticks(), before, CellWidth(note) - before, note.kind == Note::Bar});
    }
    return result;
}

void MusicScore::SetHorizontalLayout(HorizontalLayout layout)
{
    size_t bars = layout.barlines ? layout.barlines->size() : 0;
    SystemLayout system{0, layout.symbols.size(), 0, bars, bars ? bars - 1 : 0, 0, layout.width, layout.end};
    SetHorizontalSystem(std::make_shared<HorizontalLayout>(std::move(layout)), system);
}

void MusicScore::SetHorizontalSystem(std::shared_ptr<const HorizontalLayout> layout, SystemLayout system)
{
    if (layout && (!layout->barlines || system.first > system.end || system.end > layout->symbols.size() ||
        system.firstBar > system.endBar || system.endBar > layout->barlines->size())) layout.reset();
    horizontal_ = std::move(layout);
    system_ = system;
    ArrangeAncestor();
    Invalidate();
}

void MusicScore::SetPlayheadX(int x)
{
    if (x == playheadX_) return;
    playheadX_ = x;
    Invalidate();
}

std::vector<MusicScore::Row> MusicScore::LayoutRows(int width) const
{
    std::vector<Row> rows;
    int top = 0;
    const bool aligned = Aligned();
    size_t index = aligned ? system_.first : 0;
    const size_t limit = aligned ? system_.end : Notes().size();
    for (;;) {
        const size_t first = index;
        const bool staff = notation_ == Notation::Staff;
        int above = staff ? 46 : 18, below = staff ? 17 : 18;
        int used = HeaderWidth();
        while (index < limit) {
            const auto& note = Notes()[index];
            if (!aligned) {
                if (note.kind == Note::LineBreak) break;
                const int cell = CellWidth(note);
                if (index > first && used + cell + 6 > width) break;
                used += cell;
            }
            if (!note.pitches.empty()) {
                const int low = note.pitches.front().step, high = note.pitches.back().step;
                if (staff) {
                    const bool down = low + high >= 68;
                    above = (std::max)(above, -StaffY(high) + (down || note.duration == 1 ? 10 : 28));
                    below = (std::max)(below, StaffY(low) + (!down || note.duration == 1 ? 10 : 28));
                } else {
                    int stack = 0;
                    for (size_t j = 1; j < note.pitches.size(); ++j) stack += NumberGap(note.pitches[j-1], note.pitches[j]);
                    above = (std::max)(above, stack + 13 + 5 * (std::max)(0, high / 7 - 4));
                    below = (std::max)(below, 13 + 3 * ShortLines(note.duration) + 5 * (std::max)(0, 4 - low / 7));
                }
            }
            ++index;
        }
        if (aligned && horizontal_->measureNumbers) above += 24;
        if (aligned) used = system_.width;
        const int axis = top + 5 + above;
        rows.push_back({first, index, top, axis, axis + below + 5, used});
        top = rows.back().bottom;
        if (index == limit) break;
        if (Notes()[index].kind == Note::LineBreak) ++index;
    }
    return rows;
}

CSize MusicScore::EstimateSize(CSize available)
{
    CSize size(GetFixedWidth(), GetFixedHeight());
    if (size.cx != DUI_LENGTH_AUTO && size.cy != DUI_LENGTH_AUTO) return size;
    const int width = size.cx > 0 ? size.cx : available.cx - GetMargin().left - GetMargin().right;
    const auto rows = LayoutRows(Logical(width));
    if (size.cx == DUI_LENGTH_AUTO) {
        int maxWidth = 0;
        for (const auto& row : rows) maxWidth = (std::max)(maxWidth, row.usedWidth);
        size.cx = Pixels(maxWidth + 6);
    }
    if (size.cy == DUI_LENGTH_AUTO) size.cy = Pixels(rows.back().bottom);
    return size;
}

MusicScore::Page MusicScore::LayoutPage() const
{
    Page page;
    page.scale = DpiManager::GetInstance()->GetScale() / 100.0f;
    page.width = Logical(m_rcItem.GetWidth());
    page.rows = LayoutRows(page.width);
    const int height = m_rcItem.GetHeight();
    // A short fixed-height cell can hold a complete staff including its ledger lines.
    // Auto-height controls keep their natural engraving size and wrap to more rows.
    if (GetFixedHeight() > 0 && height > 0 && Pixels(page.rows.back().bottom) > height) {
        const int naturalHeight = LayoutRows(INT_MAX).back().bottom;
        page.scale = (std::min)(page.scale, static_cast<float>(height) / naturalHeight);
        page.width = static_cast<int>(m_rcItem.GetWidth() / page.scale);
        page.rows = LayoutRows(page.width);
    }
    page.offsetY = (std::max)(0, (height - int(page.rows.back().bottom * page.scale)) / 2);
    return page;
}

void MusicScore::SelectAt(CPoint point, bool addAtPitch)
{
    const auto page = LayoutPage();
    const int x = static_cast<int>((point.x - m_rcItem.left) / page.scale);
    const int y = static_cast<int>((point.y - m_rcItem.top - page.offsetY) / page.scale);
    for (const auto& row : page.rows) {
        if (y < row.top || y >= row.bottom || x < HeaderWidth()) continue;
        size_t hit = row.first;
        int right = HeaderWidth();
        if (Aligned()) {
            while (hit < row.end && (Notes()[hit].kind == Note::LineBreak ||
                x + system_.offset >= horizontal_->symbols[hit].right)) ++hit;
        } else {
            while (hit < row.end && x >= right + CellWidth(Notes()[hit])) right += CellWidth(Notes()[hit++]);
        }
        selected_ = hit;
        member_ = 0;
        if (hit < row.end) {
            const auto& pitches = Notes()[hit].pitches;
            int numberY = row.axis, best = INT_MAX;
            for (size_t j = 0; j < pitches.size(); ++j) {
                if (j) numberY -= NumberGap(pitches[j-1], pitches[j]);
                const int center = notation_ == Notation::Staff ? row.axis + StaffY(pitches[j].step) : numberY;
                if (abs(y - center) < best) { member_ = j; best = abs(y - center); }
            }
        }
        if (addAtPitch) {
            const int pitch = 30 - MulDiv(y - row.axis, 1, 4);
            if (pitch >= 0 && pitch <= 62) {
                if (hit == row.end) {
                    Note note;
                    note.pitches.push_back({pitch, 0});
                    Insert(note);
                    return;
                }
                const Note& note = Notes()[hit];
                if (note.kind == Note::Tone && note.pitches[member_].step != pitch) {
                    ReplaceMember({pitch, note.pitches[member_].accidental}, true);
                    return;
                }
            }
        }
        Invalidate();
        return;
    }
}

void MusicScore::DragSelection(CPoint point)
{
    if (!dragging_ && abs(point.x - dragStart_.x) < GetSystemMetrics(SM_CXDRAG) &&
        abs(point.y - dragStart_.y) < GetSystemMetrics(SM_CYDRAG)) return;
    dragging_ = true;
    dragPoint_ = point;
    UpdateSelectionDrag(dragStart_, point, false);
}

void MusicScore::UpdateSelectionDrag(CPoint start, CPoint point, bool finished)
{
    if (finished) return;
    const auto page = LayoutPage();
    const auto rowAt = [&](int pixelY) {
        const float y = (pixelY - m_rcItem.top - page.offsetY) / page.scale;
        size_t n = 0;
        while (n + 1 < page.rows.size() && page.rows[n].bottom <= y) ++n;
        return n;
    };
    auto firstRow = rowAt(start.y), lastRow = rowAt(point.y);
    float from = (start.x - m_rcItem.left) / page.scale;
    float to = (point.x - m_rcItem.left) / page.scale;
    if (firstRow > lastRow || (firstRow == lastRow && from > to)) {
        std::swap(firstRow, lastRow);
        std::swap(from, to);
    }
    selected_ = Notes().size();
    rangeEnd_ = member_ = 0;
    for (size_t n = firstRow; n <= lastRow; ++n) {
        const auto& row = page.rows[n];
        int left = HeaderWidth();
        for (size_t i = row.first; i < row.end; ++i) {
            if (Notes()[i].kind == Note::LineBreak) continue;
            const int x = Aligned() ? horizontal_->symbols[i].anchor - system_.offset : left + AnchorOffset(Notes()[i]);
            if (!Aligned()) left += CellWidth(Notes()[i]);
            if ((n == firstRow && x + 6 < from) || (n == lastRow && x - 6 > to)) continue;
            selected_ = (std::min)(selected_, i);
            rangeEnd_ = i + 1;
        }
    }
    Invalidate();
}

MusicScore::SelectionDisplay MusicScore::GetSelectionDisplay() const
{
    SelectionDisplay display;
    if (IsFocused()) display.range = GetCursor();
    if (dragging_) {
        display.frame = UiRect(dragStart_.x, dragStart_.y, dragPoint_.x, dragPoint_.y);
        display.frame.Normalize();
        ++display.frame.right;
        ++display.frame.bottom;
    }
    return display;
}

void MusicScore::PaintText(IRenderContext* render)
{
    AutoClip clip(render, m_rcPaint);
    const auto page = LayoutPage();
    DWORD ink = GlobalManager::GetTextColor(ink_);
    if (!IsEnabled()) ink = (ink & 0xffffff) | ((ink >> 25) << 24);
    const DWORD lines = GlobalManager::GetTextColor(lines_);
    ScorePainter painter(render, m_rcItem.left, m_rcItem.top + page.offsetY, page.scale, ink, font_);
    const bool staff = notation_ == Notation::Staff;
    const bool aligned = Aligned();
    const bool focus = editable_ && IsEnabled() && IsFocused() && (!aligned || playheadX_ < 0);
    const auto display = GetSelectionDisplay();
    const float dirtyLeft = (m_rcPaint.left - m_rcItem.left) / page.scale;
    const float dirtyRight = (m_rcPaint.right - m_rcItem.left) / page.scale;
    const int originY = m_rcItem.top + page.offsetY;
    const float dirtyTop = (m_rcPaint.top - originY) / page.scale;
    const float dirtyBottom = (m_rcPaint.bottom - originY) / page.scale;
    auto firstRow = std::find_if(page.rows.begin(), page.rows.end(),
        [dirtyTop](const Row& row) { return row.bottom > dirtyTop; });
    if (firstRow == page.rows.end()) return;
    int accidentals[63] = {};
    if (staff) {
        // A wrapped measure may start above the repaint rectangle.
        size_t start = firstRow->first;
        while (start && Notes()[start - 1].kind != Note::Bar) --start;
        for (size_t i = start; i < firstRow->first; ++i)
            for (const auto& p : Notes()[i].pitches) accidentals[p.step] = p.accidental;
    }
    for (auto it = firstRow; it != page.rows.end() && it->top < dirtyBottom; ++it) {
        const Row& row = *it;
        int left = HeaderWidth();
        const int axis = row.axis;
        if (staff) {
            painter.StaffLines(axis, page.width, lines);
            painter.Clef(16, axis);
            if (beats_ && row.first == 0) {
                painter.Text(38, axis - 24, 72, std::to_wstring(beats_));
                painter.Text(38, axis - 8, 72, std::to_wstring(beatUnit_));
            }
        } else {
            painter.Text(3, axis, 48, L"1=C");
            if (beats_ && row.first == 0)
                painter.Text(48, axis, HeaderWidth(), std::to_wstring(beats_) + L"/" + std::to_wstring(beatUnit_));
        }
        size_t nextBar = aligned ? system_.firstBar : 0;
        if (aligned) {
            const auto& bars = *horizontal_->barlines;
            for (size_t b = system_.firstBar; b < system_.endBar; ++b) {
                const int bar = bars[b] - system_.offset;
                if (bar + 40 < dirtyLeft || bar > dirtyRight) continue;
                painter.Line(bar, staff ? axis - 32 : axis - 11, bar, staff ? axis : axis + 11);
                if (horizontal_->measureNumbers && b < system_.numberedEnd)
                    painter.Text(bar, row.top + 13, bar + 36, std::to_wstring(b + 1));
            }
        }
        for (size_t i = row.first; i < row.end; ++i) {
            const auto& note = Notes()[i];
            if (aligned && note.kind == Note::LineBreak) continue;
            if (aligned) left = horizontal_->symbols[i].left - system_.offset;
            const int right = aligned ? horizontal_->symbols[i].right - system_.offset : left + CellWidth(note);
            const int x = aligned ? horizontal_->symbols[i].anchor - system_.offset : left + AnchorOffset(note);
            if (aligned && staff) {
                const auto& bars = *horizontal_->barlines;
                while (nextBar < system_.endBar && bars[nextBar] <= x + system_.offset) {
                    std::fill_n(accidentals, 63, 0);
                    ++nextBar;
                }
            }
            if (aligned && right < dirtyLeft) {
                if (staff) for (const auto& p : note.pitches) accidentals[p.step] = p.accidental;
                continue;
            }
            if (aligned && left > dirtyRight) break;
            const auto columns = note.pitches.size() > 1 ? AccidentalColumns(note) : std::vector<int>();
            const bool selected = (focus && i == selected_) || (IsEnabled() && playheadX_ < 0 &&
                i >= display.range.symbol && i < display.range.rangeEnd);
            if (selected || (playing_ >= 0 && i == static_cast<size_t>(playing_)))
                painter.Fill(left, row.top + 2, right - left, row.bottom - row.top - 4,
                             GlobalManager::GetTextColor(selection_));
            if (note.kind == Note::Bar) {
                if (!aligned) painter.Line(x, staff ? axis - 32 : axis - 11, x, staff ? axis : axis + 11);
                std::fill_n(accidentals, 63, 0);
            } else if (note.kind == Note::Rest) {
                if (staff) painter.Rest(x, axis, note.duration, note.dotted);
                else painter.Number(x, axis, 0, 4, note.duration, note.dotted);
            } else {
                const auto& pitches = note.pitches;
                const int low = pitches.front().step, high = pitches.back().step;
                const int direction = low + high >= 68 ? 1 : -1;
                if (staff) {
                    painter.LedgerLines(x, axis, low, high);
                    painter.Stem(x, axis, low, high, note.duration, direction);
                }
                int numberY = axis;
                bool displaced = false;
                for (size_t j = 0; j < pitches.size(); ++j) {
                    const auto& p = pitches[j];
                    const bool highlight = focus && i == selected_ && GetSelectionEnd() == i + 1 && pitches.size() > 1 && j == member_;
                    if (highlight) painter.Ink(0xff2275bf);
                    if (staff) {
                        const int y = axis + StaffY(p.step);
                        displaced = j && p.step == pitches[j-1].step + 1 && !displaced;
                        const int headX = displaced ? x - direction * 10 : x;
                        if (accidentals[p.step] != p.accidental) {
                            const int signX = columns.empty() ? x - 12 : x - 20 - columns[j] * 10;
                            painter.Sign(signX, y, p.accidental);
                        }
                        accidentals[p.step] = p.accidental;
                        painter.Head(headX, y, note.duration >= 4);
                        if (note.dotted) painter.Dot((std::max)(headX, x) + 12, y - (StaffY(p.step) % 8 == 0 ? 4 : 0));
                    } else {
                        if (j) numberY -= NumberGap(pitches[j-1], p);
                        if (p.accidental) painter.Sign(x - 12, numberY - 4, p.accidental);
                        painter.Number(x, numberY, p.step % 7 + 1, p.step / 7, note.duration, note.dotted, j == 0);
                    }
                    if (highlight) painter.Ink(ink);
                }
            }
            left = right;
        }
        if (focus && selected_ == row.end && (aligned || row.end == Notes().size() || Notes()[row.end].kind == Note::LineBreak)) {
            const int position = aligned ? system_.caret : left + 1;
            const int caret = (std::min)(page.width - 3, position);
            painter.Line(caret, staff ? axis - 32 : axis - 11, caret, staff ? axis : axis + 11, 2);
        }
        if (aligned && playheadX_ >= 0) painter.Fill(playheadX_ - 1, row.top, 2, row.bottom - row.top, 0xff16816b);
    }
    auto frame = display.frame;
    frame.Intersect(m_rcItem);
    if (!frame.IsRectEmpty()) {
        // Draw the last pixel inside the clip, including its bottom/right edges.
        --frame.right;
        --frame.bottom;
        render->DrawRect(frame, 1, ink);
    }
}

} // namespace ui
