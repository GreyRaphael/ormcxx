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

#include "ormcxx/macros.hpp"
#include "ormcxx/pool.hpp"
#include "ormcxx/sqlite.hpp"

namespace sqlite_entities {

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

class Note {
 public:
  Note() = default;
  Note(std::int64_t id, std::string body) : id_(id), body_(std::move(body)) {}

  [[nodiscard]] std::int64_t id() const noexcept { return id_; }
  [[nodiscard]] const std::string& body() const noexcept { return body_; }

 private:
  friend struct refl::reflect_access;

  static constexpr std::string_view refl_name() noexcept { return "notes"; }
  static constexpr auto refl_fields() noexcept {
    return std::tuple{
        refl::field<&Note::id_>(ormcxx::primary_key, ormcxx::auto_increment),
        refl::field<&Note::body_>(ormcxx::not_null),
    };
  }

  std::int64_t id_{};
  std::string body_{};
};

struct MacroNote {
  std::int64_t id{};
  std::string title;
  std::optional<std::string> tag;
};

class MacroSecret {
 public:
  MacroSecret() = default;
  MacroSecret(std::int64_t id, std::int64_t note_id, std::string payload)
      : id_(id), note_id_(note_id), payload_(std::move(payload)) {}

  [[nodiscard]] std::int64_t id() const noexcept { return id_; }
  [[nodiscard]] std::int64_t note_id() const noexcept { return note_id_; }
  [[nodiscard]] const std::string& payload() const noexcept { return payload_; }

 private:
  std::int64_t id_{};
  std::int64_t note_id_{};
  std::string payload_{};

  ORMCXX_INTRUSIVE_TABLE(MacroSecret, "macro_secrets",
                         ORMCXX_FIELD(id_, primary_key, auto_increment),
                         ORMCXX_FIELD(note_id_, not_null),
                         ORMCXX_FIELD(payload_, not_null, varchar<120>));
};

}  // namespace sqlite_entities

ORMCXX_TABLE(sqlite_entities::MacroNote, "macro_notes",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(title, not_null, unique, varchar<64>),
             ORMCXX_FIELD(tag));

