#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "ormcxx/macros.hpp"
#include "ormcxx/ormcxx.hpp"

namespace test_entities {

enum class Role : std::uint8_t { Guest = 0, Member = 1, Admin = 2 };

struct PlainLog {
  std::int64_t id{};
  std::string message;
  int ___order{};
};

struct OnlyAuto {
  std::int64_t id{};
};

struct User {
  std::int64_t id{};
  std::string username;
  std::optional<std::string> email;
  Role role{Role::Member};
  ormcxx::decimal<12, 2> balance{"0.00"};
  std::array<char, 8> code{};
  ormcxx::blob avatar{};
  ormcxx::timestamp created_at{};
  std::string transient_cache;
};

struct Order {
  std::int64_t id{};
  std::int64_t user_id{};
  std::int64_t amount{};
  std::optional<std::string> note;
};

struct CompositeItem {
  int tenant_id{};
  std::string item_key;
  int qty{};
};

struct PkOnly {
  int a{};
  int b{};
};

class PrivateRecord {
 public:
  PrivateRecord() = default;
  PrivateRecord(int id, std::string title)
      : id_(id), title_(std::move(title)) {}

  [[nodiscard]] int id() const noexcept { return id_; }
  [[nodiscard]] const std::string& title() const noexcept { return title_; }

 private:
  friend struct refl::reflect_access;

  static constexpr std::string_view refl_name() noexcept {
    return "private_records";
  }

  static constexpr auto refl_fields() noexcept {
    return std::tuple{
        refl::field<&PrivateRecord::id_>(ormcxx::primary_key,
                                         ormcxx::auto_increment),
        refl::field<&PrivateRecord::title_>(ormcxx::not_null,
                                            ormcxx::varchar<100>),
    };
  }

  int id_{};
  std::string title_{};
};

struct MacroAccount {
  std::int64_t id{};
  std::string name;
  std::optional<std::string> email;
  int unique{};
  std::string code;
  std::string cached;
};

struct MacroDefaultName {
  std::int64_t id{};
  std::string label;
};

class MacroPrivate {
 public:
  MacroPrivate() = default;
  MacroPrivate(int id, std::string title)
      : id_(id), title_(std::move(title)) {}

  [[nodiscard]] int id() const noexcept { return id_; }
  [[nodiscard]] const std::string& title() const noexcept { return title_; }

 private:
  int id_{};
  std::string title_{};

  ORMCXX_INTRUSIVE_TABLE(MacroPrivate, "macro_private",
                         ORMCXX_FIELD(id_, primary_key, auto_increment),
                         ORMCXX_FIELD(title_, not_null, varchar<80>));
};

class MacroPrivateDefault {
 public:
  MacroPrivateDefault() = default;
  explicit MacroPrivateDefault(int id) : id_(id) {}

  [[nodiscard]] int id() const noexcept { return id_; }

 private:
  int id_{};

  ORMCXX_INTRUSIVE_TABLE(MacroPrivateDefault, "",
                         ORMCXX_FIELD(id_, primary_key));
};

}  // namespace test_entities

ORMCXX_TABLE(test_entities::MacroAccount, "macro_accounts",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(name, alias<"acct_name">, not_null, unique,
                          varchar<64>),
             ORMCXX_FIELD(email, varchar<128>),
             ORMCXX_FIELD(unique, not_null, default_val<"1">),
             ORMCXX_FIELD(code),
             ORMCXX_FIELD(cached, skip));

ORMCXX_TABLE(test_entities::MacroDefaultName, "",
             ORMCXX_FIELD(id, primary_key),
             ORMCXX_FIELD(label));

template <>
struct refl::meta_config<test_entities::OnlyAuto> {
  static constexpr std::string_view name = "only_auto";
  static constexpr auto fields = std::tuple{
      refl::field<&test_entities::OnlyAuto::id>(ormcxx::primary_key,
                                                ormcxx::auto_increment),
  };
};

template <>
struct refl::meta_config<test_entities::User> {
  static constexpr std::string_view name = "users";
  static constexpr auto fields = std::tuple{
      refl::field<&test_entities::User::id>(ormcxx::primary_key,
                                            ormcxx::auto_increment),
      refl::field<&test_entities::User::username>(
          refl::alias<"user_name">, ormcxx::not_null, ormcxx::unique,
          ormcxx::varchar<64>),
      refl::field<&test_entities::User::email>(ormcxx::varchar<128>),
      refl::field<&test_entities::User::role>(ormcxx::not_null,
                                              ormcxx::default_val<"1">),
      refl::field<&test_entities::User::balance>(
          ormcxx::not_null, ormcxx::default_val<"0.00">),
      refl::field<&test_entities::User::code>(),
      refl::field<&test_entities::User::avatar>(),
      refl::field<&test_entities::User::created_at>(),
      refl::field<&test_entities::User::transient_cache>(refl::skip),
  };
};

template <>
struct refl::meta_config<test_entities::Order> {
  static constexpr std::string_view name = "orders";
  static constexpr auto fields = std::tuple{
      refl::field<&test_entities::Order::id>(ormcxx::primary_key,
                                             ormcxx::auto_increment),
      refl::field<&test_entities::Order::user_id>(ormcxx::not_null),
      refl::field<&test_entities::Order::amount>(ormcxx::not_null),
      refl::field<&test_entities::Order::note>(),
  };
};

