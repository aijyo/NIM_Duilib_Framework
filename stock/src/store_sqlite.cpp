#include "store_backend.hpp"

#if defined(STOCK_USE_WINSQLITE) || (!__has_include(<sqlite3.h>) && defined(_WIN32))
#include <winsqlite/winsqlite3.h>
#else
#include <sqlite3.h>
#endif

#include <stdexcept>

namespace stock::storage {
namespace {

void check(sqlite3 *db, int code) {
    if (code != SQLITE_OK)
        throw std::runtime_error(std::string("stock store: ") + sqlite3_errmsg(db));
}
void exec(sqlite3 *db, const char *sql) { check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr)); }

class Statement {
    sqlite3 *db_;
    sqlite3_stmt *stmt_ = nullptr;

  public:
    Statement(sqlite3 *db, const char *sql) : db_(db) {
        check(db, sqlite3_prepare_v2(db, sql, -1, &stmt_, nullptr));
    }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement &) = delete;
    void bind(int i, const std::string &value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::length_error("stock store: field exceeds SQLite text limit");
        check(db_,
              sqlite3_bind_text(stmt_, i, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT));
    }
    void bind(int i, std::int64_t value) { check(db_, sqlite3_bind_int64(stmt_, i, value)); }
    bool step() {
        int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW)
            return true;
        if (rc != SQLITE_DONE)
            check(db_, rc);
        return false;
    }
    std::string text(int i) const {
        auto p = sqlite3_column_text(stmt_, i);
        if (!p)
            return {};
        return {reinterpret_cast<const char *>(p), static_cast<std::size_t>(sqlite3_column_bytes(stmt_, i))};
    }
    std::int64_t number(int i) const { return sqlite3_column_int64(stmt_, i); }
};

class Sqlite final : public Backend {
    sqlite3 *db_ = nullptr;
    std::int64_t scalar(const char *sql) const {
        Statement q(db_, sql);
        if (!q.step())
            throw std::runtime_error("stock store: missing database header");
        return q.number(0);
    }

