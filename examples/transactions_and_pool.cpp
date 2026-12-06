#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "ormcxx/macros.hpp"
#include "ormcxx/pool.hpp"
#include "ormcxx/sqlite.hpp"

struct Account {
  std::int64_t id{};
  std::string owner;
  std::int64_t balance{};
};

struct TransferLog {
  std::int64_t id{};
  std::string note;
};

ORMCXX_TABLE(Account, "accounts",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(owner, not_null, unique, varchar<64>),
             ORMCXX_FIELD(balance, not_null));

ORMCXX_TABLE(TransferLog, "transfer_logs",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(note, not_null));

// Generic repository helper accepting either db<Backend> or tx<Backend>.
static ormcxx::result<void> credit_and_log(ormcxx::executor auto& ex,
                                           std::int64_t account_id,
                                           std::int64_t delta,
                                           std::string note) {
  ORMCXX_TRY(ex.execute("UPDATE accounts SET balance = balance + ? WHERE id = ?",
                        delta, account_id));
  ORMCXX_TRY(ex.insert(TransferLog{0, std::move(note)}));
  return {};
}

static void remove_sqlite_files(const std::filesystem::path& db_path) {
  std::filesystem::remove(db_path);
  std::filesystem::remove(db_path.string() + "-wal");
  std::filesystem::remove(db_path.string() + "-shm");
}

static ormcxx::result<void> run() {
  const auto db_path =
      std::filesystem::temp_directory_path() / "ormcxx_example_pool.db";
  remove_sqlite_files(db_path);

  struct cleanup_guard {
    std::filesystem::path path;
    ~cleanup_guard() { remove_sqlite_files(path); }
  } guard{db_path};

  // 1. Open file-backed SQLite DB in WAL mode for concurrent reads/writes.
  {
    ORMCXX_TRY_ASSIGN(
        auto db,
        ormcxx::sqlite::open(ormcxx::sqlite::options{
            .path = db_path.string(),
            .busy_timeout_ms = 5000,
            .wal_mode = true,
        }));
    ORMCXX_TRY(db.create_table<Account>());
    ORMCXX_TRY(db.create_table<TransferLog>());

    // Generic executor works directly on db.
    ORMCXX_TRY_ASSIGN(auto alice_id, db.insert_id(Account{0, "alice", 1000}));
    ORMCXX_TRY(credit_and_log(db, alice_id, 100, "opening bonus"));

    // 2. Explicit tx& closure: commits when callback succeeds.
    ORMCXX_TRY(db.transaction(
        [&](ormcxx::tx<ormcxx::sqlite>& tx) -> ormcxx::result<void> {
          ORMCXX_TRY(credit_and_log(tx, alice_id, 250, "salary"));
          ORMCXX_TRY_ASSIGN(auto latest, tx.find<Account>(alice_id));
          if (!latest || latest->balance != 1350) {
            return ormcxx::make_error(ormcxx::errc::execute_failed,
                                      "unexpected intermediate balance");
          }
          return {};
        }));

    // 3. Closure returning error rolls back automatically.
    auto failed_tx = db.transaction([&](auto& tx) -> ormcxx::result<void> {
      ORMCXX_TRY(credit_and_log(tx, alice_id, -999, "aborted debit"));
      return ormcxx::make_error(ormcxx::errc::invalid_argument,
                                "simulated business error");
    });
    std::cout << "Failed tx rolled back=" << !failed_tx.has_value() << "\n";

    // 4. Manual begin_transaction() auto-rolls back when left uncommitted.
    {
      ORMCXX_TRY_ASSIGN(auto tx, db.begin_transaction());
      ORMCXX_TRY(credit_and_log(tx, alice_id, -500, "scope-exit rollback"));
    }

    ORMCXX_TRY_ASSIGN(auto final_acc, db.find<Account>(alice_id));
    if (final_acc) {
      std::cout << "Balance after transactions=" << final_acc->balance << "\n";
    }
  }

  // 5. Multi-threaded RAII connection_pool using sqlite::options.
  ormcxx::connection_pool<ormcxx::sqlite> pool(
      ormcxx::pool_options{
          .min_size = 2,
          .max_size = 4,
          .acquire_timeout = std::chrono::milliseconds(3000),
          .validate_on_acquire = true,
      },
      ormcxx::sqlite::options{
          .path = db_path.string(),
          .busy_timeout_ms = 5000,
          .wal_mode = true,
      });
  ORMCXX_TRY(pool.init());

  std::atomic<int> ok_workers{0};
  std::vector<std::thread> workers;
  workers.reserve(4);
  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([&, t]() {
      auto conn = pool.acquire();
      if (!conn) {
        return;
      }
      if ((*conn)->insert(TransferLog{0, "worker_" + std::to_string(t)})) {
        ok_workers.fetch_add(1, std::memory_order_relaxed);
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }

  ORMCXX_TRY_ASSIGN(auto verifier, pool.acquire());
  ORMCXX_TRY_ASSIGN(auto log_cnt, verifier->from<TransferLog>().count());
  std::cout << "Pool workers ok=" << ok_workers.load()
            << " total logs=" << log_cnt << "\n";
  return {};
}

int main() {
  if (auto r = run(); !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }
  return 0;
}
