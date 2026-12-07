#pragma once

#include <concepts>
#include <cstdlib>
#include <exception>
#include <functional>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

namespace ormcxx {

struct unexpect_t {
  explicit unexpect_t() = default;
};
inline constexpr unexpect_t unexpect{};

template <typename E>
class unexpected;

template <typename E>
class bad_expected_access;

template <>
class bad_expected_access<void> : public std::exception {
 protected:
  bad_expected_access() noexcept = default;
  bad_expected_access(const bad_expected_access&) = default;
  bad_expected_access(bad_expected_access&&) = default;
  bad_expected_access& operator=(const bad_expected_access&) = default;
  bad_expected_access& operator=(bad_expected_access&&) = default;
  ~bad_expected_access() override = default;

 public:
  const char* what() const noexcept override {
    return "bad access to ormcxx::expected";
  }
};

template <typename E>
class bad_expected_access : public bad_expected_access<void> {
 public:
  explicit bad_expected_access(E e) : error_(std::move(e)) {}

  const E& error() const& noexcept { return error_; }
  E& error() & noexcept { return error_; }
  const E&& error() const&& noexcept { return std::move(error_); }
  E&& error() && noexcept { return std::move(error_); }

 private:
  E error_;
};

namespace detail {

template <typename T>
struct is_unexpected : std::false_type {};

template <typename E>
struct is_unexpected<unexpected<E>> : std::true_type {};

template <typename T>
inline constexpr bool is_unexpected_v =
    is_unexpected<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_expected : std::false_type {};

#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
inline constexpr bool exceptions_enabled_v = true;
#else
inline constexpr bool exceptions_enabled_v = false;
#endif

template <typename E>
[[noreturn]] inline void throw_bad_expected(E&& err) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
  throw bad_expected_access<std::remove_cvref_t<E>>(std::forward<E>(err));
#else
  (void)err;
  std::abort();
#endif
}

template <typename T, typename E,
          bool = std::is_trivially_destructible_v<T>&&
              std::is_trivially_destructible_v<E>>
struct expected_storage {
  union {
    T val_;
    E err_;
  };
  bool has_val_;

  constexpr expected_storage() noexcept(
      std::is_nothrow_default_constructible_v<T>)
    requires std::default_initializable<T>
      : val_(), has_val_(true) {}

  struct copy_from_t {};
  struct move_from_t {};

  constexpr expected_storage(copy_from_t, const expected_storage& other)
      : has_val_(other.has_val_) {
    if (other.has_val_) {
      std::construct_at(std::addressof(val_), other.val_);
    }
    else {
      std::construct_at(std::addressof(err_), other.err_);
    }
  }

  constexpr expected_storage(move_from_t, expected_storage&& other) noexcept(
      std::is_nothrow_move_constructible_v<T>&&
          std::is_nothrow_move_constructible_v<E>)
      : has_val_(other.has_val_) {
    if (other.has_val_) {
      std::construct_at(std::addressof(val_), std::move(other.val_));
    }
    else {
      std::construct_at(std::addressof(err_), std::move(other.err_));
    }
  }

  template <typename... Args>
  constexpr explicit expected_storage(std::in_place_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>)
      : val_(std::forward<Args>(args)...), has_val_(true) {}

  template <typename... Args>
  constexpr explicit expected_storage(unexpect_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : err_(std::forward<Args>(args)...), has_val_(false) {}

  ~expected_storage() = default;
};

template <typename T, typename E>
struct expected_storage<T, E, false> {
  union {
    T val_;
    E err_;
  };
  bool has_val_;

  constexpr expected_storage() noexcept(
      std::is_nothrow_default_constructible_v<T>)
    requires std::default_initializable<T>
      : val_(), has_val_(true) {}

  struct copy_from_t {};
  struct move_from_t {};

  constexpr expected_storage(copy_from_t, const expected_storage& other)
      : has_val_(other.has_val_) {
    if (other.has_val_) {
      std::construct_at(std::addressof(val_), other.val_);
    }
    else {
      std::construct_at(std::addressof(err_), other.err_);
    }
  }

  constexpr expected_storage(move_from_t, expected_storage&& other) noexcept(
      std::is_nothrow_move_constructible_v<T>&&
          std::is_nothrow_move_constructible_v<E>)
      : has_val_(other.has_val_) {
    if (other.has_val_) {
      std::construct_at(std::addressof(val_), std::move(other.val_));
    }
    else {
      std::construct_at(std::addressof(err_), std::move(other.err_));
    }
  }

  template <typename... Args>
  constexpr explicit expected_storage(std::in_place_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>)
      : val_(std::forward<Args>(args)...), has_val_(true) {}

  template <typename... Args>
  constexpr explicit expected_storage(unexpect_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : err_(std::forward<Args>(args)...), has_val_(false) {}

  ~expected_storage() {
    if (has_val_) {
      std::destroy_at(std::addressof(val_));
    }
    else {
      std::destroy_at(std::addressof(err_));
    }
  }
};

template <typename T, typename E>
struct expected_ops_base : expected_storage<T, E> {
  using base = expected_storage<T, E>;
  using base::base;

  template <typename NewT, typename OldT, typename... Args>
  static constexpr void reinit_member(NewT& new_mem, OldT& old_mem,
                                      Args&&... args) {
    if constexpr (std::is_nothrow_constructible_v<NewT, Args...>) {
      std::destroy_at(std::addressof(old_mem));
      std::construct_at(std::addressof(new_mem), std::forward<Args>(args)...);
    }
    else if constexpr (std::is_nothrow_move_constructible_v<NewT>) {
      NewT tmp(std::forward<Args>(args)...);
      std::destroy_at(std::addressof(old_mem));
      std::construct_at(std::addressof(new_mem), std::move(tmp));
    }
    else if constexpr (std::is_nothrow_move_constructible_v<OldT>) {
      OldT backup(std::move(old_mem));
      std::destroy_at(std::addressof(old_mem));
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
      try {
        std::construct_at(std::addressof(new_mem), std::forward<Args>(args)...);
      }
      catch (...) {
        std::construct_at(std::addressof(old_mem), std::move(backup));
        throw;
      }
#else
      std::construct_at(std::addressof(new_mem), std::forward<Args>(args)...);
#endif
    }
    else {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
      static_assert(sizeof(NewT) == 0,
                    "cannot safely reinitialize expected when neither type is "
                    "nothrow-move-constructible");
#else
      std::destroy_at(std::addressof(old_mem));
      std::construct_at(std::addressof(new_mem), std::forward<Args>(args)...);
#endif
    }
  }