  public:
    explicit Sqlite(const std::filesystem::path &path) {
        const auto name = path.u8string();
        if (name.empty())
            throw std::invalid_argument("stock store: empty path");
        int rc = sqlite3_open_v2(name.c_str(), &db_,
                                 SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
        try {
            check(db_, rc);
            check(db_, sqlite3_busy_timeout(db_, 5000));
            exec(db_, "BEGIN IMMEDIATE");
            const auto format = scalar("PRAGMA user_version");
            const auto application = scalar("PRAGMA application_id");
            if (!format && !application &&
                !scalar("SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'")) {
                exec(db_, "CREATE TABLE stock_header(version INTEGER NOT NULL, floor INTEGER NOT NULL);"
                          "INSERT INTO stock_header VALUES(0,0);"
                          "CREATE TABLE stock_rows(series TEXT NOT NULL,kind TEXT NOT NULL,id TEXT NOT NULL,"
                          "rev INTEGER NOT NULL,t INTEGER NOT NULL,payload TEXT NOT NULL,"
                          "PRIMARY KEY(series,kind,id,rev)) WITHOUT ROWID;"
                          "CREATE INDEX stock_by_time ON stock_rows(series,kind,t,id,rev);"
                          "CREATE TABLE stock_events(rev INTEGER NOT NULL,ordinal INTEGER NOT NULL,event "
                          "TEXT NOT NULL,"
                          "PRIMARY KEY(rev,ordinal)) WITHOUT ROWID;"
                          "PRAGMA application_id=1398033201; PRAGMA user_version=1");
            } else if ((format != 1 && format != 2) || application != 1398033201) {
                throw std::runtime_error("stock store: unsupported database format or application");
            }
            // Format 2 adds the retention index; existing versions and their materialized
            // rows remain readable. DDL and user_version advance in the same transaction.
            if (format < 2)
                exec(db_, "CREATE INDEX stock_by_revision ON stock_rows(rev); PRAGMA user_version=2");
            exec(db_, "COMMIT");
            {
                Statement wal(db_, "PRAGMA journal_mode=WAL");
                if (!wal.step() || wal.text(0) != "wal")
                    throw std::runtime_error("stock store: WAL unavailable");
            }
            exec(db_, "PRAGMA synchronous=FULL");
        } catch (...) {
            if (db_) {
                sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
                sqlite3_close(db_);
            }
            throw;
        }
    }
    ~Sqlite() override { sqlite3_close(db_); }
    Version latest() const override { return scalar("SELECT version FROM stock_header"); }
    Version floor() const override { return scalar("SELECT floor FROM stock_header"); }
    void begin() override { exec(db_, "BEGIN IMMEDIATE"); }
    void begin_read() override { exec(db_, "BEGIN"); }
    void finish(Version v) override {
        Statement set(db_, "UPDATE stock_header SET version=?1");
        set.bind(1, v);
        set.step();
        exec(db_, "COMMIT");
    }
    void reject() noexcept override { sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr); }
    std::optional<std::string> get(const std::string &s, const std::string &k, const std::string &id,
                                   Version v) const override {
        Statement q(db_, "SELECT payload FROM stock_rows WHERE series=?1 AND kind=?2 AND id=?3 AND rev<=?4 "
                         "ORDER BY rev DESC LIMIT 1");
        q.bind(1, s);
        q.bind(2, k);
        q.bind(3, id);
        q.bind(4, v);
        if (q.step())
            return q.text(0);
        return {};
    }
    std::vector<Row> list(const std::string &s, const std::string &k, Version v, Limit begin,
                          Limit end) const override {
        std::string sql =
            "SELECT r.id,r.t,r.payload FROM stock_rows r WHERE series=?1 AND kind=?2 AND rev<=?3 ";
        if (begin)
            sql += "AND r.t>=?4 ";
        if (end)
            sql += "AND r.t<?5 ";
        sql += "AND NOT EXISTS (SELECT 1 FROM stock_rows newer WHERE newer.series=r.series AND "
               "newer.kind=r.kind "
               "AND newer.id=r.id AND newer.rev>r.rev AND newer.rev<=?3) ORDER BY r.t,r.id";
        Statement q(db_, sql.c_str());
        q.bind(1, s);
        q.bind(2, k);
        q.bind(3, v);
        if (begin)
            q.bind(4, *begin);
        if (end)
            q.bind(5, *end);
        std::vector<Row> result;
        while (q.step())
            result.push_back({q.text(0), q.number(1), q.text(2)});
        return result;
    }
    void set(const std::string &s, const std::string &k, const Row &row, Version v) override {
        Statement q(
            db_, "INSERT OR REPLACE INTO stock_rows(series,kind,id,rev,t,payload) VALUES(?1,?2,?3,?4,?5,?6)");
        q.bind(1, s);
        q.bind(2, k);
        q.bind(3, row.id);
        q.bind(4, v);
        q.bind(5, row.time);
        q.bind(6, row.payload);
        q.step();
    }
    void append(Version v, std::size_t ordinal, const std::string &event) override {
        Statement q(db_, "INSERT INTO stock_events VALUES(?1,?2,?3)");
        q.bind(1, v);
        q.bind(2, static_cast<std::int64_t>(ordinal));
        q.bind(3, event);
        q.step();
    }
    std::vector<std::string> log(Version after, Version through) const override {
        Statement q(db_, "SELECT event FROM stock_events WHERE rev>?1 AND rev<=?2 ORDER BY rev,ordinal");
        q.bind(1, after);
        q.bind(2, through);
        std::vector<std::string> result;
        while (q.step())
            result.push_back(q.text(0));
        return result;
    }
    void prune(Version f) override {
        Statement rows(db_,
                       "DELETE FROM stock_rows WHERE rev<?1 AND EXISTS(SELECT 1 FROM stock_rows b "
                       "WHERE b.series=stock_rows.series AND b.kind=stock_rows.kind AND b.id=stock_rows.id "
                       "AND b.rev>stock_rows.rev AND b.rev<=?1)");
        rows.bind(1, f);
        rows.step();
        Statement log(db_, "DELETE FROM stock_events WHERE rev<=?1");
        log.bind(1, f);
        log.step();
        Statement header(db_, "UPDATE stock_header SET floor=?1");
        header.bind(1, f);
        header.step();
    }
};
} // namespace
} // namespace stock::storage

namespace stock {
std::shared_ptr<Store> Store::sqlite(const std::filesystem::path &path) {
    return storage::make_store(std::make_unique<storage::Sqlite>(path));
}
} // namespace stock
