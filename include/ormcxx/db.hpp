#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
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
#include "ormcxx/sql.hpp"
#include "ormcxx/types.hpp"
#include "refl/refl.hpp"

namespace ormcxx {

template <typename Reader>
concept row_reader = requires(const Reader& r, std::size_t col) {
  { r.column_count() } -> std::convertible_to<std::size_t>;
  { r.is_null(col) } -> std::convertible_to<bool>;
  { r.get_bool(col) } -> std::same_as<expected<bool, error>>;
  { r.get_i64(col) } -> std::same_as<expected<std::int64_t, error>>;
  { r.get_u64(col) } -> std::same_as<expected<std::uint64_t, error>>;
  { r.get_double(col) } -> std::same_as<expected<double, error>>;
  { r.get_string(col) } -> std::same_as<expected<std::string, error>>;
  { r.get_blob(col) } -> std::same_as<expected<blob, error>>;
};

namespace detail {

struct probe_row_callback {
  template <row_reader Reader>
  expected<bool, error> operator()(const Reader&) const {
    return true;
  }
};

}  // namespace detail

template <typename Backend>
concept db_backend = requires(
    Backend& b, const Backend& cb, const typename Backend::options& opts,
    std::string_view sql, std::span<const sql_value> params,
    std::span<const std::vector<sql_value>> batch_params,
    typename Backend::prepared_statement& stmt,
    detail::probe_row_callback probe_cb) {
  typename Backend::options;
  typename Backend::prepared_statement;
  requires std::movable<typename Backend::prepared_statement>;
  requires !std::copyable<typename Backend::prepared_statement>;
  { Backend::dialect_v } -> std::convertible_to<dialect_kind>;
  { b.open_backend(opts) } -> std::same_as<result<void>>;
  { b.close() };
  { cb.is_open() } -> std::convertible_to<bool>;
  { cb.in_transaction() } -> std::convertible_to<bool>;
  { b.reset_prepared_epoch() };
  { b.ping() } -> std::same_as<result<void>>;
  { b.begin() } -> std::same_as<result<void>>;
  { b.commit() } -> std::same_as<result<void>>;
  { b.rollback() } -> std::same_as<result<void>>;
  { b.execute(sql, params) } -> std::same_as<result<std::uint64_t>>;
  { b.execute_insert_id(sql, params) } -> std::same_as<result<std::int64_t>>;
  { b.execute_batch(sql, batch_params) } -> std::same_as<result<std::uint64_t>>;
  { b.query_rows(sql, params, probe_cb) } -> std::same_as<result<void>>;
  {
    b.prepare(sql)
  } -> std::same_as<result<typename Backend::prepared_statement>>;
  { stmt.execute(params) } -> std::same_as<result<std::uint64_t>>;
  { stmt.query_rows(params, probe_cb) } -> std::same_as<result<void>>;
};

namespace detail {

template <typename T>
consteval std::size_t tuple_element_column_count() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (entity_type<U>) {
    return entity_meta<U>::column_count;
  }
  else {
    return 1;
  }
}

template <typename Tuple>
struct row_column_count_impl;

template <typename... Ts>
struct row_column_count_impl<std::tuple<Ts...>> {
  static constexpr std::size_t value =
      (std::size_t{0} + ... + tuple_element_column_count<Ts>());
};

template <typename RowT>
consteval std::size_t expected_row_columns() noexcept {
  using U = std::remove_cvref_t<RowT>;
  if constexpr (entity_type<U>) {
    return entity_meta<U>::column_count;
  }
  else if constexpr (sql_row_tuple<U>) {
    return row_column_count_impl<U>::value;
  }
  else {
    return 1;
  }
}

template <row_reader Reader, typename FieldT>
[[nodiscard]] inline expected<void, error> decode_scalar_non_null(
    const Reader& reader, std::size_t col, FieldT& out) {
  using U = std::remove_cvref_t<FieldT>;

  if constexpr (std::same_as<U, bool>) {
    auto v = reader.get_bool(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    out = *v;
    return {};
  }
  else if constexpr (std::is_enum_v<U>) {
    using under_t = std::underlying_type_t<U>;
    under_t raw{};
    auto r = decode_scalar_non_null(reader, col, raw);
    if (!r) {
      return r;
    }
    out = static_cast<U>(raw);
    return {};
  }
  else if constexpr (std::same_as<U, char>) {
    auto v = reader.get_i64(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    if (!std::in_range<signed char>(*v)) {
      return make_error(errc::type_conversion_failed,
                        "char column value out of range");
    }
    out = static_cast<char>(static_cast<signed char>(*v));
    return {};
  }
  else if constexpr (orm_integral<U>) {
    if constexpr (std::is_signed_v<U>) {
      auto v = reader.get_i64(col);
      if (!v) {
        return unexpected<error>(std::move(v).error());
      }
      if (!std::in_range<U>(*v)) {
        return make_error(errc::type_conversion_failed,
                          "signed integer column value out of range");
      }
      out = static_cast<U>(*v);
      return {};
    }
    else {
      auto v = reader.get_u64(col);
      if (!v) {
        return unexpected<error>(std::move(v).error());
      }
      if (!std::in_range<U>(*v)) {
        return make_error(errc::type_conversion_failed,
                          "unsigned integer column value out of range");
      }
      out = static_cast<U>(*v);
      return {};
    }
  }
  else if constexpr (orm_floating<U>) {
    auto v = reader.get_double(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    out = static_cast<U>(*v);
    return {};
  }
  else if constexpr (std::same_as<U, std::string>) {
    auto v = reader.get_string(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    out = std::move(*v);
    return {};
  }
  else if constexpr (std::same_as<U, std::chrono::year_month_day>) {
    auto v = reader.get_string(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    auto parsed = parse_iso_date(*v);
    if (!parsed) {
      return make_error(errc::type_conversion_failed,
                        "invalid ISO date string for year_month_day");
    }
    out = *parsed;
    return {};
  }
  else if constexpr (std::same_as<U, std::chrono::sys_days>) {
    auto v = reader.get_string(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    auto parsed = parse_iso_date(*v);
    if (!parsed) {
      return make_error(errc::type_conversion_failed,
                        "invalid ISO date string for sys_days");
    }
    out = std::chrono::sys_days{*parsed};
    return {};
  }
  else if constexpr (is_chrono_timestamp_v<U>) {
    auto v = reader.get_string(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    using dur_t = typename U::duration;
    auto parsed = parse_iso_timestamp<dur_t>(*v);
    if (!parsed) {
      return make_error(errc::type_conversion_failed,
                        "invalid ISO timestamp string for chrono::sys_time");
    }
    out = *parsed;
    return {};
  }
  else if constexpr (is_db_text_v<U>) {
    auto v = reader.get_string(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    out.value = std::move(*v);
    return {};
  }
  else if constexpr (is_char_array_v<U>) {
    auto v = reader.get_string(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    if (v->size() > out.size()) {
      return make_error(errc::buffer_limit_exceeded,
                        "column string exceeds std::array<char, N> capacity");
    }
    out.fill('\0');
    std::copy_n(v->data(), v->size(), out.data());
    return {};
  }
  else if constexpr (std::same_as<U, blob>) {
    auto v = reader.get_blob(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    out = std::move(*v);
    return {};
  }
  else if constexpr (std::same_as<U, std::vector<char>>) {
    auto v = reader.get_blob(col);
    if (!v) {
      return unexpected<error>(std::move(v).error());
    }
    out.resize(v->size());
    std::transform(v->begin(), v->end(), out.begin(),
                   [](std::byte b) { return static_cast<char>(b); });
    return {};
  }
  else {
    static_assert(sizeof(U) == 0, "unsupported column decode type");
    return {};
  }
}

template <row_reader Reader, typename FieldT>
[[nodiscard]] inline expected<void, error> decode_field(const Reader& reader,
                                                        std::size_t col,
                                                        FieldT& out) {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (is_optional_v<U>) {
    if (reader.is_null(col)) {
      out.reset();
      return {};
    }
    using inner_t = typename U::value_type;
    inner_t val{};
    auto r = decode_scalar_non_null(reader, col, val);
    if (!r) {
      return r;
    }
    out = std::move(val);
    return {};
  }
  else {
    if (reader.is_null(col)) {
      return make_error(errc::type_conversion_failed,
                        "unexpected NULL value for non-optional field");
    }
    return decode_scalar_non_null(reader, col, out);
  }
}

template <row_reader Reader, typename ElemT>
[[nodiscard]] inline expected<void, error> decode_tuple_element(
    const Reader& reader, std::size_t& col, ElemT& elem) {
  using U = std::remove_cvref_t<ElemT>;
  if constexpr (entity_type<U>) {
    return refl::for_each_field<expected<void, error>>(
        elem, [&](auto& field) -> expected<void, error> {
          return decode_field(reader, col++, field);
        });
  }
  else {
    return decode_field(reader, col++, elem);
  }
}

template <row_reader Reader, typename RowT>
[[nodiscard]] inline expected<void, error> decode_row(const Reader& reader,
                                                      RowT& row) {
  using U = std::remove_cvref_t<RowT>;
  constexpr std::size_t want_cols = expected_row_columns<U>();
  if (reader.column_count() != want_cols) {
    return make_error(errc::column_count_mismatch,
                      "query result column count mismatch");
  }

  if constexpr (entity_type<U>) {
    return refl::for_each_field<expected<void, error>>(
        row, [&](auto& field, auto info) -> expected<void, error> {
          return decode_field(reader, decltype(info)::index, field);
        });
  }
  else if constexpr (sql_row_tuple<U>) {
    std::size_t col = 0;
    expected<void, error> status{};
    std::apply(
        [&](auto&... elems) {
          auto step = [&](auto& elem) -> bool {
            status = decode_tuple_element(reader, col, elem);
            return status.has_value();
          };
          (step(elems) && ...);
        },
        row);
    return status;
  }
  else {
    return decode_field(reader, 0, row);
  }
}

template <entity_type T>
[[nodiscard]] inline std::vector<sql_value> extract_insert_params(
    const T& obj) {
  std::vector<sql_value> params;
  params.reserve(entity_meta<T>::insert_column_count);
  refl::for_each_field(obj, [&](const auto& field, auto info) {
    constexpr std::size_t I = decltype(info)::index;
    if constexpr (!entity_meta<T>::template column_meta<I>::skip_on_insert) {
      params.push_back(to_sql_value(field));
    }
  });
  return params;
}

template <entity_type T>
[[nodiscard]] inline std::vector<sql_value> extract_upsert_params(
    const T& obj, dialect_kind d) {
  using meta_t = entity_meta<T>;
  std::vector<sql_value> params;
  params.reserve(meta_t::column_count +
                 (d == dialect_kind::mysql ? meta_t::non_pk_column_count : 0));
  refl::for_each_field(
      obj, [&](const auto& field) { params.push_back(to_sql_value(field)); });
  if constexpr (meta_t::non_pk_column_count > 0) {
    if (d == dialect_kind::mysql) {
      [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        (params.push_back(
             to_sql_value(refl::get<meta_t::non_pk_column_indices[Is]>(obj))),
         ...);
      }(std::make_index_sequence<meta_t::non_pk_column_count>{});
    }
  }
  return params;
}

template <entity_type T, auto... Members>
[[nodiscard]] inline std::vector<sql_value> extract_update_params(
    const T& obj) {
  using meta_t = entity_meta<T>;
  std::vector<sql_value> params;
  if constexpr (sizeof...(Members) > 0) {
    params.reserve(sizeof...(Members) + meta_t::primary_key_count);
    (params.push_back(to_sql_value(
         refl::get<meta_t::template column_index<Members>()>(obj))),
     ...);
  }
  else {
    params.reserve(meta_t::non_pk_column_count + meta_t::primary_key_count);
    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
      (params.push_back(
           to_sql_value(refl::get<meta_t::non_pk_column_indices[Is]>(obj))),
       ...);
    }(std::make_index_sequence<meta_t::non_pk_column_count>{});
  }
  [&]<std::size_t... Is>(std::index_sequence<Is...>) {
    (params.push_back(
         to_sql_value(refl::get<meta_t::primary_key_indices[Is]>(obj))),
     ...);
  }(std::make_index_sequence<meta_t::primary_key_count>{});
  return params;
}

template <entity_type T>
[[nodiscard]] inline std::vector<sql_value> extract_pk_params(const T& obj) {
  using meta_t = entity_meta<T>;
  std::vector<sql_value> params;
  params.reserve(meta_t::primary_key_count);
  [&]<std::size_t... Is>(std::index_sequence<Is...>) {
    (params.push_back(
         to_sql_value(refl::get<meta_t::primary_key_indices[Is]>(obj))),
     ...);
  }(std::make_index_sequence<meta_t::primary_key_count>{});
  return params;
}

template <entity_type T, typename ArgsTuple, std::size_t... Is>
consteval bool pk_args_match_impl(std::index_sequence<Is...>) noexcept {
  using meta_t = entity_meta<T>;
  return (arg_matches_slot<
              typename meta_t::template column_meta<
                  meta_t::primary_key_indices[Is]>::value_type,
              std::tuple_element_t<Is, ArgsTuple>>() &&
          ...);
}

template <entity_type T, typename... PkArgs>
consteval bool pk_args_match() noexcept {
  using meta_t = entity_meta<T>;
  if constexpr (!meta_t::has_primary_key ||
                sizeof...(PkArgs) != meta_t::primary_key_count) {
    return false;
  }
  else {
    return pk_args_match_impl<T, std::tuple<PkArgs...>>(
        std::make_index_sequence<sizeof...(PkArgs)>{});
  }
}

template <typename Callback, typename RowT>
[[nodiscard]] inline result<bool> invoke_each_row(Callback& cb, RowT& row) {
  using ret_t = std::invoke_result_t<Callback&, RowT&&>;
  if constexpr (std::is_void_v<ret_t>) {
    std::invoke(cb, std::move(row));
    return true;
  }
  else if constexpr (std::same_as<std::remove_cvref_t<ret_t>, bool>) {
    return std::invoke(cb, std::move(row));
  }
  else if constexpr (std::same_as<std::remove_cvref_t<ret_t>, result<void>>) {
    auto r = std::invoke(cb, std::move(row));
    if (!r) {
      return unexpected<error>(std::move(r).error());
    }
    return true;
  }
  else if constexpr (std::same_as<std::remove_cvref_t<ret_t>, result<bool>>) {
    return std::invoke(cb, std::move(row));
  }
  else {
    static_assert(
        sizeof(Callback) == 0,
        "each callback must return void, bool, result<void>, or result<bool>");
    return false;
  }
}

template <sql_bind_value... Args>
[[nodiscard]] inline result<std::vector<sql_value>> bind_template_params(
    std::span<const std::optional<sql_value>> slots, const Args&... args) {
  std::vector<sql_value> extra_args;
  extra_args.reserve(sizeof...(Args));
  (extra_args.push_back(to_sql_value(args)), ...);
  return bind_slots_from_args(
      slots, extra_args, "too few arguments bound to prepared statement",
      "too many arguments bound to prepared statement");
}

template <dialect_kind Dialect, typename Fn, sql_bind_value... Args>
[[nodiscard]] inline auto invoke_with_sql_params(std::string_view sql, Fn&& fn,
                                                 const Args&... args) {
  std::vector<sql_value> params;
  params.reserve(sizeof...(Args));
  (params.push_back(to_sql_value(args)), ...);
  if constexpr (uses_dollar_placeholders(Dialect) && sizeof...(Args) > 0) {
    const auto rewritten = rewrite_pg_placeholders(sql);
    return std::invoke(std::forward<Fn>(fn), std::string_view(rewritten),
                       std::span<const sql_value>(params));
  }
  else {
    return std::invoke(std::forward<Fn>(fn), sql,
                       std::span<const sql_value>(params));
  }
}

}  // namespace detail

template <typename T>
concept query_row_type =
    entity_type<T> || sql_row_tuple<T> || sql_scalar<T>;

struct query_event {
  std::string_view sql{};
  std::size_t param_count{0};
  std::chrono::nanoseconds duration{0};
  errc error_code{errc::ok};
};

using query_observer = std::function<void(const query_event&)>;

template <db_backend Backend>
class db;

template <db_backend Backend>
class tx;

template <db_backend Backend>
class connection_pool;

namespace detail {

template <db_backend Backend>
struct db_state {
  Backend backend{};
  bool active_tx{false};
  query_observer observer{};
  std::shared_ptr<bool> session_epoch{std::make_shared<bool>(true)};
};

template <db_backend Backend, typename Fn>
auto observe_with_state(const std::shared_ptr<db_state<Backend>>& state,
                        std::string_view sql, std::size_t param_count,
                        Fn&& fn) {
  if (!state || !state->observer) {
    return std::invoke(std::forward<Fn>(fn));
  }
  const auto start = std::chrono::steady_clock::now();
  auto res = std::invoke(std::forward<Fn>(fn));
  const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - start);
  if (state->observer) {
    state->observer(query_event{
        sql,
        param_count,
        elapsed,
        res ? errc::ok : res.error().code,
    });
  }
  return res;
}

template <db_backend Backend>
[[nodiscard]] inline result<std::uint64_t> execute_built_with_state(
    const std::shared_ptr<db_state<Backend>>& state, std::string_view sql,
    std::span<const sql_value> params) {
  if (!state || !state->backend.is_open()) {
    return make_error(errc::not_connected,
                      "database or transaction handle is not active");
  }
  return observe_with_state(state, sql, params.size(),
                            [&] { return state->backend.execute(sql, params); });
}

template <query_row_type RowT, db_backend Backend>
[[nodiscard]] inline result<std::vector<RowT>> query_built_with_state(
    const std::shared_ptr<db_state<Backend>>& state, std::string_view sql,
    std::span<const sql_value> params) {
  if (!state || !state->backend.is_open()) {
    return make_error(errc::not_connected,
                      "database or transaction handle is not active");
  }
  std::vector<RowT> rows;
  auto res = observe_with_state(state, sql, params.size(), [&] {
    return state->backend.query_rows(
        sql, params, [&](const auto& reader) -> result<void> {
          RowT row{};
          auto dr = decode_row(reader, row);
          if (!dr) {
            return dr;
          }
          rows.push_back(std::move(row));
          return {};
        });
  });
  if (!res) {
    return unexpected<error>(std::move(res).error());
  }
  return rows;
}

template <query_row_type RowT, db_backend Backend, typename Callback>
[[nodiscard]] inline result<void> query_each_built_with_state(
    const std::shared_ptr<db_state<Backend>>& state, std::string_view sql,
    std::span<const sql_value> params, Callback&& cb) {
  if (!state || !state->backend.is_open()) {
    return make_error(errc::not_connected,
                      "database or transaction handle is not active");
  }
  return observe_with_state(state, sql, params.size(), [&] {
    return state->backend.query_rows(
        sql, params, [&](const auto& reader) -> result<bool> {
          RowT row{};
          auto dr = decode_row(reader, row);
          if (!dr) {
            return unexpected<error>(std::move(dr).error());
          }
          return invoke_each_row(cb, row);
        });
  });
}

template <db_backend Backend>
class executor_ref {
 public:
  executor_ref() = default;
  executor_ref(std::weak_ptr<db_state<Backend>> state,
               std::weak_ptr<bool> epoch, std::weak_ptr<bool> tx_alive = {},
               bool is_tx = false) noexcept
      : state_(std::move(state)),
        epoch_(std::move(epoch)),
        tx_alive_(std::move(tx_alive)),
        is_tx_(is_tx) {}

  [[nodiscard]] const executor_ref* operator->() const noexcept { return this; }

  [[nodiscard]] static constexpr dialect_kind dialect() noexcept {
    return Backend::dialect_v;
  }

  [[nodiscard]] result<std::uint64_t> execute_built(
      std::string_view sql, std::span<const sql_value> params) const {
    return execute_built_with_state(active_state(), sql, params);
  }

  template <query_row_type RowT>
  [[nodiscard]] result<std::vector<RowT>> query_built(
      std::string_view sql, std::span<const sql_value> params) const {
    return query_built_with_state<RowT>(active_state(), sql, params);
  }

  template <query_row_type RowT, typename Callback>
  [[nodiscard]] result<void> query_each_built(
      std::string_view sql, std::span<const sql_value> params,
      Callback&& cb) const {
    return query_each_built_with_state<RowT>(active_state(), sql, params,
                                             std::forward<Callback>(cb));
  }

 private:
  [[nodiscard]] std::shared_ptr<db_state<Backend>> active_state()
      const noexcept {
    auto e = epoch_.lock();
    if (!e || !*e) {
      return nullptr;
    }
    if (is_tx_) {
      auto t = tx_alive_.lock();
      if (!t || !*t) {
        return nullptr;
      }
    }
    auto s = state_.lock();
    return (s && s->backend.is_open()) ? s : nullptr;
  }

  std::weak_ptr<db_state<Backend>> state_{};
  std::weak_ptr<bool> epoch_{};
  std::weak_ptr<bool> tx_alive_{};
  bool is_tx_{false};
};

template <typename Derived, db_backend Backend>
class executor_base;

}  // namespace detail

template <db_backend Backend, query_row_type RowT, typename ParamsTuple>
class prepared_query {
 public:
  prepared_query(const prepared_query&) = delete;
  prepared_query& operator=(const prepared_query&) = delete;
  prepared_query(prepared_query&&) noexcept = default;
  prepared_query& operator=(prepared_query&&) noexcept = default;
  ~prepared_query() = default;

  template <sql_bind_value... Args>
    requires matching_params<ParamsTuple, Args...>
  [[nodiscard]] result<std::vector<RowT>> all(const Args&... args) {
    auto s = active_state();
    if (!s) {
      return make_error(errc::not_connected,
                        "prepared statement is no longer active");
    }
    auto params = detail::bind_template_params(slots_, args...);
    if (!params) {
      return unexpected<error>(std::move(params).error());
    }
    std::vector<RowT> rows;
    auto res = detail::observe_with_state(s, sql_, params->size(), [&] {
      return stmt_.query_rows(
          *params, [&](const auto& reader) -> result<void> {
            RowT row{};
            auto dr = detail::decode_row(reader, row);
            if (!dr) {
              return dr;
            }
            rows.push_back(std::move(row));
            return {};
          });
    });
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return rows;
  }

  template <sql_bind_value... Args>
    requires matching_params<ParamsTuple, Args...>
  [[nodiscard]] result<std::optional<RowT>> one(const Args&... args) {
    auto s = active_state();
    if (!s) {
      return make_error(errc::not_connected,
                        "prepared statement is no longer active");
    }
    auto params = detail::bind_template_params(slots_, args...);
    if (!params) {
      return unexpected<error>(std::move(params).error());
    }
    std::optional<RowT> out;
    auto res = detail::observe_with_state(s, sql_, params->size(), [&] {
      return stmt_.query_rows(
          *params, [&](const auto& reader) -> result<bool> {
            RowT row{};
            auto dr = detail::decode_row(reader, row);
            if (!dr) {
              return unexpected<error>(std::move(dr).error());
            }
            out = std::move(row);
            return false;
          });
    });
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return out;
  }

  template <typename Callback, sql_bind_value... Args>
    requires matching_params<ParamsTuple, Args...>
  [[nodiscard]] result<void> each(Callback&& cb, const Args&... args) {
    auto s = active_state();
    if (!s) {
      return make_error(errc::not_connected,
                        "prepared statement is no longer active");
    }
    auto params = detail::bind_template_params(slots_, args...);
    if (!params) {
      return unexpected<error>(std::move(params).error());
    }
    return detail::observe_with_state(s, sql_, params->size(), [&] {
      return stmt_.query_rows(
          *params, [&](const auto& reader) -> result<bool> {
            RowT row{};
            auto dr = detail::decode_row(reader, row);
            if (!dr) {
              return unexpected<error>(std::move(dr).error());
            }
            return detail::invoke_each_row(cb, row);
          });
    });
  }

 private:
  template <typename Derived, db_backend B>
  friend class detail::executor_base;

  prepared_query(typename Backend::prepared_statement stmt,
                 std::vector<std::optional<sql_value>> slots,
                 std::weak_ptr<detail::db_state<Backend>> state,
                 std::weak_ptr<bool> epoch, std::string sql) noexcept
      : stmt_(std::move(stmt)),
        slots_(std::move(slots)),
        state_(std::move(state)),
        epoch_(std::move(epoch)),
        sql_(std::move(sql)) {}

  [[nodiscard]] std::shared_ptr<detail::db_state<Backend>> active_state()
      const noexcept {
    auto e = epoch_.lock();
    if (!e || !*e) {
      return nullptr;
    }
    auto s = state_.lock();
    return (s && s->backend.is_open()) ? s : nullptr;
  }

  typename Backend::prepared_statement stmt_;
  std::vector<std::optional<sql_value>> slots_{};
  std::weak_ptr<detail::db_state<Backend>> state_{};
  std::weak_ptr<bool> epoch_{};
  std::string sql_{};
};

template <db_backend Backend, typename ParamsTuple>
class prepared_command {
 public:
  prepared_command(const prepared_command&) = delete;
  prepared_command& operator=(const prepared_command&) = delete;
  prepared_command(prepared_command&&) noexcept = default;
  prepared_command& operator=(prepared_command&&) noexcept = default;
  ~prepared_command() = default;

  template <sql_bind_value... Args>
    requires matching_params<ParamsTuple, Args...>
  [[nodiscard]] result<std::uint64_t> execute(const Args&... args) {
    auto s = active_state();
    if (!s) {
      return make_error(errc::not_connected,
                        "prepared command is no longer active");
    }
    auto params = detail::bind_template_params(slots_, args...);
    if (!params) {
      return unexpected<error>(std::move(params).error());
    }
    return detail::observe_with_state(s, sql_, params->size(),
                                      [&] { return stmt_.execute(*params); });
  }

 private:
  template <typename Derived, db_backend B>
  friend class detail::executor_base;

  prepared_command(typename Backend::prepared_statement stmt,
                   std::vector<std::optional<sql_value>> slots,
                   std::weak_ptr<detail::db_state<Backend>> state,
                   std::weak_ptr<bool> epoch, std::string sql) noexcept
      : stmt_(std::move(stmt)),
        slots_(std::move(slots)),
        state_(std::move(state)),
        epoch_(std::move(epoch)),
        sql_(std::move(sql)) {}

  [[nodiscard]] std::shared_ptr<detail::db_state<Backend>> active_state()
      const noexcept {
    auto e = epoch_.lock();
    if (!e || !*e) {
      return nullptr;
    }
    auto s = state_.lock();
    return (s && s->backend.is_open()) ? s : nullptr;
  }

  typename Backend::prepared_statement stmt_;
  std::vector<std::optional<sql_value>> slots_{};
  std::weak_ptr<detail::db_state<Backend>> state_{};
  std::weak_ptr<bool> epoch_{};
  std::string sql_{};
};

namespace detail {

template <typename Derived, db_backend Backend>
class executor_base {
 public:
  using backend_type = Backend;
  static constexpr dialect_kind dialect_v = Backend::dialect_v;

  [[nodiscard]] static constexpr dialect_kind dialect() noexcept {
    return dialect_v;
  }

  template <entity_type T>
  [[nodiscard]] result<void> create_table(bool if_not_exists = true) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_create_table_sql<T>(dialect_v, if_not_exists);
    auto res = observe_call(*b, sql, 0,
                            [&] { return (*b)->execute(sql, {}); });
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return {};
  }

  template <entity_type T>
  [[nodiscard]] result<void> drop_table(bool if_exists = true) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_drop_table_sql<T>(dialect_v, if_exists);
    auto res = observe_call(*b, sql, 0,
                            [&] { return (*b)->execute(sql, {}); });
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return {};
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> insert(const T& obj) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_insert_sql<T>(dialect_v, false);
    const auto params = extract_insert_params(obj);
    return observe_call(*b, sql, params.size(),
                        [&] { return (*b)->execute(sql, params); });
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> insert(std::span<const T> items) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_insert_sql<T>(dialect_v, false);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(extract_insert_params(item));
    }
    return observe_call(
        *b, sql, batch.size() * batch.front().size(),
        [&] { return (*b)->execute_batch(sql, batch); });
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> insert(const std::vector<T>& items) {
    return insert(std::span<const T>(items));
  }

  template <entity_type T>
  [[nodiscard]] result<std::int64_t> insert_id(const T& obj) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    using meta_t = entity_meta<T>;
    if constexpr (uses_dollar_placeholders(dialect_v) &&
                  !meta_t::has_auto_increment &&
                  meta_t::primary_key_count != 1) {
      return make_error(errc::unsupported,
                        "insert_id on PostgreSQL/DuckDB requires "
                        "auto_increment or single primary_key column");
    }
    const auto sql = build_insert_sql<T>(dialect_v, true);
    const auto params = extract_insert_params(obj);
    return observe_call(*b, sql, params.size(),
                        [&] { return (*b)->execute_insert_id(sql, params); });
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> upsert(const T& obj) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_upsert_sql<T>(dialect_v);
    const auto params = extract_upsert_params(obj, dialect_v);
    return observe_call(*b, sql, params.size(),
                        [&] { return (*b)->execute(sql, params); });
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> upsert(std::span<const T> items) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_upsert_sql<T>(dialect_v);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(extract_upsert_params(item, dialect_v));
    }
    return observe_call(
        *b, sql, batch.size() * batch.front().size(),
        [&] { return (*b)->execute_batch(sql, batch); });
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> upsert(const std::vector<T>& items) {
    return upsert(std::span<const T>(items));
  }

  template <auto... Members, entity_type T>
  [[nodiscard]] result<std::uint64_t> update(const T& obj) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_update_sql<T, Members...>(dialect_v);
    const auto params = extract_update_params<T, Members...>(obj);
    return observe_call(*b, sql, params.size(),
                        [&] { return (*b)->execute(sql, params); });
  }

  template <auto... Members, entity_type T>
  [[nodiscard]] result<std::uint64_t> update(std::span<const T> items) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_update_sql<T, Members...>(dialect_v);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(extract_update_params<T, Members...>(item));
    }
    return observe_call(
        *b, sql, batch.size() * batch.front().size(),
        [&] { return (*b)->execute_batch(sql, batch); });
  }

  template <auto... Members, entity_type T>
  [[nodiscard]] result<std::uint64_t> update(const std::vector<T>& items) {
    return update<Members...>(std::span<const T>(items));
  }

  template <entity_type T>
  [[nodiscard]] update_query<T, detail::executor_ref<Backend>> update() {
    return update_query<T, detail::executor_ref<Backend>>(
        self().make_executor_ref());
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> remove(const T& obj) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_remove_by_pk_sql<T>(dialect_v);
    const auto params = extract_pk_params(obj);
    return observe_call(*b, sql, params.size(),
                        [&] { return (*b)->execute(sql, params); });
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> remove(std::span<const T> items) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_remove_by_pk_sql<T>(dialect_v);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(extract_pk_params(item));
    }
    return observe_call(
        *b, sql, batch.size() * batch.front().size(),
        [&] { return (*b)->execute_batch(sql, batch); });
  }

  template <entity_type T>
  [[nodiscard]] result<std::uint64_t> remove(const std::vector<T>& items) {
    return remove(std::span<const T>(items));
  }

  template <entity_type T>
  [[nodiscard]] remove_query<T, detail::executor_ref<Backend>> remove() {
    return remove_query<T, detail::executor_ref<Backend>>(
        self().make_executor_ref());
  }

  template <entity_type T, sql_bind_value... PkArgs>
  [[nodiscard]] result<std::optional<T>> find(const PkArgs&... pks) {
    static_assert(entity_meta<T>::has_primary_key,
                  "find<T>(pk...) requires at least one primary_key");
    static_assert(pk_args_match<T, PkArgs...>(),
                  "find<T>(pk...) arguments do not match primary_key columns");
    const auto sql = build_find_by_pk_sql<T>(dialect_v);
    std::vector<sql_value> params;
    params.reserve(sizeof...(PkArgs));
    (params.push_back(to_sql_value(pks)), ...);
    std::optional<T> out;
    auto res = query_each_built<T>(
        sql, params, [&](T&& row) -> bool {
          out = std::move(row);
          return false;
        });
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return out;
  }

  template <entity_type T, sql_bind_value... PkArgs>
  [[nodiscard]] result<std::uint64_t> erase(const PkArgs&... pks) {
    static_assert(entity_meta<T>::has_primary_key,
                  "erase<T>(pk...) requires at least one primary_key");
    static_assert(pk_args_match<T, PkArgs...>(),
                  "erase<T>(pk...) arguments do not match primary_key columns");
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_remove_by_pk_sql<T>(dialect_v);
    std::vector<sql_value> params;
    params.reserve(sizeof...(PkArgs));
    (params.push_back(to_sql_value(pks)), ...);
    return observe_call(*b, sql, params.size(),
                        [&] { return (*b)->execute(sql, params); });
  }

  template <entity_type T, sql_bind_value... PkArgs, auto... Members>
    requires(sizeof...(Members) > 0)
  [[nodiscard]] result<std::uint64_t> patch(const std::tuple<PkArgs...>& pks,
                                            field_assign<Members>... assigns) {
    using entity_t = std::remove_cvref_t<T>;
    static_assert(entity_meta<entity_t>::has_primary_key,
                  "patch<T>(...) requires at least one primary_key");
    static_assert(
        pk_args_match<entity_t, PkArgs...>(),
        "patch<T>(...) primary key tuple does not match primary_key columns");
    static_assert(
        (std::same_as<typename field_assign<Members>::owner_type, entity_t> &&
         ...),
        "patch<T>(...) assignment targets a field from another entity");

    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    const auto sql = build_update_sql<entity_t, Members...>(dialect_v);
    std::vector<sql_value> params;
    params.reserve(sizeof...(Members) + sizeof...(PkArgs));
    (params.push_back(std::move(assigns.value)), ...);
    std::apply(
        [&](const auto&... pk_elems) {
          (params.push_back(to_sql_value(pk_elems)), ...);
        },
        pks);
    return observe_call(*b, sql, params.size(),
                        [&] { return (*b)->execute(sql, params); });
  }

  template <entity_type T, sql_bind_value PkArg, auto... Members>
    requires(sizeof...(Members) > 0 && entity_meta<T>::primary_key_count == 1)
  [[nodiscard]] result<std::uint64_t> patch(const PkArg& pk,
                                            field_assign<Members>... assigns) {
    return patch<T>(std::forward_as_tuple(pk), std::move(assigns)...);
  }

  template <entity_type T>
  [[nodiscard]] select_query<T, table_list<T>, table_list<T>,
                             detail::executor_ref<Backend>, T>
  from() {
    return select_query<T, table_list<T>, table_list<T>,
                        detail::executor_ref<Backend>, T>(
        self().make_executor_ref());
  }

  template <select_projection... Projs>
    requires(sizeof...(Projs) > 0)
  [[nodiscard]] auto select(Projs... projs) {
    using row_t =
        std::tuple<typename std::remove_cvref_t<Projs>::value_type...>;
    using proj_tables = merge_proj_tables_t<Projs...>;
    select_starter<detail::executor_ref<Backend>, row_t, proj_tables> starter{
        self().make_executor_ref(), {}};
    starter.projections_.reserve(sizeof...(Projs));
    (starter.projections_.push_back(projection_to_expr(projs)), ...);
    return starter;
  }

  template <sql_bind_value... Args>
  [[nodiscard]] result<std::uint64_t> execute(std::string_view sql,
                                              const Args&... args) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    return invoke_with_sql_params<dialect_v>(
        sql,
        [&](std::string_view final_sql, std::span<const sql_value> params) {
          return observe_call(*b, final_sql, params.size(), [&] {
            return (*b)->execute(final_sql, params);
          });
        },
        args...);
  }

  template <query_row_type RowT, sql_bind_value... Args>
  [[nodiscard]] result<std::vector<RowT>> query(std::string_view sql,
                                                const Args&... args) {
    return invoke_with_sql_params<dialect_v>(
        sql,
        [&](std::string_view final_sql, std::span<const sql_value> params) {
          return query_built<RowT>(final_sql, params);
        },
        args...);
  }

  template <query_row_type RowT, sql_bind_value... Args>
  [[nodiscard]] result<std::optional<RowT>> query_one(std::string_view sql,
                                                      const Args&... args) {
    std::optional<RowT> out;
    auto res = query_each<RowT>(
        sql,
        [&](RowT&& row) -> bool {
          out = std::move(row);
          return false;
        },
        args...);
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return out;
  }

  template <query_row_type RowT, typename Callback, sql_bind_value... Args>
  [[nodiscard]] result<void> query_each(std::string_view sql, Callback&& cb,
                                        const Args&... args) {
    return invoke_with_sql_params<dialect_v>(
        sql,
        [&](std::string_view final_sql, std::span<const sql_value> params) {
          return query_each_built<RowT>(final_sql, params,
                                        std::forward<Callback>(cb));
        },
        args...);
  }

  template <entity_type T, typename Tables, typename ProjTables, typename DB,
            typename RowT, typename JoinParams, typename WhereParams,
            typename HavingParams>
    requires table_list_is_subset_v<ProjTables, Tables>
  [[nodiscard]] auto prepare(
      const select_query<T, Tables, ProjTables, DB, RowT, JoinParams,
                         WhereParams, HavingParams>& q)
      -> result<prepared_query<
          Backend, RowT,
          typename select_query<T, Tables, ProjTables, DB, RowT, JoinParams,
                                WhereParams, HavingParams>::params_type>> {
    using query_t = select_query<T, Tables, ProjTables, DB, RowT, JoinParams,
                                 WhereParams, HavingParams>;
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    auto tmpl = q.build_template(dialect_v);
    if (!tmpl) {
      return unexpected<error>(std::move(tmpl).error());
    }
    auto stmt = (*b)->prepare(tmpl->sql);
    if (!stmt) {
      return unexpected<error>(std::move(stmt).error());
    }
    return prepared_query<Backend, RowT, typename query_t::params_type>(
        std::move(*stmt), std::move(tmpl->slots), b->state,
        b->state->session_epoch, std::move(tmpl->sql));
  }

  template <entity_type T, typename DB, typename Params>
  [[nodiscard]] result<prepared_command<Backend, Params>> prepare(
      const update_where_stage<T, DB, Params>& q) {
    return prepare_command_impl<Params>(q.build_template(dialect_v));
  }

  template <entity_type T, typename DB, typename Params>
  [[nodiscard]] result<prepared_command<Backend, Params>> prepare(
      const remove_where_stage<T, DB, Params>& q) {
    return prepare_command_impl<Params>(q.build_template(dialect_v));
  }

 protected:
  executor_base() = default;
  ~executor_base() = default;
  executor_base(const executor_base&) = default;
  executor_base& operator=(const executor_base&) = default;
  executor_base(executor_base&&) noexcept = default;
  executor_base& operator=(executor_base&&) noexcept = default;

 private:
  template <entity_type AnyT, typename AnyTables, typename AnyProjTables,
            typename AnyDB, typename AnyRow, typename AnyJP, typename AnyWP,
            typename AnyHP>
  friend class ::ormcxx::select_query;

  template <entity_type AnyT, typename AnyDB, typename AnyParams>
  friend class ::ormcxx::update_where_stage;

  template <entity_type AnyT, typename AnyDB, typename AnyParams>
  friend class ::ormcxx::remove_where_stage;

  struct backend_access {
    std::shared_ptr<db_state<Backend>> state;
    [[nodiscard]] Backend* operator->() const noexcept {
      return &state->backend;
    }
    [[nodiscard]] Backend* get() const noexcept { return &state->backend; }
  };

  template <typename Fn>
  static auto observe_call(const backend_access& access, std::string_view sql,
                           std::size_t param_count, Fn&& fn) {
    return observe_with_state(access.state, sql, param_count,
                              std::forward<Fn>(fn));
  }

  template <query_row_type RowT>
  [[nodiscard]] result<std::vector<RowT>> query_built(
      std::string_view sql, std::span<const sql_value> params) {
    auto s = self().active_state();
    return query_built_with_state<RowT>(s, sql, params);
  }

  template <query_row_type RowT, typename Callback>
  [[nodiscard]] result<void> query_each_built(std::string_view sql,
                                              std::span<const sql_value> params,
                                              Callback&& cb) {
    auto s = self().active_state();
    return query_each_built_with_state<RowT>(s, sql, params,
                                             std::forward<Callback>(cb));
  }

  [[nodiscard]] Derived& self() noexcept { return static_cast<Derived&>(*this); }
  [[nodiscard]] const Derived& self() const noexcept {
    return static_cast<const Derived&>(*this);
  }

  [[nodiscard]] result<backend_access> active_backend() noexcept {
    auto s = self().active_state();
    if (!s) {
      return make_error(errc::not_connected,
                        "database or transaction handle is not active");
    }
    return backend_access{std::move(s)};
  }

  template <typename Params>
  [[nodiscard]] result<prepared_command<Backend, Params>> prepare_command_impl(
      result<prepared_template> tmpl) {
    auto b = active_backend();
    if (!b) {
      return unexpected<error>(std::move(b).error());
    }
    if (!tmpl) {
      return unexpected<error>(std::move(tmpl).error());
    }
    auto stmt = (*b)->prepare(tmpl->sql);
    if (!stmt) {
      return unexpected<error>(std::move(stmt).error());
    }
    return prepared_command<Backend, Params>(
        std::move(*stmt), std::move(tmpl->slots), b->state,
        b->state->session_epoch, std::move(tmpl->sql));
  }
};

}  // namespace detail

