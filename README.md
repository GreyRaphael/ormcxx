# ormcxx (C++20+ Header-Only ORM)

纯 C++20+ Header-Only、无宏反射、类型安全的现代 C++ ORM 库，基于编译期反射库 [`refl`](https://github.com/GreyRaphael/refl)（Git Submodule），原生支持 **SQLite3**、**DuckDB**、**MySQL / MariaDB** 与 **PostgreSQL**，跨平台支持 **Linux / macOS / Windows**。

## 核心特性

- **纯 C++20+ Header-Only & 无宏反射**：
  - 聚合体结构体开箱即用，零模板注册、零宏定义、无全局运行时元数据表（Zero-SIOF、天然线程安全）。
  - 表名、列名别名（`refl::alias`）、跳过字段（`refl::skip`）与主键/约束均通过 `refl::meta_config<T>` 非侵入式声明；私有成员可通过 `refl::reflect_access` 扩展。
- **简洁直观的统一 API**：
  - 一套统一动词：`open` / `create_table` / `drop_table` / `insert` / `insert_id` / `upsert` / `update` / `remove` / `query` / `execute` / `transaction`。
  - 轻量链式 DSL：`from<T>()`、`select(...)`、`join` / `left_join` / `right_join`、`where`、`group_by`、`having`、`order_by`、`limit` / `offset`，全程参数化绑定防 SQL 注入。
- **无异常核心 & `expected<T, error>`**：
  - 全部操作返回 `ormcxx::expected<T, ormcxx::error>`（兼容 `-fno-exceptions`），并适配 `refl::expected_void_like` 短路协议。
- **安全与跨平台**：
  - 无 `static` 连接级错误状态竞争，杜绝空指针解引用、越界拷贝与非安全数值解析（全量使用 `<charconv>`），通过 ASan + UBSan 严格验证。
  - 内置实例级 RAII 线程安全连接池 `ormcxx::connection_pool<Backend>`。

## 编译器基线

- **Linux**: GCC 11+ / Clang 15+
- **macOS**: Apple Clang 15+
- **Windows**: MSVC 2022 17.8+

## 快速上手

```cpp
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

int main() {
  using ormcxx::col;

  ormcxx::db<ormcxx::sqlite> db;
  db.open(":memory:");
  db.create_table<User>();

  auto id = db.insert_id(User{0, "alice", "alice@example.com", 28});
  db.insert(std::vector<User>{
      {0, "bob", std::nullopt, 22},
      {0, "carol", "carol@example.com", 31},
  });

  // 按主键局部字段更新
  db.update<&User::age>(User{*id, "", std::nullopt, 29});

  // 参数化链式查询
  auto users = db.from<User>()
                   .where(col<&User::age>() >= 25 &&
                          col<&User::email>().is_not_null())
                   .order_by(col<&User::id>().asc())
                   .all();

  if (users) {
    for (const auto& u : *users) {
      std::cout << u.id << ": " << u.name << " (" << u.age << ")\n";
    }
  }

  // 原生参数化 SQL 与事务闭包
  auto total = db.query_one<std::int64_t>(
      "SELECT COUNT(*) FROM users WHERE age >= ?", 25);
  db.transaction([&]() -> ormcxx::expected<void, ormcxx::error> {
    return db.execute("UPDATE users SET age = age + 1 WHERE id = ?", *id)
        .transform([](auto) {});
  });
}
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
| `ORMCXX_TRY(Expr)` | `expected<T, error>` 错误提前返回传播 |
| `ORMCXX_TRY_ASSIGN(VarDecl, Expr)` | 解包 `expected<T, error>` 并赋值或绑定变量，失败则提前返回 |

```cpp
#include "ormcxx/macros.hpp"
#include "ormcxx/sqlite.hpp"

ORMCXX_TABLE(User, "users",
  ORMCXX_FIELD(id, primary_key, auto_increment),
  ORMCXX_FIELD(name, not_null, unique, varchar<64>),
  ORMCXX_FIELD(email, varchar<128>),
  ORMCXX_FIELD(age, not_null)
);

auto tx = db.transaction([&]() -> ormcxx::expected<void, ormcxx::error> {
  ORMCXX_TRY_ASSIGN(auto uid, db.insert_id(User{0, "alice", "a@b.com", 28}));
  ORMCXX_TRY(db.execute("UPDATE users SET age = age + 1 WHERE id = ?", uid));
  return {};
});
```

## 构建与测试

使用系统或官方发行版安装的开发库（如 Debian/Ubuntu 下的 `libsqlite3-dev`、`libmysqlclient-dev`、`libpq-dev`，以及 DuckDB 官方 `libduckdb` 的 `duckdb.h` / `libduckdb`）：

```bash
git clone --recursive https://github.com/GreyRaphael/ormcxx.git
cd ormcxx
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/basic_usage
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
  GIT_TAG v0.3.0
)
FetchContent_MakeAvailable(ormcxx)
target_link_libraries(your_app PRIVATE ormcxx::sqlite)
```

作为子项目引入时，`ORMCXX_BUILD_TESTS`、`ORMCXX_BUILD_EXAMPLES` 与 `ORMCXX_ENABLE_SQLITE3` 自动默认为 `OFF`；也可以直接从 [GitHub Releases](https://github.com/GreyRaphael/ormcxx/releases) 下载 `ormcxx-v0.3.0-headers.tar.gz` / `.zip`（解压即得 `third_party/ormcxx/`、`third_party/refl/`、`README.md` 与 `LICENSE`），将 `third_party` 加入头文件搜索路径（`-Ithird_party`）并按需链接数据库驱动（如 `-lsqlite3`、`-lduckdb`）即可零 CMake 引入。
