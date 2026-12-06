#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "ormcxx/dialect.hpp"
#include "ormcxx/error.hpp"
#include "ormcxx/expected.hpp"
#include "ormcxx/schema.hpp"
#include "ormcxx/types.hpp"
#include "refl/refl.hpp"

namespace ormcxx {

struct built_sql {
  std::string sql{};
  std::vector<sql_value> params{};
};

struct prepared_template {
  std::string sql{};
  std::vector<std::optional<sql_value>> slots{};
};

struct param_t {};
inline constexpr param_t param{};

template <sql_bind_value T>
struct arg_t {
  using value_type = std::remove_cvref_t<T>;
};

template <sql_bind_value T>
inline constexpr arg_t<T> arg{};

struct asc_t {};
struct desc_t {};
inline constexpr asc_t asc{};
inline constexpr desc_t desc{};

template <typename... Ts>
struct table_list {};

struct sort_term {
  std::string_view table{};
  std::string_view name{};
  bool descending{false};
};

template <typename OwnerT>
struct typed_sort_term {
  using owner_type = OwnerT;
  sort_term term{};
};

struct expr {
  enum class token_kind { raw, ident, param };

  struct token {
    token_kind kind{token_kind::raw};
    std::string text{};
    std::string ident_col{};
    std::optional<sql_value> value{};
  };

  std::vector<token> tokens{};

  [[nodiscard]] bool empty() const noexcept { return tokens.empty(); }

  static expr make_raw(std::string text) {
    expr e;
    e.tokens.push_back(token{token_kind::raw, std::move(text), {}, std::nullopt});
    return e;
  }

  static expr make_ident(std::string_view table, std::string_view col) {
    expr e;
    e.tokens.push_back(
        token{token_kind::ident, std::string(table), std::string(col), std::nullopt});
    return e;
  }

  static expr make_param(sql_value val) {
    expr e;
    e.tokens.push_back(token{token_kind::param, {}, {}, std::move(val)});
    return e;
  }

  static expr make_deferred_param() {
    expr e;
    e.tokens.push_back(token{token_kind::param, {}, {}, std::nullopt});
    return e;
  }

  void append(const expr& other) {
    tokens.insert(tokens.end(), other.tokens.begin(), other.tokens.end());
  }

  void append_raw(std::string text) {
    tokens.push_back(token{token_kind::raw, std::move(text), {}, std::nullopt});
  }

  void append_ident(std::string_view table, std::string_view col) {
    tokens.push_back(
        token{token_kind::ident, std::string(table), std::string(col), std::nullopt});
  }

  void append_param(sql_value val) {
    tokens.push_back(token{token_kind::param, {}, {}, std::move(val)});
  }

  [[nodiscard]] expected<void, error> render(
      std::string& out, std::vector<sql_value>& params, dialect_kind d,
      std::size_t& param_index, const std::vector<sql_value>& extra_args,
      std::size_t& extra_pos, bool qualify_ident = true) const {
    for (const auto& tok : tokens) {
      switch (tok.kind) {
        case token_kind::raw:
          out.append(tok.text);
          break;
        case token_kind::ident:
          if (qualify_ident && !tok.text.empty()) {
            out.append(quote_qualified_ident(d, tok.text, tok.ident_col));
          }
          else {
            out.append(quote_ident(d, tok.ident_col));
          }
          break;
        case token_kind::param:
          append_placeholder(out, d, ++param_index);
          if (tok.value.has_value()) {
            params.push_back(*tok.value);
          }
          else {
            if (extra_pos >= extra_args.size()) {
              return make_error(errc::invalid_argument,
                                "too few arguments bound to parameterized query");
            }
            params.push_back(extra_args[extra_pos++]);
          }
          break;
      }
    }
    return {};
  }

  void render_template(std::string& out,
                       std::vector<std::optional<sql_value>>& slots,
                       dialect_kind d, std::size_t& param_index,
                       bool qualify_ident = true) const {
    for (const auto& tok : tokens) {
      switch (tok.kind) {
        case token_kind::raw:
          out.append(tok.text);
          break;
        case token_kind::ident:
          if (qualify_ident && !tok.text.empty()) {
            out.append(quote_qualified_ident(d, tok.text, tok.ident_col));
          }
          else {
            out.append(quote_ident(d, tok.ident_col));
          }
          break;
        case token_kind::param:
          append_placeholder(out, d, ++param_index);
          slots.push_back(tok.value);
          break;
      }
    }
  }
};

namespace detail {

template <typename T>
struct is_arg_marker : std::false_type {};

template <sql_bind_value T>
struct is_arg_marker<arg_t<T>> : std::true_type {};

template <typename T>
inline constexpr bool is_arg_marker_v =
    is_arg_marker<std::remove_cvref_t<T>>::value;

template <typename T, typename List>
struct table_list_contains : std::false_type {};

template <typename T, typename... Ts>
struct table_list_contains<T, table_list<Ts...>>
    : std::bool_constant<(std::same_as<std::remove_cvref_t<T>,
                                       std::remove_cvref_t<Ts>> ||
                          ...)> {};

template <typename T, typename List>
inline constexpr bool table_list_contains_v =
    table_list_contains<std::remove_cvref_t<T>, List>::value;

template <typename Sub, typename Super>
struct table_list_is_subset : std::false_type {};

template <typename... Ts, typename Super>
struct table_list_is_subset<table_list<Ts...>, Super>
    : std::bool_constant<(table_list_contains_v<Ts, Super> && ...)> {};

template <typename Sub, typename Super>
inline constexpr bool table_list_is_subset_v =
    table_list_is_subset<Sub, Super>::value;

template <typename L1, typename L2>
struct table_list_merge;

template <typename L1>
struct table_list_merge<L1, table_list<>> {
  using type = L1;
};

template <typename... L1s, typename Head, typename... Tail>
struct table_list_merge<table_list<L1s...>, table_list<Head, Tail...>> {
  using next_l1 = std::conditional_t<
      table_list_contains_v<Head, table_list<L1s...>>, table_list<L1s...>,
      table_list<L1s..., std::remove_cvref_t<Head>>>;
  using type = typename table_list_merge<next_l1, table_list<Tail...>>::type;
};

template <typename L1, typename L2>
using table_list_merge_t = typename table_list_merge<L1, L2>::type;

template <typename T1, typename T2>
using tuple_cat_t =
    decltype(std::tuple_cat(std::declval<T1>(), std::declval<T2>()));

template <typename Tables = table_list<>, typename Params = std::tuple<>>
struct typed_expr_holder;

template <typename ColValueT, typename ArgT>
consteval bool is_sql_comparable_scalar() noexcept {
  using C = unwrap_optional_t<ColValueT>;
  using RawA = std::remove_cvref_t<ArgT>;
  if constexpr (std::same_as<RawA, param_t>) {
    return true;
  }
  else if constexpr (is_arg_marker_v<RawA>) {
    using V = typename RawA::value_type;
    if constexpr (is_optional_v<V> || std::same_as<V, std::nullopt_t> ||
                  std::same_as<V, std::nullptr_t>) {
      return is_optional_v<ColValueT>;
    }
    else {
      return is_sql_comparable_scalar<ColValueT, V>();
    }
  }
  else {
    using A = unwrap_optional_t<RawA>;
    if constexpr (std::same_as<C, bool>) {
      return std::same_as<A, bool>;
    }
    else if constexpr (std::is_enum_v<C>) {
      return std::same_as<A, C>;
    }
    else if constexpr (orm_integral<C> || orm_floating<C>) {
      return orm_integral<A> || orm_floating<A>;
    }
    else if constexpr (std::same_as<C, std::string> ||
                       std::same_as<C, std::string_view> ||
                       std::same_as<C, const char*> ||
                       std::same_as<C, char*> || is_char_array_v<C> ||
                       is_c_char_array_v<C>) {
      return std::same_as<A, std::string> ||
             std::same_as<A, std::string_view> ||
             std::same_as<A, const char*> || std::same_as<A, char*> ||
             is_char_array_v<A> || is_c_char_array_v<A>;
    }
    else if constexpr (is_chrono_date_v<C> || std::same_as<C, date>) {
      return is_chrono_date_v<A> || std::same_as<A, date> ||
             std::same_as<A, std::string> ||
             std::same_as<A, std::string_view> ||
             std::same_as<A, const char*> || std::same_as<A, char*> ||
             is_c_char_array_v<A>;
    }
    else if constexpr (is_chrono_timestamp_v<C> ||
                       std::same_as<C, datetime> ||
                       std::same_as<C, timestamp>) {
      return is_chrono_timestamp_v<A> || std::same_as<A, datetime> ||
             std::same_as<A, timestamp> || std::same_as<A, std::string> ||
             std::same_as<A, std::string_view> ||
             std::same_as<A, const char*> || std::same_as<A, char*> ||
             is_c_char_array_v<A>;
    }
    else if constexpr (is_db_text_v<C>) {
      return std::same_as<A, C> || std::same_as<A, std::string> ||
             std::same_as<A, std::string_view> ||
             std::same_as<A, const char*> || std::same_as<A, char*> ||
             is_c_char_array_v<A>;
    }
    else {
      return false;
    }
  }
}

template <typename ColValueT, typename ArgT>
consteval bool is_sql_assignable_scalar() noexcept {
  using C = unwrap_optional_t<ColValueT>;
  using RawA = std::remove_cvref_t<ArgT>;
  if constexpr (is_arg_marker_v<RawA>) {
    using V = typename RawA::value_type;
    if constexpr (is_optional_v<V>) {
      return is_optional_v<ColValueT> &&
             is_sql_assignable_scalar<ColValueT, unwrap_optional_t<V>>();
    }
    else {
      return is_sql_assignable_scalar<ColValueT, V>();
    }
  }
  else if constexpr (is_blob_v<C>) {
    using A = unwrap_optional_t<RawA>;
    return std::same_as<RawA, param_t> || is_blob_v<A> ||
           std::same_as<A, std::span<const std::byte>> ||
           std::same_as<A, std::span<std::byte>>;
  }
  else {
    return is_sql_comparable_scalar<ColValueT, ArgT>();
  }
}

template <typename ColValueT, typename ArgT>
concept sql_comparable = is_sql_comparable_scalar<ColValueT, ArgT>();

template <typename ColValueT, typename ArgT>
concept sql_assignable = is_sql_assignable_scalar<ColValueT, ArgT>();

template <typename ParamSlotT, typename ArgT>
consteval bool arg_matches_slot() noexcept {
  using P = std::remove_cvref_t<ParamSlotT>;
  using A = std::remove_cvref_t<ArgT>;
  if constexpr (is_arg_marker_v<A> || std::same_as<A, param_t>) {
    return false;
  }
  else if constexpr (is_optional_v<P> &&
                     (std::same_as<A, std::nullopt_t> ||
                      std::same_as<A, std::nullptr_t>)) {
    return true;
  }
  else {
    return is_sql_assignable_scalar<P, A>();
  }
}

template <typename ParamsTuple, typename ArgsTuple, std::size_t... Is>
consteval bool args_match_params_impl(std::index_sequence<Is...>) noexcept {
  return (arg_matches_slot<std::tuple_element_t<Is, ParamsTuple>,
                           std::tuple_element_t<Is, ArgsTuple>>() &&
          ...);
}

template <typename ParamsTuple, typename... Args>
consteval bool args_match_params() noexcept {
  if constexpr (sizeof...(Args) != std::tuple_size_v<ParamsTuple>) {
    return false;
  }
  else {
    return args_match_params_impl<ParamsTuple, std::tuple<Args...>>(
        std::make_index_sequence<sizeof...(Args)>{});
  }
}

template <typename ColValueT, typename ValT>
struct deferred_param_tuple {
  using type = std::tuple<>;
};

template <typename ColValueT>
struct deferred_param_tuple<ColValueT, param_t> {
  using type = std::tuple<unwrap_optional_t<ColValueT>>;
};

template <typename ColValueT, typename ArgValT>
struct deferred_param_tuple<ColValueT, arg_t<ArgValT>> {
  using type = std::tuple<std::remove_cvref_t<ArgValT>>;
};

template <typename ColValueT, typename ValT>
using deferred_param_tuple_t =
    typename deferred_param_tuple<ColValueT, std::remove_cvref_t<ValT>>::type;

template <typename L, typename R>
consteval bool are_columns_comparable() noexcept {
  using A = unwrap_optional_t<L>;
  using B = unwrap_optional_t<R>;
  if constexpr (std::same_as<A, bool> && std::same_as<B, bool>) {
    return true;
  }
  else if constexpr (std::is_enum_v<A> && std::is_enum_v<B>) {
    return std::same_as<A, B>;
  }
  else if constexpr ((orm_integral<A> || orm_floating<A>) &&
                     (orm_integral<B> || orm_floating<B>)) {
    return true;
  }
  else if constexpr ((std::same_as<A, std::string> || is_char_array_v<A>) &&
                     (std::same_as<B, std::string> || is_char_array_v<B>)) {
    return true;
  }
  else if constexpr ((is_chrono_date_v<A> || std::same_as<A, date>) &&
                     (is_chrono_date_v<B> || std::same_as<B, date>)) {
    return true;
  }
  else if constexpr ((is_chrono_timestamp_v<A> || std::same_as<A, datetime> ||
                      std::same_as<A, timestamp>) &&
                     (is_chrono_timestamp_v<B> || std::same_as<B, datetime> ||
                      std::same_as<B, timestamp>)) {
    return true;
  }
  else if constexpr (is_db_text_v<A> && is_db_text_v<B>) {
    return std::same_as<A, B>;
  }
  else {
    return false;
  }
}

template <typename T>
concept in_condition_range =
    std::ranges::input_range<std::remove_cvref_t<T>> &&
    !std::same_as<std::remove_cvref_t<T>, std::string> &&
    !std::same_as<std::remove_cvref_t<T>, std::string_view> &&
    !is_char_array_v<T> &&
    !is_c_char_array_v<T> &&
    !is_blob_v<T>;

template <typename T>
inline constexpr bool is_string_column_v =
    std::same_as<unwrap_optional_t<T>, std::string> ||
    is_char_array_v<unwrap_optional_t<T>>;

template <typename T>
struct sum_result {
  using base = unwrap_optional_t<T>;
  using type = std::conditional_t<orm_floating<base>, double, std::int64_t>;
};

template <typename T>
using sum_result_t = typename sum_result<T>::type;

template <typename T>
struct is_column : std::false_type {};

template <typename T>
struct is_agg_col : std::false_type {};

template <typename T>
struct is_typed_expr : std::false_type {};

[[nodiscard]] inline expr make_cmp_expr(std::string_view lhs_table,
                                        std::string_view lhs_col,
                                        std::string_view op,
                                        const param_t&) {
  expr e;
  e.append_raw("(");
  e.append_ident(lhs_table, lhs_col);
  e.append_raw(std::string(op));
  e.tokens.push_back(expr::token{expr::token_kind::param, {}, {}, std::nullopt});
  e.append_raw(")");
  return e;
}

template <sql_bind_value Val>
[[nodiscard]] inline expr make_cmp_expr(std::string_view lhs_table,
                                        std::string_view lhs_col,
                                        std::string_view op,
                                        const arg_t<Val>&) {
  return make_cmp_expr(lhs_table, lhs_col, op, param);
}

template <sql_bind_value Val>
[[nodiscard]] inline expr make_cmp_expr(std::string_view lhs_table,
                                        std::string_view lhs_col,
                                        std::string_view op,
                                        const Val& val) {
  expr e;
  e.append_raw("(");
  e.append_ident(lhs_table, lhs_col);
  e.append_raw(std::string(op));
  e.append_param(to_sql_value(val));
  e.append_raw(")");
  return e;
}

[[nodiscard]] inline expr make_col_cmp_expr(std::string_view t1,
                                            std::string_view c1,
                                            std::string_view op,
                                            std::string_view t2,
                                            std::string_view c2) {
  expr e;
  e.append_raw("(");
  e.append_ident(t1, c1);
  e.append_raw(std::string(op));
  e.append_ident(t2, c2);
  e.append_raw(")");
  return e;
}

}  // namespace detail

template <typename Tables = table_list<>, typename Params = std::tuple<>>
struct typed_expr {
  using tables_type = Tables;
  using params_type = Params;
  expr raw{};
};

namespace detail {

template <typename Tables, typename Params>
struct is_typed_expr<typed_expr<Tables, Params>> : std::true_type {};

}  // namespace detail

template <typename T>
concept sql_condition = detail::is_typed_expr<std::remove_cvref_t<T>>::value;

template <typename Cond, typename Tables>
concept scoped_condition =
    sql_condition<Cond> &&
    detail::table_list_is_subset_v<
        typename std::remove_cvref_t<Cond>::tables_type, Tables>;

template <typename ParamsTuple, typename... Args>
concept matching_params = detail::args_match_params<ParamsTuple, Args...>();

template <typename T1, typename P1, typename T2, typename P2>
[[nodiscard]] inline auto operator&&(typed_expr<T1, P1> lhs,
                                     typed_expr<T2, P2> rhs) {
  expr out;
  out.tokens.reserve(lhs.raw.tokens.size() + rhs.raw.tokens.size() + 3);
  out.append_raw("(");
  out.append(lhs.raw);
  out.append_raw(" AND ");
  out.append(rhs.raw);
  out.append_raw(")");
  return typed_expr<detail::table_list_merge_t<T1, T2>,
                    detail::tuple_cat_t<P1, P2>>{std::move(out)};
}

template <typename T1, typename P1, typename T2, typename P2>
[[nodiscard]] inline auto operator||(typed_expr<T1, P1> lhs,
                                     typed_expr<T2, P2> rhs) {
  expr out;
  out.tokens.reserve(lhs.raw.tokens.size() + rhs.raw.tokens.size() + 3);
  out.append_raw("(");
  out.append(lhs.raw);
  out.append_raw(" OR ");
  out.append(rhs.raw);
  out.append_raw(")");
  return typed_expr<detail::table_list_merge_t<T1, T2>,
                    detail::tuple_cat_t<P1, P2>>{std::move(out)};
}

template <typename T, typename P>
[[nodiscard]] inline auto operator!(const typed_expr<T, P>& inner) {
  expr out;
  out.tokens.reserve(inner.raw.tokens.size() + 2);
  out.append_raw("(NOT ");
  out.append(inner.raw);
  out.append_raw(")");
  return typed_expr<T, P>{std::move(out)};
}

template <typename OwnerT, typename ValueT>
struct column {
  using owner_type = OwnerT;
  using value_type = ValueT;

