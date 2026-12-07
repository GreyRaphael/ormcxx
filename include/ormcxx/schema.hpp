#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "ormcxx/types.hpp"
#include "refl/refl.hpp"

namespace ormcxx {

inline namespace attrs {

struct primary_key_t : refl::attr_tag {};
inline constexpr primary_key_t primary_key{};

struct auto_increment_t : refl::attr_tag {};
inline constexpr auto_increment_t auto_increment{};

struct not_null_t : refl::attr_tag {};
inline constexpr not_null_t not_null{};

struct unique_t : refl::attr_tag {};
inline constexpr unique_t unique{};

template <std::size_t N>
struct varchar_t : refl::attr_tag {
  static_assert(N > 0, "varchar length must be greater than 0");
  static constexpr std::size_t length = N;
};

template <std::size_t N>
inline constexpr varchar_t<N> varchar{};

template <refl::fixed_string Value>
struct default_val_t : refl::attr_tag {
  static_assert(!Value.empty(), "default_val cannot be empty");
  static constexpr std::string_view value = Value.view();
};

template <refl::fixed_string Value>
inline constexpr default_val_t<Value> default_val{};

using ::refl::alias;
using ::refl::skip;

}  // namespace attrs

template <typename T>
struct is_varchar_attr : std::false_type {};

template <std::size_t N>
struct is_varchar_attr<varchar_t<N>> : std::true_type {};

template <typename T>
struct is_default_val_attr : std::false_type {};

template <refl::fixed_string Value>
struct is_default_val_attr<default_val_t<Value>> : std::true_type {};

template <typename T>
concept entity_type = refl::reflectable<std::remove_cvref_t<T>>;

namespace detail {

template <template <typename> class Pred, typename Tuple>
struct count_attrs_if : std::integral_constant<std::size_t, 0> {};

template <template <typename> class Pred, typename... Ts>
struct count_attrs_if<Pred, std::tuple<Ts...>>
    : std::integral_constant<
          std::size_t,
          (std::size_t{0} + ... +
           (Pred<std::remove_cvref_t<Ts>>::value ? std::size_t{1}
                                                 : std::size_t{0}))> {};

template <typename Meta, std::size_t... Is>
consteval bool has_unique_column_names(std::index_sequence<Is...>) noexcept {
  constexpr std::size_t N = sizeof...(Is);
  const auto& names = Meta::names;
  for (std::size_t i = 0; i < N; ++i) {
    if (names[i].empty()) {
      return false;
    }
    for (std::size_t j = i + 1; j < N; ++j) {
      if (names[i] == names[j]) {
        return false;
      }
    }
  }
  return true;
}

template <std::size_t N>
consteval std::size_t count_flags(const std::array<bool, N>& flags) noexcept {
  std::size_t cnt = 0;
  for (bool v : flags) {
    if (v) {
      ++cnt;
    }
  }
  return cnt;
}

template <std::size_t N, std::size_t OutN>
consteval std::array<std::size_t, OutN> collect_flagged_indices(
    const std::array<bool, N>& flags) noexcept {
  std::array<std::size_t, OutN> res{};
  std::size_t pos = 0;
  for (std::size_t i = 0; i < N; ++i) {
    if (flags[i]) {
      res[pos++] = i;
    }
  }
  return res;
}

}  // namespace detail

template <entity_type T>
struct entity_meta {
  using type = std::remove_cvref_t<T>;
  using meta_t = refl::meta<type>;

  static constexpr std::size_t column_count = meta_t::count;
  static_assert(column_count > 0,
                "entity struct must have at least one active column");
  static_assert(detail::has_unique_column_names<meta_t>(
                    std::make_index_sequence<column_count>{}),
                "entity struct has empty or duplicate column names");

  [[nodiscard]] static consteval std::string_view table_name() noexcept {
    return meta_t::struct_name();
  }

  static constexpr std::array<std::string_view, column_count> column_names =
      meta_t::names;

  template <std::size_t I>
  struct column_meta {
    static_assert(I < column_count, "column index out of range");
    using field_info = typename meta_t::template field_info<I>;
    using value_type = typename field_info::value_type;
    using attrs_type = typename field_info::attrs_type;

    static_assert(sql_scalar<value_type>,
                  "entity field type is not a supported SQL column type");

    static constexpr std::size_t index = I;
    static constexpr std::string_view name = field_info::name;
    static constexpr bool is_nullable = is_optional_v<value_type>;
    static constexpr bool is_auto_increment =
        field_info::template has_attr<auto_increment_t>;
    static constexpr bool is_primary_key =
        field_info::template has_attr<primary_key_t> || is_auto_increment;
    static constexpr bool is_not_null =
        field_info::template has_attr<not_null_t> || is_primary_key;
    static constexpr bool is_unique = field_info::template has_attr<unique_t>;

    static constexpr std::size_t varchar_attr_count =
        detail::count_attrs_if<is_varchar_attr, attrs_type>::value;
    static_assert(varchar_attr_count <= 1,
                  "duplicate ormcxx::varchar attribute on field");

