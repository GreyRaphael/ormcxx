#pragma once

#include <sqlite3.h>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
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

class sqlite {
 public:
  static constexpr dialect_kind dialect_v = dialect_kind::sqlite;

  sqlite() = default;

  ~sqlite() { close(); }

  sqlite(const sqlite&) = delete;
  sqlite& operator=(const sqlite&) = delete;

  sqlite(sqlite&& other) noexcept
      : db_(std::exchange(other.db_, nullptr)) {}

  sqlite& operator=(sqlite&& other) noexcept {
    if (this != &other) {
      close();
      db_ = std::exchange(other.db_, nullptr);
    }
    return *this;
  }

  [[nodiscard]] expected<void, error> open(const connect_options& opts) {
    if (opts.database.empty()) {
      return make_error(errc::invalid_argument,
                        "sqlite database path cannot be empty");
    }
    close();

    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(
        opts.database.c_str(), &raw,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_URI, nullptr);
    if (rc != SQLITE_OK) {
      std::string msg =
          raw ? sqlite3_errmsg(raw) : sqlite3_errstr(rc);
      if (raw) {
        sqlite3_close_v2(raw);
      }
      return make_error(errc::connection_failed, std::move(msg), rc);
    }

    db_ = raw;
    if (opts.timeout_seconds > 0) {
      const int ms = opts.timeout_seconds * 1000;
      (void)sqlite3_busy_timeout(db_, ms);
    }
    return {};
  }

  void close() noexcept {
    if (db_) {
      sqlite3_close_v2(db_);
      db_ = nullptr;
    }
  }

  [[nodiscard]] bool is_open() const noexcept { return db_ != nullptr; }

  [[nodiscard]] expected<void, error> ping() {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    sqlite3_stmt* stmt = nullptr;
    const int rc = sqlite3_prepare_v2(db_, "SELECT 1", 8, &stmt, nullptr);
    stmt_guard guard{stmt};
    if (rc != SQLITE_OK) {
      return make_sqlite_error(errc::backend_error, rc, "SELECT 1");
    }
    const int step_rc = sqlite3_step(stmt);
    if (step_rc != SQLITE_ROW && step_rc != SQLITE_DONE) {
      return make_sqlite_error(errc::backend_error, step_rc, "SELECT 1");
    }
    return {};
  }

  [[nodiscard]] expected<void, error> begin() { return exec_simple("BEGIN"); }
  [[nodiscard]] expected<void, error> commit() { return exec_simple("COMMIT"); }
  [[nodiscard]] expected<void, error> rollback() {
    return exec_simple("ROLLBACK");
  }

