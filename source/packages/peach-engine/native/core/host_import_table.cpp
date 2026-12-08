#include "host_import_table.h"
#include "host_now.h"

#ifdef PEACH_GUEST
#include "host_handle.h"
#else
#include "value_codec.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

#ifndef PEACH_GUEST
inline double monotonicMs() {
  return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

inline double epochMs() {
  return std::chrono::duration<double, std::milli>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

inline void* argPtr(const double* args, int count, int index) {
  if (!args || index < 0 || index >= count) return nullptr;
  return reinterpret_cast<void*>(static_cast<uintptr_t>(args[index]));
}

inline const char* argStr(const double* args, int count, int index) {
  return static_cast<const char*>(argPtr(args, count, index));
}

inline int32_t argI32(const double* args, int count, int index) {
  return (args && index >= 0 && index < count) ? static_cast<int32_t>(args[index]) : 0;
}

inline uint32_t argU32(const double* args, int count, int index) {
  return (args && index >= 0 && index < count) ? static_cast<uint32_t>(args[index]) : 0;
}

inline double argF64(const double* args, int count, int index) {
  return (args && index >= 0 && index < count) ? args[index] : 0.0;
}

inline double retPtr(const void* p) {
  return static_cast<double>(reinterpret_cast<uintptr_t>(p));
}

inline double framedUndefined() {
  thread_local peach::value::Writer writer;
  return retPtr(writer.frame(peach::value::Value()));
}

inline double framedEmptyArray() {
  thread_local peach::value::Writer writer;
  return retPtr(writer.frame(peach::value::Value::array()));
}

inline double framedNumber(double v) {
  thread_local peach::value::Writer writer;
  return retPtr(writer.frame(peach::value::Value(v)));
}

inline double framedText(const char* s) {
  thread_local peach::value::Writer writer;
  return retPtr(writer.frame(peach::value::Value(std::string(s ? s : ""))));
}

#endif

// ---------------------------------------------------------------------------
// Native handle table (replaces src/engine/native-handles.ts, zero JS)
// ---------------------------------------------------------------------------

enum class HandleKind : uint8_t {
  kNone = 0,
  kBytes = 1,
  kString = 2,
  kCallable = 3,
  kOpaque = 4,
};

struct HandleEntry {
  HandleKind kind = HandleKind::kNone;
  uint8_t opaqueTag = 0;
  uint32_t refs = 0;
  void* ptr = nullptr;
  peach_host_deleter_fn deleter = nullptr;
  peach_host_callable_fn callable = nullptr;
  void* callableUser = nullptr;
  std::vector<uint8_t> bytes;
  std::string text;
};

struct HandleTable {
  std::mutex mu;
  peach_host_handle nextId = 1;
  std::unordered_map<peach_host_handle, HandleEntry> entries;

  static HandleTable& instance() {
    static auto* table = new HandleTable();
    return *table;
  }

  peach_host_handle allocate(HandleEntry&& entry) {
    std::lock_guard<std::mutex> lock(mu);
    entry.refs = 1;
    peach_host_handle id = nextId++;
    if (id == 0) id = nextId++;
    while (entries.find(id) != entries.end()) {
      id = nextId++;
      if (id == 0) id = nextId++;
    }
    entries.emplace(id, std::move(entry));
    return id;
  }

  peach_host_handle retain(peach_host_handle handle) {
    if (!handle) return 0;
    std::lock_guard<std::mutex> lock(mu);
    auto it = entries.find(handle);
    if (it == entries.end()) return 0;
    ++it->second.refs;
    return handle;
  }

  void release(peach_host_handle handle) {
    if (!handle) return;
    peach_host_deleter_fn deleter = nullptr;
    void* ptr = nullptr;
    {
      std::lock_guard<std::mutex> lock(mu);
      auto it = entries.find(handle);
      if (it == entries.end()) return;
      if (it->second.refs > 1) {
        --it->second.refs;
        return;
      }
      deleter = it->second.deleter;
      ptr = it->second.ptr;
      entries.erase(it);
    }
    if (deleter && ptr) deleter(ptr);
  }

  bool same(peach_host_handle a, peach_host_handle b) {
    if (a == b) return true;
    std::lock_guard<std::mutex> lock(mu);
    auto ia = entries.find(a);
    auto ib = entries.find(b);
    if (ia == entries.end() || ib == entries.end()) return false;
    const auto& ea = ia->second;
    const auto& eb = ib->second;
    if (ea.kind != eb.kind) return false;
    switch (ea.kind) {
      case HandleKind::kNone: return true;
      case HandleKind::kString: return ea.text == eb.text;
      case HandleKind::kBytes: return ea.bytes == eb.bytes;
      case HandleKind::kCallable:
        return ea.callable == eb.callable && ea.callableUser == eb.callableUser;
      case HandleKind::kOpaque:
        return ea.opaqueTag == eb.opaqueTag && ea.ptr != nullptr && ea.ptr == eb.ptr;
    }
    return false;
  }

  double call(peach_host_handle callee, peach_host_handle receiver,
              const double* args, uint32_t count) {
    peach_host_callable_fn fn = nullptr;
    void* user = nullptr;
    {
      std::lock_guard<std::mutex> lock(mu);
      auto it = entries.find(callee);
      if (it == entries.end() || it->second.kind != HandleKind::kCallable) return NAN;
      fn = it->second.callable;
      user = it->second.callableUser;
    }
    return fn ? fn(user, receiver, args, count) : NAN;
  }

  uint32_t copyBytes(peach_host_handle handle, uint8_t* dst, uint32_t cap) {
    std::lock_guard<std::mutex> lock(mu);
    auto it = entries.find(handle);
    if (it == entries.end()) return 0;
    const uint8_t* src = nullptr;
    size_t len = 0;
    if (it->second.kind == HandleKind::kBytes) {
      src = it->second.bytes.data();
      len = it->second.bytes.size();
    } else if (it->second.kind == HandleKind::kString) {
      src = reinterpret_cast<const uint8_t*>(it->second.text.data());
      len = it->second.text.size();
    } else {
      return 0;
    }
    if (dst && cap > 0 && len > 0) {
      std::memcpy(dst, src, std::min<size_t>(len, cap));
    }
    return static_cast<uint32_t>(len);
  }

  void* getOpaque(peach_host_handle handle, uint8_t expectedTag) {
    std::lock_guard<std::mutex> lock(mu);
    auto it = entries.find(handle);
    if (it == entries.end() || it->second.kind != HandleKind::kOpaque) return nullptr;
    if (expectedTag != 0 && it->second.opaqueTag != expectedTag) return nullptr;
    return it->second.ptr;
  }

  void clear() {
    std::vector<std::pair<peach_host_deleter_fn, void*>> doom;
    {
      std::lock_guard<std::mutex> lock(mu);
      for (auto& [_, e] : entries) {
        if (e.deleter && e.ptr) doom.emplace_back(e.deleter, e.ptr);
      }
      entries.clear();
    }
    for (auto& [fn, ptr] : doom) fn(ptr);
  }
};

#ifndef PEACH_GUEST
// ---------------------------------------------------------------------------
// Bound host callback structs & runtime dispatch state
// ---------------------------------------------------------------------------

peach_host_one_callbacks gOne{};
peach_host_frame_callbacks gFrame{};

std::atomic<int> gStrict{1};
std::atomic<uint64_t> gUnhandledCount{0};

int asciiLocaleCompare(const char* a, const char* b) {
  if (!a && !b) return 0;
  if (!a) return -1;
  if (!b) return 1;
  const auto* pa = reinterpret_cast<const unsigned char*>(a);
  const auto* pb = reinterpret_cast<const unsigned char*>(b);
  while (*pa && *pb) {
    unsigned char ca = *pa;
    unsigned char cb = *pb;
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
    if (ca != cb) return ca < cb ? -1 : 1;
    ++pa;
    ++pb;
  }
  if (*pa != *pb) return *pa < *pb ? -1 : 1;
  return std::strcmp(a, b);
}

// ===========================================================================
// Built-in native answers (ordered by phase: per-frame, per-touch, per-commit, boot)
// ===========================================================================

// --- Phase 1: Per-frame ---

double fn_peach_host_now(void*, const double*, int) { return peach::hostNow(); }

double fn_peach_backings_released(void*, const double* a, int n) {
  if (gFrame.backings_released) {
    return retPtr(gFrame.backings_released(gFrame.user, argU32(a, n, 0)));
  }
  return framedEmptyArray();
}
double fn_peach_backings_acquire(void*, const double* a, int n) {
  if (gFrame.backings_acquire) gFrame.backings_acquire(gFrame.user, argU32(a, n, 0), argF64(a, n, 1));
  return 0.0;
}
double fn_peach_backings_release(void*, const double* a, int n) {
  if (gFrame.backings_release) gFrame.backings_release(gFrame.user, argU32(a, n, 0), argF64(a, n, 1));
  return 0.0;
}
double fn_peach_backings_layer_texture(void*, const double* a, int n) {
  if (gFrame.backings_layer_texture) {
    return retPtr(gFrame.backings_layer_texture(gFrame.user, argU32(a, n, 0), argU32(a, n, 1),
                                                argU32(a, n, 2), argF64(a, n, 3), argF64(a, n, 4),
                                                argF64(a, n, 5)));
  }
  return framedEmptyArray();
}
double fn_peach_backings_retire_scratch(void*, const double* a, int n) {
  if (gFrame.backings_retire_scratch) {
    gFrame.backings_retire_scratch(gFrame.user, argU32(a, n, 0), argU32(a, n, 1));
  }
  return 0.0;
}
double fn_peach_backings_surface_pointer(void*, const double* a, int n) {
  return gFrame.backings_surface_pointer
             ? gFrame.backings_surface_pointer(gFrame.user, argU32(a, n, 0), argU32(a, n, 1))
             : 0.0;
}
double fn_peach_backings_image_pointer(void*, const double* a, int n) {
  return gFrame.backings_image_pointer
             ? gFrame.backings_image_pointer(gFrame.user, argU32(a, n, 0), argU32(a, n, 1))
             : 0.0;
}
double fn_peach_backings_contents(void*, const double* a, int n) {
  if (gFrame.backings_contents) {
    return gFrame.backings_contents(gFrame.user, argU32(a, n, 0), argU32(a, n, 1),
                                    static_cast<const uint32_t*>(argPtr(a, n, 2)),
                                    argI32(a, n, 3), argI32(a, n, 4));
  }
  return 0.0;
}
double fn_peach_backings_record(void*, const double* a, int n) {
  return gFrame.backings_record
             ? gFrame.backings_record(gFrame.user, argU32(a, n, 0), argU32(a, n, 1))
             : 1.0;
}

double fn_peach_font_locale_compare(void*, const double* a, int n) {
  return static_cast<double>(asciiLocaleCompare(argStr(a, n, 0), argStr(a, n, 1)));
}
double fn_peach_system_font_fetch(void*, const double* a, int n) {
  if (gFrame.system_font_fetch) {
    gFrame.system_font_fetch(gFrame.user, argI32(a, n, 0), argStr(a, n, 1), argStr(a, n, 2));
  }
  return 0.0;
}
double fn_peach_language_font_fetch(void*, const double* a, int n) {
  if (gFrame.language_font_fetch) {
    gFrame.language_font_fetch(gFrame.user, argI32(a, n, 0), argStr(a, n, 1), argStr(a, n, 2),
                               argStr(a, n, 3));
  }
  return 0.0;
}

double fn_peach_rotation_surfaces(void*, const double*, int) { return framedEmptyArray(); }
double fn_peach_rotation_layout(void*, const double*, int) { return -1.0; }
double fn_peach_rotation_surface(void*, const double*, int) { return -1.0; }

// --- Phase 4: Boot ---

double fn_peach_site_origin(void*, const double* a, int n) {
  char* buf = static_cast<char*>(argPtr(a, n, 0));
  const int cap = argI32(a, n, 1);
  static constexpr char kOrigin[] = "peach-desktop";
  const int len = static_cast<int>(sizeof(kOrigin) - 1);
  if (buf && cap > 0) {
    const int copyLen = std::min(len, cap - 1);
    std::memcpy(buf, kOrigin, static_cast<size_t>(copyLen));
    buf[copyLen] = '\0';
  }
  return static_cast<double>(len);
}
double fn_peach_app_config_resolve(void*, const double*, int) { return framedUndefined(); }

// Shared answer for optional browser services and legacy hooks that are
// inactive in a zero-JS Duo host.
double fn_zero(void*, const double*, int) { return 0.0; }

// ===========================================================================
// Master table (MUST stay sorted lexicographically by name for binary search)
// ===========================================================================

#define PEACH_HOST_NATIVE_LIST(X)                                                    \
  X(peachAuxPointerHost, PEACH_HOST_PHASE_TOUCH, fn_zero)                            \
  X(peachPaintBoxInputs, PEACH_HOST_PHASE_FRAME, fn_zero)                            \
  X(peachPaintGlassInput, PEACH_HOST_PHASE_FRAME, fn_zero)                           \
  X(peachPaintInputs, PEACH_HOST_PHASE_FRAME, fn_zero)                               \
  X(peach_app_config_resolve, PEACH_HOST_PHASE_BOOT, fn_peach_app_config_resolve)    \
  X(peach_app_handler_invoke, PEACH_HOST_PHASE_TOUCH, fn_zero)                       \
  X(peach_app_object_live, PEACH_HOST_PHASE_COMMIT, fn_zero)                         \
  X(peach_backings_acquire, PEACH_HOST_PHASE_FRAME, fn_peach_backings_acquire)       \
  X(peach_backings_contents, PEACH_HOST_PHASE_FRAME, fn_peach_backings_contents)     \
  X(peach_backings_image_pointer, PEACH_HOST_PHASE_FRAME, fn_peach_backings_image_pointer) \
  X(peach_backings_layer_texture, PEACH_HOST_PHASE_FRAME, fn_peach_backings_layer_texture) \
  X(peach_backings_record, PEACH_HOST_PHASE_FRAME, fn_peach_backings_record)         \
  X(peach_backings_release, PEACH_HOST_PHASE_FRAME, fn_peach_backings_release)       \
  X(peach_backings_released, PEACH_HOST_PHASE_FRAME, fn_peach_backings_released)     \
  X(peach_backings_retire_scratch, PEACH_HOST_PHASE_FRAME, fn_peach_backings_retire_scratch) \
  X(peach_backings_surface_pointer, PEACH_HOST_PHASE_FRAME, fn_peach_backings_surface_pointer) \
  X(peach_font_locale_compare, PEACH_HOST_PHASE_FRAME, fn_peach_font_locale_compare) \
  X(peach_host_now, PEACH_HOST_PHASE_FRAME, fn_peach_host_now)                       \
  X(peach_language_font_fetch, PEACH_HOST_PHASE_FRAME, fn_peach_language_font_fetch) \
  X(peach_rotation_dirty, PEACH_HOST_PHASE_FRAME, fn_zero)                           \
  X(peach_rotation_layout, PEACH_HOST_PHASE_FRAME, fn_peach_rotation_layout)         \
  X(peach_rotation_refresh, PEACH_HOST_PHASE_FRAME, fn_zero)                         \
  X(peach_rotation_scroll, PEACH_HOST_PHASE_FRAME, fn_zero)                          \
  X(peach_rotation_surface, PEACH_HOST_PHASE_FRAME, fn_peach_rotation_surface)       \
  X(peach_rotation_surfaces, PEACH_HOST_PHASE_FRAME, fn_peach_rotation_surfaces)     \
  X(peach_shell_notification_tap, PEACH_HOST_PHASE_TOUCH, fn_zero)                   \
  X(peach_site_origin, PEACH_HOST_PHASE_BOOT, fn_peach_site_origin)                  \
  X(peach_symbol_fetch, PEACH_HOST_PHASE_FRAME, fn_zero)                             \
  X(peach_system_font_fetch, PEACH_HOST_PHASE_FRAME, fn_peach_system_font_fetch)

enum class ImportSlot : size_t {
#define PEACH_ENUM_SLOT(name, phase, fn) k_##name,
  PEACH_HOST_NATIVE_LIST(PEACH_ENUM_SLOT)
#undef PEACH_ENUM_SLOT
  kCount
};

constexpr size_t kEntryCount = static_cast<size_t>(ImportSlot::kCount);

constexpr peach_host_import_entry kEntries[kEntryCount] = {
#define PEACH_ENTRY_ROW(name, phase, fn) {#name, fn, static_cast<uint8_t>(phase)},
    PEACH_HOST_NATIVE_LIST(PEACH_ENTRY_ROW)
#undef PEACH_ENTRY_ROW
};

constexpr bool tableIsSorted() {
  for (size_t i = 1; i < kEntryCount; ++i) {
    const std::string_view prev(kEntries[i - 1].name);
    const std::string_view curr(kEntries[i].name);
    if (!(prev < curr)) return false;
  }
  return true;
}
static_assert(tableIsSorted(), "PEACH_HOST_NATIVE_LIST must be strictly sorted by name");

struct SlotOverride {
  peach_host_import_fn fn = nullptr;
  void* user = nullptr;
};

std::array<SlotOverride, kEntryCount> gOverrides{};
std::array<std::atomic<uint64_t>, kEntryCount> gCallCounts{};

inline int findEntryIndex(const char* name) {
  if (!name) return -1;
  size_t lo = 0;
  size_t hi = kEntryCount;
  while (lo < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    const int cmp = std::strcmp(kEntries[mid].name, name);
    if (cmp == 0) return static_cast<int>(mid);
    if (cmp < 0) lo = mid + 1;
    else hi = mid;
  }
  return -1;
}

inline double dispatchSlot(size_t index, const double* args, int count) {
  gCallCounts[index].fetch_add(1, std::memory_order_relaxed);
  const auto& overrideEntry = gOverrides[index];
  if (overrideEntry.fn) return overrideEntry.fn(overrideEntry.user, args, count);
  return kEntries[index].fn(nullptr, args, count);
}
#endif

}  // namespace

// Direct C symbols called by PEACH_HOST_DIRECT_DISPATCH (host_import.h) and
// inspected by the host-import build gate (native-gate.ts).
extern "C" {
#ifndef PEACH_GUEST
__attribute__((weak)) void peach_one_set_host_callbacks(
    const peach_host_one_callbacks* callbacks);

#define PEACH_DIRECT_FN(name, phase, fn)                                             \
  double peach_host_import__##name(const double* args, int count) {                  \
    return dispatchSlot(static_cast<size_t>(ImportSlot::k_##name), args, count);     \
  }
PEACH_HOST_NATIVE_LIST(PEACH_DIRECT_FN)
#undef PEACH_DIRECT_FN

const peach_host_import_entry* peach_host_native_entries(size_t* count) {
  if (count) *count = kEntryCount;
  return kEntries;
}

double peach_host_native_invoke(const char* name, const double* args, int count) {
  const int index = findEntryIndex(name);
  if (index >= 0) return dispatchSlot(static_cast<size_t>(index), args, count);
  gUnhandledCount.fetch_add(1, std::memory_order_relaxed);
  std::fprintf(stderr, "peach native host import has no native answer: %s (argc=%d)\n",
               name ? name : "(null)", count);
  if (gStrict.load(std::memory_order_relaxed)) std::abort();
  return NAN;
}

int peach_host_native_set(const char* name, peach_host_import_fn fn, void* user) {
  const int index = findEntryIndex(name);
  if (index < 0) return 0;
  gOverrides[static_cast<size_t>(index)] = {fn, user};
  return 1;
}

void peach_host_native_reset(void) {
  gOverrides.fill({});
  gOne = {};
  gFrame = {};
  if (peach_one_set_host_callbacks) peach_one_set_host_callbacks(nullptr);
}

void peach_host_native_set_strict(int abort_on_unhandled) {
  gStrict.store(abort_on_unhandled ? 1 : 0, std::memory_order_relaxed);
}

uint64_t peach_host_native_call_count(const char* name) {
  const int index = findEntryIndex(name);
  if (index < 0) return 0;
  return gCallCounts[static_cast<size_t>(index)].load(std::memory_order_relaxed);
}

uint64_t peach_host_native_unhandled_count(void) {
  return gUnhandledCount.load(std::memory_order_relaxed);
}

void peach_host_native_reset_counts(void) {
  for (auto& counter : gCallCounts) counter.store(0, std::memory_order_relaxed);
  gUnhandledCount.store(0, std::memory_order_relaxed);
}

#endif

peach_host_handle peach_host_handle_hold_opaque(uint8_t kind, void* ptr,
                                                peach_host_deleter_fn deleter) {
  if (!ptr && !deleter) return 0;
  HandleEntry entry;
  entry.kind = HandleKind::kOpaque;
  entry.opaqueTag = kind;
  entry.ptr = ptr;
  entry.deleter = deleter;
  return HandleTable::instance().allocate(std::move(entry));
}

peach_host_handle peach_host_handle_hold_bytes(const uint8_t* data, size_t len) {
  HandleEntry entry;
  entry.kind = HandleKind::kBytes;
  if (data && len) entry.bytes.assign(data, data + len);
  return HandleTable::instance().allocate(std::move(entry));
}

peach_host_handle peach_host_handle_hold_string(const char* text, size_t len) {
  HandleEntry entry;
  entry.kind = HandleKind::kString;
  if (text && len) entry.text.assign(text, len);
  return HandleTable::instance().allocate(std::move(entry));
}

peach_host_handle peach_host_handle_hold_callable(peach_host_callable_fn fn, void* user) {
  if (!fn) return 0;
  HandleEntry entry;
  entry.kind = HandleKind::kCallable;
  entry.callable = fn;
  entry.callableUser = user;
  return HandleTable::instance().allocate(std::move(entry));
}

void* peach_host_handle_get_opaque(peach_host_handle handle, uint8_t expected_kind) {
  return HandleTable::instance().getOpaque(handle, expected_kind);
}

peach_host_handle peach_host_handle_retain(peach_host_handle handle) {
  return HandleTable::instance().retain(handle);
}

void peach_host_handle_release(peach_host_handle handle) {
  HandleTable::instance().release(handle);
}

void peach_host_handle_clear(void) { HandleTable::instance().clear(); }

#ifndef PEACH_GUEST
void peach_host_bind_one(const peach_host_one_callbacks* callbacks) {
  gOne = callbacks ? *callbacks : peach_host_one_callbacks{};
  if (peach_one_set_host_callbacks) peach_one_set_host_callbacks(callbacks);
}

void peach_host_bind_frame(const peach_host_frame_callbacks* callbacks) {
  gFrame = callbacks ? *callbacks : peach_host_frame_callbacks{};
}

#ifdef PEACH_HOST_NO_JS
double peach_host_invoke(const char* name, const double* args, int count) {
  return peach_host_native_invoke(name, args, count);
}
#endif
#endif
}

#ifdef PEACH_GUEST
namespace peach {
peach_handle retainHandle(peach_handle handle) { return HandleTable::instance().retain(handle); }

void releaseHandle(peach_handle handle) { HandleTable::instance().release(handle); }

bool sameHandle(peach_handle a, peach_handle b) { return HandleTable::instance().same(a, b); }
}
#endif