  template <typename U>
  constexpr void assign_from_expected(U&& rhs) {
    if (this->has_val_ && rhs.has_val_) {
      this->val_ = std::forward<U>(rhs).val_;
    }
    else if (!this->has_val_ && !rhs.has_val_) {
      this->err_ = std::forward<U>(rhs).err_;
    }
    else if (this->has_val_) {
      reinit_member(this->err_, this->val_, std::forward<U>(rhs).err_);
      this->has_val_ = false;
    }
    else {
      reinit_member(this->val_, this->err_, std::forward<U>(rhs).val_);
      this->has_val_ = true;
    }
  }
};

enum class smf_kind { trivial, non_trivial, deleted };

template <typename T, typename E>
consteval smf_kind copy_ctor_kind() {
  if constexpr (!std::is_copy_constructible_v<T> ||
                !std::is_copy_constructible_v<E>) {
    return smf_kind::deleted;
  }
  else if constexpr (std::is_trivially_copy_constructible_v<T> &&
                     std::is_trivially_copy_constructible_v<E>) {
    return smf_kind::trivial;
  }
  else {
    return smf_kind::non_trivial;
  }
}

template <typename T, typename E>
consteval smf_kind move_ctor_kind() {
  if constexpr (!std::is_move_constructible_v<T> ||
                !std::is_move_constructible_v<E>) {
    return smf_kind::deleted;
  }
  else if constexpr (std::is_trivially_move_constructible_v<T> &&
                     std::is_trivially_move_constructible_v<E>) {
    return smf_kind::trivial;
  }
  else {
    return smf_kind::non_trivial;
  }
}

template <typename T, typename E>
consteval smf_kind copy_assign_kind() {
  if constexpr (!std::is_copy_constructible_v<T> ||
                !std::is_copy_assignable_v<T> ||
                !std::is_copy_constructible_v<E> ||
                !std::is_copy_assignable_v<E> ||
                (exceptions_enabled_v &&
                 !std::is_nothrow_move_constructible_v<T> &&
                 !std::is_nothrow_move_constructible_v<E>)) {
    return smf_kind::deleted;
  }
  else if constexpr (std::is_trivially_copy_constructible_v<T> &&
                     std::is_trivially_copy_assignable_v<T> &&
                     std::is_trivially_destructible_v<T> &&
                     std::is_trivially_copy_constructible_v<E> &&
                     std::is_trivially_copy_assignable_v<E> &&
                     std::is_trivially_destructible_v<E>) {
    return smf_kind::trivial;
  }
  else {
    return smf_kind::non_trivial;
  }
}

template <typename T, typename E>
consteval smf_kind move_assign_kind() {
  if constexpr (!std::is_move_constructible_v<T> ||
                !std::is_move_assignable_v<T> ||
                !std::is_move_constructible_v<E> ||
                !std::is_move_assignable_v<E> ||
                (exceptions_enabled_v &&
                 !std::is_nothrow_move_constructible_v<T> &&
                 !std::is_nothrow_move_constructible_v<E>)) {
    return smf_kind::deleted;
  }
  else if constexpr (std::is_trivially_move_constructible_v<T> &&
                     std::is_trivially_move_assignable_v<T> &&
                     std::is_trivially_destructible_v<T> &&
                     std::is_trivially_move_constructible_v<E> &&
                     std::is_trivially_move_assignable_v<E> &&
                     std::is_trivially_destructible_v<E>) {
    return smf_kind::trivial;
  }
  else {
    return smf_kind::non_trivial;
  }
}

template <typename T, typename E, smf_kind = copy_ctor_kind<T, E>()>
struct expected_copy_ctor_base : expected_ops_base<T, E> {
  using expected_ops_base<T, E>::expected_ops_base;
};

template <typename T, typename E>
struct expected_copy_ctor_base<T, E, smf_kind::deleted>
    : expected_ops_base<T, E> {
  using expected_ops_base<T, E>::expected_ops_base;
  expected_copy_ctor_base() = default;
  expected_copy_ctor_base(const expected_copy_ctor_base&) = delete;
  expected_copy_ctor_base(expected_copy_ctor_base&&) = default;
  expected_copy_ctor_base& operator=(const expected_copy_ctor_base&) = default;
  expected_copy_ctor_base& operator=(expected_copy_ctor_base&&) = default;
};

template <typename T, typename E>
struct expected_copy_ctor_base<T, E, smf_kind::non_trivial>
    : expected_ops_base<T, E> {
  using base = expected_ops_base<T, E>;
  using base::base;
  expected_copy_ctor_base() = default;
  constexpr expected_copy_ctor_base(const expected_copy_ctor_base& other)
      : base(typename base::copy_from_t{}, other) {}
  expected_copy_ctor_base(expected_copy_ctor_base&&) = default;
  expected_copy_ctor_base& operator=(const expected_copy_ctor_base&) = default;
  expected_copy_ctor_base& operator=(expected_copy_ctor_base&&) = default;
};

template <typename T, typename E, smf_kind = move_ctor_kind<T, E>()>
struct expected_move_ctor_base : expected_copy_ctor_base<T, E> {
  using expected_copy_ctor_base<T, E>::expected_copy_ctor_base;
};

template <typename T, typename E>
struct expected_move_ctor_base<T, E, smf_kind::deleted>
    : expected_copy_ctor_base<T, E> {
  using expected_copy_ctor_base<T, E>::expected_copy_ctor_base;
  expected_move_ctor_base() = default;
  expected_move_ctor_base(const expected_move_ctor_base&) = default;
  expected_move_ctor_base(expected_move_ctor_base&&) = delete;
  expected_move_ctor_base& operator=(const expected_move_ctor_base&) = default;
  expected_move_ctor_base& operator=(expected_move_ctor_base&&) = default;
};

template <typename T, typename E>
struct expected_move_ctor_base<T, E, smf_kind::non_trivial>
    : expected_copy_ctor_base<T, E> {
  using base = expected_copy_ctor_base<T, E>;
  using base::base;
  expected_move_ctor_base() = default;
  expected_move_ctor_base(const expected_move_ctor_base&) = default;
  constexpr expected_move_ctor_base(expected_move_ctor_base&& other) noexcept(
      std::is_nothrow_move_constructible_v<T>&&
          std::is_nothrow_move_constructible_v<E>)
      : base(typename base::move_from_t{}, std::move(other)) {}
  expected_move_ctor_base& operator=(const expected_move_ctor_base&) = default;
  expected_move_ctor_base& operator=(expected_move_ctor_base&&) = default;
};

template <typename T, typename E, smf_kind = copy_assign_kind<T, E>()>
struct expected_copy_assign_base : expected_move_ctor_base<T, E> {
  using expected_move_ctor_base<T, E>::expected_move_ctor_base;
};

template <typename T, typename E>
struct expected_copy_assign_base<T, E, smf_kind::deleted>
    : expected_move_ctor_base<T, E> {
  using expected_move_ctor_base<T, E>::expected_move_ctor_base;
  expected_copy_assign_base() = default;
  expected_copy_assign_base(const expected_copy_assign_base&) = default;
  expected_copy_assign_base(expected_copy_assign_base&&) = default;
  expected_copy_assign_base& operator=(const expected_copy_assign_base&) =
      delete;
  expected_copy_assign_base& operator=(expected_copy_assign_base&&) = default;
};

template <typename T, typename E>
struct expected_copy_assign_base<T, E, smf_kind::non_trivial>
    : expected_move_ctor_base<T, E> {
  using base = expected_move_ctor_base<T, E>;
  using base::base;
  expected_copy_assign_base() = default;
  expected_copy_assign_base(const expected_copy_assign_base&) = default;
  expected_copy_assign_base(expected_copy_assign_base&&) = default;
  constexpr expected_copy_assign_base& operator=(
      const expected_copy_assign_base& other) {
    this->assign_from_expected(other);
    return *this;
  }
  expected_copy_assign_base& operator=(expected_copy_assign_base&&) = default;
};

template <typename T, typename E, smf_kind = move_assign_kind<T, E>()>
struct expected_move_assign_base : expected_copy_assign_base<T, E> {
  using expected_copy_assign_base<T, E>::expected_copy_assign_base;
};

template <typename T, typename E>
struct expected_move_assign_base<T, E, smf_kind::deleted>
    : expected_copy_assign_base<T, E> {
  using expected_copy_assign_base<T, E>::expected_copy_assign_base;
  expected_move_assign_base() = default;
  expected_move_assign_base(const expected_move_assign_base&) = default;
  expected_move_assign_base(expected_move_assign_base&&) = default;
  expected_move_assign_base& operator=(const expected_move_assign_base&) =
      default;
  expected_move_assign_base& operator=(expected_move_assign_base&&) = delete;
};

template <typename T, typename E>
struct expected_move_assign_base<T, E, smf_kind::non_trivial>
    : expected_copy_assign_base<T, E> {
  using base = expected_copy_assign_base<T, E>;
  using base::base;
  expected_move_assign_base() = default;
  expected_move_assign_base(const expected_move_assign_base&) = default;
  expected_move_assign_base(expected_move_assign_base&&) = default;
  expected_move_assign_base& operator=(const expected_move_assign_base&) =
      default;
  constexpr expected_move_assign_base& operator=(
      expected_move_assign_base&& other) noexcept(std::is_nothrow_move_constructible_v<T>&&
                                                      std::is_nothrow_move_assignable_v<T>&&
                                                          std::is_nothrow_move_constructible_v<E>&&
                                                              std::is_nothrow_move_assignable_v<E>) {
    this->assign_from_expected(std::move(other));
    return *this;
  }
};

}  // namespace detail

template <typename E>
class unexpected {
 public:
  constexpr unexpected(const unexpected&) = default;
  constexpr unexpected(unexpected&&) = default;