template <>
struct refl::meta_config<test_entities::CompositeItem> {
  static constexpr std::string_view name = "composite_items";
  static constexpr auto fields = std::tuple{
      refl::field<&test_entities::CompositeItem::tenant_id>(
          ormcxx::primary_key),
      refl::field<&test_entities::CompositeItem::item_key>(
          ormcxx::primary_key),
      refl::field<&test_entities::CompositeItem::qty>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<test_entities::PkOnly> {
  static constexpr std::string_view name = "pk_only";
  static constexpr auto fields = std::tuple{
      refl::field<&test_entities::PkOnly::a>(ormcxx::primary_key),
      refl::field<&test_entities::PkOnly::b>(ormcxx::primary_key),
  };
};

// Compile-time invariants
static_assert(
    refl::expected_void_like<ormcxx::expected<void, ormcxx::error>>);
static_assert(ormcxx::entity_meta<test_entities::PlainLog>::table_name() ==
              "PlainLog");
static_assert(ormcxx::entity_meta<test_entities::PlainLog>::column_count == 3);
static_assert(
    ormcxx::entity_meta<test_entities::PlainLog>::column_names[2] == "order");
static_assert(!ormcxx::entity_meta<test_entities::PlainLog>::has_primary_key);

static_assert(ormcxx::entity_meta<test_entities::User>::table_name() ==
              "users");
static_assert(ormcxx::entity_meta<test_entities::User>::column_count == 8);
static_assert(ormcxx::entity_meta<test_entities::User>::column_names[1] ==
              "user_name");
static_assert(ormcxx::entity_meta<test_entities::User>::has_auto_increment);
static_assert(
    ormcxx::entity_meta<test_entities::User>::auto_increment_index == 0);
static_assert(
    ormcxx::entity_meta<test_entities::User>::insert_column_count == 7);
static_assert(
    ormcxx::entity_meta<test_entities::User>::non_pk_column_count == 7);
static_assert(
    ormcxx::col<&test_entities::User::username>.table == "users");
static_assert(
    ormcxx::col<&test_entities::User::username>.name == "user_name");

static_assert(
    ormcxx::entity_meta<test_entities::CompositeItem>::primary_key_count == 2);
static_assert(
    !ormcxx::entity_meta<test_entities::CompositeItem>::has_auto_increment);
static_assert(
    ormcxx::entity_meta<test_entities::PrivateRecord>::table_name() ==
    "private_records");
static_assert(
    ormcxx::entity_meta<test_entities::PrivateRecord>::column_count == 2);

TEST_CASE("expected and error behavior") {
  ormcxx::expected<int, ormcxx::error> ok_val{42};
  auto doubled = ok_val.transform([](int v) { return v * 2; });
  REQUIRE(doubled.has_value());
  CHECK(*doubled == 84);

  auto err_val = ormcxx::expected<void, ormcxx::error>(
      ormcxx::make_error(ormcxx::errc::execute_failed, "boom", 19, "SELECT 1"));
  REQUIRE(!err_val.has_value());
  CHECK(err_val.error().code == ormcxx::errc::execute_failed);
  CHECK(err_val.error().native_code == 19);
  CHECK(err_val.error().describe() ==
        "[execute_failed] (code=19): boom [sql: SELECT 1]");

  auto recovered =
      err_val.or_else([](const ormcxx::error&) {
        return ormcxx::expected<void, ormcxx::error>{};
      });
  CHECK(recovered.has_value());

  // Short-circuit test via refl::for_each_field
  test_entities::PlainLog log{1, "hi", 2};
  int visited = 0;
  auto visit_res = refl::for_each_field(
      log, [&](const auto&, auto info) -> ormcxx::expected<void, ormcxx::error> {
        ++visited;
        if constexpr (decltype(info)::index == 1) {
          return ormcxx::make_error(ormcxx::errc::bind_failed, "stop");
        }
        return {};
      });
  REQUIRE(!visit_res.has_value());
  CHECK(visited == 2);
  CHECK(visit_res.error().code == ormcxx::errc::bind_failed);

  // SQLSTATE formatting and semantic predicates
  auto pg_dup = ormcxx::make_error(ormcxx::errc::execute_failed, "dup", 0,
                                   "INSERT ...", "23505");
  CHECK(pg_dup.error().describe() ==
        "[execute_failed] (sqlstate=23505): dup [sql: INSERT ...]");
  CHECK(pg_dup.error().is_unique_violation());
  CHECK(!pg_dup.error().is_serialization_or_deadlock());
  CHECK(!pg_dup.error().is_connection_error());

  auto mysql_dup = ormcxx::make_error(ormcxx::errc::execute_failed, "dup",
                                      1062, {}, "23000");
  CHECK(mysql_dup.error().describe() ==
        "[execute_failed] (code=1062, sqlstate=23000): dup");
  CHECK(mysql_dup.error().is_unique_violation());

  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "deadlock", 1213)
            .error()
            .is_serialization_or_deadlock());
  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "ser", 0, {}, "40001")
            .error()
            .is_serialization_or_deadlock());
  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "lost", 2006)
            .error()
            .is_connection_error());
  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "conn", 0, {}, "08006")
            .error()
            .is_connection_error());

  // Dialect-isolated error classification and SQLite extended busy codes
  CHECK(!ormcxx::make_error(ormcxx::errc::execute_failed, "bad resp", 5, {}, {},
                            ormcxx::dialect_kind::postgresql)
             .error()
             .is_serialization_or_deadlock());
  CHECK(!ormcxx::make_error(ormcxx::errc::execute_failed, "nonfatal", 6, {}, {},
                            ormcxx::dialect_kind::postgresql)
             .error()
             .is_serialization_or_deadlock());
  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "busy snapshot", 517,
                           {}, {}, ormcxx::dialect_kind::sqlite)
            .error()
            .is_serialization_or_deadlock());
  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "busy recovery", 261,
                           {}, {}, ormcxx::dialect_kind::sqlite)
            .error()
            .is_serialization_or_deadlock());
  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "locked cache", 262,
                           {}, {}, ormcxx::dialect_kind::sqlite)
            .error()
            .is_serialization_or_deadlock());
  CHECK(!ormcxx::make_error(ormcxx::errc::execute_failed, "mysql 1555", 1555,
                            {}, {}, ormcxx::dialect_kind::mysql)
             .error()
             .is_unique_violation());
  CHECK(ormcxx::make_error(ormcxx::errc::execute_failed, "pg admin shutdown",
                           0, {}, "57P01", ormcxx::dialect_kind::postgresql)
            .error()
            .is_connection_error());

  // expected<T, E> & expected<void, E> swap, assignment, and const&& monadics
  ormcxx::expected<std::string, ormcxx::error> sa{std::string("ok")};
  ormcxx::expected<std::string, ormcxx::error> sb{
      ormcxx::make_error(ormcxx::errc::bind_failed, "err")};
  sa.swap(sb);
  CHECK(!sa.has_value());
  CHECK(sa.error().code == ormcxx::errc::bind_failed);
  REQUIRE(sb.has_value());
  CHECK(*sb == "ok");

  ormcxx::expected<void, ormcxx::error> va{};
  ormcxx::expected<void, ormcxx::error> vb{
      ormcxx::make_error(ormcxx::errc::fetch_failed, "v_err")};
  va.swap(vb);
  CHECK(!va.has_value());
  CHECK(vb.has_value());
  vb = ormcxx::unexpected<ormcxx::error>(
      ormcxx::error{ormcxx::errc::execute_failed, 0, "assigned"});
  CHECK(!vb.has_value());
  CHECK(vb.error().code == ormcxx::errc::execute_failed);

  const ormcxx::expected<void, ormcxx::error> cv_ok{};
  auto cv_tr = std::move(cv_ok).transform([]() { return 7; });
  CHECK(cv_tr.has_value());
  CHECK(*cv_tr == 7);

  const ormcxx::expected<void, ormcxx::error> cv_err{
      ormcxx::make_error(ormcxx::errc::execute_failed, "c_err")};
  auto cv_te = std::move(cv_err).transform_error(
      [](const ormcxx::error& e) { return e.message.size(); });
  CHECK(!cv_te.has_value());
  CHECK(cv_te.error() == 5);

  struct ThrowingMove {
    ThrowingMove() = default;
    ThrowingMove(const ThrowingMove&) {}
    ThrowingMove(ThrowingMove&&) noexcept(false) {}
    ThrowingMove& operator=(const ThrowingMove&) { return *this; }
    ThrowingMove& operator=(ThrowingMove&&) noexcept(false) { return *this; }
  };
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
  static_assert(
      !std::is_copy_assignable_v<ormcxx::expected<ThrowingMove, ThrowingMove>>);
  static_assert(
      !std::is_move_assignable_v<ormcxx::expected<ThrowingMove, ThrowingMove>>);
#endif
  static_assert(
      std::is_move_assignable_v<ormcxx::expected<ThrowingMove, ormcxx::error>>);

  // C++20 constrained SMF triviality and copyability checks
  static_assert(std::is_trivially_copy_constructible_v<ormcxx::expected<int, int>>);
  static_assert(std::is_trivially_move_constructible_v<ormcxx::expected<int, int>>);
  static_assert(std::is_trivially_copy_assignable_v<ormcxx::expected<int, int>>);
  static_assert(std::is_trivially_move_assignable_v<ormcxx::expected<int, int>>);
  static_assert(std::is_trivially_destructible_v<ormcxx::expected<int, int>>);

  static_assert(
      std::is_trivially_copy_constructible_v<ormcxx::expected<void, int>>);
  static_assert(
      std::is_trivially_move_constructible_v<ormcxx::expected<void, int>>);
  static_assert(
      std::is_trivially_copy_assignable_v<ormcxx::expected<void, int>>);
  static_assert(
      std::is_trivially_move_assignable_v<ormcxx::expected<void, int>>);
  static_assert(std::is_trivially_destructible_v<ormcxx::expected<void, int>>);

  static_assert(!std::is_copy_constructible_v<
                ormcxx::expected<std::unique_ptr<int>, int>>);
  static_assert(
      std::is_move_constructible_v<ormcxx::expected<std::unique_ptr<int>, int>>);

  // Self-assignment and emplace self-aliasing safety
  ormcxx::expected<std::string, int> self_s{std::string("hello")};
  const auto& self_s_cref = self_s;
  self_s = self_s_cref;
  REQUIRE(self_s.has_value());
  CHECK(*self_s == "hello");

  self_s.emplace(self_s.value());
  REQUIRE(self_s.has_value());
  CHECK(*self_s == "hello");

  self_s.emplace(*self_s + "!");
  REQUIRE(self_s.has_value());
  CHECK(*self_s == "hello!");

  self_s.emplace(std::string_view(*self_s));
  REQUIRE(self_s.has_value());
  CHECK(*self_s == "hello!");

  ormcxx::expected<void, std::string> self_v{
      ormcxx::unexpected<std::string>("keep_err")};
  const auto& self_v_cref = self_v;
  self_v = self_v_cref;
  CHECK(!self_v.has_value());
  CHECK(self_v.error() == "keep_err");

  // Constexpr trivial and non-trivial destruction support via constrained dtor
  struct ConstexprTracked {
    int v{0};
    constexpr ConstexprTracked(int x = 0) noexcept : v(x) {}
    constexpr ConstexprTracked(const ConstexprTracked&) noexcept = default;
    constexpr ConstexprTracked(ConstexprTracked&&) noexcept = default;
    constexpr ConstexprTracked& operator=(const ConstexprTracked&) noexcept =
        default;
    constexpr ConstexprTracked& operator=(ConstexprTracked&&) noexcept = default;
    constexpr ~ConstexprTracked() {}
  };
  static_assert(!std::is_trivially_destructible_v<ConstexprTracked>);
  static_assert(!std::is_trivially_destructible_v<
                ormcxx::expected<ConstexprTracked, int>>);
  static_assert(!std::is_trivially_destructible_v<
                ormcxx::expected<void, ConstexprTracked>>);

  constexpr auto constexpr_check = []() {
    ormcxx::expected<int, int> a{10};
    a = ormcxx::unexpected<int>{3};
    ormcxx::expected<ConstexprTracked, int> b{std::in_place, 7};
    auto c = std::move(b);
    c = ormcxx::unexpected<int>{2};
    c.emplace(9);
    ormcxx::expected<void, ConstexprTracked> v{ormcxx::unexpect, 5};
    v = {};
    v = ormcxx::unexpected<ConstexprTracked>(ConstexprTracked{4});
    return (a.has_value() ? 0 : a.error()) + c->v + v.error().v;
  }();
  static_assert(constexpr_check == 16);
}

