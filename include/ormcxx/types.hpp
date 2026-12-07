#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "refl/refl.hpp"

namespace ormcxx {

using blob = std::vector<std::byte>;

namespace detail {

template <typename Derived>
struct text_value_base {
  std::string value{};

  text_value_base() = default;
  text_value_base(const char* s) : value(s ? std::string(s) : std::string{}) {}
  text_value_base(std::string s) : value(std::move(s)) {}
  text_value_base(std::string_view sv) : value(sv) {}

  [[nodiscard]] const char* data() const noexcept { return value.data(); }
  [[nodiscard]] std::size_t size() const noexcept { return value.size(); }
  [[nodiscard]] bool empty() const noexcept { return value.empty(); }
  [[nodiscard]] std::string_view view() const noexcept { return value; }

  friend bool operator==(const Derived& a, const Derived& b) noexcept {
    return a.value == b.value;
  }

  friend auto operator<=>(const Derived& a, const Derived& b) noexcept {
    return a.value <=> b.value;
  }
};

[[nodiscard]] inline bool parse_decimal_parts(
    std::string_view sv, bool& neg, std::string_view& int_part,
    std::string_view& frac_part) noexcept {
  if (sv.empty()) {
    return false;
  }
  neg = false;
  std::size_t pos = 0;
  if (sv[pos] == '+' || sv[pos] == '-') {
    neg = (sv[pos] == '-');
    ++pos;
  }
  if (pos >= sv.size()) {
    return false;
  }
  std::size_t dot = std::string_view::npos;
  std::size_t digit_count = 0;
  for (std::size_t i = pos; i < sv.size(); ++i) {
    const char c = sv[i];
    if (c >= '0' && c <= '9') {
      ++digit_count;
    }
    else if (c == '.' && dot == std::string_view::npos) {
      dot = i;
    }
    else {
      return false;
    }
  }
  if (digit_count == 0) {
    return false;
  }
  if (dot == std::string_view::npos) {
    int_part = sv.substr(pos);
    frac_part = {};
  }
  else {
    int_part = sv.substr(pos, dot - pos);
    frac_part = sv.substr(dot + 1);
  }
  while (!int_part.empty() && int_part.front() == '0') {
    int_part.remove_prefix(1);
  }
  while (!frac_part.empty() && frac_part.back() == '0') {
    frac_part.remove_suffix(1);
  }
  if (int_part.empty() && frac_part.empty()) {
    neg = false;
  }
  return true;
}

[[nodiscard]] inline std::strong_ordering compare_decimal_strings(
    std::string_view a, std::string_view b) noexcept {
  bool a_neg = false;
  bool b_neg = false;
  std::string_view a_int{};
  std::string_view a_frac{};
  std::string_view b_int{};
  std::string_view b_frac{};
  const bool a_ok = parse_decimal_parts(a, a_neg, a_int, a_frac);
  const bool b_ok = parse_decimal_parts(b, b_neg, b_int, b_frac);
  if (!a_ok || !b_ok) {
    if (a_ok != b_ok) {
      return a_ok ? std::strong_ordering::greater
                  : std::strong_ordering::less;
    }
    return a <=> b;
  }
  if (a_neg != b_neg) {
    return a_neg ? std::strong_ordering::less : std::strong_ordering::greater;
  }
  auto cmp_mag = [&]() noexcept -> std::strong_ordering {
    if (a_int.size() != b_int.size()) {
      return a_int.size() <=> b_int.size();
    }
    if (const auto r = a_int <=> b_int; r != 0) {
      return r;
    }
    return a_frac <=> b_frac;
  }();
  if (cmp_mag == 0) {
    return std::strong_ordering::equal;
  }
  if (!a_neg) {
    return cmp_mag;
  }
  return (cmp_mag < 0) ? std::strong_ordering::greater
                       : std::strong_ordering::less;
}

}  // namespace detail

struct date : detail::text_value_base<date> {
  using text_value_base<date>::text_value_base;
};

struct time : detail::text_value_base<time> {
  using text_value_base<time>::text_value_base;
};

struct datetime : detail::text_value_base<datetime> {
  using text_value_base<datetime>::text_value_base;
};

struct timestamp : detail::text_value_base<timestamp> {
  using text_value_base<timestamp>::text_value_base;
};

template <int Precision, int Scale>
struct decimal {
  static_assert(Precision > 0, "decimal precision must be greater than 0");
  static_assert(Scale >= 0, "decimal scale must be greater than or equal to 0");
  static_assert(Scale <= Precision,
                "decimal scale must be less than or equal to precision");

  static constexpr int precision = Precision;
  static constexpr int scale = Scale;

