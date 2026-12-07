# CRUD、链式查询与强类型预编译（Query & CRUD）

本文涵盖日常实体增删改查、主键三件套、编译期类型安全的链式 DSL、流式 `.each()` 与可复用的 `prepare()`。

> **适用场景**：日常业务开发的主力参考——涵盖主键直接查改删（`find`/`patch`/`erase`）、复杂多条件筛选、连表分组聚合、低内存流式 `.each()` 扫描以及热点 SQL 的强类型预编译复用 `prepare()`。完整可运行代码见 [examples/query_dsl_and_prepared.cpp](../examples/query_dsl_and_prepared.cpp)。

---

## 1. 建表与基础 CRUD

以下方法均由 `db<Backend>` 与 `tx<Backend>`（满足 `ormcxx::executor`）共同提供，返回 `ormcxx::result<T>`：

```cpp
db.create_table<User>();         // CREATE TABLE IF NOT EXISTS ...
db.create_table<User>(false);    // CREATE TABLE ...
db.drop_table<User>();           // DROP TABLE IF EXISTS ...

db.insert(user);                 // 单条插入 -> result<std::uint64_t>
db.insert(users_vec);            // 批量插入 (vector 或 span) -> result<std::uint64_t>
auto id = db.insert_id(user);    // 插入并返回自增 ID -> result<std::int64_t>

db.upsert(user);                 // 按主键存在更新 / 不存在插入（支持批量）
db.update(user);                 // 按主键更新全部非主键字段（支持批量）
db.update<&User::age>(user);     // 按主键仅更新指定字段（支持批量）
db.remove(user);                 // 按主键删除（支持批量）
```

> **DuckDB / PostgreSQL 的 `insert_id` 说明**：要求实体声明至少一个 `auto_increment` 列或单一 `primary_key` 列，通过 `INSERT ... RETURNING <pk>` 返回 ID；在 DuckDB 上建表会自动创建对应 `SEQUENCE` 并设置列默认值。

---

## 2. 主键三件套：`find` / `patch` / `erase`

无需先构造“只填了主键的假对象”，可直接按主键值操作实体：

```cpp
using ormcxx::set;

// 1. 按单主键查询（返回 result<std::optional<User>>）
auto user = db.find<User>(42);

// 2. 按单主键部分字段更新（支持 std::nullopt 置 NULL）
auto n = db.patch<User>(42, set<&User::age>(30), set<&User::email>(std::nullopt));

// 3. 按单主键删除
auto del = db.erase<User>(42);

// 联合主键：find / erase 直接按主键顺序列出参数，patch 首参传 std::tuple
auto kv = db.find<SettingKv>(100, "theme");
db.patch<SettingKv>(std::tuple{100, "theme"}, set<&SettingKv::val>("dark"));
db.erase<SettingKv>(100, "theme");
```

主键个数、每个主键参数的类型兼容关系、以及 `set<&T::field>` 是否属于目标表 `T`，均在**编译期 `static_assert` / 约束检查**。

---

## 3. 链式查询 DSL（`col<&T::field>`）

使用编译期变量模板 `ormcxx::col<&T::field>` 构建查询：

```cpp
using ormcxx::col;

// 查询全部 / 首条 / 计数
auto users = db.from<User>()
                 .where(col<&User::age> >= 18 &&
                        col<&User::name>.like("a%") &&
                        col<&User::email>.is_not_null())
                 .order_by<&User::age>(ormcxx::desc)
                 .limit(20)
                 .offset(0)
                 .all();

auto one = db.from<User>().where(col<&User::id> == 1).one();
auto cnt = db.from<User>().where(col<&User::age> >= 18).count();
```

### 支持的谓词与子句

- **比较运算**：`==`、`!=`、`<`、`<=`、`>`、`>=`
- **逻辑组合**：`&&`、`||`、`!`
- **集合与区间**：`.in(range)`、`.not_in(range)`、`.between(low, high)`（支持字面量、`param` 与 `arg<T>`）、`.like(pat)`、`.not_like(pat)`、`.is_null()`、`.is_not_null()`
- **连接**：`.inner_join<Order>(col<&User::id> == col<&Order::user_id>)`、`.left_join<...>(...)`、`.right_join<...>(...)`（`.join` 等价于 `.inner_join`）；对于 `LEFT JOIN` 右侧可能为 `NULL` 的非空列，可使用 `ormcxx::nullable(col<&Order::amount>)` 将投影行字段自动提升为 `std::optional<T>`
- **去重与投影/聚合**：`.distinct()`（`.distinct().count()` 会自动包装去重子查询准确计数）；`ormcxx::select(col<&User::name>, ormcxx::nullable(col<&Order::amount>), ormcxx::count(), ormcxx::sum(col<&Order::amount>), ormcxx::avg(...), ormcxx::min(...), ormcxx::max(...), ormcxx::count_distinct(...))`
- **分组排序**：`.group_by<&User::name>()`（或 `.group_by(col<&User::name>)`）、`.having(...)`、`.order_by<&T::f>(ormcxx::asc / ormcxx::desc)`、`.order_by<&T::a, &T::b>()`、`.order_by(col<&T::a>.desc(), col<&T::b>)`，以及聚合排序（如 `.order_by(ormcxx::sum(col<&Order::amount>).desc(), ormcxx::count().desc())`）
- **单列标量提取**：`.scalar_opt()`（返回 `result<std::optional<T>>`，清晰区分空结果集与 `0`/空串）与 `.scalar()`（如 `db.select(ormcxx::count()).from<Order>().scalar()`，均自动附加 `LIMIT 1`）

