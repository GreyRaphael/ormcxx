#pragma once

#if __has_include(<libpq-fe.h>)
#  include <libpq-fe.h>
#elif __has_include(<postgresql/libpq-fe.h>)
#  include <postgresql/libpq-fe.h>
#else
#  error "PostgreSQL <libpq-fe.h> header not found"
#endif

#include <atomic>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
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

class pg_row_reader {
 public:
  pg_row_reader(PGresult* res, int row) noexcept
      : res_(res),
        row_(row),
        col_count_(static_cast<std::size_t>(PQnfields(res))) {}

  [[nodiscard]] std::size_t column_count() const noexcept { return col_count_; }

  [[nodiscard]] bool is_null(std::size_t col) const noexcept {
    if (col >= col_count_) {
      return true;
    }
    return PQgetisnull(res_, row_, static_cast<int>(col)) != 0;
  }

  [[nodiscard]] expected<bool, error> get_bool(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto sv = field_view(col);
    if (sv == "t" || sv == "T" || sv == "true" || sv == "TRUE" ||
        sv == "1" || sv == "y" || sv == "yes" || sv == "on") {
      return true;
    }
    if (sv == "f" || sv == "F" || sv == "false" || sv == "FALSE" ||
        sv == "0" || sv == "n" || sv == "no" || sv == "off") {
      return false;
    }
    return make_error(errc::type_conversion_failed,
                      "cannot convert PostgreSQL value to bool");
  }

  [[nodiscard]] expected<std::int64_t, error> get_i64(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    return parse_strict_number<std::int64_t>(
        field_view(col), "cannot convert PostgreSQL text to int64");
  }

  [[nodiscard]] expected<std::uint64_t, error> get_u64(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    return parse_strict_number<std::uint64_t>(
        field_view(col), "cannot convert PostgreSQL text to uint64");
  }

  [[nodiscard]] expected<double, error> get_double(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    return parse_strict_number<double>(
        field_view(col), "cannot convert PostgreSQL text to double");
  }

  [[nodiscard]] expected<std::string, error> get_string(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto sv = field_view(col);
    return std::string(sv.data(), sv.size());
  }

  [[nodiscard]] expected<blob, error> get_blob(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const int c = static_cast<int>(col);
    if (PQfformat(res_, c) == 0) {
      const char* raw = PQgetvalue(res_, row_, c);
      if (!raw) {
        return blob{};
      }
      std::size_t out_len = 0;
      unsigned char* decoded = PQunescapeBytea(
          reinterpret_cast<const unsigned char*>(raw), &out_len);
      if (!decoded) {
        return make_error(errc::type_conversion_failed,
                          "failed to decode PostgreSQL bytea column");
      }
      struct pq_mem_guard {
        void* ptr{nullptr};
        ~pq_mem_guard() {
          if (ptr) {
            PQfreemem(ptr);
          }
        }
      } mem_guard{decoded};
      const auto* bytes = reinterpret_cast<const std::byte*>(decoded);
      return blob(bytes, bytes + out_len);
    }

    const auto sv = field_view(col);
    blob out(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i) {
      out[i] = static_cast<std::byte>(sv[i]);
    }
    return out;
  }

 private:
  [[nodiscard]] std::string_view field_view(std::size_t col) const noexcept {
    const int c = static_cast<int>(col);
    const char* ptr = PQgetvalue(res_, row_, c);
    const int len = PQgetlength(res_, row_, c);
    if (!ptr || len <= 0) {
      return {};
    }
    return std::string_view(ptr, static_cast<std::size_t>(len));
  }

  PGresult* res_{nullptr};
  int row_{0};
  std::size_t col_count_{0};
};

struct pg_conn_holder {
  PGconn* conn{nullptr};
  std::vector<std::string> pending_deallocates{};

  ~pg_conn_holder() {
    if (conn) {
      PQfinish(conn);
    }
  }
};

}  // namespace detail