  std::string value{};

  decimal() = default;
  decimal(const char* s) : value(s ? std::string(s) : std::string{}) {}
  decimal(std::string s) : value(std::move(s)) {}
  decimal(std::string_view sv) : value(sv) {}

  [[nodiscard]] const char* data() const noexcept { return value.data(); }
  [[nodiscard]] std::size_t size() const noexcept { return value.size(); }
  [[nodiscard]] bool empty() const noexcept { return value.empty(); }
  [[nodiscard]] std::string_view view() const noexcept { return value; }

  [[nodiscard]] bool is_valid() const noexcept {
    bool neg = false;
    std::string_view int_part{};
    std::string_view frac_part{};
    return detail::parse_decimal_parts(value, neg, int_part, frac_part);
  }

  friend bool operator==(const decimal& a, const decimal& b) noexcept {
    return detail::compare_decimal_strings(a.value, b.value) ==
           std::strong_ordering::equal;
  }

  friend std::strong_ordering operator<=>(const decimal& a,
                                          const decimal& b) noexcept {
    return detail::compare_decimal_strings(a.value, b.value);
  }
};

template <typename T>
struct is_optional : std::false_type {};

template <typename T>
struct is_optional<std::optional<T>> : std::true_type {};

template <typename T>
inline constexpr bool is_optional_v = is_optional<std::remove_cvref_t<T>>::value;

template <typename T>
struct unwrap_optional {
  using type = std::remove_cvref_t<T>;
};

template <typename T>
struct unwrap_optional<std::optional<T>> {
  using type = std::remove_cvref_t<T>;
};

template <typename T>
using unwrap_optional_t = typename unwrap_optional<std::remove_cvref_t<T>>::type;

template <typename T>
struct is_decimal : std::false_type {};

template <int Precision, int Scale>
struct is_decimal<decimal<Precision, Scale>> : std::true_type {};

template <typename T>
inline constexpr bool is_decimal_v = is_decimal<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_db_text : std::false_type {};

template <>
struct is_db_text<date> : std::true_type {};

template <>
struct is_db_text<time> : std::true_type {};

template <>
struct is_db_text<datetime> : std::true_type {};

template <>
struct is_db_text<timestamp> : std::true_type {};

template <int Precision, int Scale>
struct is_db_text<decimal<Precision, Scale>> : std::true_type {};

template <typename T>
inline constexpr bool is_db_text_v = is_db_text<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_chrono_date : std::false_type {};

template <>
struct is_chrono_date<std::chrono::year_month_day> : std::true_type {};

template <>
struct is_chrono_date<std::chrono::sys_days> : std::true_type {};

template <typename T>
inline constexpr bool is_chrono_date_v =
    is_chrono_date<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_chrono_timestamp : std::false_type {};

template <>
struct is_chrono_timestamp<std::chrono::sys_seconds> : std::true_type {};

template <>
struct is_chrono_timestamp<std::chrono::sys_time<std::chrono::milliseconds>>
    : std::true_type {};

template <>
struct is_chrono_timestamp<std::chrono::sys_time<std::chrono::microseconds>>
    : std::true_type {};

template <typename T>
inline constexpr bool is_chrono_timestamp_v =
    is_chrono_timestamp<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_blob : std::false_type {};

template <>
struct is_blob<blob> : std::true_type {};

template <>
struct is_blob<std::vector<char>> : std::true_type {};

template <typename T>
inline constexpr bool is_blob_v = is_blob<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_char_array : std::false_type {};

template <std::size_t N>
  requires(N > 0)
struct is_char_array<std::array<char, N>> : std::true_type {};

template <typename T>
inline constexpr bool is_char_array_v =
    is_char_array<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_c_char_array : std::false_type {};

template <std::size_t N>
  requires(N > 0)
struct is_c_char_array<char[N]> : std::true_type {};

template <std::size_t N>
  requires(N > 0)
struct is_c_char_array<const char[N]> : std::true_type {};

template <typename T>
inline constexpr bool is_c_char_array_v =
    is_c_char_array<std::remove_cvref_t<T>>::value;

template <typename T>
concept orm_integral =
    std::integral<std::remove_cvref_t<T>> &&
    !std::same_as<std::remove_cvref_t<T>, bool> &&
    !std::same_as<std::remove_cvref_t<T>, wchar_t> &&
    !std::same_as<std::remove_cvref_t<T>, char8_t> &&
    !std::same_as<std::remove_cvref_t<T>, char16_t> &&
    !std::same_as<std::remove_cvref_t<T>, char32_t>;

template <typename T>
concept orm_floating =
    std::same_as<std::remove_cvref_t<T>, float> ||
    std::same_as<std::remove_cvref_t<T>, double>;

template <typename T>
concept sql_base_scalar =
    std::same_as<std::remove_cvref_t<T>, bool> ||
    orm_integral<T> ||
    orm_floating<T> ||
    std::is_enum_v<std::remove_cvref_t<T>> ||
    std::same_as<std::remove_cvref_t<T>, std::string> ||
    is_char_array_v<T> ||
    is_blob_v<T> ||
    is_db_text_v<T> ||
    is_chrono_date_v<T> ||
    is_chrono_timestamp_v<T>;

template <typename T>
concept sql_scalar =
    sql_base_scalar<unwrap_optional_t<T>> &&
    (!is_optional_v<T> || !is_optional_v<unwrap_optional_t<T>>);

template <typename T>
concept sql_bind_value =
    sql_scalar<T> ||
    std::same_as<std::remove_cvref_t<T>, std::nullptr_t> ||
    std::same_as<std::remove_cvref_t<T>, std::nullopt_t> ||
    std::same_as<std::remove_cvref_t<T>, std::string_view> ||
    std::same_as<std::remove_cvref_t<T>, const char*> ||
    std::same_as<std::remove_cvref_t<T>, char*> ||
    is_c_char_array_v<T> ||
    std::same_as<std::remove_cvref_t<T>, std::span<const std::byte>> ||
    std::same_as<std::remove_cvref_t<T>, std::span<std::byte>>;

namespace detail {

template <typename T>
struct is_sql_row_tuple : std::false_type {};

template <typename... Ts>
struct is_sql_row_tuple<std::tuple<Ts...>>
    : std::bool_constant<((sql_scalar<Ts> || refl::reflectable<Ts>)&&...)> {};

}  // namespace detail

template <typename T>
concept sql_row_tuple =
    refl::tuple_type<T> &&
    (std::tuple_size_v<std::remove_cvref_t<T>> > 0) &&
    detail::is_sql_row_tuple<std::remove_cvref_t<T>>::value;

using sql_value = std::variant<
    std::monostate,
    bool,
    std::int64_t,
    std::uint64_t,
    double,
    std::string,
    blob>;

namespace detail {

[[nodiscard]] inline std::size_t bounded_cstr_len(const char* data,
                                                  std::size_t max_len) noexcept {
  if (!data) {
    return 0;
  }
  const char* pos = std::find(data, data + max_len, '\0');
  return static_cast<std::size_t>(pos - data);
}

[[nodiscard]] inline std::string format_iso_date(
    std::chrono::year_month_day ymd) {
  char buf[32];
  const int n = std::snprintf(
      buf, sizeof(buf), "%04d-%02u-%02u", static_cast<int>(ymd.year()),
      static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()));
  if (n <= 0) {
    return std::string{};
  }
  const std::size_t len = (std::min)(static_cast<std::size_t>(n), sizeof(buf) - 1);
  return std::string(buf, len);
}

template <typename Dur>
[[nodiscard]] inline std::string format_iso_timestamp(
    std::chrono::sys_time<Dur> tp) {
  const auto dp = std::chrono::floor<std::chrono::days>(tp);
  const std::chrono::year_month_day ymd{dp};
  const std::chrono::hh_mm_ss<Dur> tod{tp - dp};
  char buf[64];
  int n = 0;
  if constexpr (std::same_as<Dur, std::chrono::seconds>) {
    n = std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u %02lld:%02lld:%02lld",
                      static_cast<int>(ymd.year()),
                      static_cast<unsigned>(ymd.month()),
                      static_cast<unsigned>(ymd.day()),
                      static_cast<long long>(tod.hours().count()),
                      static_cast<long long>(tod.minutes().count()),
                      static_cast<long long>(tod.seconds().count()));
  }
  else {
    const auto sub_us = std::chrono::duration_cast<std::chrono::microseconds>(
                            tod.subseconds())
                            .count();
    if (sub_us == 0) {
      n = std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u %02lld:%02lld:%02lld",
                        static_cast<int>(ymd.year()),
                        static_cast<unsigned>(ymd.month()),
                        static_cast<unsigned>(ymd.day()),
                        static_cast<long long>(tod.hours().count()),
                        static_cast<long long>(tod.minutes().count()),
                        static_cast<long long>(tod.seconds().count()));
    }
    else {
      n = std::snprintf(
          buf, sizeof(buf), "%04d-%02u-%02u %02lld:%02lld:%02lld.%06lld",
          static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()),
          static_cast<unsigned>(ymd.day()),
          static_cast<long long>(tod.hours().count()),
          static_cast<long long>(tod.minutes().count()),
          static_cast<long long>(tod.seconds().count()),
          static_cast<long long>(sub_us));
    }
  }
  if (n <= 0) {
    return std::string{};
  }
  const std::size_t len = (std::min)(static_cast<std::size_t>(n), sizeof(buf) - 1);
  return std::string(buf, len);
}