template <typename A, typename B>
concept can_compare_eq = requires(const A& a, const B& b) { a == b; };

TEST_CASE("sql_types and to_sql_value conversions") {
  ormcxx::date d1{"2026-12-06"};
  ormcxx::date d2{std::string("2026-12-07")};
  CHECK(d1 < d2);
  CHECK(d1 <= d2);
  CHECK(d2 > d1);
  CHECK(d2 >= d1);
  CHECK(d1 != d2);
  CHECK(d1 == ormcxx::date{"2026-12-06"});
  CHECK(d1 == "2026-12-06");
  CHECK(d1.view() == "2026-12-06");
  static_assert(can_compare_eq<ormcxx::date, ormcxx::date>);
  static_assert(!can_compare_eq<ormcxx::date, ormcxx::time>);

  constexpr auto constexpr_dec_parts_ok = []() {
    bool neg = false;
    std::string_view int_p{};
    std::string_view frac_p{};
    return ormcxx::detail::parse_decimal_parts("-0042.500", neg, int_p,
                                               frac_p) &&
           neg && int_p == "42" && frac_p == "5";
  }();
  static_assert(constexpr_dec_parts_ok);
  static_assert(
      ormcxx::detail::compare_decimal_strings("10.0", "10.00") ==
      std::strong_ordering::equal);
  static_assert(
      ormcxx::detail::compare_decimal_strings("-10.0", "-20.0") ==
      std::strong_ordering::greater);
  static_assert(ormcxx::detail::bounded_cstr_len("ABCD", 4) == 4);
  static_assert(ormcxx::detail::bounded_cstr_len("XY\0ZZ", 5) == 2);
  static_assert(ormcxx::detail::bounded_cstr_len(nullptr, 5) == 0);

  ormcxx::decimal<10, 2> dec{"123.45"};
  CHECK(dec == ormcxx::decimal<10, 2>(std::string_view("123.45")));
  CHECK(dec.is_valid());
  CHECK(ormcxx::decimal<12, 2>{"100.00"} > ormcxx::decimal<12, 2>{"20.00"});
  CHECK(ormcxx::decimal<12, 2>{"-10.00"} > ormcxx::decimal<12, 2>{"-20.00"});
  CHECK(ormcxx::decimal<12, 2>{"10.0"} == ormcxx::decimal<12, 2>{"10.00"});
  CHECK(ormcxx::decimal<12, 2>{"-0.00"} == ormcxx::decimal<12, 2>{"0.00"});
  CHECK(ormcxx::decimal<12, 2>{"00042.500"} == ormcxx::decimal<12, 2>{"42.5"});
  CHECK(ormcxx::decimal<12, 2>{".5"} < ormcxx::decimal<12, 2>{"0.51"});
  CHECK(!ormcxx::decimal<12, 2>{"not_a_num"}.is_valid());
  CHECK(!ormcxx::decimal<12, 2>{""}.is_valid());

  // Full array without null terminator must not read out of bounds
  std::array<char, 4> full_arr{'A', 'B', 'C', 'D'};
  auto v_full = ormcxx::to_sql_value(full_arr);
  REQUIRE(std::holds_alternative<std::string>(v_full));
  CHECK(std::get<std::string>(v_full) == "ABCD");

  std::array<char, 8> partial_arr{'X', 'Y', '\0', 'Z', 'Z', 'Z', 'Z', 'Z'};
  auto v_partial = ormcxx::to_sql_value(partial_arr);
  CHECK(std::get<std::string>(v_partial) == "XY");

  std::optional<int> empty_opt;
  CHECK(std::holds_alternative<std::monostate>(
      ormcxx::to_sql_value(empty_opt)));
  CHECK(std::holds_alternative<std::monostate>(
      ormcxx::to_sql_value(nullptr)));
  CHECK(std::holds_alternative<std::monostate>(
      ormcxx::to_sql_value(static_cast<const char*>(nullptr))));

  std::vector<char> char_blob{'a', '\0', 'b'};
  auto v_blob = ormcxx::to_sql_value(char_blob);
  REQUIRE(std::holds_alternative<ormcxx::blob>(v_blob));
  CHECK(std::get<ormcxx::blob>(v_blob).size() == 3);
  CHECK(std::get<ormcxx::blob>(v_blob)[1] == std::byte{'\0'});

  std::array<std::byte, 2> raw_bytes{std::byte{0x01}, std::byte{0xFF}};
  auto v_span = ormcxx::to_sql_value(std::span<const std::byte>(raw_bytes));
  CHECK(std::get<ormcxx::blob>(v_span).size() == 2);

  CHECK(std::get<std::uint64_t>(
            ormcxx::to_sql_value(test_entities::Role::Admin)) == 2u);
}

TEST_CASE("dialect quoting, type mapping, and pg placeholder rewriting") {
  CHECK(ormcxx::quote_ident(ormcxx::dialect_kind::sqlite, "a\"b") ==
        "\"a\"\"b\"");
  CHECK(ormcxx::quote_ident(ormcxx::dialect_kind::mysql, "a`b") == "`a``b`");
  CHECK(ormcxx::quote_ident(ormcxx::dialect_kind::postgresql, "user") ==
        "\"user\"");
  CHECK(ormcxx::quote_ident(ormcxx::dialect_kind::duckdb, "user") ==
        "\"user\"");

  CHECK(ormcxx::sql_type_name<bool>(ormcxx::dialect_kind::sqlite) == "INTEGER");
  CHECK(ormcxx::sql_type_name<bool>(ormcxx::dialect_kind::mysql) == "BOOLEAN");
  CHECK(ormcxx::sql_type_name<bool>(ormcxx::dialect_kind::postgresql) ==
        "BOOLEAN");
  CHECK(ormcxx::sql_type_name<bool>(ormcxx::dialect_kind::duckdb) == "BOOLEAN");

  CHECK(ormcxx::sql_type_name<std::string>(ormcxx::dialect_kind::mysql, 0,
                                           true) == "VARCHAR(255)");
  CHECK(ormcxx::sql_type_name<std::string>(ormcxx::dialect_kind::mysql, 64,
                                           true) == "VARCHAR(64)");
  CHECK(ormcxx::sql_type_name<std::string>(ormcxx::dialect_kind::duckdb) ==
        "VARCHAR");
  CHECK(ormcxx::sql_type_name<std::int8_t>(ormcxx::dialect_kind::duckdb) ==
        "TINYINT");
  CHECK(ormcxx::sql_type_name<std::uint8_t>(ormcxx::dialect_kind::duckdb) ==
        "UTINYINT");
  CHECK(ormcxx::sql_type_name<std::uint64_t>(ormcxx::dialect_kind::duckdb) ==
        "UBIGINT");
  CHECK(ormcxx::sql_type_name<double>(ormcxx::dialect_kind::duckdb) ==
        "DOUBLE");
  CHECK(ormcxx::sql_type_name<ormcxx::blob>(ormcxx::dialect_kind::postgresql) ==
        "BYTEA");
  CHECK(ormcxx::sql_type_name<ormcxx::blob>(ormcxx::dialect_kind::duckdb) ==
        "BLOB");
  CHECK(ormcxx::sql_type_name<ormcxx::decimal<12, 2>>(
            ormcxx::dialect_kind::postgresql) == "NUMERIC(12,2)");
  CHECK(ormcxx::sql_type_name<ormcxx::decimal<12, 2>>(
            ormcxx::dialect_kind::duckdb) == "DECIMAL(12,2)");
  CHECK(ormcxx::sql_type_name<std::int64_t>(
            ormcxx::dialect_kind::postgresql, 0, true, true) == "BIGSERIAL");
  CHECK(ormcxx::sql_type_name<std::int64_t>(
            ormcxx::dialect_kind::duckdb, 0, true, true) == "BIGINT");

  const std::string rewritten = ormcxx::rewrite_pg_placeholders(
      "SELECT 'a?b', 'it''s ?', E'esc\\'?here', \"col?\", $$?$$, "
      "$tag$?$tag$ -- ?\n/* ? */ FROM t WHERE a = ? AND b = ?");
  CHECK(rewritten ==
        "SELECT 'a?b', 'it''s ?', E'esc\\'?here', \"col?\", $$?$$, "
        "$tag$?$tag$ -- ?\n/* ? */ FROM t WHERE a = $1 AND b = $2");

  // Nested PG block comments, jsonb ?|/?&, literal ?? escape, and $1/$2 guard
  const std::string pg_adv = ormcxx::rewrite_pg_placeholders(
      "/* outer /* inner ? */ ? */ SELECT '\?\?', data ?| ?, data ?& ?, "
      "$1 + $2, ??literal WHERE x = ?");
  CHECK(pg_adv ==
        "/* outer /* inner ? */ ? */ SELECT '\?\?', data ?| $1, data ?& $2, "
        "$1 + $2, ?literal WHERE x = $3");
}

