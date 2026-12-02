#pragma once

#include "stock/core.hpp"

#include <filesystem>
#include <memory>
#include <ostream>

namespace stock {

// A detached, owning view. All series requested with the same version see the
// same warehouse commit, including across process restarts.
struct Snapshot {
    SeriesKey key;
    std::uint64_t version = 0;
    std::uint64_t data_version = 0;
    std::optional<std::uint64_t> watermark; // Last accepted source sequence.
    std::vector<Bar> bars;
    std::vector<Quote> quotes; // Materialized fields as of each quote time.
    std::vector<Trade> trades;
    std::optional<Book> book; // Latest complete baseline with applicable deltas.
    bool needs_baseline = false;
    std::vector<Coverage> coverage; // Disjoint [begin,end); history boundaries are separate markers.
};

enum class MetadataKind { Instrument, Alias, Calendar, CorporateAction, Watchlist };
struct MetadataRecord {
    MetadataKind kind;
    std::string key, payload;
};
struct CorporateActionRecord {
    std::string id, type;
    Time effective = 0;
    std::map<std::string, Decimal> terms; // Explicitly named quantities, e.g. price_multiplier.
};

class Store {
  public:
    static std::shared_ptr<Store> memory();
    static std::shared_ptr<Store> sqlite(const std::filesystem::path &file);
    virtual ~Store() = default;
    virtual std::uint64_t version() const = 0;
    virtual std::uint64_t commit(const std::vector<Event> &events) = 0;
    virtual Snapshot snapshot(const SeriesKey &key, std::optional<std::uint64_t> version = {}) const = 0;
    virtual Snapshot range(const SeriesKey &key, Time begin, Time end,
                           std::optional<std::uint64_t> version = {}) const = 0;
    virtual std::vector<Event> journal(std::uint64_t after_version = 0,
                                       std::optional<std::uint64_t> through_version = {}) const = 0;
    virtual std::uint64_t put(const std::vector<MetadataRecord> &records) = 0;
    virtual std::optional<std::string> metadata(MetadataKind kind, const std::string &key,
                                                std::optional<std::uint64_t> version = {}) const = 0;
    virtual void retain_from(std::uint64_t version) = 0;

    std::uint64_t put_instrument(const Instrument &value);
    std::optional<Instrument> instrument(const std::string &id,
                                         std::optional<std::uint64_t> version = {}) const;
    std::uint64_t put_calendar(const Calendar &value);
    std::optional<Calendar> calendar(const std::string &id, std::optional<std::uint64_t> version = {}) const;
    // Replace the complete effective-dated mapping for one external symbol.
    std::uint64_t put_aliases(const std::string &source, const std::string &external,
                              std::vector<Alias> history);
    std::optional<Instrument> resolve(const std::string &source, const std::string &external, Time when,
                                      std::optional<std::uint64_t> version = {}) const;
    std::uint64_t put_watchlist(const std::string &name, const std::vector<std::string> &ordered_instruments);
    std::optional<std::vector<std::string>> watchlist(const std::string &name,
                                                      std::optional<std::uint64_t> version = {}) const;
    std::uint64_t put_actions(const std::string &source, const std::string &instrument,
                              std::vector<CorporateActionRecord> actions);
    std::vector<CorporateActionRecord> actions(const std::string &source, const std::string &instrument,
                                               std::optional<std::uint64_t> version = {}) const;
};

// Header + exact numeric rows, with empty cells for unavailable fields.
// The detached snapshot and its coverage can also be exported losslessly as JSONL.
void write_bars_csv(std::ostream &, const Snapshot &);
void write_snapshot_jsonl(std::ostream &, const Snapshot &);

} // namespace stock
