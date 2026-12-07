#pragma once

#include <array>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

#include "ormcxx/error.hpp"
#include "ormcxx/expected.hpp"
#include "ormcxx/types.hpp"

namespace ormcxx {

[[nodiscard]] constexpr bool uses_dollar_placeholders(
    dialect_kind d) noexcept {
  return d == dialect_kind::postgresql || d == dialect_kind::duckdb;
}

[[nodiscard]] inline std::string quote_ident(dialect_kind d,
                                             std::string_view name) {
  const char q = (d == dialect_kind::mysql) ? '`' : '"';
  std::string out;
  out.reserve(name.size() + 2);
  out.push_back(q);
  for (char c : name) {
    if (c == q) {
      out.push_back(q);
    }
    out.push_back(c);
  }
  out.push_back(q);
  return out;
}

[[nodiscard]] inline std::string quote_qualified_ident(dialect_kind d,
                                                       std::string_view table,
                                                       std::string_view col) {
  if (table.empty()) {
    return quote_ident(d, col);
  }
  std::string out;
  out.reserve(table.size() + col.size() + 5);
  out.append(quote_ident(d, table));
  out.push_back('.');
  out.append(quote_ident(d, col));
  return out;
}

inline void append_u64(std::string& out, std::uint64_t val) {
  char buf[32];
  auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val);
  if (ec == std::errc{}) {
    out.append(buf, ptr);
  }
}

inline void append_uint(std::string& out, std::size_t val) {
  append_u64(out, static_cast<std::uint64_t>(val));
}

inline void append_placeholder(std::string& out, dialect_kind d,
                               std::size_t one_based_index) {
  if (uses_dollar_placeholders(d)) {
    out.push_back('$');
    append_uint(out, one_based_index);
  }
  else {
    out.push_back('?');
  }
}