  template <typename Err = E>
    requires(!std::same_as<std::remove_cvref_t<Err>, unexpected> &&
             !std::same_as<std::remove_cvref_t<Err>, std::in_place_t> &&
             std::constructible_from<E, Err>)
  constexpr explicit unexpected(Err&& e) noexcept(
      std::is_nothrow_constructible_v<E, Err>)
      : err_(std::forward<Err>(e)) {}

  template <typename... Args>
    requires std::constructible_from<E, Args...>
  constexpr explicit unexpected(std::in_place_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : err_(std::forward<Args>(args)...) {}

  template <typename U, typename... Args>
    requires std::constructible_from<E, std::initializer_list<U>&, Args...>
  constexpr explicit unexpected(std::in_place_t, std::initializer_list<U> il,
                                Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, std::initializer_list<U>&, Args...>)
      : err_(il, std::forward<Args>(args)...) {}

  constexpr unexpected& operator=(const unexpected&) = default;
  constexpr unexpected& operator=(unexpected&&) = default;

  [[nodiscard]] constexpr const E& error() const& noexcept { return err_; }
  [[nodiscard]] constexpr E& error() & noexcept { return err_; }
  [[nodiscard]] constexpr const E&& error() const&& noexcept {
    return std::move(err_);
  }
  [[nodiscard]] constexpr E&& error() && noexcept { return std::move(err_); }

  constexpr void swap(unexpected& other) noexcept(
      std::is_nothrow_swappable_v<E>)
    requires std::is_swappable_v<E>
  {
    using std::swap;
    swap(err_, other.err_);
  }

  template <typename E2>
  friend constexpr bool operator==(const unexpected& x,
                                   const unexpected<E2>& y) {
    return x.err_ == y.error();
  }

  friend constexpr void swap(unexpected& x,
                             unexpected& y) noexcept(noexcept(x.swap(y)))
    requires std::is_swappable_v<E>
  {
    x.swap(y);
  }

 private:
  E err_;
};

template <typename E>
unexpected(E) -> unexpected<E>;

template <typename T, typename E>
class expected;

namespace detail {
template <typename T, typename E>
struct is_expected<expected<T, E>> : std::true_type {};

template <typename T>
inline constexpr bool is_expected_v = is_expected<std::remove_cvref_t<T>>::value;

template <typename T>
struct unwrap_expected_error {
  using type = void;
};

template <typename T, typename E>
struct unwrap_expected_error<expected<T, E>> {
  using type = E;
};

template <typename T>
using unwrap_expected_error_t =
    typename unwrap_expected_error<std::remove_cvref_t<T>>::type;
}  // namespace detail

template <typename T, typename E>
class expected : private detail::expected_move_assign_base<T, E> {
  static_assert(!std::is_reference_v<T>, "T cannot be a reference");
  static_assert(!std::is_function_v<T>, "T cannot be a function");
  static_assert(!std::is_same_v<std::remove_cv_t<T>, std::in_place_t>);
  static_assert(!std::is_same_v<std::remove_cv_t<T>, unexpect_t>);
  static_assert(!detail::is_unexpected_v<T>);