  std::string_view table{};
  std::string_view name{};

  [[nodiscard]] constexpr typed_sort_term<OwnerT> asc() const noexcept {
    return {{table, name, false}};
  }

  [[nodiscard]] constexpr typed_sort_term<OwnerT> desc() const noexcept {
    return {{table, name, true}};
  }

  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> is_null() const {
    expr e;
    e.append_raw("(");
    e.append_ident(table, name);
    e.append_raw(" IS NULL)");
    return {std::move(e)};
  }

  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> is_not_null()
      const {
    expr e;
    e.append_raw("(");
    e.append_ident(table, name);
    e.append_raw(" IS NOT NULL)");
    return {std::move(e)};
  }

  [[nodiscard]] typed_expr<table_list<OwnerT>,
                           std::tuple<unwrap_optional_t<ValueT>>>
  param() const {
    return {detail::make_cmp_expr(table, name, " = ", ormcxx::param)};
  }

  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> like(
      std::string_view pattern) const
    requires detail::is_string_column_v<ValueT>
  {
    return {detail::make_cmp_expr(table, name, " LIKE ", pattern)};
  }

  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<std::string>> like(
      param_t) const
    requires detail::is_string_column_v<ValueT>
  {
    return {detail::make_cmp_expr(table, name, " LIKE ", ormcxx::param)};
  }

  template <sql_bind_value ValT>
    requires detail::sql_comparable<ValueT, ValT>
  [[nodiscard]] typed_expr<table_list<OwnerT>,
                           std::tuple<std::remove_cvref_t<ValT>>>
  like(arg_t<ValT>) const
    requires detail::is_string_column_v<ValueT>
  {
    return {detail::make_cmp_expr(table, name, " LIKE ", ormcxx::param)};
  }

  template <typename L, typename R>
    requires detail::sql_comparable<ValueT, L> &&
             detail::sql_comparable<ValueT, R> &&
             (!std::same_as<std::remove_cvref_t<L>, param_t>) &&
             (!std::same_as<std::remove_cvref_t<R>, param_t>) &&
             (!detail::is_arg_marker_v<L>) &&
             (!detail::is_arg_marker_v<R>)
  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> between(
      const L& low, const R& high) const {
    expr e;
    e.append_raw("(");
    e.append_ident(table, name);
    e.append_raw(" BETWEEN ");
    e.append_param(to_sql_value(low));
    e.append_raw(" AND ");
    e.append_param(to_sql_value(high));
    e.append_raw(")");
    return {std::move(e)};
  }

  template <detail::in_condition_range Range>
    requires detail::sql_comparable<ValueT, std::ranges::range_value_t<Range>>
  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> in(
      const Range& range) const {
    return {in_range_impl(false, range)};
  }

  template <typename Elem>
    requires detail::sql_comparable<ValueT, Elem>
  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> in(
      std::initializer_list<Elem> list) const {
    return {in_range_impl(false, list)};
  }

  template <typename... Args>
    requires(sizeof...(Args) > 0 &&
             ((!detail::in_condition_range<Args> &&
               detail::sql_comparable<ValueT, Args> &&
               !std::same_as<std::remove_cvref_t<Args>, param_t> &&
               !detail::is_arg_marker_v<Args>)&&...))
  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> in(
      const Args&... args) const {
    return {in_pack_impl(false, args...)};
  }

  template <detail::in_condition_range Range>
    requires detail::sql_comparable<ValueT, std::ranges::range_value_t<Range>>
  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> not_in(
      const Range& range) const {
    return {in_range_impl(true, range)};
  }

  template <typename Elem>
    requires detail::sql_comparable<ValueT, Elem>
  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> not_in(
      std::initializer_list<Elem> list) const {
    return {in_range_impl(true, list)};
  }

