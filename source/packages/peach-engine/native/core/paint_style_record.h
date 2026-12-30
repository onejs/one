#ifndef PEACH_CORE_PAINT_STYLE_RECORD_H_
#define PEACH_CORE_PAINT_STYLE_RECORD_H_
#include "paint_props_record.h"
#include "style/layout_style.h"
#include "style/mutation_flags.h"
#include "../paint/live_keys.h"
#include <algorithm>
#include <ranges>
#include <span>
#include <unordered_set>

// a node's classifier style facts as one realm publishes them to another. a
// key's lane binding names the sender's animation lanes, so it stays behind and
// the receiver reads the key as a plain value until its own driver claims it.
// interned lease names cross as text, since each realm numbers its own
namespace peach_paint_style_record {
using namespace peach_paint_record;
constexpr size_t kHeader = 6 * sizeof(uint32_t);
constexpr uint32_t kLocalKeyFlags = kKeyDriven | kKeyBoundLane;

inline auto& fieldNames() {
  static std::unordered_map<uint32_t, uint32_t> names;
  return names;
}

inline const std::string* nameOf(uint32_t field) {
  static size_t indexed = 1;
  auto& names = fieldNames();
  for (; indexed < paintStrings.size(); ++indexed)
    names.try_emplace(fieldForPaintName(indexed), indexed);
  const auto found = names.find(field);
  return found == names.end() ? nullptr : &paintStrings[found->second];
}

inline void memberFields(const PaintValue& value, std::vector<uint32_t>& fields) {
  for (const auto& [field, member] : value.members) {
    fields.push_back(field);
    memberFields(member, fields);
  }
  for (const auto& element : value.elements) memberFields(element, fields);
}

inline bool isRemoteLayoutOnlyPaintStyleKey(uint32_t field) {
  switch (field) {
    case paintField("flex"):
    case paintField("flexGrow"):
    case paintField("flexShrink"):
    case paintField("flexBasis"):
    case paintField("flexDirection"):
    case paintField("flexWrap"):
    case paintField("alignItems"):
    case paintField("alignSelf"):
    case paintField("alignContent"):
    case paintField("justifyContent"):
    case paintField("gap"):
    case paintField("rowGap"):
    case paintField("columnGap"):
    case paintField("top"):
    case paintField("left"):
    case paintField("right"):
    case paintField("bottom"):
    case paintField("width"):
    case paintField("height"):
    case paintField("minWidth"):
    case paintField("maxWidth"):
    case paintField("minHeight"):
    case paintField("maxHeight"):
    case paintField("margin"):
    case paintField("marginVertical"):
    case paintField("marginHorizontal"):
    case paintField("marginTop"):
    case paintField("marginBottom"):
    case paintField("marginLeft"):
    case paintField("marginRight"):
    case paintField("marginStart"):
    case paintField("marginEnd"):
    case paintField("padding"):
    case paintField("paddingVertical"):
    case paintField("paddingHorizontal"):
    case paintField("paddingTop"):
    case paintField("paddingBottom"):
    case paintField("paddingLeft"):
    case paintField("paddingRight"):
    case paintField("paddingStart"):
    case paintField("paddingEnd"):
    case paintField("boxSizing"):
      return true;
    default:
      return false;
  }
}

inline void packInto(Bytes& bytes, const PaintStyleFacts& facts, bool remote = false) {
  bytes.clear();
  const uint32_t flags = facts.flags & (kLiveStyle | kAnimatedStyle);
  constexpr uint32_t kKeepLiveMask = kKeyLive | kKeyLane | kKeyAnimatedChannel | kKeyDriven | kKeyFrame;
  uint32_t keptKeys = 0;
  if (remote) {
    for (const auto& key : facts.keys)
      if ((key.flags & kKeepLiveMask) || !isRemoteLayoutOnlyPaintStyleKey(key.field)) ++keptKeys;
  } else {
    keptKeys = uint32_t(facts.keys.size());
  }
  if (keptKeys == 0 && facts.leases.empty()) {
    const uint32_t header[6] = {1u, uint32_t(kHeader), flags, 0u, 0u, 0u};
    bytes.resize(sizeof header);
    std::memcpy(bytes.data(), header, sizeof header);
    return;
  }
  if (bytes.capacity() < 256) bytes.reserve(256);
  const uint32_t header[6] = {1u, 0u, flags, keptKeys, uint32_t(facts.leases.size()), 0u};
  bytes.resize(sizeof header);
  std::memcpy(bytes.data(), header, sizeof header);
  static std::vector<uint32_t> fields;
  fields.clear();
  for (const auto& key : facts.keys) {
    if (remote && !(key.flags & kKeepLiveMask) && isRemoteLayoutOnlyPaintStyleKey(key.field))
      continue;
    append(bytes, key.field); append(bytes, key.flags & ~kLocalKeyFlags);
    encode(bytes, key.value);
    if (key.flags & kKeyEnumerable) fields.push_back(key.field);
    if (key.value.kind == kObject || key.value.kind == kArray) memberFields(key.value, fields);
  }
  for (const auto& lease : facts.leases) {
    text(bytes, paintStrings[lease.family]); text(bytes, paintStrings[lease.id]);
    number(bytes, lease.generation); number(bytes, lease.version);
    append(bytes, uint32_t(lease.retirement)); append(bytes, uint32_t(lease.closed));
    append(bytes, uint32_t(lease.fields.size()));
    for (uint32_t field : lease.fields) append(bytes, field);
    for (uint32_t name : lease.names) text(bytes, paintStrings[name]);
  }
  if (fields.size() > 1) {
    std::sort(fields.begin(), fields.end());
    fields.erase(std::unique(fields.begin(), fields.end()), fields.end());
  }
  uint32_t names = 0;
  for (const auto field : fields) {
    if (const auto* name = nameOf(field)) {
      text(bytes, *name);
      ++names;
    }
  }
  std::memcpy(bytes.data() + 20, &names, sizeof names);
  const uint32_t size = bytes.size();
  std::memcpy(bytes.data() + 4, &size, sizeof size);
}

inline Bytes pack(const PaintStyleFacts& facts, bool remote = false) {
  Bytes bytes;
  packInto(bytes, facts, remote);
  return bytes;
}

inline uint64_t fullHashPresent(const uint8_t* bytes, size_t length) {
  uint64_t value = 0x9e3779b97f4a7c15ull ^ length;
  const auto mix = [&](uint64_t word) {
    value = (value ^ word) * 0xff51afd7ed558ccdull;
    value ^= value >> 32;
  };
  for (; length >= 8; bytes += 8, length -= 8) {
    uint64_t word;
    std::memcpy(&word, bytes, 8);
    mix(word);
  }
  uint64_t tail = 0;
  if (length) std::memcpy(&tail, bytes, length);
  mix(tail);
  return value | 1ull;
}

inline bool isCustomPackedPaintStyle(std::span<const uint8_t> bytes) {
  if (bytes.size() != kHeader) return true;
  uint32_t head[4];
  std::memcpy(head, bytes.data() + 8, sizeof head);
  return head[0] != 0 || head[1] != 0 || head[2] != 0 || head[3] != 0;
}

struct PackedPaintStyle {
  std::span<const uint8_t> bytes;
  uint64_t hash = 0;
};

inline PackedPaintStyle packSpan(int slot, bool remote, Bytes& scratch) {
  static constexpr uint32_t kEmptyHeader[6] = {1, uint32_t(kHeader), 0, 0, 0, 0};
  const auto* facts = findStyleFacts(slot);
  if (!facts || (facts->keys.empty() && facts->leases.empty() &&
                 !(facts->flags & (kLiveStyle | kAnimatedStyle))))
    return {{reinterpret_cast<const uint8_t*>(kEmptyHeader), sizeof kEmptyHeader}, 0};
  if (facts->revision != 0) {
    auto& cached = facts->packed;
    if (cached.revision == facts->revision && cached.remote == remote)
      return {cached.bytes, cached.hash};
    packInto(cached.bytes, *facts, remote);
    cached.hash = isCustomPackedPaintStyle(cached.bytes)
        ? fullHashPresent(cached.bytes.data(), cached.bytes.size()) : 0;
    cached.remote = remote;
    cached.revision = facts->revision;
    return {cached.bytes, cached.hash};
  }
  packInto(scratch, *facts, remote);
  const uint64_t h = isCustomPackedPaintStyle(scratch)
      ? fullHashPresent(scratch.data(), scratch.size()) : 0;
  return {scratch, h};
}

inline Bytes pack(int slot, bool remote = false) { return pack(styleFacts(slot), remote); }

inline bool decode(const uint8_t* bytes, size_t length, PaintStyleFacts& facts, int slot = -1,
                   bool stripRemoteLayout = false) {
  if (length < kHeader) return false;
  Reader reader{bytes, bytes + length};
  uint32_t version, size, keys, leases, names;
  if (!reader.read(version) || version != 1 || !reader.read(size) || size > length ||
      size < kHeader || length - size >= 8 || !reader.read(facts.flags) ||
      (facts.flags & ~uint32_t(kLiveStyle | kAnimatedStyle)) || !reader.read(keys) ||
      !reader.read(leases) || !reader.read(names)) return false;
  if (!std::all_of(bytes + size, bytes + length, [](uint8_t byte) { return byte == 0; })) return false;
  reader.end = bytes + size;
  if (keys > (size - kHeader) / 12 || leases > (size - kHeader) / 36 ||
      names > (size - kHeader) / 4) return false;
  constexpr uint32_t kKeepLiveMask = kKeyLive | kKeyLane | kKeyAnimatedChannel | kKeyDriven | kKeyFrame;
  if (stripRemoteLayout) {
    facts.keys.reserve(keys);
    for (uint32_t i = 0; i < keys; ++i) {
      uint32_t field, keyFlags;
      if (!reader.read(field) || !reader.read(keyFlags) || (keyFlags & kLocalKeyFlags)) return false;
      if (!(keyFlags & kKeepLiveMask) && isRemoteLayoutOnlyPaintStyleKey(field)) {
        if (!reader.skipValue()) return false;
        continue;
      }
      auto& key = facts.keys.emplace_back();
      key.field = field;
      key.flags = keyFlags;
      if (!reader.value(key.value, slot)) return false;
    }
  } else {
    facts.keys.resize(keys);
    for (auto& key : facts.keys) {
      if (!reader.read(key.field) || !reader.read(key.flags) || (key.flags & kLocalKeyFlags) ||
          !reader.value(key.value, slot)) return false;
    }
  }
  facts.leases.resize(leases);
  for (auto& lease : facts.leases) {
    uint32_t retirement, closed, count;
    std::string name;
    const auto intern = [&](uint32_t& id) {
      if (!reader.text(name)) return false;
      const auto found = paintNames.emplace(name, paintNames.size() + 1);
      if (found.second) paintStrings.push_back(name);
      id = found.first->second;
      return true;
    };
    if (!intern(lease.family) || !intern(lease.id) || !reader.read(lease.generation) ||
        !reader.read(lease.version) || !reader.read(retirement) || retirement > 1 ||
        !reader.read(closed) || closed > 1 || !reader.read(count) ||
        count > size_t(reader.end - reader.at) / 8) return false;
    lease.retirement = retirement; lease.closed = closed;
    lease.fields.resize(count); lease.names.resize(count);
    for (auto& field : lease.fields) if (!reader.read(field)) return false;
    for (auto& id : lease.names) if (!intern(id)) return false;
  }
  for (; names > 0; --names) {
    const char* data = nullptr;
    uint32_t nameBytes = 0;
    if (!reader.textView(data, nameBytes)) return false;
    if (slot < 0) continue;
    const auto* existing = nameOf(paintField(data, nameBytes));
    if (existing && existing->size() == nameBytes &&
        std::memcmp(existing->data(), data, nameBytes) == 0)
      continue;
    std::string name(data, nameBytes);
    const auto inserted = paintNames.try_emplace(name, paintNames.size() + 1);
    if (inserted.second) paintStrings.push_back(std::move(name));
  }
  return reader.at == reader.end;
}
inline uint64_t wireHash(const uint8_t* bytes, size_t length) {
  uint64_t h = 14695981039346656037ull ^ (length * 0x9e3779b97f4a7c15ull);
  auto mix = [&](size_t at) {
    uint64_t word;
    std::memcpy(&word, bytes + at, sizeof word);
    h = (h ^ word) * 1099511628211ull;
  };
  if (length > 32) {
    mix(0);
    mix(length / 3);
    mix((length * 2) / 3);
    mix(length - 8);
  } else {
    size_t i = 0;
    for (; i + 8 <= length; i += 8) mix(i);
    for (; i < length; ++i) h = (h ^ bytes[i]) * 1099511628211ull;
  }
  return h ^ (h >> 33);
}

inline bool valid(const uint8_t* bytes, size_t length) {
  if (length < kHeader) return false;
  Reader reader{bytes, bytes + length};
  uint32_t version, size, flags, keys, leases, names;
  if (!reader.read(version) || version != 1 || !reader.read(size) || size > length ||
      size < kHeader || length - size >= 8 || !reader.read(flags) ||
      (flags & ~uint32_t(kLiveStyle | kAnimatedStyle)) || !reader.read(keys) ||
      !reader.read(leases) || !reader.read(names)) return false;
  if (!std::all_of(bytes + size, bytes + length, [](uint8_t byte) { return byte == 0; })) return false;
  reader.end = bytes + size;
  if (keys > (size - kHeader) / 12 || leases > (size - kHeader) / 36 ||
      names > (size - kHeader) / 4) return false;
  for (uint32_t i = 0; i < keys; ++i) {
    uint32_t field, keyFlags;
    if (!reader.read(field) || !reader.read(keyFlags) || (keyFlags & kLocalKeyFlags) ||
        !reader.skipValue()) return false;
  }
  for (uint32_t i = 0; i < leases; ++i) {
    double generation, leaseVersion;
    uint32_t retirement, closed, count;
    if (!reader.skipText() || !reader.skipText() || !reader.read(generation) ||
        !reader.read(leaseVersion) || !reader.read(retirement) || retirement > 1 ||
        !reader.read(closed) || closed > 1 || !reader.read(count) ||
        count > size_t(reader.end - reader.at) / 8) return false;
    reader.at += size_t(count) * sizeof(uint32_t);
    for (uint32_t j = 0; j < count; ++j) if (!reader.skipText()) return false;
  }
  for (uint32_t i = 0; i < names; ++i) if (!reader.skipText()) return false;
  return reader.at == reader.end;
}
inline bool fieldAffectsLayout(uint32_t field) {
  switch (field) {
    case paintField("flexWrap"):
    case paintField("overflow"):
    case paintField("boxSizing"):
    case paintField("borderStartWidth"):
    case paintField("borderEndWidth"):
      return true;
    default:
      return (peach_style_mutation::flags(field) & peach_style_mutation::kLayoutProp) ||
          peach_style_store::layoutStyleOwns(field);
  }
}
inline bool affectsLayout(const PaintKey& key) { return fieldAffectsLayout(key.field); }

inline bool layoutChanged(const PaintStyleFacts& previous, const PaintStyleFacts& next) {
  constexpr auto inputFlags = kKeyAccessor | kKeyLive | kKeyLane | kKeyObject;
  auto before = previous.keys.begin();
  auto after = next.keys.begin();
  for (;;) {
    before = std::find_if(before, previous.keys.end(), affectsLayout);
    after = std::find_if(after, next.keys.end(), affectsLayout);
    if (before == previous.keys.end() || after == next.keys.end())
      return before != previous.keys.end() || after != next.keys.end();
    if (before->field != after->field || ((before->flags ^ after->flags) & inputFlags) ||
        !samePaintValue(before->value, after->value))
      return true;
    ++before;
    ++after;
  }
}

inline bool sameCameraContentStyle(const PaintStyleFacts& previous, const PaintStyleFacts& next) {
  constexpr uint32_t transform = paintField("transform");
  const auto transformLease = [](const PaintLease& lease) {
    return std::ranges::all_of(lease.fields, [](uint32_t field) { return field == transform; });
  };
  if (previous.flags != next.flags ||
      !std::ranges::all_of(previous.leases, transformLease) ||
      !std::ranges::all_of(next.leases, transformLease)) return false;
  const auto contentKeys = std::views::filter([](const PaintKey& key) {
    return key.field != transform && key.field != paintField("___sootsimAnimatedDrivenLeaseState");
  });
  return std::ranges::equal(previous.keys | contentKeys, next.keys | contentKeys,
      [](const PaintKey& before, const PaintKey& after) {
        return before.field == after.field && before.flags == after.flags &&
            samePaintValue(before.value, after.value);
      });
}

struct Changes {
  bool layout;
  bool keepsCameraContent;
  // the record left this realm's facts as they were
  bool absorbed;
};

inline bool sameLease(const PaintLease& a, const PaintLease& b) {
  return a.family == b.family && a.id == b.id && a.generation == b.generation &&
      a.version == b.version && a.retirement == b.retirement && a.closed == b.closed &&
      a.fields == b.fields;
}

inline bool sameStyleFacts(const PaintStyleFacts& a, const PaintStyleFacts& b) {
  return a.flags == b.flags && a.laneIdentity == b.laneIdentity &&
      std::ranges::equal(a.keys, b.keys, [](const PaintKey& x, const PaintKey& y) {
        return x.field == y.field && x.flags == y.flags &&
            x.authoredIdentity == y.authoredIdentity && x.laneIdentity == y.laneIdentity &&
            samePaintValue(x.value, y.value);
      }) &&
      std::ranges::equal(a.leases, b.leases, sameLease);
}

// the fields this realm's own live leases hold. a lease the publisher's wire
// retires (same owner, a version at or past the lease's) releases its fields to
// the publisher
inline std::vector<uint32_t> ownedFields(std::span<const PaintLease> local,
                                         std::span<const PaintLease> tenant) {
  std::vector<uint32_t> owned;
  for (const auto& lease : local) {
    if (lease.retirement) continue;
    for (const uint32_t field : lease.fields) {
      const auto retires = [&](const PaintLease& retirement) {
        return retirement.retires(lease, field);
      };
      if (!std::ranges::any_of(local, retires) && !std::ranges::any_of(tenant, retires))
        owned.push_back(field);
    }
  }
  std::ranges::sort(owned);
  owned.erase(std::unique(owned.begin(), owned.end()), owned.end());
  return owned;
}

inline bool holds(std::span<const uint32_t> owned, uint32_t field) {
  return std::ranges::binary_search(owned, field);
}

// the importing realm keeps the key, lease and lane identity of every field its
// own live leases hold, over the publisher's value for it
inline void keepOwned(const PaintStyleFacts& current, std::span<const PaintLease> local,
                      std::span<const uint32_t> owned, PaintStyleFacts& next) {
  if (owned.empty()) return;
  for (const uint32_t field : owned) {
    const auto* key = current.key(field);
    if (!key) continue;
    const auto at = std::ranges::find(next.keys, field, &PaintKey::field);
    if (at != next.keys.end()) *at = *key;
    else next.keys.push_back(*key);
  }
  for (const auto& lease : local) {
    const auto same = [&](const PaintLease& other) { return sameLease(other, lease); };
    if (!std::ranges::any_of(next.leases, same)) next.leases.push_back(lease);
  }
  next.flags |= current.flags & (kLiveStyle | kAnimatedStyle);
  next.laneIdentity = current.laneIdentity;
}

inline bool hasBoundScalarValue(const PaintValue& value) {
  if (value.kind == kBoundScalar) return true;
  for (const auto& [field, member] : value.members)
    if (hasBoundScalarValue(member)) return true;
  for (const auto& element : value.elements)
    if (hasBoundScalarValue(element)) return true;
  return false;
}

inline bool isStaticCacheable(const PaintStyleFacts& facts) {
  if (!facts.leases.empty() || (facts.flags & (kLiveStyle | kAnimatedStyle))) return false;
  constexpr uint32_t kGlassContainer = paintField("_glassContainer");
  constexpr uint32_t kBackdropCapture = paintField("_backdropGroupCapture");
  constexpr uint32_t kUiBlur = paintField("_uiBlurMaterial");
  for (const auto& key : facts.keys) {
    if (key.flags & (kKeyLane | kKeyLive | kKeyDriven)) return false;
    if (key.field == kGlassContainer || key.field == kBackdropCapture || key.field == kUiBlur)
      return false;
    if (hasBoundScalarValue(key.value)) return false;
  }
  return true;
}

struct SharedWireEntry {
  uint64_t hash = 0;
  uint32_t version = 0;
  bool stripRemoteLayout = false;
  bool populated = false;
  std::vector<uint8_t> bytes;
  std::shared_ptr<PaintStyleFacts> facts;
};

struct SharedWireCache {
  static constexpr size_t kSets = 512;
  static constexpr size_t kWays = 4;
  static constexpr size_t kTotal = kSets * kWays;
  static constexpr uint32_t kIndexMask = kTotal - 1;
  static constexpr uint32_t kVersionShift = 11;
  static constexpr uint32_t kVersionMax = 0x7ffffu;
  std::array<SharedWireEntry, kTotal> entries{};
  std::array<uint8_t, kSets> cursor{};