TEST_CASE("DDL and CRUD SQL generation across dialects") {
  using test_entities::CompositeItem;
  using test_entities::OnlyAuto;
  using test_entities::PkOnly;
  using test_entities::User;

  const auto sqlite_ddl =
      ormcxx::build_create_table_sql<User>(ormcxx::dialect_kind::sqlite);
  CHECK(sqlite_ddl ==
        "CREATE TABLE IF NOT EXISTS \"users\" ("
        "\"id\" INTEGER PRIMARY KEY AUTOINCREMENT, "
        "\"user_name\" VARCHAR(64) NOT NULL UNIQUE, "
        "\"email\" VARCHAR(128), "
        "\"role\" INTEGER NOT NULL DEFAULT 1, "
        "\"balance\" DECIMAL(12,2) NOT NULL DEFAULT 0.00, "
        "\"code\" VARCHAR(8), "
        "\"avatar\" BLOB, "
        "\"created_at\" TEXT)");

  const auto mysql_ddl =
      ormcxx::build_create_table_sql<User>(ormcxx::dialect_kind::mysql);
  CHECK(mysql_ddl ==
        "CREATE TABLE IF NOT EXISTS `users` ("
        "`id` BIGINT NOT NULL AUTO_INCREMENT, "
        "`user_name` VARCHAR(64) NOT NULL UNIQUE, "
        "`email` VARCHAR(128), "
        "`role` TINYINT UNSIGNED NOT NULL DEFAULT 1, "
        "`balance` DECIMAL(12,2) NOT NULL DEFAULT 0.00, "
        "`code` VARCHAR(8), "
        "`avatar` BLOB, "
        "`created_at` TIMESTAMP, "
        "PRIMARY KEY (`id`)) DEFAULT CHARSET=utf8mb4");

  const auto pg_ddl =
      ormcxx::build_create_table_sql<User>(ormcxx::dialect_kind::postgresql);
  CHECK(pg_ddl ==
        "CREATE TABLE IF NOT EXISTS \"users\" ("
        "\"id\" BIGSERIAL NOT NULL, "
        "\"user_name\" VARCHAR(64) NOT NULL UNIQUE, "
        "\"email\" VARCHAR(128), "
        "\"role\" SMALLINT NOT NULL DEFAULT 1, "
        "\"balance\" NUMERIC(12,2) NOT NULL DEFAULT 0.00, "
        "\"code\" VARCHAR(8), "
        "\"avatar\" BYTEA, "
        "\"created_at\" TIMESTAMP, "
        "PRIMARY KEY (\"id\"))");

  const auto comp_ddl = ormcxx::build_create_table_sql<CompositeItem>(
      ormcxx::dialect_kind::mysql);
  CHECK(comp_ddl ==
        "CREATE TABLE IF NOT EXISTS `composite_items` ("
        "`tenant_id` INT NOT NULL, "
        "`item_key` VARCHAR(255) NOT NULL, "
        "`qty` INT NOT NULL, "
        "PRIMARY KEY (`tenant_id`, `item_key`)) DEFAULT CHARSET=utf8mb4");

  const auto duckdb_ddl =
      ormcxx::build_create_table_sql<User>(ormcxx::dialect_kind::duckdb);
  CHECK(duckdb_ddl ==
        "CREATE SEQUENCE IF NOT EXISTS \"ormcxx_seq_users_id\" START 1; "
        "CREATE TABLE IF NOT EXISTS \"users\" ("
        "\"id\" BIGINT NOT NULL DEFAULT nextval('\"ormcxx_seq_users_id\"'), "
        "\"user_name\" VARCHAR(64) NOT NULL UNIQUE, "
        "\"email\" VARCHAR(128), "
        "\"role\" UTINYINT NOT NULL DEFAULT 1, "
        "\"balance\" DECIMAL(12,2) NOT NULL DEFAULT 0.00, "
        "\"code\" VARCHAR(8), "
        "\"avatar\" BLOB, "
        "\"created_at\" TIMESTAMP, "
        "PRIMARY KEY (\"id\"))");

  CHECK(ormcxx::build_drop_table_sql<User>(ormcxx::dialect_kind::sqlite) ==
        "DROP TABLE IF EXISTS \"users\"");
  CHECK(ormcxx::build_drop_table_sql<User>(ormcxx::dialect_kind::duckdb) ==
        "DROP TABLE IF EXISTS \"users\"; "
        "DROP SEQUENCE IF EXISTS \"ormcxx_seq_users_id\"");
  CHECK(ormcxx::build_drop_table_sql<CompositeItem>(
            ormcxx::dialect_kind::duckdb) ==
        "DROP TABLE IF EXISTS \"composite_items\"");

  // Insert SQL
  CHECK(ormcxx::build_insert_sql<OnlyAuto>(ormcxx::dialect_kind::sqlite) ==
        "INSERT INTO \"only_auto\" DEFAULT VALUES");
  CHECK(ormcxx::build_insert_sql<OnlyAuto>(ormcxx::dialect_kind::mysql) ==
        "INSERT INTO `only_auto` () VALUES ()");
  CHECK(ormcxx::build_insert_sql<OnlyAuto>(ormcxx::dialect_kind::postgresql,
                                           true) ==
        "INSERT INTO \"only_auto\" DEFAULT VALUES RETURNING \"id\"");
  CHECK(ormcxx::build_insert_sql<OnlyAuto>(ormcxx::dialect_kind::duckdb,
                                           true) ==
        "INSERT INTO \"only_auto\" DEFAULT VALUES RETURNING \"id\"");
  CHECK(ormcxx::build_insert_sql<User>(ormcxx::dialect_kind::duckdb, true) ==
        "INSERT INTO \"users\" (\"user_name\", \"email\", \"role\", "
        "\"balance\", \"code\", \"avatar\", \"created_at\") VALUES "
        "($1, $2, $3, $4, $5, $6, $7) RETURNING \"id\"");

  CHECK(ormcxx::build_insert_sql<CompositeItem>(
            ormcxx::dialect_kind::postgresql) ==
        "INSERT INTO \"composite_items\" (\"tenant_id\", \"item_key\", \"qty\") "
        "VALUES ($1, $2, $3)");
  CHECK(ormcxx::build_insert_sql<CompositeItem>(ormcxx::dialect_kind::duckdb) ==
        "INSERT INTO \"composite_items\" (\"tenant_id\", \"item_key\", \"qty\") "
        "VALUES ($1, $2, $3)");

  // Upsert SQL
  CHECK(ormcxx::build_upsert_sql<CompositeItem>(ormcxx::dialect_kind::sqlite) ==
        "INSERT INTO \"composite_items\" (\"tenant_id\", \"item_key\", \"qty\") "
        "VALUES (?, ?, ?) ON CONFLICT (\"tenant_id\", \"item_key\") DO UPDATE "
        "SET \"qty\" = EXCLUDED.\"qty\"");
  CHECK(ormcxx::build_upsert_sql<CompositeItem>(ormcxx::dialect_kind::duckdb) ==
        "INSERT INTO \"composite_items\" (\"tenant_id\", \"item_key\", \"qty\") "
        "VALUES ($1, $2, $3) ON CONFLICT (\"tenant_id\", \"item_key\") DO UPDATE "
        "SET \"qty\" = EXCLUDED.\"qty\"");
  CHECK(ormcxx::build_upsert_sql<CompositeItem>(ormcxx::dialect_kind::mysql) ==
        "INSERT INTO `composite_items` (`tenant_id`, `item_key`, `qty`) "
        "VALUES (?, ?, ?) ON DUPLICATE KEY UPDATE `qty` = ?");
  CHECK(ormcxx::build_upsert_sql<PkOnly>(ormcxx::dialect_kind::postgresql) ==
        "INSERT INTO \"pk_only\" (\"a\", \"b\") VALUES ($1, $2) "
        "ON CONFLICT (\"a\", \"b\") DO NOTHING");
  CHECK(ormcxx::build_upsert_sql<PkOnly>(ormcxx::dialect_kind::duckdb) ==
        "INSERT INTO \"pk_only\" (\"a\", \"b\") VALUES ($1, $2) "
        "ON CONFLICT (\"a\", \"b\") DO NOTHING");
  CHECK(ormcxx::build_upsert_sql<PkOnly>(ormcxx::dialect_kind::mysql) ==
        "INSERT INTO `pk_only` (`a`, `b`) VALUES (?, ?) "
        "ON DUPLICATE KEY UPDATE `a` = `a`");

  // Update SQL (full + partial)
  CHECK(ormcxx::build_update_sql<CompositeItem>(
            ormcxx::dialect_kind::postgresql) ==
        "UPDATE \"composite_items\" SET \"qty\" = $1 "
        "WHERE \"tenant_id\" = $2 AND \"item_key\" = $3");
  CHECK((ormcxx::build_update_sql<User, &User::username, &User::email>(
            ormcxx::dialect_kind::mysql)) ==
        "UPDATE `users` SET `user_name` = ?, `email` = ? WHERE `id` = ?");
  CHECK((ormcxx::build_update_sql<User, &User::username, &User::email>(
            ormcxx::dialect_kind::duckdb)) ==
        "UPDATE \"users\" SET \"user_name\" = $1, \"email\" = $2 "
        "WHERE \"id\" = $3");

  // Remove by PK
  CHECK(ormcxx::build_remove_by_pk_sql<CompositeItem>(
            ormcxx::dialect_kind::postgresql) ==
        "DELETE FROM \"composite_items\" WHERE \"tenant_id\" = $1 AND "
        "\"item_key\" = $2");
  CHECK(ormcxx::build_remove_by_pk_sql<CompositeItem>(
            ormcxx::dialect_kind::duckdb) ==
        "DELETE FROM \"composite_items\" WHERE \"tenant_id\" = $1 AND "
        "\"item_key\" = $2");
}