  using base = detail::expected_move_assign_base<T, E>;

 public:
  using value_type = T;
  using error_type = E;
  using unexpected_type = unexpected<E>;

  template <typename U>
  using rebind = expected<U, error_type>;

  constexpr expected() noexcept(std::is_nothrow_default_constructible_v<T>)
    requires std::default_initializable<T>
      : base() {}

  constexpr expected(const expected&) = default;
  constexpr expected(expected&&) = default;
  constexpr expected& operator=(const expected&) = default;
  constexpr expected& operator=(expected&&) = default;

  template <typename U = T>
    requires(!std::same_as<std::remove_cvref_t<U>, expected> &&
             !std::same_as<std::remove_cvref_t<U>, std::in_place_t> &&
             !std::same_as<std::remove_cvref_t<U>, unexpect_t> &&
             !detail::is_unexpected_v<U> && std::constructible_from<T, U>)
  constexpr explicit(!std::is_convertible_v<U, T>)
      expected(U&& v) noexcept(std::is_nothrow_constructible_v<T, U>)
      : base(std::in_place, std::forward<U>(v)) {}

  template <typename G>
    requires std::constructible_from<E, const G&>
  constexpr explicit(!std::is_convertible_v<const G&, E>)
      expected(const unexpected<G>& e) noexcept(
          std::is_nothrow_constructible_v<E, const G&>)
      : base(unexpect, e.error()) {}

  template <typename G>
    requires std::constructible_from<E, G>
  constexpr explicit(!std::is_convertible_v<G, E>)
      expected(unexpected<G>&& e) noexcept(std::is_nothrow_constructible_v<E, G>)
      : base(unexpect, std::move(e).error()) {}

  template <typename... Args>
    requires std::constructible_from<T, Args...>
  constexpr explicit expected(std::in_place_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>)
      : base(std::in_place, std::forward<Args>(args)...) {}

  template <typename U, typename... Args>
    requires std::constructible_from<T, std::initializer_list<U>&, Args...>
  constexpr explicit expected(std::in_place_t, std::initializer_list<U> il,
                              Args&&... args) noexcept(
      std::is_nothrow_constructible_v<T, std::initializer_list<U>&, Args...>)
      : base(std::in_place, il, std::forward<Args>(args)...) {}

