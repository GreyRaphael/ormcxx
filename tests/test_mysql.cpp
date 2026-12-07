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

#include "ormcxx/mysql.hpp"
#include "ormcxx/pool.hpp"

namespace mysql_entities {

enum class Role : std::uint8_t { User = 0, Admin = 1 };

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

}  // namespace mysql_entities

template <>
struct refl::meta_config<mysql_entities::Account> {
  static constexpr std::string_view name = "ormcxx_test_accounts";
  static constexpr auto fields = std::tuple{
      refl::field<&mysql_entities::Account::id>(ormcxx::primary_key,
                                                ormcxx::auto_increment),
      refl::field<&mysql_entities::Account::name>(
          ormcxx::not_null, ormcxx::unique, ormcxx::varchar<64>),
      refl::field<&mysql_entities::Account::email>(ormcxx::varchar<128>),
      refl::field<&mysql_entities::Account::active>(ormcxx::not_null),
      refl::field<&mysql_entities::Account::role>(ormcxx::not_null),
      refl::field<&mysql_entities::Account::balance>(ormcxx::not_null),
      refl::field<&mysql_entities::Account::payload>(),
      refl::field<&mysql_entities::Account::created_date>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<mysql_entities::Ledger> {
  static constexpr std::string_view name = "ormcxx_test_ledgers";
  static constexpr auto fields = std::tuple{
      refl::field<&mysql_entities::Ledger::id>(ormcxx::primary_key,
                                               ormcxx::auto_increment),
      refl::field<&mysql_entities::Ledger::account_id>(ormcxx::not_null),
      refl::field<&mysql_entities::Ledger::amount>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<mysql_entities::ChronoMetric> {
  static constexpr std::string_view name = "ormcxx_test_metrics";
  static constexpr auto fields = std::tuple{
      refl::field<&mysql_entities::ChronoMetric::id>(ormcxx::primary_key,
                                                     ormcxx::auto_increment),
      refl::field<&mysql_entities::ChronoMetric::recorded_at>(ormcxx::not_null),
  };
};

namespace {

static_assert(!std::default_initializable<ormcxx::db<ormcxx::mysql>>);
static_assert(ormcxx::executor<ormcxx::db<ormcxx::mysql>>);
static_assert(ormcxx::executor<ormcxx::tx<ormcxx::mysql>>);

std::optional<ormcxx::mysql::options> load_mysql_options() {
  const char* host = std::getenv("ORMCXX_MYSQL_HOST");
  const char* db = std::getenv("ORMCXX_MYSQL_DB");
  if (!host && !db) {
    return std::nullopt;
  }
  ormcxx::mysql::options opts;
  opts.host = host ? host : "127.0.0.1";
  if (const char* u = std::getenv("ORMCXX_MYSQL_USER")) {
    opts.user = u;
  }
  else {
    opts.user = "root";
  }
  if (const char* p = std::getenv("ORMCXX_MYSQL_PASS")) {
    opts.password = p;
  }
  opts.database = db ? db : "ormcxx_test";
  if (const char* port = std::getenv("ORMCXX_MYSQL_PORT")) {
    opts.port = static_cast<std::uint16_t>(std::atoi(port));
  }
  else {
    opts.port = 3306;
  }
  return opts;
}

}  // namespace

TEST_CASE("mysql compile-time concept conformance") {
  static_assert(ormcxx::db_backend<ormcxx::mysql>);
  static_assert(ormcxx::mysql::dialect_v == ormcxx::dialect_kind::mysql);
  auto bad = ormcxx::mysql::open(
      {.host = "127.0.0.1", .database = "missing", .port = 1, .timeout_seconds = 1});
  CHECK(!bad.has_value());
  auto bad_ssl = ormcxx::mysql::open(
      {.host = "127.0.0.1", .database = "missing", .ssl_mode = "BOGUS"});
  CHECK(!bad_ssl.has_value());
  CHECK(bad_ssl.error().code == ormcxx::errc::invalid_argument);
}

#define ORMCXX_REQUIRE_OK(res_expr)                                          \
  do {                                                                       \
    const auto& _ormcxx_res = (res_expr);                                    \
    if (!_ormcxx_res.has_value()) {                                          \
      FAIL(_ormcxx_res.error().describe());                                  \
    }                                                                        \
  } while (false)

TEST_CASE("mysql end-to-end integration") {
  auto opts = load_mysql_options();
  if (!opts) {
    MESSAGE("ORMCXX_MYSQL_HOST / ORMCXX_MYSQL_DB not set; skipping live MySQL test");
    return;
  }

  using mysql_entities::Account;
  using mysql_entities::ChronoMetric;
  using mysql_entities::Ledger;
  using mysql_entities::Role;
  using ormcxx::arg;
  using ormcxx::col;
  using ormcxx::set;

  auto db_res = ormcxx::mysql::open(*opts);
  ORMCXX_REQUIRE_OK(db_res);
  auto& db = *db_res;
  ORMCXX_REQUIRE_OK(db.ping());

  ORMCXX_REQUIRE_OK(db.drop_table<ChronoMetric>());
  ORMCXX_REQUIRE_OK(db.drop_table<Ledger>());
  ORMCXX_REQUIRE_OK(db.drop_table<Account>());
  ORMCXX_REQUIRE_OK(db.create_table<Account>());
  ORMCXX_REQUIRE_OK(db.create_table<Ledger>());
  ORMCXX_REQUIRE_OK(db.create_table<ChronoMetric>());

  auto id1 = db.insert_id(Account{0, "alice", "alice@ex.com", true, Role::Admin,
                                  "123.45",
                                  ormcxx::blob{std::byte{0x01}, std::byte{0x00},
                                               std::byte{0xFF}},
                                  "2026-12-06"});
  INFO((id1 ? "" : id1.error().describe()));
  REQUIRE(id1.has_value());
  CHECK(*id1 > 0);

  ORMCXX_REQUIRE_OK(db.insert(std::vector<Account>{
      {0, "bob", std::nullopt, false, Role::User, "50.00", {}, "2026-12-06"},
  }));

  ORMCXX_REQUIRE_OK(db.upsert(Account{*id1, "alice", "new@ex.com", true,
                                      Role::Admin, "200.00", {}, "2026-12-06"}));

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
  CHECK((*fetched)->balance == ormcxx::decimal<12, 2>{"999.99"});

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

  ORMCXX_REQUIRE_OK(db.erase<Ledger>(1));

  // Duplicate unique violation & microsecond DATETIME(6) roundtrip
  auto dup_res = db.insert(
      Account{0, "alice", std::nullopt, true, Role::User, "1.00", {}, "2026-12-06"});
  CHECK(!dup_res.has_value());
  CHECK(dup_res.error().is_unique_violation());

  using namespace std::chrono;
  const sys_time<microseconds> ts_us =
      sys_days{2026y / December / 7d} + 9h + 8min + 7s + 654321us;
  auto mid = db.insert_id(ChronoMetric{0, ts_us});
  ORMCXX_REQUIRE_OK(mid);
  auto m_row = db.find<ChronoMetric>(*mid);
  ORMCXX_REQUIRE_OK(m_row);
  REQUIRE(m_row->has_value());
  CHECK((*m_row)->recorded_at == ts_us);

  // >256 byte text truncation refetch & streaming_fetch mode
  auto long_text = db.query_one<std::string>("SELECT REPEAT('m', 1024)");
  ORMCXX_REQUIRE_OK(long_text);
  REQUIRE(long_text->has_value());
  CHECK(long_text->value() == std::string(1024, 'm'));

  auto stream_opts = *opts;
  stream_opts.streaming_fetch = true;
  auto stream_db = ormcxx::mysql::open(stream_opts);
  ORMCXX_REQUIRE_OK(stream_db);
  auto stream_long = stream_db->query_one<std::string>("SELECT REPEAT('s', 1024)");
  ORMCXX_REQUIRE_OK(stream_long);
  REQUIRE(stream_long->has_value());
  CHECK(stream_long->value() == std::string(1024, 's'));

  ormcxx::connection_pool<ormcxx::mysql> pool(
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