namespace detail {

[[nodiscard]] constexpr bool is_ident_char(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_';
}

template <typename Num>
[[nodiscard]] inline expected<Num, error> parse_strict_number(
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

template <typename Num>
[[nodiscard]] inline std::string format_number(Num v) {
  char buf[64];
  auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
  return (ec == std::errc{}) ? std::string(buf, ptr) : std::string{};
}

[[nodiscard]] inline std::size_t match_dollar_quote_tag(std::string_view sql,
                                                        std::size_t pos) noexcept {
  if (pos >= sql.size() || sql[pos] != '$') {
    return 0;
  }
  if (pos + 1 < sql.size() && sql[pos + 1] >= '0' && sql[pos + 1] <= '9') {
    return 0;
  }
  std::size_t j = pos + 1;
  while (j < sql.size() && sql[j] != '$') {
    if (!is_ident_char(sql[j])) {
      return 0;
    }
    ++j;
  }
  if (j < sql.size() && sql[j] == '$') {
    return j - pos + 1;
  }
  return 0;
}

template <typename IntT>
[[nodiscard]] inline std::string integral_sql_type(dialect_kind d,
                                                   bool is_auto_inc) {
  if (d == dialect_kind::sqlite) {
    return "INTEGER";
  }
  if (d == dialect_kind::duckdb) {
    if constexpr (std::same_as<IntT, char> ||
                  std::same_as<IntT, signed char> ||
                  std::same_as<IntT, std::int8_t>) {
      return "TINYINT";
    }
    else if constexpr (std::same_as<IntT, unsigned char> ||
                       std::same_as<IntT, std::uint8_t>) {
      return "UTINYINT";
    }
    else if constexpr (sizeof(IntT) == 2) {
      return std::is_unsigned_v<IntT> ? "USMALLINT" : "SMALLINT";
    }
    else if constexpr (sizeof(IntT) == 4) {
      return std::is_unsigned_v<IntT> ? "UINTEGER" : "INTEGER";
    }
    else {
      return std::is_unsigned_v<IntT> ? "UBIGINT" : "BIGINT";
    }
  }
  if constexpr (std::same_as<IntT, char> || std::same_as<IntT, signed char> ||
                std::same_as<IntT, std::int8_t>) {
    if (d == dialect_kind::mysql) {
      return "TINYINT";
    }
    return is_auto_inc ? "SERIAL" : "SMALLINT";
  }
  else if constexpr (std::same_as<IntT, unsigned char> ||
                     std::same_as<IntT, std::uint8_t>) {
    if (d == dialect_kind::mysql) {
      return "TINYINT UNSIGNED";
    }
    return is_auto_inc ? "SERIAL" : "SMALLINT";
  }
  else if constexpr (sizeof(IntT) == 2) {
    if (d == dialect_kind::mysql) {
      return std::is_unsigned_v<IntT> ? "SMALLINT UNSIGNED" : "SMALLINT";
    }
    if (is_auto_inc) {
      return "SERIAL";
    }
    return std::is_unsigned_v<IntT> ? "INTEGER" : "SMALLINT";
  }
  else if constexpr (sizeof(IntT) == 4) {
    if (d == dialect_kind::mysql) {
      return std::is_unsigned_v<IntT> ? "INT UNSIGNED" : "INT";
    }
    if constexpr (std::is_unsigned_v<IntT>) {
      return is_auto_inc ? "BIGSERIAL" : "BIGINT";
    }
    else {
      return is_auto_inc ? "SERIAL" : "INTEGER";
    }
  }
  else {
    if (d == dialect_kind::mysql) {
      return std::is_unsigned_v<IntT> ? "BIGINT UNSIGNED" : "BIGINT";
    }
    return is_auto_inc ? "BIGSERIAL" : "BIGINT";
  }
}

}  // namespace detail

// Rewrites unquoted `?` placeholders into PostgreSQL `$1, $2, ...`
// while preserving string literals, quoted identifiers, and SQL comments.
[[nodiscard]] inline std::string rewrite_pg_placeholders(std::string_view sql) {
  std::string out;
  out.reserve(sql.size() + 16);
  std::size_t idx = 0;

  for (std::size_t i = 0; i < sql.size(); ++i) {
    const char c = sql[i];
    if (c == '?') {
      if (i + 1 < sql.size() && sql[i + 1] == '?') {
        out.push_back('?');
        ++i;
        continue;
      }
      if (i + 1 < sql.size() && (sql[i + 1] == '|' || sql[i + 1] == '&')) {
        out.push_back('?');
        out.push_back(sql[i + 1]);
        ++i;
        continue;
      }
      append_placeholder(out, dialect_kind::postgresql, ++idx);
      continue;
    }

    if (c == '\'' || c == '"') {
      const bool is_pg_escape_str =
          (c == '\'') && i > 0 && (sql[i - 1] == 'E' || sql[i - 1] == 'e') &&
          (i < 2 || !detail::is_ident_char(sql[i - 2]));
      const std::size_t start = i;
      ++i;
      while (i < sql.size()) {
        if (is_pg_escape_str && sql[i] == '\\' && i + 1 < sql.size()) {
          i += 2;
          continue;
        }
        if (sql[i] == c) {
          if (i + 1 < sql.size() && sql[i + 1] == c) {
            i += 2;
            continue;
          }
          break;
        }
        ++i;
      }
      const std::size_t end = (i < sql.size()) ? i + 1 : sql.size();
      out.append(sql.substr(start, end - start));
      continue;
    }

    if (c == '$') {
      const std::size_t tag_len = detail::match_dollar_quote_tag(sql, i);
      if (tag_len > 0) {
        const std::string_view tag = sql.substr(i, tag_len);
        const std::size_t close_pos = sql.find(tag, i + tag_len);
        if (close_pos == std::string_view::npos) {
          out.append(sql.substr(i));
          break;
        }
        const std::size_t end = close_pos + tag_len;
        out.append(sql.substr(i, end - i));
        i = end - 1;
        continue;
      }
    }

    if (c == '-' && i + 1 < sql.size() && sql[i + 1] == '-') {
      const std::size_t start = i;
      i += 2;
      while (i < sql.size() && sql[i] != '\n' && sql[i] != '\r') {
        ++i;
      }
      out.append(sql.substr(start, i - start));
      if (i < sql.size()) {
        out.push_back(sql[i]);
      }
      continue;
    }

    if (c == '/' && i + 1 < sql.size() && sql[i + 1] == '*') {
      const std::size_t start = i;
      i += 2;
      int depth = 1;
      while (i < sql.size() && depth > 0) {
        if (sql[i] == '/' && i + 1 < sql.size() && sql[i + 1] == '*') {
          ++depth;
          i += 2;
          continue;
        }
        if (sql[i] == '*' && i + 1 < sql.size() && sql[i + 1] == '/') {
          --depth;
          i += 2;
          continue;
        }
        ++i;
      }
      out.append(sql.substr(start, i - start));
      --i;
      continue;
    }

    out.push_back(c);
  }

  return out;
}

template <typename FieldT>
[[nodiscard]] inline std::string sql_type_name(dialect_kind d,
                                               std::size_t varchar_len = 0,
                                               bool is_key_or_unique = false,
                                               bool is_auto_inc = false) {
  using U = unwrap_optional_t<FieldT>;

  if (varchar_len > 0) {
    std::string s = "VARCHAR(";
    append_uint(s, varchar_len);
    s.push_back(')');
    return s;
  }

  if constexpr (std::same_as<U, bool>) {
    if (d == dialect_kind::sqlite) {
      return "INTEGER";
    }
    return "BOOLEAN";
  }
  else if constexpr (std::is_enum_v<U>) {
    return detail::integral_sql_type<std::underlying_type_t<U>>(d, is_auto_inc);
  }
  else if constexpr (orm_integral<U>) {
    return detail::integral_sql_type<U>(d, is_auto_inc);
  }
  else if constexpr (std::same_as<U, float>) {
    if (d == dialect_kind::mysql) {
      return "FLOAT";
    }
    return "REAL";
  }
  else if constexpr (std::same_as<U, double>) {
    if (d == dialect_kind::sqlite) {
      return "REAL";
    }
    if (d == dialect_kind::mysql || d == dialect_kind::duckdb) {
      return "DOUBLE";
    }
    return "DOUBLE PRECISION";
  }
  else if constexpr (std::same_as<U, std::string>) {
    if (d == dialect_kind::mysql && is_key_or_unique) {
      return "VARCHAR(255)";
    }
    if (d == dialect_kind::duckdb) {
      return "VARCHAR";
    }
    return "TEXT";
  }
  else if constexpr (is_char_array_v<U>) {
    std::string s = "VARCHAR(";
    append_uint(s, std::tuple_size_v<U>);
    s.push_back(')');
    return s;
  }
  else if constexpr (is_blob_v<U>) {
    return (d == dialect_kind::postgresql) ? "BYTEA" : "BLOB";
  }
  else if constexpr (std::same_as<U, date> || is_chrono_date_v<U>) {
    return (d == dialect_kind::sqlite) ? "TEXT" : "DATE";
  }
  else if constexpr (std::same_as<U, time>) {
    return (d == dialect_kind::sqlite) ? "TEXT" : "TIME";
  }
  else if constexpr (std::same_as<U, datetime> || is_chrono_timestamp_v<U>) {
    if (d == dialect_kind::sqlite) {
      return "TEXT";
    }
    if (d == dialect_kind::mysql) {
      if constexpr (std::same_as<
                        U, std::chrono::sys_time<std::chrono::milliseconds>>) {
        return "DATETIME(3)";
      }
      else if constexpr (std::same_as<
                             U, std::chrono::sys_time<std::chrono::microseconds>>) {
        return "DATETIME(6)";
      }
      return "DATETIME";
    }
    return "TIMESTAMP";
  }
  else if constexpr (std::same_as<U, timestamp>) {
    return (d == dialect_kind::sqlite) ? "TEXT" : "TIMESTAMP";
  }
  else if constexpr (is_decimal_v<U>) {
    std::string s =
        (d == dialect_kind::postgresql) ? "NUMERIC(" : "DECIMAL(";
    append_uint(s, static_cast<std::size_t>(U::precision));
    s.push_back(',');
    append_uint(s, static_cast<std::size_t>(U::scale));
    s.push_back(')');
    return s;
  }
  else {
    static_assert(sizeof(U) == 0, "unsupported SQL column type");
    return {};
  }
}

}  // namespace ormcxx
