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

`commit()` 或 `rollback()` 之后，`tx.is_active()` 变为 `false`，继续对同一 `tx` 调用执行方法会安全返回 `errc::not_connected`。同一连接同一时刻不允许重入开启多个活跃 `tx`（会返回 `errc::transaction_failed`）；即使外层 `db` 被 `std::move` 或提前销毁，已有 `tx` 内部通过弱引用状态安全检查连接存活，不会产生悬空指针访问。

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
        .max_lifetime = std::chrono::seconds(3600),  // 0 表示不限制最大存活时长
        .observer = {},                              // 池级统一 query_observer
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
- 内部采用预分配 **LIFO** 策略复用热连接，支持按 `max_idle_time` 回收空闲连接与按 `max_lifetime` 定期轮换到期连接；所有连接创建、心跳探活与销毁均在互斥锁外执行，避免阻塞其他线程。
- 归还 `pooled_connection` 时会清除租约期间临时设置的 `query_observer`、轮转会话与预编译纪元（使旧租约遗留的 `prepared_query` / `prepared_command` 与 `select_query` 在复用连接上失效并返回 `errc::not_connected`），并自动检测回滚未提交事务；若存在外部泄漏的活跃 `tx` 句柄或回滚失败，会直接丢弃该脏连接并计入 `pool.stats().dirty_discards`，杜绝污染后续请求。再次借出时会自动重新挂载 `pool_options::observer`。
- 可通过 `pool.stats()` 获取 `total_connections`、`idle_connections`、`leased_connections`、`acquire_timeouts`、`validation_failures`、`dirty_discards`、`lifetime_evictions` 实时指标。
- 若业务持有的 `pooled_connection` 比 `connection_pool` 对象寿命更长，归还时会自动识别并安全释放连接本身，无悬空访问。
- 多线程高频写 SQLite 文件库时，推荐在 `sqlite::options` 中设置 `.wal_mode = true`、`.synchronous = "NORMAL"` 与合适的 `.busy_timeout_ms`。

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
    .synchronous = "NORMAL",  // 可选: OFF / NORMAL / FULL / EXTRA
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

- 对相同规范化文件路径与配置组合的打开会复用进程级注册表中的单份 `duckdb_database` 实例，即使搭配 `threads`、`memory_limit`、`read_only` 等选项与 `connection_pool<duckdb>` 也能安全并发连接而不会触发文件锁冲突。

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
    .read_timeout_seconds = 30,
    .write_timeout_seconds = 30,
    .ssl_ca = "",
    .ssl_cert = "",
    .ssl_key = "",
    .streaming_fetch = false,
    .ssl_mode = "",           // DISABLED / PREFERRED / REQUIRED / VERIFY_CA / VERIFY_IDENTITY
    .found_rows = false,      // 开启后设置 CLIENT_FOUND_ROWS 返回匹配行数而非变更行数
});
```

- 变长列（`TEXT` / `BLOB`）在缓冲区不足时会自动按 `max_result_buffer_size` 上限精确二次拉取，超过上限时安全返回 `errc::buffer_limit_exceeded`。
- 内置线程安全库初始化、读写超时、TLS 模式校验与证书配置、多结果集排空防护，可选开启 `.streaming_fetch = true` 实现预处理行流式读取。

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
    .sslrootcert = "",
    .sslcert = "",
    .sslkey = "",
    .application_name = "my_service",
    .statement_timeout_ms = 5000,
    .keepalives_idle = 30,
});
```

- 客户端编码固定协商为 `UTF8`，支持 TLS 证书、`application_name`、`statement_timeout_ms` 与 TCP Keepalive，错误对象自动填充 `dialect` 与 `PG_DIAG_SQLSTATE`。
- 查询默认通过 `PQsetSingleRowMode` 逐行流式读取（提前中止时安全排空而不发出打断当前事务的 `PQcancel`）；`prepare()` 在服务端注册命名预处理语句并在析构清理，若预处理语句析构发生在活跃事务内部，会自动将 `DEALLOCATE` 延后至 `commit()` / `rollback()` 或后续连接清理阶段安全刷新。
- 所有 `dialect_kind::postgresql` 等方言错误均通过 `error::dialect` 实现原生错误码语义隔离。

---

## 4. SQL 可观测性 Hook

可在连接会话上挂载 `ormcxx::query_observer` 记录 SQL、绑定参数个数、耗时与结果状态码（覆盖 `db`、派生的 `tx<Backend>` 以及 `prepared_query` / `prepared_command`；未设置时零计时开销；接入连接池时亦可通过 `pool_options::observer` 自动下发至所有池化连接）：

```cpp
db.set_query_observer([](const ormcxx::query_event& ev) {
  // ev.sql, ev.param_count, ev.duration, ev.error_code
});
// ... 执行 CRUD / DSL / 事务 ...
db.clear_query_observer();
```
