#include "publish_file.hpp"
#include "stock/runtime.hpp"
#include "stock/market.hpp"
#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <random>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;
namespace {
std::ifstream input(const fs::path &path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        throw std::runtime_error("cannot open " + path.u8string());
    return stream;
}
std::string contents(const fs::path &path) {
    auto in = input(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
template <class T> T integer(std::string_view s) {
    T n{};
    auto result = std::from_chars(s.data(), s.data() + s.size(), n);
    if (result.ec != std::errc{} || result.ptr != s.data() + s.size())
        throw std::invalid_argument("invalid integer");
    return n;
}
stock::IndicatorSpec formula(std::string_view arg) {
    auto separator = arg.find(':');
    stock::IndicatorSpec s{std::string(arg.substr(0, separator)), {}};
    if (separator != arg.npos) {
        auto params = arg.substr(separator + 1);
        for (;;) {
            auto comma = params.find(',');
            s.periods.push_back(integer<int>(params.substr(0, comma)));
            if (comma == params.npos)
                break;
            params.remove_prefix(comma + 1);
        }
    }
    return s;
}
void usage() {
    std::cerr << "stock_cli replay DB EVENTS.jsonl\n"
                 "stock_cli instrument|calendar|factors DB METADATA.json\n"
                 "stock_cli record DB OUTPUT.jsonl\n"
                 "stock_cli export DB KEY.json BEGIN_US END_US OUTPUT.csv|OUTPUT.jsonl [SMA:2 EMA:3 "
                 "MACD:12,26,9 ...]\n"
                 "stock_cli derive DB KEY.json BEGIN_US END_US OUTPUT DIRECTION PERIOD FACTOR_SOURCE ANCHOR "
                 "SCALE [FORMULA ...]\n"
                 "  DIRECTION: forward|backward; PERIOD: day|week|month|quarter|year\n"
                 "stock_cli inspect DB KEY.json\n";
}
int run(const std::vector<std::string> &a) {
    if (a.size() < 4) {
        usage();
        return 2;
    }
    auto store = stock::Store::sqlite(fs::u8path(a[2]));
    const auto &op = a[1];
    if (op == "replay" && a.size() == 4) {
        auto in = input(fs::u8path(a[3]));
        auto events = stock::read_jsonl(in);
        stock::Runtime session(store);
        for (const auto &e : events)
            session.ingest(e);
        std::cout << events.size() << " events processed, commit " << store->version() << '\n';
    } else if (op == "instrument" && a.size() == 4) {
        std::cout << store->put_instrument(stock::decode_instrument(contents(fs::u8path(a[3])))) << '\n';
    } else if (op == "calendar" && a.size() == 4) {
        std::cout << store->put_calendar(stock::decode_calendar(contents(fs::u8path(a[3])))) << '\n';
    } else if (op == "factors" && a.size() == 4) {
        std::cout << stock::import_factors(*store, contents(fs::u8path(a[3]))) << '\n';
    } else if (op == "inspect" && a.size() == 4) {
        stock::write_snapshot_jsonl(std::cout,
                                    store->snapshot(stock::decode_key(contents(fs::u8path(a[3])))));
    } else if (op == "record" && a.size() == 4) {
        stock_example::publish_file(fs::u8path(a[3]), fs::u8path(a[2]),
                     [&](std::ostream &out) { stock::write_jsonl(out, store->journal()); });
    } else if ((op == "export" && a.size() >= 7) || (op == "derive" && a.size() >= 12)) {
        auto key = stock::decode_key(contents(fs::u8path(a[3])));
        auto begin = integer<stock::Time>(a[4]), end = integer<stock::Time>(a[5]);
        if (begin >= end)
            throw std::invalid_argument("empty export range");
        auto path = fs::u8path(a[6]);
        auto ext = path.extension();
        if (ext != ".csv" && ext != ".jsonl")
            throw std::invalid_argument("expected .csv or .jsonl");
        std::vector<stock::IndicatorSpec> specs;
        for (size_t i = (op == "derive" ? 12 : 7); i < a.size(); ++i)
            specs.push_back(formula(a[i]));
        if (key.dataset != stock::Dataset::Bars && key.dataset != stock::Dataset::Minutes)
            throw std::invalid_argument(
                "analysis export requires a bar or minute series; use inspect for other datasets");
        stock::Frame f;
        if (op == "derive") {
            stock::MarketQuery query;
            query.raw = key;
            query.formulas = specs;
            if (a[7] == "forward")
                query.adjustment = stock::PriceAdjustment::Forward;
            else if (a[7] == "backward")
                query.adjustment = stock::PriceAdjustment::Backward;
            else
                throw std::invalid_argument("expected forward or backward");
            const std::map<std::string, stock::CalendarPeriod> periods = {
                {"day", stock::CalendarPeriod::Day},
                {"week", stock::CalendarPeriod::Week},
                {"month", stock::CalendarPeriod::Month},
                {"quarter", stock::CalendarPeriod::Quarter},
                {"year", stock::CalendarPeriod::Year}};
            if (!periods.count(a[8]))
                throw std::invalid_argument("unknown calendar period");
            query.period = periods.at(a[8]);
            query.factor_source = a[9];
            query.anchor = a[10];
            query.output_scale = integer<unsigned>(a[11]);
            f = stock::derive_market_frame(*store, query);
        } else {
            stock::Runtime session(store);
            f = session.frame(key, specs);
        }
        stock_example::publish_file(path, fs::u8path(a[2]), [&](std::ostream &out) {
            if (ext == ".csv")
                stock::write_analysis_csv(out, f, begin, end);
            else
                stock::write_analysis_jsonl(out, f, begin, end);
        });
    } else {
        usage();
        return 2;
    }
    return 0;
}
} // namespace
#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
#else
int main(int argc, char **argv) {
#endif
    try {
        std::vector<std::string> args;
        for (int i = 0; i < argc; ++i)
            args.push_back(fs::path(argv[i]).u8string());
        return run(args);
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
