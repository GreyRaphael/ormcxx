#pragma once

#if __has_include(<mysql.h>)
#  include <mysql.h>
#elif __has_include(<mysql/mysql.h>)
#  include <mysql/mysql.h>
#else
#  error "MySQL/MariaDB <mysql.h> header not found"
#endif

#include <algorithm>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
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

using mysql_null_t =
    std::remove_pointer_t<decltype(std::declval<MYSQL_BIND>().is_null)>;
using mysql_error_t =
    std::remove_pointer_t<decltype(std::declval<MYSQL_BIND>().error)>;

class mysql_row_reader {
 public:
  enum class col_kind { i64, u64, f64, bytes };

  struct col_slot {
    col_kind kind{col_kind::bytes};
    std::int64_t i64_val{0};
    std::uint64_t u64_val{0};
    double f64_val{0.0};
    std::vector<char> buf{};
    std::vector<char> overflow_buf{};
    bool has_overflow{false};
    unsigned long length{0};
    mysql_null_t is_null_flag{0};
    mysql_error_t error_flag{0};
  };

  explicit mysql_row_reader(std::vector<col_slot>& slots) noexcept
      : slots_(slots) {}

  [[nodiscard]] std::size_t column_count() const noexcept {
    return slots_.size();
  }

  [[nodiscard]] bool is_null(std::size_t col) const noexcept {
    if (col >= slots_.size()) {
      return true;
    }
    return slots_[col].is_null_flag != 0;
  }