namespace constraint_probes {

template <typename Q, typename... Args>
concept can_to_sql = requires(const Q& q, Args&&... args) {
  q.to_sql(ormcxx::dialect_kind::sqlite, std::forward<Args>(args)...);
};

template <typename T, typename Cond>
concept can_where = requires(Cond&& cond) {
  ormcxx::from<T>().where(std::forward<Cond>(cond));
};

template <typename T, typename Item>
concept can_order_by = requires(Item&& item) {
  ormcxx::from<T>().order_by(std::forward<Item>(item));
};

template <typename T, auto MemberPtr>
concept can_group_by = requires {
  ormcxx::from<T>().template group_by<MemberPtr>();
};

template <typename Proj, typename FromT>
concept can_select_from_to_sql = requires(Proj&& proj) {
  ormcxx::select(std::forward<Proj>(proj))
      .template from<FromT>()
      .to_sql(ormcxx::dialect_kind::sqlite);
};

template <typename T, typename JoinT, typename Cond>
concept can_inner_join = requires(Cond&& cond) {
  ormcxx::from<T>().template inner_join<JoinT>(std::forward<Cond>(cond));
};

template <auto MemberPtr, typename Val>
concept can_col_eq = requires(const Val& v) {
  ormcxx::col<MemberPtr> == v;
};

template <typename T, auto MemberPtr, typename Val>
concept can_set_col = requires(const Val& v) {
  ormcxx::update<T>().set(ormcxx::col<MemberPtr>, v);
};

}  // namespace constraint_probes

