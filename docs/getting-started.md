# 快速开始（Getting Started）

本文介绍如何在 C++20 项目中集成 `ormcxx`、安装数据库驱动开发库并运行第一个完整程序。

## 1. 环境要求

| 组件 | 最低版本要求 |
|---|---|
| C++ 标准 | C++20（同时兼容 `-std=c++23` 与 `-fno-exceptions`） |
| GCC | 11+ |
| Clang | 15+ |
| Apple Clang | 15+ |
| MSVC | Visual Studio 2022 17.8+ |
| CMake（可选） | 3.20+ |

## 2. 安装数据库开发库

`ormcxx` 采用后端头文件按需引入策略：只包含你使用的后端头文件，也只需安装对应的 C 客户端库。

- **Ubuntu / Debian**
  ```bash
  sudo apt-get update
  sudo apt-get install -y libsqlite3-dev                    # SQLite3
  sudo apt-get install -y libmysqlclient-dev                # MySQL / MariaDB (可选)
  sudo apt-get install -y libpq-dev pkg-config              # PostgreSQL (可选)
  ```
- **macOS (Homebrew)**
  ```bash
  brew install sqlite mysql-client libpq pkg-config
  ```
- **DuckDB 官方动态库**
  - 从 [DuckDB Releases](https://github.com/duckdb/duckdb/releases) 下载对应平台的 `libduckdb`（包含 `duckdb.h` 与共享库），确保编译器能找到 `duckdb.h` 并链接 `-lduckdb`。

## 3. 项目集成方式

### 方式一：CMake 子目录 / Git Submodule（推荐）

```bash
git submodule add --recursive https://github.com/GreyRaphael/ormcxx.git third_party/ormcxx
```

```cmake
add_subdirectory(third_party/ormcxx)
target_link_libraries(your_app PRIVATE ormcxx::sqlite)
```

可选 Link Targets：

| CMake Target | 适用范围 |
|---|---|
| `ormcxx::ormcxx` | 核心头文件（DSL / SQL 构建 / `result<T>` / `refl`），无需外部 DB 库 |
| `ormcxx::sqlite` | 需 `-DORMCXX_ENABLE_SQLITE3=ON`（顶层构建默认 `ON`） |
| `ormcxx::duckdb` | 需 `-DORMCXX_ENABLE_DUCKDB=ON` |
| `ormcxx::mysql` | 需 `-DORMCXX_ENABLE_MYSQL=ON` |
| `ormcxx::postgresql` | 需 `-DORMCXX_ENABLE_POSTGRESQL=ON` |

> 作为子项目（`add_subdirectory` / `FetchContent`）接入时，`ORMCXX_BUILD_TESTS`、`ORMCXX_BUILD_EXAMPLES` 与 `ORMCXX_ENABLE_SQLITE3` 会自动默认为 `OFF`，不会污染宿主工程构建。如需开启某后端，可在 `add_subdirectory` 前将对应 `ORMCXX_ENABLE_*` 设为 `ON`。

### 方式二：CMake `FetchContent`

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

### 方式三：零 CMake 纯头文件压缩包

从 GitHub Releases 下载 `ormcxx-<tag>-headers.tar.gz`（或 `.zip`），解压后会得到包含 `ormcxx/` 与 `refl/` 的 `third_party/` 目录，直接添加到包含路径即可：

```bash
g++ -std=c++20 -O2 -Ipath/to/third_party main.cpp -lsqlite3 -lpthread -o app
```

## 4. 第一个完整程序

所有操作返回 `ormcxx::result<T>`（`ormcxx::expected<T, ormcxx::error>` 的别名），在无异常模式下也能优雅传播错误：

```cpp
#include <cstdint>
#include <iostream>
#include <string>

#include "ormcxx/macros.hpp"
#include "ormcxx/sqlite.hpp"

struct Task {
  std::int64_t id{};
  std::string title;
  bool done{false};
};

ORMCXX_TABLE(Task, "tasks",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(title, not_null, varchar<128>),
             ORMCXX_FIELD(done, not_null));

ormcxx::result<void> run() {
  using ormcxx::col;
  using ormcxx::set;

  ORMCXX_TRY_ASSIGN(auto db, ormcxx::sqlite::open());
  ORMCXX_TRY(db.create_table<Task>());

  ORMCXX_TRY_ASSIGN(auto id, db.insert_id(Task{0, "write docs", false}));
  ORMCXX_TRY(db.patch<Task>(id, set<&Task::done>(true)));

  ORMCXX_TRY(db.from<Task>()
                 .where(col<&Task::done> == true)
                 .each([](const Task& t) {
                   std::cout << "#" << t.id << " " << t.title << " [done]\n";
                 }));
  return {};
}

int main() {
  if (auto r = run(); !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }
  return 0;
}
```

## 5. 构建测试与全部示例

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DORMCXX_WERROR=ON
cmake --build build
ctest --test-dir build --output-on-failure

./build/basic_usage
./build/schema_and_types
./build/query_dsl_and_prepared
./build/transactions_and_pool
```

如需验证无异常兼容与内存安全：

```bash
cmake -S . -B build-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DORMCXX_ENABLE_SANITIZERS=ON \
  -DORMCXX_WERROR=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

## 6. 按场景选择下一步

| 你的目标场景 | 推荐教程 | 配套可运行示例 |
|---|---|---|
| 需要约束、别名、跳过字段、私有类或 `<chrono>` / `decimal` / 联合主键 | [模型定义与类型映射](./schema-and-types.md) | [examples/schema_and_types.cpp](../examples/schema_and_types.cpp) |
| 需要连表聚合、流式 `.each()` 大表遍历或可复用 `prepare()` | [CRUD、链式 DSL 与 `prepare()`](./query-and-crud.md) | [examples/query_dsl_and_prepared.cpp](../examples/query_dsl_and_prepared.cpp) |
| 需要多步事务回滚、`ormcxx::executor` 分层或 WAL 多线程连接池 | [事务、连接池与后端配置](./transactions-and-backends.md) | [examples/transactions_and_pool.cpp](../examples/transactions_and_pool.cpp) |
| 需要接入 DuckDB 本地分析或配置 MySQL / PostgreSQL 生产参数 | [事务、连接池与后端配置](./transactions-and-backends.md) | [examples/duckdb_analytics.cpp](../examples/duckdb_analytics.cpp) |