  [[nodiscard]] expected<bool, error> get_bool(std::size_t col) const {
    if (col >= slots_.size()) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& s = slots_[col];
    switch (s.kind) {
      case col_kind::i64:
        return s.i64_val != 0;
      case col_kind::u64:
        return s.u64_val != 0;
      case col_kind::f64:
        return s.f64_val != 0.0;
      case col_kind::bytes: {
        const auto sv = slot_view(s);
        if (sv == "1" || sv == "true" || sv == "TRUE" || sv == "t" ||
            (sv.size() == 1 && sv[0] == '\x01')) {
          return true;
        }
        if (sv == "0" || sv == "false" || sv == "FALSE" || sv == "f" ||
            (sv.size() == 1 && sv[0] == '\x00')) {
          return false;
        }
        return make_error(errc::type_conversion_failed,
                          "cannot convert MySQL column to bool");
      }
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert MySQL column to bool");
  }

  [[nodiscard]] expected<std::int64_t, error> get_i64(std::size_t col) const {
    if (col >= slots_.size()) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& s = slots_[col];
    switch (s.kind) {
      case col_kind::i64:
        return s.i64_val;
      case col_kind::u64:
        if (!std::in_range<std::int64_t>(s.u64_val)) {
          return make_error(errc::type_conversion_failed,
                            "unsigned MySQL value exceeds int64");
        }
        return static_cast<std::int64_t>(s.u64_val);
      case col_kind::f64:
        return make_error(errc::type_conversion_failed,
                          "cannot convert floating MySQL column to int64");
      case col_kind::bytes:
        return parse_strict_number<std::int64_t>(
            slot_view(s), "cannot convert MySQL text to int64");
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert MySQL column to int64");
  }

  [[nodiscard]] expected<std::uint64_t, error> get_u64(std::size_t col) const {
    if (col >= slots_.size()) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& s = slots_[col];
    switch (s.kind) {
      case col_kind::u64:
        return s.u64_val;
      case col_kind::i64:
        if (s.i64_val < 0) {
          return make_error(errc::type_conversion_failed,
                            "negative MySQL integer cannot convert to uint64");
        }
        return static_cast<std::uint64_t>(s.i64_val);
      case col_kind::f64:
        return make_error(errc::type_conversion_failed,
                          "cannot convert floating MySQL column to uint64");
      case col_kind::bytes:
        return parse_strict_number<std::uint64_t>(
            slot_view(s), "cannot convert MySQL text to uint64");
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert MySQL column to uint64");
  }

  [[nodiscard]] expected<double, error> get_double(std::size_t col) const {
    if (col >= slots_.size()) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& s = slots_[col];
    switch (s.kind) {
      case col_kind::f64:
        return s.f64_val;
      case col_kind::i64:
        return static_cast<double>(s.i64_val);
      case col_kind::u64:
        return static_cast<double>(s.u64_val);
      case col_kind::bytes:
        return parse_strict_number<double>(
            slot_view(s), "cannot convert MySQL text to double");
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert MySQL column to double");
  }

  [[nodiscard]] expected<std::string, error> get_string(std::size_t col) const {
    if (col >= slots_.size()) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& s = slots_[col];
    switch (s.kind) {
      case col_kind::bytes: {
        const auto sv = slot_view(s);
        return std::string(sv.data(), sv.size());
      }
      case col_kind::i64:
        return format_number(s.i64_val);
      case col_kind::u64:
        return format_number(s.u64_val);
      case col_kind::f64:
        return format_number(s.f64_val);
    }
    return std::string{};
  }

  [[nodiscard]] expected<blob, error> get_blob(std::size_t col) const {
    if (col >= slots_.size()) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& s = slots_[col];
    if (s.kind != col_kind::bytes) {
      return make_error(errc::type_conversion_failed,
                        "cannot convert numeric MySQL column to blob");
    }
    const auto sv = slot_view(s);
    blob out(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i) {
      out[i] = static_cast<std::byte>(sv[i]);
    }
    return out;
  }

 private:
  [[nodiscard]] static std::string_view slot_view(const col_slot& s) noexcept {
    if (s.has_overflow) {
      return std::string_view(s.overflow_buf.data(), s.overflow_buf.size());
    }
    const std::size_t n =
        std::min(static_cast<std::size_t>(s.length), s.buf.size());
    return std::string_view(s.buf.data(), n);
  }

  std::vector<col_slot>& slots_;
};

struct mysql_conn_holder {
  MYSQL* conn{nullptr};

  ~mysql_conn_holder() {
    if (conn) {
      mysql_close(conn);
    }
  }
};

}  // namespace detail

struct mysql_options {
  std::string host{"127.0.0.1"};
  std::string user{};
  std::string password{};
  std::string database{};
  std::uint16_t port{3306};
  int timeout_seconds{5};
  std::string charset{"utf8mb4"};
  std::size_t max_result_buffer_size{16u * 1024u * 1024u};
  int read_timeout_seconds{30};
  int write_timeout_seconds{30};
  std::string ssl_ca{};
  std::string ssl_cert{};
  std::string ssl_key{};
  bool streaming_fetch{false};
  std::string ssl_mode{};
  bool found_rows{false};
};

class mysql {
 public:
  static constexpr dialect_kind dialect_v = dialect_kind::mysql;
  static constexpr unsigned long max_buffer_hard_limit = 1024UL * 1024UL * 1024UL;

  using options = mysql_options;

  class prepared_statement {
   public:
    prepared_statement(const prepared_statement&) = delete;
    prepared_statement& operator=(const prepared_statement&) = delete;

    prepared_statement(prepared_statement&& other) noexcept
        : holder_(std::move(other.holder_)),
          alive_(std::move(other.alive_)),
          stmt_(std::exchange(other.stmt_, nullptr)),
          max_result_buffer_size_(other.max_result_buffer_size_),
          streaming_fetch_(other.streaming_fetch_),
          sql_(std::move(other.sql_)) {}

    prepared_statement& operator=(prepared_statement&& other) noexcept {
      if (this != &other) {
        close_stmt();
        holder_ = std::move(other.holder_);
        alive_ = std::move(other.alive_);
        stmt_ = std::exchange(other.stmt_, nullptr);
        max_result_buffer_size_ = other.max_result_buffer_size_;
        streaming_fetch_ = other.streaming_fetch_;
        sql_ = std::move(other.sql_);
      }
      return *this;
    }

    ~prepared_statement() { close_stmt(); }

    [[nodiscard]] result<std::uint64_t> execute(
        std::span<const sql_value> params) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "mysql prepared statement is no longer active");
      }
      stmt_reset_guard rguard{stmt_};
      auto exec_res = mysql::bind_and_execute(stmt_, params, sql_);
      if (!exec_res) {
        return unexpected<error>(std::move(exec_res).error());
      }
      return mysql::safe_stmt_affected_rows(stmt_);
    }

    template <typename RowCallback>
    [[nodiscard]] result<void> query_rows(std::span<const sql_value> params,
                                          RowCallback&& on_row) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "mysql prepared statement is no longer active");
      }
      stmt_reset_guard rguard{stmt_};
      return mysql::fetch_stmt_rows(stmt_, params, sql_,
                                    max_result_buffer_size_, streaming_fetch_,
                                    std::forward<RowCallback>(on_row));
    }

   private:
    friend class mysql;

    struct stmt_reset_guard {
      MYSQL_STMT* stmt{nullptr};
      ~stmt_reset_guard() {
        if (stmt) {
          (void)mysql_stmt_reset(stmt);
        }
      }
    };

    prepared_statement(std::shared_ptr<detail::mysql_conn_holder> holder,
                       std::shared_ptr<bool> alive, MYSQL_STMT* stmt,
                       unsigned long max_buf, bool streaming_fetch,
                       std::string sql) noexcept
        : holder_(std::move(holder)),
          alive_(std::move(alive)),
          stmt_(stmt),
          max_result_buffer_size_(max_buf),
          streaming_fetch_(streaming_fetch),
          sql_(std::move(sql)) {}

    [[nodiscard]] bool is_usable() const noexcept {
      return stmt_ != nullptr && holder_ && holder_->conn != nullptr &&
             alive_ && *alive_;
    }

    void close_stmt() noexcept {
      if (stmt_) {
        mysql_stmt_close(stmt_);
        stmt_ = nullptr;
      }
      holder_.reset();
      alive_.reset();
    }

    std::shared_ptr<detail::mysql_conn_holder> holder_{};
    std::shared_ptr<bool> alive_{};
    MYSQL_STMT* stmt_{nullptr};
    unsigned long max_result_buffer_size_{16UL * 1024UL * 1024UL};
    bool streaming_fetch_{false};
    std::string sql_{};
  };

  template <typename Self = mysql>
  [[nodiscard]] static result<db<Self>> open(const options& opts = {}) {
    return db<Self>::open(opts);
  }

  mysql() = default;

  ~mysql() { close(); }

  mysql(const mysql&) = delete;
  mysql& operator=(const mysql&) = delete;

  mysql(mysql&& other) noexcept
      : holder_(std::move(other.holder_)),
        alive_(std::move(other.alive_)),
