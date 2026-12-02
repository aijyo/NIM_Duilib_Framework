#pragma once
#include "stock/calc.hpp"
#include "stock/feed.hpp"
#include "stock/store.hpp"
#include <thread>

namespace stock {
struct Frame {
    SeriesKey key;
    std::uint64_t version = 0, data_version = 0;
    std::vector<Bar> bars;
    std::vector<IndicatorLine> indicators;
    std::vector<IndicatorSpec> formulas;
    std::vector<Coverage> coverage;
    std::optional<Instrument> instrument;
    std::vector<Quote> quotes;
    std::vector<Trade> trades;
    std::optional<Book> book;
    bool needs_baseline = false;
    std::map<std::string, std::string> provenance;
};
using FrameSink = std::function<void(const Frame &)>;
using ErrorSink = std::function<void(std::exception_ptr)>;
class Runtime {
  public:
    explicit Runtime(std::shared_ptr<Store>, std::shared_ptr<Feed> = {});
    ~Runtime();
    Runtime(const Runtime &) = delete;
    Runtime &operator=(const Runtime &) = delete;
    std::uint64_t ingest(const Event &);
    std::uint64_t ingest(const std::vector<Event> &);
    std::uint64_t update_metadata(const std::vector<MetadataRecord> &);
    Frame frame(const SeriesKey &, const std::vector<IndicatorSpec> & = {},
                std::optional<std::uint64_t> version = {}) const;
    std::vector<Bar> bars(const SeriesKey &key) const;
    std::vector<Frame> frames(const std::vector<SeriesKey> &, const std::vector<IndicatorSpec> & = {}) const;
    // Observer callbacks run on the calculation worker. Reset its token before disposing the view.
    Subscription watch(const SeriesKey &, std::vector<IndicatorSpec>, FrameSink, ErrorSink = {});
    PageStatus load_history(HistoryRequest);
    void wait_idle() const;

  private:
    struct State;
    std::shared_ptr<State> state_;
    std::thread worker_;
};

// Calculate with full warm-up history at one commit, then emit rows in [begin,end).
// JSONL includes metadata/coverage even if the range is empty.
void write_analysis_jsonl(std::ostream &, const Frame &, Time begin, Time end);
void write_analysis_csv(std::ostream &, const Frame &, Time begin, Time end);
void write_view_csv(std::ostream &, const std::vector<std::vector<std::string>> &displayed_rows);
} // namespace stock
