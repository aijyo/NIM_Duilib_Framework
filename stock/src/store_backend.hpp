#pragma once

#include "stock/store.hpp"
#include <limits>

namespace stock::storage {

using Version = std::uint64_t;
using Limit = std::optional<Time>;

struct Row {
    std::string id;
    Time time;
    std::string payload;
};

// Store serializes access. Within a write transaction get/list can read the
// pending version. commit and reject release the write lock on every backend.
struct Backend {
    virtual ~Backend() = default;
    virtual Version latest() const = 0;
    virtual Version floor() const = 0;
    virtual void begin() = 0;
    virtual void begin_read() = 0;
    virtual void finish(Version version) = 0;
    virtual void reject() noexcept = 0;
    virtual std::optional<std::string> get(const std::string &series, const std::string &kind,
                                           const std::string &id, Version version) const = 0;
    virtual std::vector<Row> list(const std::string &series, const std::string &kind, Version version,
                                  Limit begin = {}, Limit end = {}) const = 0;
    virtual void set(const std::string &series, const std::string &kind, const Row &row, Version version) = 0;
    virtual void append(Version version, std::size_t ordinal, const std::string &event) = 0;
    virtual std::vector<std::string> log(Version after, Version through) const = 0;
    virtual void prune(Version floor) = 0;
};

std::shared_ptr<Store> make_store(std::unique_ptr<Backend>);

} // namespace stock::storage
