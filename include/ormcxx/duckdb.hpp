#pragma once

#if __has_include(<duckdb.h>)
#  include <duckdb.h>
#elif __has_include(<duckdb/duckdb.h>)
#  include <duckdb/duckdb.h>
#else
#  error "DuckDB <duckdb.h> header not found"
#endif

#include <algorithm>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "ormcxx/db.hpp"
#include "ormcxx/dialect.hpp"
#include "ormcxx/error.hpp"
#include "ormcxx/expected.hpp"
#include "ormcxx/types.hpp"

namespace ormcxx {

namespace detail {

struct duckdb_instance {
  duckdb_database handle{nullptr};
};

struct duckdb_conn_holder {
  std::shared_ptr<duckdb_instance> db{};
  duckdb_connection conn{nullptr};

  ~duckdb_conn_holder() {
    if (conn) {
      duckdb_disconnect(&conn);
    }
  }
};

class duckdb_instance_registry {
 private:
  struct registry_state {
    std::mutex mu;
    std::unordered_map<std::string, std::weak_ptr<duckdb_instance>> instances;
  };

  struct config_guard {
    duckdb_config cfg{nullptr};
    ~config_guard() {
      if (cfg) {
        duckdb_destroy_config(&cfg);
      }
    }
  };

  struct raw_db_guard {
    duckdb_database handle{nullptr};
    ~raw_db_guard() {
      if (handle) {
        duckdb_close(&handle);
      }
    }
  };

  [[nodiscard]] static std::shared_ptr<registry_state> shared_state() {
    static auto state = std::make_shared<registry_state>();
    return state;
  }

  [[nodiscard]] static std::string normalize_db_path(std::string_view path) {
    std::error_code ec;
    std::filesystem::path abs = std::filesystem::absolute(std::filesystem::path(path), ec);
    if (ec) {
      return std::filesystem::path(path).lexically_normal().string();
    }
    auto canon = std::filesystem::weakly_canonical(abs, ec);
    if (!ec && !canon.empty()) {
      return canon.lexically_normal().string();
    }
    return abs.lexically_normal().string();
  }

  [[nodiscard]] static std::string make_registry_key(
      std::string_view canonical_path, bool read_only, std::size_t threads,
      std::string_view memory_limit) {
    std::string key(canonical_path);
    key.push_back('|');
    key.push_back(read_only ? 'R' : 'W');
    key.push_back('|');
    key.append(format_number(threads));
    key.push_back('|');
    key.append(memory_limit);
    return key;
  }

  [[nodiscard]] static expected<duckdb_config, error> build_config(
      bool read_only, std::size_t threads, std::string_view memory_limit,
      config_guard& cfg_guard) {
    if (!read_only && threads == 0 && memory_limit.empty()) {
      return duckdb_config{nullptr};
    }
    duckdb_config cfg = nullptr;
    if (duckdb_create_config(&cfg) == DuckDBError || !cfg) {
      return make_error(errc::connection_failed,
                        "duckdb_create_config failed", 0, {}, {},
                        dialect_kind::duckdb);
    }
    cfg_guard.cfg = cfg;
    if (read_only &&
        duckdb_set_config(cfg, "access_mode", "READ_ONLY") == DuckDBError) {
      return make_error(errc::invalid_argument,
                        "failed to set duckdb access_mode = READ_ONLY");
    }
    if (threads > 0) {
      char buf[32];
      auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), threads);
      if (ec != std::errc{}) {
        return make_error(errc::invalid_argument,
                          "invalid duckdb threads count");
      }
      *ptr = '\0';
      if (duckdb_set_config(cfg, "threads", buf) == DuckDBError) {
        return make_error(errc::invalid_argument,
                          "failed to set duckdb threads option");
      }
    }
    if (!memory_limit.empty()) {
      const std::string mem_str(memory_limit);
      if (duckdb_set_config(cfg, "memory_limit", mem_str.c_str()) ==
          DuckDBError) {
        return make_error(errc::invalid_argument,
                          "failed to set duckdb memory_limit option");
      }
    }
    return cfg;
  }

 public:
  static duckdb_instance_registry& get() {
    static duckdb_instance_registry instance;
    return instance;
  }

  [[nodiscard]] expected<std::shared_ptr<duckdb_instance>, error> open(
      std::string_view database, bool read_only = false,
      std::size_t threads = 0, std::string_view memory_limit = {}) {
    if (database == ":memory:") {
      config_guard cfg_guard;
      auto cfg_res = build_config(read_only, threads, memory_limit, cfg_guard);
      if (!cfg_res) {
        return unexpected<error>(std::move(cfg_res).error());
      }
      return open_isolated(nullptr, *cfg_res);
    }

    const std::string canonical = normalize_db_path(database);
    const std::string key =
        make_registry_key(canonical, read_only, threads, memory_limit);
    auto st = shared_state();

    std::scoped_lock lock(st->mu);
    if (auto it = st->instances.find(key); it != st->instances.end()) {
      if (auto existing = it->second.lock()) {
        return existing;
      }
      st->instances.erase(it);
    }

    config_guard cfg_guard;
    auto cfg_res = build_config(read_only, threads, memory_limit, cfg_guard);
    if (!cfg_res) {
      return unexpected<error>(std::move(cfg_res).error());
    }

    duckdb_database raw = nullptr;
    char* errmsg = nullptr;
    if (duckdb_open_ext(canonical.c_str(), &raw, *cfg_res, &errmsg) ==
        DuckDBError) {
      std::string msg = errmsg ? std::string(errmsg) : "duckdb_open_ext failed";
      if (errmsg) {
        duckdb_free(errmsg);
      }
      if (raw) {
        duckdb_close(&raw);
      }
      return make_error(errc::connection_failed, std::move(msg), 0, {}, {},
                        dialect_kind::duckdb);
    }

    raw_db_guard guard{raw};
    auto deleter = [st, key](duckdb_instance* ptr) noexcept {
      duckdb_database handle_to_close = nullptr;
      if (ptr) {
        handle_to_close = ptr->handle;
        ptr->handle = nullptr;
      }
      {
        std::scoped_lock lk(st->mu);
        auto it = st->instances.find(key);
        if (it != st->instances.end() && it->second.expired()) {
          st->instances.erase(it);
        }
      }
      if (handle_to_close) {
        duckdb_close(&handle_to_close);
      }
      delete ptr;
    };
    std::shared_ptr<duckdb_instance> inst(new duckdb_instance{raw},
                                          std::move(deleter));
    guard.handle = nullptr;
    st->instances.insert_or_assign(key, inst);
    return inst;
  }

