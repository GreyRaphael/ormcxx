#pragma once

#include <sqlite3.h>

#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ormcxx/db.hpp"
#include "ormcxx/dialect.hpp"
#include "ormcxx/error.hpp"
#include "ormcxx/expected.hpp"
#include "ormcxx/types.hpp"

namespace ormcxx {

namespace detail {

class sqlite_row_reader {
 public:
  explicit sqlite_row_reader(sqlite3_stmt* stmt) noexcept
      : stmt_(stmt), col_count_(static_cast<std::size_t>(sqlite3_column_count(stmt))) {}

  [[nodiscard]] std::size_t column_count() const noexcept { return col_count_; }

  [[nodiscard]] bool is_null(std::size_t col) const noexcept {
    if (col >= col_count_) {
      return true;
    }
    return sqlite3_column_type(stmt_, static_cast<int>(col)) == SQLITE_NULL;
  }

  [[nodiscard]] expected<bool, error> get_bool(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const int c = static_cast<int>(col);
    const int type = sqlite3_column_type(stmt_, c);
    if (type == SQLITE_INTEGER) {
      return sqlite3_column_int64(stmt_, c) != 0;
    }
    if (type == SQLITE_FLOAT) {
      return sqlite3_column_double(stmt_, c) != 0.0;
    }
    if (type == SQLITE_TEXT) {
      auto sv = column_text_view(c);
      if (sv == "1" || sv == "true" || sv == "TRUE" || sv == "t") {
        return true;
      }
      if (sv == "0" || sv == "false" || sv == "FALSE" || sv == "f") {
        return false;
      }
      return make_error(errc::type_conversion_failed,
                        "cannot convert SQLite text to bool");
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert SQLite column to bool");
  }

  [[nodiscard]] expected<std::int64_t, error> get_i64(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const int c = static_cast<int>(col);
    const int type = sqlite3_column_type(stmt_, c);
    if (type == SQLITE_INTEGER) {
      return static_cast<std::int64_t>(sqlite3_column_int64(stmt_, c));
    }
    if (type == SQLITE_TEXT) {
      return parse_strict_number<std::int64_t>(column_text_view(c),
                                               "cannot convert SQLite text to int64");
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert SQLite column to int64");
  }

  [[nodiscard]] expected<std::uint64_t, error> get_u64(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const int c = static_cast<int>(col);
    const int type = sqlite3_column_type(stmt_, c);
    if (type == SQLITE_INTEGER) {
      const auto val = sqlite3_column_int64(stmt_, c);
      if (val < 0) {
        return make_error(errc::type_conversion_failed,
                          "negative SQLite integer cannot convert to uint64");
      }
      return static_cast<std::uint64_t>(val);
    }
    if (type == SQLITE_TEXT) {
      return parse_strict_number<std::uint64_t>(
          column_text_view(c), "cannot convert SQLite text to uint64");
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert SQLite column to uint64");
  }

  [[nodiscard]] expected<double, error> get_double(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const int c = static_cast<int>(col);
    const int type = sqlite3_column_type(stmt_, c);
    if (type == SQLITE_FLOAT || type == SQLITE_INTEGER) {
      return sqlite3_column_double(stmt_, c);
    }
    if (type == SQLITE_TEXT) {
      return parse_strict_number<double>(column_text_view(c),
                                         "cannot convert SQLite text to double");
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert SQLite column to double");
  }

  [[nodiscard]] expected<std::string, error> get_string(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const int c = static_cast<int>(col);
    const char* ptr =
        reinterpret_cast<const char*>(sqlite3_column_text(stmt_, c));
    const int bytes = sqlite3_column_bytes(stmt_, c);
    if (!ptr || bytes <= 0) {
      return std::string{};
    }
    return std::string(ptr, static_cast<std::size_t>(bytes));
  }

  [[nodiscard]] expected<blob, error> get_blob(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const int c = static_cast<int>(col);
    const int type = sqlite3_column_type(stmt_, c);
    if (type != SQLITE_BLOB && type != SQLITE_TEXT) {
      return make_error(errc::type_conversion_failed,
                        "cannot convert non-blob SQLite column to blob");
    }
    const auto* ptr =
        static_cast<const std::byte*>(sqlite3_column_blob(stmt_, c));
    const int bytes = sqlite3_column_bytes(stmt_, c);
    if (!ptr || bytes <= 0) {
      return blob{};
    }
    return blob(ptr, ptr + static_cast<std::size_t>(bytes));
  }

 private:
  [[nodiscard]] std::string_view column_text_view(int col) const noexcept {
    const char* ptr =
        reinterpret_cast<const char*>(sqlite3_column_text(stmt_, col));
    const int bytes = sqlite3_column_bytes(stmt_, col);
    if (!ptr || bytes <= 0) {
      return {};
    }
    return std::string_view(ptr, static_cast<std::size_t>(bytes));
  }

  template <typename Num>
  [[nodiscard]] static expected<Num, error> parse_strict_number(
      std::string_view sv, const char* msg) {
    Num val{};
    const char* begin = sv.data();
    const char* end = sv.data() + sv.size();
    auto [ptr, ec] = std::from_chars(begin, end, val);
    if (ec != std::errc{} || ptr != end) {
      return make_error(errc::type_conversion_failed, msg);
    }
    return val;
  }

  sqlite3_stmt* stmt_{nullptr};
  std::size_t col_count_{0};
};

}  // namespace detail

struct sqlite_options {
  std::string path{":memory:"};
  bool read_only{false};
  bool create_if_missing{true};
  int busy_timeout_ms{5000};
  bool foreign_keys{true};
  bool wal_mode{false};
  std::string synchronous{};
};

class sqlite {
 public:
  static constexpr dialect_kind dialect_v = dialect_kind::sqlite;

  using options = sqlite_options;

  class prepared_statement {
   public:
    prepared_statement(const prepared_statement&) = delete;
    prepared_statement& operator=(const prepared_statement&) = delete;

    prepared_statement(prepared_statement&& other) noexcept
        : db_(std::exchange(other.db_, nullptr)),
          stmt_(std::exchange(other.stmt_, nullptr)),
          alive_(std::move(other.alive_)),
          sql_(std::move(other.sql_)) {}

    prepared_statement& operator=(prepared_statement&& other) noexcept {
      if (this != &other) {
        finalize();
        db_ = std::exchange(other.db_, nullptr);
        stmt_ = std::exchange(other.stmt_, nullptr);
        alive_ = std::move(other.alive_);
        sql_ = std::move(other.sql_);
      }
      return *this;
    }

    ~prepared_statement() { finalize(); }

    [[nodiscard]] result<std::uint64_t> execute(
        std::span<const sql_value> params) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "sqlite prepared statement is no longer active");
      }
      stmt_reset_guard reset{stmt_};
      return sqlite::exec_stmt_once(db_, stmt_, params, sql_);
    }

    template <typename RowCallback>
    [[nodiscard]] result<void> query_rows(std::span<const sql_value> params,
                                          RowCallback&& on_row) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "sqlite prepared statement is no longer active");
      }
      stmt_reset_guard reset{stmt_};
      return sqlite::query_stmt_rows(db_, stmt_, params, sql_,
                                     std::forward<RowCallback>(on_row));
    }