  template <typename... Args>
    requires(sizeof...(Args) > 0 &&
             ((!detail::in_condition_range<Args> &&
               detail::sql_comparable<ValueT, Args> &&
               !std::same_as<std::remove_cvref_t<Args>, param_t> &&
               !detail::is_arg_marker_v<Args>)&&...))
  [[nodiscard]] typed_expr<table_list<OwnerT>, std::tuple<>> not_in(
      const Args&... args) const {
    return {in_pack_impl(true, args...)};
  }

 private:
  template <typename Range>
  [[nodiscard]] expr in_range_impl(bool negate, const Range& range) const {
    expr e;
    std::size_t count = 0;
    for (const auto& item : range) {
      if (count == 0) {
        e.append_raw("(");
        e.append_ident(table, name);
        e.append_raw(negate ? " NOT IN (" : " IN (");
      }
      else {
        e.append_raw(", ");
      }
      e.append_param(to_sql_value(item));
      ++count;
    }
    if (count == 0) {
      return expr::make_raw(negate ? "(1 = 1)" : "(1 = 0)");
    }
    e.append_raw("))");
    return e;
  }

  template <typename... Args>
  [[nodiscard]] expr in_pack_impl(bool negate, const Args&... args) const {
    expr e;
    e.append_raw("(");
    e.append_ident(table, name);
    e.append_raw(negate ? " NOT IN (" : " IN (");
    bool first = true;
    (
        [&](const auto& arg) {
          if (!first) {
            e.append_raw(", ");
          }
          first = false;
          e.append_param(to_sql_value(arg));
        }(args),
        ...);
    e.append_raw("))");
    return e;
  }
};

namespace detail {

template <typename OwnerT, typename ValueT>
struct is_column<column<OwnerT, ValueT>> : std::true_type {};

template <auto MemberPtr>
  requires std::is_member_object_pointer_v<
               std::remove_cvref_t<decltype(MemberPtr)>>
[[nodiscard]] consteval auto make_column_obj() noexcept {
  using ptr_t = std::remove_cvref_t<decltype(MemberPtr)>;
  using owner_t = typename refl::member_ptr_traits<ptr_t>::owner_type;
  static_assert(entity_type<owner_t>,
                "owner type of member pointer is not a reflectable entity");
  using meta_t = entity_meta<owner_t>;
  constexpr std::size_t idx = meta_t::template column_index<MemberPtr>();
  using col_val_t = typename meta_t::template column_meta<idx>::value_type;
  return column<owner_t, col_val_t>{meta_t::table_name(),
                                    meta_t::column_names[idx]};
}

}  // namespace detail

template <auto MemberPtr>
  requires std::is_member_object_pointer_v<
               std::remove_cvref_t<decltype(MemberPtr)>>
inline constexpr auto col = detail::make_column_obj<MemberPtr>();

template <auto MemberPtr>
  requires std::is_member_object_pointer_v<
               std::remove_cvref_t<decltype(MemberPtr)>>
struct field_assign {
  using ptr_t = std::remove_cvref_t<decltype(MemberPtr)>;
  using owner_type = typename refl::member_ptr_traits<ptr_t>::owner_type;
  static constexpr auto member_ptr = MemberPtr;
  sql_value value{};
};

template <auto MemberPtr, typename ValT>
  requires std::is_member_object_pointer_v<
               std::remove_cvref_t<decltype(MemberPtr)>>
[[nodiscard]] inline field_assign<MemberPtr> set(const ValT& val) {
  using assign_t = field_assign<MemberPtr>;
  using owner_t = typename assign_t::owner_type;
  static_assert(entity_type<owner_t>,
                "owner type of member pointer is not a reflectable entity");
  using meta_t = entity_meta<owner_t>;
  constexpr std::size_t idx = meta_t::template column_index<MemberPtr>();
  using col_val_t = typename meta_t::template column_meta<idx>::value_type;
  if constexpr (std::same_as<std::remove_cvref_t<ValT>, std::nullopt_t> ||
                std::same_as<std::remove_cvref_t<ValT>, std::nullptr_t>) {
    static_assert(is_optional_v<col_val_t>,
                  "nullopt/nullptr can only be assigned to std::optional field");
    return assign_t{std::monostate{}};
  }
  else {
    static_assert(detail::is_sql_assignable_scalar<col_val_t, ValT>() &&
                      !std::same_as<std::remove_cvref_t<ValT>, param_t> &&
                      !detail::is_arg_marker_v<ValT>,
                  "assigned value type is not compatible with column type");
    return assign_t{to_sql_value(val)};
  }
}

template <typename Owner, typename M, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<table_list<Owner>,
                                detail::deferred_param_tuple_t<M, Val>>
operator==(column<Owner, M> c, const Val& v) {
  return {detail::make_cmp_expr(c.table, c.name, " = ", v)};
}

template <typename Owner, typename M, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<table_list<Owner>,
                                detail::deferred_param_tuple_t<M, Val>>
operator!=(column<Owner, M> c, const Val& v) {
  return {detail::make_cmp_expr(c.table, c.name, " != ", v)};
}

template <typename Owner, typename M, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<table_list<Owner>,
                                detail::deferred_param_tuple_t<M, Val>>
operator<(column<Owner, M> c, const Val& v) {
  return {detail::make_cmp_expr(c.table, c.name, " < ", v)};
}

template <typename Owner, typename M, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<table_list<Owner>,
                                detail::deferred_param_tuple_t<M, Val>>
operator<=(column<Owner, M> c, const Val& v) {
  return {detail::make_cmp_expr(c.table, c.name, " <= ", v)};
}

template <typename Owner, typename M, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<table_list<Owner>,
                                detail::deferred_param_tuple_t<M, Val>>
operator>(column<Owner, M> c, const Val& v) {
  return {detail::make_cmp_expr(c.table, c.name, " > ", v)};
}

template <typename Owner, typename M, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<table_list<Owner>,
                                detail::deferred_param_tuple_t<M, Val>>
operator>=(column<Owner, M> c, const Val& v) {
  return {detail::make_cmp_expr(c.table, c.name, " >= ", v)};
}

template <typename O1, typename M1, typename O2, typename M2>
  requires(detail::are_columns_comparable<M1, M2>())
[[nodiscard]] inline typed_expr<detail::table_list_merge_t<table_list<O1>, table_list<O2>>,
                                std::tuple<>>
operator==(column<O1, M1> a, column<O2, M2> b) {
  return {detail::make_col_cmp_expr(a.table, a.name, " = ", b.table, b.name)};
}

template <typename O1, typename M1, typename O2, typename M2>
  requires(detail::are_columns_comparable<M1, M2>())
[[nodiscard]] inline typed_expr<detail::table_list_merge_t<table_list<O1>, table_list<O2>>,
                                std::tuple<>>
operator!=(column<O1, M1> a, column<O2, M2> b) {
  return {detail::make_col_cmp_expr(a.table, a.name, " != ", b.table, b.name)};
}

template <typename O1, typename M1, typename O2, typename M2>
  requires(detail::are_columns_comparable<M1, M2>())
[[nodiscard]] inline typed_expr<detail::table_list_merge_t<table_list<O1>, table_list<O2>>,
                                std::tuple<>>
operator<(column<O1, M1> a, column<O2, M2> b) {
  return {detail::make_col_cmp_expr(a.table, a.name, " < ", b.table, b.name)};
}

template <typename O1, typename M1, typename O2, typename M2>
  requires(detail::are_columns_comparable<M1, M2>())
[[nodiscard]] inline typed_expr<detail::table_list_merge_t<table_list<O1>, table_list<O2>>,
                                std::tuple<>>
operator<=(column<O1, M1> a, column<O2, M2> b) {
  return {detail::make_col_cmp_expr(a.table, a.name, " <= ", b.table, b.name)};
}

template <typename O1, typename M1, typename O2, typename M2>
  requires(detail::are_columns_comparable<M1, M2>())
[[nodiscard]] inline typed_expr<detail::table_list_merge_t<table_list<O1>, table_list<O2>>,
                                std::tuple<>>
operator>(column<O1, M1> a, column<O2, M2> b) {
  return {detail::make_col_cmp_expr(a.table, a.name, " > ", b.table, b.name)};
}

template <typename O1, typename M1, typename O2, typename M2>
  requires(detail::are_columns_comparable<M1, M2>())
[[nodiscard]] inline typed_expr<detail::table_list_merge_t<table_list<O1>, table_list<O2>>,
                                std::tuple<>>
operator>=(column<O1, M1> a, column<O2, M2> b) {
  return {detail::make_col_cmp_expr(a.table, a.name, " >= ", b.table, b.name)};
}

template <typename ValueT, typename Tables = table_list<>>
struct agg_col {
  using value_type = ValueT;
  using tables_type = Tables;
  expr projection{};
};

namespace detail {

template <typename ValueT, typename Tables>
struct is_agg_col<agg_col<ValueT, Tables>> : std::true_type {};

template <typename Proj>
struct proj_tables;

template <typename OwnerT, typename ValueT>
struct proj_tables<column<OwnerT, ValueT>> {
  using type = table_list<OwnerT>;
};

template <typename ValueT, typename Tables>
struct proj_tables<agg_col<ValueT, Tables>> {
  using type = Tables;
};

template <typename... Projs>
struct merge_proj_tables {
  using type = table_list<>;
};

template <typename First, typename... Rest>
struct merge_proj_tables<First, Rest...> {
  using type = table_list_merge_t<
      typename proj_tables<std::remove_cvref_t<First>>::type,
      typename merge_proj_tables<Rest...>::type>;
};

template <typename... Projs>
using merge_proj_tables_t = typename merge_proj_tables<Projs...>::type;

template <typename T>
struct item_owner;

template <typename OwnerT, typename ValueT>
struct item_owner<column<OwnerT, ValueT>> {
  using type = OwnerT;
};

template <typename OwnerT>
struct item_owner<typed_sort_term<OwnerT>> {
  using type = OwnerT;
};

template <typename T>
using item_owner_t = typename item_owner<std::remove_cvref_t<T>>::type;

template <typename T>
struct is_typed_sort_term : std::false_type {};

template <typename OwnerT>
struct is_typed_sort_term<typed_sort_term<OwnerT>> : std::true_type {};

[[nodiscard]] inline expr make_agg_cmp_expr(const expr& proj,
                                            std::string_view op,
                                            const param_t&) {
  expr e;
  e.append_raw("(");
  e.append(proj);
  e.append_raw(std::string(op));
  e.tokens.push_back(expr::token{expr::token_kind::param, {}, {}, std::nullopt});
  e.append_raw(")");
  return e;
}

template <sql_bind_value Val>
[[nodiscard]] inline expr make_agg_cmp_expr(const expr& proj,
                                            std::string_view op,
                                            const arg_t<Val>&) {
  return make_agg_cmp_expr(proj, op, param);
}

template <sql_bind_value Val>
[[nodiscard]] inline expr make_agg_cmp_expr(const expr& proj,
                                            std::string_view op,
                                            const Val& val) {
  expr e;
  e.append_raw("(");
  e.append(proj);
  e.append_raw(std::string(op));
  e.append_param(to_sql_value(val));
  e.append_raw(")");
  return e;
}

}  // namespace detail

template <typename M, typename Tables, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<Tables, detail::deferred_param_tuple_t<M, Val>>
operator==(const agg_col<M, Tables>& a, const Val& v) {
  return {detail::make_agg_cmp_expr(a.projection, " = ", v)};
}

template <typename M, typename Tables, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<Tables, detail::deferred_param_tuple_t<M, Val>>
operator!=(const agg_col<M, Tables>& a, const Val& v) {
  return {detail::make_agg_cmp_expr(a.projection, " != ", v)};
}

template <typename M, typename Tables, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<Tables, detail::deferred_param_tuple_t<M, Val>>
operator<(const agg_col<M, Tables>& a, const Val& v) {
  return {detail::make_agg_cmp_expr(a.projection, " < ", v)};
}

template <typename M, typename Tables, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<Tables, detail::deferred_param_tuple_t<M, Val>>
operator<=(const agg_col<M, Tables>& a, const Val& v) {
  return {detail::make_agg_cmp_expr(a.projection, " <= ", v)};
}

template <typename M, typename Tables, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<Tables, detail::deferred_param_tuple_t<M, Val>>
operator>(const agg_col<M, Tables>& a, const Val& v) {
  return {detail::make_agg_cmp_expr(a.projection, " > ", v)};
}

template <typename M, typename Tables, typename Val>
  requires detail::sql_comparable<M, Val>
[[nodiscard]] inline typed_expr<Tables, detail::deferred_param_tuple_t<M, Val>>
operator>=(const agg_col<M, Tables>& a, const Val& v) {
  return {detail::make_agg_cmp_expr(a.projection, " >= ", v)};
}

[[nodiscard]] inline agg_col<std::uint64_t, table_list<>> count() {
  return agg_col<std::uint64_t, table_list<>>{expr::make_raw("COUNT(*)")};
}

template <typename Owner, typename ValueT>
[[nodiscard]] inline agg_col<std::uint64_t, table_list<Owner>> count(
    column<Owner, ValueT> c) {
  expr e;
  e.append_raw("COUNT(");
  e.append_ident(c.table, c.name);
  e.append_raw(")");
  return agg_col<std::uint64_t, table_list<Owner>>{std::move(e)};
}

template <typename Owner, typename ValueT>
[[nodiscard]] inline agg_col<std::uint64_t, table_list<Owner>> count_distinct(
    column<Owner, ValueT> c) {
  expr e;
  e.append_raw("COUNT(DISTINCT ");
  e.append_ident(c.table, c.name);
  e.append_raw(")");
  return agg_col<std::uint64_t, table_list<Owner>>{std::move(e)};
}

template <typename Owner, typename ValueT>
  requires(orm_integral<unwrap_optional_t<ValueT>> ||
           orm_floating<unwrap_optional_t<ValueT>>)
[[nodiscard]] inline agg_col<std::optional<detail::sum_result_t<ValueT>>,
                             table_list<Owner>>
sum(column<Owner, ValueT> c) {
  expr e;
  e.append_raw("SUM(");
  e.append_ident(c.table, c.name);
  e.append_raw(")");
  return agg_col<std::optional<detail::sum_result_t<ValueT>>,
                 table_list<Owner>>{std::move(e)};
}

template <typename Owner, typename ValueT>
  requires(orm_integral<unwrap_optional_t<ValueT>> ||
           orm_floating<unwrap_optional_t<ValueT>>)
[[nodiscard]] inline agg_col<std::optional<double>, table_list<Owner>> avg(
    column<Owner, ValueT> c) {
  expr e;
  e.append_raw("AVG(");
  e.append_ident(c.table, c.name);
  e.append_raw(")");
  return agg_col<std::optional<double>, table_list<Owner>>{std::move(e)};
}

template <typename Owner, typename ValueT>
[[nodiscard]] inline agg_col<std::optional<unwrap_optional_t<ValueT>>,
                             table_list<Owner>>
min(column<Owner, ValueT> c) {
  expr e;
  e.append_raw("MIN(");
  e.append_ident(c.table, c.name);
  e.append_raw(")");
  return agg_col<std::optional<unwrap_optional_t<ValueT>>, table_list<Owner>>{
      std::move(e)};
}

template <typename Owner, typename ValueT>
[[nodiscard]] inline agg_col<std::optional<unwrap_optional_t<ValueT>>,
                             table_list<Owner>>
max(column<Owner, ValueT> c) {
  expr e;
  e.append_raw("MAX(");
  e.append_ident(c.table, c.name);
  e.append_raw(")");
  return agg_col<std::optional<unwrap_optional_t<ValueT>>, table_list<Owner>>{
      std::move(e)};
}

template <typename T>
concept select_projection =
    detail::is_column<std::remove_cvref_t<T>>::value ||
    detail::is_agg_col<std::remove_cvref_t<T>>::value;

template <typename T>
concept order_by_item =
    detail::is_column<std::remove_cvref_t<T>>::value ||
    detail::is_typed_sort_term<std::remove_cvref_t<T>>::value;

namespace detail {

template <typename Item>
[[nodiscard]] constexpr sort_term to_sort_term(const Item& item) noexcept {
  if constexpr (is_typed_sort_term<std::remove_cvref_t<Item>>::value) {
    return item.term;
  }
  else {
    return {item.table, item.name, false};
  }
}

template <typename Proj>
[[nodiscard]] inline expr projection_to_expr(const Proj& p) {
  if constexpr (is_agg_col<std::remove_cvref_t<Proj>>::value) {
    return p.projection;
  }
  else {
    return expr::make_ident(p.table, p.name);
  }
}

template <typename T>
struct single_tuple_element {
  static constexpr bool is_single = false;
  using type = void;
};

template <typename T0>
struct single_tuple_element<std::tuple<T0>> {
  static constexpr bool is_single = true;
  using type = T0;
};

[[nodiscard]] inline std::string duckdb_sequence_name(std::string_view table,
                                                      std::string_view col) {
  std::string out = "ormcxx_seq_";
  out.reserve(out.size() + table.size() + col.size() + 1);
  out.append(table).append("_").append(col);
  return out;
}

[[nodiscard]] inline std::string quote_sql_string(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 2);
  out.push_back('\'');
  for (char c : s) {
    if (c == '\'') {
      out.push_back('\'');
    }
    out.push_back(c);
  }
  out.push_back('\'');
  return out;
}

}  // namespace detail

