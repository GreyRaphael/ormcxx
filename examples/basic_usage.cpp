#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "ormcxx/pool.hpp"
#include "ormcxx/sqlite.hpp"

// 1. Plain aggregate struct works out-of-the-box without meta_config.
struct AuditLog {
  std::int64_t id{};
  std::string action;
};

// 2. Non-intrusive schema metadata via refl::meta_config<T>.
struct User {
  std::int64_t id{};
  std::string name;
  std::optional<std::string> email;
  int age{};
};

struct Order {
  std::int64_t id{};
  std::int64_t user_id{};
  std::int64_t amount{};
};

template <>
struct refl::meta_config<User> {
  static constexpr std::string_view name = "users";
  static constexpr auto fields = std::tuple{
      refl::field<&User::id>(ormcxx::primary_key, ormcxx::auto_increment),
      refl::field<&User::name>(ormcxx::not_null, ormcxx::unique,
                               ormcxx::varchar<64>),
      refl::field<&User::email>(ormcxx::varchar<128>),
      refl::field<&User::age>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<Order> {
  static constexpr std::string_view name = "orders";
  static constexpr auto fields = std::tuple{
      refl::field<&Order::id>(ormcxx::primary_key, ormcxx::auto_increment),
      refl::field<&Order::user_id>(ormcxx::not_null),
      refl::field<&Order::amount>(ormcxx::not_null),
  };
};

int main() {
  using ormcxx::col;

  ormcxx::db<ormcxx::sqlite> db;
  if (auto r = db.open(":memory:"); !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }

  if (!db.create_table<AuditLog>() || !db.create_table<User>() ||
      !db.create_table<Order>()) {
    std::cerr << "Failed to create tables\n";
    return 1;
  }

  // Insert and retrieve generated auto-increment ID.
  auto alice_id = db.insert_id(User{0, "alice", "alice@example.com", 28});
  if (!alice_id) {
    std::cerr << alice_id.error().describe() << "\n";
    return 1;
  }

  // Batch insert in a transaction.
  auto batch = db.insert(std::vector<User>{
      {0, "bob", std::nullopt, 22},
      {0, "carol", "carol@example.com", 31},
  });
  if (!batch) {
    std::cerr << batch.error().describe() << "\n";
    return 1;
  }

  // Upsert & partial field update.
  if (auto r = db.upsert(User{*alice_id, "alice", "alice@new.com", 29}); !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }
  if (auto r = db.update<&User::age>(User{*alice_id, "", std::nullopt, 30});
      !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }

  // Fluent parameterized query.
  auto adults = db.from<User>()
                    .where(col<&User::age>() >= 25 &&
                           col<&User::email>().is_not_null())
                    .order_by(col<&User::id>().asc())
                    .all();
  if (adults) {
    for (const auto& u : *adults) {
      std::cout << "User #" << u.id << ": " << u.name << " (" << u.age << ")\n";
    }
  }

  // Transaction closure with automatic commit / rollback.
  auto tx_res = db.transaction([&]() -> ormcxx::expected<void, ormcxx::error> {
    auto r1 = db.insert(Order{0, *alice_id, 150});
    if (!r1) {
      return ormcxx::unexpected<ormcxx::error>(r1.error());
    }
    auto r2 = db.insert(Order{0, *alice_id, 250});
    if (!r2) {
      return ormcxx::unexpected<ormcxx::error>(r2.error());
    }
    return {};
  });
  if (!tx_res) {
    std::cerr << tx_res.error().describe() << "\n";
    return 1;
  }

  // Join + aggregation.
  auto summary =
      db.select(col<&User::name>(), ormcxx::count(),
                ormcxx::sum(col<&Order::amount>()))
          .from<User>()
          .inner_join<Order>(col<&User::id>() == col<&Order::user_id>())
          .group_by(col<&User::name>())
          .all();
  if (summary && !summary->empty()) {
    const auto& [uname, cnt, total] = summary->front();
    std::cout << uname << " orders=" << cnt
              << " total=" << total.value_or(0) << "\n";
  }

  // RAII connection pool (file or shared in-memory URI).
  ormcxx::connection_pool<ormcxx::sqlite> pool(
      ormcxx::pool_options{.min_size = 1, .max_size = 4},
      ormcxx::connect_options{.database = ":memory:"});
  if (auto conn = pool.acquire()) {
    auto ping_res = (*conn)->ping();
    std::cout << "Pool ping ok=" << ping_res.has_value() << "\n";
  }

  return 0;
}