  template <typename... Args>
    requires std::constructible_from<E, Args...>
  constexpr explicit expected(unexpect_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : base(unexpect, std::forward<Args>(args)...) {}

  template <typename U, typename... Args>
    requires std::constructible_from<E, std::initializer_list<U>&, Args...>
  constexpr explicit expected(unexpect_t, std::initializer_list<U> il,
                              Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, std::initializer_list<U>&, Args...>)
      : base(unexpect, il, std::forward<Args>(args)...) {}

  template <typename U = T>
    requires(!std::same_as<std::remove_cvref_t<U>, expected> &&
             !detail::is_unexpected_v<U> && std::constructible_from<T, U> &&
             std::assignable_from<T&, U> &&
             (!detail::exceptions_enabled_v ||
              std::is_nothrow_constructible_v<T, U> ||
              std::is_nothrow_move_constructible_v<T> ||
              std::is_nothrow_move_constructible_v<E>))
  constexpr expected& operator=(U&& v) {
    if (this->has_val_) {
      this->val_ = std::forward<U>(v);
    }
    else {
      this->reinit_member(this->val_, this->err_, std::forward<U>(v));
      this->has_val_ = true;
    }
    return *this;
  }

  template <typename G>
    requires(std::constructible_from<E, const G&> &&
             std::assignable_from<E&, const G&> &&
             (!detail::exceptions_enabled_v ||
              std::is_nothrow_constructible_v<E, const G&> ||
              std::is_nothrow_move_constructible_v<E> ||
              std::is_nothrow_move_constructible_v<T>))
  constexpr expected& operator=(const unexpected<G>& e) {
    if (this->has_val_) {
      this->reinit_member(this->err_, this->val_, e.error());
      this->has_val_ = false;
    }
    else {
      this->err_ = e.error();
    }
    return *this;
  }

  template <typename G>
    requires(std::constructible_from<E, G> &&
             std::assignable_from<E&, G> &&
             (!detail::exceptions_enabled_v ||
              std::is_nothrow_constructible_v<E, G> ||
              std::is_nothrow_move_constructible_v<E> ||
              std::is_nothrow_move_constructible_v<T>))
  constexpr expected& operator=(unexpected<G>&& e) {
    if (this->has_val_) {
      this->reinit_member(this->err_, this->val_, std::move(e).error());
      this->has_val_ = false;
    }
    else {
      this->err_ = std::move(e).error();
    }
    return *this;
  }

  template <typename... Args>
    requires(std::constructible_from<T, Args...> &&
             (!detail::exceptions_enabled_v ||
              std::is_nothrow_constructible_v<T, Args...> ||
              std::is_nothrow_move_constructible_v<T>))
  constexpr T& emplace(Args&&... args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>) {
    if (this->has_val_) {
      this->reinit_member(this->val_, this->val_, std::forward<Args>(args)...);
    }
    else {
      this->reinit_member(this->val_, this->err_, std::forward<Args>(args)...);
      this->has_val_ = true;
    }
    return this->val_;
  }

  template <typename U, typename... Args>
    requires(std::constructible_from<T, std::initializer_list<U>&, Args...> &&
             (!detail::exceptions_enabled_v ||
              std::is_nothrow_constructible_v<T, std::initializer_list<U>&,
                                              Args...> ||
              std::is_nothrow_move_constructible_v<T>))
  constexpr T& emplace(std::initializer_list<U> il, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<T, std::initializer_list<U>&, Args...>) {
    if (this->has_val_) {
      this->reinit_member(this->val_, this->val_, il,
                          std::forward<Args>(args)...);
    }
    else {
      this->reinit_member(this->val_, this->err_, il,
                          std::forward<Args>(args)...);
      this->has_val_ = true;
    }
    return this->val_;
  }

  [[nodiscard]] constexpr bool has_value() const noexcept {
    return this->has_val_;
  }
  [[nodiscard]] constexpr explicit operator bool() const noexcept {
    return this->has_val_;
  }

  [[nodiscard]] constexpr const T* operator->() const noexcept {
    return std::addressof(this->val_);
  }
  [[nodiscard]] constexpr T* operator->() noexcept {
    return std::addressof(this->val_);
  }

  [[nodiscard]] constexpr const T& operator*() const& noexcept {
    return this->val_;
  }
  [[nodiscard]] constexpr T& operator*() & noexcept { return this->val_; }
  [[nodiscard]] constexpr const T&& operator*() const&& noexcept {
    return std::move(this->val_);
  }
  [[nodiscard]] constexpr T&& operator*() && noexcept {
    return std::move(this->val_);
  }

  constexpr const T& value() const& {
    if (!this->has_val_) {
      detail::throw_bad_expected(this->err_);
    }
    return this->val_;
  }
  constexpr T& value() & {
    if (!this->has_val_) {
      detail::throw_bad_expected(this->err_);
    }
    return this->val_;
  }
  constexpr const T&& value() const&& {
    if (!this->has_val_) {
      detail::throw_bad_expected(std::move(this->err_));
    }
    return std::move(this->val_);
  }
  constexpr T&& value() && {
    if (!this->has_val_) {
      detail::throw_bad_expected(std::move(this->err_));
    }
    return std::move(this->val_);
  }

  [[nodiscard]] constexpr const E& error() const& noexcept {
    return this->err_;
  }
  [[nodiscard]] constexpr E& error() & noexcept { return this->err_; }
  [[nodiscard]] constexpr const E&& error() const&& noexcept {
    return std::move(this->err_);
  }
  [[nodiscard]] constexpr E&& error() && noexcept {
    return std::move(this->err_);
  }

  template <typename U>
  [[nodiscard]] constexpr T value_or(U&& default_val) const& {
    return this->has_val_ ? this->val_
                          : static_cast<T>(std::forward<U>(default_val));
  }

  template <typename U>
  [[nodiscard]] constexpr T value_or(U&& default_val) && {
    return this->has_val_ ? std::move(this->val_)
                          : static_cast<T>(std::forward<U>(default_val));
  }

  template <typename G = E>
  [[nodiscard]] constexpr E error_or(G&& default_err) const& {
    return this->has_val_ ? static_cast<E>(std::forward<G>(default_err))
                          : this->err_;
  }

  template <typename G = E>
  [[nodiscard]] constexpr E error_or(G&& default_err) && {
    return this->has_val_ ? static_cast<E>(std::forward<G>(default_err))
                          : std::move(this->err_);
  }

  constexpr void swap(expected& other) noexcept(
      std::is_nothrow_move_constructible_v<T>&& std::is_nothrow_swappable_v<T>&&
          std::is_nothrow_move_constructible_v<E>&&
              std::is_nothrow_swappable_v<E>)
    requires(std::is_swappable_v<T> && std::is_swappable_v<E> &&
             std::is_move_constructible_v<T> && std::is_move_constructible_v<E> &&
             (!detail::exceptions_enabled_v ||
              std::is_nothrow_move_constructible_v<T> ||
              std::is_nothrow_move_constructible_v<E>))
  {
    if (this->has_val_ && other.has_val_) {
      using std::swap;
      swap(this->val_, other.val_);
    }
    else if (!this->has_val_ && !other.has_val_) {
      using std::swap;
      swap(this->err_, other.err_);
    }
    else if (this->has_val_ && !other.has_val_) {
      other.swap(*this);
    }
    else {
      if constexpr (std::is_nothrow_move_constructible_v<E>) {
        E tmp_err(std::move(this->err_));
        std::destroy_at(std::addressof(this->err_));
        if constexpr (std::is_nothrow_move_constructible_v<T> ||
                      !detail::exceptions_enabled_v) {
          std::construct_at(std::addressof(this->val_), std::move(other.val_));
        }
        else {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
          try {
            std::construct_at(std::addressof(this->val_),
                              std::move(other.val_));
          }
          catch (...) {
            std::construct_at(std::addressof(this->err_), std::move(tmp_err));
            throw;
          }
#endif
        }
        this->has_val_ = true;
        std::destroy_at(std::addressof(other.val_));
        std::construct_at(std::addressof(other.err_), std::move(tmp_err));
        other.has_val_ = false;
      }
      else {
        T tmp_val(std::move(other.val_));
        std::destroy_at(std::addressof(other.val_));
        if constexpr (std::is_nothrow_move_constructible_v<E> ||
                      !detail::exceptions_enabled_v) {
          std::construct_at(std::addressof(other.err_), std::move(this->err_));
        }
        else {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
          try {
            std::construct_at(std::addressof(other.err_),
                              std::move(this->err_));
          }
          catch (...) {
            std::construct_at(std::addressof(other.val_), std::move(tmp_val));
            throw;
          }
#endif
        }
        other.has_val_ = false;
        std::destroy_at(std::addressof(this->err_));
        std::construct_at(std::addressof(this->val_), std::move(tmp_val));
        this->has_val_ = true;
      }
    }
  }

  friend constexpr void swap(expected& x,
                             expected& y) noexcept(noexcept(x.swap(y)))
    requires requires { x.swap(y); }
  {
    x.swap(y);
  }

  // Monadic operations (C++23 aligned)
  template <typename F>
  constexpr auto and_then(F&& f) & {
    using U = std::remove_cvref_t<std::invoke_result_t<F, T&>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f), this->val_);
    }
    return U(unexpect, this->err_);
  }

