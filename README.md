# ormcxx (C++20+ Header-Only ORM)

纯 C++20+ Header-Only、无宏反射、类型安全的现代 C++ ORM 库，基于编译期反射库 [`refl`](https://github.com/GreyRaphael/refl)（Git Submodule），原生支持 **SQLite3**、**DuckDB**、**MySQL / MariaDB** 与 **PostgreSQL**，跨平台支持 **Linux / macOS / Windows**。

## 核心特性

- **纯 C++20+ Header-Only & 无宏反射**：
  - 聚合体结构体开箱即用，零模板注册、零宏定义、无全局运行时元数据表（Zero-SIOF、天然线程安全）。
  - 表名、列名别名（`refl::alias`）、跳过字段（`refl::skip`）与主键/约束均通过 `refl::meta_config<T>` 非侵入式声明；私有成员可通过 `refl::reflect_access` 扩展。
- **现代 C++20 数据库 API**：
  - **独立后端工厂**：无“僵尸默认连接”状态，通过 `sqlite::open({...})`、`duckdb::open({...})` / `duckdb::open_shared(db)`、`mysql::open({...})`、`postgresql::open({...})` 直接获取所有权句柄 `result<db<Backend>>`。
  - **统一执行器抽象 & 显式事务句柄**：`db<Backend>` 与 `tx<Backend>` 共享同一 `ormcxx::executor` 接口；事务闭包 `db.transaction([&](auto& tx) { ... })` 传入显式 `tx&`，失败自动回滚。
  - **主键三件套与流式迭代**：`find<T>(pk...)`、`erase<T>(pk...)`、`patch<T>(pk, set<&T::field>(val)...)` 以及零整表分配的 `.each(cb, args...)` / `query_each(...)`。
  - **列变量模板与强类型预编译**：`col<&T::field>`、`nullable(col<&T::field>)`、`set<&T::field>(val)`、`distinct()`、`order_by<&T::field>(asc/desc)`、聚合排序（`.order_by(sum(...).desc())`）、`group_by<&T::field>()` 与 `arg<T>` 占位符；支持编译期跨表校验与参数类型校验，以及可复用的 `db.prepare(...)`（返回强类型 `prepared_query` / `prepared_command`）。
- **无异常核心 & `result<T>` + 原生 `<chrono>`**：
  - 全部操作返回 `ormcxx::result<T>`（即 `ormcxx::expected<T, ormcxx::error>`，兼容 `-fno-exceptions`），并适配 `refl::expected_void_like` 短路协议。
  - 原生映射 C++20 `<chrono>` 类型：`year_month_day`、`sys_days`、`sys_seconds`、`sys_time<milliseconds>` 与 `sys_time<microseconds>`。
- **安全与跨平台**：
  - 无 `static` 连接级错误状态竞争，杜绝空指针解引用、`tx` 悬空访问、越界拷贝与非安全数值解析（全量使用 `<charconv>`）；支持 `error::dialect` + `error::sqlstate` 按方言隔离的 `is_unique_violation()` / `is_serialization_or_deadlock()` / `is_connection_error()` 语义判定。
  - 内置实例级 RAII 线程安全连接池 `ormcxx::connection_pool<Backend>`（LIFO 淘汰、`max_lifetime` 定期换新、会话纪元隔离、`observer` 清理与注入、脏事务隔离回滚、锁外探活销毁、`pool_stats` 观测），并支持 `db.set_query_observer(...)` SQL 耗时观测 Hook（覆盖直接执行与 `prepare` 语句）。

## 编译器基线

- **Linux**: GCC 11+ / Clang 15+
- **macOS**: Apple Clang 15+
- **Windows**: MSVC 2022 17.8+

## 快速上手

```cpp
#include <chrono>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "ormcxx/sqlite.hpp"

struct User {
  std::int64_t id{};
  std::string name;
  std::optional<std::string> email;
  int age{};
  std::chrono::year_month_day joined{};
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
      refl::field<&User::joined>(ormcxx::not_null),
  };
};

int main() {
  using namespace std::chrono;
  using ormcxx::arg;
  using ormcxx::col;
  using ormcxx::set;

  auto db_res = ormcxx::sqlite::open({.path = ":memory:", .foreign_keys = true});
  if (!db_res) {
    std::cerr << db_res.error().describe() << "\n";
    return 1;
  }
  auto& db = *db_res;
  db.create_table<User>();

  auto id = db.insert_id(
      User{0, "alice", "alice@example.com", 28, 2026y / December / 7d});
  db.insert(std::vector<User>{
      {0, "bob", std::nullopt, 22, 2026y / December / 7d},
      {0, "carol", "carol@example.com", 31, 2026y / December / 7d},
  });

  // 主键三件套：find / patch / erase
  auto found = db.find<User>(*id);
  db.patch<User>(*id, set<&User::age>(29), set<&User::email>(std::nullopt));

  // 流式条件查询（col<&T::field> + order_by<&T::field> + each）
  db.from<User>()
      .where(col<&User::age> >= 25 && col<&User::name> != "bob")
      .order_by<&User::id>(ormcxx::desc)
      .each([](const User& u) {
        std::cout << u.id << ": " << u.name << " (" << u.age << ")\n";
      });

  // 强类型可复用 prepare()
  auto lookup = db.prepare(
      db.from<User>().where(col<&User::age> >= arg<int>).order_by<&User::id>());
  if (lookup) {
    auto adults = lookup->all(25);
    auto first = lookup->one(30);
    (void)adults;
    (void)first;
  }

  // 显式事务句柄 tx&（db 与 tx 均满足 ormcxx::executor）
  db.transaction([&](auto& tx) -> ormcxx::result<void> {
    auto r = tx.execute("UPDATE users SET age = age + 1 WHERE id = ?", *id);
    if (!r) {
      return ormcxx::unexpected<ormcxx::error>(r.error());
    }
    return {};
  });

  // 按主键删除
  (void)db.erase<User>(999);
}
```

## 后端打开方式与连接池

| 后端 | 工厂函数与专属配置 `Backend::options` |
|---|---|
| SQLite3 | `sqlite::open()` / `sqlite::open("app.db")` / `sqlite::open({.path = "app.db", .wal_mode = true, .busy_timeout_ms = 5000})` |
| DuckDB | `duckdb::open()` / `duckdb::open("analytics.duckdb")` / `duckdb::open({.path = ..., .read_only = true, .threads = 4, .memory_limit = "2GB"})` / `duckdb::open_shared(db)` |
| MySQL / MariaDB | `mysql::open({.host = "127.0.0.1", .user = "root", .password = "...", .database = "app", .port = 3306, .charset = "utf8mb4", .ssl_mode = "REQUIRED"})` |
| PostgreSQL | `postgresql::open({.host = "127.0.0.1", .user = "postgres", .password = "...", .database = "app", .port = 5432, .sslmode = "prefer"})` |

连接池直接使用对应后端的 `options`：

```cpp
ormcxx::connection_pool<ormcxx::sqlite> pool(
    ormcxx::pool_options{.min_size = 1, .max_size = 4},
    ormcxx::sqlite::options{.path = "app.db", .wal_mode = true});
```

## Schema 属性与类型映射

### Schema 属性（仅 6 个核心标签）

| 属性 | 说明 |
|---|---|
| `ormcxx::primary_key` | 主键（支持多个字段组成联合主键） |
| `ormcxx::auto_increment` | 自增主键（整型，插入时自动跳过） |
| `ormcxx::not_null` | 非空约束 |
| `ormcxx::unique` | 唯一约束 |
| `ormcxx::varchar<N>` | 指定 `VARCHAR(N)` 列宽 |
| `ormcxx::default_val<"...">` | 列默认值 SQL 表达式（如 `"0"`、`"CURRENT_TIMESTAMP"`） |

列别名与忽略字段直接复用 `refl::alias<"col_name">` 与 `refl::skip`。

### 类型映射表

| C++ 类型 | SQLite | DuckDB | MySQL | PostgreSQL |
|---|---|---|---|---|
| `bool` | `INTEGER` | `BOOLEAN` | `BOOLEAN` | `BOOLEAN` |
| `int8_t` / `char` | `INTEGER` | `TINYINT`（无符号 `UTINYINT`） | `TINYINT` | `SMALLINT` |
| `int16_t` / `int32_t` | `INTEGER` | `SMALLINT` / `INTEGER`（无符号 `USMALLINT` / `UINTEGER`） | `SMALLINT` / `INT` | `SMALLINT` / `INTEGER` |
| `int64_t` / `uint64_t` | `INTEGER` | `BIGINT` / `UBIGINT` | `BIGINT` / `BIGINT UNSIGNED` | `BIGINT` |
| `float` / `double` | `REAL` | `REAL` / `DOUBLE` | `FLOAT` / `DOUBLE` | `REAL` / `DOUBLE PRECISION` |
| `std::string` | `TEXT` | `VARCHAR` | `TEXT`（键列默认 `VARCHAR(255)`） | `TEXT` |
| `std::array<char, N>` | `VARCHAR(N)` | `VARCHAR(N)` | `VARCHAR(N)` | `VARCHAR(N)` |
| `ormcxx::blob` (`std::vector<std::byte>`) / `std::vector<char>` | `BLOB` | `BLOB` | `BLOB` | `BYTEA` |
| `std::chrono::year_month_day` / `sys_days` | `TEXT` | `DATE` | `DATE` | `DATE` |
| `std::chrono::sys_seconds` / `sys_time<ms/us>` | `TEXT` | `TIMESTAMP` | `DATETIME` / `DATETIME(3)` / `DATETIME(6)` | `TIMESTAMP` |
| `ormcxx::date` / `time` | `TEXT` | `DATE` / `TIME` | `DATE` / `TIME` | `DATE` / `TIME` |
| `ormcxx::datetime` / `timestamp` | `TEXT` | `TIMESTAMP` | `DATETIME` / `TIMESTAMP` | `TIMESTAMP` |
| `ormcxx::decimal<P, S>` | `DECIMAL(P,S)` | `DECIMAL(P,S)` | `DECIMAL(P,S)` | `NUMERIC(P,S)` |
| `enum` / `enum class` | 底层整型 | 底层整型 | 底层整型 | 底层整型 |
| `std::optional<T>` | 允许 `NULL` | 允许 `NULL` | 允许 `NULL` | 允许 `NULL` |

## 可选宏语法糖（`ormcxx/macros.hpp`）

默认头文件保持**零宏反射**与零宏污染；需要更紧凑的元数据声明或事务错误传播写法时，可按需 `#include "ormcxx/macros.hpp"`：

| 宏 | 用途 |
|---|---|
| `ORMCXX_TABLE(Type, TableName, ...)` | 全局作用域非侵入式声明表元数据（`TableName` 传 `""` 时自动使用类型短名） |
| `ORMCXX_INTRUSIVE_TABLE(Type, TableName, ...)` | 在含 `private` 成员的 `class` 内侵入式声明表元数据 |
| `ORMCXX_FIELD(Member, ...)` | 在上述两个表宏内声明字段与约束（自动引入 `ormcxx::attrs` 与 `refl::alias` / `refl::skip`，支持 0~15 个属性） |
| `ORMCXX_TRY(Expr)` | `result<T>` / `expected<T, error>` 错误提前返回传播 |
| `ORMCXX_TRY_ASSIGN(VarDecl, Expr)` | 解包 `result<T>` 并赋值或绑定变量，失败则提前返回 |

```cpp
#include "ormcxx/macros.hpp"
#include "ormcxx/sqlite.hpp"

ORMCXX_TABLE(User, "users",
  ORMCXX_FIELD(id, primary_key, auto_increment),
  ORMCXX_FIELD(name, not_null, unique, varchar<64>),
  ORMCXX_FIELD(email, varchar<128>),
  ORMCXX_FIELD(age, not_null)
);

auto res = db.transaction([&](auto& tx) -> ormcxx::result<void> {
  ORMCXX_TRY_ASSIGN(auto uid, tx.insert_id(User{0, "alice", "a@b.com", 28}));
  ORMCXX_TRY(tx.execute("UPDATE users SET age = age + 1 WHERE id = ?", uid));
  return {};
});
```

## 按使用场景快速选型

不确定先看哪个教程或示例时，可直接按当前需求对号入座：

| 你的使用场景 | 建议先看能力 | 对应教程 | 对应可运行示例 / 参考 |
|---|---|---|---|
| **单线程工具、CLI 脚本、快速原型** | `sqlite::open()` + `result<T>` + `insert` / `find` / `from` | [快速开始与项目集成](./docs/getting-started.md) | [`examples/basic_usage.cpp`](./examples/basic_usage.cpp) |
| **复杂实体建模（主键/约束/私有字段/日期/金额）** | `refl::meta_config<T>`、`ORMCXX_TABLE`、`<chrono>`、`decimal`、`blob`、联合主键 | [模型定义与类型映射](./docs/schema-and-types.md) | [`examples/schema_and_types.cpp`](./examples/schema_and_types.cpp) |
| **多条件检索、连表聚合、大结果集低内存扫描、高频预编译** | `col<&T::field>`、`join`、`group_by`、`.each()`、`prepare()` | [CRUD、链式 DSL 与 `prepare()`](./docs/query-and-crud.md) | [`examples/query_dsl_and_prepared.cpp`](./examples/query_dsl_and_prepared.cpp) |
| **多步原子事务、仓储分层解耦、多线程并发服务** | `tx<Backend>`、`ormcxx::executor`、WAL + `connection_pool<Backend>` | [事务、连接池与后端配置](./docs/transactions-and-backends.md) | [`examples/transactions_and_pool.cpp`](./examples/transactions_and_pool.cpp) |
| **本地 OLAP 统计分析、时序事件聚合** | `duckdb::open` / `open_shared`、批量入库、向量化聚合 + `.each()` | [事务、连接池与后端配置](./docs/transactions-and-backends.md) | [`examples/duckdb_analytics.cpp`](./examples/duckdb_analytics.cpp) |
| **连接线上 MySQL / PostgreSQL 生产库** | `mysql::options` / `postgresql::options` + `connection_pool` | [事务、连接池与后端配置](./docs/transactions-and-backends.md) | [`tests/test_mysql.cpp`](./tests/test_mysql.cpp) / [`tests/test_postgresql.cpp`](./tests/test_postgresql.cpp) |

## 文档目录（`docs/`）

- [快速开始与项目集成](./docs/getting-started.md) — 驱动安装、CMake / `FetchContent` / 纯头文件接入、`result<T>` 错误处理
- [模型定义与类型映射](./docs/schema-and-types.md) — 普通聚合体、`refl::meta_config<T>`、可选宏、Schema 属性、`<chrono>` 与类型边界
- [CRUD、链式 DSL 与 `prepare()`](./docs/query-and-crud.md) — `find`/`patch`/`erase`、`col<&T::field>`、JOIN/聚合、流式 `.each()`、预编译复用
- [事务、连接池与后端配置](./docs/transactions-and-backends.md) — `tx<Backend>`、`executor`、`connection_pool`、SQLite/DuckDB/MySQL/PostgreSQL 选项说明

## 示例程序（`examples/`）

| 示例文件 | 构建目标 / 依赖 | 内容概要 |
|---|---|---|
| [`examples/basic_usage.cpp`](./examples/basic_usage.cpp) | `basic_usage`（SQLite3） | 建表、CRUD、主键三件套、`.each()`、事务、`prepare()`、连接池全览 |
| [`examples/schema_and_types.cpp`](./examples/schema_and_types.cpp) | `schema_and_types`（SQLite3） | 聚合体、`refl::meta_config<T>`、`ORMCXX_TABLE`/`ORMCXX_INTRUSIVE_TABLE`、`<chrono>`、`decimal`、`blob`、联合主键三件套 |
| [`examples/query_dsl_and_prepared.cpp`](./examples/query_dsl_and_prepared.cpp) | `query_dsl_and_prepared`（SQLite3） | `where`/`in`/`between`/`like`、`inner_join`/`group_by`/`having`/聚合、流式 `.each()`、预编译增删改查、离线 SQL |
| [`examples/transactions_and_pool.cpp`](./examples/transactions_and_pool.cpp) | `transactions_and_pool`（SQLite3） | `ormcxx::executor` 通用仓储、闭包/手动事务回滚、WAL 文件库多线程连接池 |
| [`examples/duckdb_analytics.cpp`](./examples/duckdb_analytics.cpp) | `duckdb_analytics`（DuckDB） | `duckdb::open` 配置、`duckdb::open_shared`、批量 `<chrono>` 入库、分析聚合、流式读取与 `prepare()` |

## 构建与测试

使用系统或官方发行版安装的开发库（如 Debian/Ubuntu 下的 `libsqlite3-dev`、`libmysqlclient-dev`、`libpq-dev`，以及 DuckDB 官方 `libduckdb` 的 `duckdb.h` / `libduckdb`）：

```bash
git clone --recursive https://github.com/GreyRaphael/ormcxx.git
cd ormcxx
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

./build/basic_usage
./build/schema_and_types
./build/query_dsl_and_prepared
./build/transactions_and_pool
```

开启 ASan + UBSan：

```bash
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DORMCXX_ENABLE_SANITIZERS=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

按需启用 DuckDB / MySQL / PostgreSQL：

```bash
cmake -S . -B build-all -G Ninja \
  -DORMCXX_ENABLE_SQLITE3=ON \
  -DORMCXX_ENABLE_DUCKDB=ON \
  -DORMCXX_ENABLE_MYSQL=ON \
  -DORMCXX_ENABLE_POSTGRESQL=ON
```

## CMake 集成

方式一 — `add_subdirectory` / Git Submodule：

```cmake
add_subdirectory(third_party/ormcxx)
target_link_libraries(your_app PRIVATE ormcxx::sqlite)      # 或 ormcxx::duckdb / ormcxx::mysql / ormcxx::postgresql / ormcxx::ormcxx
```

方式二 — `FetchContent`：

```cmake
include(FetchContent)
FetchContent_Declare(
  ormcxx
  GIT_REPOSITORY https://github.com/GreyRaphael/ormcxx.git
  GIT_TAG v1.0.1
)
FetchContent_MakeAvailable(ormcxx)
target_link_libraries(your_app PRIVATE ormcxx::sqlite)
```

作为子项目引入时，`ORMCXX_BUILD_TESTS`、`ORMCXX_BUILD_EXAMPLES` 与 `ORMCXX_ENABLE_SQLITE3` 会自动默认为 `OFF`；也可以直接从 [GitHub Releases](https://github.com/GreyRaphael/ormcxx/releases) 下载 `ormcxx-v1.0.1-headers.tar.gz` / `.zip`（解压即得 `third_party/ormcxx/`、`third_party/refl/`、`README.md` 与 `LICENSE`），将 `third_party` 加入头文件搜索路径（`-Ithird_party`）并按需链接数据库驱动（如 `-lsqlite3`、`-lduckdb`）即可零 CMake 引入。
