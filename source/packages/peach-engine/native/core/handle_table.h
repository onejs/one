#ifndef PEACH_CORE_HANDLE_TABLE_H_
#define PEACH_CORE_HANDLE_TABLE_H_

// the instances a native extension hands javascript as 32-bit handles: the
// slot in the low 20 bits and its generation above, never zero or negative.
// instances keep their address for life. releasing a stale handle does
// nothing; using one stops the module by name instead of reaching a freed or
// reused slot. state kept beside the table indexes by `slot`.

#include <stdint.h>

#include <memory>
#include <utility>
#include <vector>

#include "../fatal.h"

namespace peach {

template <typename T> class HandleTable {
 public:
  template <typename... Args> int create(Args&&... args) {
    int slot;
    if (free_.empty()) {
      slot = static_cast<int>(slots_.size());
      if (slot > kSlotMask) peach_fatal("a handle table outgrew its slot bits");
      slots_.emplace_back();
    } else {
      slot = free_.back();
      free_.pop_back();
    }
    slots_[slot].value = std::make_unique<T>(std::forward<Args>(args)...);
    return (static_cast<int>(slots_[slot].generation) << kSlotBits) | slot;
  }

  // the released slot, or -1 for a stale handle
  int release(int handle) {
    Slot* slot = find(handle);
    if (!slot) return -1;
    slot->value.reset();
    slot->generation = slot->generation == kGenerationMask ? 1 : slot->generation + 1;
    free_.push_back(handle & kSlotMask);
    return handle & kSlotMask;
  }

  T* get(int handle) {
    Slot* slot = find(handle);
    return slot ? slot->value.get() : nullptr;
  }

  T& operator[](int handle) { return *live(handle).value; }

  int slot(int handle) {
    live(handle);
    return handle & kSlotMask;
  }

  template <typename Visitor> void forEach(Visitor&& visitor) {
    for (Slot& slot : slots_)
      if (slot.value) visitor(*slot.value);
  }

 private:
  static constexpr int kSlotBits = 20;
  static constexpr int kSlotMask = (1 << kSlotBits) - 1;
  static constexpr uint32_t kGenerationMask = (1u << (31 - kSlotBits)) - 1;

  struct Slot {
    uint32_t generation = 1;
    std::unique_ptr<T> value;
  };

  Slot* find(int handle) {
    if (handle <= 0) return nullptr;
    const int slot = handle & kSlotMask;
    if (slot >= static_cast<int>(slots_.size())) return nullptr;
    Slot& entry = slots_[slot];
    if (!entry.value || entry.generation != static_cast<uint32_t>(handle) >> kSlotBits) return nullptr;
    return &entry;
  }

  Slot& live(int handle) {
    Slot* slot = find(handle);
    if (!slot) peach_fatal("a released or unknown native handle");
    return *slot;
  }

  std::vector<Slot> slots_;
  std::vector<int> free_;
};

}  // namespace peach

#endif  // PEACH_CORE_HANDLE_TABLE_H_
