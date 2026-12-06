#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "ormcxx/duckdb.hpp"
#include "ormcxx/macros.hpp"
#include "ormcxx/pool.hpp"

namespace duckdb_entities {

enum class Status : std::uint8_t { Inactive = 0, Active = 1, Banned = 2 };

struct User {
  std::int64_t id{};
  std::string name;
  std::optional<std::string> email;
  int age{};
  Status status{Status::Active};
};

struct Order {
  std::int64_t id{};
  std::int64_t user_id{};
  std::int64_t amount{};
  std::string item;
};

struct AllTypes {
  std::int64_t id{};
  bool flag{};
  char ch{};
  std::int16_t i16{};
  std::uint32_t u32{};
  std::uint64_t u64{};
  double score{};
  std::string text;
  std::array<char, 6> fixed_code{};
  ormcxx::blob raw_blob{};
  std::vector<char> char_blob{};
  ormcxx::date biz_date{};
  ormcxx::time biz_time{};
  ormcxx::datetime paid_at{};
  ormcxx::timestamp created_at{};
  ormcxx::decimal<12, 2> amount{};
  std::optional<int> opt_int{};
};

struct CompositeKv {
  int ns{};
  std::string k;
  std::string v;
};

struct TagPair {
  int a{};
  int b{};
};

struct PoolEvent {
  int worker{};
  int seq{};
  std::string payload;
};

class PrivateRecord {
 public:
  PrivateRecord() = default;
  PrivateRecord(std::int64_t id, std::string body)
      : id_(id), body_(std::move(body)) {}

  [[nodiscard]] std::int64_t id() const noexcept { return id_; }
  [[nodiscard]] const std::string& body() const noexcept { return body_; }

 private:
  std::int64_t id_{};
  std::string body_{};

  ORMCXX_INTRUSIVE_TABLE(PrivateRecord, "private_records",
                         ORMCXX_FIELD(id_, primary_key, auto_increment),
                         ORMCXX_FIELD(body_, not_null));
};

struct MacroNote {
  std::int64_t id{};
  std::string title;
  std::optional<std::string> tag;
};

}  // namespace duckdb_entities

ORMCXX_TABLE(duckdb_entities::User, "users",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(name, not_null, unique),
             ORMCXX_FIELD(email),
             ORMCXX_FIELD(age, not_null),
             ORMCXX_FIELD(status, not_null));

ORMCXX_TABLE(duckdb_entities::Order, "orders",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(user_id, not_null),
             ORMCXX_FIELD(amount, not_null),
             ORMCXX_FIELD(item, not_null));

ORMCXX_TABLE(duckdb_entities::AllTypes, "all_types",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(flag, not_null),
             ORMCXX_FIELD(ch, not_null),
             ORMCXX_FIELD(i16, not_null),
             ORMCXX_FIELD(u32, not_null),
             ORMCXX_FIELD(u64, not_null),
             ORMCXX_FIELD(score, not_null),
             ORMCXX_FIELD(text, not_null),
             ORMCXX_FIELD(fixed_code, not_null),
             ORMCXX_FIELD(raw_blob, not_null),
             ORMCXX_FIELD(char_blob, not_null),
             ORMCXX_FIELD(biz_date, not_null),
             ORMCXX_FIELD(biz_time, not_null),
             ORMCXX_FIELD(paid_at, not_null),
             ORMCXX_FIELD(created_at, not_null),
             ORMCXX_FIELD(amount, not_null),
             ORMCXX_FIELD(opt_int));

ORMCXX_TABLE(duckdb_entities::CompositeKv, "composite_kv",
             ORMCXX_FIELD(ns, primary_key),
             ORMCXX_FIELD(k, primary_key),
             ORMCXX_FIELD(v, not_null));

ORMCXX_TABLE(duckdb_entities::TagPair, "tag_pairs",
             ORMCXX_FIELD(a, primary_key),
             ORMCXX_FIELD(b, primary_key));