/**
 * @brief Move-only explicit transaction handle passed to db::transaction().
 * Automatically rolls back on destruction unless committed or rolled back.
 */
template <db_backend Backend>
class tx : public detail::executor_base<tx<Backend>, Backend> {
 public:
  tx(const tx&) = delete;
  tx& operator=(const tx&) = delete;

  tx(tx&& other) noexcept
      : state_(std::move(other.state_)),
        tx_alive_(std::move(other.tx_alive_)),
        active_(std::exchange(other.active_, false)) {}

  tx& operator=(tx&& other) noexcept {
    if (this != &other) {
      release_rollback();
      state_ = std::move(other.state_);
      tx_alive_ = std::move(other.tx_alive_);
      active_ = std::exchange(other.active_, false);
    }
    return *this;
  }

  ~tx() { release_rollback(); }

  [[nodiscard]] result<void> commit() {
    if (!active_) {
      return make_error(errc::transaction_failed,
                        "transaction is no longer active");
    }
    auto s = state_.lock();
    if (!s || !s->backend.is_open()) {
      active_ = false;
      if (tx_alive_) {
        *tx_alive_ = false;
        tx_alive_.reset();
      }
      return make_error(errc::not_connected,
                        "database connection is no longer open");
    }
    auto r = s->backend.commit();
    if (r) {
      active_ = false;
      s->active_tx = false;
      if (tx_alive_) {
        *tx_alive_ = false;
        tx_alive_.reset();
      }
    }
    return r;
  }

