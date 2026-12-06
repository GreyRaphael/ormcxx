#pragma once

#include <string_view>
#include <tuple>
#include <utility>

#include "ormcxx/expected.hpp"
#include "ormcxx/schema.hpp"

#define ORMCXX_DETAIL_CAT_IMPL(a, b) a##b
#define ORMCXX_DETAIL_CAT(a, b) ORMCXX_DETAIL_CAT_IMPL(a, b)

#define ORMCXX_DETAIL_EXPAND(x) x
#define ORMCXX_DETAIL_CALL(Macro, Args) ORMCXX_DETAIL_EXPAND(Macro Args)
#define ORMCXX_DETAIL_INVOKE(Macro, Args) ORMCXX_DETAIL_EXPAND(Macro Args)

#define ORMCXX_DETAIL_FIELD_1(Member)                                          \
  ::refl::field<&_ormcxx_entity_t::Member>()

#define ORMCXX_DETAIL_FIELD_N(Member, ...)                                     \
  ::refl::field<&_ormcxx_entity_t::Member>(__VA_ARGS__)

#define ORMCXX_DETAIL_PICK_FIELD(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, \
                                 _12, _13, _14, _15, _16, Name, ...)           \
  Name

// Optional field descriptor helper used inside ORMCXX_TABLE /
// ORMCXX_INTRUSIVE_TABLE; supports 0 to 15 trailing attributes per field.
#define ORMCXX_FIELD(...)                                                      \
  ORMCXX_DETAIL_INVOKE(                                                        \
      ORMCXX_DETAIL_CALL(ORMCXX_DETAIL_PICK_FIELD,                             \
                         (__VA_ARGS__, ORMCXX_DETAIL_FIELD_N,                  \
                          ORMCXX_DETAIL_FIELD_N, ORMCXX_DETAIL_FIELD_N,        \
                          ORMCXX_DETAIL_FIELD_N, ORMCXX_DETAIL_FIELD_N,        \
                          ORMCXX_DETAIL_FIELD_N, ORMCXX_DETAIL_FIELD_N,        \
                          ORMCXX_DETAIL_FIELD_N, ORMCXX_DETAIL_FIELD_N,        \
                          ORMCXX_DETAIL_FIELD_N, ORMCXX_DETAIL_FIELD_N,        \
                          ORMCXX_DETAIL_FIELD_N, ORMCXX_DETAIL_FIELD_N,        \
                          ORMCXX_DETAIL_FIELD_N, ORMCXX_DETAIL_FIELD_N,        \
                          ORMCXX_DETAIL_FIELD_1, _dummy)),                     \
      (__VA_ARGS__))

// Non-intrusive entity metadata specialization (place in global scope).
// Pass "" as TableName to fall back to refl::short_type_name<Type>().
#define ORMCXX_TABLE(Type, TableName, ...)                                     \
  template <>                                                                  \
  struct refl::meta_config<Type> {                                             \
    static constexpr ::std::string_view name =                                 \
        ::std::string_view(TableName).empty()                                  \
            ? ::refl::short_type_name<Type>()                                  \
            : ::std::string_view(TableName);                                   \
    static constexpr auto fields = []() consteval noexcept {                   \
      using _ormcxx_entity_t = Type;                                           \
      using namespace ::ormcxx::attrs;                                         \
      return ::std::tuple{__VA_ARGS__};                                        \
    }();                                                                       \
  }

// Intrusive entity metadata definition (place inside a class with private
// members). Pass "" as TableName to fall back to refl::short_type_name<Type>().
#define ORMCXX_INTRUSIVE_TABLE(Type, TableName, ...)                           \
  static constexpr ::std::string_view refl_name() noexcept {                   \
    return ::std::string_view(TableName).empty()                               \
               ? ::refl::short_type_name<Type>()                               \
               : ::std::string_view(TableName);                                \
  }                                                                            \
  static constexpr auto refl_fields() noexcept {                               \
    using _ormcxx_entity_t = Type;                                             \
    using namespace ::ormcxx::attrs;                                           \
    return ::std::tuple{__VA_ARGS__};                                          \
  }                                                                            \
  friend struct ::refl::reflect_access

// Early-return error propagation for ormcxx::expected<T, ormcxx::error>.
#define ORMCXX_TRY(...)                                                        \
  if (auto&& _ormcxx_res = (__VA_ARGS__); !_ormcxx_res) {                      \
    return ::ormcxx::unexpected(::std::move(_ormcxx_res).error());             \
  }                                                                            \
  else                                                                         \
    static_cast<void>(0)

// Unwrap expected<T, error> into VarDecl or return its error early.
#define ORMCXX_TRY_ASSIGN(VarDecl, ...)                                        \
  auto&& ORMCXX_DETAIL_CAT(_ormcxx_res_, __LINE__) = (__VA_ARGS__);            \
  if (!ORMCXX_DETAIL_CAT(_ormcxx_res_, __LINE__)) {                            \
    return ::ormcxx::unexpected(                                               \
        ::std::move(ORMCXX_DETAIL_CAT(_ormcxx_res_, __LINE__)).error());       \
  }                                                                            \
  VarDecl = ::std::move(*ORMCXX_DETAIL_CAT(_ormcxx_res_, __LINE__))