TEST_CASE("fluent DSL parameterized SQL generation") {
  using ormcxx::col;
  using test_entities::Order;
  using test_entities::User;

  SUBCASE("from + where + in + between + like + order + limit/offset") {
    std::vector<int> ids{1, 2, 3};
    auto built =
        ormcxx::from<User>()
            .where(col<&User::id>.in(ids) &&
                   col<&User::username>.like("al%") &&
                   col<&User::id>.between(1, 100) &&
                   col<&User::email>.is_not_null())
            .order_by(col<&User::id>.desc(), col<&User::username>)
            .limit(20)
            .offset(5)
            .to_sql(ormcxx::dialect_kind::postgresql);
    REQUIRE(built.has_value());
    CHECK(built->sql ==
          "SELECT \"users\".\"id\", \"users\".\"user_name\", \"users\".\"email\", "
          "\"users\".\"role\", \"users\".\"balance\", \"users\".\"code\", "
          "\"users\".\"avatar\", \"users\".\"created_at\" "
          "FROM \"users\" "
          "WHERE ((((\"users\".\"id\" IN ($1, $2, $3)) AND "
          "(\"users\".\"user_name\" LIKE $4)) AND "
          "(\"users\".\"id\" BETWEEN $5 AND $6)) AND "
          "(\"users\".\"email\" IS NOT NULL)) "
          "ORDER BY \"users\".\"id\" DESC, \"users\".\"user_name\" ASC "
          "LIMIT 20 OFFSET 5");
    REQUIRE(built->params.size() == 6);
    CHECK(std::get<std::int64_t>(built->params[0]) == 1);
    CHECK(std::get<std::string>(built->params[3]) == "al%");
    CHECK(std::get<std::int64_t>(built->params[4]) == 1);
    CHECK(std::get<std::int64_t>(built->params[5]) == 100);
  }

  SUBCASE("empty IN / NOT IN ranges are safe") {
    std::vector<int> empty_ids;
    auto q_in = ormcxx::from<User>()
                    .where(col<&User::id>.in(empty_ids))
                    .to_sql(ormcxx::dialect_kind::sqlite);
    REQUIRE(q_in.has_value());
    CHECK(q_in->sql.find("WHERE (1 = 0)") != std::string::npos);

    auto q_not_in = ormcxx::from<User>()
                        .where(col<&User::id>.not_in(empty_ids))
                        .to_sql(ormcxx::dialect_kind::sqlite);
    REQUIRE(q_not_in.has_value());
    CHECK(q_not_in->sql.find("WHERE (1 = 1)") != std::string::npos);
  }

  SUBCASE("select + multi join + group_by + having + aggregates") {
    auto built =
        ormcxx::select(col<&User::username>, ormcxx::count(),
                       ormcxx::sum(col<&Order::amount>))
            .from<User>()
            .inner_join<Order>(col<&User::id> == col<&Order::user_id>)
            .left_join<test_entities::CompositeItem>(
                col<&User::id> == col<&test_entities::CompositeItem::tenant_id>)
            .where(!(col<&Order::amount> < 0))
            .group_by<&User::username>()
            .having(ormcxx::sum(col<&Order::amount>) >= 500)
            .to_sql(ormcxx::dialect_kind::mysql);
    REQUIRE(built.has_value());
    CHECK(built->sql ==
          "SELECT `users`.`user_name`, COUNT(*), SUM(`orders`.`amount`) "
          "FROM `users` "
          "INNER JOIN `orders` ON (`users`.`id` = `orders`.`user_id`) "
          "LEFT JOIN `composite_items` ON (`users`.`id` = `composite_items`.`tenant_id`) "
          "WHERE (NOT (`orders`.`amount` < ?)) "
          "GROUP BY `users`.`user_name` "
          "HAVING (SUM(`orders`.`amount`) >= ?)");
    REQUIRE(built->params.size() == 2);
    CHECK(std::get<std::int64_t>(built->params[0]) == 0);
    CHECK(std::get<std::int64_t>(built->params[1]) == 500);
  }

  SUBCASE("deferred param, arg<T>, compile-time scoping and arg checking") {
    auto q = ormcxx::from<User>().where(
        col<&User::id> > 10 && col<&User::username>.param());

    auto ok_sql = q.to_sql(ormcxx::dialect_kind::postgresql, "alice");
    REQUIRE(ok_sql.has_value());
    CHECK(ok_sql->sql.find("WHERE ((\"users\".\"id\" > $1) AND "
                           "(\"users\".\"user_name\" = $2))") !=
          std::string::npos);
    REQUIRE(ok_sql->params.size() == 2);
    CHECK(std::get<std::int64_t>(ok_sql->params[0]) == 10);
    CHECK(std::get<std::string>(ok_sql->params[1]) == "alice");

    auto ok_duck = q.to_sql(ormcxx::dialect_kind::duckdb, "alice");
    REQUIRE(ok_duck.has_value());
    CHECK(ok_duck->sql.find("WHERE ((\"users\".\"id\" > $1) AND "
                            "(\"users\".\"user_name\" = $2))") !=
          std::string::npos);
    REQUIRE(ok_duck->params.size() == 2);

    // Explicit typed arg<T> + NTTP order_by<&User::id>(desc)
    auto q_arg = ormcxx::from<User>()
                     .where(col<&User::username>.like(ormcxx::arg<std::string_view>))
                     .order_by<&User::id>(ormcxx::desc);
    auto sql_arg = q_arg.to_sql(ormcxx::dialect_kind::postgresql, "al%");
    REQUIRE(sql_arg.has_value());
    CHECK(sql_arg->sql.find("ORDER BY \"users\".\"id\" DESC") !=
          std::string::npos);

    // Compile-time acceptance & rejection of args and foreign tables
    using Q = decltype(q);
    static_assert(constraint_probes::can_to_sql<Q, const char*>);
    static_assert(!constraint_probes::can_to_sql<Q>);
    static_assert(!constraint_probes::can_to_sql<Q, const char*, int>);
    static_assert(!constraint_probes::can_to_sql<Q, int>);
    static_assert(
        constraint_probes::can_where<User, decltype(col<&User::id> > 0)>);
    static_assert(
        !constraint_probes::can_where<User, decltype(col<&Order::amount> > 0)>);
    static_assert(
        constraint_probes::can_order_by<User, decltype(col<&User::id>)>);
    static_assert(
        !constraint_probes::can_order_by<User, decltype(col<&Order::amount>)>);
    static_assert(constraint_probes::can_group_by<User, &User::id>);
    static_assert(!constraint_probes::can_group_by<User, &Order::amount>);
    static_assert(
        constraint_probes::can_select_from_to_sql<decltype(col<&User::id>),
                                                  User>);
    static_assert(
        !constraint_probes::can_select_from_to_sql<decltype(col<&Order::amount>),
                                                   User>);
    static_assert(
        constraint_probes::can_inner_join<
            User, Order, decltype(col<&User::id> == col<&Order::user_id>)>);
    static_assert(!constraint_probes::can_inner_join<
                  User, Order,
                  decltype(col<&test_entities::CompositeItem::qty> > 0)>);

    // OFFSET without LIMIT generates dialect-safe SQL
    auto off_sqlite =
        ormcxx::from<User>().offset(5).to_sql(ormcxx::dialect_kind::sqlite);
    REQUIRE(off_sqlite.has_value());
    CHECK(off_sqlite->sql.ends_with(" LIMIT -1 OFFSET 5"));

    auto off_mysql =
        ormcxx::from<User>().offset(5).to_sql(ormcxx::dialect_kind::mysql);
    REQUIRE(off_mysql.has_value());
    CHECK(off_mysql->sql.ends_with(" LIMIT 18446744073709551615 OFFSET 5"));

    auto off_pg =
        ormcxx::from<User>().offset(5).to_sql(ormcxx::dialect_kind::postgresql);
    REQUIRE(off_pg.has_value());
    CHECK(off_pg->sql.ends_with(" OFFSET 5"));
    CHECK(off_pg->sql.find("LIMIT") == std::string::npos);

    // not_like & parameterized between
    auto q_not_like =
        ormcxx::from<User>()
            .where(col<&User::username>.not_like("bot%") &&
                   col<&User::username>.not_like(ormcxx::param) &&
                   col<&User::username>.not_like(ormcxx::arg<std::string_view>))
            .to_sql(ormcxx::dialect_kind::postgresql, "spam%", "test%");
    REQUIRE(q_not_like.has_value());
    CHECK(q_not_like->sql.find("NOT LIKE $1") != std::string::npos);
    CHECK(q_not_like->sql.find("NOT LIKE $2") != std::string::npos);
    CHECK(q_not_like->sql.find("NOT LIKE $3") != std::string::npos);
    REQUIRE(q_not_like->params.size() == 3);

    auto q_btw =
        ormcxx::from<User>()
            .where(col<&User::id>.between(ormcxx::arg<int>, ormcxx::arg<int>) &&
                   col<&User::id>.between(ormcxx::param, 100))
            .to_sql(ormcxx::dialect_kind::postgresql, 5, 50, std::int64_t{10});
    REQUIRE(q_btw.has_value());
    CHECK(q_btw->sql.find("BETWEEN $1 AND $2") != std::string::npos);
    CHECK(q_btw->sql.find("BETWEEN $3 AND $4") != std::string::npos);
    REQUIRE(q_btw->params.size() == 4);
    CHECK(std::get<std::int64_t>(q_btw->params[0]) == 5);
    CHECK(std::get<std::int64_t>(q_btw->params[1]) == 50);
    CHECK(std::get<std::int64_t>(q_btw->params[2]) == 10);
    CHECK(std::get<std::int64_t>(q_btw->params[3]) == 100);
    static_assert(constraint_probes::can_to_sql<decltype(ormcxx::from<User>().where(
                                                    col<&User::id>.between(
                                                        ormcxx::arg<int>, 10))),
                                                int>);
    static_assert(!constraint_probes::can_to_sql<decltype(ormcxx::from<User>().where(
                                                     col<&User::id>.between(
                                                         ormcxx::arg<int>, 10))),
                                                 const char*>);

    // Non-optional column rejects std::optional<T> comparisons & assignments
    static_assert(!constraint_probes::can_col_eq<&User::id,
                                               std::optional<std::int64_t>>);
    static_assert(constraint_probes::can_col_eq<&User::email,
                                              std::optional<std::string>>);
    static_assert(!constraint_probes::can_set_col<User, &User::id,
                                                std::optional<std::int64_t>>);
    static_assert(constraint_probes::can_set_col<User, &User::email,
                                               std::optional<std::string>>);

    // HAVING without GROUP BY still wraps subquery in to_count_sql()
    auto having_cnt =
        ormcxx::select(ormcxx::count())
            .from<Order>()
            .having(ormcxx::count() > 0)
            .to_count_sql(ormcxx::dialect_kind::postgresql);
    REQUIRE(having_cnt.has_value());
    CHECK(having_cnt->sql.find("FROM (SELECT 1 FROM \"orders\" HAVING "
                               "(COUNT(*) > $1))") != std::string::npos);

    // SELECT DISTINCT, preservation across clauses, and DISTINCT count subquery
    auto dist_entity =
        ormcxx::from<User>().distinct().to_sql(ormcxx::dialect_kind::sqlite);
    REQUIRE(dist_entity.has_value());
    CHECK(dist_entity->sql.starts_with("SELECT DISTINCT "));

    auto dist_proj =
        ormcxx::select(col<&User::username>)
            .from<User>()
            .distinct()
            .join<Order>(col<&User::id> == col<&Order::user_id>)
            .where(col<&Order::amount> > 10)
            .to_sql(ormcxx::dialect_kind::postgresql);
    REQUIRE(dist_proj.has_value());
    CHECK(dist_proj->sql ==
          "SELECT DISTINCT \"users\".\"user_name\" FROM \"users\" "
          "INNER JOIN \"orders\" ON (\"users\".\"id\" = \"orders\".\"user_id\") "
          "WHERE (\"orders\".\"amount\" > $1)");

    auto dist_cnt =
        ormcxx::select(col<&User::id>, col<&Order::id>)
            .from<User>()
            .distinct()
            .join<Order>(col<&User::id> == col<&Order::user_id>)
            .where(col<&Order::amount> > 10)
            .to_count_sql(ormcxx::dialect_kind::postgresql);
    REQUIRE(dist_cnt.has_value());
    CHECK(dist_cnt->sql ==
          "SELECT COUNT(*) FROM (SELECT DISTINCT \"users\".\"id\" AS \"_c0\", "
          "\"orders\".\"id\" AS \"_c1\" FROM \"users\" INNER JOIN \"orders\" "
          "ON (\"users\".\"id\" = \"orders\".\"user_id\") "
          "WHERE (\"orders\".\"amount\" > $1)) AS \"_ormcxx_cnt\"");
    REQUIRE(dist_cnt->params.size() == 1);
    CHECK(std::get<std::int64_t>(dist_cnt->params[0]) == 10);

    // Aggregate ORDER BY
    auto agg_ord =
        ormcxx::select(col<&User::username>, ormcxx::count(),
                       ormcxx::sum(col<&Order::amount>))
            .from<User>()
            .inner_join<Order>(col<&User::id> == col<&Order::user_id>)
            .group_by<&User::username>()
            .order_by(ormcxx::sum(col<&Order::amount>).desc(),
                      ormcxx::count().desc(), col<&User::username>.asc())
            .to_sql(ormcxx::dialect_kind::postgresql);
    REQUIRE(agg_ord.has_value());
    CHECK(agg_ord->sql ==
          "SELECT \"users\".\"user_name\", COUNT(*), SUM(\"orders\".\"amount\") "
          "FROM \"users\" INNER JOIN \"orders\" ON (\"users\".\"id\" = "
          "\"orders\".\"user_id\") GROUP BY \"users\".\"user_name\" "
          "ORDER BY SUM(\"orders\".\"amount\") DESC, COUNT(*) DESC, "
          "\"users\".\"user_name\" ASC");
    static_assert(constraint_probes::can_order_by<
                  User, decltype(ormcxx::count().desc())>);
    static_assert(!constraint_probes::can_order_by<
                  User, decltype(ormcxx::sum(col<&Order::amount>).desc())>);

    // LEFT JOIN nullable column projection
    auto left_q =
        ormcxx::select(col<&User::username>,
                       ormcxx::nullable(col<&Order::amount>),
                       ormcxx::nullable(col<&User::email>))
            .from<User>()
            .left_join<Order>(col<&User::id> == col<&Order::user_id>);
    static_assert(std::same_as<
                  typename decltype(left_q)::row_type,
                  std::tuple<std::string, std::optional<std::int64_t>,
                             std::optional<std::string>>>);
    static_assert(!constraint_probes::can_select_from_to_sql<
                  decltype(ormcxx::nullable(col<&Order::amount>)), User>);
    auto left_sql = left_q.to_sql(ormcxx::dialect_kind::sqlite);
    REQUIRE(left_sql.has_value());
    CHECK(left_sql->sql ==
          "SELECT \"users\".\"user_name\", \"orders\".\"amount\", "
          "\"users\".\"email\" FROM \"users\" LEFT JOIN \"orders\" "
          "ON (\"users\".\"id\" = \"orders\".\"user_id\")");
  }

  SUBCASE("update_query, remove_query, and find_by_pk SQL") {
    auto upd = ormcxx::update<User>()
                   .set<&User::username>("bob")
                   .set_null<&User::email>()
                   .where(col<&User::id> == 7)
                   .to_sql(ormcxx::dialect_kind::postgresql);
    REQUIRE(upd.has_value());
    CHECK(upd->sql ==
          "UPDATE \"users\" SET \"user_name\" = $1, \"email\" = NULL "
          "WHERE (\"id\" = $2)");
    REQUIRE(upd->params.size() == 2);
    CHECK(std::get<std::string>(upd->params[0]) == "bob");
    CHECK(std::get<std::int64_t>(upd->params[1]) == 7);

    auto upd_param = ormcxx::update<User>()
                         .set<&User::username>(ormcxx::param)
                         .where(col<&User::id> == ormcxx::arg<std::int64_t>)
                         .to_sql(ormcxx::dialect_kind::sqlite, "carol", 12);
    REQUIRE(upd_param.has_value());
    CHECK(upd_param->sql ==
          "UPDATE \"users\" SET \"user_name\" = ? WHERE (\"id\" = ?)");
    REQUIRE(upd_param->params.size() == 2);
    CHECK(std::get<std::string>(upd_param->params[0]) == "carol");
    CHECK(std::get<std::int64_t>(upd_param->params[1]) == 12);

    auto empty_upd = ormcxx::update<User>().to_sql_all(
        ormcxx::dialect_kind::sqlite);
    CHECK(!empty_upd.has_value());
    CHECK(empty_upd.error().code == ormcxx::errc::invalid_sql);

    auto rem = ormcxx::remove<User>()
                   .where(col<&User::id> == 9)
                   .to_sql(ormcxx::dialect_kind::mysql);
    REQUIRE(rem.has_value());
    CHECK(rem->sql == "DELETE FROM `users` WHERE (`id` = ?)");
    REQUIRE(rem->params.size() == 1);
    CHECK(std::get<std::int64_t>(rem->params[0]) == 9);

    CHECK(ormcxx::build_find_by_pk_sql<test_entities::CompositeItem>(
              ormcxx::dialect_kind::postgresql) ==
          "SELECT \"composite_items\".\"tenant_id\", "
          "\"composite_items\".\"item_key\", \"composite_items\".\"qty\" "
          "FROM \"composite_items\" WHERE \"tenant_id\" = $1 AND "
          "\"item_key\" = $2 LIMIT 1");
  }
}