  [[nodiscard]] result<void> rollback() {
    if (!active_) {
      return make_error(errc::transaction_failed,
                        "transaction is no longer active");
    }
    active_ = false;
    if (tx_alive_) {
      *tx_alive_ = false;
      tx_alive_.reset();
    }
    auto s = state_.lock();
    if (!s || !s->backend.is_open()) {
      return make_error(errc::not_connected,
                        "database connection is no longer open");
    }
    auto r = s->backend.rollback();
    if (r) {
      s->active_tx = false;
    }
    return r;
  }

  [[nodiscard]] bool is_active() const noexcept {
    if (!active_) {
      return false;
    }
    auto s = state_.lock();
    return s && s->backend.is_open();
  }

 private:
  friend class db<Backend>;
  friend class detail::executor_base<tx<Backend>, Backend>;

  explicit tx(std::weak_ptr<detail::db_state<Backend>> state,
              std::shared_ptr<bool> tx_alive) noexcept
      : state_(std::move(state)),
        tx_alive_(std::move(tx_alive)),
        active_(!state_.expired()) {}

  void release_rollback() noexcept {
    if (active_) {
      active_ = false;
      if (tx_alive_) {
        *tx_alive_ = false;
        tx_alive_.reset();
      }
      if (auto s = state_.lock()) {
        if (!s->backend.is_open()) {
          s->active_tx = false;
        }
        else {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
          try {
            if (s->backend.rollback()) {
              s->active_tx = false;
            }
          }
          catch (...) {
          }
#else
          if (s->backend.rollback()) {
            s->active_tx = false;
          }
#endif
        }
      }
    }
    state_.reset();
  }