[[nodiscard]] inline bool parse_two_digits(std::string_view sv,
                                           std::size_t pos,
                                           unsigned& out) noexcept {
  if (pos + 2 > sv.size()) {
    return false;
  }
  const char a = sv[pos];
  const char b = sv[pos + 1];
  if (a < '0' || a > '9' || b < '0' || b > '9') {
    return false;
  }
  out = static_cast<unsigned>((a - '0') * 10 + (b - '0'));
  return true;
}

[[nodiscard]] inline std::optional<std::chrono::year_month_day>
parse_iso_date_prefix(std::string_view sv, std::size_t& consumed) noexcept {
  if (sv.empty()) {
    return std::nullopt;
  }
  const std::size_t search_from = (sv[0] == '-' || sv[0] == '+') ? 1 : 0;
  const std::size_t dash1 = sv.find('-', search_from);
  if (dash1 == std::string_view::npos || dash1 == search_from ||
      dash1 + 6 > sv.size() || sv[dash1 + 3] != '-') {
    return std::nullopt;
  }
  int y = 0;
  const char* begin = sv.data();
  const char* end = sv.data() + dash1;
  auto [ptr, ec] = std::from_chars(begin, end, y);
  if (ec != std::errc{} || ptr != end) {
    return std::nullopt;
  }
  unsigned m = 0;
  unsigned d = 0;
  if (!parse_two_digits(sv, dash1 + 1, m) ||
      !parse_two_digits(sv, dash1 + 4, d)) {
    return std::nullopt;
  }
  const std::chrono::year_month_day ymd{
      std::chrono::year{y}, std::chrono::month{m}, std::chrono::day{d}};
  if (!ymd.ok()) {
    return std::nullopt;
  }
  consumed = dash1 + 6;
  return ymd;
}