    static constexpr std::size_t default_attr_count =
        detail::count_attrs_if<is_default_val_attr, attrs_type>::value;
    static_assert(default_attr_count <= 1,
                  "duplicate ormcxx::default_val attribute on field");

    static constexpr bool has_varchar = (varchar_attr_count == 1);
    static constexpr bool has_default = (default_attr_count == 1);

   private:
    static consteval std::size_t compute_varchar_len() noexcept {
      if constexpr (has_varchar) {
        using attr_t = std::remove_cvref_t<
            decltype(field_info::template get_attr_if<is_varchar_attr>())>;
        return attr_t::length;
      }
      else {
        return 0;
      }
    }

    static consteval std::string_view compute_default_val() noexcept {
      if constexpr (has_default) {
        using attr_t = std::remove_cvref_t<
            decltype(field_info::template get_attr_if<is_default_val_attr>())>;
        return attr_t::value;
      }
      else {
        return {};
      }
    }

   public:
    static constexpr std::size_t varchar_length = compute_varchar_len();
    static constexpr std::string_view default_value = compute_default_val();
    static constexpr bool skip_on_insert = is_auto_increment;

    static_assert(
        !is_auto_increment ||
            (!is_nullable && orm_integral<unwrap_optional_t<value_type>> &&
             !std::is_enum_v<unwrap_optional_t<value_type>>),
        "auto_increment field must be a non-optional integer type");
    static_assert(!is_auto_increment || !has_default,
                  "auto_increment field cannot also specify default_val");
    static_assert(
        !field_info::template has_attr<not_null_t> || !is_nullable,
        "std::optional field cannot be marked ormcxx::not_null");
    static_assert(
        !field_info::template has_attr<primary_key_t> || !is_nullable,
        "primary_key field cannot be std::optional");
    static_assert(
        !has_varchar ||
            std::same_as<unwrap_optional_t<value_type>, std::string> ||
            is_char_array_v<unwrap_optional_t<value_type>>,
        "varchar<N> can only be applied to std::string or std::array<char, M>");
  };

 private:
  template <std::size_t... Is>
  static consteval std::array<bool, column_count> compute_pk_flags(
      std::index_sequence<Is...>) noexcept {
    return {column_meta<Is>::is_primary_key...};
  }

  template <std::size_t... Is>
  static consteval std::array<bool, column_count> compute_auto_flags(
      std::index_sequence<Is...>) noexcept {
    return {column_meta<Is>::is_auto_increment...};
  }

  template <std::size_t... Is>
  static consteval std::array<bool, column_count> compute_insert_flags(
      std::index_sequence<Is...>) noexcept {
    return {!column_meta<Is>::skip_on_insert...};
  }

  template <std::size_t... Is>
  static consteval std::array<bool, column_count> compute_non_pk_flags(
      std::index_sequence<Is...>) noexcept {
    return {!column_meta<Is>::is_primary_key...};
  }

  static constexpr auto pk_flags =
      compute_pk_flags(std::make_index_sequence<column_count>{});
  static constexpr auto auto_flags =
      compute_auto_flags(std::make_index_sequence<column_count>{});
  static constexpr auto insert_flags =
      compute_insert_flags(std::make_index_sequence<column_count>{});
  static constexpr auto non_pk_flags =
      compute_non_pk_flags(std::make_index_sequence<column_count>{});

 public:
  static constexpr std::size_t primary_key_count = detail::count_flags(pk_flags);
  static constexpr std::size_t auto_increment_count =
      detail::count_flags(auto_flags);
  static_assert(auto_increment_count <= 1,
                "entity can have at most one auto_increment field");
  static_assert(auto_increment_count == 0 || primary_key_count == 1,
                "auto_increment cannot be combined with composite primary_key");

  static constexpr bool has_primary_key = (primary_key_count > 0);
  static constexpr bool has_auto_increment = (auto_increment_count == 1);

  static constexpr std::array<std::size_t, primary_key_count>
      primary_key_indices =
          detail::collect_flagged_indices<column_count, primary_key_count>(
              pk_flags);

  static constexpr std::size_t auto_increment_index = []() consteval {
    for (std::size_t i = 0; i < column_count; ++i) {
      if (auto_flags[i]) {
        return i;
      }
    }
    return column_count;
  }();

  static constexpr std::size_t insert_column_count =
      detail::count_flags(insert_flags);
  static constexpr std::array<std::size_t, insert_column_count>
      insert_column_indices =
          detail::collect_flagged_indices<column_count, insert_column_count>(
              insert_flags);

  static constexpr std::size_t non_pk_column_count =
      detail::count_flags(non_pk_flags);
  static constexpr std::array<std::size_t, non_pk_column_count>
      non_pk_column_indices =
          detail::collect_flagged_indices<column_count, non_pk_column_count>(
              non_pk_flags);

  template <auto MemberPtr>
  [[nodiscard]] static consteval std::size_t column_index() noexcept {
    return refl::index_of<type, MemberPtr>();
  }
};

}  // namespace ormcxx
