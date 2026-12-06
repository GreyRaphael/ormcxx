#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

#include "ormcxx/macros.hpp"
#include "ormcxx/sqlite.hpp"

// 1. Plain aggregate struct: works immediately with zero metadata boilerplate.
struct AuditEntry {
  std::int64_t id{};
  std::string message;
};

enum class Role : std::uint8_t { Viewer = 0, Editor = 1, Admin = 2 };

// 2. Non-intrusive metadata via refl::meta_config<T> with C++20 <chrono>,
//    decimal<P,S>, blob, enum, array<char, N>, alias, and skip.
struct Employee {
  std::int64_t id{};
  std::string name;
  std::optional<std::string> email;
  Role role{Role::Viewer};
  int level{};
  std::array<char, 6> badge{};
  ormcxx::decimal<12, 2> salary{"0.00"};
  std::chrono::year_month_day hire_date{};
  std::chrono::sys_seconds created_at{};
  std::optional<std::chrono::sys_time<std::chrono::microseconds>> last_login{};
  ormcxx::blob avatar{};
  std::string local_cache;  // Skipped by persistence
};

template <>
struct refl::meta_config<Employee> {
  static constexpr std::string_view name = "employees";
  static constexpr auto fields = std::tuple{
      refl::field<&Employee::id>(ormcxx::primary_key, ormcxx::auto_increment),
      refl::field<&Employee::name>(refl::alias<"emp_name">, ormcxx::not_null,
                                   ormcxx::unique, ormcxx::varchar<64>),
      refl::field<&Employee::email>(ormcxx::varchar<128>),
      refl::field<&Employee::role>(ormcxx::not_null),
      refl::field<&Employee::level>(ormcxx::not_null,
                                    ormcxx::default_val<"1">),
      refl::field<&Employee::badge>(ormcxx::not_null),
      refl::field<&Employee::salary>(ormcxx::not_null),
      refl::field<&Employee::hire_date>(ormcxx::not_null),
      refl::field<&Employee::created_at>(ormcxx::not_null),
      refl::field<&Employee::last_login>(),
      refl::field<&Employee::avatar>(ormcxx::not_null),
      refl::field<&Employee::local_cache>(refl::skip),
  };
};

// 3. Optional compact macro: global composite-PK table.
struct SettingKv {
  int ns{};
  std::string key;
  std::string val;
};

ORMCXX_TABLE(SettingKv, "settings",
             ORMCXX_FIELD(ns, primary_key),
             ORMCXX_FIELD(key, primary_key, varchar<64>),
             ORMCXX_FIELD(val, not_null));

// 4. Optional intrusive macro for classes encapsulating private members.
class ApiCredential {
 public:
  ApiCredential() = default;
  ApiCredential(std::int64_t id, std::string token)
      : id_(id), token_(std::move(token)) {}

  [[nodiscard]] std::int64_t id() const noexcept { return id_; }
  [[nodiscard]] const std::string& token() const noexcept { return token_; }

 private:
  std::int64_t id_{};
  std::string token_{};

  ORMCXX_INTRUSIVE_TABLE(ApiCredential, "api_credentials",
                         ORMCXX_FIELD(id_, primary_key, auto_increment),
                         ORMCXX_FIELD(token_, not_null, unique, varchar<96>));
};

static ormcxx::result<void> run() {
  using namespace std::chrono;
  using ormcxx::col;
  using ormcxx::set;

  ORMCXX_TRY_ASSIGN(auto db, ormcxx::sqlite::open());
  ORMCXX_TRY(db.create_table<AuditEntry>());
  ORMCXX_TRY(db.create_table<Employee>());
  ORMCXX_TRY(db.create_table<SettingKv>());
  ORMCXX_TRY(db.create_table<ApiCredential>());

  ORMCXX_TRY(db.insert(AuditEntry{1, "schema initialized"}));

  const year_month_day hire = 2026y / December / 7d;
  const sys_seconds created = sys_days{hire} + 9h + 30min + 15s;
  const sys_time<microseconds> login = created + 125000us;

  Employee emp{
      0,
      "alice",
      "alice@example.com",
      Role::Admin,
      3,
      {'E', '0', '0', '1', 'A', 'Z'},
      ormcxx::decimal<12, 2>{"18500.50"},
      hire,
      created,
      login,
      ormcxx::blob{std::byte{0xCA}, std::byte{0xFE}},
      "not_persisted",
  };
  ORMCXX_TRY_ASSIGN(auto emp_id, db.insert_id(emp));

  ORMCXX_TRY_ASSIGN(auto loaded, db.find<Employee>(emp_id));
  if (loaded) {
    std::cout << "Employee #" << loaded->id << ": " << loaded->name
              << " salary=" << loaded->salary.view()
              << " cache_empty=" << loaded->local_cache.empty() << "\n";
  }

  // Composite PK: insert -> find -> patch -> erase
  ORMCXX_TRY(db.insert(SettingKv{100, "theme", "light"}));
  ORMCXX_TRY(db.patch<SettingKv>(std::tuple{100, "theme"},
                                 set<&SettingKv::val>("dark")));
  ORMCXX_TRY_ASSIGN(auto kv, db.find<SettingKv>(100, "theme"));
  if (kv) {
    std::cout << "Setting (" << kv->ns << ", " << kv->key << ") = " << kv->val
              << "\n";
  }
  ORMCXX_TRY_ASSIGN(auto erased, db.erase<SettingKv>(100, "theme"));
  std::cout << "Erased composite PK rows=" << erased << "\n";

  // Private-member intrusive entity
  ORMCXX_TRY_ASSIGN(auto cred_id,
                    db.insert_id(ApiCredential{0, "tok_live_abc123"}));
  ORMCXX_TRY_ASSIGN(auto cred, db.find<ApiCredential>(cred_id));
  if (cred) {
    std::cout << "Credential #" << cred->id() << ": " << cred->token() << "\n";
  }

  // Query by <chrono> year_month_day
  ORMCXX_TRY_ASSIGN(
      auto hired_today,
      db.from<Employee>().where(col<&Employee::hire_date> == hire).count());
  std::cout << "Employees hired on date=" << hired_today << "\n";
  return {};
}

int main() {
  if (auto r = run(); !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }
  return 0;
}
