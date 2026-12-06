# 事务、连接池与后端配置（Transactions & Backends）

> 完整事务与连接池示例见 [examples/transactions_and_pool.cpp](../examples/transactions_and_pool.cpp)，DuckDB 分析示例见 [examples/duckdb_analytics.cpp](../examples/duckdb_analytics.cpp)。

## 0. 适用场景与选型速查

如果你只是编写**单线程 CLI 工具、一次性数据脚本或简单原型**，直接使用 [快速开始](./getting-started.md) 中的 `sqlite::open()` 即可，不需要引入 `executor` 分层或连接池；当你遇到以下场景时，再按需采用本文对应的特性：

| 特性 | 何时应该采用 | 为什么需要 / 不用的情况 |
|---|---|---|
| **显式事务 `tx<Backend>`** | 同一业务包含 **2 条及以上关联写操作**（如扣款 + 写流水），或批量写入需要合并提交提升吞吐 | 失败自动回滚，杜绝半截脏数据；单条独立 SQL 无需显式开事务 |
| **统一执行器 `ormcxx::executor`** | 仓储 / Service 函数需要同时被**事务外直接调用**和**外层大事务内组合复用** | `db<Backend>` 与 `tx<Backend>` 共享接口，无需写两遍重复函数；简单程序可跳过 |
| **连接池 `connection_pool<Backend>`** | 存在 **2 个及以上线程并发读写**（HTTP/RPC 服务、Worker 池），或希望复用 TCP 长连接 | 避免多线程竞态单个连接及频繁重连开销；单线程程序不要额外开池 |
| **后端专属 `Backend::options`** | 需开启 SQLite WAL / 只读模式、限制 DuckDB 线程数与内存、或连 MySQL/PG 生产库 | 各自只暴露当前后端真正支持的选项，彻底告别无关参数 |

---

## 1. 显式事务句柄 `tx<Backend>` 与 `executor`

`ormcxx::db<Backend>` 不提供默认空构造函数，只能通过后端工厂（如 `sqlite::open(...)`）获得已连接的句柄，从根源上消除“未连接却可读写的僵尸对象”。

### 闭包事务（推荐）

`db.transaction(fn)` 会开启事务并将活跃的 `ormcxx::tx<Backend>&` 传入回调：

- 回调返回非错误（`void` / 普通值 / 成功的 `result<T>`）且事务仍处于活跃态时，自动 `commit()`。
- 回调返回错误的 `result<T>` 时，自动 `rollback()` 并原样返回该错误。
- 可在回调内配合 `ORMCXX_TRY` / `ORMCXX_TRY_ASSIGN` 简洁编写多步事务：

```cpp
auto res = db.transaction([&](auto& tx) -> ormcxx::result<void> {
  ORMCXX_TRY_ASSIGN(auto uid, tx.insert_id(User{0, "alice", 100}));
  ORMCXX_TRY(tx.execute("INSERT INTO audit_logs(msg) VALUES (?)", "created"));
  return {};
});
```

> **C++20 语法提示**：若你在泛型 Lambda `[&](auto& tx)` 内部直接调用模板成员函数（如 `tx.find<User>(id)`、`tx.patch<User>(...)`、`tx.from<User>()`、`tx.update<&T::f>(...)`），请写明具体事务类型 `ormcxx::tx<ormcxx::sqlite>& tx`，或在依赖名上加 `tx.template find<User>(id)`。

### 手动事务句柄

```cpp
auto tx_res = db.begin_transaction();
if (tx_res) {
  auto& tx = *tx_res;
  // ... 操作 tx ...
  tx.commit();  // 若未调用 commit() 就离开作用域，~tx() 自动 rollback()
}
```

`commit()` 或 `rollback()` 之后，`tx.is_active()` 变为 `false`，继续对同一 `tx` 调用执行方法会安全返回 `errc::not_connected`。

### 统一执行器 `ormcxx::executor`

`db<Backend>` 与 `tx<Backend>` 共享相同的操作集合并同时满足 `ormcxx::executor` concept，业务仓储函数只需接收一个执行器引用即可同时支持“事务外直接执行”和“合并进外层大事务”：