[[nodiscard]] inline std::optional<std::chrono::year_month_day> parse_iso_date(
    std::string_view sv) noexcept {
  std::size_t pos = 0;
  auto ymd = parse_iso_date_prefix(sv, pos);
  if (!ymd || pos != sv.size()) {
    return std::nullopt;
  }
  return ymd;
}

template <typename Dur>
[[nodiscard]] inline std::optional<std::chrono::sys_time<Dur>>
parse_iso_timestamp(std::string_view sv) noexcept {
  std::size_t pos = 0;
  auto ymd = parse_iso_date_prefix(sv, pos);
  if (!ymd || pos >= sv.size() ||
      (sv[pos] != ' ' && sv[pos] != 'T' && sv[pos] != 't')) {
    return std::nullopt;
  }
  ++pos;
  if (pos + 8 > sv.size() || sv[pos + 2] != ':' || sv[pos + 5] != ':') {
    return std::nullopt;
  }
  unsigned hh = 0;
  unsigned mm = 0;
  unsigned ss = 0;
  if (!parse_two_digits(sv, pos, hh) ||
      !parse_two_digits(sv, pos + 3, mm) ||
      !parse_two_digits(sv, pos + 6, ss) || hh > 23 || mm > 59 || ss > 59) {
    return std::nullopt;
  }
  pos += 8;

  std::int64_t frac_ns = 0;
  if (pos < sv.size() && sv[pos] == '.') {
    ++pos;
    if (pos >= sv.size() || sv[pos] < '0' || sv[pos] > '9') {
      return std::nullopt;
    }
    std::int64_t scale = 100000000LL;
    while (pos < sv.size() && sv[pos] >= '0' && sv[pos] <= '9') {
      if (scale > 0) {
        frac_ns += static_cast<std::int64_t>(sv[pos] - '0') * scale;
        scale /= 10;
      }
      ++pos;
    }
  }

  std::chrono::seconds tz_offset{0};
  if (pos < sv.size()) {
    if (sv[pos] == 'Z' || sv[pos] == 'z') {
      ++pos;
    }
    else if (sv[pos] == '+' || sv[pos] == '-') {
      const int sign = (sv[pos] == '+') ? 1 : -1;
      ++pos;
      unsigned tz_h = 0;
      unsigned tz_m = 0;
      if (!parse_two_digits(sv, pos, tz_h) || tz_h > 23) {
        return std::nullopt;
      }
      pos += 2;
      if (pos < sv.size()) {
        if (sv[pos] == ':') {
          ++pos;
        }
        if (!parse_two_digits(sv, pos, tz_m) || tz_m > 59) {
          return std::nullopt;
        }
        pos += 2;
      }
      tz_offset = std::chrono::seconds{
          sign * (static_cast<int>(tz_h) * 3600 + static_cast<int>(tz_m) * 60)};
    }
  }

  if (pos != sv.size()) {
    return std::nullopt;
  }

  const auto sub = std::chrono::duration_cast<Dur>(
      std::chrono::nanoseconds{frac_ns});
  const auto tp = std::chrono::sys_days{*ymd} + std::chrono::hours{hh} +
                  std::chrono::minutes{mm} + std::chrono::seconds{ss} + sub -
                  tz_offset;
  return std::chrono::sys_time<Dur>{
      std::chrono::duration_cast<Dur>(tp.time_since_epoch())};
}

}  // namespace detail

