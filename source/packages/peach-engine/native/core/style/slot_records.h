#ifndef PEACH_CORE_STYLE_SLOT_RECORDS_H_
#define PEACH_CORE_STYLE_SLOT_RECORDS_H_

#include <array>
#include <bit>
#include <cstddef>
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

}  // namespace peach_style_store
#endif
