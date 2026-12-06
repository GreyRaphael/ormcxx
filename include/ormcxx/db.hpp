#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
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

template <typename Backend>
concept db_backend = requires(
    Backend& b, const Backend& cb, const connect_options& opts,
    std::string_view sql, std::span<const sql_value> params,
    std::span<const std::vector<sql_value>> batch_params) {
  { Backend::dialect_v } -> std::convertible_to<dialect_kind>;
  { b.open(opts) } -> std::same_as<expected<void, error>>;
  { b.close() };
  { cb.is_open() } -> std::convertible_to<bool>;
  { b.ping() } -> std::same_as<expected<void, error>>;
  { b.begin() } -> std::same_as<expected<void, error>>;
  { b.commit() } -> std::same_as<expected<void, error>>;
  { b.rollback() } -> std::same_as<expected<void, error>>;
  { b.execute(sql, params) } -> std::same_as<expected<std::uint64_t, error>>;
  {
    b.execute_insert_id(sql, params)
  } -> std::same_as<expected<std::int64_t, error>>;
  {
    b.execute_batch(sql, batch_params)
  } -> std::same_as<expected<std::uint64_t, error>>;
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
    out.fill('\0');
    const std::size_t n = std::min(v->size(), out.size());
    std::copy_n(v->data(), n, out.data());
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

}  // namespace detail

template <typename T>
concept query_row_type =
    entity_type<T> || sql_row_tuple<T> || sql_scalar<T>;

template <db_backend Backend>
class db {
 public:
  static constexpr dialect_kind dialect_v = Backend::dialect_v;

  class scoped_transaction {
   public:
    scoped_transaction(const scoped_transaction&) = delete;
    scoped_transaction& operator=(const scoped_transaction&) = delete;

    scoped_transaction(scoped_transaction&& other) noexcept
        : owner_(std::exchange(other.owner_, nullptr)),
          active_(std::exchange(other.active_, false)) {}

    scoped_transaction& operator=(scoped_transaction&& other) noexcept {
      if (this != &other) {
        if (active_ && owner_) {
          (void)owner_->rollback();
        }
        owner_ = std::exchange(other.owner_, nullptr);
        active_ = std::exchange(other.active_, false);
      }
      return *this;
    }

    ~scoped_transaction() {
      if (active_ && owner_) {
        (void)owner_->rollback();
      }
    }

    [[nodiscard]] expected<void, error> commit() {
      if (!active_ || !owner_) {
        return make_error(errc::transaction_failed,
                          "transaction is no longer active");
      }
      auto r = owner_->commit();
      if (r) {
        active_ = false;
      }
      return r;
    }

    [[nodiscard]] expected<void, error> rollback() {
      if (!active_ || !owner_) {
        return {};
      }
      active_ = false;
      return owner_->rollback();
    }

    [[nodiscard]] bool active() const noexcept { return active_; }

    template <query_row_type RowT, typename Callback, sql_bind_value... Args>
  [[nodiscard]] result<void> query_each(std::string_view sql, Callback&& cb,
                                        const Args&... args) {
    std::vector<sql_value> params;
    params.reserve(sizeof...(Args));
    (params.push_back(to_sql_value(args)), ...);
    if constexpr (uses_dollar_placeholders(dialect_v) && sizeof...(Args) > 0) {
      const auto rewritten = rewrite_pg_placeholders(sql);
      return query_each_built<RowT>(rewritten, params,
                                    std::forward<Callback>(cb));
    }
    else {
      return query_each_built<RowT>(sql, params, std::forward<Callback>(cb));
    }
  }

  template <query_row_type RowT, typename Callback>
  [[nodiscard]] result<void> query_each_built(std::string_view sql,
                                              std::span<const sql_value> params,
                                              Callback&& cb) {
    return backend_.query_rows(
        sql, params, [&](const auto& reader) -> result<bool> {
          RowT row{};
          auto dr = detail::decode_row(reader, row);
          if (!dr) {
            return unexpected<error>(std::move(dr).error());
          }
          return detail::invoke_each_row(cb, row);
        });
  }

 private:
    friend class db;
    scoped_transaction(db* owner, bool active) noexcept
        : owner_(owner), active_(active) {}

    db* owner_{nullptr};
    bool active_{false};
  };

  db() = default;
  ~db() { close(); }

  db(const db&) = delete;
  db& operator=(const db&) = delete;
  db(db&&) noexcept = default;
  db& operator=(db&&) noexcept = default;

  [[nodiscard]] static constexpr dialect_kind dialect() noexcept {
    return dialect_v;
  }