// ============================================================================
// CRUD / DDL SQL Builders
// ============================================================================

template <entity_type T>
[[nodiscard]] inline std::string build_create_table_sql(
    dialect_kind d, bool if_not_exists = true) {
  using meta_t = entity_meta<T>;
  std::string sql;
  if constexpr (meta_t::has_auto_increment) {
    if (d == dialect_kind::duckdb) {
      const auto seq = detail::duckdb_sequence_name(
          meta_t::table_name(),
          meta_t::column_names[meta_t::auto_increment_index]);
      sql.append("CREATE SEQUENCE ");
      if (if_not_exists) {
        sql.append("IF NOT EXISTS ");
      }
      sql.append(quote_ident(d, seq)).append(" START 1; ");
    }
  }

  sql.append("CREATE TABLE ");
  if (if_not_exists) {
    sql.append("IF NOT EXISTS ");
  }
  sql.append(quote_ident(d, meta_t::table_name())).append(" (");

  bool inline_pk = false;
  bool first_item = true;
  refl::for_each_meta<T>([&](auto info) {
    constexpr std::size_t I = decltype(info)::index;
    using col_t = typename meta_t::template column_meta<I>;
    using field_t = typename col_t::value_type;

    if (!first_item) {
      sql.append(", ");
    }
    first_item = false;

    sql.append(quote_ident(d, col_t::name)).append(" ");
    sql.append(sql_type_name<field_t>(
        d, col_t::varchar_length, col_t::is_primary_key || col_t::is_unique,
        col_t::is_auto_increment));

    bool has_duckdb_seq_default = false;
    if constexpr (col_t::is_auto_increment) {
      if (d == dialect_kind::sqlite) {
        sql.append(" PRIMARY KEY AUTOINCREMENT");
        inline_pk = true;
      }
      else if (d == dialect_kind::mysql) {
        sql.append(" NOT NULL AUTO_INCREMENT");
      }
      else if (d == dialect_kind::duckdb) {
        const auto seq =
            detail::duckdb_sequence_name(meta_t::table_name(), col_t::name);
        sql.append(" NOT NULL DEFAULT nextval(")
            .append(detail::quote_sql_string(quote_ident(d, seq)))
            .push_back(')');
        has_duckdb_seq_default = true;
      }
      else {
        sql.append(" NOT NULL");
      }
    }
    else if constexpr (col_t::is_not_null) {
      sql.append(" NOT NULL");
    }

    if constexpr (col_t::is_unique) {
      sql.append(" UNIQUE");
    }

    if constexpr (col_t::has_default) {
      if (!has_duckdb_seq_default) {
        sql.append(" DEFAULT ").append(col_t::default_value);
      }
    }
  });

  if constexpr (meta_t::has_primary_key) {
    if (!inline_pk) {
      sql.append(", PRIMARY KEY (");
      for (std::size_t i = 0; i < meta_t::primary_key_count; ++i) {
        if (i > 0) {
          sql.append(", ");
        }
        sql.append(quote_ident(
            d, meta_t::column_names[meta_t::primary_key_indices[i]]));
      }
      sql.push_back(')');
    }
  }

  sql.push_back(')');
  if (d == dialect_kind::mysql) {
    sql.append(" DEFAULT CHARSET=utf8mb4");
  }
  return sql;
}

template <entity_type T>
[[nodiscard]] inline std::string build_drop_table_sql(dialect_kind d,
                                                      bool if_exists = true) {
  using meta_t = entity_meta<T>;
  std::string sql = "DROP TABLE ";
  if (if_exists) {
    sql.append("IF EXISTS ");
  }
  sql.append(quote_ident(d, meta_t::table_name()));
  if constexpr (meta_t::has_auto_increment) {
    if (d == dialect_kind::duckdb) {
      const auto seq = detail::duckdb_sequence_name(
          meta_t::table_name(),
          meta_t::column_names[meta_t::auto_increment_index]);
      sql.append("; DROP SEQUENCE ");
      if (if_exists) {
        sql.append("IF EXISTS ");
      }
      sql.append(quote_ident(d, seq));
    }
  }
  return sql;
}

template <entity_type T>
[[nodiscard]] inline std::string build_insert_sql(dialect_kind d,
                                                  bool returning_id = false) {
  using meta_t = entity_meta<T>;
  std::string sql = "INSERT INTO ";
  sql.append(quote_ident(d, meta_t::table_name())).append(" ");

  if constexpr (meta_t::insert_column_count == 0) {
    if (d == dialect_kind::mysql) {
      sql.append("() VALUES ()");
    }
    else {
      sql.append("DEFAULT VALUES");
    }
  }
  else {
    sql.push_back('(');
    for (std::size_t i = 0; i < meta_t::insert_column_count; ++i) {
      if (i > 0) {
        sql.append(", ");
      }
      sql.append(quote_ident(
          d, meta_t::column_names[meta_t::insert_column_indices[i]]));
    }
    sql.append(") VALUES (");
    for (std::size_t i = 0; i < meta_t::insert_column_count; ++i) {
      if (i > 0) {
        sql.append(", ");
      }
      append_placeholder(sql, d, i + 1);
    }
    sql.push_back(')');
  }

  if (returning_id && uses_dollar_placeholders(d)) {
    if constexpr (meta_t::has_auto_increment) {
      sql.append(" RETURNING ")
          .append(quote_ident(
              d, meta_t::column_names[meta_t::auto_increment_index]));
    }
    else if constexpr (meta_t::primary_key_count == 1) {
      sql.append(" RETURNING ")
          .append(quote_ident(
              d, meta_t::column_names[meta_t::primary_key_indices[0]]));
    }
  }

  return sql;
}