ORMCXX_TABLE(duckdb_entities::MacroNote, "macro_notes",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(title, not_null, unique, varchar<64>),
             ORMCXX_FIELD(tag));

TEST_CASE("duckdb compile-time concept, lifecycle, and shared memory db") {
  static_assert(!std::default_initializable<ormcxx::db<ormcxx::duckdb>>);
  static_assert(ormcxx::db_backend<ormcxx::duckdb>);
  static_assert(ormcxx::executor<ormcxx::db<ormcxx::duckdb>>);
  static_assert(ormcxx::executor<ormcxx::tx<ormcxx::duckdb>>);
  static_assert(ormcxx::duckdb::dialect_v == ormcxx::dialect_kind::duckdb);

  auto empty_path = ormcxx::duckdb::open("");
  CHECK(!empty_path.has_value());
  CHECK(empty_path.error().code == ormcxx::errc::invalid_argument);

  auto db_res = ormcxx::duckdb::open(
      ormcxx::duckdb::options{.path = ":memory:", .threads = 2});
  REQUIRE(db_res.has_value());
  auto db = std::move(*db_res);
  CHECK(db.is_open());
  CHECK(db.ping().has_value());

  auto bad_sql = db.execute("SELECT * FROM missing_table");
  CHECK(!bad_sql.has_value());
  CHECK(bad_sql.error().code == ormcxx::errc::execute_failed);

  // Shared in-memory connection observes tables created on primary handle.
  REQUIRE(db.create_table<duckdb_entities::PoolEvent>().has_value());
  REQUIRE(db.insert(duckdb_entities::PoolEvent{1, 1, "hello"}).has_value());

  auto db2_res = ormcxx::duckdb::open_shared(db);
  REQUIRE(db2_res.has_value());
  auto& db2 = *db2_res;
  auto count_res = db2.from<duckdb_entities::PoolEvent>().count();
  REQUIRE(count_res.has_value());
  CHECK(*count_res == 1);

  db2.close();
  db.close();
  CHECK(!db.is_open());
  CHECK(db.ping().error().code == ormcxx::errc::not_connected);
}

