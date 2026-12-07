#pragma once

#include <string_view>
#include <tuple>
#include <utility>

#include "ormcxx/expected.hpp"
#include "ormcxx/schema.hpp"

#define ORMCXX_DETAIL_CAT_IMPL(a, b) a##b
#define ORMCXX_DETAIL_CAT(a, b) ORMCXX_DETAIL_CAT_IMPL(a, b)

#ifdef __COUNTER__
#  define ORMCXX_DETAIL_UNIQUE_ID(Prefix) ORMCXX_DETAIL_CAT(Prefix, __COUNTER__)
#else
#  define ORMCXX_DETAIL_UNIQUE_ID(Prefix) ORMCXX_DETAIL_CAT(Prefix, __LINE__)
#endif

// Optional field descriptor helper used inside ORMCXX_TABLE /
// ORMCXX_INTRUSIVE_TABLE; supports 0 or more trailing attributes per field.
#define ORMCXX_FIELD(Member, ...)                                              \
  ::refl::field<&_ormcxx_entity_t::Member>(__VA_ARGS__)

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
    return ::ormcxx::unexpected(                                               \
        ::std::forward<decltype(_ormcxx_res)>(_ormcxx_res).error());           \
  }                                                                            \
  else                                                                         \
    static_cast<void>(0)

#define ORMCXX_DETAIL_TRY_ASSIGN_IMPL(TmpVar, VarDecl, ...)                    \
  auto&& TmpVar = (__VA_ARGS__);                                               \
  if (!TmpVar) {                                                               \
    return ::ormcxx::unexpected(                                               \
        ::std::forward<decltype(TmpVar)>(TmpVar).error());                     \
  }                                                                            \
  VarDecl = *::std::forward<decltype(TmpVar)>(TmpVar)

// Unwrap expected<T, error> into VarDecl or return its error early.
#define ORMCXX_TRY_ASSIGN(VarDecl, ...)                                        \
  ORMCXX_DETAIL_TRY_ASSIGN_IMPL(ORMCXX_DETAIL_UNIQUE_ID(_ormcxx_res_),         \
                                VarDecl, __VA_ARGS__)
