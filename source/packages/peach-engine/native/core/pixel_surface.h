#ifndef PEACH_CORE_PIXEL_SURFACE_H_
#define PEACH_CORE_PIXEL_SURFACE_H_

#include <span>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

class SkImage;

namespace peach_pixel_surface {

// encoded names a picture's original file bytes, for one its app has not decoded.
enum class Format : uint32_t { rgba8, bgra8, alpha8, encoded };
enum PixelFlags : uint32_t { kOpaque = 1, kDisplayP3 = 2 };
constexpr uint32_t kReferenceFormat = 2;

struct Reference {
  uint64_t scope = 0;
  uint32_t slot = 0;
  uint32_t revision = 0;

  explicit operator bool() const { return scope && slot && revision; }
  bool operator==(const Reference&) const = default;
};

struct Pixels {
  uint64_t offset;
  uint64_t length;
  uint32_t stride;
  Format format;
  uint32_t width;
  uint32_t height;
  uint32_t flags;
  uint32_t reserved;

  bool valid(uint64_t memoryBytes) const {
    if (!offset || !width || !height ||
        width > std::numeric_limits<int>::max() ||
        height > std::numeric_limits<int>::max() ||
        format > Format::encoded || (flags & ~(kOpaque | kDisplayP3)) || reserved ||
        offset > memoryBytes || length > memoryBytes - offset) {
      return false;
    }
    if (format == Format::encoded) return length && !stride && !flags;
    const uint32_t bytesPerPixel = format == Format::alpha8 ? 1 : 4;
    const uint64_t row = uint64_t{width} * bytesPerPixel;
    return stride % bytesPerPixel == 0 && row <= stride &&
        length == uint64_t{height - 1} * stride + row;
  }
};

// the state and pixels share the layout of CoreGraphics SharedPixelSurfaces.Entry.
struct Entry {
  uint64_t state;
  Pixels pixels;
};
static_assert(sizeof(Entry) == 48 && sizeof(Pixels) == 40);

struct Record {
  uint32_t format;
  uint32_t scopeLow;
  uint32_t scopeHigh;
  uint32_t slot;
  uint32_t revision;
  uint32_t reserved;

  explicit Record(Reference ref)
      : format(kReferenceFormat),
        scopeLow(uint32_t(ref.scope)),
        scopeHigh(uint32_t(ref.scope >> 32)),
        slot(ref.slot),
        revision(ref.revision),
        reserved(0) {}

  std::optional<Reference> reference() const {
    const Reference ref{(uint64_t{scopeHigh} << 32) | scopeLow, slot, revision};
    if (format != kReferenceFormat || reserved || !ref) return std::nullopt;
    return ref;
  }
};
static_assert(sizeof(Record) == 24);

#ifndef PEACH_GUEST
struct Access {
  uint32_t (*retain)(uint32_t slot, uint32_t revision);
  uint32_t (*word)(uint32_t entry, uint32_t offset);
  void (*release)(uint32_t entry);
  uint32_t (*pages)();
  int (*upload)(uint32_t entry, uint32_t texture);
};
#endif

class Pin;

struct LocalMemory {
  uintptr_t base;
  uint64_t (*byteSize)(void*);
  std::shared_ptr<void> owner;
};

struct Binding {
  std::span<Entry> localTable;
  LocalMemory localMemory{};
#ifndef PEACH_GUEST
  Access access{};
  void (*copy)(uint32_t destination, uint32_t source, uint32_t length) = nullptr;
  void (*unbind)(uint32_t first, uint32_t count) = nullptr;
  uint32_t first = 0;
  uint32_t count = 0;
  ~Binding() { if (unbind) unbind(first, count); }
#endif
  std::unordered_map<uint32_t, std::weak_ptr<Pin>> pins;
};

class Pin {
 public:
  class LocalLease {
   public:
    ~LocalLease() { releaseEntry(entry_); }

   private:
    friend class Pin;
    LocalLease(std::shared_ptr<const Binding> binding, Entry& entry)
        : binding_(std::move(binding)), entry_(entry) {}
    LocalLease(const LocalLease&) = delete;
    LocalLease& operator=(const LocalLease&) = delete;

    std::shared_ptr<const Binding> binding_;
    Entry& entry_;
  };

  static std::optional<Pin> retain(std::shared_ptr<const Binding> binding, Reference ref) {
    if (!ref) return std::nullopt;
    if (!binding->localTable.empty()) {
      if (ref.slot > binding->localTable.size()) return std::nullopt;
      auto& entry = binding->localTable[ref.slot - 1];
      if (!retainEntry(entry, ref.revision)) return std::nullopt;
      Pin pin(std::move(binding), ref.slot, ref);
      pin.pixels_ = entry.pixels;
      const auto& memory = pin.binding_->localMemory;
      if (!pin.pixels_.valid(memory.byteSize(memory.owner.get()))) return std::nullopt;
      return pin;
    }
#ifndef PEACH_GUEST
    const auto& access = binding->access;
    const uint32_t entry = access.retain(ref.slot, ref.revision);
    if (!entry) return std::nullopt;
    Pin pin(std::move(binding), entry, ref);
    const auto wide = [&](uint32_t offset) -> uint64_t {
      return uint64_t{access.word(entry, offset)} | (uint64_t{access.word(entry, offset + 4)} << 32);
    };
    pin.pixels_ = {
        wide(8), wide(16), access.word(entry, 24), Format(access.word(entry, 28)),
        access.word(entry, 32), access.word(entry, 36), access.word(entry, 40),
        access.word(entry, 44)};
    if (!pin.pixels_.valid(uint64_t{access.pages()} << 16)) return std::nullopt;
    return pin;
#else
    return std::nullopt;
#endif
  }