TEST_CASE("duckdb CRUD, batch, upsert, partial update, remove, and drop") {
  using duckdb_entities::CompositeKv;
  using duckdb_entities::PrivateRecord;
  using duckdb_entities::Status;
  using duckdb_entities::TagPair;
  using duckdb_entities::User;

  auto db_res = ormcxx::duckdb::open();
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<User>().has_value());
  REQUIRE(db.create_table<CompositeKv>().has_value());
  REQUIRE(db.create_table<TagPair>().has_value());
  REQUIRE(db.create_table<PrivateRecord>().has_value());

  // Sequence-backed insert_id
  auto id1 = db.insert_id(User{0, "alice", "alice@ex.com", 28, Status::Active});
  REQUIRE(id1.has_value());
  CHECK(*id1 == 1);

  auto id2 = db.insert_id(User{0, "bob", std::nullopt, 22, Status::Banned});
  REQUIRE(id2.has_value());
  CHECK(*id2 == 2);

  // Batch insert
  std::vector<User> batch{
      {0, "carol", "carol@ex.com", 31, Status::Active},
      {0, "dave", std::nullopt, 19, Status::Inactive},
  };
  auto inserted = db.insert(batch);
  REQUIRE(inserted.has_value());
  CHECK(*inserted == 2);

  // Read back all ordered
  auto users =
      db.from<User>().order_by(ormcxx::col<&User::id>.asc()).all();
  REQUIRE(users.has_value());
  REQUIRE(users->size() == 4);
  CHECK((*users)[0].name == "alice");
  CHECK((*users)[1].email == std::nullopt);
  CHECK((*users)[1].status == Status::Banned);
  CHECK((*users)[2].id == 3);
  CHECK((*users)[3].id == 4);

  // Full update & partial field update
  User alice = (*users)[0];
  alice.age = 29;
  alice.email = "alice@new.com";
  CHECK(db.update(alice).value() == 1);
  CHECK(db.update<&User::age>(User{alice.id, "", std::nullopt, 30,
                                   Status::Active})
            .value() == 1);

  auto alice_reloaded =
      db.from<User>().where(ormcxx::col<&User::id> == alice.id).one();
  REQUIRE(alice_reloaded.has_value());
  REQUIRE(alice_reloaded->has_value());
  CHECK((*alice_reloaded)->age == 30);
  CHECK((*alice_reloaded)->email == "alice@new.com");

  // Composite PK upsert & PK-only DO NOTHING
  CHECK(db.upsert(CompositeKv{1, "lang", "cpp"}).value() == 1);
  CHECK(db.upsert(CompositeKv{1, "lang", "c++20"}).value() == 1);
  auto kv = db.from<CompositeKv>()
                .where(ormcxx::col<&CompositeKv::ns> == 1 &&
                       ormcxx::col<&CompositeKv::k> == "lang")
                .one();
  REQUIRE(kv.has_value());
  REQUIRE(kv->has_value());
  CHECK((*kv)->v == "c++20");

  CHECK(db.upsert(TagPair{1, 2}).value() == 1);
  CHECK(db.upsert(TagPair{1, 2}).value() == 0);

  // Intrusive class via ORMCXX_INTRUSIVE_TABLE
  auto rec_id = db.insert_id(PrivateRecord{0, "private fields work"});
  REQUIRE(rec_id.has_value());
  auto recs = db.from<PrivateRecord>().all();
  REQUIRE(recs.has_value());
  REQUIRE(recs->size() == 1);
  CHECK(recs->front().id() == *rec_id);
  CHECK(recs->front().body() == "private fields work");

  // Remove by PK
  CHECK(db.remove(User{4, "", std::nullopt, 0, Status::Active}).value() == 1);
  CHECK(db.from<User>().where(ormcxx::col<&User::id> == 4).count().value() ==
        0);

  // Drop table and associated sequence cleanly
  CHECK(db.drop_table<TagPair>().has_value());
  CHECK(db.drop_table<PrivateRecord>().has_value());
}

TEST_CASE("duckdb all data types roundtrip including full uint64_t and NULL") {
  using duckdb_entities::AllTypes;

  auto db_res = ormcxx::duckdb::open();
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<AllTypes>().has_value());

  AllTypes src{};
  src.flag = true;
  src.ch = 'K';
  src.i16 = -32000;
  src.u32 = 4000000000u;
  src.u64 = (std::numeric_limits<std::uint64_t>::max)();
  src.score = 98.75;
  src.text = "";
  src.fixed_code = {'A', 'B', 'C', 'D', 'E', 'F'};
  src.raw_blob = {std::byte{0x00}, std::byte{0xFF}, std::byte{0x42}};
  src.char_blob = {'x', '\0', 'y'};
  src.biz_date = "2026-12-06";
  src.biz_time = "10:45:30";
  src.paid_at = "2026-12-06 10:45:30";
  src.created_at = "2026-12-06 10:45:31";
  src.amount = "12345.67";
  src.opt_int = std::nullopt;

  auto id = db.insert_id(src);
  REQUIRE(id.has_value());

  auto rows = db.from<AllTypes>().all();
  REQUIRE(rows.has_value());
  REQUIRE(rows->size() == 1);
  const auto& dst = rows->front();
  CHECK(dst.flag == true);
  CHECK(dst.ch == 'K');
  CHECK(dst.i16 == -32000);
  CHECK(dst.u32 == 4000000000u);
  CHECK(dst.u64 == (std::numeric_limits<std::uint64_t>::max)());
  CHECK(dst.score == doctest::Approx(98.75));
  CHECK(dst.text.empty());
  CHECK(dst.fixed_code == std::array<char, 6>{'A', 'B', 'C', 'D', 'E', 'F'});
  CHECK(dst.raw_blob == src.raw_blob);
  CHECK(dst.char_blob == src.char_blob);
  CHECK(dst.biz_date == ormcxx::date{"2026-12-06"});
  CHECK(dst.biz_time == ormcxx::time{"10:45:30"});
  CHECK(dst.paid_at == ormcxx::datetime{"2026-12-06 10:45:30"});
  CHECK(dst.created_at == ormcxx::timestamp{"2026-12-06 10:45:31"});
  CHECK(dst.amount == ormcxx::decimal<12, 2>{"12345.67"});
  CHECK(!dst.opt_int.has_value());

  // Negative signed integer cannot convert to uint64
  auto neg_u64 =
      db.query<std::uint64_t>("SELECT i16 FROM all_types WHERE id = ?", *id);
  CHECK(!neg_u64.has_value());
  CHECK(neg_u64.error().code == ormcxx::errc::type_conversion_failed);

  // UBIGINT > INT64_MAX cannot convert to int64
  auto over_i64 =
      db.query<std::int64_t>("SELECT u64 FROM all_types WHERE id = ?", *id);
  CHECK(!over_i64.has_value());
  CHECK(over_i64.error().code == ormcxx::errc::type_conversion_failed);

  // NULL read into non-optional fails cleanly
  auto null_err =
      db.query<int>("SELECT opt_int FROM all_types WHERE id = ?", *id);
  CHECK(!null_err.has_value());
  CHECK(null_err.error().code == ormcxx::errc::type_conversion_failed);

  // Column count mismatch fails cleanly
  auto col_err = db.query<std::tuple<int, int>>("SELECT id FROM all_types");
  CHECK(!col_err.has_value());
  CHECK(col_err.error().code == ormcxx::errc::column_count_mismatch);
}