  template <typename F>
  constexpr auto and_then(F&& f) const& {
    using U = std::remove_cvref_t<std::invoke_result_t<F, const T&>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f), this->val_);
    }
    return U(unexpect, this->err_);
  }

  template <typename F>
  constexpr auto and_then(F&& f) && {
    using U = std::remove_cvref_t<std::invoke_result_t<F, T&&>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f), std::move(this->val_));
    }
    return U(unexpect, std::move(this->err_));
  }

  template <typename F>
  constexpr auto and_then(F&& f) const&& {
    using U = std::remove_cvref_t<std::invoke_result_t<F, const T&&>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f), std::move(this->val_));
    }
    return U(unexpect, std::move(this->err_));
  }

  template <typename F>
  constexpr auto transform(F&& f) & {
    using U = std::remove_cv_t<std::invoke_result_t<F, T&>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f), this->val_);
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, this->err_);
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(std::in_place,
                              std::invoke(std::forward<F>(f), this->val_));
      }
      return expected<U, E>(unexpect, this->err_);
    }
  }

  template <typename F>
  constexpr auto transform(F&& f) const& {
    using U = std::remove_cv_t<std::invoke_result_t<F, const T&>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f), this->val_);
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, this->err_);
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(std::in_place,
                              std::invoke(std::forward<F>(f), this->val_));
      }
      return expected<U, E>(unexpect, this->err_);
    }
  }

  template <typename F>
  constexpr auto transform(F&& f) && {
    using U = std::remove_cv_t<std::invoke_result_t<F, T&&>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f), std::move(this->val_));
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, std::move(this->err_));
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(
            std::in_place,
            std::invoke(std::forward<F>(f), std::move(this->val_)));
      }
      return expected<U, E>(unexpect, std::move(this->err_));
    }
  }

  template <typename F>
  constexpr auto transform(F&& f) const&& {
    using U = std::remove_cv_t<std::invoke_result_t<F, const T&&>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f), std::move(this->val_));
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, std::move(this->err_));
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(
            std::in_place,
            std::invoke(std::forward<F>(f), std::move(this->val_)));
      }
      return expected<U, E>(unexpect, std::move(this->err_));
    }
  }

  template <typename F>
  constexpr auto or_else(F&& f) & {
    using G = std::remove_cvref_t<std::invoke_result_t<F, E&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G(std::in_place, this->val_);
    }
    return std::invoke(std::forward<F>(f), this->err_);
  }

  template <typename F>
  constexpr auto or_else(F&& f) const& {
    using G = std::remove_cvref_t<std::invoke_result_t<F, const E&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G(std::in_place, this->val_);
    }
    return std::invoke(std::forward<F>(f), this->err_);
  }

  template <typename F>
  constexpr auto or_else(F&& f) && {
    using G = std::remove_cvref_t<std::invoke_result_t<F, E&&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G(std::in_place, std::move(this->val_));
    }
    return std::invoke(std::forward<F>(f), std::move(this->err_));
  }

  template <typename F>
  constexpr auto or_else(F&& f) const&& {
    using G = std::remove_cvref_t<std::invoke_result_t<F, const E&&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G(std::in_place, std::move(this->val_));
    }
    return std::invoke(std::forward<F>(f), std::move(this->err_));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) & {
    using G = std::remove_cv_t<std::invoke_result_t<F, E&>>;
    if (this->has_val_) {
      return expected<T, G>(std::in_place, this->val_);
    }
    return expected<T, G>(unexpect,
                          std::invoke(std::forward<F>(f), this->err_));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) const& {
    using G = std::remove_cv_t<std::invoke_result_t<F, const E&>>;
    if (this->has_val_) {
      return expected<T, G>(std::in_place, this->val_);
    }
    return expected<T, G>(unexpect,
                          std::invoke(std::forward<F>(f), this->err_));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) && {
    using G = std::remove_cv_t<std::invoke_result_t<F, E&&>>;
    if (this->has_val_) {
      return expected<T, G>(std::in_place, std::move(this->val_));
    }
    return expected<T, G>(
        unexpect, std::invoke(std::forward<F>(f), std::move(this->err_)));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) const&& {
    using G = std::remove_cv_t<std::invoke_result_t<F, const E&&>>;
    if (this->has_val_) {
      return expected<T, G>(std::in_place, std::move(this->val_));
    }
    return expected<T, G>(
        unexpect, std::invoke(std::forward<F>(f), std::move(this->err_)));
  }

  template <typename T2, typename E2>
    requires(!std::is_void_v<T2>)
  friend constexpr bool operator==(const expected& x,
                                   const expected<T2, E2>& y) {
    if (x.has_value() != y.has_value()) {
      return false;
    }
    return x.has_value() ? (*x == *y) : (x.error() == y.error());
  }

  template <typename T2>
    requires(!detail::is_expected_v<T2>)
  friend constexpr bool operator==(const expected& x, const T2& v) {
    return x.has_value() && static_cast<bool>(*x == v);
  }

  template <typename E2>
  friend constexpr bool operator==(const expected& x,
                                   const unexpected<E2>& e) {
    return !x.has_value() && static_cast<bool>(x.error() == e.error());
  }
};

namespace detail {

template <typename E, bool = std::is_trivially_destructible_v<E>>
struct expected_void_storage {
  union {
    char dummy_;
    E err_;
  };
  bool has_val_;

  constexpr expected_void_storage() noexcept : dummy_{}, has_val_(true) {}

  template <typename... Args>
  constexpr explicit expected_void_storage(unexpect_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : err_(std::forward<Args>(args)...), has_val_(false) {}

  ~expected_void_storage() = default;
};

template <typename E>
struct expected_void_storage<E, false> {
  union {
    char dummy_;
    E err_;
  };
  bool has_val_;