  [[nodiscard]] expected<std::uint64_t, error> execute(
      std::string_view sql, std::span<const sql_value> params) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    if (params.empty()) {
      return execute_unparameterized(sql);
    }
    auto stmt_res = prepare_stmt(sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};
    auto bind_res = bind_params(*stmt_res, params, sql);
    if (!bind_res) {
      return unexpected<error>(std::move(bind_res).error());
    }
    const int rc = sqlite3_step(*stmt_res);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
      return make_sqlite_error(errc::execute_failed, rc, sql);
    }
    return static_cast<std::uint64_t>(sqlite3_changes(db_));
  }

  [[nodiscard]] expected<std::int64_t, error> execute_insert_id(
      std::string_view sql, std::span<const sql_value> params) {
    auto res = execute(sql, params);
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return static_cast<std::int64_t>(sqlite3_last_insert_rowid(db_));
  }

  [[nodiscard]] expected<std::uint64_t, error> execute_batch(
      std::string_view sql,
      std::span<const std::vector<sql_value>> batch_params) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    if (batch_params.empty()) {
      return std::uint64_t{0};
    }

    auto stmt_res = prepare_stmt(sql);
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
      auto bind_res = bind_params(*stmt_res, row_params, sql);
      if (!bind_res) {
        if (started_tx) {
          (void)rollback();
        }
        return unexpected<error>(std::move(bind_res).error());
      }
      const int rc = sqlite3_step(*stmt_res);
      if (rc != SQLITE_DONE) {
        auto err = make_sqlite_error(errc::execute_failed, rc, sql);
        if (started_tx) {
          (void)rollback();
        }
        return unexpected<error>(std::move(err));
      }
      total_changes += static_cast<std::uint64_t>(sqlite3_changes(db_));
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
  [[nodiscard]] expected<void, error> query_rows(
      std::string_view sql, std::span<const sql_value> params,
      RowCallback&& on_row) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    auto stmt_res = prepare_stmt(sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};

    auto bind_res = bind_params(*stmt_res, params, sql);
    if (!bind_res) {
      return bind_res;
    }

    detail::sqlite_row_reader reader(*stmt_res);
    while (true) {
      const int rc = sqlite3_step(*stmt_res);
      if (rc == SQLITE_ROW) {
        auto rr = on_row(reader);
        if (!rr) {
          return unexpected<error>(std::move(rr).error());
        }
        if constexpr (std::same_as<decltype(rr), expected<bool, error>>) {
          if (!*rr) {
            break;
          }
        }
      }
      else if (rc == SQLITE_DONE) {
        break;
      }
      else {
        return make_sqlite_error(errc::fetch_failed, rc, sql);
      }
    }
    return {};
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

  [[nodiscard]] unexpected<error> make_sqlite_error(errc code, int rc,
                                                    std::string_view sql) const {
    const char* msg = db_ ? sqlite3_errmsg(db_) : sqlite3_errstr(rc);
    return make_error(code, msg ? std::string(msg) : std::string{}, rc,
                      std::string(sql));
  }

  [[nodiscard]] expected<void, error> exec_simple(const char* sql) {
    if (!db_) {
      return make_error(errc::not_connected, "sqlite connection is not open");
    }
    char* errmsg = nullptr;
    const int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
      std::string msg = errmsg ? errmsg : sqlite3_errstr(rc);
      if (errmsg) {
        sqlite3_free(errmsg);
      }
      return make_error(errc::transaction_failed, std::move(msg), rc, sql);
    }
    return {};
  }

  [[nodiscard]] expected<sqlite3_stmt*, error> prepare_stmt(
      std::string_view sql) const {
    if (sql.size() >
        static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
      return make_error(errc::invalid_sql, "SQL length exceeds int max");
    }
    sqlite3_stmt* stmt = nullptr;
    const int rc = sqlite3_prepare_v2(
        db_, sql.data(), static_cast<int>(sql.size()), &stmt, nullptr);
    if (rc != SQLITE_OK) {
      return make_sqlite_error(errc::prepare_failed, rc, sql);
    }
    if (!stmt) {
      return make_error(errc::invalid_sql, "empty SQL statement", 0,
                        std::string(sql));
    }
    return stmt;
  }

  [[nodiscard]] expected<std::uint64_t, error> execute_unparameterized(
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
        return make_sqlite_error(errc::prepare_failed, rc, sql);
      }
      if (!stmt) {
        break;
      }
      if (sqlite3_bind_parameter_count(stmt) != 0) {
        return make_error(errc::bind_failed,
                          "SQL contains unbound parameter placeholders", 0,
                          std::string(sql));
      }
      int step_rc = SQLITE_OK;
      do {
        step_rc = sqlite3_step(stmt);
      } while (step_rc == SQLITE_ROW);
      if (step_rc != SQLITE_DONE) {
        return make_sqlite_error(errc::execute_failed, step_rc, sql);
      }
      total_changes += static_cast<std::uint64_t>(sqlite3_changes(db_));
      cursor = tail ? tail : end;
    }
    return total_changes;
  }

  [[nodiscard]] expected<void, error> bind_params(
      sqlite3_stmt* stmt, std::span<const sql_value> params,
      std::string_view sql) const {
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
                            std::string(sql));
        }
        return make_sqlite_error(errc::bind_failed, rc, sql);
      }
    }
    return {};
  }

  sqlite3* db_{nullptr};
};

}  // namespace ormcxx