template <sql_bind_value T>
[[nodiscard]] inline sql_value to_sql_value(const T& val) {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::same_as<U, std::nullptr_t> ||
                std::same_as<U, std::nullopt_t>) {
    return std::monostate{};
  }
  else if constexpr (is_optional_v<U>) {
    if (!val.has_value()) {
      return std::monostate{};
    }
    return to_sql_value(*val);
  }
  else if constexpr (std::same_as<U, bool>) {
    return val;
  }
  else if constexpr (std::is_enum_v<U>) {
    using under_t = std::underlying_type_t<U>;
    if constexpr (std::is_signed_v<under_t>) {
      return static_cast<std::int64_t>(static_cast<under_t>(val));
    }
    else {
      return static_cast<std::uint64_t>(static_cast<under_t>(val));
    }
  }
  else if constexpr (std::same_as<U, char>) {
    return static_cast<std::int64_t>(static_cast<signed char>(val));
  }
  else if constexpr (orm_integral<U>) {
    if constexpr (std::is_signed_v<U>) {
      return static_cast<std::int64_t>(val);
    }
    else {
      return static_cast<std::uint64_t>(val);
    }
  }
  else if constexpr (orm_floating<U>) {
    return static_cast<double>(val);
  }
  else if constexpr (std::same_as<U, std::string> ||
                     std::same_as<U, std::string_view>) {
    return std::string(val);
  }
  else if constexpr (is_db_text_v<U>) {
    return val.value;
  }
  else if constexpr (std::same_as<U, std::chrono::year_month_day>) {
    return detail::format_iso_date(val);
  }
  else if constexpr (std::same_as<U, std::chrono::sys_days>) {
    return detail::format_iso_date(std::chrono::year_month_day{val});
  }
  else if constexpr (is_chrono_timestamp_v<U>) {
    return detail::format_iso_timestamp(val);
  }
  else if constexpr (std::same_as<U, const char*> || std::same_as<U, char*>) {
    if (val == nullptr) {
      return std::monostate{};
    }
    return std::string(val);
  }
  else if constexpr (is_char_array_v<U>) {
    return std::string(val.data(),
                       detail::bounded_cstr_len(val.data(), val.size()));
  }
  else if constexpr (is_c_char_array_v<U>) {
    return std::string(val, detail::bounded_cstr_len(val, std::extent_v<U>));
  }
  else if constexpr (std::same_as<U, blob>) {
    return val;
  }
  else if constexpr (std::same_as<U, std::vector<char>>) {
    blob out(val.size());
    std::transform(val.begin(), val.end(), out.begin(),
                   [](char c) { return static_cast<std::byte>(c); });
    return out;
  }
  else if constexpr (std::same_as<U, std::span<const std::byte>> ||
                     std::same_as<U, std::span<std::byte>>) {
    return blob(val.begin(), val.end());
  }
}

}  // namespace ormcxx

namespace refl {

template <>
inline constexpr bool is_reflect_excluded_v<ormcxx::date> = true;

template <>
inline constexpr bool is_reflect_excluded_v<ormcxx::time> = true;

template <>
inline constexpr bool is_reflect_excluded_v<ormcxx::datetime> = true;

template <>
inline constexpr bool is_reflect_excluded_v<ormcxx::timestamp> = true;

template <int Precision, int Scale>
inline constexpr bool is_reflect_excluded_v<ormcxx::decimal<Precision, Scale>> =
    true;

template <>
inline constexpr bool is_reflect_excluded_v<std::chrono::year_month_day> = true;

template <typename Dur>
inline constexpr bool is_reflect_excluded_v<
    std::chrono::time_point<std::chrono::system_clock, Dur>> = true;

}  // namespace refl
