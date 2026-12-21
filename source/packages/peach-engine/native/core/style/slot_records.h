#ifndef PEACH_CORE_STYLE_SLOT_RECORDS_H_
#define PEACH_CORE_STYLE_SLOT_RECORDS_H_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

namespace peach_style_store {

template <typename T>
class SlotRecords {
 public:
  size_t size() const { return size_; }
  size_t count() const { return count_; }
  bool empty() const { return count_ == 0; }
  void clear() {
    pages_.clear();
    size_ = 0;
    count_ = 0;
  }
  template <class Fn>
  void forEach(Fn&& fn) const {
    if (!count_) return;
    for (size_t p = 0; p < pages_.size(); ++p) {
      const auto& page = pages_[p];
      if (!page) continue;
      uint64_t mask = page->present;
      while (mask) {
        const unsigned idx = static_cast<unsigned>(std::countr_zero(mask));
        mask &= mask - 1;
        fn(static_cast<int>(p * kPageSize + idx), page->items[idx]);
      }
    }
  }
  void resize(size_t size) {
    pages_.resize((size + kPageSize - 1) / kPageSize);
    size_ = size;
  }
  T& write(size_t slot) {
    auto& page = pages_[slot / kPageSize];
    if (!page) page = std::make_unique<Page>();
    const size_t idx = slot & (kPageSize - 1);
    const uint64_t bit = uint64_t{1} << idx;
    if (!(page->present & bit)) {
      page->present |= bit;
      ++count_;
    }
    return page->items[idx];
  }
  const T* find(size_t slot) const {
    if (!count_ || slot >= size_) return nullptr;
    const auto& page = pages_[slot / kPageSize];
    if (!page) return nullptr;
    const size_t idx = slot & (kPageSize - 1);
    return (page->present & (uint64_t{1} << idx)) ? &page->items[idx] : nullptr;
  }
  T* find(size_t slot) {
    if (!count_ || slot >= size_) return nullptr;
    auto& page = pages_[slot / kPageSize];
    if (!page) return nullptr;
    const size_t idx = slot & (kPageSize - 1);
    return (page->present & (uint64_t{1} << idx)) ? &page->items[idx] : nullptr;
  }
  const T& read(size_t slot) const {
    static const T empty{};
    if (!count_ || slot >= size_) return empty;
    const auto& page = pages_[slot / kPageSize];
    if (!page) return empty;
    const size_t idx = slot & (kPageSize - 1);
    return (page->present & (uint64_t{1} << idx)) ? page->items[idx] : empty;
  }
  void reset(size_t slot) {
    if (!count_ || slot >= size_) return;
    auto& page = pages_[slot / kPageSize];
    if (!page) return;
    const size_t idx = slot & (kPageSize - 1);
    const uint64_t bit = uint64_t{1} << idx;
    if (!(page->present & bit)) return;
    page->present &= ~bit;
    --count_;
    page->items[idx] = T{};
  }
  template <class Fn>
  void resetWith(size_t slot, Fn&& fn) {
    if (!count_ || slot >= size_) return;
    auto& page = pages_[slot / kPageSize];
    if (!page) return;
    const size_t idx = slot & (kPageSize - 1);
    const uint64_t bit = uint64_t{1} << idx;
    if (!(page->present & bit)) return;
    page->present &= ~bit;
    --count_;
    fn(page->items[idx]);
  }

 private:
  static constexpr size_t kPageSize = 64;
  struct Page {
    uint64_t present = 0;
    std::array<T, kPageSize> items{};
  };
  size_t size_ = 0;
  size_t count_ = 0;
  std::vector<std::unique_ptr<Page>> pages_;
};

// packed per-slot store with stable element addresses and free-list reuse
template <typename T>
class SlotPool {
 public:
  const T* find(int slot) const {
    if (slot < 0 || static_cast<size_t>(slot) >= index_.size()) return nullptr;
    const uint32_t at = index_[static_cast<size_t>(slot)];
    return at ? &items_[at - 1] : nullptr;
  }
  T* find(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= index_.size()) return nullptr;
    const uint32_t at = index_[static_cast<size_t>(slot)];
    return at ? &items_[at - 1] : nullptr;
  }
  template <class Init>
  T& write(int slot, Init&& init) {
    const auto s = static_cast<size_t>(slot);
    if (s >= index_.size()) index_.resize(s + 1, 0);
    if (uint32_t at = index_[s]) return items_[at - 1];
    uint32_t pos;
    if (!free_.empty()) {
      pos = free_.back();
      free_.pop_back();
      items_[pos] = init();
    } else {
      pos = static_cast<uint32_t>(items_.size());
      items_.push_back(init());
    }
    index_[s] = pos + 1;
    return items_[pos];
  }
  T& write(int slot) {
    return write(slot, [] { return T{}; });
  }
  void erase(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= index_.size()) return;
    const uint32_t at = index_[static_cast<size_t>(slot)];
    if (!at) return;
    index_[static_cast<size_t>(slot)] = 0;
    items_[at - 1] = T{};
    free_.push_back(at - 1);
  }

 private:
  std::vector<uint32_t> index_;
  std::deque<T> items_;
  std::vector<uint32_t> free_;
};

}  // namespace peach_style_store
#endif