TEST_CASE("duckdb fluent DSL, joins, hugeint aggregates, and raw SQL") {
  using ormcxx::col;
  using duckdb_entities::Order;
  using duckdb_entities::Status;
  using duckdb_entities::User;

  auto db_res = ormcxx::duckdb::open();
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<User>().has_value());
  REQUIRE(db.create_table<Order>().has_value());

  // Empty table aggregate scalar returns std::nullopt cleanly
  auto empty_sum =
      db.select(ormcxx::sum(col<&Order::amount>)).from<Order>().scalar();
  REQUIRE(empty_sum.has_value());
  CHECK(!empty_sum->has_value());

  auto empty_cnt = db.select(ormcxx::count()).from<Order>().scalar();
  REQUIRE(empty_cnt.has_value());
  CHECK(*empty_cnt == 0);

  REQUIRE(db.insert(std::vector<User>{
      {0, "alice", "alice@ex.com", 30, Status::Active},
      {0, "bob", std::nullopt, 22, Status::Active},
      {0, "charlie", "c@ex.com", 16, Status::Inactive},
  }).has_value());
  REQUIRE(db.insert(std::vector<Order>{
      {0, 1, 100, "book"},
      {0, 1, 250, "keyboard"},
      {0, 2, 50, "mouse"},
  }).has_value());

  // where + order_by + limit + offset
  auto adults = db.from<User>()
                    .where(col<&User::age> >= 18 &&
                           col<&User::email>.is_not_null())
                    .order_by(col<&User::age>.desc())
                    .limit(10)
                    .offset(0)
                    .all();
  REQUIRE(adults.has_value());
  REQUIRE(adults->size() == 1);
  CHECK(adults->front().name == "alice");

  // Deferred param
  auto by_param = db.from<User>()
                      .where(col<&User::status> == Status::Active &&
                             col<&User::name>.param())
                      .one("bob");
  REQUIRE(by_param.has_value());
  REQUIRE(by_param->has_value());
  CHECK((*by_param)->age == 22);

  // Join + group_by + having + aggregate (DuckDB SUM(BIGINT) -> HUGEINT)
  auto agg = db.select(col<&User::name>, ormcxx::count(),
                       ormcxx::sum(col<&Order::amount>))
                 .from<User>()
                 .inner_join<Order>(col<&User::id> == col<&Order::user_id>)
                 .group_by(col<&User::name>)
                 .having(ormcxx::sum(col<&Order::amount>) >= 100)
                 .all();
  REQUIRE(agg.has_value());
  REQUIRE(agg->size() == 1);
  CHECK(std::get<0>(agg->front()) == "alice");
  CHECK(std::get<1>(agg->front()) == 2);
  CHECK(std::get<2>(agg->front()) == std::optional<std::int64_t>{350});

  // Nested entity structs inside tuple for JOIN query (rewrites ? -> $1)
  auto joined =
      db.query<std::tuple<User, Order>>(
          "SELECT u.id, u.name, u.email, u.age, u.status, "
          "o.id, o.user_id, o.amount, o.item "
          "FROM users u JOIN orders o ON u.id = o.user_id "
          "WHERE o.amount >= ? ORDER BY o.id ASC",
          100);
  REQUIRE(joined.has_value());
  REQUIRE(joined->size() == 2);
  CHECK(std::get<0>(joined->front()).name == "alice");
  CHECK(std::get<1>(joined->front()).item == "book");

  // Raw SQL with `?` placeholders rewritten to `$1` automatically
  auto raw_cnt = db.query_one<std::int64_t>(
      "SELECT COUNT(*) FROM users WHERE age >= ?", 20);
  REQUIRE(raw_cnt.has_value());
  REQUIRE(raw_cnt->has_value());
  CHECK(**raw_cnt == 2);

  // Fluent update & remove
  auto upd_cnt = db.update<User>()
                     .set(col<&User::age>, 35)
                     .where(col<&User::name> == "alice")
                     .execute();
  REQUIRE(upd_cnt.has_value());
  CHECK(*upd_cnt == 1);

  auto rem_cnt =
      db.remove<Order>().where(col<&Order::item> == "mouse").execute();
  REQUIRE(rem_cnt.has_value());
  CHECK(*rem_cnt == 1);

  // Multi-statement unparameterized execute
  CHECK(db.execute("DELETE FROM orders; DELETE FROM users;").has_value());
  CHECK(db.from<User>().count().value() == 0);
}