struct postgresql_options {
  std::string host{"127.0.0.1"};
  std::string user{};
  std::string password{};
  std::string database{};
  std::uint16_t port{5432};
  int timeout_seconds{5};
  std::string sslmode{};
  std::string sslrootcert{};
  std::string sslcert{};
  std::string sslkey{};
  std::string application_name{};
  int statement_timeout_ms{0};
  int keepalives_idle{0};
};

class postgresql {
 public:
  static constexpr dialect_kind dialect_v = dialect_kind::postgresql;

  using options = postgresql_options;

  class prepared_statement {
   public:
    prepared_statement(const prepared_statement&) = delete;
    prepared_statement& operator=(const prepared_statement&) = delete;

    prepared_statement(prepared_statement&& other) noexcept
        : holder_(std::move(other.holder_)),
          stmt_name_(std::move(other.stmt_name_)),
          sql_(std::move(other.sql_)),
          alive_(std::move(other.alive_)) {}

    prepared_statement& operator=(prepared_statement&& other) noexcept {
      if (this != &other) {
        deallocate();
        holder_ = std::move(other.holder_);
        stmt_name_ = std::move(other.stmt_name_);
        sql_ = std::move(other.sql_);
        alive_ = std::move(other.alive_);
      }
      return *this;
    }

    ~prepared_statement() { deallocate(); }

