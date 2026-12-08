#pragma once

#include <atomic>
#include <type_traits>

namespace peach {

// android ndk 27.1 libc++ omits std::atomic_ref; wrap compiler __atomic builtins
// on aligned integer words so ndk, emscripten and apple clang share one path.
constexpr int builtinMemoryOrder(std::memory_order order) noexcept {
  switch (order) {
    case std::memory_order_relaxed: return __ATOMIC_RELAXED;
    case std::memory_order_consume: return __ATOMIC_CONSUME;
    case std::memory_order_acquire: return __ATOMIC_ACQUIRE;
    case std::memory_order_release: return __ATOMIC_RELEASE;
    case std::memory_order_acq_rel: return __ATOMIC_ACQ_REL;
    case std::memory_order_seq_cst: return __ATOMIC_SEQ_CST;
  }
  return __ATOMIC_SEQ_CST;
}

template <typename T>
class AtomicWord {
  static_assert(std::is_integral_v<T> && !std::is_const_v<T>,
                "AtomicWord requires a mutable integral word");
  static_assert(sizeof(T) == 4 || sizeof(T) == 8,
                "AtomicWord requires a 32- or 64-bit word");

 public:
  explicit AtomicWord(T& ref) noexcept : ptr_(&ref) {}

  T load(std::memory_order order = std::memory_order_seq_cst) const noexcept {
    return __atomic_load_n(ptr_, builtinMemoryOrder(order));
  }

  void store(T value, std::memory_order order = std::memory_order_seq_cst) const noexcept {
    __atomic_store_n(ptr_, value, builtinMemoryOrder(order));
  }

  T fetch_add(T delta, std::memory_order order = std::memory_order_seq_cst) const noexcept {
    return __atomic_fetch_add(ptr_, delta, builtinMemoryOrder(order));
  }

  T fetch_sub(T delta, std::memory_order order = std::memory_order_seq_cst) const noexcept {
    return __atomic_fetch_sub(ptr_, delta, builtinMemoryOrder(order));
  }

  T exchange(T value, std::memory_order order = std::memory_order_seq_cst) const noexcept {
    return __atomic_exchange_n(ptr_, value, builtinMemoryOrder(order));
  }

 private:
  T* ptr_;
};

template <typename T>
AtomicWord(T&) -> AtomicWord<T>;

}  // namespace peach