TEST_CASE("duckdb transactions and optional macro error propagation") {
  using ormcxx::col;
  using duckdb_entities::MacroNote;

  auto db_res = ormcxx::duckdb::open();
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<MacroNote>().has_value());

  // scoped tx rollback on scope exit
  {
    auto tx = db.begin_transaction();
    REQUIRE(tx.has_value());
    REQUIRE(tx->insert(MacroNote{0, "ephemeral", std::nullopt}).has_value());
  }
  CHECK(db.from<MacroNote>().count().value() == 0);

  // transaction() closure with tx& and ORMCXX_TRY_ASSIGN / ORMCXX_TRY
  auto tx_ok = db.transaction(
      [&](ormcxx::tx<ormcxx::duckdb>& tx) -> ormcxx::result<void> {
        ORMCXX_TRY_ASSIGN(auto nid,
                          tx.insert_id(MacroNote{0, "alpha", "work"}));
        ORMCXX_TRY(tx.update<&MacroNote::tag>(MacroNote{nid, "", "done"}));
        return {};
      });
  REQUIRE(tx_ok.has_value());

  // Duplicate unique title aborts via ORMCXX_TRY and rolls back cleanly.
  auto tx_fail = db.transaction([&](auto& tx) -> ormcxx::result<void> {
    ORMCXX_TRY(tx.insert(MacroNote{0, "beta", std::nullopt}));
    ORMCXX_TRY(tx.insert(MacroNote{0, "alpha", std::nullopt}));
    return {};
  });
  REQUIRE(!tx_fail.has_value());

  // Prepare + find/patch/erase on DuckDB
  auto prep_note = db.prepare(
      db.from<MacroNote>().where(col<&MacroNote::title> == ormcxx::arg<std::string_view>));
  REQUIRE(prep_note.has_value());
  auto found_alpha = prep_note->one("alpha");
  REQUIRE(found_alpha.has_value());
  REQUIRE(found_alpha->has_value());
  CHECK((*found_alpha)->tag == std::optional<std::string>{"done"});

  CHECK(db.patch<MacroNote>((*found_alpha)->id,
                            ormcxx::set<&MacroNote::tag>("patched"))
            .value() == 1);
  CHECK(db.find<MacroNote>((*found_alpha)->id).value()->tag ==
        std::optional<std::string>{"patched"});
  CHECK(db.patch<MacroNote>((*found_alpha)->id,
                            ormcxx::set<&MacroNote::tag>("done"))
            .value() == 1);

  auto notes = db.from<MacroNote>().order_by(col<&MacroNote::id>.asc()).all();
  REQUIRE(notes.has_value());
  REQUIRE(notes->size() == 1);
  CHECK(notes->front().title == "alpha");
  CHECK(notes->front().tag == std::optional<std::string>{"done"});
  CHECK(db.erase<MacroNote>(999).value() == 0);
}