    [[nodiscard]] result<std::uint64_t> execute(
        std::span<const sql_value> params) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "postgresql prepared statement is no longer active");
      }
      prepared_params bound;
      auto bind_res = postgresql::build_params(params, bound, sql_);
      if (!bind_res) {
        return unexpected<error>(std::move(bind_res).error());
      }
      PGconn* conn = holder_->conn;
      PGresult* res = PQexecPrepared(
          conn, stmt_name_.c_str(), static_cast<int>(params.size()),
          params.empty() ? nullptr : bound.values.data(),
          params.empty() ? nullptr : bound.lengths.data(),
          params.empty() ? nullptr : bound.formats.data(), 0);
      result_guard guard{res};
      return postgresql::check_command_tuples(conn, res, errc::execute_failed,
                                              sql_);
    }

    template <typename RowCallback>
    [[nodiscard]] result<void> query_rows(std::span<const sql_value> params,
                                          RowCallback&& on_row) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "postgresql prepared statement is no longer active");
      }
      prepared_params bound;
      auto bind_res = postgresql::build_params(params, bound, sql_);
      if (!bind_res) {
        return bind_res;
      }
      PGconn* conn = holder_->conn;
      if (PQsendQueryPrepared(
              conn, stmt_name_.c_str(), static_cast<int>(params.size()),
              params.empty() ? nullptr : bound.values.data(),
              params.empty() ? nullptr : bound.lengths.data(),
              params.empty() ? nullptr : bound.formats.data(), 0) == 0) {
        return postgresql::make_conn_error(conn, errc::execute_failed, sql_);
      }
      return postgresql::stream_result_rows(conn, sql_,
                                            std::forward<RowCallback>(on_row));
    }

   private:
    friend class postgresql;

    prepared_statement(std::shared_ptr<detail::pg_conn_holder> holder,
                       std::string stmt_name, std::string sql,
                       std::shared_ptr<bool> alive) noexcept
        : holder_(std::move(holder)),
          stmt_name_(std::move(stmt_name)),
          sql_(std::move(sql)),
          alive_(std::move(alive)) {}

    [[nodiscard]] bool is_usable() const noexcept {
      return holder_ != nullptr && holder_->conn != nullptr &&
             !stmt_name_.empty() && alive_ && *alive_;
    }

    void deallocate() noexcept {
      if (is_usable()) {
        PGconn* conn = holder_->conn;
        if (PQtransactionStatus(conn) == PQTRANS_IDLE) {
          postgresql::deallocate_stmt_name(conn, stmt_name_.c_str());
        }
        else {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
          try {
            holder_->pending_deallocates.push_back(std::move(stmt_name_));
          }
          catch (...) {
          }
#else
          holder_->pending_deallocates.push_back(std::move(stmt_name_));
#endif
        }
      }
      holder_.reset();
      stmt_name_.clear();
      alive_.reset();
    }

    std::shared_ptr<detail::pg_conn_holder> holder_{};
    std::string stmt_name_{};
    std::string sql_{};
    std::shared_ptr<bool> alive_{};
  };

  template <typename Self = postgresql>
  [[nodiscard]] static result<db<Self>> open(const options& opts = {}) {
    return db<Self>::open(opts);
  }

  postgresql() = default;

  ~postgresql() { close(); }

  postgresql(const postgresql&) = delete;
  postgresql& operator=(const postgresql&) = delete;

  postgresql(postgresql&& other) noexcept
      : holder_(std::move(other.holder_)), alive_(std::move(other.alive_)) {}

  postgresql& operator=(postgresql&& other) noexcept {
    if (this != &other) {
      close();
      holder_ = std::move(other.holder_);
      alive_ = std::move(other.alive_);
    }
    return *this;
  }

  [[nodiscard]] result<void> open_backend(const options& opts) {
    close();

    std::vector<const char*> keys;
    std::vector<const char*> vals;
    std::string port_str;
    std::string timeout_str;
    std::string options_str;
    std::string keepalives_idle_str;

    auto add_kv = [&](const char* k, const char* v) {
      keys.push_back(k);
      vals.push_back(v);
    };

    if (!opts.host.empty()) {
      add_kv("host", opts.host.c_str());
    }
    if (!opts.user.empty()) {
      add_kv("user", opts.user.c_str());
    }
    if (!opts.password.empty()) {
      add_kv("password", opts.password.c_str());
    }
    if (!opts.database.empty()) {
      add_kv("dbname", opts.database.c_str());
    }
    if (opts.port > 0) {
      port_str = detail::format_number(opts.port);
      add_kv("port", port_str.c_str());
    }
    if (opts.timeout_seconds > 0) {
      timeout_str = detail::format_number(opts.timeout_seconds);
      add_kv("connect_timeout", timeout_str.c_str());
    }
    if (!opts.sslmode.empty()) {
      add_kv("sslmode", opts.sslmode.c_str());
    }
    if (!opts.sslrootcert.empty()) {
      add_kv("sslrootcert", opts.sslrootcert.c_str());
    }
    if (!opts.sslcert.empty()) {
      add_kv("sslcert", opts.sslcert.c_str());
    }
    if (!opts.sslkey.empty()) {
      add_kv("sslkey", opts.sslkey.c_str());
    }
    if (!opts.application_name.empty()) {
      add_kv("application_name", opts.application_name.c_str());
    }
    if (opts.statement_timeout_ms > 0) {
      options_str =
          "-c statement_timeout=" + detail::format_number(opts.statement_timeout_ms);
      add_kv("options", options_str.c_str());
    }
    if (opts.keepalives_idle > 0) {
      add_kv("keepalives", "1");
      keepalives_idle_str = detail::format_number(opts.keepalives_idle);
      add_kv("keepalives_idle", keepalives_idle_str.c_str());
    }
    add_kv("client_encoding", "UTF8");
    keys.push_back(nullptr);
    vals.push_back(nullptr);

    PGconn* raw = PQconnectdbParams(keys.data(), vals.data(), 0);
    if (!raw || PQstatus(raw) != CONNECTION_OK) {
      std::string msg =
          raw ? std::string(PQerrorMessage(raw)) : "PQconnectdbParams failed";
      if (raw) {
        PQfinish(raw);
      }
      return make_error(errc::connection_failed, std::move(msg), 0, {}, {},
                        dialect_kind::postgresql);
    }

    conn_guard guard{raw};
    auto h = std::make_shared<detail::pg_conn_holder>();
    h->conn = std::exchange(guard.conn, nullptr);
    holder_ = std::move(h);
    alive_ = std::make_shared<bool>(true);
    return {};
  }

  void close() noexcept {
    if (alive_) {
      *alive_ = false;
      alive_.reset();
    }
    holder_.reset();
  }

  void reset_prepared_epoch() {
    if (alive_) {
      *alive_ = false;
      alive_ = std::make_shared<bool>(true);
    }
    flush_pending_deallocates();
  }

  [[nodiscard]] bool is_open() const noexcept {
    return holder_ != nullptr && holder_->conn != nullptr;
  }

  [[nodiscard]] bool in_transaction() const noexcept {
    PGconn* conn = conn_handle();
    return conn != nullptr && PQtransactionStatus(conn) != PQTRANS_IDLE;
  }

  [[nodiscard]] result<void> ping() {
    PGconn* conn = conn_handle();
    if (!conn) {
      return make_error(errc::not_connected,
                        "postgresql connection is not open");
    }
    if (PQstatus(conn) != CONNECTION_OK) {
      return make_conn_error(conn, errc::backend_error, "SELECT 1");
    }
    flush_pending_deallocates();
    PGresult* res = PQexec(conn, "SELECT 1");
    result_guard guard{res};
    if (!res || PQresultStatus(res) != PGRES_TUPLES_OK) {
      return make_result_error(conn, res, errc::backend_error, "SELECT 1");
    }
    return {};
  }

  [[nodiscard]] result<void> begin() { return exec_tx("BEGIN"); }
  [[nodiscard]] result<void> commit() { return exec_tx("COMMIT"); }
  [[nodiscard]] result<void> rollback() { return exec_tx("ROLLBACK"); }

  [[nodiscard]] result<prepared_statement> prepare(std::string_view sql) {
    PGconn* conn = conn_handle();
    if (!conn) {
      return make_error(errc::not_connected,
                        "postgresql connection is not open");
    }
    flush_pending_deallocates();
    static std::atomic<std::uint64_t> counter{0};
    const std::uint64_t id = counter.fetch_add(1, std::memory_order_relaxed) + 1;
    std::string stmt_name =
        "ormcxx_ps_" + detail::format_number(id);
    const std::string sql_str(sql);
    PGresult* prep =
        PQprepare(conn, stmt_name.c_str(), sql_str.c_str(), 0, nullptr);
    result_guard guard{prep};
    if (!prep || PQresultStatus(prep) != PGRES_COMMAND_OK) {
      return make_result_error(conn, prep, errc::prepare_failed, sql);
    }
    return prepared_statement(holder_, std::move(stmt_name), std::string(sql),
                              alive_);
  }

  [[nodiscard]] result<std::uint64_t> execute(
      std::string_view sql, std::span<const sql_value> params) {
    PGconn* conn = conn_handle();
    if (!conn) {
      return make_error(errc::not_connected,
                        "postgresql connection is not open");
    }
    const std::string sql_str(sql);
    if (params.empty()) {
      PGresult* res = PQexec(conn, sql_str.c_str());
      result_guard guard{res};
      return check_command_tuples(conn, res, errc::execute_failed, sql);
    }

    prepared_params bound;
    auto bind_res = build_params(params, bound, sql);
    if (!bind_res) {
      return unexpected<error>(std::move(bind_res).error());
    }

    PGresult* res = PQexecParams(
        conn, sql_str.c_str(), static_cast<int>(params.size()), nullptr,
        bound.values.data(), bound.lengths.data(), bound.formats.data(), 0);
    result_guard guard{res};
    return check_command_tuples(conn, res, errc::execute_failed, sql);
  }

  [[nodiscard]] result<std::int64_t> execute_insert_id(
      std::string_view sql, std::span<const sql_value> params) {
    PGconn* conn = conn_handle();
    if (!conn) {
      return make_error(errc::not_connected,
                        "postgresql connection is not open");
    }
    const std::string sql_str(sql);
    prepared_params bound;
    auto bind_res = build_params(params, bound, sql);
    if (!bind_res) {
      return unexpected<error>(std::move(bind_res).error());
    }

    PGresult* res = PQexecParams(
        conn, sql_str.c_str(), static_cast<int>(params.size()), nullptr,
        params.empty() ? nullptr : bound.values.data(),
        params.empty() ? nullptr : bound.lengths.data(),
        params.empty() ? nullptr : bound.formats.data(), 0);
    result_guard guard{res};
    if (!res) {
      return make_conn_error(conn, errc::execute_failed, sql);
    }

    const ExecStatusType st = PQresultStatus(res);
    if (st == PGRES_TUPLES_OK) {
      if (PQntuples(res) <= 0 || PQnfields(res) <= 0 ||
          PQgetisnull(res, 0, 0) != 0) {
        return make_error(errc::fetch_failed,
                          "PostgreSQL RETURNING returned no id", 0, sql_str,
                          {}, dialect_kind::postgresql);
      }
      const char* ptr = PQgetvalue(res, 0, 0);
      const int len = PQgetlength(res, 0, 0);
      std::int64_t id = 0;
      auto [p, ec] = std::from_chars(ptr, ptr + len, id);
      if (ec != std::errc{} || p != ptr + len) {
        return make_error(errc::type_conversion_failed,
                          "cannot parse PostgreSQL RETURNING id", 0, sql_str,
                          {}, dialect_kind::postgresql);
      }
      return id;
    }
    if (st == PGRES_COMMAND_OK) {
      return std::int64_t{0};
    }
    return make_result_error(conn, res, errc::execute_failed, sql);
  }

  [[nodiscard]] result<std::uint64_t> execute_batch(
      std::string_view sql,
      std::span<const std::vector<sql_value>> batch_params) {
    PGconn* conn = conn_handle();
    if (!conn) {
      return make_error(errc::not_connected,
                        "postgresql connection is not open");
    }
    if (batch_params.empty()) {
      return std::uint64_t{0};
    }

    const std::string sql_str(sql);
    const bool started_tx = (PQtransactionStatus(conn) == PQTRANS_IDLE);
    if (started_tx) {
      auto br = begin();
      if (!br) {
        return unexpected<error>(std::move(br).error());
      }
    }

    PGresult* prep = PQprepare(conn, "", sql_str.c_str(), 0, nullptr);
    result_guard prep_guard{prep};
    if (!prep || PQresultStatus(prep) != PGRES_COMMAND_OK) {
      auto err = make_result_error(conn, prep, errc::prepare_failed, sql);
      if (started_tx) {
        (void)rollback();
      }
      return err;
    }

    std::uint64_t total_affected = 0;
    for (const auto& row_params : batch_params) {
      prepared_params bound;
      auto bind_res = build_params(row_params, bound, sql);
      if (!bind_res) {
        if (started_tx) {
          (void)rollback();
        }
        return unexpected<error>(std::move(bind_res).error());
      }

      PGresult* res = PQexecPrepared(
          conn, "", static_cast<int>(row_params.size()),
          row_params.empty() ? nullptr : bound.values.data(),
          row_params.empty() ? nullptr : bound.lengths.data(),
          row_params.empty() ? nullptr : bound.formats.data(), 0);
      result_guard res_guard{res};
      auto cnt_res =
          check_command_tuples(conn, res, errc::execute_failed, sql);
      if (!cnt_res) {
        if (started_tx) {
          (void)rollback();
        }
        return cnt_res;
      }
      total_affected += *cnt_res;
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
    PGconn* conn = conn_handle();
    if (!conn) {
      return make_error(errc::not_connected,
                        "postgresql connection is not open");
    }
    const std::string sql_str(sql);
    prepared_params bound;
    auto bind_res = build_params(params, bound, sql);
    if (!bind_res) {
      return bind_res;
    }

    if (PQsendQueryParams(
            conn, sql_str.c_str(), static_cast<int>(params.size()), nullptr,
            params.empty() ? nullptr : bound.values.data(),
            params.empty() ? nullptr : bound.lengths.data(),
            params.empty() ? nullptr : bound.formats.data(), 0) == 0) {
      return make_conn_error(conn, errc::execute_failed, sql);
    }
    return stream_result_rows(conn, sql, std::forward<RowCallback>(on_row));
  }

 private:
  struct conn_guard {
    PGconn* conn{nullptr};
    ~conn_guard() {
      if (conn) {
        PQfinish(conn);
      }
    }
  };

  struct result_guard {
    PGresult* res{nullptr};
    ~result_guard() {
      if (res) {
        PQclear(res);
      }
    }
  };

  struct prepared_params {
    std::deque<std::string> text_storage;
    std::vector<const char*> values;
    std::vector<int> lengths;
    std::vector<int> formats;
  };

  [[nodiscard]] static unexpected<error> make_conn_error(PGconn* conn,
                                                         errc code,
                                                         std::string_view sql) {
    const char* msg = conn ? PQerrorMessage(conn) : "postgresql error";
    return make_error(code, msg ? std::string(msg) : std::string{}, 0,
                      std::string(sql), {}, dialect_kind::postgresql);
  }

  [[nodiscard]] static unexpected<error> make_result_error(
      PGconn* conn, PGresult* res, errc code, std::string_view sql) {
    if (!res) {
      return make_conn_error(conn, code, sql);
    }
    const char* msg = PQresultErrorMessage(res);
    const char* st = PQresultErrorField(res, PG_DIAG_SQLSTATE);
    return make_error(code, msg ? std::string(msg) : std::string{},
                      static_cast<int>(PQresultStatus(res)), std::string(sql),
                      st ? std::string(st) : std::string{},
                      dialect_kind::postgresql);
  }

  [[nodiscard]] PGconn* conn_handle() const noexcept {
    return holder_ ? holder_->conn : nullptr;
  }

  static void deallocate_stmt_name(PGconn* conn, const char* name) noexcept {
    if (!conn || !name || name[0] == '\0') {
      return;
    }
    char cmd[64];
    const int n = std::snprintf(cmd, sizeof(cmd), "DEALLOCATE %s", name);
    if (n > 0 && static_cast<std::size_t>(n) < sizeof(cmd)) {
      PGresult* res = PQexec(conn, cmd);
      if (res) {
        PQclear(res);
      }
    }
  }

  void flush_pending_deallocates() noexcept {
    if (!holder_ || !holder_->conn || holder_->pending_deallocates.empty()) {
      return;
    }
    if (PQtransactionStatus(holder_->conn) != PQTRANS_IDLE) {
      return;
    }
    for (const auto& name : holder_->pending_deallocates) {
      deallocate_stmt_name(holder_->conn, name.c_str());
    }
    holder_->pending_deallocates.clear();
  }

  [[nodiscard]] result<void> exec_tx(const char* sql) {
    PGconn* conn = conn_handle();
    if (!conn) {
      return make_error(errc::not_connected,
                        "postgresql connection is not open");
    }
    PGresult* res = PQexec(conn, sql);
    result_guard guard{res};
    if (!res || PQresultStatus(res) != PGRES_COMMAND_OK) {
      return make_result_error(conn, res, errc::transaction_failed, sql);
    }
    flush_pending_deallocates();
    return {};
  }

  [[nodiscard]] static result<std::uint64_t> check_command_tuples(
      PGconn* conn, PGresult* res, errc err_code, std::string_view sql) {
    if (!res) {
      return make_conn_error(conn, err_code, sql);
    }
    const ExecStatusType st = PQresultStatus(res);
    if (st != PGRES_COMMAND_OK && st != PGRES_TUPLES_OK) {
      return make_result_error(conn, res, err_code, sql);
    }
    const char* tuples = PQcmdTuples(res);
    if (!tuples || tuples[0] == '\0') {
      return std::uint64_t{0};
    }
    std::uint64_t affected = 0;
    const std::size_t len = std::char_traits<char>::length(tuples);
    auto [ptr, ec] = std::from_chars(tuples, tuples + len, affected);
    if (ec != std::errc{} || ptr != tuples + len) {
      return std::uint64_t{0};
    }
    return affected;
  }

  template <typename RowCallback>
  [[nodiscard]] static result<void> stream_result_rows(
      PGconn* conn, std::string_view sql, RowCallback&& on_row) {
    (void)PQsetSingleRowMode(conn);

    struct drain_guard {
      PGconn* c{nullptr};
      ~drain_guard() {
        if (!c) {
          return;
        }
        while (PGresult* rem = PQgetResult(c)) {
          PQclear(rem);
        }
      }
    } dguard{conn};

    bool had_result = false;
    while (PGresult* res = PQgetResult(conn)) {
      had_result = true;
      result_guard rguard{res};
      const ExecStatusType st = PQresultStatus(res);
      if (st == PGRES_SINGLE_TUPLE) {
        detail::pg_row_reader reader(res, 0);
        auto rr = on_row(reader);
        if (!rr) {
          return unexpected<error>(std::move(rr).error());
        }
        if constexpr (std::same_as<decltype(rr), result<bool>>) {
          if (!*rr) {
            return {};
          }
        }
      }
      else if (st == PGRES_TUPLES_OK) {
        const int ntuples = PQntuples(res);
        for (int row = 0; row < ntuples; ++row) {
          detail::pg_row_reader reader(res, row);
          auto rr = on_row(reader);
          if (!rr) {
            return unexpected<error>(std::move(rr).error());
          }
          if constexpr (std::same_as<decltype(rr), result<bool>>) {
            if (!*rr) {
              return {};
            }
          }
        }
      }
      else if (st == PGRES_COMMAND_OK) {
        // Continue draining until PQgetResult returns nullptr.
      }
      else {
        return make_result_error(conn, res, errc::fetch_failed, sql);
      }
    }

    if (!had_result) {
      return make_conn_error(conn, errc::fetch_failed, sql);
    }
    return {};
  }

  [[nodiscard]] static result<void> build_params(
      std::span<const sql_value> params, prepared_params& out,
      std::string_view sql) {
    if (params.size() >
        static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
      return make_error(errc::bind_failed,
                        "parameter count exceeds int max", 0,
                        std::string(sql));
    }

    out.values.assign(params.size(), nullptr);
    out.lengths.assign(params.size(), 0);
    out.formats.assign(params.size(), 0);

    for (std::size_t i = 0; i < params.size(); ++i) {
      bool err = false;
      std::visit(
          [&](const auto& val) {
            using V = std::remove_cvref_t<decltype(val)>;
            if constexpr (std::same_as<V, std::monostate>) {
              out.values[i] = nullptr;
            }
            else if constexpr (std::same_as<V, bool>) {
              out.values[i] = val ? "true" : "false";
            }
            else if constexpr (std::same_as<V, std::int64_t> ||
                               std::same_as<V, std::uint64_t> ||
                               std::same_as<V, double>) {
              char buf[64];
              auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val);
              if (ec != std::errc{}) {
                err = true;
                return;
              }
              out.text_storage.emplace_back(buf, ptr);
              out.values[i] = out.text_storage.back().c_str();
            }
            else if constexpr (std::same_as<V, std::string>) {
              if (val.find('\0') != std::string::npos) {
                err = true;
                return;
              }
              out.values[i] = val.c_str();
            }
            else if constexpr (std::same_as<V, blob>) {
              if (val.size() >
                  static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
                err = true;
                return;
              }
              static constexpr char empty_byte = '\0';
              out.formats[i] = 1;
              out.lengths[i] = static_cast<int>(val.size());
              out.values[i] = val.empty()
                                  ? &empty_byte
                                  : reinterpret_cast<const char*>(val.data());
            }
          },
          params[i]);

      if (err) {
        return make_error(errc::bind_failed,
                          "failed to encode PostgreSQL parameter", 0,
                          std::string(sql), {}, dialect_kind::postgresql);
      }
    }

    return {};
  }

  std::shared_ptr<detail::pg_conn_holder> holder_{};
  std::shared_ptr<bool> alive_{};
};

}  // namespace ormcxx