TEST_CASE("optional macros: schema and expected error propagation") {
  using test_entities::MacroAccount;
  using test_entities::MacroDefaultName;
  using test_entities::MacroPrivate;
  using test_entities::MacroPrivateDefault;

  SUBCASE("non-intrusive and intrusive table metadata") {
    using acct_meta = ormcxx::entity_meta<MacroAccount>;
    static_assert(acct_meta::table_name() == "macro_accounts");
    static_assert(acct_meta::column_count == 5);
    static_assert(acct_meta::column_names[1] == "acct_name");
    static_assert(acct_meta::column_names[3] == "unique");
    static_assert(acct_meta::column_names[4] == "code");
    static_assert(acct_meta::column_meta<0>::is_primary_key);
    static_assert(acct_meta::column_meta<0>::is_auto_increment);
    static_assert(acct_meta::column_meta<1>::is_unique);
    static_assert(acct_meta::column_meta<1>::varchar_length == 64);
    static_assert(acct_meta::column_meta<2>::varchar_length == 128);
    static_assert(acct_meta::column_meta<3>::is_not_null);
    static_assert(acct_meta::column_meta<3>::default_value == "1");

    using def_meta = ormcxx::entity_meta<MacroDefaultName>;
    static_assert(def_meta::table_name() == "MacroDefaultName");
    static_assert(def_meta::column_count == 2);

    using priv_meta = ormcxx::entity_meta<MacroPrivate>;
    static_assert(priv_meta::table_name() == "macro_private");
    static_assert(priv_meta::column_count == 2);
    static_assert(priv_meta::column_meta<0>::is_auto_increment);
    static_assert(priv_meta::column_meta<1>::varchar_length == 80);

    using priv_def_meta = ormcxx::entity_meta<MacroPrivateDefault>;
    static_assert(priv_def_meta::table_name() == "MacroPrivateDefault");
    static_assert(priv_def_meta::column_count == 1);

    const std::string ddl =
        ormcxx::build_create_table_sql<MacroAccount>(
            ormcxx::dialect_kind::postgresql);
    CHECK(ddl ==
          "CREATE TABLE IF NOT EXISTS \"macro_accounts\" ("
          "\"id\" BIGSERIAL NOT NULL, "
          "\"acct_name\" VARCHAR(64) NOT NULL UNIQUE, "
          "\"email\" VARCHAR(128), "
          "\"unique\" INTEGER NOT NULL DEFAULT 1, "
          "\"code\" TEXT, "
          "PRIMARY KEY (\"id\")"
          ")");

    const std::string priv_ddl =
        ormcxx::build_create_table_sql<MacroPrivate>(
            ormcxx::dialect_kind::sqlite);
    CHECK(priv_ddl ==
          "CREATE TABLE IF NOT EXISTS \"macro_private\" ("
          "\"id_\" INTEGER PRIMARY KEY AUTOINCREMENT, "
          "\"title_\" VARCHAR(80) NOT NULL"
          ")");
  }

  SUBCASE("ORMCXX_TRY and ORMCXX_TRY_ASSIGN propagation") {
    auto make_ok = [](int v) -> ormcxx::expected<int, ormcxx::error> {
      return v * 2;
    };
    auto make_void = [](bool ok) -> ormcxx::expected<void, ormcxx::error> {
      if (!ok) {
        return ormcxx::make_error(ormcxx::errc::invalid_argument, "bad arg");
      }
      return {};
    };
    auto make_ptr = [](int v)
        -> ormcxx::expected<std::unique_ptr<int>, ormcxx::error> {
      return std::make_unique<int>(v);
    };
    auto make_pair = [](bool ok)
        -> ormcxx::expected<std::tuple<int, int>, ormcxx::error> {
      if (!ok) {
        return ormcxx::make_error(ormcxx::errc::prepare_failed, "pair failed");
      }
      return std::tuple<int, int>{3, 4};
    };

    auto run_ok = [&]() -> ormcxx::expected<int, ormcxx::error> {
      ORMCXX_TRY(make_void(true));
      bool hit_else = false;
      if (false)
        ORMCXX_TRY(make_void(false));
      else
        hit_else = true;
      CHECK(hit_else);

      ORMCXX_TRY_ASSIGN(auto a1, make_ok(1)); ORMCXX_TRY_ASSIGN(auto a2, make_ok(2));
      CHECK(a1 == 2);
      CHECK(a2 == 4);
      ORMCXX_TRY_ASSIGN(auto doubled, make_ok(21));
      int existing = 0;
      ORMCXX_TRY_ASSIGN(existing, make_ok(5));
      ORMCXX_TRY_ASSIGN(auto ptr, make_ptr(7));
      ORMCXX_TRY_ASSIGN(auto pair_val, make_pair(true));
      return doubled + existing + *ptr + std::get<0>(pair_val);
    };

    auto ok_res = run_ok();
    REQUIRE(ok_res.has_value());
    CHECK(*ok_res == 42 + 10 + 7 + 3);

    auto run_err_try = [&]() -> ormcxx::expected<int, ormcxx::error> {
      ORMCXX_TRY(make_void(false));
      return 123;
    };
    auto err1 = run_err_try();
    REQUIRE(!err1.has_value());
    CHECK(err1.error().code == ormcxx::errc::invalid_argument);
    CHECK(err1.error().message == "bad arg");

    auto run_err_assign = [&]() -> ormcxx::expected<int, ormcxx::error> {
      ORMCXX_TRY_ASSIGN(auto pair_val, make_pair(false));
      return std::get<0>(pair_val);
    };
    auto err2 = run_err_assign();
    REQUIRE(!err2.has_value());
    CHECK(err2.error().code == ormcxx::errc::prepare_failed);
    CHECK(err2.error().message == "pair failed");

    // Lvalue arguments to ORMCXX_TRY / ORMCXX_TRY_ASSIGN must not be moved from
    ormcxx::expected<void, ormcxx::error> lval_err{
        ormcxx::make_error(ormcxx::errc::invalid_argument, "keep_lval_err")};
    auto propagate_lval_err = [&]() -> ormcxx::expected<int, ormcxx::error> {
      ORMCXX_TRY(lval_err);
      return 1;
    };
    auto lval_err_ret = propagate_lval_err();
    REQUIRE(!lval_err_ret.has_value());
    CHECK(lval_err_ret.error().message == "keep_lval_err");
    CHECK(lval_err.error().message == "keep_lval_err");

    ormcxx::expected<std::string, ormcxx::error> lval_ok{
        std::string("keep_lval_value_long_string_payload")};
    auto propagate_lval_ok =
        [&]() -> ormcxx::expected<std::string, ormcxx::error> {
      ORMCXX_TRY_ASSIGN(std::string copied, lval_ok);
      return copied;
    };
    auto lval_ok_ret = propagate_lval_ok();
    REQUIRE(lval_ok_ret.has_value());
    CHECK(*lval_ok_ret == "keep_lval_value_long_string_payload");
    CHECK(*lval_ok == "keep_lval_value_long_string_payload");

    auto make_str_ptr = [](int v)
        -> ormcxx::expected<std::unique_ptr<int>, ormcxx::error> {
      return std::make_unique<int>(v);
    };
    auto move_rval_ok =
        [&]() -> ormcxx::expected<int, ormcxx::error> {
      ORMCXX_TRY_ASSIGN(auto moved_ptr, make_str_ptr(99));
      return *moved_ptr;
    };
    auto rval_ok_ret = move_rval_ok();
    REQUIRE(rval_ok_ret.has_value());
    CHECK(*rval_ok_ret == 99);
  }
}

