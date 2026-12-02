#pragma once
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#endif
namespace stock_example {
namespace fs = std::filesystem;
template <class Write> void publish_file(const fs::path &path, const fs::path &database, Write write) {
    for (const char *suffix : {"", "-wal", "-shm", "-journal"}) {
        if (database.empty())
            break;
        auto protected_path = database;
        protected_path += suffix;
        std::error_code ec;
        if (fs::equivalent(path, protected_path, ec) ||
            fs::weakly_canonical(path) == fs::weakly_canonical(protected_path))
            throw std::invalid_argument("output overlaps the active database");
    }
    auto temporary = path;
    temporary += ".stock-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                 "-" + std::to_string(std::random_device{}()) + ".tmp";
    try {
        std::ofstream out(temporary, std::ios::binary);
        if (!out)
            throw std::runtime_error("cannot open temporary output");
        write(out);
        out.close();
        if (!out)
            throw std::runtime_error("output write failed");
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                    "publish output");
#else
        fs::rename(temporary, path);
#endif
    } catch (...) {
        std::error_code ec;
        fs::remove(temporary, ec);
        throw;
    }
}
} // namespace stock_example