  [[nodiscard]] static expected<std::shared_ptr<duckdb_instance>, error>
  open_isolated(const char* path, duckdb_config cfg = nullptr) {
    duckdb_database raw = nullptr;
    char* errmsg = nullptr;
    if (duckdb_open_ext(path, &raw, cfg, &errmsg) == DuckDBError) {
      std::string msg = errmsg ? std::string(errmsg) : "duckdb_open_ext failed";
      if (errmsg) {
        duckdb_free(errmsg);
      }
      if (raw) {
        duckdb_close(&raw);
      }
      return make_error(errc::connection_failed, std::move(msg), 0, {}, {},
                        dialect_kind::duckdb);
    }
    raw_db_guard guard{raw};
    auto deleter = [](duckdb_instance* ptr) noexcept {
      if (ptr && ptr->handle) {
        duckdb_close(&ptr->handle);
      }
      delete ptr;
    };
    std::shared_ptr<duckdb_instance> inst(new duckdb_instance{raw},
                                          std::move(deleter));
    guard.handle = nullptr;
    return inst;
  }
};

template <typename T>
[[nodiscard]] inline const T* chunk_col_data(void* raw) noexcept {
  return static_cast<const T*>(raw);
}

[[nodiscard]] inline std::string format_uint128(std::uint64_t hi,
                                                 std::uint64_t lo) {
  if (hi == 0 && lo == 0) {
    return "0";
  }
  std::string rev;
  rev.reserve(40);
  while (hi != 0 || lo != 0) {
    const std::uint64_t q_hi = hi / 10;
    const std::uint64_t r_hi = hi % 10;

    // Combine remainder (r_hi < 10) * 2^64 + lo in two 32-bit limbs.
    const std::uint64_t mid = (r_hi << 32) | (lo >> 32);
    const std::uint64_t q_mid = mid / 10;
    const std::uint64_t r_mid = mid % 10;
    const std::uint64_t low = (r_mid << 32) | (lo & 0xFFFFFFFFULL);
    const std::uint64_t q_low = low / 10;
    const std::uint64_t rem = low % 10;

    rev.push_back(static_cast<char>('0' + rem));
    hi = q_hi;
    lo = (q_mid << 32) | q_low;
  }
  return std::string(rev.rbegin(), rev.rend());
}

[[nodiscard]] inline std::string format_hugeint(duckdb_hugeint v) {
  if (v.upper == 0 && v.lower == 0) {
    return "0";
  }
  const bool neg = (v.upper < 0);
  std::uint64_t hi = static_cast<std::uint64_t>(v.upper);
  std::uint64_t lo = v.lower;
  if (neg) {
    lo = (~lo) + 1;
    hi = (~hi) + (lo == 0 ? std::uint64_t{1} : std::uint64_t{0});
  }
  std::string digits = format_uint128(hi, lo);
  if (neg) {
    digits.insert(digits.begin(), '-');
  }
  return digits;
}

[[nodiscard]] inline std::string format_uhugeint(duckdb_uhugeint v) {
  return format_uint128(v.upper, v.lower);
}

[[nodiscard]] inline std::string format_decimal_hugeint(duckdb_hugeint v,
                                                        std::uint8_t scale) {
  const bool neg = (v.upper < 0);
  std::uint64_t hi = static_cast<std::uint64_t>(v.upper);
  std::uint64_t lo = v.lower;
  if (neg) {
    lo = (~lo) + 1;
    hi = (~hi) + (lo == 0 ? std::uint64_t{1} : std::uint64_t{0});
  }
  std::string digits = format_uint128(hi, lo);
  if (scale == 0) {
    if (neg && digits != "0") {
      digits.insert(digits.begin(), '-');
    }
    return digits;
  }

  std::string out;
  if (neg && digits != "0") {
    out.push_back('-');
  }
  if (digits.size() <= scale) {
    out.append("0.");
    out.append(scale - digits.size(), '0');
    out.append(digits);
  }
  else {
    const std::size_t split = digits.size() - scale;
    out.append(digits, 0, split);
    out.push_back('.');
    out.append(digits, split, scale);
  }
  return out;
}

template <typename SignedInt>
[[nodiscard]] constexpr duckdb_hugeint to_hugeint(SignedInt v) noexcept {
  duckdb_hugeint out{};
  out.lower = static_cast<std::uint64_t>(static_cast<std::int64_t>(v));
  out.upper = (v < 0) ? -1 : 0;
  return out;
}

[[nodiscard]] inline expected<std::int64_t, error> hugeint_to_i64(
    duckdb_hugeint v) {
  if (v.upper == 0 &&
      v.lower <=
          static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
    return static_cast<std::int64_t>(v.lower);
  }
  if (v.upper == -1 &&
      v.lower >=
          static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::min)())) {
    return static_cast<std::int64_t>(v.lower);
  }
  return make_error(errc::type_conversion_failed,
                    "DuckDB HUGEINT value out of int64 range");
}

[[nodiscard]] inline expected<std::uint64_t, error> hugeint_to_u64(
    duckdb_hugeint v) {
  if (v.upper == 0) {
    return v.lower;
  }
  return make_error(errc::type_conversion_failed,
                    "DuckDB HUGEINT value out of uint64 range");
}

[[nodiscard]] inline expected<std::int64_t, error> uhugeint_to_i64(
    duckdb_uhugeint v) {
  if (v.upper == 0 &&
      v.lower <=
          static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
    return static_cast<std::int64_t>(v.lower);
  }
  return make_error(errc::type_conversion_failed,
                    "DuckDB UHUGEINT value out of int64 range");
}

[[nodiscard]] inline expected<std::uint64_t, error> uhugeint_to_u64(
    duckdb_uhugeint v) {
  if (v.upper == 0) {
    return v.lower;
  }
  return make_error(errc::type_conversion_failed,
                    "DuckDB UHUGEINT value out of uint64 range");
}

