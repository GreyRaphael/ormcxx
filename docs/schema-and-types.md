# 模型定义与类型映射（Schema & Types）

`ormcxx` 基于 [`refl`](https://github.com/GreyRaphael/refl) 编译期反射实现零运行时注册表、零 SIOF、天然线程安全的 ORM 映射。你可以按代码风格自由选择**零配置聚合体**、**纯 C++ `refl::meta_config<T>`** 或 **可选简洁宏 `ormcxx/macros.hpp`**。

> **适用场景**：适合实体表不再只是简单 `int`/`std::string` 聚合体时查阅——例如需要指定主键/自增/唯一约束、映射私有成员变量、使用 C++20 `<chrono>` 日期时间、`decimal<P,S>`、`blob`、联合主键，或用 `ORMCXX_TABLE` 精简样板代码。完整可运行代码见 [examples/schema_and_types.cpp](../examples/schema_and_types.cpp)。

---

## 1. 三种模型声明方式

### 方式 A：普通聚合体（零样板代码）

包含公有成员的聚合结构体无需任何额外声明即可直接 `create_table`、`insert`、`from`：

```cpp
struct AuditEntry {
  std::int64_t id{};
  std::string message;
};
```

默认表名为结构体的短类名（例如 `"AuditEntry"`），列名为成员名，没有默认主键。

### 方式 B：非侵入式 `refl::meta_config<T>`（零宏推荐）

当需要声明主键、自增、约束、列宽、默认值、列名别名或跳过某字段时，特化 `refl::meta_config<T>`：

```cpp
struct User {
  std::int64_t id{};
  std::string name;
  std::optional<std::string> email;
  int level{};
  std::string local_cache;
};

template <>
struct refl::meta_config<User> {
  static constexpr std::string_view name = "users";
  static constexpr auto fields = std::tuple{
      refl::field<&User::id>(ormcxx::primary_key, ormcxx::auto_increment),
      refl::field<&User::name>(refl::alias<"user_name">, ormcxx::not_null,
                               ormcxx::unique, ormcxx::varchar<64>),
      refl::field<&User::email>(ormcxx::varchar<128>),
      refl::field<&User::level>(ormcxx::not_null, ormcxx::default_val<"1">),
      refl::field<&User::local_cache>(refl::skip),
  };
};
```

> 包含私有成员的类同样可以无宏接入：在类内 `friend struct refl::reflect_access;`，并提供 `static constexpr std::string_view refl_name()` 与 `static constexpr auto refl_fields()`。

### 方式 C：可选宏语法糖（`ormcxx/macros.hpp`）

默认头文件零宏污染；按需 `#include "ormcxx/macros.hpp"` 可使用 5 个轻量宏（表宏自动引入 `ormcxx::` 属性与 `refl::alias` / `refl::skip`）：

```cpp
#include "ormcxx/macros.hpp"

// 传 "" 时表名自动取类型短名（如 SettingKv -> "SettingKv"）
ORMCXX_TABLE(SettingKv, "settings",
             ORMCXX_FIELD(ns, primary_key),
             ORMCXX_FIELD(key, primary_key, varchar<64>),
             ORMCXX_FIELD(val, not_null));

class SecretToken {
 public:
  SecretToken() = default;
  SecretToken(std::int64_t id, std::string value)
      : id_(id), value_(std::move(value)) {}
  [[nodiscard]] std::int64_t id() const noexcept { return id_; }
  [[nodiscard]] const std::string& value() const noexcept { return value_; }

 private:
  std::int64_t id_{};
  std::string value_{};

  ORMCXX_INTRUSIVE_TABLE(SecretToken, "secret_tokens",
                         ORMCXX_FIELD(id_, primary_key, auto_increment),
                         ORMCXX_FIELD(value_, not_null, varchar<128>));
};
```

---

## 2. Schema 属性参考

| 属性 / 标签 | 说明 |
|---|---|
| `ormcxx::primary_key` | 声明为主键；多个字段同时标记即为联合主键（顺序即主键参数顺序） |
| `ormcxx::auto_increment` | 自增整型主键；`insert` / `insert_id` 时自动跳过，由数据库生成 |
| `ormcxx::not_null` | 生成 `NOT NULL` 约束 |
| `ormcxx::unique` | 生成 `UNIQUE` 约束 |
| `ormcxx::varchar<N>` | 显式指定 `VARCHAR(N)` 列宽 |
| `ormcxx::default_val<"expr">` | 生成 `DEFAULT expr` 列默认值（如 `"0"`、`"CURRENT_TIMESTAMP"`） |
| `refl::alias<"col_name">` | 自定义数据库列名（宏内简写 `alias<"col_name">`） |
| `refl::skip` | 从建表、插入、更新与查询解码中完全忽略该成员（宏内简写 `skip`） |

---

## 3. C++ ↔ SQL 类型映射表

| C++ 类型 | SQLite3 | DuckDB | MySQL / MariaDB | PostgreSQL |
|---|---|---|---|---|
| `bool` | `INTEGER` | `BOOLEAN` | `BOOLEAN` | `BOOLEAN` |
| `int8_t` / `char` | `INTEGER` | `TINYINT`（无符号 `UTINYINT`） | `TINYINT` | `SMALLINT` |
| `int16_t` / `int32_t` | `INTEGER` | `SMALLINT` / `INTEGER`（无符号 `USMALLINT` / `UINTEGER`） | `SMALLINT` / `INT` | `SMALLINT` / `INTEGER` |
| `int64_t` / `uint64_t` | `INTEGER` | `BIGINT` / `UBIGINT` | `BIGINT` / `BIGINT UNSIGNED` | `BIGINT` |
| `float` / `double` | `REAL` | `REAL` / `DOUBLE` | `FLOAT` / `DOUBLE` | `REAL` / `DOUBLE PRECISION` |
| `std::string` | `TEXT` | `VARCHAR` | `TEXT`（`primary_key`/`unique` 默认 `VARCHAR(255)`） | `TEXT` |
| `std::array<char, N>` | `VARCHAR(N)` | `VARCHAR(N)` | `VARCHAR(N)` | `VARCHAR(N)` |
| `ormcxx::blob` / `std::vector<char>` | `BLOB` | `BLOB` | `BLOB` | `BYTEA` |
| `std::chrono::year_month_day` / `sys_days` | `TEXT` | `DATE` | `DATE` | `DATE` |
| `std::chrono::sys_seconds` / `sys_time<ms/us>` | `TEXT` | `TIMESTAMP` | `DATETIME` / `DATETIME(3)` / `DATETIME(6)` | `TIMESTAMP` |
| `ormcxx::date` / `ormcxx::time` | `TEXT` | `DATE` / `TIME` | `DATE` / `TIME` | `DATE` / `TIME` |
| `ormcxx::datetime` / `ormcxx::timestamp` | `TEXT` | `TIMESTAMP` | `DATETIME` / `TIMESTAMP` | `TIMESTAMP` |
| `ormcxx::decimal<P, S>` | `DECIMAL(P,S)` | `DECIMAL(P,S)` | `DECIMAL(P,S)` | `NUMERIC(P,S)` |
| `enum` / `enum class` | 底层整型 | 底层整型 | 底层整型 | 底层整型 |
| `std::optional<T>` | 允许 `NULL` | 允许 `NULL` | 允许 `NULL` | 允许 `NULL` |

---

## 4. 类型细节与常见边界行为

- **`<chrono>` 原生格式化与解析**：
  - `year_month_day` / `sys_days` 格式化为 `"YYYY-MM-DD"`。
  - `sys_seconds` 格式化为 `"YYYY-MM-DD HH:MM:SS"`；`sys_time<milliseconds>` 与 `sys_time<microseconds>` 包含 `.mmm` / `.uuuuuu` 小数部分（MySQL 建表分别自动映射为 `DATETIME(3)` 与 `DATETIME(6)`，避免写入时小数截断）。
  - 解码支持 `YYYY-MM-DD HH:MM:SS[.fff]`、`YYYY-MM-DDTHH:MM:SS[.fff][Z|+HH[:MM]]` 等常见 ISO 格式，全部基于 `<charconv>` 无异常解析；格式非法时返回 `errc::type_conversion_failed`。
- **`std::optional<T>` 与空字符串**：
  - 非 `optional` 字段读到 SQL `NULL` 时直接返回 `errc::type_conversion_failed`，杜绝静默归零或崩溃。
  - 空字符串 `std::string{""}` 会作为空文本绑定，绝不会被错误当成 SQL `NULL`。
- **SQLite 的 `uint64_t` 范围约束**：
  - SQLite 内部仅支持有符号 64 位整数（`sqlite3_int64`）。若绑定超过 `INT64_MAX` 的 `uint64_t`，`ormcxx` 会明确返回 `errc::bind_failed` 错误而非静默溢出。DuckDB 与 MySQL 支持完整的无符号 64 位范围。
- **文本值包装类型与数值校验**：
  - `ormcxx::date`、`ormcxx::time`、`ormcxx::datetime`、`ormcxx::timestamp` 为文本包装结构体（可通过 `.value` 访问 `std::string` 或 `.view()` 获取 `std::string_view`）。
  - `ormcxx::decimal<P, S>` 在编译期通过 `static_assert` 校验 `Precision > 0` 与 `0 <= Scale <= Precision`，并实现了精确十进制数值语义比较（`==` / `<=>`，正确处理符号、前导/尾部零，例如 `"-0.00" == "0.00"`、`"-10.00" > "-20.00"`、`".5" < "0.51"`）以及 `.is_valid()` 格式校验。
