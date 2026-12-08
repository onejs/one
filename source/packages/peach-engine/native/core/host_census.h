#ifndef PEACH_CORE_HOST_CENSUS_H_
#define PEACH_CORE_HOST_CENSUS_H_

#if defined(PEACH_HOST_CENSUS) && defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
#define PEACH_HOST_CENSUS_COUNTING
#include <atomic>
#include <cstdint>
#include <cstring>

// calls from wasm into javascript per host import, split by the native entry on
// the stack: a frame entry, an input event entry, or anything else
namespace peach::host_census {

enum Context : uint8_t { kOther = 0, kFrame = 1, kEvent = 2, kContexts = 3 };

inline constexpr uint32_t kSlots = 1024;

// an entry counts one import, or one import from one native call site
struct Entry {
  std::atomic<const char*> name{nullptr};
  const char* file = nullptr;
  uint32_t line = 0;
  std::atomic<uint64_t> calls[kContexts]{};
};

inline Entry entries[kSlots];
inline std::atomic<uint32_t> used{0};
inline std::atomic<uint64_t> scopes[kContexts]{};
inline thread_local Context context = kOther;

inline uint32_t slot(const char* name) {
  const uint32_t n = used.load(std::memory_order_acquire);
  for (uint32_t i = 0; i < n && i < kSlots; ++i) {
    const char* known = entries[i].name.load(std::memory_order_acquire);
    if (known && !entries[i].file && std::strcmp(known, name) == 0) return i;
  }
  const uint32_t i = used.fetch_add(1, std::memory_order_acq_rel);
  if (i >= kSlots) __builtin_trap();
  entries[i].name.store(name, std::memory_order_release);
  return i;
}

inline void count(uint32_t i) { entries[i].calls[context].fetch_add(1, std::memory_order_relaxed); }

// counts name called from file:line; sites compare by pointer, so one site
// seen from two translation units reads as two rows the reader merges by text
inline void countSite(const char* name, const char* file, uint32_t line) {
  const uint32_t n = used.load(std::memory_order_acquire);
  for (uint32_t i = 0; i < n && i < kSlots; ++i) {
    Entry& entry = entries[i];
    if (entry.name.load(std::memory_order_acquire) == name && entry.file == file &&
        entry.line == line)
      return count(i);
  }
  const uint32_t i = used.fetch_add(1, std::memory_order_acq_rel);
  if (i >= kSlots) __builtin_trap();
  entries[i].file = file;
  entries[i].line = line;
  entries[i].name.store(name, std::memory_order_release);
  count(i);
}

// the outermost entry names the context; a frame inside an event stays an event
struct Scope {
  bool outer;
  explicit Scope(Context kind) : outer(context == kOther) {
    if (!outer) return;
    context = kind;
    scopes[kind].fetch_add(1, std::memory_order_relaxed);
  }
  ~Scope() {
    if (outer) context = kOther;
  }
};

}  // namespace peach::host_census

#define PEACH_HOST_FRAME_SCOPE ::peach::host_census::Scope peachHostCensusScope(::peach::host_census::kFrame)
#define PEACH_HOST_EVENT_SCOPE ::peach::host_census::Scope peachHostCensusScope(::peach::host_census::kEvent)
#else
#define PEACH_HOST_FRAME_SCOPE
#define PEACH_HOST_EVENT_SCOPE
#endif

#if defined(PEACH_HOST_CENSUS_COUNTING) && defined(PEACH_HOST_CENSUS_SITES)
#define PEACH_HOST_CENSUS_SITES_ON
#define PEACH_HOST_SITE(...) ::peach::host_census::countSite(__VA_ARGS__)
#else
#define PEACH_HOST_SITE(...)
#endif

#endif  // PEACH_CORE_HOST_CENSUS_H_
