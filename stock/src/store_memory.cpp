#include "store_backend.hpp"
#include <iterator>

namespace stock::storage {
namespace {
using Key = std::tuple<std::string, std::string, std::string>;
using History = std::map<Version, Row>;

class Memory final : public Backend {
    std::map<Key, History> rows_;
    std::map<std::pair<Version, std::size_t>, std::string> journal_;
    std::vector<std::pair<Key, Version>> staged_;
    Version version_ = 0, floor_ = 0;

  public:
    Version latest() const override { return version_; }
    Version floor() const override { return floor_; }
    void begin() override { staged_.clear(); }
    void begin_read() override {}
    void finish(Version v) override {
        version_ = v;
        staged_.clear();
    }

    void reject() noexcept override {
        for (const auto &[key, v] : staged_) {
            auto found = rows_.find(key);
            if (found == rows_.end())
                continue;
            found->second.erase(v);
            if (found->second.empty())
                rows_.erase(found);
        }
        staged_.clear();
        journal_.erase(journal_.upper_bound({version_, std::numeric_limits<std::size_t>::max()}),
                       journal_.end());
    }
    std::optional<std::string> get(const std::string &s, const std::string &k, const std::string &id,
                                   Version v) const override {
        auto found = rows_.find({s, k, id});
        if (found == rows_.end())
            return {};
        auto upper = found->second.upper_bound(v);
        if (upper == found->second.begin())
            return {};
        return std::prev(upper)->second.payload;
    }
    std::vector<Row> list(const std::string &s, const std::string &k, Version v, Limit begin,
                          Limit end) const override {
        std::vector<Row> result;
        for (auto i = rows_.lower_bound({s, k, {}}); i != rows_.end(); ++i) {
            if (std::get<0>(i->first) != s || std::get<1>(i->first) != k)
                break;
            auto upper = i->second.upper_bound(v);
            if (upper == i->second.begin())
                continue;
            const auto &row = std::prev(upper)->second;
            if ((!begin || row.time >= *begin) && (!end || row.time < *end))
                result.push_back(row);
        }
        return result;
    }
    void set(const std::string &s, const std::string &k, const Row &row, Version v) override {
        Key key{s, k, row.id};
        staged_.emplace_back(key, v);
        rows_[key][v] = row;
    }
    void append(Version v, std::size_t ordinal, const std::string &event) override {
        journal_.emplace(std::make_pair(v, ordinal), event);
    }
    std::vector<std::string> log(Version after, Version through) const override {
        std::vector<std::string> result;
        auto start = journal_.upper_bound({after, std::numeric_limits<std::size_t>::max()});
        for (; start != journal_.end() && start->first.first <= through; ++start)
            result.push_back(start->second);
        return result;
    }
    void prune(Version f) override {
        for (auto &[key, history] : rows_) {
            auto upper = history.upper_bound(f);
            if (upper != history.begin())
                history.erase(history.begin(), std::prev(upper));
        }
        journal_.erase(journal_.begin(), journal_.upper_bound({f, std::numeric_limits<std::size_t>::max()}));
        floor_ = f;
    }
};
} // namespace
} // namespace stock::storage

namespace stock {
std::shared_ptr<Store> Store::memory() { return storage::make_store(std::make_unique<storage::Memory>()); }
} // namespace stock