```cpp
ormcxx::result<void> create_account(ormcxx::executor auto& ex, std::string name) {
  ORMCXX_TRY(ex.insert(Account{0, std::move(name), 0}));
  return {};
}
```

---

## 2. 线程安全连接池（`connection_pool<Backend>`）

```cpp
#include "ormcxx/pool.hpp"

ormcxx::connection_pool<ormcxx::sqlite> pool(
    ormcxx::pool_options{
        .min_size = 2,
        .max_size = 8,
        .acquire_timeout = std::chrono::milliseconds(3000),
        .max_idle_time = std::chrono::seconds(1800),
        .validate_on_acquire = true,
    },
    ormcxx::sqlite::options{
        .path = "app.db",
        .busy_timeout_ms = 5000,
        .wal_mode = true,
    });

auto init_ok = pool.init();
if (auto conn = pool.acquire()) {
  // pooled_connection 析构时自动归还到池中；支持 (*conn)-> 或 conn-> 操作
  auto cnt = (*conn)->from<Account>().count();
}
```

- 当连接池耗尽且超过 `acquire_timeout` 时，`acquire()` 返回 `errc::pool_exhausted`。
- 若业务持有的 `pooled_connection` 比 `connection_pool` 对象寿命更长，归还时会自动识别并安全释放连接本身，无悬空访问。
- 多线程高频写 SQLite 文件库时，推荐在 `sqlite::options` 中设置 `.wal_mode = true` 与合适的 `.busy_timeout_ms`。

---

## 3. 各后端工厂与专属 `options` 配置

### SQLite3（`ormcxx/sqlite.hpp`）

```cpp
auto db1 = ormcxx::sqlite::open();                    // 等价于 ":memory:"
auto db2 = ormcxx::sqlite::open("data.db");           // 文件路径简写
auto db3 = ormcxx::sqlite::open(ormcxx::sqlite::options{
    .path = "data.db",
    .read_only = false,
    .create_if_missing = true,
    .busy_timeout_ms = 5000,
    .foreign_keys = true,
    .wal_mode = true,
});
```

### DuckDB（`ormcxx/duckdb.hpp`）

```cpp
auto db1 = ormcxx::duckdb::open();                    // 独立 ":memory:" 实例
auto db2 = ormcxx::duckdb::open("analytics.duckdb");
auto db3 = ormcxx::duckdb::open(ormcxx::duckdb::options{
    .path = "analytics.duckdb",
    .read_only = false,
    .threads = 4,
    .memory_limit = "2GB",
});

// 从已有 db<duckdb>（含 ":memory:"）派生共享同一数据库实例的独立会话句柄
auto db_shared = ormcxx::duckdb::open_shared(*db1);
```

- 对相同非内存文件路经的默认打开会复用进程级弱引用注册表中的单份 `duckdb_database` 实例，符合 DuckDB 单文件单实例并发访问约束。

### MySQL / MariaDB（`ormcxx/mysql.hpp`）

```cpp
auto db = ormcxx::mysql::open(ormcxx::mysql::options{
    .host = "127.0.0.1",
    .user = "root",
    .password = "secret",
    .database = "app_db",
    .port = 3306,
    .timeout_seconds = 5,
    .charset = "utf8mb4",
    .max_result_buffer_size = 16u * 1024u * 1024u,
});
```

- 变长列（`TEXT` / `BLOB`）在缓冲区不足时会自动按 `max_result_buffer_size` 上限精确二次拉取，超过上限时安全返回 `errc::buffer_limit_exceeded`。

### PostgreSQL（`ormcxx/postgresql.hpp`）

```cpp
auto db = ormcxx::postgresql::open(ormcxx::postgresql::options{
    .host = "127.0.0.1",
    .user = "postgres",
    .password = "secret",
    .database = "app_db",
    .port = 5432,
    .timeout_seconds = 5,
    .sslmode = "prefer",
});
```

- 客户端编码固定协商为 `UTF8`，`prepare()` 在服务端注册命名预处理语句并在析构且连接仍存活时自动执行 `DEALLOCATE`。