  Pin(Pin&& other) noexcept
      : image(std::move(other.image)), fileHash(other.fileHash), rasters(std::move(other.rasters)),
        binding_(std::move(other.binding_)),
        entry_(std::exchange(other.entry_, 0)), ref_(other.ref_), pixels_(other.pixels_) {}
  Pin(const Pin&) = delete;
  Pin& operator=(const Pin&) = delete;
  ~Pin() {
    if (!entry_) return;
    if (!binding_->localTable.empty()) {
      releaseEntry(localEntry());
      return;
    }
#ifndef PEACH_GUEST
    binding_->access.release(entry_);
#endif
  }

  const Pixels& pixels() const { return pixels_; }
  const Reference& reference() const { return ref_; }
  mutable std::shared_ptr<SkImage> image;
  // of an encoded surface's file, 0 until it is first read
  mutable uint64_t fileHash = 0;
  struct Rasters;
  mutable std::shared_ptr<Rasters> rasters;
  const void* localData() const {
    if (binding_->localTable.empty()) return nullptr;
    return reinterpret_cast<const void*>(binding_->localMemory.base + pixels_.offset);
  }
  bool copyPixels(std::span<uint8_t> output) const {
    if (output.size() != pixels_.length) return false;
    if (const auto* data = localData()) {
      std::memcpy(output.data(), data, output.size());
      return true;
    }
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
    if (binding_->copy && pixels_.offset <= UINT32_MAX && output.size() <= UINT32_MAX) {
      binding_->copy(uint32_t(reinterpret_cast<uintptr_t>(output.data())),
                     uint32_t(pixels_.offset), uint32_t(output.size()));
      return true;
    }
#endif
    return false;
  }
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  void keepLocal() {
    struct Snapshot : Binding {
      Entry entry;
      std::unique_ptr<uint8_t[]> bytes;
    };
    const auto size = size_t(pixels_.length);
    auto snapshot = std::make_shared<Snapshot>();
    snapshot->bytes.reset(new (std::nothrow) uint8_t[size]);
    if (!snapshot->bytes || !copyPixels({snapshot->bytes.get(), size})) return;
    binding_->access.release(entry_);
    pixels_.offset = reinterpret_cast<uintptr_t>(snapshot->bytes.get());
    snapshot->entry = {kReference | ref_.revision, pixels_};
    snapshot->localTable = {&snapshot->entry, 1};
    binding_ = std::move(snapshot);
    entry_ = 1;
  }

  bool copyRows(uint32_t row, uint32_t rows, uint8_t* output) const {
    const uint64_t offset = pixels_.offset + uint64_t(row) * pixels_.stride;
    if (localData() || !binding_->copy || row + rows > pixels_.height ||
        offset + uint64_t(rows) * pixels_.stride > UINT32_MAX) return false;
    binding_->copy(uint32_t(reinterpret_cast<uintptr_t>(output)), uint32_t(offset),
                   rows * pixels_.stride);
    return true;
  }
#endif
  std::unique_ptr<LocalLease> retainLocalPixels() const {
    if (binding_->localTable.empty()) return nullptr;
    auto& entry = localEntry();
    if (!retainEntry(entry, ref_.revision)) return nullptr;
    return std::unique_ptr<LocalLease>(new LocalLease(binding_, entry));
  }
#ifdef PEACH_GUEST
  bool upload(uint32_t) const { return false; }
#else
  bool upload(uint32_t texture) const {
    if (!binding_->localTable.empty()) return false;
    const auto upload = binding_->access.upload;
    return upload && upload(entry_, texture);
  }
#endif

