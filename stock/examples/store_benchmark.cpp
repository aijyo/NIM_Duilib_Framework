#include "stock/store.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace stock;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
namespace {
std::size_t positive_count(const char *arg) {
    std::string_view text(arg);
    std::size_t n = 0;
    auto result = std::from_chars(text.data(), text.data() + text.size(), n);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || n == 0 || n > 10000000)
        throw std::invalid_argument("row and batch counts must be in [1,10000000]");
    return n;
}
struct TemporaryDatabase {
    fs::path path;
    ~TemporaryDatabase() {
        std::error_code ignored;
        fs::remove(path, ignored);
        fs::remove(path.string() + "-wal", ignored);
        fs::remove(path.string() + "-shm", ignored);
    }
};
void run(const char *name, Store &store, std::size_t total, std::size_t batch) {
    SeriesKey key{"benchmark", "SYNTH", Dataset::Trades, "tick", "regular", "raw", ""};
    std::vector<double> commits, queries;
    const auto start = Clock::now();
    for (std::size_t first = 0; first < total; first += batch) {
        const auto count = (std::min)(batch, total - first);
        Event e;
        e.key = key;
        e.kind = EventKind::Trades;
        e.sequence = first + count;
        e.id = std::to_string(first + 1);
        e.trades.reserve(count);
        for (std::size_t i = first; i < first + count; ++i)
            e.trades.push_back({std::to_string(i + 1),
                                static_cast<Time>(i),
                                20250102,
                                {12345 + static_cast<std::int64_t>(i % 17), 2},
                                {100, 0},
                                i % 2 ? "sell" : "buy"});
        const auto before = Clock::now();
        store.commit({std::move(e)});
        commits.push_back(std::chrono::duration<double, std::milli>(Clock::now() - before).count());
    }
    double seconds = std::chrono::duration<double>(Clock::now() - start).count();
    const auto width = (std::min<std::size_t>)(100, total);
    const auto version = store.version();
    for (std::size_t sample = 0; sample < 100; ++sample) {
        const auto begin = (total - width) * sample / 99;
        const auto before = Clock::now();
        auto page = store.range(key, static_cast<Time>(begin), static_cast<Time>(begin + width), version);
        queries.push_back(std::chrono::duration<double, std::milli>(Clock::now() - before).count());
        if (page.trades.size() != width || page.watermark != total)
            throw std::runtime_error("range or watermark mismatch");
    }
    auto p95 = [](std::vector<double> &v) {
        std::sort(v.begin(), v.end());
        return v[(v.size() * 95 + 99) / 100 - 1];
    };
    std::cout << name << " rows=" << total << " batch=" << batch << " commits=" << commits.size()
              << " seconds=" << seconds << " rows_per_s=" << total / seconds
              << " commit_p95_ms=" << p95(commits) << " range_" << width << "_p95_ms=" << p95(queries)
              << '\n';
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc > 3)
            throw std::invalid_argument("usage: stock_store_benchmark [rows] [batch]");
        std::size_t rows = argc > 1 ? positive_count(argv[1]) : 10000;
        std::size_t batch = argc > 2 ? positive_count(argv[2]) : 250;
        {
            auto memory = Store::memory();
            run("memory", *memory, rows, batch);
        }
        auto nonce = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        TemporaryDatabase temp{fs::temp_directory_path() /
                               ("stock-store-bench-" + std::to_string(nonce) + ".sqlite")};
        auto disk = Store::sqlite(temp.path);
        run("sqlite_wal", *disk, rows, batch);
        disk.reset();
        disk = Store::sqlite(temp.path);
        SeriesKey key{"benchmark", "SYNTH", Dataset::Trades, "tick", "regular", "raw", ""};
        if (disk->range(key, rows - 1, rows).trades.size() != 1)
            throw std::runtime_error("reopen lost final trade");
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