template <entity_type T>
[[nodiscard]] inline std::string build_upsert_sql(dialect_kind d) {
  using meta_t = entity_meta<T>;
  static_assert(meta_t::has_primary_key,
                "upsert requires at least one primary_key on entity");

  std::string sql = "INSERT INTO ";
  sql.append(quote_ident(d, meta_t::table_name())).append(" (");
  for (std::size_t i = 0; i < meta_t::column_count; ++i) {
    if (i > 0) {
      sql.append(", ");
    }
    sql.append(quote_ident(d, meta_t::column_names[i]));
  }
  sql.append(") VALUES (");
  for (std::size_t i = 0; i < meta_t::column_count; ++i) {
    if (i > 0) {
      sql.append(", ");
    }
    append_placeholder(sql, d, i + 1);
  }
  sql.push_back(')');

  if (d == dialect_kind::mysql) {
    sql.append(" ON DUPLICATE KEY UPDATE ");
    if constexpr (meta_t::non_pk_column_count == 0) {
      const auto pk = quote_ident(
          d, meta_t::column_names[meta_t::primary_key_indices[0]]);
      sql.append(pk).append(" = ").append(pk);
    }
    else {
      for (std::size_t i = 0; i < meta_t::non_pk_column_count; ++i) {
        if (i > 0) {
          sql.append(", ");
        }
        sql.append(quote_ident(
                       d, meta_t::column_names[meta_t::non_pk_column_indices[i]]))
            .append(" = ?");
      }
    }
  }
  else {
    sql.append(" ON CONFLICT (");
    for (std::size_t i = 0; i < meta_t::primary_key_count; ++i) {
      if (i > 0) {
        sql.append(", ");
      }
      sql.append(
          quote_ident(d, meta_t::column_names[meta_t::primary_key_indices[i]]));
    }
    sql.append(") DO ");
    if constexpr (meta_t::non_pk_column_count == 0) {
      sql.append("NOTHING");
    }
    else {
      sql.append("UPDATE SET ");
      for (std::size_t i = 0; i < meta_t::non_pk_column_count; ++i) {
        if (i > 0) {
          sql.append(", ");
        }
        const auto col = quote_ident(
            d, meta_t::column_names[meta_t::non_pk_column_indices[i]]);
        sql.append(col).append(" = EXCLUDED.").append(col);
      }
    }
  }

  return sql;
}

template <entity_type T, auto... Members>
[[nodiscard]] inline std::string build_update_sql(dialect_kind d) {
  using meta_t = entity_meta<T>;
  static_assert(meta_t::has_primary_key,
                "update(entity) requires at least one primary_key");

  std::string sql = "UPDATE ";
  sql.append(quote_ident(d, meta_t::table_name())).append(" SET ");

  std::size_t param_idx = 0;
  if constexpr (sizeof...(Members) > 0) {
    constexpr std::array<std::size_t, sizeof...(Members)> indices{
        meta_t::template column_index<Members>()...};
    for (std::size_t i = 0; i < indices.size(); ++i) {
      if (i > 0) {
        sql.append(", ");
      }
      sql.append(quote_ident(d, meta_t::column_names[indices[i]])).append(" = ");
      append_placeholder(sql, d, ++param_idx);
    }
  }
  else {
    static_assert(meta_t::non_pk_column_count > 0,
                  "entity has no non-primary-key columns to update");
    for (std::size_t i = 0; i < meta_t::non_pk_column_count; ++i) {
      if (i > 0) {
        sql.append(", ");
      }
      sql.append(quote_ident(
                     d, meta_t::column_names[meta_t::non_pk_column_indices[i]]))
          .append(" = ");
      append_placeholder(sql, d, ++param_idx);
    }
  }

  sql.append(" WHERE ");
  for (std::size_t i = 0; i < meta_t::primary_key_count; ++i) {
    if (i > 0) {
      sql.append(" AND ");
    }
    sql.append(
           quote_ident(d, meta_t::column_names[meta_t::primary_key_indices[i]]))
        .append(" = ");
    append_placeholder(sql, d, ++param_idx);
  }
  return sql;
}

template <entity_type T>
[[nodiscard]] inline std::string build_find_by_pk_sql(dialect_kind d) {
  using meta_t = entity_meta<T>;
  static_assert(meta_t::has_primary_key,
                "find requires at least one primary_key");

  std::string sql = "SELECT ";
  const auto table = meta_t::table_name();
  for (std::size_t i = 0; i < meta_t::column_count; ++i) {
    if (i > 0) {
      sql.append(", ");
    }
    sql.append(quote_qualified_ident(d, table, meta_t::column_names[i]));
  }
  sql.append(" FROM ").append(quote_ident(d, table)).append(" WHERE ");
  for (std::size_t i = 0; i < meta_t::primary_key_count; ++i) {
    if (i > 0) {
      sql.append(" AND ");
    }
    sql.append(
           quote_ident(d, meta_t::column_names[meta_t::primary_key_indices[i]]))
        .append(" = ");
    append_placeholder(sql, d, i + 1);
  }
  sql.append(" LIMIT 1");
  return sql;
}

template <entity_type T>
[[nodiscard]] inline std::string build_remove_by_pk_sql(dialect_kind d) {
  using meta_t = entity_meta<T>;
  static_assert(meta_t::has_primary_key,
                "remove/erase requires at least one primary_key");

  std::string sql = "DELETE FROM ";
  sql.append(quote_ident(d, meta_t::table_name())).append(" WHERE ");
  for (std::size_t i = 0; i < meta_t::primary_key_count; ++i) {
    if (i > 0) {
      sql.append(" AND ");
    }
    sql.append(
           quote_ident(d, meta_t::column_names[meta_t::primary_key_indices[i]]))
        .append(" = ");
    append_placeholder(sql, d, i + 1);
  }
  return sql;
}

// ============================================================================
// Fluent Query DSL
// ============================================================================

struct standalone_runner {};

namespace detail {

struct join_clause {
  std::string kind{};
  std::string table{};
  expr on{};
};

}  // namespace detail

template <entity_type T, typename Tables, typename ProjTables, typename DB,
          typename RowT, typename JoinParams = std::tuple<>,
          typename WhereParams = std::tuple<>,
          typename HavingParams = std::tuple<>>
class select_query {
 public:
  using row_type = RowT;
  using tables_type = Tables;
  using proj_tables_type = ProjTables;
  using params_type =
      detail::tuple_cat_t<JoinParams,
                          detail::tuple_cat_t<WhereParams, HavingParams>>;
  using join_clause = detail::join_clause;

  select_query() = default;
  explicit select_query(DB db) : db_(std::move(db)) {}

  template <entity_type JoinT, sql_condition OnCond>
    requires detail::table_list_is_subset_v<
        typename std::remove_cvref_t<OnCond>::tables_type,
        detail::table_list_merge_t<Tables, table_list<JoinT>>>
  [[nodiscard]] auto join(OnCond on) const {
    return inner_join<JoinT>(std::move(on));
  }

  template <entity_type JoinT, sql_condition OnCond>
    requires detail::table_list_is_subset_v<
        typename std::remove_cvref_t<OnCond>::tables_type,
        detail::table_list_merge_t<Tables, table_list<JoinT>>>
  [[nodiscard]] auto inner_join(OnCond on) const {
    return append_join_impl<JoinT>("INNER JOIN", std::move(on));
  }

  template <entity_type JoinT, sql_condition OnCond>
    requires detail::table_list_is_subset_v<
        typename std::remove_cvref_t<OnCond>::tables_type,
        detail::table_list_merge_t<Tables, table_list<JoinT>>>
  [[nodiscard]] auto left_join(OnCond on) const {
    return append_join_impl<JoinT>("LEFT JOIN", std::move(on));
  }

  template <entity_type JoinT, sql_condition OnCond>
    requires detail::table_list_is_subset_v<
        typename std::remove_cvref_t<OnCond>::tables_type,
        detail::table_list_merge_t<Tables, table_list<JoinT>>>
  [[nodiscard]] auto right_join(OnCond on) const {
    return append_join_impl<JoinT>("RIGHT JOIN", std::move(on));
  }

  template <scoped_condition<Tables> Cond>
    requires(
        std::tuple_size_v<typename std::remove_cvref_t<Cond>::params_type> == 0)
  select_query& where(Cond cond) & {
    using cond_tables = typename std::remove_cvref_t<Cond>::tables_type;

    if (where_.empty()) {
      where_ = std::move(cond.raw);
    }
    else {
      where_ = (typed_expr<Tables>{std::move(where_)} &&
                typed_expr<cond_tables>{std::move(cond.raw)})
                   .raw;
    }
    return *this;
  }

  template <scoped_condition<Tables> Cond>
    requires(
        std::tuple_size_v<typename std::remove_cvref_t<Cond>::params_type> > 0)
  [[nodiscard]] auto where(Cond cond) & {
    using cond_tables = typename std::remove_cvref_t<Cond>::tables_type;
    using cond_params = typename std::remove_cvref_t<Cond>::params_type;

    expr combined = where_.empty()
                        ? std::move(cond.raw)
                        : (typed_expr<Tables>{where_} &&
                           typed_expr<cond_tables>{std::move(cond.raw)})
                              .raw;
    using next_where = detail::tuple_cat_t<WhereParams, cond_params>;
    return rebuild<Tables, JoinParams, next_where, HavingParams>(
        projections_, joins_, std::move(combined), group_by_, having_,
        order_by_, limit_, offset_);
  }

  template <scoped_condition<Tables> Cond>
  [[nodiscard]] auto where(Cond cond) && {
    using cond_tables = typename std::remove_cvref_t<Cond>::tables_type;
    using cond_params = typename std::remove_cvref_t<Cond>::params_type;

    expr combined = where_.empty()
                        ? std::move(cond.raw)
                        : (typed_expr<Tables>{std::move(where_)} &&
                           typed_expr<cond_tables>{std::move(cond.raw)})
                              .raw;
    using next_where = detail::tuple_cat_t<WhereParams, cond_params>;
    return rebuild<Tables, JoinParams, next_where, HavingParams>(
        std::move(projections_), std::move(joins_), std::move(combined),
        std::move(group_by_), std::move(having_), std::move(order_by_), limit_,
        offset_);
  }

  template <typename Owner, typename ValueT, typename... Rest>
    requires(detail::table_list_contains_v<Owner, Tables> &&
             (detail::table_list_contains_v<typename Rest::owner_type,
                                            Tables> &&
              ...))
  select_query& group_by(column<Owner, ValueT> first, Rest... rest) & {
    group_by_.push_back({first.table, first.name, false});
    (group_by_.push_back({rest.table, rest.name, false}), ...);
    return *this;
  }

