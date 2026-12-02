#pragma once

#include "stock/calc.hpp"
#include "ui_components/chart/stock_chart.h"
#include "ui_components/data_grid/data_grid.h"
#include <set>

namespace stock::dui {
struct PlotLine {
    IndicatorLine line;
    DWORD color = 0xff986b32;
    bool secondary = false, histogram = false;
};
struct ChartFrame {
    SeriesKey key;
    std::uint64_t generation = 0, version = 0;
    std::vector<Bar> bars;
    std::vector<PlotLine> lines;
    std::vector<TradingSession> sessions;
    std::vector<Coverage> coverage;
    unsigned price_digits = 2, volume_digits = 0;
    std::wstring volume_unit;
};
// Create one inbox per selected view on the UI thread. Sink may outlive the
// window and may run on a worker. Wake should post a message without blocking.
class ChartInbox {
  public:
    ChartInbox(SeriesKey key, std::uint64_t generation, std::function<bool()> wake);
    ChartInbox(const ChartInbox &) = delete;
    ChartInbox &operator=(const ChartInbox &) = delete;
    ~ChartInbox();
    std::function<void(ChartFrame)> Sink() const;
    std::optional<ChartFrame> Take();

  private:
    struct State;
    std::shared_ptr<State> state_;
};
class MarketChart : public ui::StockChart {
  public:
    MarketChart();
    void BeginView(SeriesKey key, std::uint64_t generation);
    // UI thread. False for superseded work. Invalid snapshots throw before replacing the view.
    bool Present(ChartFrame frame);
    const Bar *At(Time time) const;
    std::uint64_t Version() const { return version_; }
    std::uint64_t PaintedVersion() const { return painted_version_; }
    size_t Omitted() const { return omitted_; }
    std::uint64_t TailUpdates() const { return tail_updates_; }

  protected:
    void PaintStatusImage(ui::IRenderContext *render) override;

  private:
    SeriesKey key_;
    std::uint64_t generation_ = 0, version_ = 0;
    bool presented_ = false;
    size_t omitted_ = 0;
    std::uint64_t tail_updates_ = 0;
    std::uint64_t painted_version_ = 0;
    std::vector<Bar> records_;
    std::vector<TradingSession> sessions_;
    unsigned price_digits_ = 2, volume_digits_ = 0;
    std::wstring volume_unit_;
};

struct QuoteRow {
    std::string instrument;
    std::wstring name;
    std::optional<Decimal> price, change_percent;
    Time time = 0;
    std::wstring status;
};
class QuoteGrid : public ui::DataGrid {
  public:
    QuoteGrid();
    void SetQuotes(std::vector<QuoteRow> rows);
    std::string SelectedInstrument() const;
    std::vector<std::vector<std::wstring>> VisibleText() const;
    void SortByColumn(int column) override;
    using VisibleChanged =
        std::function<void(const std::set<std::string> &added, const std::set<std::string> &removed)>;
    void SetVisibleListener(VisibleChanged listener);
    void SetPos(ui::UiRect rect) override;
    void SetScrollPos(ui::CSize pos) override;
    void SetVisible(bool visible) override;
    void SetInternVisible(bool visible) override;

  private:
    std::vector<QuoteRow> rows_;
    int sort_column_ = -1;
    bool ascending_ = true;
    VisibleChanged visible_changed_;
    std::set<std::string> visible_;
    void Project(std::vector<QuoteRow> rows);
    void UpdateVisible();
};

class DepthGrid : public ui::DataGrid {
  public:
    DepthGrid();
    void Present(const Book &book);
    void SortByColumn(int) override {}
};
class TradesGrid : public ui::DataGrid {
  public:
    TradesGrid();
    // Supply the store's deduplicated, ordered trade snapshot; timestamps remain microseconds.
    void Present(const std::vector<Trade> &trades);
    void SortByColumn(int) override {}
};
ui::Control *CreateControl(const std::wstring &name);
std::wstring Wide(std::string_view text);
} // namespace stock::dui