  [[nodiscard]] std::shared_ptr<detail::db_state<Backend>>
  active_state() noexcept {
    if (!active_) {
      return nullptr;
    }
    auto s = state_.lock();
    return (s && s->backend.is_open()) ? s : nullptr;
  }

  [[nodiscard]] detail::executor_ref<Backend> make_executor_ref()
      const noexcept {
    if (!active_) {
      return {};
    }
    auto s = state_.lock();
    return detail::executor_ref<Backend>(
        state_, s ? s->session_epoch : std::weak_ptr<bool>{}, tx_alive_, true);
  }

  std::weak_ptr<detail::db_state<Backend>> state_{};
  std::shared_ptr<bool> tx_alive_{};
  bool active_{false};
};

/**
 * @brief Owning move-only database session constructed exclusively via open().
 */
template <db_backend Backend>
class db : public detail::executor_base<db<Backend>, Backend> {
 public:
  using options_type = typename Backend::options;

  template <typename B = Backend>
    requires std::default_initializable<typename B::options>
  [[nodiscard]] static result<db> open() {
    return open(typename B::options{});
  }

  [[nodiscard]] static result<db> open(const typename Backend::options& opts) {
    Backend b;
    auto r = b.open_backend(opts);
    if (!r) {
      return unexpected<error>(std::move(r).error());
    }
    return db(std::move(b));
  }