  template <typename Owner, typename ValueT, typename... Rest>
    requires(detail::table_list_contains_v<Owner, Tables> &&
             (detail::table_list_contains_v<typename Rest::owner_type,
                                            Tables> &&
              ...))
  select_query group_by(column<Owner, ValueT> first, Rest... rest) && {
    group_by(first, rest...);
    return std::move(*this);
  }

  template <auto... Members>
    requires(sizeof...(Members) > 0 &&
             (std::is_member_object_pointer_v<
                  std::remove_cvref_t<decltype(Members)>> &&
              ...) &&
             (detail::table_list_contains_v<
                  typename refl::member_ptr_traits<
                      std::remove_cvref_t<decltype(Members)>>::owner_type,
                  Tables> &&
              ...))
  select_query& group_by() & {
    return group_by(col<Members>...);
  }

  template <auto... Members>
    requires(sizeof...(Members) > 0 &&
             (std::is_member_object_pointer_v<
                  std::remove_cvref_t<decltype(Members)>> &&
              ...) &&
             (detail::table_list_contains_v<
                  typename refl::member_ptr_traits<
                      std::remove_cvref_t<decltype(Members)>>::owner_type,
                  Tables> &&
              ...))
  select_query group_by() && {
    group_by(col<Members>...);
    return std::move(*this);
  }

  template <scoped_condition<Tables> Cond>
    requires(
        std::tuple_size_v<typename std::remove_cvref_t<Cond>::params_type> == 0)
  select_query& having(Cond cond) & {
    using cond_tables = typename std::remove_cvref_t<Cond>::tables_type;

    if (having_.empty()) {
      having_ = std::move(cond.raw);
    }
    else {
      having_ = (typed_expr<Tables>{std::move(having_)} &&
                 typed_expr<cond_tables>{std::move(cond.raw)})
                    .raw;
    }
    return *this;
  }

  template <scoped_condition<Tables> Cond>
    requires(
        std::tuple_size_v<typename std::remove_cvref_t<Cond>::params_type> > 0)
  [[nodiscard]] auto having(Cond cond) & {
    using cond_tables = typename std::remove_cvref_t<Cond>::tables_type;
    using cond_params = typename std::remove_cvref_t<Cond>::params_type;

    expr combined = having_.empty()
                        ? std::move(cond.raw)
                        : (typed_expr<Tables>{having_} &&
                           typed_expr<cond_tables>{std::move(cond.raw)})
                              .raw;
    using next_having = detail::tuple_cat_t<HavingParams, cond_params>;
    return rebuild<Tables, JoinParams, WhereParams, next_having>(
        projections_, joins_, where_, group_by_, std::move(combined),
        order_by_, limit_, offset_);
  }

  template <scoped_condition<Tables> Cond>
  [[nodiscard]] auto having(Cond cond) && {
    using cond_tables = typename std::remove_cvref_t<Cond>::tables_type;
    using cond_params = typename std::remove_cvref_t<Cond>::params_type;

    expr combined = having_.empty()
                        ? std::move(cond.raw)
                        : (typed_expr<Tables>{std::move(having_)} &&
                           typed_expr<cond_tables>{std::move(cond.raw)})
                              .raw;
    using next_having = detail::tuple_cat_t<HavingParams, cond_params>;
    return rebuild<Tables, JoinParams, WhereParams, next_having>(
        std::move(projections_), std::move(joins_), std::move(where_),
        std::move(group_by_), std::move(combined), std::move(order_by_), limit_,
        offset_);
  }

  template <order_by_item... Items>
    requires(sizeof...(Items) > 0 &&
             (detail::table_list_contains_v<
                  detail::item_owner_t<Items>, Tables> &&
              ...))
  select_query& order_by(Items... items) & {
    (order_by_.push_back(detail::to_sort_term(items)), ...);
    return *this;
  }

  template <order_by_item... Items>
    requires(sizeof...(Items) > 0 &&
             (detail::table_list_contains_v<
                  detail::item_owner_t<Items>, Tables> &&
              ...))
  select_query order_by(Items... items) && {
    order_by(items...);
    return std::move(*this);
  }

  template <auto MemberPtr, typename Dir = asc_t>
    requires std::is_member_object_pointer_v<
                 std::remove_cvref_t<decltype(MemberPtr)>> &&
             (std::same_as<std::remove_cvref_t<Dir>, asc_t> ||
              std::same_as<std::remove_cvref_t<Dir>, desc_t>) &&
             detail::table_list_contains_v<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(MemberPtr)>>::owner_type,
                 Tables>
  select_query& order_by(Dir = {}) & {
    constexpr auto c = col<MemberPtr>;
    if constexpr (std::same_as<std::remove_cvref_t<Dir>, desc_t>) {
      return order_by(c.desc());
    }
    else {
      return order_by(c.asc());
    }
  }

  template <auto MemberPtr, typename Dir = asc_t>
    requires std::is_member_object_pointer_v<
                 std::remove_cvref_t<decltype(MemberPtr)>> &&
             (std::same_as<std::remove_cvref_t<Dir>, asc_t> ||
              std::same_as<std::remove_cvref_t<Dir>, desc_t>) &&
             detail::table_list_contains_v<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(MemberPtr)>>::owner_type,
                 Tables>
  select_query order_by(Dir dir = {}) && {
    order_by<MemberPtr>(dir);
    return std::move(*this);
  }

  template <auto M1, auto M2, auto... Rest>
    requires(std::is_member_object_pointer_v<std::remove_cvref_t<decltype(M1)>> &&
             std::is_member_object_pointer_v<std::remove_cvref_t<decltype(M2)>> &&
             (std::is_member_object_pointer_v<
                  std::remove_cvref_t<decltype(Rest)>> &&
              ...) &&
             detail::table_list_contains_v<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(M1)>>::owner_type,
                 Tables> &&
             detail::table_list_contains_v<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(M2)>>::owner_type,
                 Tables> &&
             (detail::table_list_contains_v<
                  typename refl::member_ptr_traits<
                      std::remove_cvref_t<decltype(Rest)>>::owner_type,
                  Tables> &&
              ...))
  select_query& order_by() & {
    return order_by(col<M1>.asc(), col<M2>.asc(), col<Rest>.asc()...);
  }

  template <auto M1, auto M2, auto... Rest>
    requires(std::is_member_object_pointer_v<std::remove_cvref_t<decltype(M1)>> &&
             std::is_member_object_pointer_v<std::remove_cvref_t<decltype(M2)>> &&
             (std::is_member_object_pointer_v<
                  std::remove_cvref_t<decltype(Rest)>> &&
              ...) &&
             detail::table_list_contains_v<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(M1)>>::owner_type,
                 Tables> &&
             detail::table_list_contains_v<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(M2)>>::owner_type,
                 Tables> &&
             (detail::table_list_contains_v<
                  typename refl::member_ptr_traits<
                      std::remove_cvref_t<decltype(Rest)>>::owner_type,
                  Tables> &&
              ...))
  select_query order_by() && {
    order_by(col<M1>.asc(), col<M2>.asc(), col<Rest>.asc()...);
    return std::move(*this);
  }

  select_query& limit(std::uint64_t n) & {
    limit_ = n;
    return *this;
  }

  select_query limit(std::uint64_t n) && {
    limit(n);
    return std::move(*this);
  }

  select_query& offset(std::uint64_t n) & {
    offset_ = n;
    return *this;
  }

  select_query offset(std::uint64_t n) && {
    offset(n);
    return std::move(*this);
  }