[[nodiscard]] inline std::string format_duckdb_date(duckdb_date d) {
  const duckdb_date_struct ds = duckdb_from_date(d);
  char buf[32];
  const int n = std::snprintf(
      buf, sizeof(buf), "%04d-%02u-%02u", static_cast<int>(ds.year),
      static_cast<unsigned>(ds.month), static_cast<unsigned>(ds.day));
  if (n <= 0) {
    return std::string{};
  }
  const std::size_t len = (std::min)(static_cast<std::size_t>(n), sizeof(buf) - 1);
  return std::string(buf, len);
}

[[nodiscard]] inline std::string format_duckdb_time(duckdb_time t) {
  const duckdb_time_struct ts = duckdb_from_time(t);
  char buf[32];
  int n = 0;
  if (ts.micros == 0) {
    n = std::snprintf(buf, sizeof(buf), "%02u:%02u:%02u",
                      static_cast<unsigned>(ts.hour),
                      static_cast<unsigned>(ts.min),
                      static_cast<unsigned>(ts.sec));
  }
  else {
    n = std::snprintf(buf, sizeof(buf), "%02u:%02u:%02u.%06d",
                      static_cast<unsigned>(ts.hour),
                      static_cast<unsigned>(ts.min),
                      static_cast<unsigned>(ts.sec),
                      static_cast<int>(ts.micros));
  }
  if (n <= 0) {
    return std::string{};
  }
  const std::size_t len = (std::min)(static_cast<std::size_t>(n), sizeof(buf) - 1);
  return std::string(buf, len);
}

[[nodiscard]] inline std::string format_duckdb_timestamp(duckdb_timestamp tp) {
  const duckdb_timestamp_struct ts = duckdb_from_timestamp(tp);
  char buf[64];
  int n = 0;
  if (ts.time.micros == 0) {
    n = std::snprintf(
        buf, sizeof(buf), "%04d-%02u-%02u %02u:%02u:%02u",
        static_cast<int>(ts.date.year), static_cast<unsigned>(ts.date.month),
        static_cast<unsigned>(ts.date.day),
        static_cast<unsigned>(ts.time.hour),
        static_cast<unsigned>(ts.time.min), static_cast<unsigned>(ts.time.sec));
  }
  else {
    n = std::snprintf(
        buf, sizeof(buf), "%04d-%02u-%02u %02u:%02u:%02u.%06d",
        static_cast<int>(ts.date.year), static_cast<unsigned>(ts.date.month),
        static_cast<unsigned>(ts.date.day),
        static_cast<unsigned>(ts.time.hour),
        static_cast<unsigned>(ts.time.min), static_cast<unsigned>(ts.time.sec),
        static_cast<int>(ts.time.micros));
  }
  if (n <= 0) {
    return std::string{};
  }
  const std::size_t len = (std::min)(static_cast<std::size_t>(n), sizeof(buf) - 1);
  return std::string(buf, len);
}

[[nodiscard]] inline std::string_view string_t_view(
    duckdb_string_t& s) noexcept {
  const std::uint32_t len = duckdb_string_t_length(s);
  if (len == 0) {
    return {};
  }
  const char* ptr = duckdb_string_t_data(&s);
  if (!ptr) {
    return {};
  }
  return std::string_view(ptr, static_cast<std::size_t>(len));
}

class duckdb_row_reader {
 public:
  explicit duckdb_row_reader(duckdb_data_chunk chunk)
      : col_count_(static_cast<std::size_t>(
            duckdb_data_chunk_get_column_count(chunk))) {
    cols_.reserve(col_count_);
    for (std::size_t c = 0; c < col_count_; ++c) {
      duckdb_vector vec =
          duckdb_data_chunk_get_vector(chunk, static_cast<idx_t>(c));
      column_meta col;
      col.validity = duckdb_vector_get_validity(vec);
      col.data = duckdb_vector_get_data(vec);
      duckdb_logical_type ltype = duckdb_vector_get_column_type(vec);
      logical_type_guard guard{ltype};
      col.type_id = duckdb_get_type_id(ltype);
      if (col.type_id == DUCKDB_TYPE_DECIMAL) {
        col.decimal_scale = duckdb_decimal_scale(ltype);
        col.decimal_internal = duckdb_decimal_internal_type(ltype);
      }
      cols_.push_back(col);
    }
  }

  void set_row(idx_t row) noexcept { row_ = row; }

  [[nodiscard]] std::size_t column_count() const noexcept { return col_count_; }

  [[nodiscard]] bool is_null(std::size_t col) const noexcept {
    if (col >= col_count_) {
      return true;
    }
    const auto& cm = cols_[col];
    return cm.validity != nullptr &&
           !duckdb_validity_row_is_valid(cm.validity, row_);
  }

  [[nodiscard]] expected<bool, error> get_bool(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& cm = cols_[col];
    switch (cm.type_id) {
      case DUCKDB_TYPE_BOOLEAN:
        return chunk_col_data<bool>(cm.data)[row_];
      case DUCKDB_TYPE_TINYINT:
      case DUCKDB_TYPE_SMALLINT:
      case DUCKDB_TYPE_INTEGER:
      case DUCKDB_TYPE_BIGINT: {
        auto v = get_i64(col);
        if (!v) {
          return unexpected<error>(std::move(v).error());
        }
        return *v != 0;
      }
      case DUCKDB_TYPE_HUGEINT: {
        const auto v = chunk_col_data<duckdb_hugeint>(cm.data)[row_];
        return v.upper != 0 || v.lower != 0;
      }
      case DUCKDB_TYPE_UTINYINT:
      case DUCKDB_TYPE_USMALLINT:
      case DUCKDB_TYPE_UINTEGER:
      case DUCKDB_TYPE_UBIGINT: {
        auto v = get_u64(col);
        if (!v) {
          return unexpected<error>(std::move(v).error());
        }
        return *v != 0;
      }
      case DUCKDB_TYPE_UHUGEINT: {
        const auto v = chunk_col_data<duckdb_uhugeint>(cm.data)[row_];
        return v.upper != 0 || v.lower != 0;
      }
      case DUCKDB_TYPE_FLOAT:
        return chunk_col_data<float>(cm.data)[row_] != 0.0f;
      case DUCKDB_TYPE_DOUBLE:
        return chunk_col_data<double>(cm.data)[row_] != 0.0;
      case DUCKDB_TYPE_VARCHAR: {
        duckdb_string_t s = chunk_col_data<duckdb_string_t>(cm.data)[row_];
        const auto sv = string_t_view(s);
        if (sv == "1" || sv == "true" || sv == "TRUE" || sv == "t" ||
            sv == "T") {
          return true;
        }
        if (sv == "0" || sv == "false" || sv == "FALSE" || sv == "f" ||
            sv == "F") {
          return false;
        }
        return make_error(errc::type_conversion_failed,
                          "cannot convert DuckDB text to bool");
      }
      default:
        return make_error(errc::type_conversion_failed,
                          "cannot convert DuckDB column to bool");
    }
  }