TEST_CASE("duckdb file-backed connection_pool multi-threaded stress") {
  using duckdb_entities::PoolEvent;

  const auto tmp_path = std::filesystem::temp_directory_path() /
                        "ormcxx_test_duckdb_pool.duckdb";
  std::filesystem::remove(tmp_path);
  std::filesystem::remove(tmp_path.string() + ".wal");
  std::filesystem::remove(tmp_path.string() + ".tmp");

  {
    ormcxx::connection_pool<ormcxx::duckdb> pool(
        ormcxx::pool_options{
            .min_size = 2,
            .max_size = 4,
            .acquire_timeout = std::chrono::milliseconds(5000),
            .validate_on_acquire = true,
        },
        ormcxx::duckdb::options{.path = tmp_path.string()});
    REQUIRE(pool.init().has_value());
    REQUIRE(pool.idle_count() == 2);

    {
      auto c = pool.acquire();
      REQUIRE(c.has_value());
      REQUIRE((*c)->create_table<PoolEvent>().has_value());
    }

    constexpr int kThreads = 4;
    constexpr int kIters = 10;
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
      workers.emplace_back([&, t]() {
        for (int i = 0; i < kIters; ++i) {
          auto conn = pool.acquire();
          if (!conn) {
            failures.fetch_add(1);
            continue;
          }
          if (!(*conn)->insert(PoolEvent{t, i, "ev"})) {
            failures.fetch_add(1);
            continue;
          }
          if (!(*conn)->from<PoolEvent>().count()) {
            failures.fetch_add(1);
          }
        }
      });
    }
    for (auto& w : workers) {
      w.join();
    }
    CHECK(failures.load() == 0);
    CHECK(pool.size() <= 4);

    auto verifier = pool.acquire();
    REQUIRE(verifier.has_value());
    CHECK((*verifier)->from<PoolEvent>().count().value() == kThreads * kIters);
  }

  // Test pool exhaustion timeout and safe drop after pool destruction
  {
    ormcxx::connection_pool<ormcxx::duckdb>::pooled_connection dangling_guard;
    {
      ormcxx::connection_pool<ormcxx::duckdb> tiny_pool(
          ormcxx::pool_options{
              .min_size = 1,
              .max_size = 1,
              .acquire_timeout = std::chrono::milliseconds(40),
          },
          ormcxx::duckdb::options{.path = tmp_path.string()});
      REQUIRE(tiny_pool.init().has_value());

      auto c1 = tiny_pool.acquire();
      REQUIRE(c1.has_value());
      auto c2 = tiny_pool.acquire();
      CHECK(!c2.has_value());
      CHECK(c2.error().code == ormcxx::errc::pool_exhausted);

      dangling_guard = std::move(*c1);
    }
    CHECK(dangling_guard->is_open());
  }

  std::filesystem::remove(tmp_path);
  std::filesystem::remove(tmp_path.string() + ".wal");
  std::filesystem::remove(tmp_path.string() + ".tmp");
}
