#include "stdafx.h"
#include "stock_chart_impl.h"
#include "stock_chart_profile.h"
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
bool Inside(const UiRect& r, CPoint pt) {
    return ::PtInRect(&r, pt) != FALSE;
}
} // namespace

StockChart::StockChart() : impl_(new Impl) {
    SetReceivePointerMsg(true);
}
StockChart::~StockChart() {}

int StockChart::Impl::Dip(int logical) {
    return DpiManager::GetInstance()->ScaleInt(logical);
}
double StockChart::Impl::Clamp(double x, double low, double high) {
    return (std::max)(low, (std::min)(high, x));
}
float StockChart::Impl::Map(double value, StockRange range, const UiRect& rect) {
    return range.end > range.begin
               ? float(rect.left + (value - range.begin) / (range.end - range.begin) * rect.GetWidth())
               : float(rect.left);
}
int64_t StockChart::Impl::Time(size_t index) const {
    return data.IsMinute() ? data.Minute(index).time : data.Bar(index).time;
}
std::wstring StockChart::Impl::FormatTime(int64_t time, bool withDate) const {
    if (timeFormat)
        return timeFormat(time, withDate);
    const int offset = utcOffset * 60;
    if ((offset > 0 && time > (std::numeric_limits<int64_t>::max)() - offset) ||
        (offset < 0 && time < (std::numeric_limits<int64_t>::min)() - offset))
        return std::to_wstring(time);
    const int64_t t = time + offset, epoch = 11644473600LL, ticks = 10000000;
    if (t < -epoch || t > (std::numeric_limits<int64_t>::max)() / ticks - epoch)
        return std::to_wstring(time);
    ULARGE_INTEGER count;
    count.QuadPart = static_cast<ULONGLONG>(t + epoch) * ticks;
    FILETIME file = {count.LowPart, count.HighPart};
    SYSTEMTIME st = {};
    wchar_t buf[40] = {};
    if (!::FileTimeToSystemTime(&file, &st))
        return std::to_wstring(time);
    if (data.IsMinute() && withDate)
        swprintf_s(buf, L"%04u-%02u-%02u %02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    else if (data.IsMinute())
        swprintf_s(buf, L"%02u:%02u", st.wHour, st.wMinute);
    else if (period == StockBarPeriod::Year)
        swprintf_s(buf, L"%04u", st.wYear);
    else if (period == StockBarPeriod::Month)
        swprintf_s(buf, L"%04u-%02u", st.wYear, st.wMonth);
    else
        swprintf_s(buf, L"%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
    return buf;
}
void StockChart::Impl::ResetSurface() {
    fullSurface = fullPlot = plotDirty = navDirty = true;
    firstDirty = navFirstDirty = StockChartData::npos;
}
void StockChart::Impl::DirtyView() {
    plotDirty = fullPlot = true;
    firstDirty = StockChartData::npos;
}
bool StockChart::Impl::View(StockRange range) {
    const StockRange domain = data.Domain();
    if (!std::isfinite(range.begin) || !std::isfinite(range.end) || range.end <= range.begin ||
        domain.end <= domain.begin)
        return false;
    const double total = domain.end - domain.begin;
    const double span = Clamp(range.end - range.begin, (std::min)(1.0, total), total);
    const double first = Clamp(range.begin, domain.begin, domain.end - span);
    if (view.begin == first && view.end == first + span)
        return false;
    view = StockRange{first, first + span};
    DirtyView();
    if (viewListener) viewListener(view);
    return true;
}
StockChart::Impl::Drag StockChart::Impl::HitTestNavigator(const Layout& l, CPoint pt) const {
    if (!data.Size() || l.nav.IsRectEmpty() || pt.y < l.nav.top || pt.y >= l.nav.bottom)
        return None;
    const StockRange domain = data.Domain();
    if (domain.end <= domain.begin)
        return None;
    const float a = Map(view.begin, domain, l.nav), b = Map(view.end, domain, l.nav);
    const float leftDist = std::fabs(pt.x - a), rightDist = std::fabs(pt.x - b);
    const float margin = float(Dip(7));
    const float inner = (std::min)(margin, (std::max)(0.0f, (b - a) / 3.0f));
    if (leftDist <= margin && pt.x <= a + inner && leftDist <= rightDist)
        return LeftHandle;
    if (rightDist <= margin && pt.x >= b - inner)
        return RightHandle;
    if (Inside(l.nav, pt) && pt.x >= a && pt.x <= b)
        return Navigator;
    return None;
}
LPCTSTR StockChart::Impl::CursorForNavigator(Drag mode) {
    if (mode == LeftHandle || mode == RightHandle)
        return IDC_SIZEWE;
    if (mode == Navigator)
        return IDC_SIZEALL;
    return nullptr;
}

const StockChartData& StockChart::GetData() const {
    return impl_->data;
}
StockRange StockChart::GetViewport() const {
    return impl_->view;
}
void StockChart::ResetSeries() {
    Impl& s = *impl_;
    s.view = s.data.Domain();
    if (!s.data.IsMinute() && s.data.Size() > 120)
        s.view.begin = s.view.end - 120;
    s.ResetSurface();
    s.hover = false;
    s.linkedCursor = false;
    s.drag = Impl::None;
    SetMouseFocused(false);
    Invalidate();
    if (s.viewListener) s.viewListener(s.view);
}
bool StockChart::SetBars(std::vector<StockBar> bars) {
    if (!impl_->data.SetBars(std::move(bars)))
        return false;
    impl_->indicators.clear();
    impl_->secondaryPanel = false;
    ResetSeries();
    return true;
}
bool StockChart::SetIntradayPoints(std::vector<StockMinute> points) {
    if (!impl_->data.SetMinutes(std::move(points)))
        return false;
    impl_->indicators.clear();
    impl_->secondaryPanel = false;
    ResetSeries();
    return true;
}
bool StockChart::SetSessions(std::vector<StockSession> sessions) {
    if (!impl_->data.SetSessions(std::move(sessions)))
        return false;
    ResetSeries();
    return true;
}
bool StockChart::SetIntradaySessionData(std::vector<StockSession> sessions, std::vector<StockMinute> points) {
    StockChartData next;
    if (!next.SetSessions(std::move(sessions)) || !next.SetMinutes(std::move(points))) return false;
    impl_->data = std::move(next);
    impl_->indicators.clear();
    impl_->secondaryPanel = false;
    ResetSeries();
    return true;
}
void StockChart::AfterUpsert(StockRange oldDomain, int64_t time) {
    Impl& s = *impl_;
    const StockRange domain = s.data.Domain();
    if (oldDomain.end <= oldDomain.begin || s.view.end <= s.view.begin) {
        ResetSeries();
        return;
    }
    const StockRange changed = s.data.TimeRange(time, time);
    const size_t first = s.data.LowerBoundPosition(changed.begin);
    s.navDirty = true;
    s.navFirstDirty = (std::min)(s.navFirstDirty, first);
    // A full-history view grows; a zoomed view attached to the end keeps its span.
    if (domain.end != oldDomain.end) {
        const double added = domain.end - oldDomain.end;
        if (s.view.begin == oldDomain.begin && s.view.end == oldDomain.end) {
            s.View(domain);
        } else if (changed.begin <= s.view.begin ||
                   (first + 1 == s.data.Size() && s.view.end == oldDomain.end)) {
            // A historical insertion before the first visible bar preserves its time and subpixel offset.
            s.View(StockRange{s.view.begin + added, s.view.end + added});
        } else if (changed.begin < s.view.end) {
            s.View(StockRange{s.view.begin, s.view.end + added});
        }
    }
    if (changed.end > changed.begin && changed.begin < s.view.end) {
        // An insertion before the window can move index-based bars, including the first displayed bar.
        s.firstDirty = (std::min)(s.firstDirty, first);
        s.plotDirty = true;
    }
    UiRect local;
    bool transformed = false;
    for (Control* p = this; p; p = p->GetParent()) {
        const CPoint offset = p->GetRenderOffset();
        transformed = transformed || offset.x != 0 || offset.y != 0;
        // A translucent ancestor caches its subtree as one composition.
        if (p == this || p->IsAlpha())
            p->SetCacheDirty(true);
    }
    Window* window = GetWindow();
    if (!window || !IsVisible())
        return;
    if (transformed) {
        UiRect client;
        ::GetClientRect(window->GetHWND(), &client);
        window->Invalidate(client);
    } else if (s.TailDamage(first, local)) {
        const UiRect client = GetPosWithScrollOffset();
        local.Offset(client.left, client.top);
        window->Invalidate(local);
        s.incrementalPaintRequested = true;
    } else {
        Invalidate();
        s.incrementalPaintRequested = false;
    }
}
bool StockChart::UpsertBar(const StockBar& bar) {
    StockRange old = impl_->data.Domain();
    if (!impl_->data.UpsertBar(bar))
        return false;
    AfterUpsert(old, bar.time);
    return true;
}
bool StockChart::UpsertMinute(const StockMinute& point) {
    StockRange old = impl_->data.Domain();
    if (!impl_->data.UpsertMinute(point))
        return false;
    AfterUpsert(old, point.time);
    return true;
}

void StockChart::SetViewport(StockRange range) {
    if (impl_->View(range))
        Invalidate();
}
void StockChart::SetVisibleRange(size_t first, size_t end) {
    const size_t count = impl_->data.Size();
    if (first >= count || first >= end)
        return;
    end = (std::min)(end, count);
    SetViewport(impl_->data.TimeRange(impl_->Time(first), impl_->Time(end - 1)));
}
std::pair<size_t, size_t> StockChart::GetVisibleRange() const {
    return std::make_pair(impl_->data.LowerBoundPosition(impl_->view.begin),
                          impl_->data.LowerBoundPosition(impl_->view.end));
}
bool StockChart::SetTimeRange(int64_t first, int64_t last) {
    const StockRange range = impl_->data.TimeRange(first, last);
    if (range.end <= range.begin)
        return false;
    SetViewport(range);
    return true;
}
void StockChart::PanBy(int64_t bars) {
    Impl& s = *impl_;
    if (!s.data.Size() || !bars)
        return;
    const size_t origin = (std::min)(s.data.LowerBoundPosition(s.view.begin), s.data.Size() - 1);
    const size_t next = static_cast<size_t>(
        Impl::Clamp(static_cast<double>(origin) + bars, 0, static_cast<double>(s.data.Size() - 1)));
    const double shift = s.data.Position(next) - s.data.Position(origin);
    SetViewport(StockRange{s.view.begin + shift, s.view.end + shift});
}
void StockChart::ZoomAt(double factor, double anchor) {
    Impl& s = *impl_;
    if (!(factor > 0) || !std::isfinite(factor) || !std::isfinite(anchor))
        return;
    anchor = Impl::Clamp(anchor, 0, 1);
    const StockRange d = s.data.Domain();
    if (d.end <= d.begin)
        return;
    const double span = s.view.end - s.view.begin;
    const double next = Impl::Clamp(span / factor, (std::min)(1.0, d.end - d.begin), d.end - d.begin);
    const double begin = s.view.begin + anchor * (span - next);
    SetViewport(StockRange{begin, begin + next});
}
void StockChart::SetRenderer(ChartBackend backend) {
    if (impl_->requested == backend)
        return;
    impl_->requested = backend;
    impl_->ResetSurface();
    Invalidate();
}
ChartBackend StockChart::GetActualRenderer() const {
    return impl_->renderer.ActualBackend();
}
ChartRenderTarget StockChart::GetActualRenderTarget() const {
    return impl_->renderer.ActualTarget();
}
const std::wstring& StockChart::GetRendererAdapterName() const {
    return impl_->renderer.AdapterName();
}
HRESULT StockChart::GetHardwareResult() const {
    return impl_->renderer.HardwareResult();
}
HRESULT StockChart::GetFallbackReason() const {
    return impl_->renderer.FallbackReason();
}
const StockChartDiagnostics& StockChart::GetDiagnostics() const {
    return impl_->diagnostics;
}
const StockChartStyle& StockChart::GetStyle() const {
    if (impl_->skinColors.Refresh()) impl_->ResetSurface();
    return impl_->style;
}
void StockChart::SetStyle(const StockChartStyle& style) {
    impl_->skinColors.Clear();
    impl_->style = style;
    impl_->ResetSurface();
    Invalidate();
}
void StockChart::SetDisplayUtcOffsetMinutes(int minutes) {
    impl_->utcOffset = static_cast<int>(Impl::Clamp(minutes, -24 * 60, 24 * 60));
    Invalidate();
}
void StockChart::SetBarPeriod(StockBarPeriod period) {
    impl_->period = period;
    Invalidate();
}
void StockChart::SetPreviousClose(double price) {
    const double next = std::isfinite(price) && price > 0 ? price : 0;
    if (impl_->previousClose == next) return;
    const bool haveReference = impl_->previousClose > 0;
    impl_->previousClose = next;
    if (impl_->data.IsMinute() && haveReference != (next > 0)) impl_->ResetSurface();
    else impl_->DirtyView();
    Invalidate();
}
void StockChart::SetPriceFormatter(std::function<std::wstring(double)> format) {
    impl_->priceFormat = std::move(format);
    Invalidate();
}
void StockChart::SetVolumeFormatter(std::function<std::wstring(uint64_t)> format) {
    impl_->volumeFormat = std::move(format);
    Invalidate();
}
void StockChart::SetTimeFormatter(std::function<std::wstring(int64_t, bool)> format) {
    impl_->timeFormat = std::move(format);
    Invalidate();
}
void StockChart::SetViewListener(std::function<void(StockRange)> listener) {
    impl_->viewListener = std::move(listener);
}
void StockChart::SetSampleDetailFormatter(std::function<std::wstring(int64_t)> format) {
    impl_->sampleDetail = std::move(format);
    Invalidate();
}
void StockChart::SetCursorListener(std::function<void(bool, int64_t)> listener) {
    impl_->cursorListener = std::move(listener);
}
void StockChart::SetCursorTime(bool active, int64_t time) {
    if (impl_->linkedCursor == active && (!active || impl_->cursorTime == time)) return;
    impl_->linkedCursor = active;
    impl_->cursorTime = time;
    Invalidate();
}
bool StockChart::GetCursorTime(int64_t& time) const {
    const auto& s = *impl_;
    if (s.hover && s.drag == Impl::None && s.layout.price.GetWidth() > 0) {
        const size_t i = s.data.Hit(s.view.begin + double(s.pointer.x - s.layout.price.left) /
                                    s.layout.price.GetWidth() * (s.view.end - s.view.begin));
        if (i != StockChartData::npos) { time = s.Time(i); return true; }
    }
    if (!s.linkedCursor) return false;
    time = s.cursorTime;
    return true;
}
void StockChart::SetMovingAverages(std::vector<StockMaStyle> lines) {
    impl_->averages.clear();
    for (const StockMaStyle& s : lines) {
        if (!s.period)
            continue;
        impl_->averages.emplace_back();
        impl_->averages.back().style = s;
    }
    impl_->DirtyView();
    Invalidate();
}
void StockChart::SetVolumeVisible(bool visible) {
    if (impl_->volumeVisible == visible)
        return;
    impl_->volumeVisible = visible;
    impl_->ResetSurface();
    Invalidate();
}
void StockChart::SetEventMarkers(std::vector<StockChartEvent> markers) {
    std::stable_sort(markers.begin(), markers.end(),
                     [](const StockChartEvent& a, const StockChartEvent& b) { return a.time < b.time; });
    impl_->events.swap(markers);
    impl_->DirtyView();
    Invalidate();
}
void StockChart::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"renderer") {
        ChartBackend backend = ChartBackend::Auto;
        if (value == L"cpu") backend = ChartBackend::Cpu;
        else if (value == L"d2d" || value == L"direct2d") backend = ChartBackend::Direct2D;
        else if (value == L"d2d-gpu") backend = ChartBackend::Direct2DHardware;
        SetRenderer(backend);
        return;
    }
    if (name == L"font") {
        impl_->font = value;
        Invalidate();
        return;
    }
    if (name == L"utcoffsetminutes") {
        SetDisplayUtcOffsetMinutes(_wtoi(value.c_str()));
        return;
    }
    if (name == L"showvolume") {
        SetVolumeVisible(value == L"true");
        return;
    }
    if (name == L"indicatorreadout") {
        impl_->indicatorReadout = value == L"true";
        Invalidate();
        return;
    }
    if (name == L"previousclose") {
        SetPreviousClose(_wtof(value.c_str()));
        return;
    }
    if (name == L"period") {
        SetBarPeriod(value == L"year"    ? StockBarPeriod::Year
                     : value == L"month" ? StockBarPeriod::Month
                     : value == L"week"  ? StockBarPeriod::Week
                                         : StockBarPeriod::Day);
        return;
    }
    StockChartStyle& s = impl_->style;
    if (name == L"gradient")
        s.gradient = value == L"true";
    else if (name == L"dots")
        s.dots = value == L"true";
    else if (name == L"connectprices")
        s.connectPrices = value == L"true";
    else if (name == L"showaverage")
        s.showAverage = value == L"true";
    else if (name == L"chartcolor")
        impl_->skinColors.Set(s.background, value);
    else if (name == L"gridcolor")
        impl_->skinColors.Set(s.grid, value);
    else if (name == L"textcolor")
        impl_->skinColors.Set(s.text, value);
    else if (name == L"risecolor")
        impl_->skinColors.Set(s.rise, value);
    else if (name == L"fallcolor")
        impl_->skinColors.Set(s.fall, value);
    else if (name == L"linecolor")
        impl_->skinColors.Set(s.line, value);
    else if (name == L"averagecolor")
        impl_->skinColors.Set(s.average, value);
    else if (name == L"areatopcolor")
        impl_->skinColors.Set(s.areaTop, value);
    else if (name == L"areabottomcolor")
        impl_->skinColors.Set(s.areaBottom, value);
    else if (name == L"markercolor")
        impl_->skinColors.Set(s.marker, value);
    else if (name == L"navigatorcolor")
        impl_->skinColors.Set(s.navigator, value);
    else if (name == L"selectioncolor")
        impl_->skinColors.Set(s.selection, value);
    else if (name == L"crosshaircolor")
        impl_->skinColors.Set(s.crosshair, value);
    else {
        Control::SetAttribute(name, value);
        return;
    }
    impl_->ResetSurface();
    Invalidate();
}