  [[nodiscard]] expected<std::int64_t, error> get_i64(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& cm = cols_[col];
    switch (cm.type_id) {
      case DUCKDB_TYPE_BOOLEAN:
        return chunk_col_data<bool>(cm.data)[row_] ? std::int64_t{1}
                                                   : std::int64_t{0};
      case DUCKDB_TYPE_TINYINT:
        return static_cast<std::int64_t>(
            chunk_col_data<std::int8_t>(cm.data)[row_]);
      case DUCKDB_TYPE_SMALLINT:
        return static_cast<std::int64_t>(
            chunk_col_data<std::int16_t>(cm.data)[row_]);
      case DUCKDB_TYPE_INTEGER:
        return static_cast<std::int64_t>(
            chunk_col_data<std::int32_t>(cm.data)[row_]);
      case DUCKDB_TYPE_BIGINT:
        return chunk_col_data<std::int64_t>(cm.data)[row_];
      case DUCKDB_TYPE_UTINYINT:
        return static_cast<std::int64_t>(
            chunk_col_data<std::uint8_t>(cm.data)[row_]);
      case DUCKDB_TYPE_USMALLINT:
        return static_cast<std::int64_t>(
            chunk_col_data<std::uint16_t>(cm.data)[row_]);
      case DUCKDB_TYPE_UINTEGER:
        return static_cast<std::int64_t>(
            chunk_col_data<std::uint32_t>(cm.data)[row_]);
      case DUCKDB_TYPE_UBIGINT: {
        const auto v = chunk_col_data<std::uint64_t>(cm.data)[row_];
        if (v > static_cast<std::uint64_t>(
                    (std::numeric_limits<std::int64_t>::max)())) {
          return make_error(errc::type_conversion_failed,
                            "DuckDB UBIGINT value exceeds int64 range");
        }
        return static_cast<std::int64_t>(v);
      }
      case DUCKDB_TYPE_HUGEINT:
        return hugeint_to_i64(chunk_col_data<duckdb_hugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_UHUGEINT:
        return uhugeint_to_i64(chunk_col_data<duckdb_uhugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_VARCHAR: {
        duckdb_string_t s = chunk_col_data<duckdb_string_t>(cm.data)[row_];
        return parse_strict_number<std::int64_t>(
            string_t_view(s), "cannot convert DuckDB text to int64");
      }
      default:
        return make_error(errc::type_conversion_failed,
                          "cannot convert DuckDB column to int64");
    }
  }

  [[nodiscard]] expected<std::uint64_t, error> get_u64(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& cm = cols_[col];
    switch (cm.type_id) {
      case DUCKDB_TYPE_BOOLEAN:
        return chunk_col_data<bool>(cm.data)[row_] ? std::uint64_t{1}
                                                   : std::uint64_t{0};
      case DUCKDB_TYPE_UTINYINT:
        return static_cast<std::uint64_t>(
            chunk_col_data<std::uint8_t>(cm.data)[row_]);
      case DUCKDB_TYPE_USMALLINT:
        return static_cast<std::uint64_t>(
            chunk_col_data<std::uint16_t>(cm.data)[row_]);
      case DUCKDB_TYPE_UINTEGER:
        return static_cast<std::uint64_t>(
            chunk_col_data<std::uint32_t>(cm.data)[row_]);
      case DUCKDB_TYPE_UBIGINT:
        return chunk_col_data<std::uint64_t>(cm.data)[row_];
      case DUCKDB_TYPE_TINYINT:
      case DUCKDB_TYPE_SMALLINT:
      case DUCKDB_TYPE_INTEGER:
      case DUCKDB_TYPE_BIGINT: {
        auto v = get_i64(col);
        if (!v) {
          return unexpected<error>(std::move(v).error());
        }
        if (*v < 0) {
          return make_error(errc::type_conversion_failed,
                            "negative DuckDB integer cannot convert to uint64");
        }
        return static_cast<std::uint64_t>(*v);
      }
      case DUCKDB_TYPE_HUGEINT:
        return hugeint_to_u64(chunk_col_data<duckdb_hugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_UHUGEINT:
        return uhugeint_to_u64(chunk_col_data<duckdb_uhugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_VARCHAR: {
        duckdb_string_t s = chunk_col_data<duckdb_string_t>(cm.data)[row_];
        return parse_strict_number<std::uint64_t>(
            string_t_view(s), "cannot convert DuckDB text to uint64");
      }
      default:
        return make_error(errc::type_conversion_failed,
                          "cannot convert DuckDB column to uint64");
    }
  }

  [[nodiscard]] expected<double, error> get_double(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& cm = cols_[col];
    switch (cm.type_id) {
      case DUCKDB_TYPE_FLOAT:
        return static_cast<double>(chunk_col_data<float>(cm.data)[row_]);
      case DUCKDB_TYPE_DOUBLE:
        return chunk_col_data<double>(cm.data)[row_];
      case DUCKDB_TYPE_TINYINT:
      case DUCKDB_TYPE_SMALLINT:
      case DUCKDB_TYPE_INTEGER:
      case DUCKDB_TYPE_BIGINT: {
        auto v = get_i64(col);
        if (!v) {
          return unexpected<error>(std::move(v).error());
        }
        return static_cast<double>(*v);
      }
      case DUCKDB_TYPE_UTINYINT:
      case DUCKDB_TYPE_USMALLINT:
      case DUCKDB_TYPE_UINTEGER:
      case DUCKDB_TYPE_UBIGINT: {
        auto v = get_u64(col);
        if (!v) {
          return unexpected<error>(std::move(v).error());
        }
        return static_cast<double>(*v);
      }
      case DUCKDB_TYPE_HUGEINT:
        return duckdb_hugeint_to_double(
            chunk_col_data<duckdb_hugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_UHUGEINT:
        return duckdb_uhugeint_to_double(
            chunk_col_data<duckdb_uhugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_DECIMAL: {
        const duckdb_hugeint scaled = decimal_raw_hugeint(cm);
        const double num = duckdb_hugeint_to_double(scaled);
        return cm.decimal_scale == 0
                   ? num
                   : num / std::pow(10.0, static_cast<double>(cm.decimal_scale));
      }
      case DUCKDB_TYPE_VARCHAR: {
        duckdb_string_t s = chunk_col_data<duckdb_string_t>(cm.data)[row_];
        return parse_strict_number<double>(
            string_t_view(s), "cannot convert DuckDB text to double");
      }
      default:
        return make_error(errc::type_conversion_failed,
                          "cannot convert DuckDB column to double");
    }
  }

  [[nodiscard]] expected<std::string, error> get_string(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& cm = cols_[col];
    switch (cm.type_id) {
      case DUCKDB_TYPE_VARCHAR:
      case DUCKDB_TYPE_BLOB: {
        duckdb_string_t s = chunk_col_data<duckdb_string_t>(cm.data)[row_];
        const auto sv = string_t_view(s);
        return std::string(sv.data(), sv.size());
      }
      case DUCKDB_TYPE_BOOLEAN:
        return std::string(
            chunk_col_data<bool>(cm.data)[row_] ? "true" : "false");
      case DUCKDB_TYPE_TINYINT:
      case DUCKDB_TYPE_SMALLINT:
      case DUCKDB_TYPE_INTEGER:
      case DUCKDB_TYPE_BIGINT: {
        auto v = get_i64(col);
        if (!v) {
          return unexpected<error>(std::move(v).error());
        }
        return format_number(*v);
      }
      case DUCKDB_TYPE_UTINYINT:
      case DUCKDB_TYPE_USMALLINT:
      case DUCKDB_TYPE_UINTEGER:
      case DUCKDB_TYPE_UBIGINT: {
        auto v = get_u64(col);
        if (!v) {
          return unexpected<error>(std::move(v).error());
        }
        return format_number(*v);
      }
      case DUCKDB_TYPE_HUGEINT:
        return format_hugeint(chunk_col_data<duckdb_hugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_UHUGEINT:
        return format_uhugeint(chunk_col_data<duckdb_uhugeint>(cm.data)[row_]);
      case DUCKDB_TYPE_FLOAT:
        return format_number(
            static_cast<double>(chunk_col_data<float>(cm.data)[row_]));
      case DUCKDB_TYPE_DOUBLE:
        return format_number(chunk_col_data<double>(cm.data)[row_]);
      case DUCKDB_TYPE_DECIMAL:
        return format_decimal_hugeint(decimal_raw_hugeint(cm),
                                      cm.decimal_scale);
      case DUCKDB_TYPE_DATE:
        return format_duckdb_date(chunk_col_data<duckdb_date>(cm.data)[row_]);
      case DUCKDB_TYPE_TIME:
        return format_duckdb_time(chunk_col_data<duckdb_time>(cm.data)[row_]);
      case DUCKDB_TYPE_TIMESTAMP:
      case DUCKDB_TYPE_TIMESTAMP_TZ:
        return format_duckdb_timestamp(
            chunk_col_data<duckdb_timestamp>(cm.data)[row_]);
      case DUCKDB_TYPE_TIMESTAMP_S: {
        const auto sec = chunk_col_data<std::int64_t>(cm.data)[row_];
        constexpr std::int64_t max_sec =
            (std::numeric_limits<std::int64_t>::max)() / 1000000LL;
        constexpr std::int64_t min_sec =
            (std::numeric_limits<std::int64_t>::min)() / 1000000LL;
        if (sec > max_sec || sec < min_sec) {
          return make_error(errc::type_conversion_failed,
                            "DuckDB TIMESTAMP_S value overflows microseconds",
                            0, {}, {}, dialect_kind::duckdb);
        }
        return format_duckdb_timestamp(duckdb_timestamp{sec * 1000000LL});
      }
      case DUCKDB_TYPE_TIMESTAMP_MS: {
        const auto ms = chunk_col_data<std::int64_t>(cm.data)[row_];
        constexpr std::int64_t max_ms =
            (std::numeric_limits<std::int64_t>::max)() / 1000LL;
        constexpr std::int64_t min_ms =
            (std::numeric_limits<std::int64_t>::min)() / 1000LL;
        if (ms > max_ms || ms < min_ms) {
          return make_error(errc::type_conversion_failed,
                            "DuckDB TIMESTAMP_MS value overflows microseconds",
                            0, {}, {}, dialect_kind::duckdb);
        }
        return format_duckdb_timestamp(duckdb_timestamp{ms * 1000LL});
      }
      case DUCKDB_TYPE_TIMESTAMP_NS: {
        const auto ns = chunk_col_data<std::int64_t>(cm.data)[row_];
        const auto us = (ns >= 0) ? (ns / 1000LL) : ((ns - 999LL) / 1000LL);
        return format_duckdb_timestamp(duckdb_timestamp{us});
      }
      default:
        return make_error(errc::type_conversion_failed,
                          "cannot convert DuckDB column to string");
    }
  }

  [[nodiscard]] expected<blob, error> get_blob(std::size_t col) const {
    if (col >= col_count_) {
      return make_error(errc::fetch_failed, "column index out of range");
    }
    const auto& cm = cols_[col];
    if (cm.type_id != DUCKDB_TYPE_BLOB && cm.type_id != DUCKDB_TYPE_VARCHAR) {
      return make_error(errc::type_conversion_failed,
                        "cannot convert non-blob DuckDB column to blob");
    }
    duckdb_string_t s = chunk_col_data<duckdb_string_t>(cm.data)[row_];
    const auto sv = string_t_view(s);
    blob out(sv.size());
    for (std::size_t i = 0; i < sv.size(); ++i) {
      out[i] = static_cast<std::byte>(sv[i]);
    }
    return out;
  }

 private:
  struct logical_type_guard {
    duckdb_logical_type handle{nullptr};
    ~logical_type_guard() {
      if (handle) {
        duckdb_destroy_logical_type(&handle);
      }
    }
  };

  struct column_meta {
    uint64_t* validity{nullptr};
    void* data{nullptr};
    duckdb_type type_id{DUCKDB_TYPE_INVALID};
    duckdb_type decimal_internal{DUCKDB_TYPE_INVALID};
    std::uint8_t decimal_scale{0};
  };

  [[nodiscard]] duckdb_hugeint decimal_raw_hugeint(
      const column_meta& cm) const noexcept {
    switch (cm.decimal_internal) {
      case DUCKDB_TYPE_SMALLINT:
        return to_hugeint(chunk_col_data<std::int16_t>(cm.data)[row_]);
      case DUCKDB_TYPE_INTEGER:
        return to_hugeint(chunk_col_data<std::int32_t>(cm.data)[row_]);
      case DUCKDB_TYPE_BIGINT:
        return to_hugeint(chunk_col_data<std::int64_t>(cm.data)[row_]);
      case DUCKDB_TYPE_HUGEINT:
        return chunk_col_data<duckdb_hugeint>(cm.data)[row_];
      default:
        return duckdb_hugeint{0, 0};
    }
  }

  std::size_t col_count_{0};
  idx_t row_{0};
  std::vector<column_meta> cols_{};
};

}  // namespace detail

struct duckdb_options {
  std::string path{":memory:"};
  bool read_only{false};
  std::size_t threads{0};
  std::string memory_limit{};
};

class duckdb {
 public:
  static constexpr dialect_kind dialect_v = dialect_kind::duckdb;

  using options = duckdb_options;

  class prepared_statement {
   public:
    prepared_statement(const prepared_statement&) = delete;
    prepared_statement& operator=(const prepared_statement&) = delete;

    prepared_statement(prepared_statement&& other) noexcept
        : holder_(std::move(other.holder_)),
          alive_(std::move(other.alive_)),
          stmt_(std::exchange(other.stmt_, nullptr)),
          sql_(std::move(other.sql_)) {}

    prepared_statement& operator=(prepared_statement&& other) noexcept {
      if (this != &other) {
        destroy();
        holder_ = std::move(other.holder_);
        alive_ = std::move(other.alive_);
        stmt_ = std::exchange(other.stmt_, nullptr);
        sql_ = std::move(other.sql_);
      }
      return *this;
    }

    ~prepared_statement() { destroy(); }

    [[nodiscard]] result<std::uint64_t> execute(
        std::span<const sql_value> params) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "duckdb prepared statement is no longer active");
      }
      if (duckdb_clear_bindings(stmt_) == DuckDBError) {
        return make_error(errc::bind_failed, "duckdb_clear_bindings failed", 0,
                          sql_);
      }
      return duckdb::exec_prepared_once(stmt_, params, sql_);
    }

    template <typename RowCallback>
    [[nodiscard]] result<void> query_rows(std::span<const sql_value> params,
                                          RowCallback&& on_row) {
      if (!is_usable()) {
        return make_error(errc::not_connected,
                          "duckdb prepared statement is no longer active");
      }
      if (duckdb_clear_bindings(stmt_) == DuckDBError) {
        return make_error(errc::bind_failed, "duckdb_clear_bindings failed", 0,
                          sql_);
      }
      return duckdb::query_prepared_rows(stmt_, params, sql_,
                                         std::forward<RowCallback>(on_row));
    }

   private:
    friend class duckdb;

    prepared_statement(std::shared_ptr<detail::duckdb_conn_holder> holder,
                       std::shared_ptr<bool> alive,
                       duckdb_prepared_statement stmt,
                       std::string sql) noexcept
        : holder_(std::move(holder)),
          alive_(std::move(alive)),
          stmt_(stmt),
          sql_(std::move(sql)) {}

    [[nodiscard]] bool is_usable() const noexcept {
      return stmt_ != nullptr && holder_ && holder_->conn != nullptr &&
             alive_ && *alive_;
    }

    void destroy() noexcept {
      if (stmt_) {
        duckdb_destroy_prepare(&stmt_);
        stmt_ = nullptr;
      }
      holder_.reset();
      alive_.reset();
    }

    std::shared_ptr<detail::duckdb_conn_holder> holder_{};
    std::shared_ptr<bool> alive_{};
    duckdb_prepared_statement stmt_{nullptr};
    std::string sql_{};
  };

  template <typename Self = duckdb>
  [[nodiscard]] static result<db<Self>> open(const options& opts = {}) {
    return db<Self>::open(opts);
  }

  template <typename Path, typename Self = duckdb>
    requires std::convertible_to<Path, std::string_view>
  [[nodiscard]] static result<db<Self>> open(const Path& path) {
    options opts;
    opts.path = std::string(path);
    return db<Self>::open(opts);
  }

  template <typename Self = duckdb>
  [[nodiscard]] static result<db<Self>> open_shared(const db<Self>& other) {
    if (!other.is_open()) {
      return make_error(errc::not_connected,
                        "source duckdb connection is not open");
    }
    Self b;
    auto r = b.open_shared_from(other.backend());
    if (!r) {
      return unexpected<error>(std::move(r).error());
    }
    return db<Self>(std::move(b));
  }

  duckdb() = default;

  ~duckdb() { close(); }

  duckdb(const duckdb&) = delete;
  duckdb& operator=(const duckdb&) = delete;

  duckdb(duckdb&& other) noexcept
      : holder_(std::move(other.holder_)),
        alive_(std::move(other.alive_)),
        in_tx_(std::exchange(other.in_tx_, false)) {}

  duckdb& operator=(duckdb&& other) noexcept {
    if (this != &other) {
      close();
      holder_ = std::move(other.holder_);
      alive_ = std::move(other.alive_);
      in_tx_ = std::exchange(other.in_tx_, false);
    }
    return *this;
  }

  [[nodiscard]] result<void> open_backend(const options& opts) {
    if (opts.path.empty()) {
      return make_error(errc::invalid_argument,
                        "duckdb database path cannot be empty");
    }
    close();

    auto inst_res = detail::duckdb_instance_registry::get().open(
        opts.path, opts.read_only, opts.threads, opts.memory_limit);
    if (!inst_res) {
      return unexpected<error>(std::move(inst_res).error());
    }

    return attach_instance(std::move(*inst_res));
  }

  void close() noexcept {
    if (alive_) {
      *alive_ = false;
      alive_.reset();
    }
    holder_.reset();
    in_tx_ = false;
  }

  void reset_prepared_epoch() {
    if (alive_) {
      *alive_ = false;
      alive_ = std::make_shared<bool>(true);
    }
  }

  [[nodiscard]] bool is_open() const noexcept {
    return holder_ != nullptr && holder_->conn != nullptr &&
           holder_->db != nullptr;
  }

  [[nodiscard]] bool in_transaction() const noexcept {
    return is_open() && in_tx_;
  }

  [[nodiscard]] result<void> ping() {
    if (!is_open()) {
      return make_error(errc::not_connected, "duckdb connection is not open");
    }
    duckdb_result res{};
    result_guard guard{&res};
    if (duckdb_query(conn_handle(), "SELECT 1", &res) == DuckDBError) {
      return make_result_error(&res, errc::backend_error, "SELECT 1");
    }
    return {};
  }

  [[nodiscard]] result<void> begin() {
    return exec_tx("BEGIN TRANSACTION", true);
  }

  [[nodiscard]] result<void> commit() { return exec_tx("COMMIT", false); }

  [[nodiscard]] result<void> rollback() { return exec_tx("ROLLBACK", false); }

  [[nodiscard]] result<prepared_statement> prepare(std::string_view sql) {
    if (!is_open()) {
      return make_error(errc::not_connected, "duckdb connection is not open");
    }
    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    return prepared_statement(holder_, alive_, *stmt_res, std::string(sql));
  }

  [[nodiscard]] result<std::uint64_t> execute(
      std::string_view sql, std::span<const sql_value> params) {
    if (!is_open()) {
      return make_error(errc::not_connected, "duckdb connection is not open");
    }

    if (params.empty()) {
      const std::string sql_str(sql);
      duckdb_result res{};
      result_guard guard{&res};
      if (duckdb_query(conn_handle(), sql_str.c_str(), &res) == DuckDBError) {
        return make_result_error(&res, errc::execute_failed, sql);
      }
      return static_cast<std::uint64_t>(duckdb_rows_changed(&res));
    }

    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard sguard{*stmt_res};
    return exec_prepared_once(*stmt_res, params, sql);
  }

  [[nodiscard]] result<std::int64_t> execute_insert_id(
      std::string_view sql, std::span<const sql_value> params) {
    if (!is_open()) {
      return make_error(errc::not_connected, "duckdb connection is not open");
    }

    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard sguard{*stmt_res};

    auto bind_res = bind_params(*stmt_res, params, sql);
    if (!bind_res) {
      return unexpected<error>(std::move(bind_res).error());
    }

    duckdb_result res{};
    result_guard rguard{&res};
    if (duckdb_execute_prepared(*stmt_res, &res) == DuckDBError) {
      return make_result_error(&res, errc::execute_failed, sql);
    }

    while (true) {
      duckdb_data_chunk chunk = duckdb_fetch_chunk(res);
      if (!chunk) {
        return make_error(errc::fetch_failed,
                          "DuckDB RETURNING returned no row", 0,
                          std::string(sql));
      }
      chunk_guard cguard{chunk};
      if (duckdb_data_chunk_get_size(chunk) == 0) {
        continue;
      }
      detail::duckdb_row_reader reader(chunk);
      reader.set_row(0);
      if (reader.column_count() == 0 || reader.is_null(0)) {
        return make_error(errc::fetch_failed,
                          "DuckDB RETURNING returned NULL id", 0,
                          std::string(sql));
      }
      return reader.get_i64(0);
    }
  }

  [[nodiscard]] result<std::uint64_t> execute_batch(
      std::string_view sql,
      std::span<const std::vector<sql_value>> batch_params) {
    if (!is_open()) {
      return make_error(errc::not_connected, "duckdb connection is not open");
    }
    if (batch_params.empty()) {
      return std::uint64_t{0};
    }

    const bool started_tx = !in_tx_;
    if (started_tx) {
      auto br = begin();
      if (!br) {
        return unexpected<error>(std::move(br).error());
      }
    }

    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      if (started_tx) {
        (void)rollback();
      }
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard sguard{*stmt_res};

    std::uint64_t total_changes = 0;
    for (const auto& row_params : batch_params) {
      if (duckdb_clear_bindings(*stmt_res) == DuckDBError) {
        if (started_tx) {
          (void)rollback();
        }
        return make_error(errc::bind_failed,
                          "duckdb_clear_bindings failed during batch execution",
                          0, std::string(sql));
      }
      auto exec_res = exec_prepared_once(*stmt_res, row_params, sql);
      if (!exec_res) {
        if (started_tx) {
          (void)rollback();
        }
        return exec_res;
      }
      total_changes += *exec_res;
    }

    if (started_tx) {
      auto cr = commit();
      if (!cr) {
        (void)rollback();
        return unexpected<error>(std::move(cr).error());
      }
    }
    return total_changes;
  }

  template <typename RowCallback>
  [[nodiscard]] result<void> query_rows(std::string_view sql,
                                        std::span<const sql_value> params,
                                        RowCallback&& on_row) {
    if (!is_open()) {
      return make_error(errc::not_connected, "duckdb connection is not open");
    }

    auto stmt_res = prepare_stmt(conn_handle(), sql);
    if (!stmt_res) {
      return unexpected<error>(std::move(stmt_res).error());
    }
    stmt_guard sguard{*stmt_res};
    return query_prepared_rows(*stmt_res, params, sql,
                               std::forward<RowCallback>(on_row));
  }

 private:
  struct conn_guard {
    duckdb_connection conn{nullptr};
    ~conn_guard() {
      if (conn) {
        duckdb_disconnect(&conn);
      }
    }
  };

  struct stmt_guard {
    duckdb_prepared_statement stmt{nullptr};
    ~stmt_guard() {
      if (stmt) {
        duckdb_destroy_prepare(&stmt);
      }
    }
  };

  struct result_guard {
    duckdb_result* res{nullptr};
    ~result_guard() {
      if (res) {
        duckdb_destroy_result(res);
      }
    }
  };

  struct chunk_guard {
    duckdb_data_chunk chunk{nullptr};
    ~chunk_guard() {
      if (chunk) {
        duckdb_destroy_data_chunk(&chunk);
      }
    }
  };

  [[nodiscard]] duckdb_connection conn_handle() const noexcept {
    return holder_ ? holder_->conn : nullptr;
  }

  [[nodiscard]] result<void> attach_instance(
      std::shared_ptr<detail::duckdb_instance> inst) {
    duckdb_connection raw_conn = nullptr;
    if (duckdb_connect(inst->handle, &raw_conn) == DuckDBError || !raw_conn) {
      return make_error(errc::connection_failed,
                        "duckdb_connect failed to open session", 0, {}, {},
                        dialect_kind::duckdb);
    }
    conn_guard cguard{raw_conn};
    auto h = std::make_shared<detail::duckdb_conn_holder>();
    h->db = std::move(inst);
    h->conn = std::exchange(cguard.conn, nullptr);
    holder_ = std::move(h);
    alive_ = std::make_shared<bool>(true);
    in_tx_ = false;
    return {};
  }

  [[nodiscard]] result<void> open_shared_from(const duckdb& other) {
    if (!other.is_open()) {
      return make_error(errc::not_connected,
                        "source duckdb connection is not open");
    }
    close();
    return attach_instance(other.holder_->db);
  }

  [[nodiscard]] static unexpected<error> make_result_error(
      duckdb_result* res, errc code, std::string_view sql) {
    const char* msg = res ? duckdb_result_error(res) : nullptr;
    return make_error(code, msg ? std::string(msg) : std::string("DuckDB error"),
                      0, std::string(sql), {}, dialect_kind::duckdb);
  }

  [[nodiscard]] result<void> exec_tx(const char* sql, bool next_tx_state) {
    if (!is_open()) {
      return make_error(errc::not_connected, "duckdb connection is not open");
    }
    duckdb_result res{};
    result_guard guard{&res};
    if (duckdb_query(conn_handle(), sql, &res) == DuckDBError) {
      return make_result_error(&res, errc::transaction_failed, sql);
    }
    in_tx_ = next_tx_state;
    return {};
  }

  [[nodiscard]] static result<duckdb_prepared_statement> prepare_stmt(
      duckdb_connection conn, std::string_view sql) {
    const std::string sql_str(sql);
    duckdb_prepared_statement stmt = nullptr;
    if (duckdb_prepare(conn, sql_str.c_str(), &stmt) == DuckDBError || !stmt) {
      const char* msg = stmt ? duckdb_prepare_error(stmt) : nullptr;
      auto err = make_error(
          errc::prepare_failed,
          msg ? std::string(msg) : std::string("duckdb_prepare failed"), 0,
          sql_str, {}, dialect_kind::duckdb);
      if (stmt) {
        duckdb_destroy_prepare(&stmt);
      }
      return unexpected<error>(std::move(err));
    }
    return stmt;
  }

  [[nodiscard]] static result<std::uint64_t> exec_prepared_once(
      duckdb_prepared_statement stmt, std::span<const sql_value> params,
      std::string_view sql) {
    auto bind_res = bind_params(stmt, params, sql);
    if (!bind_res) {
      return unexpected<error>(std::move(bind_res).error());
    }
    duckdb_result res{};
    result_guard rguard{&res};
    if (duckdb_execute_prepared(stmt, &res) == DuckDBError) {
      return make_result_error(&res, errc::execute_failed, sql);
    }
    return static_cast<std::uint64_t>(duckdb_rows_changed(&res));
  }

  template <typename RowCallback>
  [[nodiscard]] static result<void> query_prepared_rows(
      duckdb_prepared_statement stmt, std::span<const sql_value> params,
      std::string_view sql, RowCallback&& on_row) {
    auto bind_res = bind_params(stmt, params, sql);
    if (!bind_res) {
      return bind_res;
    }

    duckdb_result res{};
    result_guard rguard{&res};
    if (duckdb_execute_prepared(stmt, &res) == DuckDBError) {
      return make_result_error(&res, errc::execute_failed, sql);
    }

    while (true) {
      duckdb_data_chunk chunk = duckdb_fetch_chunk(res);
      if (!chunk) {
        break;
      }
      chunk_guard cguard{chunk};
      const idx_t row_count = duckdb_data_chunk_get_size(chunk);
      if (row_count == 0) {
        continue;
      }
      detail::duckdb_row_reader reader(chunk);
      for (idx_t row = 0; row < row_count; ++row) {
        reader.set_row(row);
        auto rr = on_row(reader);
        if (!rr) {
          return unexpected<error>(std::move(rr).error());
        }
        if constexpr (std::same_as<decltype(rr), result<bool>>) {
          if (!*rr) {
            return {};
          }
        }
      }
    }
    return {};
  }

  [[nodiscard]] static result<void> bind_params(
      duckdb_prepared_statement stmt, std::span<const sql_value> params,
      std::string_view sql) {
    const idx_t expected_count = duckdb_nparams(stmt);
    if (static_cast<std::size_t>(expected_count) != params.size()) {
      return make_error(errc::bind_failed,
                        "parameter count does not match SQL placeholders", 0,
                        std::string(sql));
    }

    for (std::size_t i = 0; i < params.size(); ++i) {
      const idx_t idx = static_cast<idx_t>(i + 1);
      duckdb_state st = DuckDBSuccess;

      std::visit(
          [&](const auto& val) {
            using V = std::remove_cvref_t<decltype(val)>;
            if constexpr (std::same_as<V, std::monostate>) {
              st = duckdb_bind_null(stmt, idx);
            }
            else if constexpr (std::same_as<V, bool>) {
              st = duckdb_bind_boolean(stmt, idx, val);
            }
            else if constexpr (std::same_as<V, std::int64_t>) {
              st = duckdb_bind_int64(stmt, idx, val);
            }
            else if constexpr (std::same_as<V, std::uint64_t>) {
              st = duckdb_bind_uint64(stmt, idx, val);
            }
            else if constexpr (std::same_as<V, double>) {
              st = duckdb_bind_double(stmt, idx, val);
            }
            else if constexpr (std::same_as<V, std::string>) {
              st = duckdb_bind_varchar_length(
                  stmt, idx, val.empty() ? "" : val.data(),
                  static_cast<idx_t>(val.size()));
            }
            else if constexpr (std::same_as<V, blob>) {
              st = duckdb_bind_blob(
                  stmt, idx,
                  val.empty() ? static_cast<const void*>("")
                              : static_cast<const void*>(val.data()),
                  static_cast<idx_t>(val.size()));
            }
          },
          params[i]);

      if (st == DuckDBError) {
        return make_error(errc::bind_failed, "failed to bind DuckDB parameter",
                          0, std::string(sql));
      }
    }
    return {};
  }

  std::shared_ptr<detail::duckdb_conn_holder> holder_{};
  std::shared_ptr<bool> alive_{};
  bool in_tx_{false};
};

}  // namespace ormcxx