template <>
struct refl::meta_config<sqlite_entities::User> {
  static constexpr std::string_view name = "users";
  static constexpr auto fields = std::tuple{
      refl::field<&sqlite_entities::User::id>(ormcxx::primary_key,
                                              ormcxx::auto_increment),
      refl::field<&sqlite_entities::User::name>(ormcxx::not_null,
                                                ormcxx::unique),
      refl::field<&sqlite_entities::User::email>(),
      refl::field<&sqlite_entities::User::age>(ormcxx::not_null),
      refl::field<&sqlite_entities::User::status>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<sqlite_entities::Order> {
  static constexpr std::string_view name = "orders";
  static constexpr auto fields = std::tuple{
      refl::field<&sqlite_entities::Order::id>(ormcxx::primary_key,
                                               ormcxx::auto_increment),
      refl::field<&sqlite_entities::Order::user_id>(ormcxx::not_null),
      refl::field<&sqlite_entities::Order::amount>(ormcxx::not_null),
      refl::field<&sqlite_entities::Order::item>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<sqlite_entities::AllTypes> {
  static constexpr std::string_view name = "all_types";
  static constexpr auto fields = std::tuple{
      refl::field<&sqlite_entities::AllTypes::id>(ormcxx::primary_key,
                                                  ormcxx::auto_increment),
      refl::field<&sqlite_entities::AllTypes::flag>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::ch>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::i16>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::u32>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::u64>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::score>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::text>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::fixed_code>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::raw_blob>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::char_blob>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::biz_date>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::biz_time>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::paid_at>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::created_at>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::amount>(ormcxx::not_null),
      refl::field<&sqlite_entities::AllTypes::opt_int>(),
  };
};

template <>
struct refl::meta_config<sqlite_entities::CompositeKv> {
  static constexpr std::string_view name = "composite_kv";
  static constexpr auto fields = std::tuple{
      refl::field<&sqlite_entities::CompositeKv::ns>(ormcxx::primary_key),
      refl::field<&sqlite_entities::CompositeKv::k>(ormcxx::primary_key),
      refl::field<&sqlite_entities::CompositeKv::v>(ormcxx::not_null),
  };
};

template <>
struct refl::meta_config<sqlite_entities::TagPair> {
  static constexpr std::string_view name = "tag_pairs";
  static constexpr auto fields = std::tuple{
      refl::field<&sqlite_entities::TagPair::a>(ormcxx::primary_key),
      refl::field<&sqlite_entities::TagPair::b>(ormcxx::primary_key),
  };
};

TEST_CASE("sqlite connection lifecycle and error handling") {
  static_assert(!std::default_initializable<ormcxx::db<ormcxx::sqlite>>);
  static_assert(ormcxx::db_backend<ormcxx::sqlite>);
  static_assert(ormcxx::executor<ormcxx::db<ormcxx::sqlite>>);
  static_assert(ormcxx::executor<ormcxx::tx<ormcxx::sqlite>>);

  auto empty_path = ormcxx::sqlite::open("");
  CHECK(!empty_path.has_value());
  CHECK(empty_path.error().code == ormcxx::errc::invalid_argument);

  auto bad_sync = ormcxx::sqlite::open(
      ormcxx::sqlite::options{.path = ":memory:", .synchronous = "INVALID"});
  CHECK(!bad_sync.has_value());
  CHECK(bad_sync.error().code == ormcxx::errc::invalid_argument);

  auto ok_sync = ormcxx::sqlite::open(
      ormcxx::sqlite::options{.path = ":memory:", .synchronous = "NORMAL"});
  REQUIRE(ok_sync.has_value());
  CHECK(ok_sync->query_one<int>("PRAGMA synchronous").value().value() == 1);

  auto db_res = ormcxx::sqlite::open();
  REQUIRE(db_res.has_value());
  auto db = std::move(*db_res);
  CHECK(db.is_open());
  CHECK(db.ping().has_value());

  // Extended SQLite result code maps unique violation cleanly, and non-DML
  // execute / ON CONFLICT DO NOTHING do not leak stale changes or rowid.
  {
    struct UniqItem {
      std::int64_t id{};
      std::string code;
    };
    REQUIRE(db.execute("CREATE TABLE uniq_items ("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                       "code TEXT NOT NULL UNIQUE)")
                .has_value());
    auto id1 = db.backend().execute_insert_id(
        "INSERT INTO uniq_items(code) VALUES (?)",
        std::array<ormcxx::sql_value, 1>{std::string("k1")});
    REQUIRE(id1.has_value());
    CHECK(*id1 == 1);

    auto select_changes = db.execute("SELECT 1");
    REQUIRE(select_changes.has_value());
    CHECK(*select_changes == 0);

    auto ignored = db.backend().execute_insert_id(
        "INSERT INTO uniq_items(code) VALUES (?) ON CONFLICT(code) DO NOTHING",
        std::array<ormcxx::sql_value, 1>{std::string("k1")});
    REQUIRE(ignored.has_value());
    CHECK(*ignored == 0);

    auto dup = db.execute("INSERT INTO uniq_items(code) VALUES (?)", "k1");
    CHECK(!dup.has_value());
    CHECK(dup.error().is_unique_violation());

    // Multi-statement unparameterized SQL with leading/empty semicolons executes
    // all statements instead of stopping at the first empty statement.
    auto multi_res = db.execute(
        "; INSERT INTO uniq_items(code) VALUES ('m1'); ; "
        "INSERT INTO uniq_items(code) VALUES ('m2'); ; ");
    REQUIRE(multi_res.has_value());
    CHECK(*multi_res == 2);
    CHECK(db.query_one<std::int64_t>("SELECT COUNT(*) FROM uniq_items")
              .value()
              .value() == 3);
  }

  auto bad_sql = db.execute("SELECT * FROM missing_table");
  CHECK(!bad_sql.has_value());
  CHECK(bad_sql.error().code == ormcxx::errc::prepare_failed);

  db.close();
  CHECK(!db.is_open());

  auto ping_closed = db.ping();
  CHECK(!ping_closed.has_value());
  CHECK(ping_closed.error().code == ormcxx::errc::not_connected);

  auto exec_closed = db.execute("SELECT 1");
  CHECK(!exec_closed.has_value());
  CHECK(exec_closed.error().code == ormcxx::errc::not_connected);
}

TEST_CASE("sqlite CRUD, batch, upsert, partial update, remove") {
  using sqlite_entities::CompositeKv;
  using sqlite_entities::Note;
  using sqlite_entities::Status;
  using sqlite_entities::TagPair;
  using sqlite_entities::User;

  auto db_res = ormcxx::sqlite::open(":memory:");
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<User>().has_value());
  REQUIRE(db.create_table<CompositeKv>().has_value());
  REQUIRE(db.create_table<TagPair>().has_value());
  REQUIRE(db.create_table<Note>().has_value());

  // insert_id
  auto id1 = db.insert_id(User{0, "alice", "alice@ex.com", 28, Status::Active});
  REQUIRE(id1.has_value());
  CHECK(*id1 == 1);

  auto id2 = db.insert_id(User{0, "bob", std::nullopt, 19, Status::Inactive});
  REQUIRE(id2.has_value());
  CHECK(*id2 == 2);

  // Batch insert
  std::vector<User> batch{
      {0, "carol", "carol@ex.com", 32, Status::Active},
      {0, "dave", std::nullopt, 41, Status::Banned},
  };
  auto inserted = db.insert(batch);
  REQUIRE(inserted.has_value());
  CHECK(*inserted == 2);

  // Empty batch is a no-op returning 0
  std::vector<User> empty_batch;
  auto empty_res = db.insert(empty_batch);
  REQUIRE(empty_res.has_value());
  CHECK(*empty_res == 0);

  // Full update by PK
  User u2_new{2, "bob_updated", "bob@ex.com", 20, Status::Active};
  auto upd1 = db.update(u2_new);
  REQUIRE(upd1.has_value());
  CHECK(*upd1 == 1);

  auto fetched2 =
      db.from<User>().where(ormcxx::col<&User::id> == 2).one();
  REQUIRE(fetched2.has_value());
  REQUIRE(fetched2->has_value());
  CHECK((*fetched2)->name == "bob_updated");
  CHECK((*fetched2)->email == std::optional<std::string>{"bob@ex.com"});
  CHECK((*fetched2)->age == 20);
  CHECK((*fetched2)->status == Status::Active);

  // Partial update<&User::age> leaves name/email/status untouched
  User partial_u2{2, "SHOULD_NOT_CHANGE", std::nullopt, 21, Status::Banned};
  auto upd_part = db.update<&User::age>(partial_u2);
  REQUIRE(upd_part.has_value());
  CHECK(*upd_part == 1);

  auto fetched2_after =
      db.from<User>().where(ormcxx::col<&User::id> == 2).one();
  REQUIRE(fetched2_after.has_value());
  REQUIRE(fetched2_after->has_value());
  CHECK((*fetched2_after)->name == "bob_updated");
  CHECK((*fetched2_after)->age == 21);
  CHECK((*fetched2_after)->status == Status::Active);

  // Upsert (insert new + update existing)
  CHECK(db.upsert(User{2, "bob_upserted", std::nullopt, 22, Status::Inactive})
            .value() == 1);
  CHECK(db.upsert(User{99, "zoe", "zoe@ex.com", 25, Status::Active}).value() ==
        1);

  auto zoe = db.from<User>().where(ormcxx::col<&User::id> == 99).one();
  REQUIRE(zoe.has_value());
  REQUIRE(zoe->has_value());
  CHECK((*zoe)->name == "zoe");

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

  // Private-member class via refl::reflect_access
  auto note_id = db.insert_id(Note{0, "private fields work"});
  REQUIRE(note_id.has_value());
  auto notes = db.from<Note>().all();
  REQUIRE(notes.has_value());
  REQUIRE(notes->size() == 1);
  CHECK(notes->front().id() == *note_id);
  CHECK(notes->front().body() == "private fields work");

  // Remove by PK
  CHECK(db.remove(User{99, "", std::nullopt, 0, Status::Active}).value() == 1);
  CHECK(db.from<User>().where(ormcxx::col<&User::id> == 99).count().value() ==
        0);

  // Drop table
  CHECK(db.drop_table<TagPair>().has_value());
}

TEST_CASE("sqlite all data types roundtrip and null safety") {
  using sqlite_entities::AllTypes;

  auto db_res = ormcxx::sqlite::open(":memory:");
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<AllTypes>().has_value());

  AllTypes src{};
  src.flag = true;
  src.ch = 'K';
  src.i16 = -32000;
  src.u32 = 4000000000u;
  src.u64 = 9000000000000000000ULL;
  src.score = 98.75;
  src.text = "";  // empty string must NOT become SQL NULL
  src.fixed_code = {'A', 'B', 'C', 'D', 'E', 'F'};  // full 6 chars, no '\0'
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

  // Verify empty string was stored as empty string, not NULL
  auto is_null_check = db.query_one<int>(
      "SELECT text IS NULL FROM all_types WHERE id = ?", *id);
  REQUIRE(is_null_check.has_value());
  CHECK(*is_null_check == std::optional<int>{0});

  auto back = db.from<AllTypes>().where(ormcxx::col<&AllTypes::id> == *id).one();
  REQUIRE(back.has_value());
  REQUIRE(back->has_value());
  const auto& dst = **back;
  CHECK(dst.flag == true);
  CHECK(dst.ch == 'K');
  CHECK(dst.i16 == -32000);
  CHECK(dst.u32 == 4000000000u);
  CHECK(dst.u64 == 9000000000000000000ULL);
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

  // uint64_t > INT64_MAX returns bind_failed cleanly
  AllTypes overflow = src;
  overflow.u64 = (std::numeric_limits<std::uint64_t>::max)();
  auto ov_res = db.insert(overflow);
  CHECK(!ov_res.has_value());
  CHECK(ov_res.error().code == ormcxx::errc::bind_failed);

  // NULL read into non-optional fails with type_conversion_failed
  auto null_err = db.query<int>("SELECT opt_int FROM all_types WHERE id = ?", *id);
  CHECK(!null_err.has_value());
  CHECK(null_err.error().code == ormcxx::errc::type_conversion_failed);

  // Column count mismatch fails cleanly
  auto col_err = db.query<std::tuple<int, int>>("SELECT id FROM all_types");
  CHECK(!col_err.has_value());
  CHECK(col_err.error().code == ormcxx::errc::column_count_mismatch);
}

TEST_CASE("sqlite fluent DSL, joins, aggregates, and raw SQL") {
  using ormcxx::col;
  using sqlite_entities::Order;
  using sqlite_entities::Status;
  using sqlite_entities::User;

  auto db_res = ormcxx::sqlite::open(":memory:");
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

  auto empty_scalar_opt =
      db.select(col<&Order::amount>).from<Order>().scalar_opt();
  REQUIRE(empty_scalar_opt.has_value());
  CHECK(!empty_scalar_opt->has_value());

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

  // where + in + like + order_by + limit + offset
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

  // not_like + parameterized between (with prepare) + offset-without-limit +
  // non-empty scalar_opt
  auto not_alice = db.from<User>()
                       .where(col<&User::name>.not_like("al%"))
                       .order_by<&User::id>()
                       .offset(1)
                       .all();
  REQUIRE(not_alice.has_value());
  REQUIRE(not_alice->size() == 1);
  CHECK(not_alice->front().name == "charlie");

  auto prep_btw = db.prepare(
      db.from<User>()
          .where(col<&User::age>.between(ormcxx::arg<int>, ormcxx::arg<int>))
          .order_by<&User::id>());
  REQUIRE(prep_btw.has_value());
  auto btw_rows = prep_btw->all(20, 35);
  REQUIRE(btw_rows.has_value());
  REQUIRE(btw_rows->size() == 2);
  CHECK(btw_rows->front().name == "alice");

  auto top_amount = db.select(col<&Order::amount>)
                        .from<Order>()
                        .order_by<&Order::amount>(ormcxx::desc)
                        .scalar_opt();
  REQUIRE(top_amount.has_value());
  REQUIRE(top_amount->has_value());
  CHECK(**top_amount == 250);

  // Deferred param
  auto by_param = db.from<User>()
                      .where(col<&User::status> == Status::Active &&
                             col<&User::name>.param())
                      .one("bob");
  REQUIRE(by_param.has_value());
  REQUIRE(by_param->has_value());
  CHECK((*by_param)->id == 2);

  // SQL injection safety check via literal quotes inside parameter
  auto inj = db.from<User>()
                 .where(col<&User::name> == "bob' OR '1'='1")
                 .all();
  REQUIRE(inj.has_value());
  CHECK(inj->empty());

  // Join + group_by + having + aggregates
  auto totals = db.select(col<&User::name>, ormcxx::count(),
                          ormcxx::sum(col<&Order::amount>))
                    .from<User>()
                    .inner_join<Order>(col<&User::id> == col<&Order::user_id>)
                    .group_by(col<&User::name>)
                    .having(ormcxx::sum(col<&Order::amount>) > 100)
                    .order_by(col<&User::name>.asc())
                    .all();
  REQUIRE(totals.has_value());
  REQUIRE(totals->size() == 1);
  CHECK(std::get<0>(totals->front()) == "alice");
  CHECK(std::get<1>(totals->front()) == 2);
  CHECK(std::get<2>(totals->front()) == std::optional<std::int64_t>{350});

  // Aggregate ORDER BY (descending sum)
  auto ordered_aggs =
      db.select(col<&User::name>, ormcxx::sum(col<&Order::amount>),
                ormcxx::count())
          .from<User>()
          .inner_join<Order>(col<&User::id> == col<&Order::user_id>)
          .group_by<&User::name>()
          .order_by(ormcxx::sum(col<&Order::amount>).desc())
          .all();
  REQUIRE(ordered_aggs.has_value());
  REQUIRE(ordered_aggs->size() == 2);
  CHECK(std::get<0>((*ordered_aggs)[0]) == "alice");
  CHECK(std::get<1>((*ordered_aggs)[0]) == std::optional<std::int64_t>{350});
  CHECK(std::get<0>((*ordered_aggs)[1]) == "bob");
  CHECK(std::get<1>((*ordered_aggs)[1]) == std::optional<std::int64_t>{50});

  // LEFT JOIN + ormcxx::nullable(col<...>) handles unmatched NULL rows
  auto left_rows =
      db.select(col<&User::name>, ormcxx::nullable(col<&Order::amount>))
          .from<User>()
          .left_join<Order>(col<&User::id> == col<&Order::user_id>)
          .order_by<&User::id>()
          .all();
  REQUIRE(left_rows.has_value());
  REQUIRE(left_rows->size() == 4);
  CHECK(std::get<0>((*left_rows)[0]) == "alice");
  CHECK(std::get<1>((*left_rows)[0]).has_value());
  CHECK(std::get<0>((*left_rows)[3]) == "charlie");
  CHECK(!std::get<1>((*left_rows)[3]).has_value());

  // SELECT DISTINCT and .distinct().count()
  auto dist_uids = db.select(col<&Order::user_id>)
                       .from<Order>()
                       .distinct()
                       .order_by<&Order::user_id>()
                       .all();
  REQUIRE(dist_uids.has_value());
  REQUIRE(dist_uids->size() == 2);
  CHECK(std::get<0>((*dist_uids)[0]) == 1);
  CHECK(std::get<0>((*dist_uids)[1]) == 2);

  auto dist_cnt = db.select(col<&Order::user_id>)
                      .from<Order>()
                      .distinct()
                      .count();
  REQUIRE(dist_cnt.has_value());
  CHECK(*dist_cnt == 2);

  // Nested entity structs inside tuple for JOIN query
  auto joined_entities =
      db.query<std::tuple<User, Order>>(
          "SELECT u.id, u.name, u.email, u.age, u.status, "
          "o.id, o.user_id, o.amount, o.item "
          "FROM users u JOIN orders o ON u.id = o.user_id "
          "WHERE o.amount >= ? ORDER BY o.id ASC",
          100);
  REQUIRE(joined_entities.has_value());
  REQUIRE(joined_entities->size() == 2);
  CHECK(std::get<0>(joined_entities->front()).name == "alice");
  CHECK(std::get<1>(joined_entities->front()).item == "book");

  // Fluent update & remove
  auto upd_n = db.update<User>()
                   .set(col<&User::age>, 23)
                   .set_null(col<&User::email>)
                   .where(col<&User::name> == "bob")
                   .execute();
  REQUIRE(upd_n.has_value());
  CHECK(*upd_n == 1);

  auto rem_n = db.remove<User>().where(col<&User::age> < 18).execute();
  REQUIRE(rem_n.has_value());
  CHECK(*rem_n == 1);
  CHECK(db.from<User>().count().value() == 2);

  // Multi-statement raw execute
  CHECK(db.execute("DELETE FROM orders; DELETE FROM users;").has_value());
  CHECK(db.from<User>().count().value() == 0);
}

TEST_CASE("sqlite transactions and scoped RAII rollback") {
  using sqlite_entities::Status;
  using sqlite_entities::User;

  auto db_res = ormcxx::sqlite::open(":memory:");
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<User>().has_value());

  // 1. Scoped transaction auto-rolls back when not committed
  {
    auto tx = db.begin_transaction();
    REQUIRE(tx.has_value());
    REQUIRE(tx->insert(User{0, "temp", std::nullopt, 20, Status::Active})
                .has_value());
    CHECK(tx->from<User>().count().value() == 1);
  }
  CHECK(db.from<User>().count().value() == 0);

  // 2. Closure transaction commits on success and allows batch insert inside
  auto tx_ok = db.transaction([&](auto& tx) -> ormcxx::result<std::uint64_t> {
    return tx.insert(std::vector<User>{
        {0, "u1", std::nullopt, 20, Status::Active},
        {0, "u2", std::nullopt, 21, Status::Active},
    });
  });
  REQUIRE(tx_ok.has_value());
  CHECK(*tx_ok == 2);
  CHECK(db.from<User>().count().value() == 2);

  // 3. Closure transaction rolls back on error
  auto tx_err = db.transaction([&](auto& tx) -> ormcxx::result<void> {
    REQUIRE(tx.insert(User{0, "u3", std::nullopt, 22, Status::Active})
                .has_value());
    return ormcxx::make_error(ormcxx::errc::execute_failed, "abort");
  });
  CHECK(!tx_err.has_value());
  CHECK(db.from<User>().count().value() == 2);
}

TEST_CASE("connection_pool concurrency and lifetime safety") {
  using sqlite_entities::Status;
  using sqlite_entities::User;

  const auto tmp_path =
      std::filesystem::temp_directory_path() / "ormcxx_pool_test.db";
  std::filesystem::remove(tmp_path);

  {
    auto setup_res = ormcxx::sqlite::open(
        ormcxx::sqlite::options{.path = tmp_path.string(), .wal_mode = true});
    REQUIRE(setup_res.has_value());
    REQUIRE((*setup_res).create_table<User>().has_value());
  }

  {
    ormcxx::pool_options popts{
        .min_size = 2,
        .max_size = 4,
        .acquire_timeout = std::chrono::milliseconds(3000),
        .max_idle_time = std::chrono::seconds(60),
        .validate_on_acquire = true,
    };
    ormcxx::sqlite::options copts{
        .path = tmp_path.string(),
        .busy_timeout_ms = 5000,
    };
    ormcxx::connection_pool<ormcxx::sqlite> pool(popts, copts);
    REQUIRE(pool.init().has_value());
    CHECK(pool.size() == 2);
    CHECK(pool.idle_count() == 2);

    constexpr int kThreads = 8;
    constexpr int kIters = 10;
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
      workers.emplace_back([&, t]() {
        for (int i = 0; i < kIters; ++i) {
          auto conn = pool.acquire();
          if (!conn) {
            failures.fetch_add(1, std::memory_order_relaxed);
            continue;
          }
          const std::string uname =
              "t" + std::to_string(t) + "_" + std::to_string(i);
          auto ir = (*conn)->insert(
              User{0, uname, std::nullopt, 20 + i, Status::Active});
          if (!ir) {
            failures.fetch_add(1, std::memory_order_relaxed);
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
    CHECK((*verifier)->from<User>().count().value() == kThreads * kIters);
  }

  // Test pool exhaustion timeout and safe drop when pool outlived by lease
  {
    ormcxx::connection_pool<ormcxx::sqlite>::pooled_connection dangling_guard;
    {
      ormcxx::connection_pool<ormcxx::sqlite> tiny_pool(
          ormcxx::pool_options{
              .min_size = 1,
              .max_size = 1,
              .acquire_timeout = std::chrono::milliseconds(40),
          },
          ormcxx::sqlite::options{.path = tmp_path.string()});
      REQUIRE(tiny_pool.init().has_value());

      auto c1 = tiny_pool.acquire();
      REQUIRE(c1.has_value());
      auto c2 = tiny_pool.acquire();
      CHECK(!c2.has_value());
      CHECK(c2.error().code == ormcxx::errc::pool_exhausted);
      CHECK(tiny_pool.stats().acquire_timeouts == 1);

      dangling_guard = std::move(*c1);
    }
    // tiny_pool already destroyed; dangling_guard destructs safely afterward
    CHECK(dangling_guard->is_open());
  }

  // Test dirty transaction rollback/discard, LIFO eviction, and pool_stats
  {
    ormcxx::connection_pool<ormcxx::sqlite> dirty_pool(
        ormcxx::pool_options{
            .min_size = 1,
            .max_size = 2,
            .acquire_timeout = std::chrono::milliseconds(500),
            .max_idle_time = std::chrono::seconds(1),
            .validate_on_acquire = true,
        },
        ormcxx::sqlite::options{.path = tmp_path.string(),
                                .busy_timeout_ms = 5000,
                                .synchronous = "NORMAL"});
    REQUIRE(dirty_pool.init().has_value());
    const auto before_cnt =
        (*dirty_pool.acquire())->from<User>().count().value();

    // Case 1: raw BEGIN left uncommitted on return -> rolled back automatically
    {
      auto c = dirty_pool.acquire();
      REQUIRE(c.has_value());
      REQUIRE((*c)->execute("BEGIN").has_value());
      CHECK((*c)->in_transaction());
      REQUIRE((*c)
                  ->insert(User{0, "dirty_raw", std::nullopt, 99, Status::Active})
                  .has_value());
    }
    {
      auto c = dirty_pool.acquire();
      REQUIRE(c.has_value());
      CHECK(!(*c)->in_transaction());
      CHECK((*c)->from<User>().count().value() == before_cnt);
      CHECK(dirty_pool.stats().dirty_discards == 0);
    }

    // Case 2: active tx object still alive when pooled_connection is returned ->
    // connection discarded safely without poisoning the pool
    {
      std::optional<ormcxx::tx<ormcxx::sqlite>> leaked_tx;
      {
        auto c = dirty_pool.acquire();
        REQUIRE(c.has_value());
        auto tr = (*c)->begin_transaction();
        REQUIRE(tr.has_value());
        leaked_tx.emplace(std::move(*tr));
      }
      CHECK(dirty_pool.stats().dirty_discards == 1);
      CHECK(dirty_pool.idle_count() == 0);
      auto commit_after_discard = leaked_tx->commit();
      CHECK(!commit_after_discard.has_value());
      CHECK(commit_after_discard.error().code == ormcxx::errc::not_connected);
    }

    // Case 3: max_idle_time eviction purges expired idle connections
    {
      auto c = dirty_pool.acquire();
      REQUIRE(c.has_value());
    }
    CHECK(dirty_pool.idle_count() == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1150));
    {
      auto c = dirty_pool.acquire();
      REQUIRE(c.has_value());
      CHECK((*c)->is_open());
    }
    CHECK(dirty_pool.stats().total_connections == 1);
  }

  // Case 4: prepared statement epoch invalidation, observer reset + pool observer,
  // max_lifetime eviction, and concurrent init() bound by max_size
  {
    std::atomic<int> pool_obs_calls{0};
    ormcxx::connection_pool<ormcxx::sqlite> hardened_pool(
        ormcxx::pool_options{
            .min_size = 1,
            .max_size = 2,
            .acquire_timeout = std::chrono::milliseconds(1000),
            .max_idle_time = std::chrono::seconds(60),
            .validate_on_acquire = true,
            .max_lifetime = std::chrono::seconds(1),
            .observer =
                [&](const ormcxx::query_event&) {
                  pool_obs_calls.fetch_add(1, std::memory_order_relaxed);
                },
        },
        ormcxx::sqlite::options{.path = tmp_path.string(),
                                .busy_timeout_ms = 5000});
    REQUIRE(hardened_pool.init().has_value());

    std::optional<ormcxx::prepared_query<
        ormcxx::sqlite, User, std::tuple<std::string>>>
        leaked_pq;
    int borrower_a_obs_calls = 0;
    {
      auto c = hardened_pool.acquire();
      REQUIRE(c.has_value());
      (*c)->set_query_observer(
          [&](const ormcxx::query_event&) { ++borrower_a_obs_calls; });
      auto pq_res = (*c)->prepare(
          (*c)->from<User>().where(ormcxx::col<&User::name> ==
                                   ormcxx::arg<std::string>));
      REQUIRE(pq_res.has_value());
      leaked_pq.emplace(std::move(*pq_res));
      CHECK((*c)->from<User>().count().value() >= 0);
    }
    CHECK(borrower_a_obs_calls == 1);

    // Borrower B acquires the same connection: A's prepared statement must be
    // invalidated (epoch bump) and A's local observer must be cleared!
    {
      auto c2 = hardened_pool.acquire();
      REQUIRE(c2.has_value());
      auto stale_res = leaked_pq->all("nobody");
      CHECK(!stale_res.has_value());
      CHECK(stale_res.error().code == ormcxx::errc::not_connected);

      CHECK((*c2)->from<User>().count().value() >= 0);
      CHECK(borrower_a_obs_calls == 1);
      CHECK(pool_obs_calls.load() == 1);
    }

    // max_lifetime eviction on return/re-acquire after >1s even for hot reuse
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    {
      auto c3 = hardened_pool.acquire();
      REQUIRE(c3.has_value());
      CHECK((*c3)->is_open());
    }
    CHECK(hardened_pool.stats().lifetime_evictions >= 1);

    // Concurrent init() + acquire() never exceeds max_size
    ormcxx::connection_pool<ormcxx::sqlite> race_pool(
        ormcxx::pool_options{.min_size = 2, .max_size = 2},
        ormcxx::sqlite::options{.path = tmp_path.string(),
                                .busy_timeout_ms = 5000});
    std::vector<std::thread> init_threads;
    for (int i = 0; i < 4; ++i) {
      init_threads.emplace_back([&]() {
        (void)race_pool.init();
        auto h = race_pool.acquire();
        if (h) {
          (void)(*h)->ping();
        }
      });
    }
    for (auto& t : init_threads) {
      t.join();
    }
    CHECK(race_pool.size() <= 2);
  }

  std::filesystem::remove(tmp_path);
  std::filesystem::remove(tmp_path.string() + "-wal");
  std::filesystem::remove(tmp_path.string() + "-shm");
}

TEST_CASE("sqlite end-to-end with optional macros") {
  using ormcxx::col;
  using sqlite_entities::MacroNote;
  using sqlite_entities::MacroSecret;

  auto db_res = ormcxx::sqlite::open(":memory:");
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<MacroNote>().has_value());
  REQUIRE(db.create_table<MacroSecret>().has_value());

  auto tx_ok = db.transaction([&](auto& tx) -> ormcxx::result<void> {
    ORMCXX_TRY_ASSIGN(auto note_id,
                      tx.insert_id(MacroNote{0, "alpha", "work"}));
    ORMCXX_TRY(tx.insert(MacroSecret{0, note_id, "secret-payload"}));
    return {};
  });
  REQUIRE(tx_ok.has_value());

  // Duplicate unique title triggers ORMCXX_TRY early return and rolls back.
  auto tx_fail = db.transaction([&](auto& tx) -> ormcxx::result<void> {
    ORMCXX_TRY(tx.insert(MacroNote{0, "beta", std::nullopt}));
    ORMCXX_TRY(tx.insert(MacroNote{0, "alpha", std::nullopt}));
    return {};
  });
  REQUIRE(!tx_fail.has_value());
  CHECK(tx_fail.error().code == ormcxx::errc::execute_failed);

  auto notes = db.from<MacroNote>().order_by<&MacroNote::id>().all();
  REQUIRE(notes.has_value());
  REQUIRE(notes->size() == 1);
  CHECK(notes->front().title == "alpha");
  CHECK(notes->front().tag == std::optional<std::string>{"work"});

  auto secrets = db.from<MacroSecret>().all();
  REQUIRE(secrets.has_value());
  REQUIRE(secrets->size() == 1);
  CHECK(secrets->front().note_id() == notes->front().id);
  CHECK(secrets->front().payload() == "secret-payload");
}

TEST_CASE("sqlite PK trio (find/erase/patch), streaming each, and chrono") {
  using namespace std::chrono;
  using ormcxx::col;
  using ormcxx::set;
  using sqlite_entities::CompositeKv;
  using sqlite_entities::Status;
  using sqlite_entities::User;

  struct ChronoEvent {
    std::int64_t id{};
    year_month_day day{};
    sys_days sday{};
    sys_seconds sec{};
    std::optional<sys_time<microseconds>> us{};
  };

  auto db_res = ormcxx::sqlite::open(":memory:");
  REQUIRE(db_res.has_value());
  auto& db = *db_res;
  REQUIRE(db.create_table<User>().has_value());
  REQUIRE(db.create_table<CompositeKv>().has_value());
  REQUIRE(db.create_table<ChronoEvent>().has_value());

  REQUIRE(db.insert(std::vector<User>{
      {1, "alice", "alice@ex.com", 30, Status::Active},
      {2, "bob", std::nullopt, 22, Status::Active},
      {3, "carol", "c@ex.com", 28, Status::Inactive},
  }).has_value());

  // find<T>(pk)
  auto found = db.find<User>(1);
  REQUIRE(found.has_value());
  REQUIRE(found->has_value());
  CHECK((*found)->name == "alice");

  auto missing = db.find<User>(999);
  REQUIRE(missing.has_value());
  CHECK(!missing->has_value());

  // patch<T>(pk, set<...>(...)...)
  auto patched =
      db.patch<User>(1, set<&User::age>(31), set<&User::email>(std::nullopt));
  REQUIRE(patched.has_value());
  CHECK(*patched == 1);
  auto after_patch = db.find<User>(1);
  REQUIRE(after_patch.has_value());
  REQUIRE(after_patch->has_value());
  CHECK((*after_patch)->age == 31);
  CHECK(!(*after_patch)->email.has_value());

  // Composite PK find / patch / erase
  REQUIRE(db.insert(CompositeKv{7, "mode", "debug"}).has_value());
  auto ckv = db.find<CompositeKv>(7, "mode");
  REQUIRE(ckv.has_value());
  REQUIRE(ckv->has_value());
  CHECK((*ckv)->v == "debug");

  auto ckv_patch = db.patch<CompositeKv>(
      std::tuple{7, "mode"}, set<&CompositeKv::v>("release"));
  REQUIRE(ckv_patch.has_value());
  CHECK(*ckv_patch == 1);
  CHECK(db.find<CompositeKv>(7, "mode").value()->v == "release");

  auto ckv_erase = db.erase<CompositeKv>(7, "mode");
  REQUIRE(ckv_erase.has_value());
  CHECK(*ckv_erase == 1);
  CHECK(!db.find<CompositeKv>(7, "mode").value().has_value());

  // Single PK erase
  CHECK(db.erase<User>(3).value() == 1);
  CHECK(!db.find<User>(3).value().has_value());

  // Streaming each(): full consume, bool early stop, result<void> abort
  int visited = 0;
  REQUIRE(db.from<User>()
              .order_by<&User::id>(ormcxx::desc)
              .each([&](User&& u) {
                if (visited == 0) {
                  CHECK(u.id == 2);
                }
                ++visited;
              })
              .has_value());
  CHECK(visited == 2);

  int partial = 0;
  REQUIRE(db.from<User>()
              .order_by<&User::id>()
              .each([&](const User&) {
                ++partial;
                return false;  // stop cleanly after first row
              })
              .has_value());
  CHECK(partial == 1);

  auto abort_res = db.from<User>().each(
      [](const User&) -> ormcxx::result<void> {
        return ormcxx::make_error(ormcxx::errc::invalid_argument, "stop now");
      });
  CHECK(!abort_res.has_value());
  CHECK(abort_res.error().code == ormcxx::errc::invalid_argument);

  int raw_seen = 0;
  REQUIRE(db.query_each<std::string>(
                "SELECT name FROM users WHERE age >= ? ORDER BY id",
                [&](std::string&& n) {
                  ++raw_seen;
                  CHECK(n == "alice");
                  return ormcxx::result<bool>{false};
                },
                20)
              .has_value());
  CHECK(raw_seen == 1);

  // Native <chrono> roundtrip
  const year_month_day d = 2026y / December / 7d;
  const sys_days sd = d;
  const sys_seconds sec = sd + 8h + 30min + 15s;
  const sys_time<microseconds> us = sec + 420000us;
  REQUIRE(db.insert(ChronoEvent{1, d, sd, sec, us}).has_value());

  auto evs =
      db.from<ChronoEvent>().where(col<&ChronoEvent::day> == d).all();
  REQUIRE(evs.has_value());
  REQUIRE(evs->size() == 1);
  CHECK(evs->front().day == d);
  CHECK(evs->front().sday == sd);
  CHECK(evs->front().sec == sec);
  CHECK(evs->front().us == us);

  // Invalid date text decode returns type_conversion_failed
  REQUIRE(db.execute("INSERT INTO ChronoEvent VALUES (2, 'not-a-date', "
                     "'2026-12-07', '2026-12-07 00:00:00', NULL)")
              .has_value());
  auto bad_evs =
      db.from<ChronoEvent>().where(col<&ChronoEvent::id> == 2).all();
  CHECK(!bad_evs.has_value());
  CHECK(bad_evs.error().code == ormcxx::errc::type_conversion_failed);
}

namespace sqlite_probes {

template <typename PQ, typename... Args>
concept can_pq_all = requires(PQ& pq, Args&&... args) {
  pq.all(std::forward<Args>(args)...);
};

template <typename PQ, typename... Args>
concept can_pc_exec = requires(PQ& pc, Args&&... args) {
  pc.execute(std::forward<Args>(args)...);
};

inline ormcxx::result<std::int64_t> insert_user_via_executor(
    ormcxx::executor auto& ex, std::string name, int age) {
  return ex.insert_id(sqlite_entities::User{
      0, std::move(name), std::nullopt, age, sqlite_entities::Status::Active});
}

}  // namespace sqlite_probes

TEST_CASE("sqlite tx handles, executor concept, prepare, and lifetime safety") {
  using ormcxx::arg;
  using ormcxx::col;
  using sqlite_entities::Status;
  using sqlite_entities::User;

  const auto wal_db =
      std::filesystem::temp_directory_path() / "ormcxx_wal_options_test.db";
  std::filesystem::remove(wal_db);
  std::filesystem::remove(wal_db.string() + "-wal");
  std::filesystem::remove(wal_db.string() + "-shm");

  {
    auto wal_res = ormcxx::sqlite::open(ormcxx::sqlite::options{
        .path = wal_db.string(),
        .read_only = false,
        .create_if_missing = true,
        .busy_timeout_ms = 2000,
        .foreign_keys = true,
        .wal_mode = true,
    });
    REQUIRE(wal_res.has_value());
    auto journal_mode = wal_res->query_one<std::string>("PRAGMA journal_mode");
    REQUIRE(journal_mode.has_value());
    REQUIRE(journal_mode->has_value());
    CHECK(**journal_mode == "wal");
  }
  std::filesystem::remove(wal_db);
  std::filesystem::remove(wal_db.string() + "-wal");
  std::filesystem::remove(wal_db.string() + "-shm");

  auto db_res = ormcxx::sqlite::open();
  REQUIRE(db_res.has_value());
  auto db = std::move(*db_res);
  REQUIRE(db.create_table<User>().has_value());

  // Same generic executor helper works directly on db and inside tx&
  REQUIRE(sqlite_probes::insert_user_via_executor(db, "db_user", 40).has_value());
  auto tx_res = db.transaction([&](ormcxx::tx<ormcxx::sqlite>& tx) -> ormcxx::result<void> {
    ORMCXX_TRY_ASSIGN(auto uid,
                      sqlite_probes::insert_user_via_executor(tx, "tx_user", 25));
    CHECK(uid > 0);
    return {};
  });
  REQUIRE(tx_res.has_value());
  CHECK(db.from<User>().count().value() == 2);

  // Manual rollback and use-after-rollback rejection on explicit tx
  {
    auto tx = db.begin_transaction();
    REQUIRE(tx.has_value());
    REQUIRE(sqlite_probes::insert_user_via_executor(*tx, "will_rollback", 19)
                .has_value());
    REQUIRE(tx->rollback().has_value());
    CHECK(!tx->is_active());
    auto after_rb = tx->execute("SELECT 1");
    CHECK(!after_rb.has_value());
    CHECK(after_rb.error().code == ormcxx::errc::not_connected);
  }
  CHECK(db.from<User>().count().value() == 2);

  // Prepared query reuse (all, one, each with early stop) + compile-time arg checks
  auto pq = db.prepare(
      db.from<User>()
          .where(col<&User::status> == Status::Active &&
                 col<&User::age> >= arg<int>)
          .order_by<&User::id>());
  REQUIRE(pq.has_value());
  static_assert(sqlite_probes::can_pq_all<decltype(*pq), int>);
  static_assert(!sqlite_probes::can_pq_all<decltype(*pq)>);
  static_assert(!sqlite_probes::can_pq_all<decltype(*pq), const char*>);
  static_assert(!sqlite_probes::can_pq_all<decltype(*pq), int, int>);

  auto over_30 = pq->all(30);
  REQUIRE(over_30.has_value());
  REQUIRE(over_30->size() == 1);
  CHECK(over_30->front().name == "db_user");

  auto all_adults = pq->all(20);
  REQUIRE(all_adults.has_value());
  CHECK(all_adults->size() == 2);

  auto one_adult = pq->one(20);
  REQUIRE(one_adult.has_value());
  REQUIRE(one_adult->has_value());
  CHECK((*one_adult)->name == "db_user");

  int stop_early = 0;
  REQUIRE(pq->each(
                [&](const User&) {
                  ++stop_early;
                  return false;
                },
                20)
              .has_value());
  CHECK(stop_early == 1);

  // Prepared update & remove commands
  auto pu = db.prepare(db.update<User>()
                           .set(col<&User::age>, arg<int>)
                           .where(col<&User::name> == arg<std::string_view>));
  REQUIRE(pu.has_value());
  static_assert(
      sqlite_probes::can_pc_exec<decltype(*pu), int, std::string_view>);
  static_assert(!sqlite_probes::can_pc_exec<decltype(*pu), std::string_view, int>);
  CHECK(pu->execute(31, "tx_user").value() == 1);
  CHECK(db.from<User>().where(col<&User::name> == "tx_user").one().value()->age ==
        31);

  auto pr = db.prepare(ormcxx::remove<User>().where(col<&User::age> > arg<int>));
  REQUIRE(pr.has_value());
  CHECK(pr->execute(35).value() == 1);
  CHECK(db.from<User>().count().value() == 1);

  // Moving db keeps prepared statements working, and closing/destroying db
  // invalidates them safely with errc::not_connected and zero ASan leaks/UAF.
  auto moved_db = std::move(db);
  auto still_ok = pq->all(20);
  REQUIRE(still_ok.has_value());
  CHECK(still_ok->size() == 1);

  moved_db.close();
  auto after_close = pq->all(20);
  CHECK(!after_close.has_value());
  CHECK(after_close.error().code == ormcxx::errc::not_connected);
  auto upd_after_close = pu->execute(99, "tx_user");
  CHECK(!upd_after_close.has_value());
  CHECK(upd_after_close.error().code == ormcxx::errc::not_connected);

  // Statement outliving destroyed db instance must also destruct cleanly
  std::optional<std::remove_reference_t<decltype(*pq)>> orphan_pq;
  {
    auto temp_db = ormcxx::sqlite::open();
    REQUIRE(temp_db.has_value());
    REQUIRE(temp_db->create_table<User>().has_value());
    auto stmt_res =
        temp_db->prepare(ormcxx::from<User>().where(col<&User::age> >= arg<int>));
    REQUIRE(stmt_res.has_value());
    orphan_pq.emplace(std::move(*stmt_res));
  }
  auto orphan_res = orphan_pq->all(0);
  CHECK(!orphan_res.has_value());
  CHECK(orphan_res.error().code == ormcxx::errc::not_connected);

  // Moving db while a tx handle is alive keeps tx usable; destroying db
  // invalidates orphan tx safely without UAF.
  {
    auto db_tx_res = ormcxx::sqlite::open();
    REQUIRE(db_tx_res.has_value());
    REQUIRE(db_tx_res->create_table<User>().has_value());

    auto t1 = db_tx_res->begin_transaction();
    REQUIRE(t1.has_value());
    CHECK(db_tx_res->in_transaction());

    // Re-entrant begin_transaction on the same open session is rejected
    auto t2 = db_tx_res->begin_transaction();
    CHECK(!t2.has_value());
    CHECK(t2.error().code == ormcxx::errc::transaction_failed);

    auto moved_owner = std::move(*db_tx_res);
    CHECK(moved_owner.in_transaction());
    REQUIRE(t1->insert(User{0, "moved_tx", std::nullopt, 26, Status::Active})
                .has_value());
    REQUIRE(t1->commit().has_value());
    CHECK(!moved_owner.in_transaction());
    CHECK(moved_owner.from<User>().count().value() == 1);

    // Custom non-ormcxx::error expected return in transaction(): commit on ok,
    // rollback on unexpected error
    auto custom_tx = moved_owner.transaction(
        [](auto&) -> ormcxx::expected<int, std::string> { return 99; });
    REQUIRE(custom_tx.has_value());
    REQUIRE(custom_tx->has_value());
    CHECK(**custom_tx == 99);

    auto custom_fail = moved_owner.transaction(
        [&](auto& t) -> ormcxx::expected<int, std::string> {
          auto ir = t.insert(
              User{0, "should_rollback_custom", std::nullopt, 22, Status::Active});
          if (!ir) {
            return ormcxx::unexpected<std::string>("insert_err");
          }
          return ormcxx::unexpected<std::string>("biz_abort");
        });
    REQUIRE(custom_fail.has_value());
    CHECK(!custom_fail->has_value());
    CHECK(custom_fail->error() == "biz_abort");
    CHECK(moved_owner.from<User>()
              .where(col<&User::name> == "should_rollback_custom")
              .count()
              .value() == 0);
  }

  // Orphan tx outliving destroyed db must not UAF on execute/commit/dtor
  std::optional<ormcxx::tx<ormcxx::sqlite>> orphan_tx;
  {
    auto temp_db = ormcxx::sqlite::open();
    REQUIRE(temp_db.has_value());
    auto tx_r = temp_db->begin_transaction();
    REQUIRE(tx_r.has_value());
    orphan_tx.emplace(std::move(*tx_r));
  }
  CHECK(!orphan_tx->is_active());
  auto orphan_tx_exec = orphan_tx->execute("SELECT 1");
  CHECK(!orphan_tx_exec.has_value());
  CHECK(orphan_tx_exec.error().code == ormcxx::errc::not_connected);
  auto orphan_tx_commit = orphan_tx->commit();
  CHECK(!orphan_tx_commit.has_value());
  CHECK(orphan_tx_commit.error().code == ormcxx::errc::not_connected);

  // Over-long string decoded into std::array<char, N> returns buffer_limit_exceeded
  {
    struct FixedTag {
      std::int64_t id{};
      std::array<char, 4> code{};
    };
    auto fdb = ormcxx::sqlite::open();
    REQUIRE(fdb.has_value());
    REQUIRE(fdb->create_table<FixedTag>().has_value());
    REQUIRE(fdb->execute("INSERT INTO FixedTag VALUES (1, 'TOOLONG')")
                .has_value());
    auto res = fdb->query<FixedTag>("SELECT id, code FROM FixedTag");
    CHECK(!res.has_value());
    CHECK(res.error().code == ormcxx::errc::buffer_limit_exceeded);
  }

  // SQL observability hook receives events for db & tx and stops after clear
  {
    auto odb_res = ormcxx::sqlite::open();
    REQUIRE(odb_res.has_value());
    auto& odb = *odb_res;
    REQUIRE(odb.create_table<User>().has_value());

    struct RecordedEvent {
      std::string sql;
      std::size_t param_count{0};
      ormcxx::errc err{ormcxx::errc::ok};
    };
    std::vector<RecordedEvent> events;
    odb.set_query_observer([&](const ormcxx::query_event& ev) {
      events.push_back(
          RecordedEvent{std::string(ev.sql), ev.param_count, ev.error_code});
    });

    REQUIRE(odb.insert(User{0, "obs_u", std::nullopt, 20, Status::Active})
                .has_value());
    REQUIRE(odb.from<User>().where(col<&User::name> == "obs_u").one().has_value());
    auto bad_q = odb.execute("SELECT * FROM missing_obs_tbl");
    CHECK(!bad_q.has_value());
    REQUIRE(events.size() == 3);
    CHECK(events[0].err == ormcxx::errc::ok);
    CHECK(events[0].param_count == 4);
    CHECK(events[1].err == ormcxx::errc::ok);
    CHECK(events[1].param_count == 1);
    CHECK(events[2].err == ormcxx::errc::prepare_failed);

    // Events emitted inside tx<Backend> are also observed
    REQUIRE(odb.transaction([&](auto& t) -> ormcxx::result<void> {
                 return t.execute("DELETE FROM users WHERE name = ?", "obs_u")
                     .transform([](std::uint64_t) {});
               })
                .has_value());
    CHECK(events.size() == 4);

    odb.clear_query_observer();
    REQUIRE(odb.from<User>().count().has_value());
    CHECK(events.size() == 4);

    // prepared_query & prepared_command also emit query_observer events
    std::vector<RecordedEvent> prep_events;
    odb.set_query_observer([&](const ormcxx::query_event& ev) {
      prep_events.push_back(
          RecordedEvent{std::string(ev.sql), ev.param_count, ev.error_code});
    });
    auto pq_obs = odb.prepare(
        odb.from<User>().where(col<&User::age> >= arg<int>).order_by<&User::id>());
    REQUIRE(pq_obs.has_value());
    auto pc_obs = odb.prepare(
        odb.update<User>()
            .set(col<&User::age>, arg<int>)
            .where(col<&User::name> == arg<std::string_view>));
    REQUIRE(pc_obs.has_value());
    REQUIRE(pq_obs->all(1).has_value());
    REQUIRE(pq_obs->one(1).has_value());
    REQUIRE(pq_obs->each([](const User&) { return false; }, 1).has_value());
    REQUIRE(pc_obs->execute(25, "nobody").has_value());
    REQUIRE(prep_events.size() == 4);
    CHECK(prep_events[0].param_count == 1);
    CHECK(prep_events[3].param_count == 2);
    CHECK(prep_events[3].err == ormcxx::errc::ok);
  }

  // Query builders survive db move, safely fail after db destroy / tx end / pool return
  {
    auto qdb = ormcxx::sqlite::open();
    REQUIRE(qdb.has_value());
    REQUIRE(qdb->create_table<User>().has_value());
    REQUIRE(qdb->insert(User{0, "q_alive", std::nullopt, 30, Status::Active})
                .has_value());

    auto pending_sel = qdb->from<User>().where(col<&User::name> == "q_alive");
    auto moved_qdb = std::move(*qdb);
    auto after_move = pending_sel.one();
    REQUIRE(after_move.has_value());
    REQUIRE(after_move->has_value());
    CHECK((*after_move)->age == 30);

    // Outliving tx handle fails safely with not_connected
    std::optional<decltype(moved_qdb.from<User>())> orphan_tx_q;
    {
      auto tr = moved_qdb.begin_transaction();
      REQUIRE(tr.has_value());
      orphan_tx_q.emplace(tr->from<User>());
      REQUIRE(tr->commit().has_value());
    }
    auto after_tx_end = orphan_tx_q->all();
    CHECK(!after_tx_end.has_value());
    CHECK(after_tx_end.error().code == ormcxx::errc::not_connected);

    // Outliving destroyed db fails safely with not_connected
    moved_qdb.close();
    auto after_db_close = pending_sel.all();
    CHECK(!after_db_close.has_value());
    CHECK(after_db_close.error().code == ormcxx::errc::not_connected);
  }

  // Query builder created from a pooled_connection cannot operate after return
  {
    ormcxx::connection_pool<ormcxx::sqlite> qpool(
        ormcxx::pool_options{.min_size = 1, .max_size = 1},
        ormcxx::sqlite::options{.path = ":memory:"});
    std::optional<decltype(std::declval<ormcxx::db<ormcxx::sqlite>&>().from<User>())>
        leaked_q;
    {
      auto c = qpool.acquire();
      REQUIRE(c.has_value());
      REQUIRE((*c)->create_table<User>().has_value());
      leaked_q.emplace((*c)->from<User>());
    }
    auto c2 = qpool.acquire();
    REQUIRE(c2.has_value());
    auto stale_q_res = leaked_q->all();
    CHECK(!stale_q_res.has_value());
    CHECK(stale_q_res.error().code == ormcxx::errc::not_connected);
  }
}
