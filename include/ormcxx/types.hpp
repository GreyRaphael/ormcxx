#pragma once

#include <algorithm>
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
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
struct decimal : detail::text_value_base<decimal<Precision, Scale>> {
  static_assert(Precision > 0, "decimal precision must be greater than 0");
  static_assert(Scale >= 0, "decimal scale must be greater than or equal to 0");
  static_assert(Scale <= Precision,
                "decimal scale must be less than or equal to precision");

  static constexpr int precision = Precision;
  static constexpr int scale = Scale;

  using detail::text_value_base<decimal<Precision, Scale>>::text_value_base;
};

struct connect_options {
  std::string host{"127.0.0.1"};
  std::string user{};
  std::string password{};
  std::string database{};
  std::uint16_t port{0};
  int timeout_seconds{5};
  std::string charset{"utf8mb4"};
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
    is_db_text_v<T>;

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

}  // namespace refl
