#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "ormcxx/expected.hpp"

namespace ormcxx {

enum class errc : std::uint16_t {
  ok = 0,
  not_connected,
  connection_failed,
  invalid_argument,
  invalid_schema,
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
    case errc::invalid_schema:
      return "invalid_schema";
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

  [[nodiscard]] constexpr bool ok() const noexcept { return code == errc::ok; }

  constexpr bool operator==(const error&) const noexcept = default;

  [[nodiscard]] std::string describe() const {
    std::string out;
    out.reserve(64 + message.size() + sql.size());
    out.push_back('[');
    out.append(errc_name(code));
    out.push_back(']');

    if (native_code != 0) {
      out.append(" (code=");
      char buf[32];
      auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), native_code);
      if (ec == std::errc{}) {
        out.append(buf, ptr);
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

[[nodiscard]] inline unexpected<error> make_error(errc code,
                                                  std::string message = {},
                                                  int native_code = 0,
                                                  std::string sql = {}) {
  return unexpected<error>(
      error{code, native_code, std::move(message), std::move(sql)});
}

template <typename T = void>
using result = expected<T, error>;

}  // namespace ormcxx
