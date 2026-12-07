#pragma once

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ormcxx/expected.hpp"

namespace ormcxx {

enum class dialect_kind { sqlite, mysql, postgresql, duckdb };

enum class errc : std::uint16_t {
  ok = 0,
  not_connected,
  connection_failed,
  invalid_argument,
  invalid_sql,
  prepare_failed,
  bind_failed,
  execute_failed,
  fetch_failed,
  type_conversion_failed,
  column_count_mismatch,
  buffer_limit_exceeded,
  transaction_failed,
  pool_exhausted,
  pool_closed,
  unsupported,
  backend_error,
};

[[nodiscard]] constexpr std::string_view errc_name(errc code) noexcept {
  switch (code) {
    case errc::ok:
      return "ok";
    case errc::not_connected:
      return "not_connected";
    case errc::connection_failed:
      return "connection_failed";
    case errc::invalid_argument:
      return "invalid_argument";
    case errc::invalid_sql:
      return "invalid_sql";
    case errc::prepare_failed:
      return "prepare_failed";
    case errc::bind_failed:
      return "bind_failed";
    case errc::execute_failed:
      return "execute_failed";
    case errc::fetch_failed:
      return "fetch_failed";
    case errc::type_conversion_failed:
      return "type_conversion_failed";
    case errc::column_count_mismatch:
      return "column_count_mismatch";
    case errc::buffer_limit_exceeded:
      return "buffer_limit_exceeded";
    case errc::transaction_failed:
      return "transaction_failed";
    case errc::pool_exhausted:
      return "pool_exhausted";
    case errc::pool_closed:
      return "pool_closed";
    case errc::unsupported:
      return "unsupported";
    case errc::backend_error:
      return "backend_error";
  }
  return "unknown_error";
}

struct error {
  errc code{errc::ok};
  int native_code{0};
  std::string message{};
  std::string sql{};
  std::string sqlstate{};
  std::optional<dialect_kind> dialect{std::nullopt};

  [[nodiscard]] constexpr bool ok() const noexcept { return code == errc::ok; }

  [[nodiscard]] bool is_unique_violation() const noexcept {
    if (sqlstate == "23505") {
      return true;
    }
    if (!dialect || *dialect == dialect_kind::mysql) {
      if (native_code == 1062 || native_code == 1169) {
        return true;
      }
    }
    if (!dialect || *dialect == dialect_kind::sqlite) {
      if (native_code == 2067 || native_code == 1555) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] bool is_serialization_or_deadlock() const noexcept {
    if (sqlstate == "40001" || sqlstate == "40P01") {
      return true;
    }
    if (!dialect || *dialect == dialect_kind::mysql) {
      if (native_code == 1213 || native_code == 1205) {
        return true;
      }
    }
    if (dialect && *dialect == dialect_kind::sqlite) {
      return native_code > 0 &&
             ((native_code & 0xFF) == 5 || (native_code & 0xFF) == 6);
    }
    if (!dialect) {
      if (native_code == 5 || native_code == 6 || native_code == 261 ||
          native_code == 517 || native_code == 773 || native_code == 262 ||
          native_code == 518) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] bool is_connection_error() const noexcept {
    if (code == errc::not_connected || code == errc::connection_failed ||
        sqlstate.starts_with("08")) {
      return true;
    }
    if (!dialect || *dialect == dialect_kind::postgresql) {
      if (sqlstate == "57P01" || sqlstate == "57P02" || sqlstate == "57P03") {
        return true;
      }
    }
    if (!dialect || *dialect == dialect_kind::mysql) {
      if (native_code == 2002 || native_code == 2003 || native_code == 2006 ||
          native_code == 2013) {
        return true;
      }
    }
    return false;
  }

  bool operator==(const error&) const noexcept = default;

  [[nodiscard]] std::string describe() const {
    std::string out;
    out.reserve(64 + message.size() + sql.size() + sqlstate.size());
    out.push_back('[');
    out.append(errc_name(code));
    out.push_back(']');

    if (native_code != 0 || !sqlstate.empty()) {
      out.append(" (");
      bool need_sep = false;
      if (native_code != 0) {
        out.append("code=");
        char buf[32];
        auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), native_code);
        if (ec == std::errc{}) {
          out.append(buf, ptr);
        }
        need_sep = true;
      }
      if (!sqlstate.empty()) {
        if (need_sep) {
          out.append(", ");
        }
        out.append("sqlstate=");
        out.append(sqlstate);
      }
      out.push_back(')');
    }

    if (!message.empty()) {
      out.append(": ");
      out.append(message);
    }

    if (!sql.empty()) {
      out.append(" [sql: ");
      out.append(sql);
      out.push_back(']');
    }
    return out;
  }
};

[[nodiscard]] inline unexpected<error> make_error(
    errc code, std::string message = {}, int native_code = 0,
    std::string sql = {}, std::string sqlstate = {},
    std::optional<dialect_kind> dialect = std::nullopt) {
  return unexpected<error>(error{code, native_code, std::move(message),
                                 std::move(sql), std::move(sqlstate), dialect});
}

template <typename T = void>
using result = expected<T, error>;

}  // namespace ormcxx
