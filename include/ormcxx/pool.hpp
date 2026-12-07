#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "ormcxx/db.hpp"
#include "ormcxx/error.hpp"
#include "ormcxx/expected.hpp"
#include "ormcxx/types.hpp"

namespace ormcxx {

struct pool_options {
  std::size_t min_size{1};
  std::size_t max_size{8};
  std::chrono::milliseconds acquire_timeout{3000};
  std::chrono::seconds max_idle_time{1800};
  bool validate_on_acquire{true};
};

struct pool_stats {
  std::size_t total_connections{0};
  std::size_t idle_connections{0};
  std::size_t leased_connections{0};
  std::uint64_t acquire_timeouts{0};
  std::uint64_t validation_failures{0};
  std::uint64_t dirty_discards{0};
};

template <db_backend Backend>
class connection_pool {
 private:
  struct idle_entry {
    std::unique_ptr<db<Backend>> conn;
    std::chrono::steady_clock::time_point last_used;
  };

  struct pool_state {
    pool_options pool_opts;
    typename Backend::options conn_opts;
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<idle_entry> idle;
    std::size_t leased{0};
    std::uint64_t acquire_timeouts{0};
    std::uint64_t validation_failures{0};
    std::uint64_t dirty_discards{0};
    bool closed{false};

    pool_state(pool_options p, typename Backend::options c)
        : pool_opts(p), conn_opts(std::move(c)) {
      if (pool_opts.max_size == 0) {
        pool_opts.max_size = 1;
      }
      if (pool_opts.min_size > pool_opts.max_size) {
        pool_opts.min_size = pool_opts.max_size;
      }
      idle.reserve(pool_opts.max_size);
    }
  };

 public:
  class pooled_connection {
   public:
    pooled_connection() = default;

    pooled_connection(const pooled_connection&) = delete;
    pooled_connection& operator=(const pooled_connection&) = delete;

    pooled_connection(pooled_connection&& other) noexcept = default;

    pooled_connection& operator=(pooled_connection&& other) noexcept {
      if (this != &other) {
        release_back();
        conn_ = std::move(other.conn_);
        state_ = std::move(other.state_);
      }
      return *this;
    }

    ~pooled_connection() { release_back(); }

    [[nodiscard]] db<Backend>* get() const noexcept { return conn_.get(); }
    [[nodiscard]] db<Backend>* operator->() const noexcept {
      return conn_.get();
    }
    [[nodiscard]] db<Backend>& operator*() const noexcept { return *conn_; }
    [[nodiscard]] explicit operator bool() const noexcept {
      return conn_ != nullptr;
    }

   private:
    friend class connection_pool;

    pooled_connection(std::unique_ptr<db<Backend>> conn,
                      std::weak_ptr<pool_state> state) noexcept
        : conn_(std::move(conn)), state_(std::move(state)) {}

    void release_back() noexcept {
      if (!conn_) {
        return;
      }
      auto state = state_.lock();
      if (!state) {
        conn_.reset();
        return;
      }

      bool dirty = false;
      if (conn_->is_open() && conn_->in_transaction()) {
        auto rb = conn_->backend().rollback();
        if (!rb || conn_->in_transaction()) {
          dirty = true;
        }
      }

      std::unique_ptr<db<Backend>> to_destroy;
      {
        std::scoped_lock lock(state->mutex);
        if (state->leased > 0) {
          --state->leased;
        }
        if (dirty) {
          ++state->dirty_discards;
          to_destroy = std::move(conn_);
        }
        else if (!state->closed && conn_->is_open() &&
                 state->idle.size() + state->leased <
                     state->pool_opts.max_size) {
          // Capacity is pre-reserved up to max_size; push_back will not allocate.
          state->idle.push_back(
              idle_entry{std::move(conn_), std::chrono::steady_clock::now()});
        }
        else {
          to_destroy = std::move(conn_);
        }
      }
      state->cv.notify_one();
    }

    std::unique_ptr<db<Backend>> conn_{};
    std::weak_ptr<pool_state> state_{};
  };

  connection_pool(pool_options pool_opts, typename Backend::options conn_opts)
      : state_(std::make_shared<pool_state>(pool_opts, std::move(conn_opts))) {}

  explicit connection_pool(typename Backend::options conn_opts)
      : connection_pool(pool_options{}, std::move(conn_opts)) {}

  ~connection_pool() { close(); }

  connection_pool(const connection_pool&) = delete;
  connection_pool& operator=(const connection_pool&) = delete;
  connection_pool(connection_pool&&) = delete;
  connection_pool& operator=(connection_pool&&) = delete;

  [[nodiscard]] expected<void, error> init() {
    if (!state_) {
      return make_error(errc::pool_closed, "connection pool is not active");
    }
    std::size_t target = 0;
    {
      std::scoped_lock lock(state_->mutex);
      if (state_->closed) {
        return make_error(errc::pool_closed, "connection pool is closed");
      }
      const std::size_t current = state_->idle.size() + state_->leased;
      if (current < state_->pool_opts.min_size) {
        target = state_->pool_opts.min_size - current;
      }
    }

    for (std::size_t i = 0; i < target; ++i) {
      auto conn_res = open_new_connection();
      if (!conn_res) {
        return unexpected<error>(std::move(conn_res).error());
      }
      std::unique_ptr<db<Backend>> extra_destroy;
      bool closed_now = false;
      {
        std::scoped_lock lock(state_->mutex);
        if (state_->closed) {
          closed_now = true;
          extra_destroy = std::move(*conn_res);
        }
        else if (state_->idle.size() + state_->leased <
                 state_->pool_opts.max_size) {
          state_->idle.push_back(idle_entry{std::move(*conn_res),
                                            std::chrono::steady_clock::now()});
          state_->cv.notify_one();
        }
        else {
          extra_destroy = std::move(*conn_res);
        }
      }
      if (closed_now) {
        return make_error(errc::pool_closed, "connection pool is closed");
      }
    }
    return {};
  }