TEST_CASE("result<T> alias and native C++20 chrono mapping") {
  using namespace std::chrono;

  ormcxx::result<int> ok_r = 42;
  CHECK(ok_r.has_value());
  CHECK(*ok_r == 42);
  ormcxx::result<> void_ok{};
  CHECK(void_ok.has_value());

  // Schema SQL types
  CHECK(ormcxx::sql_type_name<year_month_day>(ormcxx::dialect_kind::sqlite) ==
        "TEXT");
  CHECK(ormcxx::sql_type_name<year_month_day>(
            ormcxx::dialect_kind::postgresql) == "DATE");
  CHECK(ormcxx::sql_type_name<sys_days>(ormcxx::dialect_kind::duckdb) ==
        "DATE");
  CHECK(ormcxx::sql_type_name<sys_seconds>(ormcxx::dialect_kind::mysql) ==
        "DATETIME");
  CHECK(ormcxx::sql_type_name<sys_time<milliseconds>>(
            ormcxx::dialect_kind::mysql) == "DATETIME(3)");
  CHECK(ormcxx::sql_type_name<sys_time<microseconds>>(
            ormcxx::dialect_kind::mysql) == "DATETIME(6)");
  CHECK(ormcxx::sql_type_name<sys_time<microseconds>>(
            ormcxx::dialect_kind::postgresql) == "TIMESTAMP");

  // Date & timestamp formatting and parsing
  const year_month_day ymd = 2026y / December / 7d;
  const auto ymd_val = ormcxx::to_sql_value(ymd);
  CHECK(std::get<std::string>(ymd_val) == "2026-12-07");
  CHECK(ormcxx::detail::parse_iso_date("2026-12-07") == ymd);
  CHECK(!ormcxx::detail::parse_iso_date("2026-02-30").has_value());
  CHECK(!ormcxx::detail::parse_iso_date("2026-12-07 extra").has_value());

  const auto tp_sec = sys_days{2026y / December / 7d} + 14h + 5min + 9s;
  CHECK(std::get<std::string>(ormcxx::to_sql_value(tp_sec)) ==
        "2026-12-07 14:05:09");
  CHECK(ormcxx::detail::parse_iso_timestamp<seconds>("2026-12-07T14:05:09Z") ==
        tp_sec);

  const sys_time<microseconds> tp_us = tp_sec + 123456us;
  CHECK(std::get<std::string>(ormcxx::to_sql_value(tp_us)) ==
        "2026-12-07 14:05:09.123456");
  CHECK(ormcxx::detail::parse_iso_timestamp<microseconds>(
            "2026-12-07 14:05:09.123456") == tp_us);

  // Pre-1970 subsecond timestamp uses floor<days> cleanly
  const sys_time<microseconds> pre_epoch =
      sys_days{1969y / December / 31d} + 23h + 59min + 59s + 500000us;
  CHECK(std::get<std::string>(ormcxx::to_sql_value(pre_epoch)) ==
        "1969-12-31 23:59:59.500000");
  CHECK(ormcxx::detail::parse_iso_timestamp<microseconds>(
            "1969-12-31 23:59:59.500000") == pre_epoch);

  // Reflectable entity with chrono fields directly
  struct ChronoLog {
    std::int64_t id{};
    year_month_day biz_date{};
    sys_seconds created_at{};
    std::optional<sys_time<microseconds>> updated_at{};
  };
  static_assert(ormcxx::entity_type<ChronoLog>);
  static_assert(ormcxx::entity_meta<ChronoLog>::column_count == 4);
  const auto ddl =
      ormcxx::build_create_table_sql<ChronoLog>(ormcxx::dialect_kind::duckdb);
  CHECK(ddl ==
        "CREATE TABLE IF NOT EXISTS \"ChronoLog\" ("
        "\"id\" BIGINT, \"biz_date\" DATE, \"created_at\" TIMESTAMP, "
        "\"updated_at\" TIMESTAMP)");
}