  constexpr expected_void_storage() noexcept : dummy_{}, has_val_(true) {}

  template <typename... Args>
  constexpr explicit expected_void_storage(unexpect_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : err_(std::forward<Args>(args)...), has_val_(false) {}

  ~expected_void_storage() {
    if (!has_val_) {
      std::destroy_at(std::addressof(err_));
    }
  }
};

}  // namespace detail

template <typename E>
class expected<void, E> : private detail::expected_void_storage<E> {
  using base = detail::expected_void_storage<E>;

 public:
  using value_type = void;
  using error_type = E;
  using unexpected_type = unexpected<E>;

  template <typename U>
  using rebind = expected<U, error_type>;

  constexpr expected() noexcept = default;
  constexpr explicit expected(std::in_place_t) noexcept : base() {}

  constexpr expected(const expected& other)
    requires(std::is_copy_constructible_v<E> &&
             std::is_trivially_copy_constructible_v<E>)
  = default;

  constexpr expected(const expected& other)
    requires(std::is_copy_constructible_v<E> &&
             !std::is_trivially_copy_constructible_v<E>)
      : base() {
    if (!other.has_val_) {
      std::construct_at(std::addressof(this->err_), other.err_);
      this->has_val_ = false;
    }
  }

  constexpr expected(expected&& other) noexcept(
      std::is_nothrow_move_constructible_v<E>)
    requires(std::is_move_constructible_v<E> &&
             std::is_trivially_move_constructible_v<E>)
  = default;

  constexpr expected(expected&& other) noexcept(
      std::is_nothrow_move_constructible_v<E>)
    requires(std::is_move_constructible_v<E> &&
             !std::is_trivially_move_constructible_v<E>)
      : base() {
    if (!other.has_val_) {
      std::construct_at(std::addressof(this->err_), std::move(other.err_));
      this->has_val_ = false;
    }
  }

  template <typename G>
    requires std::constructible_from<E, const G&>
  constexpr explicit(!std::is_convertible_v<const G&, E>)
      expected(const unexpected<G>& e) noexcept(
          std::is_nothrow_constructible_v<E, const G&>)
      : base(unexpect, e.error()) {}

  template <typename G>
    requires std::constructible_from<E, G>
  constexpr explicit(!std::is_convertible_v<G, E>)
      expected(unexpected<G>&& e) noexcept(std::is_nothrow_constructible_v<E, G>)
      : base(unexpect, std::move(e).error()) {}

  template <typename... Args>
    requires std::constructible_from<E, Args...>
  constexpr explicit expected(unexpect_t, Args&&... args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : base(unexpect, std::forward<Args>(args)...) {}

  constexpr expected& operator=(const expected& other)
    requires(std::is_copy_constructible_v<E> &&
             std::is_copy_assignable_v<E>)
  {
    if (this->has_val_ && !other.has_val_) {
      std::construct_at(std::addressof(this->err_), other.err_);
      this->has_val_ = false;
    }
    else if (!this->has_val_ && other.has_val_) {
      std::destroy_at(std::addressof(this->err_));
      this->has_val_ = true;
    }
    else if (!this->has_val_ && !other.has_val_) {
      this->err_ = other.err_;
    }
    return *this;
  }

  constexpr expected& operator=(expected&& other) noexcept(
      std::is_nothrow_move_constructible_v<E>&&
          std::is_nothrow_move_assignable_v<E>)
    requires(std::is_move_constructible_v<E> &&
             std::is_move_assignable_v<E>)
  {
    if (this->has_val_ && !other.has_val_) {
      std::construct_at(std::addressof(this->err_), std::move(other.err_));
      this->has_val_ = false;
    }
    else if (!this->has_val_ && other.has_val_) {
      std::destroy_at(std::addressof(this->err_));
      this->has_val_ = true;
    }
    else if (!this->has_val_ && !other.has_val_) {
      this->err_ = std::move(other.err_);
    }
    return *this;
  }

  template <typename G>
    requires(std::constructible_from<E, const G&> &&
             std::assignable_from<E&, const G&>)
  constexpr expected& operator=(const unexpected<G>& e) {
    if (this->has_val_) {
      std::construct_at(std::addressof(this->err_), e.error());
      this->has_val_ = false;
    }
    else {
      this->err_ = e.error();
    }
    return *this;
  }

  template <typename G>
    requires(std::constructible_from<E, G> && std::assignable_from<E&, G>)
  constexpr expected& operator=(unexpected<G>&& e) {
    if (this->has_val_) {
      std::construct_at(std::addressof(this->err_), std::move(e).error());
      this->has_val_ = false;
    }
    else {
      this->err_ = std::move(e).error();
    }
    return *this;
  }

  constexpr void swap(expected& other) noexcept(
      std::is_nothrow_move_constructible_v<E>&& std::is_nothrow_swappable_v<E>)
    requires(std::is_swappable_v<E> && std::is_move_constructible_v<E>)
  {
    if (this->has_val_ && other.has_val_) {
      return;
    }
    if (!this->has_val_ && !other.has_val_) {
      using std::swap;
      swap(this->err_, other.err_);
    }
    else if (this->has_val_) {
      std::construct_at(std::addressof(this->err_), std::move(other.err_));
      this->has_val_ = false;
      std::destroy_at(std::addressof(other.err_));
      other.has_val_ = true;
    }
    else {
      other.swap(*this);
    }
  }

  friend constexpr void swap(expected& x,
                             expected& y) noexcept(noexcept(x.swap(y)))
    requires requires { x.swap(y); }
  {
    x.swap(y);
  }

  constexpr void emplace() noexcept {
    if (!this->has_val_) {
      std::destroy_at(std::addressof(this->err_));
      this->has_val_ = true;
    }
  }

  [[nodiscard]] constexpr bool has_value() const noexcept {
    return this->has_val_;
  }
  [[nodiscard]] constexpr explicit operator bool() const noexcept {
    return this->has_val_;
  }
  constexpr void operator*() const noexcept {}

  constexpr void value() const& {
    if (!this->has_val_) {
      detail::throw_bad_expected(this->err_);
    }
  }
  constexpr void value() && {
    if (!this->has_val_) {
      detail::throw_bad_expected(std::move(this->err_));
    }
  }

  [[nodiscard]] constexpr const E& error() const& noexcept {
    return this->err_;
  }
  [[nodiscard]] constexpr E& error() & noexcept { return this->err_; }
  [[nodiscard]] constexpr const E&& error() const&& noexcept {
    return std::move(this->err_);
  }
  [[nodiscard]] constexpr E&& error() && noexcept {
    return std::move(this->err_);
  }

  template <typename G = E>
  [[nodiscard]] constexpr E error_or(G&& default_err) const& {
    return this->has_val_ ? static_cast<E>(std::forward<G>(default_err))
                          : this->err_;
  }

  template <typename G = E>
  [[nodiscard]] constexpr E error_or(G&& default_err) && {
    return this->has_val_ ? static_cast<E>(std::forward<G>(default_err))
                          : std::move(this->err_);
  }

  template <typename F>
  constexpr auto and_then(F&& f) & {
    using U = std::remove_cvref_t<std::invoke_result_t<F>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f));
    }
    return U(unexpect, this->err_);
  }

