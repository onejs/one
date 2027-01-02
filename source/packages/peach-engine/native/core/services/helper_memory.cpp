// the heap of one native helper (canvaskit-service-module.ts). every helper of a realm lives
// in one memory, each linked for its own range of it.
#include <cstdint>

extern "C" {
extern unsigned char __heap_base;
// where this helper's range ends
uintptr_t peach_helper_memory_end();
// adds pages behind every helper, refreshes the heap views of all of them and returns the first
// new page, or -1 when the memory cannot grow
int32_t peach_helper_memory_grow(uint32_t pages);

void* sbrk(intptr_t bytes) {
  constexpr uintptr_t kPage = 65536, kGrowPages = 16;
  static uintptr_t at = 0, end = 0;
  if (!at) {
    at = reinterpret_cast<uintptr_t>(&__heap_base);
    end = peach_helper_memory_end();
  }
  if (bytes <= 0) return reinterpret_cast<void*>(at);
  const uintptr_t size = static_cast<uintptr_t>(bytes);
  if (size > end - at) {
    // the range is used up. more comes from the end of the memory, behind every other helper,
    // and both allocators take a block that does not follow their last one.
    const uintptr_t needed = size / kPage + 1;
    const uintptr_t pages = needed > kGrowPages ? needed : kGrowPages;
    const int32_t before = peach_helper_memory_grow(static_cast<uint32_t>(pages));
    if (before < 0) return reinterpret_cast<void*>(-1);
    const uintptr_t start = static_cast<uintptr_t>(before) * kPage;
    if (start != end) at = start;
    end = start + pages * kPage;
  }
  const uintptr_t block = at;
  at += size;
  return reinterpret_cast<void*>(block);
}
}