  [[nodiscard]] expected<pooled_connection, error> acquire() {
    if (!state_) {
      return make_error(errc::pool_closed, "connection pool is closed");
    }
    const auto deadline =
        std::chrono::steady_clock::now() + state_->pool_opts.acquire_timeout;

    std::unique_ptr<db<Backend>> candidate;
    bool need_create = false;
    std::vector<std::unique_ptr<db<Backend>>> to_destroy;

    {
      std::unique_lock lock(state_->mutex);
      while (true) {
        if (state_->closed) {
          lock.unlock();
          to_destroy.clear();
          return make_error(errc::pool_closed, "connection pool is closed");
        }

        const auto now = std::chrono::steady_clock::now();
        if (state_->pool_opts.max_idle_time.count() > 0) {
          std::size_t write_idx = 0;
          for (std::size_t read_idx = 0; read_idx < state_->idle.size();
               ++read_idx) {
            if ((now - state_->idle[read_idx].last_used) >
                state_->pool_opts.max_idle_time) {
              to_destroy.push_back(std::move(state_->idle[read_idx].conn));
            }
            else {
              if (write_idx != read_idx) {
                state_->idle[write_idx] = std::move(state_->idle[read_idx]);
              }
              ++write_idx;
            }
          }
          state_->idle.resize(write_idx);
        }

        if (!state_->idle.empty()) {
          // LIFO reuse keeps hot connections active while cold ones age out.
          candidate = std::move(state_->idle.back().conn);
          state_->idle.pop_back();
          ++state_->leased;
          break;
        }
        if (state_->leased < state_->pool_opts.max_size) {
          ++state_->leased;
          need_create = true;
          break;
        }
        if (!state_->cv.wait_until(lock, deadline, [&] {
              return state_->closed || !state_->idle.empty() ||
                     state_->leased < state_->pool_opts.max_size;
            })) {
          ++state_->acquire_timeouts;
          lock.unlock();
          to_destroy.clear();
          return make_error(errc::pool_exhausted,
                            "timed out waiting for pooled connection");
        }
      }
    }
    to_destroy.clear();

    if (candidate && state_->pool_opts.validate_on_acquire) {
      auto ping_res = candidate->ping();
      if (!ping_res) {
        candidate.reset();
        need_create = true;
        std::scoped_lock lock(state_->mutex);
        ++state_->validation_failures;
      }
    }

    if (need_create) {
      auto fresh = open_new_connection();
      if (!fresh) {
        release_failed_slot();
        return unexpected<error>(std::move(fresh).error());
      }
      candidate = std::move(*fresh);
    }

    bool closed_now = false;
    {
      std::scoped_lock lock(state_->mutex);
      if (state_->closed) {
        if (state_->leased > 0) {
          --state_->leased;
        }
        closed_now = true;
      }
    }
    if (closed_now) {
      state_->cv.notify_one();
      candidate.reset();
      return make_error(errc::pool_closed, "connection pool is closed");
    }

    return pooled_connection(std::move(candidate), state_);
  }

  void close() noexcept {
    if (!state_) {
      return;
    }
    std::vector<idle_entry> to_close;
    {
      std::scoped_lock lock(state_->mutex);
      state_->closed = true;
      to_close = std::move(state_->idle);
      state_->idle.clear();
    }
    state_->cv.notify_all();
  }

  [[nodiscard]] std::size_t size() const noexcept {
    if (!state_) {
      return 0;
    }
    std::scoped_lock lock(state_->mutex);
    return state_->idle.size() + state_->leased;
  }

  [[nodiscard]] std::size_t idle_count() const noexcept {
    if (!state_) {
      return 0;
    }
    std::scoped_lock lock(state_->mutex);
    return state_->idle.size();
  }

  [[nodiscard]] pool_stats stats() const noexcept {
    if (!state_) {
      return {};
    }
    std::scoped_lock lock(state_->mutex);
    return pool_stats{
        .total_connections = state_->idle.size() + state_->leased,
        .idle_connections = state_->idle.size(),
        .leased_connections = state_->leased,
        .acquire_timeouts = state_->acquire_timeouts,
        .validation_failures = state_->validation_failures,
        .dirty_discards = state_->dirty_discards,
    };
  }

 private:
  [[nodiscard]] expected<std::unique_ptr<db<Backend>>, error>
  open_new_connection() {
    auto opened = db<Backend>::open(state_->conn_opts);
    if (!opened) {
      return unexpected<error>(std::move(opened).error());
    }
    return std::make_unique<db<Backend>>(std::move(*opened));
  }

  void release_failed_slot() noexcept {
    {
      std::scoped_lock lock(state_->mutex);
      if (state_->leased > 0) {
        --state_->leased;
      }
    }
    state_->cv.notify_one();
  }

  std::shared_ptr<pool_state> state_;
};

}  // namespace ormcxx
