#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "ormcxx/macros.hpp"
#include "ormcxx/sqlite.hpp"

struct Customer {
  std::int64_t id{};
  std::string name;
  std::string tier;
  std::optional<std::string> city;
};

struct Order {
  std::int64_t id{};
  std::int64_t customer_id{};
  std::int64_t amount{};
  std::string status;
};

ORMCXX_TABLE(Customer, "customers",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(name, not_null, unique, varchar<64>),
             ORMCXX_FIELD(tier, not_null, varchar<32>),
             ORMCXX_FIELD(city, varchar<64>));

ORMCXX_TABLE(Order, "orders",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(customer_id, not_null),
             ORMCXX_FIELD(amount, not_null),
             ORMCXX_FIELD(status, not_null, varchar<32>));

static ormcxx::result<void> run() {
  using ormcxx::arg;
  using ormcxx::col;

  // 1. Standalone dialect SQL generation (no live DB connection needed).
  auto pg_sql =
      ormcxx::from<Customer>()
          .where(col<&Customer::tier>.in(std::vector<std::string>{"gold", "vip"}) &&
                 col<&Customer::name>.like("a%"))
          .order_by<&Customer::id>(ormcxx::desc)
          .limit(10)
          .to_sql(ormcxx::dialect_kind::postgresql);
  ORMCXX_TRY(pg_sql);
  std::cout << "Generated PG SQL: " << pg_sql->sql << "\n";

  // 2. Open SQLite and seed sample data.
  ORMCXX_TRY_ASSIGN(auto db, ormcxx::sqlite::open());
  ORMCXX_TRY(db.create_table<Customer>());
  ORMCXX_TRY(db.create_table<Order>());

  ORMCXX_TRY(db.insert(std::vector<Customer>{
      {0, "alice", "vip", "Shanghai"},
      {0, "bob", "gold", "Beijing"},
      {0, "carol", "standard", std::nullopt},
  }));
  ORMCXX_TRY(db.insert(std::vector<Order>{
      {0, 1, 300, "paid"},
      {0, 1, 500, "paid"},
      {0, 2, 150, "pending"},
      {0, 2, 250, "paid"},
  }));

  // 3. Fluent predicates + JOIN + GROUP BY + HAVING + aggregate projections.
  ORMCXX_TRY_ASSIGN(
      auto summary,
      db.select(col<&Customer::name>, ormcxx::count(),
                ormcxx::sum(col<&Order::amount>),
                ormcxx::avg(col<&Order::amount>))
          .from<Customer>()
          .inner_join<Order>(col<&Customer::id> == col<&Order::customer_id>)
          .where(col<&Order::status> == "paid" &&
                 col<&Order::amount>.between(100, 1000))
          .group_by<&Customer::name>()
          .having(ormcxx::sum(col<&Order::amount>) >= 200)
          .order_by(ormcxx::col<&Customer::name>.asc())
          .all());

  for (const auto& [cname, cnt, total, average] : summary) {
    std::cout << "Summary " << cname << ": count=" << cnt
              << " total=" << total.value_or(0)
              << " avg=" << average.value_or(0.0) << "\n";
  }

  // 4. Streaming each() with early stop + raw query_each().
  int seen = 0;
  ORMCXX_TRY(db.from<Customer>().order_by<&Customer::id>().each(
      [&](const Customer& c) {
        ++seen;
        std::cout << "Stream customer #" << c.id << ": " << c.name << "\n";
        return seen < 2;  // Stop cleanly after 2 rows.
      }));

  ORMCXX_TRY(db.query_each<std::tuple<std::string, std::int64_t>>(
      "SELECT c.name, o.amount FROM customers c "
      "JOIN orders o ON c.id = o.customer_id "
      "WHERE o.amount >= ? ORDER BY o.id ASC",
      [](std::tuple<std::string, std::int64_t>&& row) {
        std::cout << "Raw row: " << std::get<0>(row) << " -> "
                  << std::get<1>(row) << "\n";
      },
      250));

  // 5. Strongly-typed reusable prepare() for select, update, and remove.
  ORMCXX_TRY_ASSIGN(
      auto find_by_status_min,
      db.prepare(db.from<Order>()
                     .where(col<&Order::status> == arg<std::string_view> &&
                            col<&Order::amount> >= arg<std::int64_t>)
                     .order_by<&Order::id>()));

  ORMCXX_TRY_ASSIGN(auto high_paid, find_by_status_min.all("paid", 400));
  ORMCXX_TRY_ASSIGN(auto first_pending, find_by_status_min.one("pending", 100));
  std::cout << "Prepared select high_paid=" << high_paid.size()
            << " pending_found=" << first_pending.has_value() << "\n";

  ORMCXX_TRY_ASSIGN(
      auto mark_paid,
      db.prepare(db.update<Order>()
                     .set<&Order::status>("paid")
                     .where(col<&Order::id> == arg<std::int64_t>)));
  ORMCXX_TRY_ASSIGN(auto updated, mark_paid.execute(3));
  std::cout << "Prepared update rows=" << updated << "\n";

  ORMCXX_TRY_ASSIGN(
      auto prune_small,
      db.prepare(
          db.remove<Order>().where(col<&Order::amount> < arg<std::int64_t>)));
  ORMCXX_TRY_ASSIGN(auto removed, prune_small.execute(200));
  std::cout << "Prepared remove rows=" << removed << "\n";

  // 6. Scalar helper.
  ORMCXX_TRY_ASSIGN(
      auto remaining_orders,
      db.select(ormcxx::count()).from<Order>().scalar());
  std::cout << "Remaining orders=" << remaining_orders << "\n";
  return {};
}

int main() {
  if (auto r = run(); !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }
  return 0;
}
