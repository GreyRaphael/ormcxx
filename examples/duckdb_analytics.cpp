#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "ormcxx/duckdb.hpp"
#include "ormcxx/macros.hpp"

struct MetricEvent {
  std::int64_t id{};
  std::string region;
  std::int64_t latency_ms{};
  std::chrono::year_month_day event_day{};
  std::chrono::sys_seconds recorded_at{};
};

ORMCXX_TABLE(MetricEvent, "metric_events",
             ORMCXX_FIELD(id, primary_key, auto_increment),
             ORMCXX_FIELD(region, not_null, varchar<32>),
             ORMCXX_FIELD(latency_ms, not_null),
             ORMCXX_FIELD(event_day, not_null),
             ORMCXX_FIELD(recorded_at, not_null));

static ormcxx::result<void> run() {
  using namespace std::chrono;
  using ormcxx::arg;
  using ormcxx::col;

  // 1. Open DuckDB with backend-specific options.
  ORMCXX_TRY_ASSIGN(
      auto db,
      ormcxx::duckdb::open({.path = ":memory:", .threads = 2}));
  ORMCXX_TRY(db.create_table<MetricEvent>());

  const year_month_day day = 2026y / December / 7d;
  const sys_seconds ts = sys_days{day} + 10h;

  // 2. Batch insert analytical event rows.
  std::vector<MetricEvent> batch{
      {0, "us-east", 18, day, ts + 1s},
      {0, "us-east", 26, day, ts + 2s},
      {0, "eu-west", 42, day, ts + 3s},
      {0, "ap-east", 15, day, ts + 4s},
  };
  ORMCXX_TRY(db.insert(batch));

  // 3. Share an isolated in-memory database across a second session handle.
  ORMCXX_TRY_ASSIGN(auto reader_db, ormcxx::duckdb::open_shared(db));

  // 4. Vectorized analytical aggregation.
  ORMCXX_TRY_ASSIGN(
      auto stats,
      reader_db
          .select(col<&MetricEvent::region>, ormcxx::count(),
                  ormcxx::sum(col<&MetricEvent::latency_ms>),
                  ormcxx::avg(col<&MetricEvent::latency_ms>))
          .from<MetricEvent>()
          .group_by<&MetricEvent::region>()
          .order_by<&MetricEvent::region>()
          .all());

  for (const auto& [region, cnt, total_ms, avg_ms] : stats) {
    std::cout << "Region " << region << ": events=" << cnt
              << " total_ms=" << total_ms.value_or(0)
              << " avg_ms=" << avg_ms.value_or(0.0) << "\n";
  }

  // 5. Streaming scan via each() + reusable prepare().
  ORMCXX_TRY(reader_db.from<MetricEvent>()
                 .where(col<&MetricEvent::event_day> == day)
                 .order_by<&MetricEvent::id>()
                 .each([](const MetricEvent& ev) {
                   std::cout << "Event #" << ev.id << " [" << ev.region << "] "
                             << ev.latency_ms << "ms\n";
                 }));

  ORMCXX_TRY_ASSIGN(
      auto region_lookup,
      reader_db.prepare(
          reader_db.from<MetricEvent>()
              .where(col<&MetricEvent::region> == arg<std::string_view> &&
                     col<&MetricEvent::latency_ms> >= arg<std::int64_t>)
              .order_by<&MetricEvent::id>()));
  ORMCXX_TRY_ASSIGN(auto slow_us, region_lookup.all("us-east", 20));
  std::cout << "Slow us-east events=" << slow_us.size() << "\n";
  return {};
}

int main() {
  if (auto r = run(); !r) {
    std::cerr << r.error().describe() << "\n";
    return 1;
  }
  return 0;
}
