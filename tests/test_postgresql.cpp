#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "ormcxx/pool.hpp"
#include "ormcxx/postgresql.hpp"

namespace pg_entities {

enum class Role : std::int16_t { User = 0, Admin = 1 };

struct Account {
  std::int64_t id{};
  std::string name;
  std::optional<std::string> email;
  bool active{true};
  Role role{Role::User};
  ormcxx::decimal<12, 2> balance{"0.00"};
  ormcxx::blob payload{};
  ormcxx::date created_date{"2026-12-06"};
};

struct Ledger {
  std::int64_t id{};
  std::int64_t account_id{};
  std::int64_t amount{};
};

struct ChronoMetric {
  std::int64_t id{};
  std::chrono::sys_time<std::chrono::microseconds> recorded_at{};
};

}  // namespace pg_entities

template <>
struct refl::meta_config<pg_entities::Account> {
  static constexpr std::string_view name = "ormcxx_test_accounts";
  static constexpr auto fields = std::tuple{
      refl::field<&pg_entities::Account::id>(ormcxx::primary_key,
                                             ormcxx::auto_increment),
      refl::field<&pg_entities::Account::name>(
          ormcxx::not_null, ormcxx::unique, ormcxx::varchar<64>),
      refl::field<&pg_entities::Account::email>(ormcxx::varchar<128>),
      refl::field<&pg_entities::Account::active>(ormcxx::not_null),
      refl::field<&pg_entities::Account::role>(ormcxx::not_null),
      refl::field<&pg_entities::Account::balance>(ormcxx::not_null),
      refl::field<&pg_entities::Account::payload>(),
      refl::field<&pg_entities::Account::created_date>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<pg_entities::Ledger> {
  static constexpr std::string_view name = "ormcxx_test_ledgers";
  static constexpr auto fields = std::tuple{
      refl::field<&pg_entities::Ledger::id>(ormcxx::primary_key,
                                            ormcxx::auto_increment),
      refl::field<&pg_entities::Ledger::account_id>(ormcxx::not_null),
      refl::field<&pg_entities::Ledger::amount>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<pg_entities::ChronoMetric> {
  static constexpr std::string_view name = "ormcxx_test_metrics";
  static constexpr auto fields = std::tuple{
      refl::field<&pg_entities::ChronoMetric::id>(ormcxx::primary_key,
                                                  ormcxx::auto_increment),
      refl::field<&pg_entities::ChronoMetric::recorded_at>(ormcxx::not_null),
  };
};

namespace {

static_assert(!std::default_initializable<ormcxx::db<ormcxx::postgresql>>);
static_assert(ormcxx::executor<ormcxx::db<ormcxx::postgresql>>);
static_assert(ormcxx::executor<ormcxx::tx<ormcxx::postgresql>>);

std::optional<ormcxx::postgresql::options> load_pg_options() {
  const char* host = std::getenv("ORMCXX_PG_HOST");
  const char* db = std::getenv("ORMCXX_PG_DB");
  if (!host && !db) {
    return std::nullopt;
  }
  ormcxx::postgresql::options opts;
  opts.host = host ? host : "127.0.0.1";
  if (const char* u = std::getenv("ORMCXX_PG_USER")) {
    opts.user = u;
  }
  else {
    opts.user = "postgres";
  }
  if (const char* p = std::getenv("ORMCXX_PG_PASS")) {
    opts.password = p;
  }
  opts.database = db ? db : "ormcxx_test";
  if (const char* port = std::getenv("ORMCXX_PG_PORT")) {
    opts.port = static_cast<std::uint16_t>(std::atoi(port));
  }
  else {
    opts.port = 5432;
  }
  return opts;
}

}  // namespace

TEST_CASE("postgresql compile-time concept conformance") {
  static_assert(ormcxx::db_backend<ormcxx::postgresql>);
  static_assert(ormcxx::postgresql::dialect_v ==
                ormcxx::dialect_kind::postgresql);
  auto bad = ormcxx::postgresql::open(
      {.host = "127.0.0.1", .database = "missing", .port = 1, .timeout_seconds = 1});
  CHECK(!bad.has_value());
}

#define ORMCXX_REQUIRE_OK(res_expr)                                          \
  do {                                                                       \
    const auto& _ormcxx_res = (res_expr);                                    \
    if (!_ormcxx_res.has_value()) {                                          \
      FAIL(_ormcxx_res.error().describe());                                  \
    }                                                                        \
  } while (false)

TEST_CASE("postgresql end-to-end integration") {
  auto opts = load_pg_options();
  if (!opts) {
    MESSAGE("ORMCXX_PG_HOST / ORMCXX_PG_DB not set; skipping live PostgreSQL test");
    return;
  }

  using ormcxx::arg;
  using ormcxx::col;
  using ormcxx::set;
  using pg_entities::Account;
  using pg_entities::ChronoMetric;
  using pg_entities::Ledger;
  using pg_entities::Role;

  auto db_res = ormcxx::postgresql::open(*opts);
  ORMCXX_REQUIRE_OK(db_res);
  auto& db = *db_res;
  ORMCXX_REQUIRE_OK(db.ping());

  ORMCXX_REQUIRE_OK(db.drop_table<ChronoMetric>());
  ORMCXX_REQUIRE_OK(db.drop_table<Ledger>());
  ORMCXX_REQUIRE_OK(db.drop_table<Account>());
  ORMCXX_REQUIRE_OK(db.create_table<Account>());
  ORMCXX_REQUIRE_OK(db.create_table<Ledger>());
  ORMCXX_REQUIRE_OK(db.create_table<ChronoMetric>());

  const ormcxx::blob sample_blob{std::byte{0x00}, std::byte{0x7F},
                                 std::byte{0xFF}};
  auto id1 = db.insert_id(Account{0, "alice", "alice@ex.com", true, Role::Admin,
                                  "123.45", sample_blob, "2026-12-06"});
  INFO((id1 ? "" : id1.error().describe()));
  REQUIRE(id1.has_value());
  CHECK(*id1 > 0);

  ORMCXX_REQUIRE_OK(db.insert(std::vector<Account>{
      {0, "bob", std::nullopt, false, Role::User, "50.00", {}, "2026-12-06"},
  }));

  ORMCXX_REQUIRE_OK(db.upsert(Account{*id1, "alice", "new@ex.com", true,
                                      Role::Admin, "200.00", sample_blob,
                                      "2026-12-06"}));

  ORMCXX_REQUIRE_OK(db.patch<Account>(*id1, set<&Account::balance>("999.99")));

  auto by_pk = db.find<Account>(*id1);
  ORMCXX_REQUIRE_OK(by_pk);
  REQUIRE(by_pk->has_value());
  CHECK((*by_pk)->name == "alice");

  auto prep_q =
      db.prepare(db.from<Account>().where(col<&Account::id> == arg<std::int64_t>));
  ORMCXX_REQUIRE_OK(prep_q);
  auto pq_one = prep_q->one(*id1);
  ORMCXX_REQUIRE_OK(pq_one);
  REQUIRE(pq_one->has_value());
  CHECK((*pq_one)->balance == ormcxx::decimal<12, 2>{"999.99"});

  auto fetched =
      db.from<Account>().where(col<&Account::id> == *id1).one();
  INFO((fetched ? "" : fetched.error().describe()));
  REQUIRE(fetched.has_value());
  REQUIRE(fetched->has_value());
  CHECK((*fetched)->name == "alice");
  CHECK((*fetched)->active == true);
  CHECK((*fetched)->balance == ormcxx::decimal<12, 2>{"999.99"});
  CHECK((*fetched)->payload == sample_blob);

  ORMCXX_REQUIRE_OK(db.insert(Ledger{0, *id1, 300}));
  auto joined = db.select(col<&Account::name>, ormcxx::sum(col<&Ledger::amount>))
                    .from<Account>()
                    .inner_join<Ledger>(col<&Account::id> ==
                                        col<&Ledger::account_id>)
                    .group_by(col<&Account::name>)
                    .all();
  INFO((joined ? "" : joined.error().describe()));
  REQUIRE(joined.has_value());
  REQUIRE(joined->size() == 1);
  CHECK(std::get<0>(joined->front()) == "alice");
  CHECK(std::get<1>(joined->front()) == std::optional<std::int64_t>{300});

  auto tx_res = db.transaction([&](auto& tx) -> ormcxx::result<void> {
    ORMCXX_REQUIRE_OK(
        tx.execute("DELETE FROM ormcxx_test_ledgers WHERE account_id = ?", *id1));
    return ormcxx::make_error(ormcxx::errc::execute_failed, "rollback check");
  });
  CHECK(!tx_res.has_value());
  CHECK(db.from<Ledger>().count().value() == 1);

  // Early-stop query_one / each() inside an active transaction must not abort tx
  auto tx_early = db.transaction(
      [&](ormcxx::tx<ormcxx::postgresql>& tx) -> ormcxx::result<void> {
    auto first_acc =
        tx.query_one<Account>("SELECT id, name, email, active, role, balance, "
                              "payload, created_date FROM ormcxx_test_accounts "
                              "ORDER BY id");
    ORMCXX_REQUIRE_OK(first_acc);
    REQUIRE(first_acc->has_value());

    std::size_t seen = 0;
    auto each_res = tx.query_each<std::int64_t>(
        "SELECT id FROM ormcxx_test_accounts ORDER BY id",
        [&](std::int64_t) -> bool {
          ++seen;
          return false;
        });
    ORMCXX_REQUIRE_OK(each_res);
    CHECK(seen == 1);

    auto after_early = tx.execute(
        "UPDATE ormcxx_test_ledgers SET amount = amount + 50 WHERE account_id = ?",
        *id1);
    ORMCXX_REQUIRE_OK(after_early);
    CHECK(*after_early == 1);
    return {};
  });
  ORMCXX_REQUIRE_OK(tx_early);
  auto updated_sum =
      db.select(ormcxx::sum(col<&Ledger::amount>)).from<Ledger>().scalar();
  ORMCXX_REQUIRE_OK(updated_sum);
  CHECK(*updated_sum == 350);

  ORMCXX_REQUIRE_OK(db.erase<Ledger>(1));

  // Embedded NUL in string parameter is rejected cleanly
  auto nul_res = db.execute("SELECT $1::text", std::string("a\0b", 3));
  CHECK(!nul_res.has_value());
  CHECK(nul_res.error().code == ormcxx::errc::bind_failed);

  // Duplicate unique violation
  auto dup_res = db.insert(
      Account{0, "alice", std::nullopt, true, Role::User, "1.00", {}, "2026-12-06"});
  CHECK(!dup_res.has_value());
  CHECK(dup_res.error().is_unique_violation());

  // Microsecond chrono roundtrip
  using namespace std::chrono;
  const sys_time<microseconds> ts_us =
      sys_days{2026y / December / 7d} + 9h + 8min + 7s + 654321us;
  auto mid = db.insert_id(ChronoMetric{0, ts_us});
  ORMCXX_REQUIRE_OK(mid);
  auto m_row = db.find<ChronoMetric>(*mid);
  ORMCXX_REQUIRE_OK(m_row);
  REQUIRE(m_row->has_value());
  CHECK((*m_row)->recorded_at == ts_us);

  // Prepared statement destroyed inside active tx is deferred and deallocated
  // once the transaction commits
  auto tx_prep = db.transaction(
      [&](ormcxx::tx<ormcxx::postgresql>& tx) -> ormcxx::result<void> {
        auto pq = tx.prepare(
            tx.from<Account>().where(col<&Account::id> == arg<std::int64_t>));
        ORMCXX_REQUIRE_OK(pq);
        auto r = pq->one(*id1);
        ORMCXX_REQUIRE_OK(r);
        REQUIRE(r->has_value());
        return {};
      });
  ORMCXX_REQUIRE_OK(tx_prep);
  ORMCXX_REQUIRE_OK(db.ping());

  ormcxx::connection_pool<ormcxx::postgresql> pool(
      ormcxx::pool_options{.min_size = 1, .max_size = 2}, *opts);
  ORMCXX_REQUIRE_OK(pool.init());
  {
    auto conn = pool.acquire();
    INFO((conn ? "" : conn.error().describe()));
    REQUIRE(conn.has_value());
    CHECK((*conn)->from<Account>().count().value() == 2);
  }

  std::atomic<int> pool_errs{0};
  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) {
    workers.emplace_back([&]() {
      for (int k = 0; k < 5; ++k) {
        auto c = pool.acquire();
        if (!c || !(*c)->query_one<int>("SELECT 1")) {
          pool_errs.fetch_add(1, std::memory_order_relaxed);
        }
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }
  CHECK(pool_errs.load() == 0);
  CHECK(pool.size() <= 2);

  ORMCXX_REQUIRE_OK(db.drop_table<ChronoMetric>());
  ORMCXX_REQUIRE_OK(db.drop_table<Ledger>());
  ORMCXX_REQUIRE_OK(db.drop_table<Account>());
}