  [[nodiscard]] expected<void, error> open(const connect_options& opts) {
    return backend_.open(opts);
  }

  [[nodiscard]] expected<void, error> open(std::string_view database) {
    connect_options opts;
    opts.database = std::string(database);
    return open(opts);
  }

  void close() noexcept { backend_.close(); }

  [[nodiscard]] bool is_open() const noexcept { return backend_.is_open(); }

  [[nodiscard]] expected<void, error> ping() { return backend_.ping(); }

  [[nodiscard]] Backend& backend() noexcept { return backend_; }
  [[nodiscard]] const Backend& backend() const noexcept { return backend_; }

  template <entity_type T>
  [[nodiscard]] expected<void, error> create_table(bool if_not_exists = true) {
    auto res = backend_.execute(
        build_create_table_sql<T>(dialect_v, if_not_exists), {});
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return {};
  }

  template <entity_type T>
  [[nodiscard]] expected<void, error> drop_table(bool if_exists = true) {
    auto res =
        backend_.execute(build_drop_table_sql<T>(dialect_v, if_exists), {});
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return {};
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> insert(const T& obj) {
    const auto sql = build_insert_sql<T>(dialect_v, false);
    const auto params = detail::extract_insert_params(obj);
    return backend_.execute(sql, params);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> insert(std::span<const T> items) {
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_insert_sql<T>(dialect_v, false);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(detail::extract_insert_params(item));
    }
    return backend_.execute_batch(sql, batch);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> insert(
      const std::vector<T>& items) {
    return insert(std::span<const T>(items));
  }

  template <entity_type T>
  [[nodiscard]] expected<std::int64_t, error> insert_id(const T& obj) {
    using meta_t = entity_meta<T>;
    if constexpr (uses_dollar_placeholders(dialect_v) &&
                  !meta_t::has_auto_increment &&
                  meta_t::primary_key_count != 1) {
      return make_error(errc::unsupported,
                        "insert_id on PostgreSQL/DuckDB requires "
                        "auto_increment or single primary_key column");
    }
    const auto sql = build_insert_sql<T>(dialect_v, true);
    const auto params = detail::extract_insert_params(obj);
    return backend_.execute_insert_id(sql, params);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> upsert(const T& obj) {
    const auto sql = build_upsert_sql<T>(dialect_v);
    const auto params = detail::extract_upsert_params(obj, dialect_v);
    return backend_.execute(sql, params);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> upsert(std::span<const T> items) {
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_upsert_sql<T>(dialect_v);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(detail::extract_upsert_params(item, dialect_v));
    }
    return backend_.execute_batch(sql, batch);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> upsert(
      const std::vector<T>& items) {
    return upsert(std::span<const T>(items));
  }

  template <auto... Members, entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> update(const T& obj) {
    const auto sql = build_update_sql<T, Members...>(dialect_v);
    const auto params = detail::extract_update_params<T, Members...>(obj);
    return backend_.execute(sql, params);
  }

  template <auto... Members, entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> update(
      std::span<const T> items) {
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_update_sql<T, Members...>(dialect_v);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(detail::extract_update_params<T, Members...>(item));
    }
    return backend_.execute_batch(sql, batch);
  }

  template <auto... Members, entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> update(
      const std::vector<T>& items) {
    return update<Members...>(std::span<const T>(items));
  }

  template <entity_type T>
  [[nodiscard]] update_query<T, db*> update() {
    return update_query<T, db*>(this);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> remove(const T& obj) {
    const auto sql = build_remove_by_pk_sql<T>(dialect_v);
    const auto params = detail::extract_pk_params(obj);
    return backend_.execute(sql, params);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> remove(std::span<const T> items) {
    if (items.empty()) {
      return std::uint64_t{0};
    }
    const auto sql = build_remove_by_pk_sql<T>(dialect_v);
    std::vector<std::vector<sql_value>> batch;
    batch.reserve(items.size());
    for (const auto& item : items) {
      batch.push_back(detail::extract_pk_params(item));
    }
    return backend_.execute_batch(sql, batch);
  }

  template <entity_type T>
  [[nodiscard]] expected<std::uint64_t, error> remove(
      const std::vector<T>& items) {
    return remove(std::span<const T>(items));
  }

  template <entity_type T>
  [[nodiscard]] remove_query<T, db*> remove() {
    return remove_query<T, db*>(this);
  }

  template <entity_type T, sql_bind_value... PkArgs>
  [[nodiscard]] result<std::optional<T>> find(const PkArgs&... pks) {
    static_assert(entity_meta<T>::has_primary_key,
                  "find<T>(pk...) requires at least one primary_key");
    static_assert(detail::pk_args_match<T, PkArgs...>(),
                  "find<T>(pk...) arguments do not match primary_key columns");
    const auto sql = build_find_by_pk_sql<T>(dialect_v);
    std::vector<sql_value> params;
    params.reserve(sizeof...(PkArgs));
    (params.push_back(to_sql_value(pks)), ...);
    auto rows = query_built<T>(sql, params);
    if (!rows) {
      return unexpected<error>(std::move(rows).error());
    }
    if (rows->empty()) {
      return std::optional<T>{std::nullopt};
    }
    return std::optional<T>{std::move(rows->front())};
  }

  template <entity_type T, sql_bind_value... PkArgs>
  [[nodiscard]] result<std::uint64_t> erase(const PkArgs&... pks) {
    static_assert(entity_meta<T>::has_primary_key,
                  "erase<T>(pk...) requires at least one primary_key");
    static_assert(detail::pk_args_match<T, PkArgs...>(),
                  "erase<T>(pk...) arguments do not match primary_key columns");
    const auto sql = build_remove_by_pk_sql<T>(dialect_v);
    std::vector<sql_value> params;
    params.reserve(sizeof...(PkArgs));
    (params.push_back(to_sql_value(pks)), ...);
    return backend_.execute(sql, params);
  }

  template <entity_type T, sql_bind_value... PkArgs, auto... Members>
    requires(sizeof...(Members) > 0)
  [[nodiscard]] result<std::uint64_t> patch(const std::tuple<PkArgs...>& pks,
                                            field_assign<Members>... assigns) {
    using entity_t = std::remove_cvref_t<T>;
    static_assert(entity_meta<entity_t>::has_primary_key,
                  "patch<T>(...) requires at least one primary_key");
    static_assert(
        detail::pk_args_match<entity_t, PkArgs...>(),
        "patch<T>(...) primary key tuple does not match primary_key columns");
    static_assert(
        (std::same_as<typename field_assign<Members>::owner_type, entity_t> &&
         ...),
        "patch<T>(...) assignment targets a field from another entity");

    const auto sql = build_update_sql<entity_t, Members...>(dialect_v);
    std::vector<sql_value> params;
    params.reserve(sizeof...(Members) + sizeof...(PkArgs));
    (params.push_back(std::move(assigns.value)), ...);
    std::apply(
        [&](const auto&... pk_elems) {
          (params.push_back(to_sql_value(pk_elems)), ...);
        },
        pks);
    return backend_.execute(sql, params);
  }

  template <entity_type T, sql_bind_value PkArg, auto... Members>
    requires(sizeof...(Members) > 0 && entity_meta<T>::primary_key_count == 1)
  [[nodiscard]] result<std::uint64_t> patch(const PkArg& pk,
                                            field_assign<Members>... assigns) {
    return patch<T>(std::forward_as_tuple(pk), std::move(assigns)...);
  }

  template <entity_type T>
  [[nodiscard]] select_query<T, table_list<T>, table_list<T>, db*, T> from() {
    return select_query<T, table_list<T>, table_list<T>, db*, T>(this);
  }

  template <select_projection... Projs>
    requires(sizeof...(Projs) > 0)
  [[nodiscard]] auto select(Projs... projs) {
    using row_t =
        std::tuple<typename std::remove_cvref_t<Projs>::value_type...>;
    using proj_tables = detail::merge_proj_tables_t<Projs...>;
    select_starter<db*, row_t, proj_tables> starter{this, {}};
    starter.projections_.reserve(sizeof...(Projs));
    (starter.projections_.push_back(detail::projection_to_expr(projs)), ...);
    return starter;
  }

  template <sql_bind_value... Args>
  [[nodiscard]] expected<std::uint64_t, error> execute(std::string_view sql,
                                                       const Args&... args) {
    std::vector<sql_value> params;
    params.reserve(sizeof...(Args));
    (params.push_back(to_sql_value(args)), ...);
    if constexpr (uses_dollar_placeholders(dialect_v) &&
                  sizeof...(Args) > 0) {
      const auto rewritten = rewrite_pg_placeholders(sql);
      return backend_.execute(rewritten, params);
    }
    return backend_.execute(sql, params);
  }

  template <query_row_type RowT, sql_bind_value... Args>
  [[nodiscard]] expected<std::vector<RowT>, error> query(std::string_view sql,
                                                         const Args&... args) {
    std::vector<sql_value> params;
    params.reserve(sizeof...(Args));
    (params.push_back(to_sql_value(args)), ...);
    if constexpr (uses_dollar_placeholders(dialect_v) && sizeof...(Args) > 0) {
      const auto rewritten = rewrite_pg_placeholders(sql);
      return query_built<RowT>(rewritten, params);
    }
    else {
      return query_built<RowT>(sql, params);
    }
  }

  template <query_row_type RowT, sql_bind_value... Args>
  [[nodiscard]] expected<std::optional<RowT>, error> query_one(
      std::string_view sql, const Args&... args) {
    auto rows = query<RowT>(sql, args...);
    if (!rows) {
      return unexpected<error>(std::move(rows).error());
    }
    if (rows->empty()) {
      return std::optional<RowT>{std::nullopt};
    }
    return std::optional<RowT>{std::move((*rows).front())};
  }

  [[nodiscard]] expected<void, error> begin() { return backend_.begin(); }
  [[nodiscard]] expected<void, error> commit() { return backend_.commit(); }
  [[nodiscard]] expected<void, error> rollback() { return backend_.rollback(); }

  [[nodiscard]] expected<scoped_transaction, error> begin_transaction() {
    auto r = backend_.begin();
    if (!r) {
      return unexpected<error>(std::move(r).error());
    }
    return scoped_transaction(this, true);
  }

  template <typename Fn>
    requires std::invocable<Fn>
  auto transaction(Fn&& fn) {
    using ret_t = std::remove_cvref_t<std::invoke_result_t<Fn>>;
    auto tx = begin_transaction();
    if (!tx) {
      if constexpr (detail::is_expected_v<ret_t>) {
        return ret_t(unexpect, std::move(tx).error());
      }
      else {
        return expected<ret_t, error>(unexpect, std::move(tx).error());
      }
    }

    if constexpr (std::is_void_v<ret_t>) {
      std::invoke(std::forward<Fn>(fn));
      return tx->commit();
    }
    else if constexpr (detail::is_expected_v<ret_t>) {
      auto res = std::invoke(std::forward<Fn>(fn));
      if (!res) {
        (void)tx->rollback();
        return res;
      }
      auto cr = tx->commit();
      if (!cr) {
        return ret_t(unexpect, std::move(cr).error());
      }
      return res;
    }
    else {
      auto res = std::invoke(std::forward<Fn>(fn));
      auto cr = tx->commit();
      if (!cr) {
        return expected<ret_t, error>(unexpect, std::move(cr).error());
      }
      return expected<ret_t, error>(std::in_place, std::move(res));
    }
  }

  // Internal entrypoints used by select_query / update_query / remove_query
  [[nodiscard]] expected<std::uint64_t, error> execute_built(
      std::string_view sql, std::span<const sql_value> params) {
    return backend_.execute(sql, params);
  }

  template <query_row_type RowT>
  [[nodiscard]] expected<std::vector<RowT>, error> query_built(
      std::string_view sql, std::span<const sql_value> params) {
    std::vector<RowT> rows;
    auto res = backend_.query_rows(
        sql, params, [&](const auto& reader) -> expected<void, error> {
          RowT row{};
          auto dr = detail::decode_row(reader, row);
          if (!dr) {
            return dr;
          }
          rows.push_back(std::move(row));
          return {};
        });
    if (!res) {
      return unexpected<error>(std::move(res).error());
    }
    return rows;
  }

  template <query_row_type RowT, typename Callback, sql_bind_value... Args>
  [[nodiscard]] result<void> query_each(std::string_view sql, Callback&& cb,
                                        const Args&... args) {
    std::vector<sql_value> params;
    params.reserve(sizeof...(Args));
    (params.push_back(to_sql_value(args)), ...);
    if constexpr (uses_dollar_placeholders(dialect_v) && sizeof...(Args) > 0) {
      const auto rewritten = rewrite_pg_placeholders(sql);
      return query_each_built<RowT>(rewritten, params,
                                    std::forward<Callback>(cb));
    }
    else {
      return query_each_built<RowT>(sql, params, std::forward<Callback>(cb));
    }
  }

  template <query_row_type RowT, typename Callback>
  [[nodiscard]] result<void> query_each_built(std::string_view sql,
                                              std::span<const sql_value> params,
                                              Callback&& cb) {
    return backend_.query_rows(
        sql, params, [&](const auto& reader) -> result<bool> {
          RowT row{};
          auto dr = detail::decode_row(reader, row);
          if (!dr) {
            return unexpected<error>(std::move(dr).error());
          }
          return detail::invoke_each_row(cb, row);
        });
  }

 private:
  Backend backend_{};
};

}  // namespace ormcxx