 private:
  static constexpr uint64_t kReference = uint64_t{1} << 32;
  Entry& localEntry() const { return binding_->localTable[entry_ - 1]; }
  static void releaseEntry(Entry& entry) {
    __atomic_fetch_sub(&entry.state, kReference, __ATOMIC_RELEASE);
  }
  static bool retainEntry(Entry& entry, uint32_t revision) {
    uint64_t seen = __atomic_load_n(&entry.state, __ATOMIC_ACQUIRE);
    do {
      const auto count = seen >> 32;
      if (uint32_t(seen) != revision || !count || count == UINT32_MAX) return false;
    } while (!__atomic_compare_exchange_n(&entry.state, &seen, seen + kReference, true,
                                          __ATOMIC_ACQUIRE, __ATOMIC_RELAXED));
    return true;
  }
  Pin(std::shared_ptr<const Binding> binding, uint32_t entry, Reference ref)
      : binding_(std::move(binding)), entry_(entry), ref_(ref) {}
  std::shared_ptr<const Binding> binding_;
  uint32_t entry_;
  Reference ref_;
  Pixels pixels_{};
};

inline SkImage* (*makeImage)(const Pin&) = nullptr;
// the longest side makeImage can upload. larger pixels stay raster, which skia draws in tiles
inline uint32_t maxImageSide = 0;
inline std::vector<std::shared_ptr<Pin>>* publishingPins = nullptr;

inline std::unordered_map<uint64_t, std::shared_ptr<Binding>> tables;
inline std::unordered_map<uint32_t, uint64_t> commitScopes;

inline bool attach(uint32_t commitScope, uint64_t process, std::shared_ptr<Binding> binding) {
  if (binding->localTable.empty()) {
#ifdef PEACH_GUEST
    return false;
#else
    const auto& access = binding->access;
    if (!access.retain || !access.word || !access.release || !access.pages) return false;
#endif
  }
  if (!process ||
      (commitScope && commitScopes.contains(commitScope))) return false;
  if (!tables.emplace(process, std::move(binding)).second) return false;
  if (commitScope) commitScopes.emplace(commitScope, process);
  return true;
}

inline bool attachLocal(uint32_t commitScope, uint64_t process, uintptr_t offset, uint32_t capacity,
                        LocalMemory memory) {
  if (!commitScope || !offset || !capacity || !memory.byteSize) return false;
  const uint64_t memoryBytes = memory.byteSize(memory.owner.get());
  const uint64_t length = uint64_t{capacity} * sizeof(Entry);
  if (offset > memoryBytes || length > memoryBytes - offset) return false;
  const auto address = memory.base + offset;
  if (address % alignof(Entry)) return false;
  auto binding = std::make_shared<Binding>();
  binding->localTable = {reinterpret_cast<Entry*>(address), capacity};
  binding->localMemory = std::move(memory);
  return attach(commitScope, process, std::move(binding));
}

inline uint64_t processForCommit(uint32_t commitScope) {
  const auto it = commitScopes.find(commitScope);
  return it == commitScopes.end() ? 0 : it->second;
}

inline std::shared_ptr<Pin> retain(Reference ref) {
  if (!ref) return {};
  const auto it = tables.find(ref.scope);
  if (it == tables.end()) return {};
  const auto& binding = it->second;
  auto& cached = binding->pins[ref.slot];
  if (auto pin = cached.lock()) {
    return pin->reference() == ref ? std::move(pin) : nullptr;
  }
  auto pinned = Pin::retain(binding, ref);
  if (!pinned) {
    binding->pins.erase(ref.slot);
    return {};
  }
  auto pin = std::make_shared<Pin>(std::move(*pinned));
  cached = pin;
  return pin;
}

inline void detach(uint64_t process) {
  auto removed = tables.extract(process);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  if (removed.empty()) return;
  const auto& binding = *removed.mapped();
  if (!binding.access.upload || !binding.copy) return;
  // the outgoing scene can outlive its process. keep a small set of pixels
  // locally instead of retaining the entire guest heap for the next zoom.
  size_t remaining = 16u << 20;
  for (const auto& [slot, weak] : binding.pins) {
    if (auto pin = weak.lock()) {
      const auto bytes = pin->pixels().length;
      if (bytes > remaining) return;
      remaining -= size_t(bytes);
    }
  }
  for (const auto& [slot, weak] : binding.pins) {
    if (auto pin = weak.lock()) pin->keepLocal();
  }
#endif
}

inline void detachCommit(uint32_t commitScope) {
  const auto it = commitScopes.find(commitScope);
  if (it == commitScopes.end()) return;
  detach(it->second);
  commitScopes.erase(it);
}

#ifdef __EMSCRIPTEN__
struct WasmBinding {
  uint32_t scopeLow, scopeHigh;
  uint32_t retain, word, release, pages, upload, unbind, copy, first;

  bool attachTo(uint32_t commitScope) const {
    const Access access{
        reinterpret_cast<decltype(Access::retain)>(uintptr_t(retain)),
        reinterpret_cast<decltype(Access::word)>(uintptr_t(word)),
        reinterpret_cast<decltype(Access::release)>(uintptr_t(release)),
        reinterpret_cast<decltype(Access::pages)>(uintptr_t(pages)),
        reinterpret_cast<decltype(Access::upload)>(uintptr_t(upload))};
    auto binding = std::make_shared<Binding>();
    binding->access = access;
    binding->unbind = reinterpret_cast<decltype(Binding::unbind)>(uintptr_t(unbind));
    binding->copy = reinterpret_cast<decltype(Binding::copy)>(uintptr_t(copy));
    binding->first = first;
    binding->count = 7;
    return attach(commitScope, (uint64_t{scopeHigh} << 32) | scopeLow, std::move(binding));
  }
};
static_assert(sizeof(WasmBinding) == 40);
#endif

}  // namespace peach_pixel_surface

#endif