### 链式更新与删除

```cpp
db.update<User>()
    .set<&User::age>(25)       // 也支持 .set(col<&User::age>, 25) / .set_null<&User::email>()
    .where(col<&User::name> == "bob")
    .execute();

// 无 WHERE 全表执行需显式调用 execute_all()，防止误操作
db.update<User>().set<&User::age>(20).execute_all();
db.remove<User>().where(col<&User::age> < 18).execute();
db.remove<User>().execute_all();
```

### 离线 SQL 生成

无需真实数据库连接，也可按指定方言生成参数化 SQL 与绑定参数：

```cpp
auto built = ormcxx::from<User>()
                 .where(col<&User::age> >= 18)
                 .to_sql(ormcxx::dialect_kind::postgresql);
// built->sql, built->params
```

---

## 4. 流式行迭代 `.each(...)` 与 `query_each`

逐行解码并回调，避免在 C++ 侧构建整表 `std::vector<RowT>`：

- **SQLite3 / DuckDB / PostgreSQL**：底层均采用逐行/分块原生流式读取（PostgreSQL 使用 `PQsetSingleRowMode`，并在提前停止时安全排空剩余结果集而不中断当前事务），返回 `false` 或错误会立即中止后续读取。
- **MySQL**：默认使用 `mysql_stmt_store_result` 缓冲以兼容常规连接复用；如需大表低内存逐行拉取，可在 `mysql::options` 中设置 `.streaming_fetch = true`。

```cpp
// 1. 返回 void：消费全部行
db.from<User>().each([](User&& u) {
  std::cout << u.name << "\n";
});

// 2. 返回 bool：返回 false 提前中断，底层立即停止继续拉取
db.from<User>().order_by<&User::id>().each([](const User& u) {
  return u.age < 60;
});

// 3. 返回 result<void> / result<bool>：可透传业务错误
db.from<User>().each([](const User&) -> ormcxx::result<bool> {
  return true;
});

// 4. 原始 SQL 流式迭代
db.query_each<std::tuple<std::int64_t, std::string>>(
    "SELECT id, user_name FROM users WHERE age >= ?",
    [](auto&& row) { /* ... */ },
    20);
```

---

## 5. 编译期检查、`arg<T>` 与可复用 `prepare()`

### 编译期防呆校验

- **跨表作用域校验**：在 `where()`、`having()`、`order_by()`、`group_by()`、`inner_join(...).on` 以及 `select(...)` 的终结调用中，若引用了未出现在 `FROM` / `JOIN` 列表中的表列（含聚合与 `nullable(...)` 投影），编译期直接拒绝。
- **参数与空值类型校验**：使用 `ormcxx::arg<T>` 或 `col<&T::f>.param()` 声明延迟参数时，执行参数个数或类型不匹配会在编译期触发 `requires matching_params<...>` 失败；同时非 `std::optional<T>` 列在编译期拒绝接收 `std::optional<...>` 比较或赋值参数，防止隐式丢失空值语义。

### 强类型预编译语句

```cpp
using ormcxx::arg;
using ormcxx::col;

auto q_res = db.prepare(
    db.from<User>()
        .where(col<&User::status> == Status::Active &&
               col<&User::age> >= arg<int>)
        .order_by<&User::id>());

if (q_res) {
  auto& stmt = *q_res;
  auto batch1 = stmt.all(20);
  auto batch2 = stmt.all(30);
  auto single = stmt.one(25);
  stmt.each([](const User& u) { /* ... */ }, 20);
}

// 同样支持 prepared update / remove
auto cmd = db.prepare(
    db.update<User>()
        .set(col<&User::age>, arg<int>)
        .where(col<&User::name> == arg<std::string_view>));
if (cmd) {
  cmd->execute(31, "alice");
}
```

- `prepared_query` / `prepared_command` 为 move-only 对象，内部持有连接存活令牌与会话纪元（session epoch），同时接入 `db.set_query_observer(...)` 耗时观测；当 `db` 提前 `close()`、析构或归还至 `connection_pool` 重置纪元后，旧语句的后续调用均会安全返回 `errc::not_connected` 并正确清理底层资源，杜绝 UAF、泄漏与跨请求误用。

---

## 6. 参数化原始 SQL

```cpp
db.execute("DELETE FROM logs WHERE created_at < ?", cutoff);
auto rows = db.query<std::tuple<std::int64_t, std::string>>(
    "SELECT id, name FROM users WHERE age >= ?", 18);
auto one = db.query_one<std::int64_t>("SELECT COUNT(*) FROM users");
```

- 参数绑定统一使用 `?` 占位符即可：`execute` / `query` / `query_one` / `query_each` 会在目标方言为 PostgreSQL 或 DuckDB 时自动将非引号、非注释中的 `?` 重写为 `$1, $2, ...`（保留 PostgreSQL `jsonb` 操作符 `?|` / `?&` 与 `??` 字面量转义，并正确跳过嵌套 `/* /* ... */ */` 块注释）。
- 也支持在 `std::tuple<EntityA, EntityB>` 中直接嵌套多个实体结构体解码 `JOIN` 原生 SQL。
- 返回的 `ormcxx::error` 包含 `dialect`、`sqlstate` 字段（MySQL / PostgreSQL）以及按方言隔离的语义化判定 helper：`err.is_unique_violation()`、`err.is_serialization_or_deadlock()`、`err.is_connection_error()`。