  template <sql_bind_value... Args>
    requires(detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<built_sql, error> to_sql(dialect_kind d,
                                                  const Args&... args) const {
    std::vector<sql_value> extra_args;
    extra_args.reserve(sizeof...(Args));
    (extra_args.push_back(to_sql_value(args)), ...);
    return build_select_impl(d, extra_args);
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<built_sql, error> to_sql(const Args&... args) const {
    return to_sql(db_->dialect(), args...);
  }

  [[nodiscard]] expected<prepared_template, error> build_template(
      dialect_kind d) const
    requires(detail::table_list_is_subset_v<ProjTables, Tables>)
  {
    prepared_template out;
    std::size_t param_index = 0;

    out.sql.append("SELECT ");
    if (projections_.empty()) {
      using meta_t = entity_meta<T>;
      const auto table = meta_t::table_name();
      for (std::size_t i = 0; i < meta_t::column_count; ++i) {
        if (i > 0) {
          out.sql.append(", ");
        }
        out.sql.append(
            quote_qualified_ident(d, table, meta_t::column_names[i]));
      }
    }
    else {
      for (std::size_t i = 0; i < projections_.size(); ++i) {
        if (i > 0) {
          out.sql.append(", ");
        }
        projections_[i].render_template(out.sql, out.slots, d, param_index);
      }
    }

    append_from_and_clauses_template(out.sql, out.slots, d, param_index, true);
    return out;
  }

  template <sql_bind_value... Args>
    requires(detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<built_sql, error> to_count_sql(
      dialect_kind d, const Args&... args) const {
    std::vector<sql_value> extra_args;
    extra_args.reserve(sizeof...(Args));
    (extra_args.push_back(to_sql_value(args)), ...);
    return build_count_impl(d, extra_args);
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<std::vector<RowT>, error> all(
      const Args&... args) const {
    auto built = to_sql(db_->dialect(), args...);
    if (!built) {
      return unexpected<error>(std::move(built).error());
    }
    return db_->template query_built<RowT>(built->sql, built->params);
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<std::optional<RowT>, error> one(
      const Args&... args) const {
    select_query copy = *this;
    if (!copy.limit_.has_value() || *copy.limit_ > 1) {
      copy.limit_ = 1;
    }
    auto rows = copy.all(args...);
    if (!rows) {
      return unexpected<error>(std::move(rows).error());
    }
    if (rows->empty()) {
      return std::optional<RowT>{std::nullopt};
    }
    return std::optional<RowT>{std::move((*rows).front())};
  }

  template <typename Callback, sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<void, error> each(Callback&& cb,
                                           const Args&... args) const {
    auto built = to_sql(db_->dialect(), args...);
    if (!built) {
      return unexpected<error>(std::move(built).error());
    }
    return db_->template query_each_built<RowT>(
        built->sql, built->params, std::forward<Callback>(cb));
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<std::uint64_t, error> count(
      const Args&... args) const {
    auto built = to_count_sql(db_->dialect(), args...);
    if (!built) {
      return unexpected<error>(std::move(built).error());
    }
    auto rows =
        db_->template query_built<std::tuple<std::uint64_t>>(built->sql,
                                                             built->params);
    if (!rows) {
      return unexpected<error>(std::move(rows).error());
    }
    if (rows->empty()) {
      return std::uint64_t{0};
    }
    return std::get<0>(rows->front());
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             detail::single_tuple_element<RowT>::is_single &&
             detail::table_list_is_subset_v<ProjTables, Tables> &&
             matching_params<params_type, Args...>)
  [[nodiscard]] expected<typename detail::single_tuple_element<RowT>::type,
                         error>
  scalar(const Args&... args) const {
    using scalar_t = typename detail::single_tuple_element<RowT>::type;
    auto rows = all(args...);
    if (!rows) {
      return unexpected<error>(std::move(rows).error());
    }
    if (rows->empty()) {
      return scalar_t{};
    }
    return std::get<0>(std::move(rows->front()));
  }

 private:
  template <typename AnyDB, typename AnyRow, typename AnyProjTables>
  friend struct select_starter;

  template <entity_type AnyT, typename AnyTables, typename AnyProjTables,
            typename AnyDB, typename AnyRow, typename AnyJP, typename AnyWP,
            typename AnyHP>
  friend class select_query;

  template <entity_type JoinT, sql_condition OnCond>
  [[nodiscard]] auto append_join_impl(std::string kind, OnCond on) const {
    using next_tables = detail::table_list_merge_t<Tables, table_list<JoinT>>;
    using on_tables = typename std::remove_cvref_t<OnCond>::tables_type;
    using on_params = typename std::remove_cvref_t<OnCond>::params_type;
    static_assert(
        detail::table_list_is_subset_v<on_tables, next_tables>,
        "JOIN ON clause references a table not present in FROM/JOIN");

    auto next_joins = joins_;
    next_joins.push_back(
        {std::move(kind), std::string(entity_meta<JoinT>::table_name()),
         std::move(on.raw)});
    using next_join_params = detail::tuple_cat_t<JoinParams, on_params>;
    return rebuild<next_tables, next_join_params, WhereParams, HavingParams>(
        projections_, std::move(next_joins), where_, group_by_, having_,
        order_by_, limit_, offset_);
  }

  template <typename NextTables, typename NextJP, typename NextWP,
            typename NextHP>
  [[nodiscard]] auto rebuild(std::vector<expr> projections,
                             std::vector<join_clause> joins, expr where,
                             std::vector<sort_term> group_by, expr having,
                             std::vector<sort_term> order_by,
                             std::optional<std::uint64_t> limit,
                             std::optional<std::uint64_t> offset) const {
    select_query<T, NextTables, ProjTables, DB, RowT, NextJP, NextWP, NextHP> q(
        db_);
    q.projections_ = std::move(projections);
    q.joins_ = std::move(joins);
    q.where_ = std::move(where);
    q.group_by_ = std::move(group_by);
    q.having_ = std::move(having);
    q.order_by_ = std::move(order_by);
    q.limit_ = limit;
    q.offset_ = offset;
    return q;
  }

  [[nodiscard]] expected<built_sql, error> build_select_impl(
      dialect_kind d, const std::vector<sql_value>& extra_args) const {
    built_sql out;
    std::size_t param_index = 0;
    std::size_t extra_pos = 0;

    out.sql.append("SELECT ");
    if (projections_.empty()) {
      using meta_t = entity_meta<T>;
      const auto table = meta_t::table_name();
      for (std::size_t i = 0; i < meta_t::column_count; ++i) {
        if (i > 0) {
          out.sql.append(", ");
        }
        out.sql.append(
            quote_qualified_ident(d, table, meta_t::column_names[i]));
      }
    }
    else {
      for (std::size_t i = 0; i < projections_.size(); ++i) {
        if (i > 0) {
          out.sql.append(", ");
        }
        auto r = projections_[i].render(out.sql, out.params, d, param_index,
                                        extra_args, extra_pos);
        if (!r) {
          return unexpected<error>(std::move(r).error());
        }
      }
    }

    auto body_res = append_from_and_clauses(out.sql, out.params, d, param_index,
                                            extra_args, extra_pos, true);
    if (!body_res) {
      return unexpected<error>(std::move(body_res).error());
    }

    if (extra_pos != extra_args.size()) {
      return make_error(errc::invalid_argument,
                        "too many arguments bound to parameterized query");
    }
    return out;
  }

  [[nodiscard]] expected<built_sql, error> build_count_impl(
      dialect_kind d, const std::vector<sql_value>& extra_args) const {
    built_sql out;
    std::size_t param_index = 0;
    std::size_t extra_pos = 0;

    if (group_by_.empty()) {
      out.sql.append("SELECT COUNT(*)");
      auto body_res = append_from_and_clauses(
          out.sql, out.params, d, param_index, extra_args, extra_pos, false);
      if (!body_res) {
        return unexpected<error>(std::move(body_res).error());
      }
    }
    else {
      out.sql.append("SELECT COUNT(*) FROM (SELECT 1");
      auto body_res = append_from_and_clauses(
          out.sql, out.params, d, param_index, extra_args, extra_pos, false);
      if (!body_res) {
        return unexpected<error>(std::move(body_res).error());
      }
      out.sql.append(") AS ").append(quote_ident(d, "_ormcxx_cnt"));
    }

    if (extra_pos != extra_args.size()) {
      return make_error(errc::invalid_argument,
                        "too many arguments bound to parameterized query");
    }
    return out;
  }

  [[nodiscard]] expected<void, error> append_from_and_clauses(
      std::string& sql, std::vector<sql_value>& params, dialect_kind d,
      std::size_t& param_index, const std::vector<sql_value>& extra_args,
      std::size_t& extra_pos, bool include_order_limit) const {
    sql.append(" FROM ").append(quote_ident(d, entity_meta<T>::table_name()));

    for (const auto& j : joins_) {
      sql.push_back(' ');
      sql.append(j.kind);
      sql.push_back(' ');
      sql.append(quote_ident(d, j.table));
      sql.append(" ON ");
      auto r = j.on.render(sql, params, d, param_index, extra_args, extra_pos);
      if (!r) {
        return r;
      }
    }

    if (!where_.empty()) {
      sql.append(" WHERE ");
      auto r =
          where_.render(sql, params, d, param_index, extra_args, extra_pos);
      if (!r) {
        return r;
      }
    }

    if (!group_by_.empty()) {
      sql.append(" GROUP BY ");
      for (std::size_t i = 0; i < group_by_.size(); ++i) {
        if (i > 0) {
          sql.append(", ");
        }
        sql.append(
            quote_qualified_ident(d, group_by_[i].table, group_by_[i].name));
      }
    }

    if (!having_.empty()) {
      sql.append(" HAVING ");
      auto r =
          having_.render(sql, params, d, param_index, extra_args, extra_pos);
      if (!r) {
        return r;
      }
    }

    if (include_order_limit) {
      append_order_and_limit(sql, d);
    }

    return {};
  }

  void append_from_and_clauses_template(
      std::string& sql, std::vector<std::optional<sql_value>>& slots,
      dialect_kind d, std::size_t& param_index, bool include_order_limit) const {
    sql.append(" FROM ").append(quote_ident(d, entity_meta<T>::table_name()));

    for (const auto& j : joins_) {
      sql.push_back(' ');
      sql.append(j.kind);
      sql.push_back(' ');
      sql.append(quote_ident(d, j.table));
      sql.append(" ON ");
      j.on.render_template(sql, slots, d, param_index);
    }

    if (!where_.empty()) {
      sql.append(" WHERE ");
      where_.render_template(sql, slots, d, param_index);
    }

    if (!group_by_.empty()) {
      sql.append(" GROUP BY ");
      for (std::size_t i = 0; i < group_by_.size(); ++i) {
        if (i > 0) {
          sql.append(", ");
        }
        sql.append(
            quote_qualified_ident(d, group_by_[i].table, group_by_[i].name));
      }
    }

    if (!having_.empty()) {
      sql.append(" HAVING ");
      having_.render_template(sql, slots, d, param_index);
    }

    if (include_order_limit) {
      append_order_and_limit(sql, d);
    }
  }

  void append_order_and_limit(std::string& sql, dialect_kind d) const {
    if (!order_by_.empty()) {
      sql.append(" ORDER BY ");
      for (std::size_t i = 0; i < order_by_.size(); ++i) {
        if (i > 0) {
          sql.append(", ");
        }
        sql.append(
            quote_qualified_ident(d, order_by_[i].table, order_by_[i].name));
        sql.append(order_by_[i].descending ? " DESC" : " ASC");
      }
    }

    if (limit_.has_value()) {
      sql.append(" LIMIT ");
      append_uint(sql, static_cast<std::size_t>(*limit_));
    }

    if (offset_.has_value()) {
      sql.append(" OFFSET ");
      append_uint(sql, static_cast<std::size_t>(*offset_));
    }
  }

  DB db_{};
  std::vector<expr> projections_{};
  std::vector<join_clause> joins_{};
  expr where_{};
  std::vector<sort_term> group_by_{};
  expr having_{};
  std::vector<sort_term> order_by_{};
  std::optional<std::uint64_t> limit_{};
  std::optional<std::uint64_t> offset_{};
};

template <typename DB, typename RowT, typename ProjTables>
struct select_starter {
  DB db_{};
  std::vector<expr> projections_{};

  template <entity_type T>
  [[nodiscard]] select_query<T, table_list<T>, ProjTables, DB, RowT> from()
      const {
    select_query<T, table_list<T>, ProjTables, DB, RowT> q(db_);
    q.projections_ = projections_;
    return q;
  }
};

template <entity_type T>
[[nodiscard]] inline select_query<T, table_list<T>, table_list<T>,
                                  standalone_runner, T>
from() {
  return select_query<T, table_list<T>, table_list<T>, standalone_runner, T>{};
}

template <select_projection... Projs>
  requires(sizeof...(Projs) > 0)
[[nodiscard]] inline auto select(Projs... projs) {
  using row_t = std::tuple<typename std::remove_cvref_t<Projs>::value_type...>;
  using proj_tables = detail::merge_proj_tables_t<Projs...>;
  select_starter<standalone_runner, row_t, proj_tables> starter{};
  starter.projections_.reserve(sizeof...(Projs));
  (starter.projections_.push_back(detail::projection_to_expr(projs)), ...);
  return starter;
}

template <entity_type T, typename DB, typename Params = std::tuple<>>
class update_where_stage {
 public:
  using params_type = Params;

  update_where_stage(DB db, std::vector<expr> sets, expr where)
      : db_(std::move(db)),
        sets_(std::move(sets)),
        where_(std::move(where)) {}

  template <sql_bind_value... Args>
    requires matching_params<Params, Args...>
  [[nodiscard]] expected<built_sql, error> to_sql(dialect_kind d,
                                                  const Args&... args) const {
    if (sets_.empty()) {
      return make_error(errc::invalid_sql,
                        "update query requires at least one set() clause");
    }
    std::vector<sql_value> extra_args;
    extra_args.reserve(sizeof...(Args));
    (extra_args.push_back(to_sql_value(args)), ...);

    built_sql out;
    std::size_t param_index = 0;
    std::size_t extra_pos = 0;

    out.sql.append("UPDATE ")
        .append(quote_ident(d, entity_meta<T>::table_name()))
        .append(" SET ");

    for (std::size_t i = 0; i < sets_.size(); ++i) {
      if (i > 0) {
        out.sql.append(", ");
      }
      auto r = sets_[i].render(out.sql, out.params, d, param_index, extra_args,
                               extra_pos, false);
      if (!r) {
        return unexpected<error>(std::move(r).error());
      }
    }

    if (!where_.empty()) {
      out.sql.append(" WHERE ");
      auto r = where_.render(out.sql, out.params, d, param_index, extra_args,
                             extra_pos, false);
      if (!r) {
        return unexpected<error>(std::move(r).error());
      }
    }

    if (extra_pos != extra_args.size()) {
      return make_error(errc::invalid_argument,
                        "too many arguments bound to update query");
    }
    return out;
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             matching_params<Params, Args...>)
  [[nodiscard]] expected<built_sql, error> to_sql(const Args&... args) const {
    return to_sql(db_->dialect(), args...);
  }

  [[nodiscard]] expected<prepared_template, error> build_template(
      dialect_kind d) const {
    if (sets_.empty()) {
      return make_error(errc::invalid_sql,
                        "update query requires at least one set() clause");
    }
    prepared_template out;
    std::size_t param_index = 0;

    out.sql.append("UPDATE ")
        .append(quote_ident(d, entity_meta<T>::table_name()))
        .append(" SET ");

    for (std::size_t i = 0; i < sets_.size(); ++i) {
      if (i > 0) {
        out.sql.append(", ");
      }
      sets_[i].render_template(out.sql, out.slots, d, param_index, false);
    }

    if (!where_.empty()) {
      out.sql.append(" WHERE ");
      where_.render_template(out.sql, out.slots, d, param_index, false);
    }
    return out;
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             matching_params<Params, Args...>)
  [[nodiscard]] expected<std::uint64_t, error> execute(
      const Args&... args) const {
    auto built = to_sql(db_->dialect(), args...);
    if (!built) {
      return unexpected<error>(std::move(built).error());
    }
    return db_->execute_built(built->sql, built->params);
  }

 private:
  DB db_{};
  std::vector<expr> sets_{};
  expr where_{};
};

template <entity_type T, typename DB = standalone_runner,
          typename Params = std::tuple<>>
class update_query {
 public:
  using params_type = Params;

  update_query() = default;
  explicit update_query(DB db) : db_(std::move(db)) {}

  template <entity_type AnyT, typename AnyDB, typename AnyParams>
  friend class update_query;

  template <typename ColValT, typename ValT>
    requires detail::sql_assignable<ColValT, ValT> &&
             (std::tuple_size_v<
                  detail::deferred_param_tuple_t<ColValT, ValT>> == 0)
  update_query& set(column<T, ColValT> c, const ValT& val) & {
    expr e;
    e.append_ident(c.table, c.name);
    e.append_raw(" = ");
    e.append_param(to_sql_value(val));
    sets_.push_back(std::move(e));
    return *this;
  }

  template <typename ColValT, typename ValT>
    requires detail::sql_assignable<ColValT, ValT> &&
             (std::tuple_size_v<
                  detail::deferred_param_tuple_t<ColValT, ValT>> > 0)
  [[nodiscard]] auto set(column<T, ColValT> c, const ValT&) & {
    return append_deferred_set<ColValT, ValT>(c, false);
  }

  template <typename ColValT, typename ValT>
    requires detail::sql_assignable<ColValT, ValT> &&
             (std::tuple_size_v<
                  detail::deferred_param_tuple_t<ColValT, ValT>> == 0)
  update_query set(column<T, ColValT> c, const ValT& val) && {
    set(c, val);
    return std::move(*this);
  }

  template <typename ColValT, typename ValT>
    requires detail::sql_assignable<ColValT, ValT> &&
             (std::tuple_size_v<
                  detail::deferred_param_tuple_t<ColValT, ValT>> > 0)
  [[nodiscard]] auto set(column<T, ColValT> c, const ValT&) && {
    return append_deferred_set<ColValT, ValT>(c, true);
  }

  template <typename ColValT>
    requires is_optional_v<ColValT>
  update_query& set(column<T, ColValT> c, std::nullopt_t) & {
    return set_null(c);
  }

  template <typename ColValT>
    requires is_optional_v<ColValT>
  update_query set(column<T, ColValT> c, std::nullopt_t) && {
    set_null(c);
    return std::move(*this);
  }

  template <auto MemberPtr, typename ValT>
    requires std::is_member_object_pointer_v<
                 std::remove_cvref_t<decltype(MemberPtr)>> &&
             std::same_as<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(MemberPtr)>>::owner_type,
                 T>
  decltype(auto) set(const ValT& val) & {
    return set(col<MemberPtr>, val);
  }

  template <auto MemberPtr, typename ValT>
    requires std::is_member_object_pointer_v<
                 std::remove_cvref_t<decltype(MemberPtr)>> &&
             std::same_as<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(MemberPtr)>>::owner_type,
                 T>
  decltype(auto) set(const ValT& val) && {
    return std::move(*this).set(col<MemberPtr>, val);
  }

  template <typename ColValT>
    requires is_optional_v<ColValT>
  update_query& set_null(column<T, ColValT> c) & {
    expr e;
    e.append_ident(c.table, c.name);
    e.append_raw(" = NULL");
    sets_.push_back(std::move(e));
    return *this;
  }

  template <typename ColValT>
    requires is_optional_v<ColValT>
  update_query set_null(column<T, ColValT> c) && {
    set_null(c);
    return std::move(*this);
  }

  template <auto MemberPtr>
    requires std::is_member_object_pointer_v<
                 std::remove_cvref_t<decltype(MemberPtr)>> &&
             std::same_as<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(MemberPtr)>>::owner_type,
                 T>
  update_query& set_null() & {
    return set_null(col<MemberPtr>);
  }

  template <auto MemberPtr>
    requires std::is_member_object_pointer_v<
                 std::remove_cvref_t<decltype(MemberPtr)>> &&
             std::same_as<
                 typename refl::member_ptr_traits<
                     std::remove_cvref_t<decltype(MemberPtr)>>::owner_type,
                 T>
  update_query set_null() && {
    set_null(col<MemberPtr>);
    return std::move(*this);
  }

  template <scoped_condition<table_list<T>> Cond>
  [[nodiscard]] auto where(Cond cond) & {
    using cond_params = typename std::remove_cvref_t<Cond>::params_type;
    using out_params = detail::tuple_cat_t<Params, cond_params>;
    return update_where_stage<T, DB, out_params>(db_, sets_,
                                                 std::move(cond.raw));
  }

  template <scoped_condition<table_list<T>> Cond>
  [[nodiscard]] auto where(Cond cond) && {
    using cond_params = typename std::remove_cvref_t<Cond>::params_type;
    using out_params = detail::tuple_cat_t<Params, cond_params>;
    return update_where_stage<T, DB, out_params>(
        std::move(db_), std::move(sets_), std::move(cond.raw));
  }

  template <sql_bind_value... Args>
    requires matching_params<Params, Args...>
  [[nodiscard]] expected<built_sql, error> to_sql_all(
      dialect_kind d, const Args&... args) const {
    return update_where_stage<T, DB, Params>(db_, sets_, expr{})
        .to_sql(d, args...);
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             matching_params<Params, Args...>)
  [[nodiscard]] expected<std::uint64_t, error> execute_all(
      const Args&... args) const {
    return update_where_stage<T, DB, Params>(db_, sets_, expr{})
        .execute(args...);
  }

 private:
  template <typename ColValT, typename ValT>
  auto append_deferred_set(column<T, ColValT> c, bool moved_self) {
    using added = detail::deferred_param_tuple_t<ColValT, ValT>;
    using next_params = detail::tuple_cat_t<Params, added>;
    expr e;
    e.append_ident(c.table, c.name);
    e.append_raw(" = ");
    e.tokens.push_back(
        expr::token{expr::token_kind::param, {}, {}, std::nullopt});

    update_query<T, DB, next_params> next(std::move(db_));
    if (moved_self) {
      next.sets_ = std::move(sets_);
    }
    else {
      next.sets_ = sets_;
    }
    next.sets_.push_back(std::move(e));
    return next;
  }

  DB db_{};
  std::vector<expr> sets_{};
};

template <entity_type T, typename DB, typename Params = std::tuple<>>
class remove_where_stage {
 public:
  using params_type = Params;

  remove_where_stage(DB db, expr where)
      : db_(std::move(db)), where_(std::move(where)) {}

  template <sql_bind_value... Args>
    requires matching_params<Params, Args...>
  [[nodiscard]] expected<built_sql, error> to_sql(dialect_kind d,
                                                  const Args&... args) const {
    std::vector<sql_value> extra_args;
    extra_args.reserve(sizeof...(Args));
    (extra_args.push_back(to_sql_value(args)), ...);

    built_sql out;
    std::size_t param_index = 0;
    std::size_t extra_pos = 0;

    out.sql.append("DELETE FROM ")
        .append(quote_ident(d, entity_meta<T>::table_name()));

    if (!where_.empty()) {
      out.sql.append(" WHERE ");
      auto r = where_.render(out.sql, out.params, d, param_index, extra_args,
                             extra_pos, false);
      if (!r) {
        return unexpected<error>(std::move(r).error());
      }
    }

    if (extra_pos != extra_args.size()) {
      return make_error(errc::invalid_argument,
                        "too many arguments bound to remove query");
    }
    return out;
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             matching_params<Params, Args...>)
  [[nodiscard]] expected<built_sql, error> to_sql(const Args&... args) const {
    return to_sql(db_->dialect(), args...);
  }

  [[nodiscard]] expected<prepared_template, error> build_template(
      dialect_kind d) const {
    prepared_template out;
    std::size_t param_index = 0;
    out.sql.append("DELETE FROM ")
        .append(quote_ident(d, entity_meta<T>::table_name()));
    if (!where_.empty()) {
      out.sql.append(" WHERE ");
      where_.render_template(out.sql, out.slots, d, param_index, false);
    }
    return out;
  }

  template <sql_bind_value... Args>
    requires(!std::same_as<DB, standalone_runner> &&
             matching_params<Params, Args...>)
  [[nodiscard]] expected<std::uint64_t, error> execute(
      const Args&... args) const {
    auto built = to_sql(db_->dialect(), args...);
    if (!built) {
      return unexpected<error>(std::move(built).error());
    }
    return db_->execute_built(built->sql, built->params);
  }

 private:
  DB db_{};
  expr where_{};
};

template <entity_type T, typename DB = standalone_runner>
class remove_query {
 public:
  remove_query() = default;
  explicit remove_query(DB db) : db_(std::move(db)) {}

  template <scoped_condition<table_list<T>> Cond>
  [[nodiscard]] auto where(Cond cond) const {
    using cond_params = typename std::remove_cvref_t<Cond>::params_type;
    return remove_where_stage<T, DB, cond_params>(db_, std::move(cond.raw));
  }

  [[nodiscard]] expected<built_sql, error> to_sql_all(dialect_kind d) const {
    return remove_where_stage<T, DB, std::tuple<>>(db_, expr{}).to_sql(d);
  }

  template <typename D = DB>
    requires(!std::same_as<D, standalone_runner>)
  [[nodiscard]] expected<std::uint64_t, error> execute_all() const {
    return remove_where_stage<T, DB, std::tuple<>>(db_, expr{}).execute();
  }

 private:
  DB db_{};
};

template <entity_type T>
[[nodiscard]] inline update_query<T, standalone_runner> update() {
  return update_query<T, standalone_runner>{};
}

template <entity_type T>
[[nodiscard]] inline remove_query<T, standalone_runner> remove() {
  return remove_query<T, standalone_runner>{};
}

}  // namespace ormcxx