  template <typename F>
  constexpr auto and_then(F&& f) const& {
    using U = std::remove_cvref_t<std::invoke_result_t<F>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f));
    }
    return U(unexpect, this->err_);
  }

  template <typename F>
  constexpr auto and_then(F&& f) && {
    using U = std::remove_cvref_t<std::invoke_result_t<F>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f));
    }
    return U(unexpect, std::move(this->err_));
  }

  template <typename F>
  constexpr auto and_then(F&& f) const&& {
    using U = std::remove_cvref_t<std::invoke_result_t<F>>;
    static_assert(detail::is_expected_v<U>,
                  "and_then callback must return an expected");
    if (this->has_val_) {
      return std::invoke(std::forward<F>(f));
    }
    return U(unexpect, std::move(this->err_));
  }

  template <typename F>
  constexpr auto transform(F&& f) & {
    using U = std::remove_cv_t<std::invoke_result_t<F>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f));
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, this->err_);
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(std::in_place, std::invoke(std::forward<F>(f)));
      }
      return expected<U, E>(unexpect, this->err_);
    }
  }

  template <typename F>
  constexpr auto transform(F&& f) const& {
    using U = std::remove_cv_t<std::invoke_result_t<F>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f));
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, this->err_);
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(std::in_place, std::invoke(std::forward<F>(f)));
      }
      return expected<U, E>(unexpect, this->err_);
    }
  }

  template <typename F>
  constexpr auto transform(F&& f) && {
    using U = std::remove_cv_t<std::invoke_result_t<F>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f));
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, std::move(this->err_));
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(std::in_place, std::invoke(std::forward<F>(f)));
      }
      return expected<U, E>(unexpect, std::move(this->err_));
    }
  }

  template <typename F>
  constexpr auto transform(F&& f) const&& {
    using U = std::remove_cv_t<std::invoke_result_t<F>>;
    if constexpr (std::is_void_v<U>) {
      if (this->has_val_) {
        std::invoke(std::forward<F>(f));
        return expected<void, E>();
      }
      return expected<void, E>(unexpect, std::move(this->err_));
    }
    else {
      if (this->has_val_) {
        return expected<U, E>(std::in_place, std::invoke(std::forward<F>(f)));
      }
      return expected<U, E>(unexpect, std::move(this->err_));
    }
  }

  template <typename F>
  constexpr auto or_else(F&& f) & {
    using G = std::remove_cvref_t<std::invoke_result_t<F, E&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G();
    }
    return std::invoke(std::forward<F>(f), this->err_);
  }

  template <typename F>
  constexpr auto or_else(F&& f) const& {
    using G = std::remove_cvref_t<std::invoke_result_t<F, const E&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G();
    }
    return std::invoke(std::forward<F>(f), this->err_);
  }

  template <typename F>
  constexpr auto or_else(F&& f) && {
    using G = std::remove_cvref_t<std::invoke_result_t<F, E&&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G();
    }
    return std::invoke(std::forward<F>(f), std::move(this->err_));
  }

  template <typename F>
  constexpr auto or_else(F&& f) const&& {
    using G = std::remove_cvref_t<std::invoke_result_t<F, const E&&>>;
    static_assert(detail::is_expected_v<G>,
                  "or_else callback must return an expected");
    if (this->has_val_) {
      return G();
    }
    return std::invoke(std::forward<F>(f), std::move(this->err_));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) & {
    using G = std::remove_cv_t<std::invoke_result_t<F, E&>>;
    if (this->has_val_) {
      return expected<void, G>();
    }
    return expected<void, G>(unexpect,
                             std::invoke(std::forward<F>(f), this->err_));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) const& {
    using G = std::remove_cv_t<std::invoke_result_t<F, const E&>>;
    if (this->has_val_) {
      return expected<void, G>();
    }
    return expected<void, G>(unexpect,
                             std::invoke(std::forward<F>(f), this->err_));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) && {
    using G = std::remove_cv_t<std::invoke_result_t<F, E&&>>;
    if (this->has_val_) {
      return expected<void, G>();
    }
    return expected<void, G>(
        unexpect, std::invoke(std::forward<F>(f), std::move(this->err_)));
  }

  template <typename F>
  constexpr auto transform_error(F&& f) const&& {
    using G = std::remove_cv_t<std::invoke_result_t<F, const E&&>>;
    if (this->has_val_) {
      return expected<void, G>();
    }
    return expected<void, G>(
        unexpect, std::invoke(std::forward<F>(f), std::move(this->err_)));
  }

  template <typename E2>
  friend constexpr bool operator==(const expected& x,
                                   const expected<void, E2>& y) {
    if (x.has_value() != y.has_value()) {
      return false;
    }
    return x.has_value() || (x.error() == y.error());
  }

  template <typename E2>
  friend constexpr bool operator==(const expected& x,
                                   const unexpected<E2>& e) {
    return !x.has_value() && static_cast<bool>(x.error() == e.error());
  }
};

}  // namespace ormcxx