  ~db() { close(); }

  db(const db&) = delete;
  db& operator=(const db&) = delete;
  db(db&&) noexcept = default;
  db& operator=(db&& other) noexcept {
    if (this != &other) {
      close();
      state_ = std::move(other.state_);
    }
    return *this;
  }

  void close() noexcept {
    if (state_) {
      if (state_->session_epoch) {
        *state_->session_epoch = false;
      }
      state_->backend.close();
      state_->active_tx = false;
    }
  }

  void reset_session_for_pool() noexcept {
    if (!state_) {
      return;
    }
    state_->observer = nullptr;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      if (state_->session_epoch) {
        *state_->session_epoch = false;
      }
      state_->session_epoch = std::make_shared<bool>(true);
      if constexpr (requires(Backend& b) { b.reset_prepared_epoch(); }) {
        state_->backend.reset_prepared_epoch();
      }
    }
    catch (...) {
      close();
    }
#else
    if (state_->session_epoch) {
      *state_->session_epoch = false;
    }
    state_->session_epoch = std::make_shared<bool>(true);
    if constexpr (requires(Backend& b) { b.reset_prepared_epoch(); }) {
      state_->backend.reset_prepared_epoch();
    }
#endif
  }

  [[nodiscard]] bool is_open() const noexcept {
    return state_ != nullptr && state_->backend.is_open();
  }

  [[nodiscard]] result<void> ping() {
    if (!state_) {
      return make_error(errc::not_connected, "database connection is not open");
    }
    return state_->backend.ping();
  }

  [[nodiscard]] bool in_transaction() const noexcept {
    if (!state_ || !state_->backend.is_open()) {
      return false;
    }
    if (state_->active_tx) {
      return true;
    }
    if constexpr (requires(const Backend& b) {
                    { b.in_transaction() } -> std::convertible_to<bool>;
                  }) {
      return state_->backend.in_transaction();
    }
    return false;
  }

  [[nodiscard]] Backend& backend() noexcept { return state_->backend; }
  [[nodiscard]] const Backend& backend() const noexcept {
    return state_->backend;
  }
  [[nodiscard]] Backend* backend_ptr() noexcept {
    return state_ ? &state_->backend : nullptr;
  }
  [[nodiscard]] const Backend* backend_ptr() const noexcept {
    return state_ ? &state_->backend : nullptr;
  }

  void set_query_observer(query_observer cb) {
    if (state_) {
      state_->observer = std::move(cb);
    }
  }

  void clear_query_observer() noexcept {
    if (state_) {
      state_->observer = nullptr;
    }
  }

  [[nodiscard]] result<tx<Backend>> begin_transaction() {
    if (!state_ || !state_->backend.is_open()) {
      return make_error(errc::not_connected, "database connection is not open");
    }
    if (state_->active_tx) {
      return make_error(errc::transaction_failed,
                        "transaction is already active on this connection");
    }
    auto tx_alive = std::make_shared<bool>(true);
    auto r = state_->backend.begin();
    if (!r) {
      return unexpected<error>(std::move(r).error());
    }
    state_->active_tx = true;
    return tx<Backend>(state_, std::move(tx_alive));
  }

  template <typename Fn>
    requires std::invocable<Fn, tx<Backend>&>
  auto transaction(Fn&& fn) {
    using ret_t = std::remove_cvref_t<std::invoke_result_t<Fn, tx<Backend>&>>;
    constexpr bool any_expected_ret = detail::is_expected_v<ret_t>;
    constexpr bool expected_error_ret =
        any_expected_ret &&
        std::constructible_from<typename detail::unwrap_expected_error_t<ret_t>,
                                error>;
    auto handle = begin_transaction();
    if (!handle) {
      if constexpr (expected_error_ret) {
        return ret_t(unexpect, std::move(handle).error());
      }
      else {
        return expected<ret_t, error>(unexpect, std::move(handle).error());
      }
    }

    if constexpr (std::is_void_v<ret_t>) {
      std::invoke(std::forward<Fn>(fn), *handle);
      if (!handle->is_active()) {
        return result<void>{};
      }
      return handle->commit();
    }
    else if constexpr (expected_error_ret) {
      auto res = std::invoke(std::forward<Fn>(fn), *handle);
      if (!res) {
        if (handle->is_active()) {
          (void)handle->rollback();
        }
        return res;
      }
      if (handle->is_active()) {
        auto cr = handle->commit();
        if (!cr) {
          return ret_t(unexpect, std::move(cr).error());
        }
      }
      return res;
    }
    else if constexpr (any_expected_ret) {
      auto res = std::invoke(std::forward<Fn>(fn), *handle);
      if (!res) {
        if (handle->is_active()) {
          (void)handle->rollback();
        }
        return expected<ret_t, error>(std::in_place, std::move(res));
      }
      if (handle->is_active()) {
        auto cr = handle->commit();
        if (!cr) {
          return expected<ret_t, error>(unexpect, std::move(cr).error());
        }
      }
      return expected<ret_t, error>(std::in_place, std::move(res));
    }
    else {
      auto res = std::invoke(std::forward<Fn>(fn), *handle);
      if (handle->is_active()) {
        auto cr = handle->commit();
        if (!cr) {
          return expected<ret_t, error>(unexpect, std::move(cr).error());
        }
      }
      return expected<ret_t, error>(std::in_place, std::move(res));
    }
  }

 private:
  friend Backend;
  friend class detail::executor_base<db<Backend>, Backend>;
  template <db_backend B>
  friend class connection_pool;

  [[nodiscard]] bool has_active_tx() const noexcept {
    return state_ != nullptr && state_->active_tx;
  }

  explicit db(Backend&& backend)
      : state_(std::make_shared<detail::db_state<Backend>>(
            detail::db_state<Backend>{std::move(backend), false})) {}

  [[nodiscard]] std::shared_ptr<detail::db_state<Backend>>
  active_state() noexcept {
    return (state_ && state_->backend.is_open()) ? state_ : nullptr;
  }

  [[nodiscard]] detail::executor_ref<Backend> make_executor_ref()
      const noexcept {
    return detail::executor_ref<Backend>(
        state_, state_ ? state_->session_epoch : std::weak_ptr<bool>{});
  }

  std::shared_ptr<detail::db_state<Backend>> state_{};
};

template <typename E>
concept executor = requires(E& e) {
  typename std::remove_cvref_t<E>::backend_type;
  { e.dialect() } -> std::same_as<dialect_kind>;
  { e.execute(std::string_view{}) } -> std::same_as<result<std::uint64_t>>;
};

}  // namespace ormcxx