  static int32_t packHint(size_t index, uint32_t version) {
    return static_cast<int32_t>((version << kVersionShift) | static_cast<uint32_t>(index));
  }
  static uint32_t nextVersion(uint32_t v) { return v >= kVersionMax ? 1u : v + 1u; }
};

inline SharedWireCache& sharedWireCache() {
  static SharedWireCache cache{};
  return cache;
}

inline std::shared_ptr<PaintStyleFacts> finalizeSharedFacts(PaintStyleFacts&& facts) {
  if (facts.keys.empty()) return {};
  const auto* mirror = facts.key(paintField("_mirrorChildrenOf"));
  const auto* portal = facts.key(paintField("_portalSourceTag"));
  if ((mirror && mirror->value.defined()) || (portal && portal->value.defined()))
    facts.flags |= kMirrorChildren;
  for (const auto* name : {"color", "textDecorationColor", "textShadowColor"}) {
    const auto* key = facts.key(paintField(name));
    if (key && !key->owned() && !(key->flags & kKeyPlainColor))
      facts.flags |= kTextColorUnowned;
  }
  facts.rebuildIndex(nextStyleFactsRevision());
  return std::make_shared<PaintStyleFacts>(std::move(facts));
}

inline uint64_t hashStaticPaintValue(const PaintValue& value) {
  uint64_t h = (uint64_t(value.kind) + 1) * 0x9e3779b97f4a7c15ull;
  auto mix = [&](uint64_t w) {
    h = (h ^ w) * 0xff51afd7ed558ccdull;
    h ^= h >> 32;
  };
  if (value.kind == kNumber || value.kind == kBoolean || value.kind == kOpaqueArray) {
    const double d = std::isnan(value.number) ? std::numeric_limits<double>::quiet_NaN()
                                              : (value.number == 0.0 ? 0.0 : value.number);
    uint64_t bits;
    std::memcpy(&bits, &d, sizeof bits);
    mix(bits);
  } else if (value.kind == kString) {
    mix(fullHashPresent(reinterpret_cast<const uint8_t*>(value.text.data()), value.text.size()));
  } else if (value.kind == kObject) {
    uint64_t sum = 0;
    for (const auto& [field, member] : value.members) {
      uint64_t mh = (uint64_t(field) * 0x9e3779b97f4a7c15ull) ^ hashStaticPaintValue(member);
      mh = (mh ^ (mh >> 30)) * 0xbf58476d1ce4e5b9ull;
      sum += mh;
    }
    mix(value.members.size());
    mix(sum);
  } else if (value.kind == kArray) {
    mix(value.elements.size());
    for (const auto& element : value.elements) mix(hashStaticPaintValue(element));
  }
  return h;
}

inline std::shared_ptr<PaintStyleFacts> internStaticStyleFacts(PaintStyleFacts&& facts) {
  if (facts.keys.empty()) return {};
  const auto* mirror = facts.key(paintField("_mirrorChildrenOf"));
  const auto* portal = facts.key(paintField("_portalSourceTag"));
  if ((mirror && mirror->value.defined()) || (portal && portal->value.defined()))
    facts.flags |= kMirrorChildren;
  for (const auto* name : {"color", "textDecorationColor", "textShadowColor"}) {
    const auto* key = facts.key(paintField(name));
    if (key && !key->owned() && !(key->flags & kKeyPlainColor))
      facts.flags |= kTextColorUnowned;
  }
  uint64_t h = (uint64_t(facts.flags) ^ (uint64_t(facts.keys.size()) << 32)) * 0x9e3779b97f4a7c15ull;
  for (const auto& key : facts.keys) {
    uint64_t kh = (uint64_t(key.field) << 32) | uint64_t(key.flags);
    h = (h ^ kh) * 0xff51afd7ed558ccdull;
    h ^= h >> 32;
    h = (h ^ hashStaticPaintValue(key.value)) * 0xff51afd7ed558ccdull;
    h ^= h >> 32;
    if (key.authoredIdentity || key.laneIdentity) {
      h = (h ^ key.authoredIdentity ^ (key.laneIdentity * 0x9e3779b97f4a7c15ull)) * 0xff51afd7ed558ccdull;
      h ^= h >> 32;
    }
  }
  struct StaticEntry {
    uint64_t hash = 0;
    std::shared_ptr<PaintStyleFacts> facts;
  };
  static constexpr size_t kSets = 256, kWays = 4;
  static std::array<StaticEntry, kSets * kWays> cache{};
  static std::array<uint8_t, kSets> cursor{};
  const size_t set = h & (kSets - 1);
  const size_t base = set * kWays;
  size_t emptyWay = kWays;
  for (size_t w = 0; w < kWays; ++w) {
    auto& entry = cache[base + w];
    if (!entry.facts) {
      if (emptyWay == kWays) emptyWay = w;
      continue;
    }
    if (entry.hash == h && sameStyleFacts(*entry.facts, facts)) return entry.facts;
  }
  facts.rebuildIndex(nextStyleFactsRevision());
  auto shared = std::make_shared<PaintStyleFacts>(std::move(facts));
  const size_t way = emptyWay < kWays ? emptyWay : (cursor[set]++ & (kWays - 1));
  cache[base + way] = {h, shared};
  return shared;
}

// validates wire bytes and caches static decoded facts; returns -1 invalid, -2 skip empty,
// 0 valid without cache hint, or >0 packed (version << 11) | index
inline int32_t validateAndCache(const uint8_t* bytes, size_t length,
                                bool stripRemoteLayout, bool canSkipEmpty) {
  if (length < kHeader) return -1;
  if (length <= 4096) {
    auto& cache = sharedWireCache();
    const uint64_t h = wireHash(bytes, length);
    const size_t set =
        (h ^ (stripRemoteLayout ? 0x9e3779b97f4a7c15ull : 0ull)) & (SharedWireCache::kSets - 1);
    const size_t base = set * SharedWireCache::kWays;
    size_t emptyWay = SharedWireCache::kWays;
    for (size_t w = 0; w < SharedWireCache::kWays; ++w) {
      auto& entry = cache.entries[base + w];
      if (!entry.populated) {
        if (emptyWay == SharedWireCache::kWays) emptyWay = w;
        continue;
      }
      if (entry.hash == h && entry.stripRemoteLayout == stripRemoteLayout &&
          entry.bytes.size() == length &&
          peach_paint_record::sameBytes64(entry.bytes.data(), bytes, length)) {
        if (canSkipEmpty && !entry.facts) return -2;
        return SharedWireCache::packHint(base + w, entry.version);
      }
    }
    uint32_t hdr[6];
    std::memcpy(hdr, bytes, sizeof hdr);
    if (hdr[0] == 1 && hdr[2] == 0 && hdr[4] == 0) {
      PaintStyleFacts facts;
      if (!decode(bytes, length, facts, 0, stripRemoteLayout)) return -1;
      if (isStaticCacheable(facts)) {
        const size_t way = emptyWay < SharedWireCache::kWays
            ? emptyWay : (cache.cursor[set]++ & (SharedWireCache::kWays - 1));
        const size_t idx = base + way;
        auto& victim = cache.entries[idx];
        victim.hash = h;
        victim.version = SharedWireCache::nextVersion(victim.version);
        victim.stripRemoteLayout = stripRemoteLayout;
        victim.populated = true;
        victim.bytes.assign(bytes, bytes + length);
        victim.facts = finalizeSharedFacts(std::move(facts));
        if (canSkipEmpty && !victim.facts) return -2;
        return SharedWireCache::packHint(idx, victim.version);
      }
      return 0;
    }
  }
  return valid(bytes, length) ? 0 : -1;
}

inline bool adoptHinted(int slot, int32_t cacheHint, bool stripRemoteLayout, bool skipNotify) {
  if (cacheHint <= 0) return false;
  auto& cache = sharedWireCache();
  const size_t idx = static_cast<size_t>(cacheHint) & SharedWireCache::kIndexMask;
  const uint32_t ver = static_cast<uint32_t>(cacheHint) >> SharedWireCache::kVersionShift;
  auto& hinted = cache.entries[idx];
  if (ver == 0 || hinted.version != ver || hinted.stripRemoteLayout != stripRemoteLayout)
    return false;
  if (skipNotify) commitSharedStyleFactsFast(slot, hinted.facts);
  else commitSharedStyleFacts(slot, hinted.facts, false);
  return true;
}

inline Changes adopt(int slot, const uint8_t* bytes, size_t length, bool hasLayout,
                     std::span<const PaintLease> local,
                     const PaintStyleFacts* previousCameraStyle = nullptr,
                     bool stripRemoteLayout = false, bool skipNotify = false,
                     int32_t cacheHint = 0) {
  SharedWireEntry* cached = nullptr;
  uint64_t cacheHash = 0;
  if (!hasLayout && local.empty() && !previousCameraStyle && length <= 4096) {
    if (adoptHinted(slot, cacheHint, stripRemoteLayout, skipNotify))
      return {false, false, false};
    auto& cache = sharedWireCache();
    cacheHash = wireHash(bytes, length);
    const size_t set = (cacheHash ^ (stripRemoteLayout ? 0x9e3779b97f4a7c15ull : 0ull)) &
        (SharedWireCache::kSets - 1);
    const size_t base = set * SharedWireCache::kWays;
    size_t emptyWay = SharedWireCache::kWays;
    for (size_t w = 0; w < SharedWireCache::kWays; ++w) {
      auto& entry = cache.entries[base + w];
      if (!entry.populated) {
        if (emptyWay == SharedWireCache::kWays) emptyWay = w;
        continue;
      }
      if (entry.hash == cacheHash && entry.stripRemoteLayout == stripRemoteLayout &&
          entry.bytes.size() == length &&
          peach_paint_record::sameBytes64(entry.bytes.data(), bytes, length)) {
        if (skipNotify) commitSharedStyleFactsFast(slot, entry.facts);
        else commitSharedStyleFacts(slot, entry.facts, false);
        return {false, false, false};
      }
    }
    const size_t way = emptyWay < SharedWireCache::kWays
        ? emptyWay : (cache.cursor[set]++ & (SharedWireCache::kWays - 1));
    cached = &cache.entries[base + way];
  }
  PaintStyleFacts facts;
  decode(bytes, length, facts, slot, stripRemoteLayout);
  if (cached && isStaticCacheable(facts)) {
    auto shared = finalizeSharedFacts(std::move(facts));
    cached->hash = cacheHash;
    cached->version = SharedWireCache::nextVersion(cached->version);
    cached->stripRemoteLayout = stripRemoteLayout;
    cached->populated = true;
    cached->bytes.assign(bytes, bytes + length);
    cached->facts = shared;
    if (skipNotify) commitSharedStyleFactsFast(slot, shared);
    else commitSharedStyleFacts(slot, shared, false);
    return {false, false, false};
  }
  const auto& current = styleFacts(slot);
  const bool hasLeases = !local.empty() || !facts.leases.empty();
  const auto owned = hasLeases ? ownedFields(local, facts.leases) : std::vector<uint32_t>{};
  if (hasLeases) keepOwned(current, local, owned, facts);
  Changes changes{hasLayout && layoutChanged(current, facts),
                  previousCameraStyle && sameCameraContentStyle(*previousCameraStyle, facts), false};
  PaintStyleFacts before;
  if (!owned.empty()) before = current;
  commitStyleFacts(slot, std::move(facts));
  changes.absorbed = !owned.empty() && sameStyleFacts(before, styleFacts(slot));
  return changes;
}
}
#endif