#ifndef SERVER_STATUS_IN_TRANS
        in_transaction_(std::exchange(other.in_transaction_, false)),
#endif
        streaming_fetch_(other.streaming_fetch_),
        max_result_buffer_size_(other.max_result_buffer_size_) {}

  mysql& operator=(mysql&& other) noexcept {
    if (this != &other) {
      close();
      holder_ = std::move(other.holder_);
      alive_ = std::move(other.alive_);
#ifndef SERVER_STATUS_IN_TRANS
      in_transaction_ = std::exchange(other.in_transaction_, false);
#endif
      streaming_fetch_ = other.streaming_fetch_;
      max_result_buffer_size_ = other.max_result_buffer_size_;
    }
    return *this;
  }

  void set_max_result_buffer_size(std::size_t bytes) noexcept {
    const std::size_t clamped = std::min<std::size_t>(
        bytes, static_cast<std::size_t>(max_buffer_hard_limit));
    max_result_buffer_size_ = static_cast<unsigned long>(clamped);
  }

  [[nodiscard]] unsigned long max_result_buffer_size() const noexcept {
    return max_result_buffer_size_;
  }

  [[nodiscard]] result<void> open_backend(const options& opts) {
    close();

    static std::once_flag lib_init_flag;
    std::call_once(lib_init_flag,
                   [] { (void)mysql_library_init(0, nullptr, nullptr); });

    MYSQL* raw = mysql_init(nullptr);
    if (!raw) {
      return make_error(errc::connection_failed, "mysql_init failed", 0, {}, {},
                        dialect_kind::mysql);
    }
    conn_guard guard{raw};

    if (opts.timeout_seconds > 0) {
      unsigned int timeout = static_cast<unsigned int>(opts.timeout_seconds);
      if (::mysql_options(raw, MYSQL_OPT_CONNECT_TIMEOUT, &timeout) != 0) {
        return make_conn_error(raw, errc::connection_failed, {});
      }
    }
    if (opts.read_timeout_seconds > 0) {
      unsigned int rto = static_cast<unsigned int>(opts.read_timeout_seconds);
      if (::mysql_options(raw, MYSQL_OPT_READ_TIMEOUT, &rto) != 0) {
        return make_conn_error(raw, errc::connection_failed, {});
      }
    }
    if (opts.write_timeout_seconds > 0) {
      unsigned int wto = static_cast<unsigned int>(opts.write_timeout_seconds);
      if (::mysql_options(raw, MYSQL_OPT_WRITE_TIMEOUT, &wto) != 0) {
        return make_conn_error(raw, errc::connection_failed, {});
      }
    }

    const char* charset =
        opts.charset.empty() ? "utf8mb4" : opts.charset.c_str();
    if (::mysql_options(raw, MYSQL_SET_CHARSET_NAME, charset) != 0) {
      return make_conn_error(raw, errc::connection_failed, {});
    }

    if (!opts.ssl_ca.empty() &&
        ::mysql_options(raw, MYSQL_OPT_SSL_CA, opts.ssl_ca.c_str()) != 0) {
      return make_conn_error(raw, errc::connection_failed, {});
    }
    if (!opts.ssl_cert.empty() &&
        ::mysql_options(raw, MYSQL_OPT_SSL_CERT, opts.ssl_cert.c_str()) != 0) {
      return make_conn_error(raw, errc::connection_failed, {});
    }
    if (!opts.ssl_key.empty() &&
        ::mysql_options(raw, MYSQL_OPT_SSL_KEY, opts.ssl_key.c_str()) != 0) {
      return make_conn_error(raw, errc::connection_failed, {});
    }

    unsigned long client_flags = 0;
#ifdef CLIENT_FOUND_ROWS
    if (opts.found_rows) {
      client_flags |= CLIENT_FOUND_ROWS;
    }
#endif
    if (!opts.ssl_mode.empty()) {
#if defined(MYSQL_VERSION_ID) && MYSQL_VERSION_ID >= 50711 && \
    !defined(MARIADB_VERSION_ID)
      unsigned int mode = 0;
      if (opts.ssl_mode == "DISABLED") {
        mode = SSL_MODE_DISABLED;
      }
      else if (opts.ssl_mode == "PREFERRED") {
        mode = SSL_MODE_PREFERRED;
      }
      else if (opts.ssl_mode == "REQUIRED") {
        mode = SSL_MODE_REQUIRED;
      }
      else if (opts.ssl_mode == "VERIFY_CA") {
        mode = SSL_MODE_VERIFY_CA;
      }
      else if (opts.ssl_mode == "VERIFY_IDENTITY") {
        mode = SSL_MODE_VERIFY_IDENTITY;
      }
      else {
        return make_error(
            errc::invalid_argument,
            "invalid mysql ssl_mode (expected DISABLED, PREFERRED, REQUIRED, "
            "VERIFY_CA, or VERIFY_IDENTITY)",
            0, {}, {}, dialect_kind::mysql);
      }
      if (::mysql_options(raw, MYSQL_OPT_SSL_MODE, &mode) != 0) {
        return make_conn_error(raw, errc::connection_failed, {});
      }
#elif defined(MARIADB_VERSION_ID)
      if (opts.ssl_mode == "DISABLED") {
        char verify = 0;
        if (::mysql_options(raw, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verify) !=
            0) {
          return make_conn_error(raw, errc::connection_failed, {});
        }
      }
      else if (opts.ssl_mode == "PREFERRED") {
      }
      else if (opts.ssl_mode == "REQUIRED") {
#  ifdef CLIENT_SSL
        client_flags |= CLIENT_SSL;
#  else
        return make_error(errc::unsupported,
                          "MariaDB client lacks CLIENT_SSL for REQUIRED mode",
                          0, {}, {}, dialect_kind::mysql);
#  endif
      }
      else if (opts.ssl_mode == "VERIFY_CA" ||
               opts.ssl_mode == "VERIFY_IDENTITY") {
#  ifdef CLIENT_SSL
        client_flags |= CLIENT_SSL;
#  endif
        char verify = 1;
        if (::mysql_options(raw, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verify) !=
            0) {
          return make_conn_error(raw, errc::connection_failed, {});
        }
      }
      else {
        return make_error(
            errc::invalid_argument,
            "invalid mysql ssl_mode (expected DISABLED, PREFERRED, REQUIRED, "
            "VERIFY_CA, or VERIFY_IDENTITY)",
            0, {}, {}, dialect_kind::mysql);
      }
#else
      return make_error(errc::unsupported,
                        "mysql ssl_mode requires MySQL 5.7.11+ or MariaDB", 0,
                        {}, {}, dialect_kind::mysql);
#endif
    }

    const unsigned int port = opts.port == 0 ? 3306u : opts.port;
    const char* host = opts.host.empty() ? nullptr : opts.host.c_str();
    const char* user = opts.user.empty() ? nullptr : opts.user.c_str();
    const char* pwd = opts.password.empty() ? nullptr : opts.password.c_str();
    const char* db_name = opts.database.empty() ? nullptr : opts.database.c_str();

    if (!mysql_real_connect(raw, host, user, pwd, db_name, port, nullptr,
                            client_flags)) {
      return make_conn_error(raw, errc::connection_failed, {});
    }

    auto h = std::make_shared<detail::mysql_conn_holder>();
    h->conn = std::exchange(guard.conn, nullptr);
    holder_ = std::move(h);
    alive_ = std::make_shared<bool>(true);
#ifndef SERVER_STATUS_IN_TRANS
    in_transaction_ = false;
#endif
    streaming_fetch_ = opts.streaming_fetch;
    set_max_result_buffer_size(opts.max_result_buffer_size);
    return {};
  }

  void close() noexcept {
    if (alive_) {
      *alive_ = false;
      alive_.reset();
    }
    holder_.reset();
#ifndef SERVER_STATUS_IN_TRANS
    in_transaction_ = false;
#endif
  }

  void reset_prepared_epoch() {
    if (alive_) {
      *alive_ = false;
      alive_ = std::make_shared<bool>(true);
    }
  }

  [[nodiscard]] bool is_open() const noexcept {
    return holder_ != nullptr && holder_->conn != nullptr;
  }

  [[nodiscard]] bool in_transaction() const noexcept {
    MYSQL* conn = conn_handle();
    if (!conn) {
      return false;
    }
#ifdef SERVER_STATUS_IN_TRANS
    return (conn->server_status & SERVER_STATUS_IN_TRANS) != 0;
#else
    return in_transaction_;
#endif
  }

  [[nodiscard]] result<void> ping() {
    if (!is_open()) {
      return make_error(errc::not_connected, "mysql connection is not open");
    }
    if (mysql_ping(conn_handle()) != 0) {
      return make_conn_error(conn_handle(), errc::backend_error, {});
    }
    return {};
  }

  [[nodiscard]] result<void> begin() {
    auto r = exec_control_sql("START TRANSACTION");
#ifndef SERVER_STATUS_IN_TRANS
    if (r) {
      in_transaction_ = true;
    }
#endif
    return r;
  }

  [[nodiscard]] result<void> commit() {
    auto r = exec_control_sql("COMMIT");
#ifndef SERVER_STATUS_IN_TRANS
    if (r) {
      in_transaction_ = false;
    }
#endif
    return r;
  }

  [[nodiscard]] result<void> rollback() {
    auto r = exec_control_sql("ROLLBACK");
#ifndef SERVER_STATUS_IN_TRANS
    in_transaction_ = false;
#endif
    return r;
  }

  [[nodiscard]] result<prepared_statement> prepare(std::string_view sql) {
    if (!is_open()) {
      return make_error(errc::not_connected, "mysql connection is not open");
    }
    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    return prepared_statement(holder_, alive_, *stmt_res,
                              max_result_buffer_size_, streaming_fetch_,
                              std::string(sql));
  }

  [[nodiscard]] result<std::uint64_t> execute(
      std::string_view sql, std::span<const sql_value> params) {
    if (!is_open()) {
      return make_error(errc::not_connected, "mysql connection is not open");
    }
    if (params.empty()) {
      return execute_unparameterized(sql);
    }

    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};

    auto exec_res = bind_and_execute(*stmt_res, params, sql);
    if (!exec_res) {
      return unexpected<error>(std::move(exec_res).error());
    }
    return safe_stmt_affected_rows(*stmt_res);
  }

  [[nodiscard]] result<std::int64_t> execute_insert_id(
      std::string_view sql, std::span<const sql_value> params) {
    if (!is_open()) {
      return make_error(errc::not_connected, "mysql connection is not open");
    }
    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};

    auto exec_res = bind_and_execute(*stmt_res, params, sql);
    if (!exec_res) {
      return unexpected<error>(std::move(exec_res).error());
    }
    return static_cast<std::int64_t>(mysql_stmt_insert_id(*stmt_res));
  }

  [[nodiscard]] result<std::uint64_t> execute_batch(
      std::string_view sql,
      std::span<const std::vector<sql_value>> batch_params) {
    if (!is_open()) {
      return make_error(errc::not_connected, "mysql connection is not open");
    }
    if (batch_params.empty()) {
      return std::uint64_t{0};
    }

    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};

    const bool started_tx = !in_transaction();
    if (started_tx) {
      auto br = begin();
      if (!br) {
        return unexpected<error>(std::move(br).error());
      }
    }

    std::uint64_t total_affected = 0;
    for (const auto& row_params : batch_params) {
      auto exec_res = bind_and_execute(*stmt_res, row_params, sql);
      if (!exec_res) {
        if (started_tx) {
          (void)rollback();
        }
        return unexpected<error>(std::move(exec_res).error());
      }
      total_affected += safe_stmt_affected_rows(*stmt_res);
      (void)mysql_stmt_reset(*stmt_res);
    }

    if (started_tx) {
      auto cr = commit();
      if (!cr) {
        (void)rollback();
        return unexpected<error>(std::move(cr).error());
      }
    }
    return total_affected;
  }

  template <typename RowCallback>
  [[nodiscard]] result<void> query_rows(std::string_view sql,
                                        std::span<const sql_value> params,
                                        RowCallback&& on_row) {
    if (!is_open()) {
      return make_error(errc::not_connected, "mysql connection is not open");
    }

    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard guard{*stmt_res};
    return fetch_stmt_rows(*stmt_res, params, sql, max_result_buffer_size_,
                           streaming_fetch_, std::forward<RowCallback>(on_row));
  }

 private:
  struct conn_guard {
    MYSQL* conn{nullptr};
    ~conn_guard() {
      if (conn) {
        mysql_close(conn);
      }
    }
  };

  struct stmt_guard {
    MYSQL_STMT* stmt{nullptr};
    ~stmt_guard() {
      if (stmt) {
        mysql_stmt_close(stmt);
      }
    }
  };

  struct res_guard {
    MYSQL_RES* res{nullptr};
    ~res_guard() {
      if (res) {
        mysql_free_result(res);
      }
    }
  };

  struct stmt_res_guard {
    MYSQL_STMT* stmt{nullptr};
    ~stmt_res_guard() {
      if (stmt) {
        mysql_stmt_free_result(stmt);
      }
    }
  };

  struct param_storage {
    char empty_sentinel{'\0'};
    std::deque<signed char> bools;
    std::deque<std::int64_t> i64s;
    std::deque<std::uint64_t> u64s;
    std::deque<double> doubles;
    std::deque<unsigned long> lengths;
    std::deque<detail::mysql_null_t> nulls;
  };

  [[nodiscard]] MYSQL* conn_handle() const noexcept {
    return holder_ ? holder_->conn : nullptr;
  }

  [[nodiscard]] static std::uint64_t safe_stmt_affected_rows(
      MYSQL_STMT* stmt) noexcept {
    const my_ulonglong affected = mysql_stmt_affected_rows(stmt);
    if (affected == static_cast<my_ulonglong>(-1)) {
      return 0;
    }
    return static_cast<std::uint64_t>(affected);
  }

  [[nodiscard]] static std::string extract_sqlstate(const char* st) {
    if (!st || st[0] == '\0' || std::string_view(st) == "00000") {
      return {};
    }
    return std::string(st);
  }

  [[nodiscard]] static unexpected<error> make_conn_error(MYSQL* conn, errc code,
                                                         std::string_view sql) {
    const unsigned int err_no = mysql_errno(conn);
    const char* msg = mysql_error(conn);
    return make_error(code, msg ? std::string(msg) : std::string{},
                      static_cast<int>(err_no), std::string(sql),
                      extract_sqlstate(mysql_sqlstate(conn)),
                      dialect_kind::mysql);
  }

  [[nodiscard]] static unexpected<error> make_stmt_error(MYSQL_STMT* stmt,
                                                         errc code,
                                                         std::string_view sql) {
    const unsigned int err_no = mysql_stmt_errno(stmt);
    const char* msg = mysql_stmt_error(stmt);
    return make_error(code, msg ? std::string(msg) : std::string{},
                      static_cast<int>(err_no), std::string(sql),
                      extract_sqlstate(mysql_stmt_sqlstate(stmt)),
                      dialect_kind::mysql);
  }

  [[nodiscard]] result<void> exec_control_sql(const char* sql) {
    if (!is_open()) {
      return make_error(errc::not_connected, "mysql connection is not open");
    }
    MYSQL* conn = conn_handle();
    if (mysql_real_query(conn, sql, static_cast<unsigned long>(std::strlen(sql))) !=
        0) {
      return make_conn_error(conn, errc::transaction_failed, sql);
    }
    return {};
  }

  [[nodiscard]] result<std::uint64_t> execute_unparameterized(
      std::string_view sql) {
    if (sql.size() >
        static_cast<std::size_t>((std::numeric_limits<unsigned long>::max)())) {
      return make_error(errc::invalid_sql, "SQL length exceeds unsigned long");
    }
    MYSQL* conn = conn_handle();
    if (mysql_real_query(conn, sql.data(),
                         static_cast<unsigned long>(sql.size())) != 0) {
      return make_conn_error(conn, errc::execute_failed, sql);
    }
    std::uint64_t total_affected = 0;
    while (true) {
      if (mysql_field_count(conn) > 0) {
        MYSQL_RES* res = mysql_store_result(conn);
        if (!res) {
          return make_conn_error(conn, errc::fetch_failed, sql);
        }
        mysql_free_result(res);
      }
      else {
        const auto affected = mysql_affected_rows(conn);
        if (affected != static_cast<my_ulonglong>(-1)) {
          total_affected += static_cast<std::uint64_t>(affected);
        }
      }
      const int next_rc = mysql_next_result(conn);
      if (next_rc > 0) {
        return make_conn_error(conn, errc::execute_failed, sql);
      }
      if (next_rc < 0) {
        break;
      }
    }
    return total_affected;
  }

  [[nodiscard]] static result<MYSQL_STMT*> prepare_stmt(MYSQL* conn,
                                                        std::string_view sql) {
    if (sql.size() >
        static_cast<std::size_t>((std::numeric_limits<unsigned long>::max)())) {
      return make_error(errc::invalid_sql, "SQL length exceeds unsigned long");
    }
    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt) {
      return make_conn_error(conn, errc::prepare_failed, sql);
    }
    if (mysql_stmt_prepare(stmt, sql.data(),
                           static_cast<unsigned long>(sql.size())) != 0) {
      auto err = make_stmt_error(stmt, errc::prepare_failed, sql);
      mysql_stmt_close(stmt);
      return err;
    }
    return stmt;
  }

  template <typename RowCallback>
  [[nodiscard]] static result<void> fetch_stmt_rows(
      MYSQL_STMT* stmt, std::span<const sql_value> params,
      std::string_view sql, unsigned long max_result_buffer_size,
      bool streaming_fetch, RowCallback&& on_row) {
    MYSQL_RES* meta = mysql_stmt_result_metadata(stmt);
    res_guard meta_guard{meta};

    auto exec_res = bind_and_execute(stmt, params, sql);
    if (!exec_res) {
      return exec_res;
    }

    if (!meta) {
      return {};
    }

    if (!streaming_fetch && mysql_stmt_store_result(stmt) != 0) {
      return make_stmt_error(stmt, errc::fetch_failed, sql);
    }
    stmt_res_guard res_store_guard{stmt};

    const unsigned int field_count = mysql_num_fields(meta);
    std::vector<detail::mysql_row_reader::col_slot> slots(field_count);
    std::vector<MYSQL_BIND> result_binds(field_count);

    for (unsigned int i = 0; i < field_count; ++i) {
      MYSQL_FIELD* field = mysql_fetch_field_direct(meta, i);
      auto& slot = slots[i];
      auto& bind = result_binds[i];
      std::memset(&bind, 0, sizeof(MYSQL_BIND));
      bind.is_null = &slot.is_null_flag;
      bind.length = &slot.length;
      bind.error = &slot.error_flag;

      const enum_field_types ftype = field ? field->type : MYSQL_TYPE_STRING;
      const bool is_unsigned =
          field != nullptr && (field->flags & UNSIGNED_FLAG) != 0;

      switch (ftype) {
        case MYSQL_TYPE_TINY:
        case MYSQL_TYPE_SHORT:
        case MYSQL_TYPE_LONG:
        case MYSQL_TYPE_INT24:
        case MYSQL_TYPE_LONGLONG:
        case MYSQL_TYPE_YEAR:
          if (is_unsigned) {
            slot.kind = detail::mysql_row_reader::col_kind::u64;
            bind.buffer_type = MYSQL_TYPE_LONGLONG;
            bind.is_unsigned = 1;
            bind.buffer = &slot.u64_val;
            bind.buffer_length = sizeof(slot.u64_val);
          }
          else {
            slot.kind = detail::mysql_row_reader::col_kind::i64;
            bind.buffer_type = MYSQL_TYPE_LONGLONG;
            bind.is_unsigned = 0;
            bind.buffer = &slot.i64_val;
            bind.buffer_length = sizeof(slot.i64_val);
          }
          break;
        case MYSQL_TYPE_FLOAT:
        case MYSQL_TYPE_DOUBLE:
          slot.kind = detail::mysql_row_reader::col_kind::f64;
          bind.buffer_type = MYSQL_TYPE_DOUBLE;
          bind.buffer = &slot.f64_val;
          bind.buffer_length = sizeof(slot.f64_val);
          break;
        case MYSQL_TYPE_TINY_BLOB:
        case MYSQL_TYPE_MEDIUM_BLOB:
        case MYSQL_TYPE_LONG_BLOB:
        case MYSQL_TYPE_BLOB:
          slot.kind = detail::mysql_row_reader::col_kind::bytes;
          slot.buf.resize(256);
          bind.buffer_type = (field && field->charsetnr == 63)
                                 ? MYSQL_TYPE_BLOB
                                 : MYSQL_TYPE_STRING;
          bind.buffer = slot.buf.data();
          bind.buffer_length = static_cast<unsigned long>(slot.buf.size());
          break;
        case MYSQL_TYPE_BIT:
        case MYSQL_TYPE_GEOMETRY:
          slot.kind = detail::mysql_row_reader::col_kind::bytes;
          slot.buf.resize(256);
          bind.buffer_type = MYSQL_TYPE_BLOB;
          bind.buffer = slot.buf.data();
          bind.buffer_length = static_cast<unsigned long>(slot.buf.size());
          break;
        default:
          slot.kind = detail::mysql_row_reader::col_kind::bytes;
          slot.buf.resize(256);
          bind.buffer_type = MYSQL_TYPE_STRING;
          bind.buffer = slot.buf.data();
          bind.buffer_length = static_cast<unsigned long>(slot.buf.size());
          break;
      }
    }

    if (field_count > 0 &&
        mysql_stmt_bind_result(stmt, result_binds.data()) != 0) {
      return make_stmt_error(stmt, errc::fetch_failed, sql);
    }

    detail::mysql_row_reader reader(slots);
    while (true) {
      for (auto& slot : slots) {
        slot.has_overflow = false;
        slot.overflow_buf.clear();
        slot.length = 0;
        slot.is_null_flag = 0;
        slot.error_flag = 0;
      }

      const int fetch_rc = mysql_stmt_fetch(stmt);
      if (fetch_rc == MYSQL_NO_DATA) {
        break;
      }
      if (fetch_rc != 0 && fetch_rc != MYSQL_DATA_TRUNCATED) {
        return make_stmt_error(stmt, errc::fetch_failed, sql);
      }

      for (unsigned int i = 0; i < field_count; ++i) {
        auto& slot = slots[i];
        if (slot.is_null_flag != 0 ||
            slot.kind != detail::mysql_row_reader::col_kind::bytes) {
          continue;
        }
        if (slot.error_flag != 0 || slot.length > slot.buf.size()) {
          if (slot.length > max_result_buffer_size) {
            return make_error(errc::buffer_limit_exceeded,
                              "mysql column length exceeds max_result_buffer_size",
                              0, std::string(sql));
          }
          slot.overflow_buf.resize(static_cast<std::size_t>(slot.length) + 1);
          unsigned long fetched_len = 0;
          MYSQL_BIND refetch{};
          refetch.buffer_type = result_binds[i].buffer_type;
          refetch.buffer = slot.overflow_buf.data();
          refetch.buffer_length =
              static_cast<unsigned long>(slot.overflow_buf.size());
          refetch.length = &fetched_len;
          if (mysql_stmt_fetch_column(stmt, &refetch, i, 0) != 0) {
            return make_stmt_error(stmt, errc::fetch_failed, sql);
          }
          slot.overflow_buf.resize(static_cast<std::size_t>(fetched_len));
          slot.has_overflow = true;
        }
      }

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

    return {};
  }

  [[nodiscard]] static result<void> bind_and_execute(
      MYSQL_STMT* stmt, std::span<const sql_value> params,
      std::string_view sql) {
    const unsigned long expected_cnt = mysql_stmt_param_count(stmt);
    if (static_cast<std::size_t>(expected_cnt) != params.size()) {
      return make_error(errc::bind_failed,
                        "parameter count does not match SQL placeholders", 0,
                        std::string(sql));
    }

    param_storage storage;
    std::vector<MYSQL_BIND> binds(params.size());

    for (std::size_t i = 0; i < params.size(); ++i) {
      MYSQL_BIND& b = binds[i];
      std::memset(&b, 0, sizeof(MYSQL_BIND));
      bool size_overflow = false;

      std::visit(
          [&](const auto& val) {
            using V = std::remove_cvref_t<decltype(val)>;
            if constexpr (std::same_as<V, std::monostate>) {
              storage.nulls.push_back(1);
              b.buffer_type = MYSQL_TYPE_NULL;
              b.is_null = &storage.nulls.back();
            }
            else if constexpr (std::same_as<V, bool>) {
              storage.bools.push_back(val ? 1 : 0);
              b.buffer_type = MYSQL_TYPE_TINY;
              b.buffer = &storage.bools.back();
            }
            else if constexpr (std::same_as<V, std::int64_t>) {
              storage.i64s.push_back(val);
              b.buffer_type = MYSQL_TYPE_LONGLONG;
              b.is_unsigned = 0;
              b.buffer = &storage.i64s.back();
            }
            else if constexpr (std::same_as<V, std::uint64_t>) {
              storage.u64s.push_back(val);
              b.buffer_type = MYSQL_TYPE_LONGLONG;
              b.is_unsigned = 1;
              b.buffer = &storage.u64s.back();
            }
            else if constexpr (std::same_as<V, double>) {
              storage.doubles.push_back(val);
              b.buffer_type = MYSQL_TYPE_DOUBLE;
              b.buffer = &storage.doubles.back();
            }
            else if constexpr (std::same_as<V, std::string>) {
              if (val.size() > static_cast<std::size_t>(
                                   (std::numeric_limits<unsigned long>::max)())) {
                size_overflow = true;
                return;
              }
              const unsigned long len = static_cast<unsigned long>(val.size());
              storage.lengths.push_back(len);
              b.buffer_type = MYSQL_TYPE_STRING;
              b.buffer = val.empty() ? static_cast<void*>(&storage.empty_sentinel)
                                     : const_cast<char*>(val.data());
              b.buffer_length = len;
              b.length = &storage.lengths.back();
            }
            else if constexpr (std::same_as<V, blob>) {
              if (val.size() > static_cast<std::size_t>(
                                   (std::numeric_limits<unsigned long>::max)())) {
                size_overflow = true;
                return;
              }
              const unsigned long len = static_cast<unsigned long>(val.size());
              storage.lengths.push_back(len);
              b.buffer_type = MYSQL_TYPE_BLOB;
              b.buffer = val.empty() ? static_cast<void*>(&storage.empty_sentinel)
                                     : const_cast<std::byte*>(val.data());
              b.buffer_length = len;
              b.length = &storage.lengths.back();
            }
          },
          params[i]);

      if (size_overflow) {
        return make_error(errc::bind_failed,
                          "mysql parameter length exceeds unsigned long", 0,
                          std::string(sql));
      }
    }

    if (!binds.empty() && mysql_stmt_bind_param(stmt, binds.data()) != 0) {
      return make_stmt_error(stmt, errc::bind_failed, sql);
    }

    if (mysql_stmt_execute(stmt) != 0) {
      return make_stmt_error(stmt, errc::execute_failed, sql);
    }
    return {};
  }

  std::shared_ptr<detail::mysql_conn_holder> holder_{};
  std::shared_ptr<bool> alive_{};
#ifndef SERVER_STATUS_IN_TRANS
  bool in_transaction_{false};
#endif
  bool streaming_fetch_{false};
  unsigned long max_result_buffer_size_{16UL * 1024UL * 1024UL};
};

}  // namespace ormcxx