UiRect StockChart::GetPlotRect() const {
    UiRect r = GetPosWithScrollOffset();
    UiRect plot = impl_->Measure(r.GetWidth(), r.GetHeight(), DpiManager::GetInstance()->GetScale()).price;
    plot.Offset(r.left, r.top);
    return plot;
}
UiRect StockChart::GetNavigatorRect() const {
    UiRect r = GetPosWithScrollOffset();
    UiRect nav = impl_->Measure(r.GetWidth(), r.GetHeight(), DpiManager::GetInstance()->GetScale()).nav;
    nav.Offset(r.left, r.top);
    return nav;
}
void StockChart::HandleMessage(EventArgs& event) {
    Impl& s = *impl_;
    const bool down = event.Type == kEventMouseButtonDown || event.Type == kEventPointDown;
    const bool up = event.Type == kEventMouseButtonUp || event.Type == kEventPointUp;
    const bool move = event.Type == kEventMouseMove || event.Type == kEventPointMove;
    if (up || event.Type == kEventInternalKillFocus || !IsEnabled()) {
        const bool handled = up && s.drag != Impl::None;
        s.drag = Impl::None;
        SetMouseFocused(false);
        if (handled) {
            const UiRect origin = GetPosWithScrollOffset();
            CPoint pt = event.ptMouse;
            pt.Offset(-origin.left, -origin.top);
            const Impl::Layout l =
                s.Measure(origin.GetWidth(), origin.GetHeight(), DpiManager::GetInstance()->GetScale());
            LPCTSTR cursor = Impl::CursorForNavigator(s.HitTestNavigator(l, pt));
            ::SetCursor(::LoadCursor(nullptr, cursor ? cursor : IDC_ARROW));
            return;
        }
    }
    if (event.Type == kEventMouseLeave) {
        if (s.hover) {
            s.hover = false;
            if (s.cursorListener) s.cursorListener(false, 0);
            Invalidate();
        }
    }
    if (!IsEnabled() || !IsMouseEnabled() || !s.data.Size()) {
        Control::HandleMessage(event);
        return;
    }
    if (event.Type == kEventKeyDown && IsKeyboardEnabled()) {
        if ((event.wParam == VK_LEFT || event.wParam == VK_RIGHT) && (::GetKeyState(VK_SHIFT) < 0)) {
            const auto visible = GetVisibleRange();
            if (visible.first < visible.second) {
                const auto range = s.data.TimeRange(s.cursorTime, s.cursorTime);
                size_t index = s.linkedCursor ? s.data.LowerBoundPosition(range.begin) : visible.second - 1;
                index = (std::max)(visible.first, (std::min)(index, visible.second - 1));
                if (event.wParam == VK_LEFT && index > visible.first) --index;
                if (event.wParam == VK_RIGHT && index + 1 < visible.second) ++index;
                s.hover = false;
                SetCursorTime(true, s.Time(index));
                if (s.cursorListener) s.cursorListener(true, s.Time(index));
            }
            return;
        }
        switch (event.wParam) {
        case VK_LEFT:
            PanBy(-1);
            return;
        case VK_RIGHT:
            PanBy(1);
            return;
        case VK_ADD:
        case VK_UP:
            ZoomAt(1.25, 0.5);
            return;
        case VK_SUBTRACT:
        case VK_DOWN:
            ZoomAt(0.8, 0.5);
            return;
        case VK_HOME:
            SetViewport(s.data.Domain());
            return;
        }
    }
    const UiRect origin = GetPosWithScrollOffset();
    CPoint pt = event.ptMouse;
    if (event.Type == kEventMouseScrollWheel && !pt.x && !pt.y && GetWindow())
        pt = GetWindow()->GetLastMousePos();
    pt.Offset(-origin.left, -origin.top);
    const Impl::Layout l =
        s.Measure(origin.GetWidth(), origin.GetHeight(), DpiManager::GetInstance()->GetScale());
    if (event.Type == kEventSetCursor) {
        const Impl::Drag mode = s.drag != Impl::None ? s.drag : s.HitTestNavigator(l, pt);
        if (LPCTSTR cursor = Impl::CursorForNavigator(mode)) {
            ::SetCursor(::LoadCursor(nullptr, cursor));
            return;
        }
        Control::HandleMessage(event);
        return;
    }
    const bool inPlot = Inside(l.price, pt) || Inside(l.volume, pt) || Inside(l.secondary, pt);
    if (event.Type == kEventMouseScrollWheel && inPlot && l.price.GetWidth() > 0) {
        const double anchor = double(pt.x - l.price.left) / l.price.GetWidth();
        ZoomAt(std::pow(1.25, static_cast<int>(event.wParam) / double(WHEEL_DELTA)), anchor);
        return;
    }
    const StockRange domain = s.data.Domain();
    if (down) {
        const Impl::Drag navHit = s.HitTestNavigator(l, pt);
        if (navHit != Impl::None) {
            s.drag = navHit;
        } else if (Inside(l.nav, pt)) {
            const double center =
                domain.begin + double(pt.x - l.nav.left) / l.nav.GetWidth() * (domain.end - domain.begin);
            const double half = (s.view.end - s.view.begin) / 2;
            SetViewport(StockRange{center - half, center + half});
            s.drag = Impl::Navigator;
        } else if (inPlot)
            s.drag = Impl::Plot;
        if (s.drag != Impl::None) {
            s.dragX = pt.x;
            s.dragStart = s.view;
            s.hover = false;
            if (s.cursorListener) s.cursorListener(false, 0);
            SetMouseFocused(true);
            if (LPCTSTR cursor = Impl::CursorForNavigator(s.drag))
                ::SetCursor(::LoadCursor(nullptr, cursor));
            Invalidate();
            return;
        }
    }
    if (move && s.drag != Impl::None) {
        // Window translates WM_MOUSELEAVE into a synthetic mouse move at (-1,-1).
        // A captured drag continues at the next actual pointer coordinate.
        if (event.Type == kEventMouseMove && event.lParam == -1 && !event.wParam)
            return;
        const int width = s.drag == Impl::Plot ? l.price.GetWidth() : l.nav.GetWidth();
        if (width < 1)
            return;
        StockRange r = s.dragStart;
        const double delta = double(pt.x - s.dragX) / width *
                             (s.drag == Impl::Plot ? r.begin - r.end : domain.end - domain.begin);
        const double minSpan = (std::min)(1.0, domain.end - domain.begin);
        if (s.drag == Impl::LeftHandle)
            r.begin = Impl::Clamp(r.begin + delta, domain.begin, r.end - minSpan);
        else if (s.drag == Impl::RightHandle)
            r.end = Impl::Clamp(r.end + delta, r.begin + minSpan, domain.end);
        else {
            r.begin += delta;
            r.end += delta;
        }
        SetViewport(r);
        if (LPCTSTR cursor = Impl::CursorForNavigator(s.drag))
            ::SetCursor(::LoadCursor(nullptr, cursor));
        return;
    }
    if (move) {
        const bool changed = (s.hover != inPlot) || (inPlot && (pt.x != s.pointer.x || pt.y != s.pointer.y));
        s.pointer = pt;
        s.hover = inPlot;
        s.linkedCursor = false;
        if (changed && s.cursorListener) {
            const size_t hit = inPlot && l.price.GetWidth() > 0
                ? s.data.Hit(s.view.begin + double(pt.x - l.price.left) / l.price.GetWidth() * (s.view.end - s.view.begin))
                : StockChartData::npos;
            s.cursorListener(hit != StockChartData::npos, hit == StockChartData::npos ? 0 : s.Time(hit));
        }
        if (changed)
            Invalidate();
        if (inPlot)
            return;
    }
    Control::HandleMessage(event);
}

void StockChart::PaintStatusImage(IRenderContext* target) {
    stock_profile::Scope profile(stock_profile::Stage::Paint);
    Control::PaintStatusImage(target);
    Impl& s = *impl_;
    if (s.skinColors.Refresh()) s.ResetSurface();
    const UiRect dest = GetPos();
    if (!target || dest.IsRectEmpty() || !s.UpdateSurface(dest))
        return;
    UiRect dirty = m_rcPaint;
    dirty.Offset(-dest.left, -dest.top);
    s.renderer.Blit(target, dest, dirty);
    s.DrawOverlay(target, dest);
    ++s.diagnostics.paintedFrames;
    if (s.requestFullAfterPaint) {
        s.requestFullAfterPaint = false;
        Invalidate();
    }
}
} // namespace ui