   private:
    friend class sqlite;

    struct stmt_reset_guard {
      sqlite3_stmt* stmt{nullptr};
      ~stmt_reset_guard() {
        if (stmt) {
          sqlite3_reset(stmt);
          sqlite3_clear_bindings(stmt);
        }
      }
    };

    prepared_statement(sqlite3* db, sqlite3_stmt* stmt,
                       std::shared_ptr<bool> alive, std::string sql) noexcept
        : db_(db),
          stmt_(stmt),
          alive_(std::move(alive)),
          sql_(std::move(sql)) {}

    [[nodiscard]] bool is_usable() const noexcept {
      return stmt_ != nullptr && db_ != nullptr && alive_ && *alive_;
    }

    void finalize() noexcept {
      if (stmt_) {
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
      }
      db_ = nullptr;
      alive_.reset();
    }

    sqlite3* db_{nullptr};
    sqlite3_stmt* stmt_{nullptr};
    std::shared_ptr<bool> alive_{};
    std::string sql_{};
  };

  template <typename Self = sqlite>
  [[nodiscard]] static result<db<Self>> open(const options& opts = {}) {
    return db<Self>::open(opts);
  }

  template <typename Path, typename Self = sqlite>
    requires std::convertible_to<Path, std::string_view>
  [[nodiscard]] static result<db<Self>> open(const Path& path) {
    options opts;
    opts.path = std::string(path);
    return db<Self>::open(opts);
  }

  sqlite() = default;

  ~sqlite() { close(); }

  sqlite(const sqlite&) = delete;
  sqlite& operator=(const sqlite&) = delete;

  sqlite(sqlite&& other) noexcept
      : db_(std::exchange(other.db_, nullptr)),
        alive_(std::move(other.alive_)) {}

  sqlite& operator=(sqlite&& other) noexcept {
    if (this != &other) {
      close();
      db_ = std::exchange(other.db_, nullptr);
      alive_ = std::move(other.alive_);
    }
    return *this;
  }

  [[nodiscard]] result<void> open_backend(const options& opts) {
    if (opts.path.empty()) {
      return make_error(errc::invalid_argument,
                        "sqlite database path cannot be empty");
    }
    if (!opts.synchronous.empty() && opts.synchronous != "OFF" &&
        opts.synchronous != "NORMAL" && opts.synchronous != "FULL" &&
        opts.synchronous != "EXTRA") {
      return make_error(errc::invalid_argument,
                        "invalid sqlite synchronous mode (expected OFF, "
                        "NORMAL, FULL, or EXTRA)");
    }
    close();

    int flags = SQLITE_OPEN_URI;
    if (opts.read_only) {
      flags |= SQLITE_OPEN_READONLY;
    }
    else {
      flags |= SQLITE_OPEN_READWRITE;
      if (opts.create_if_missing) {
        flags |= SQLITE_OPEN_CREATE;
      }
    }

    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(opts.path.c_str(), &raw, flags, nullptr);
    if (rc != SQLITE_OK) {
      std::string msg = raw ? sqlite3_errmsg(raw) : sqlite3_errstr(rc);
      if (raw) {
        sqlite3_close_v2(raw);
      }
      return make_error(errc::connection_failed, std::move(msg), rc, {}, {},
                        dialect_kind::sqlite);
    }

    db_ = raw;
    alive_ = std::make_shared<bool>(true);
    (void)sqlite3_extended_result_codes(db_, 1);
    if (opts.busy_timeout_ms > 0) {
      (void)sqlite3_busy_timeout(db_, opts.busy_timeout_ms);
    }
    if (opts.foreign_keys) {
      if (auto r = exec_simple("PRAGMA foreign_keys = ON",
                               errc::connection_failed);
          !r) {
        close();
        return r;
      }
    }
    if (opts.wal_mode && !opts.read_only) {
      if (auto r = exec_simple("PRAGMA journal_mode = WAL",
                               errc::connection_failed);
          !r) {
        close();
        return r;
      }
    }
    if (!opts.synchronous.empty() && !opts.read_only) {
      const std::string pragma =
          "PRAGMA synchronous = " + opts.synchronous;
      if (auto r = exec_simple(pragma.c_str(), errc::connection_failed); !r) {
        close();
        return r;
      }
    }
    return {};
  }

  void close() noexcept {
    if (alive_) {
      *alive_ = false;
      alive_.reset();
    }
    if (db_) {
      sqlite3_close_v2(db_);
      db_ = nullptr;
    }
  }

  void reset_prepared_epoch() {
    if (alive_) {
      *alive_ = false;
      alive_ = std::make_shared<bool>(true);
    }
  }

  [[nodiscard]] bool is_open() const noexcept { return db_ != nullptr; }

  [[nodiscard]] bool in_transaction() const noexcept {
    return db_ != nullptr && sqlite3_get_autocommit(db_) == 0;
  }

  [[nodiscard]] result<void> ping() {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    sqlite3_stmt* stmt = nullptr;
    const int rc = sqlite3_prepare_v2(db_, "SELECT 1", 8, &stmt, nullptr);
    stmt_guard guard{stmt};
    if (rc != SQLITE_OK) {
      return make_sqlite_error(db_, errc::backend_error, rc, "SELECT 1");
    }
    const int step_rc = sqlite3_step(stmt);
    if (step_rc != SQLITE_ROW && step_rc != SQLITE_DONE) {
      return make_sqlite_error(db_, errc::backend_error, step_rc, "SELECT 1");
    }
    return {};
  }

  [[nodiscard]] result<void> begin() { return exec_simple("BEGIN"); }
  [[nodiscard]] result<void> commit() { return exec_simple("COMMIT"); }
  [[nodiscard]] result<void> rollback() { return exec_simple("ROLLBACK"); }

  [[nodiscard]] result<prepared_statement> prepare(std::string_view sql) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    auto stmt_res = prepare_stmt(db_, sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    return prepared_statement(db_, *stmt_res, alive_, std::string(sql));
  }

  [[nodiscard]] result<std::uint64_t> execute(
      std::string_view sql, std::span<const sql_value> params) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    if (params.empty()) {
      return execute_unparameterized(sql);
    }
    auto stmt_res = prepare_stmt(db_, sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};
    return exec_stmt_once(db_, *stmt_res, params, sql);
  }

  [[nodiscard]] result<std::int64_t> execute_insert_id(
      std::string_view sql, std::span<const sql_value> params) {
    auto res = execute(sql, params);
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    if (*res == 0) {
      return std::int64_t{0};
    }
    return static_cast<std::int64_t>(sqlite3_last_insert_rowid(db_));
  }

  [[nodiscard]] result<std::uint64_t> execute_batch(
      std::string_view sql,
      std::span<const std::vector<sql_value>> batch_params) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    if (batch_params.empty()) {
      return std::uint64_t{0};
    }

    auto stmt_res = prepare_stmt(db_, sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};

    const bool started_tx = (sqlite3_get_autocommit(db_) != 0);
    if (started_tx) {
      auto br = begin();
      if (!br) {
        return unexpected<error>(std::move(br).error());
      }
    }

    std::uint64_t total_changes = 0;
    for (const auto& row_params : batch_params) {
      auto exec_res = exec_stmt_once(db_, *stmt_res, row_params, sql);
      if (!exec_res) {
        if (started_tx) {
          (void)rollback();
        }
        return exec_res;
      }
      total_changes += *exec_res;
      sqlite3_reset(*stmt_res);
      sqlite3_clear_bindings(*stmt_res);
    }

    if (started_tx) {
      auto cr = commit();
      if (!cr) {
        (void)rollback();
        return unexpected<error>(std::move(cr).error());
      }
    }
    return total_changes;
  }

  template <typename RowCallback>
  [[nodiscard]] result<void> query_rows(std::string_view sql,
                                        std::span<const sql_value> params,
                                        RowCallback&& on_row) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    auto stmt_res = prepare_stmt(db_, sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};
    return query_stmt_rows(db_, *stmt_res, params, sql,
                           std::forward<RowCallback>(on_row));
  }

 private:
  struct stmt_guard {
    sqlite3_stmt* stmt{nullptr};
    ~stmt_guard() {
      if (stmt) {
        sqlite3_finalize(stmt);
      }
    }
  };

  [[nodiscard]] static unexpected<error> make_sqlite_error(
      sqlite3* db, errc code, int rc, std::string_view sql) {
    const char* msg = db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
    return make_error(code, msg ? std::string(msg) : std::string{}, rc,
                      std::string(sql), {}, dialect_kind::sqlite);
  }

  [[nodiscard]] result<void> exec_simple(
      const char* sql, errc err_code = errc::transaction_failed) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open",
                        0, {}, {}, dialect_kind::sqlite);
    }
    char* errmsg = nullptr;
    const int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
      std::string msg = errmsg ? errmsg : sqlite3_errstr(rc);
      if (errmsg) {
        sqlite3_free(errmsg);
      }
      return make_error(err_code, std::move(msg), rc, sql, {},
                        dialect_kind::sqlite);
    }
    return {};
  }

  [[nodiscard]] static std::int64_t total_changes_count(sqlite3* db) noexcept {
#if defined(SQLITE_VERSION_NUMBER) && SQLITE_VERSION_NUMBER >= 3037000
    return static_cast<std::int64_t>(sqlite3_total_changes64(db));
#else
    return static_cast<std::int64_t>(sqlite3_total_changes(db));
#endif
  }

  [[nodiscard]] static result<sqlite3_stmt*> prepare_stmt(sqlite3* db,
                                                          std::string_view sql) {
    if (sql.size() >
        static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
      return make_error(errc::invalid_sql, "SQL length exceeds int max");
    }
    sqlite3_stmt* stmt = nullptr;
    const int rc = sqlite3_prepare_v2(
        db, sql.data(), static_cast<int>(sql.size()), &stmt, nullptr);
    if (rc != SQLITE_OK) {
      return make_sqlite_error(db, errc::prepare_failed, rc, sql);
    }
    if (!stmt) {
      return make_error(errc::invalid_sql, "empty SQL statement", 0,
                        std::string(sql));
    }
    return stmt;
  }

  [[nodiscard]] static result<std::uint64_t> exec_stmt_once(
      sqlite3* db, sqlite3_stmt* stmt, std::span<const sql_value> params,
      std::string_view sql) {
    auto bind_res = bind_params(db, stmt, params, sql);
    if (!bind_res) {
      return unexpected<error>(std::move(bind_res).error());
    }
    const std::int64_t before = total_changes_count(db);
    int rc = SQLITE_OK;
    do {
      rc = sqlite3_step(stmt);
    } while (rc == SQLITE_ROW);
    if (rc != SQLITE_DONE) {
      return make_sqlite_error(db, errc::execute_failed, rc, sql);
    }
    const std::int64_t after = total_changes_count(db);
    return static_cast<std::uint64_t>(after >= before ? after - before : 0);
  }

  template <typename RowCallback>
  [[nodiscard]] static result<void> query_stmt_rows(
      sqlite3* db, sqlite3_stmt* stmt, std::span<const sql_value> params,
      std::string_view sql, RowCallback&& on_row) {
    auto bind_res = bind_params(db, stmt, params, sql);
    if (!bind_res) {
      return bind_res;
    }

    detail::sqlite_row_reader reader(stmt);
    while (true) {
      const int rc = sqlite3_step(stmt);
      if (rc == SQLITE_ROW) {
        auto rr = on_row(reader);
        if (!rr) {
          return unexpected<error>(std::move(rr).error());
        }
        if constexpr (std::same_as<decltype(rr), result<bool>>) {
          if (!*rr) {
            break;
          }
        }
      }
      else if (rc == SQLITE_DONE) {
        break;
      }
      else {
        return make_sqlite_error(db, errc::fetch_failed, rc, sql);
      }
    }
    return {};
  }

  [[nodiscard]] result<std::uint64_t> execute_unparameterized(
      std::string_view sql) {
    const char* cursor = sql.data();
    const char* end = sql.data() + sql.size();
    std::uint64_t total_changes = 0;

    while (cursor < end) {
      const std::size_t rem = static_cast<std::size_t>(end - cursor);
      if (rem > static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
        return make_error(errc::invalid_sql, "SQL length exceeds int max");
      }
      sqlite3_stmt* stmt = nullptr;
      const char* tail = nullptr;
      const int rc = sqlite3_prepare_v2(db_, cursor, static_cast<int>(rem),
                                        &stmt, &tail);
      stmt_guard guard{stmt};
      if (rc != SQLITE_OK) {
        return make_sqlite_error(db_, errc::prepare_failed, rc, sql);
      }
      if (!stmt) {
        if (!tail || tail == cursor) {
          break;
        }
        cursor = tail;
        continue;
      }
      if (sqlite3_bind_parameter_count(stmt) != 0) {
        return make_error(errc::bind_failed,
                          "SQL contains unbound parameter placeholders", 0,
                          std::string(sql));
      }
      const std::int64_t before = total_changes_count(db_);
      int step_rc = SQLITE_OK;
      do {
        step_rc = sqlite3_step(stmt);
      } while (step_rc == SQLITE_ROW);
      if (step_rc != SQLITE_DONE) {
        return make_sqlite_error(db_, errc::execute_failed, step_rc, sql);
      }
      const std::int64_t after = total_changes_count(db_);
      total_changes +=
          static_cast<std::uint64_t>(after >= before ? after - before : 0);
      cursor = tail ? tail : end;
    }
    return total_changes;
  }

  [[nodiscard]] static result<void> bind_params(
      sqlite3* db, sqlite3_stmt* stmt, std::span<const sql_value> params,
      std::string_view sql) {
    const int expected_count = sqlite3_bind_parameter_count(stmt);
    if (expected_count < 0 ||
        static_cast<std::size_t>(expected_count) != params.size()) {
      return make_error(errc::bind_failed,
                        "parameter count does not match SQL placeholders", 0,
                        std::string(sql));
    }

    for (std::size_t i = 0; i < params.size(); ++i) {
      const int idx = static_cast<int>(i + 1);
      int rc = SQLITE_OK;
      std::string extra_msg;

      std::visit(
          [&](const auto& val) {
            using V = std::remove_cvref_t<decltype(val)>;
            if constexpr (std::same_as<V, std::monostate>) {
              rc = sqlite3_bind_null(stmt, idx);
            }
            else if constexpr (std::same_as<V, bool>) {
              rc = sqlite3_bind_int(stmt, idx, val ? 1 : 0);
            }
            else if constexpr (std::same_as<V, std::int64_t>) {
              rc = sqlite3_bind_int64(stmt, idx,
                                      static_cast<sqlite3_int64>(val));
            }
            else if constexpr (std::same_as<V, std::uint64_t>) {
              if (val > static_cast<std::uint64_t>(
                            (std::numeric_limits<sqlite3_int64>::max)())) {
                rc = SQLITE_RANGE;
                extra_msg =
                    "uint64_t value exceeds SQLite signed 64-bit integer range";
              }
              else {
                rc = sqlite3_bind_int64(stmt, idx,
                                        static_cast<sqlite3_int64>(val));
              }
            }
            else if constexpr (std::same_as<V, double>) {
              rc = sqlite3_bind_double(stmt, idx, val);
            }
            else if constexpr (std::same_as<V, std::string>) {
              rc = sqlite3_bind_text64(stmt, idx,
                                       val.empty() ? "" : val.data(),
                                       static_cast<sqlite3_uint64>(val.size()),
                                       SQLITE_TRANSIENT, SQLITE_UTF8);
            }
            else if constexpr (std::same_as<V, blob>) {
              rc = sqlite3_bind_blob64(
                  stmt, idx,
                  val.empty() ? static_cast<const void*>("")
                              : static_cast<const void*>(val.data()),
                  static_cast<sqlite3_uint64>(val.size()), SQLITE_TRANSIENT);
            }
          },
          params[i]);

      if (rc != SQLITE_OK) {
        if (!extra_msg.empty()) {
          return make_error(errc::bind_failed, std::move(extra_msg), rc,
                            std::string(sql), {}, dialect_kind::sqlite);
        }
        return make_sqlite_error(db, errc::bind_failed, rc, sql);
      }
    }
    return {};
  }

  sqlite3* db_{nullptr};
  std::shared_ptr<bool> alive_{};
};

}  // namespace ormcxx
