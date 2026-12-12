#ifndef PEACH_CORE_PAINT_PROPS_RECORD_H_
#define PEACH_CORE_PAINT_PROPS_RECORD_H_
#include "node_record.h"
#include "../paint/walk_order.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <type_traits>

namespace peach_paint_record {
using peach_paint::PaintValue;
using namespace peach_paint;
using Bytes = std::vector<uint8_t>;

template<class T> inline void append(Bytes& bytes, T value) {
  const size_t at = bytes.size();
  bytes.resize(at + sizeof value);
  std::memcpy(bytes.data() + at, &value, sizeof value);
}
inline void number(Bytes& bytes, double value) {
  append(bytes, std::isnan(value) ? std::numeric_limits<double>::quiet_NaN() : value);
}
inline void text(Bytes& bytes, const std::string& value) {
  const uint32_t len = static_cast<uint32_t>(value.size());
  const size_t at = bytes.size();
  bytes.resize(at + sizeof len + len);
  std::memcpy(bytes.data() + at, &len, sizeof len);
  if (len) std::memcpy(bytes.data() + at + sizeof len, value.data(), len);
}
inline void sortPaintEntries(std::pair<uint32_t, const PaintValue*>* entries, size_t count) {
  if (count <= 16) {
    for (size_t i = 1; i < count; ++i) {
      const auto key = entries[i];
      size_t j = i;
      while (j > 0 && entries[j - 1].first > key.first) {
        entries[j] = entries[j - 1];
        --j;
      }
      entries[j] = key;
    }
    return;
  }
  using Entry = std::pair<uint32_t, const PaintValue*>;
  // qsort relocates entries bytewise, which a pair with trivial copy and destroy allows
  static_assert(std::is_trivially_copy_constructible_v<Entry> &&
                std::is_trivially_destructible_v<Entry>);
  std::qsort(entries, count, sizeof(Entry), [](const void* a, const void* b) {
    const uint32_t l = static_cast<const Entry*>(a)->first;
    const uint32_t r = static_cast<const Entry*>(b)->first;
    return l < r ? -1 : (l > r ? 1 : 0);
  });
}
inline void encode(Bytes& bytes, const PaintValue& value) {
  // a handler id names a function in the author realm and a live value its lanes,
  // so a function crosses as undefined and a live value as its sample
  if (value.kind == kPaintFunction) return append(bytes, static_cast<uint32_t>(kUndefined));
  if (value.kind == kPaintLive)
    return value.elements.empty() ? append(bytes, static_cast<uint32_t>(kUndefined))
                                  : encode(bytes, value.elements[0]);
  // only the author can sample a host leaf again after the scene crosses realms
  if (value.kind == kObject && value.members.size() == 1) {
    const auto& entry = *value.members.begin();
    if (entry.first == kGlassHostLeaf) {
      encode(bytes, entry.second);
      return;
    }
    append(bytes, static_cast<uint32_t>(kObject));
    append(bytes, static_cast<uint32_t>(1));
    append(bytes, entry.first);
    encode(bytes, entry.second);
    return;
  }
  append(bytes, static_cast<uint32_t>(value.kind));
  if (value.kind == kNumber || value.kind == kBoolean || value.kind == kOpaqueArray) number(bytes, value.number);
  if (value.kind == kString) text(bytes, value.text);
  if (value.kind == kBoundScalar) { number(bytes, value.floatValue()); text(bytes, value.text); }
  if (value.kind == kObject) {
    const size_t count = value.members.size();
    append(bytes, static_cast<uint32_t>(count));
    if (count == 1) {
      const auto& entry = *value.members.begin();
      append(bytes, entry.first);
      encode(bytes, entry.second);
    } else if (count <= 16) {
      std::pair<uint32_t, const PaintValue*> small[16];
      size_t n = 0;
      for (const auto& entry : value.members) small[n++] = {entry.first, &entry.second};
      sortPaintEntries(small, n);
      for (size_t i = 0; i < n; ++i) { append(bytes, small[i].first); encode(bytes, *small[i].second); }
    } else {
      std::vector<std::pair<uint32_t, const PaintValue*>> large;
      large.reserve(count);
      for (const auto& entry : value.members) large.emplace_back(entry.first, &entry.second);
      sortPaintEntries(large.data(), large.size());
      for (const auto& entry : large) { append(bytes, entry.first); encode(bytes, *entry.second); }
    }
  }
  if (value.kind == kArray) {
    append(bytes, static_cast<uint32_t>(value.elements.size()));
    for (const auto& entry : value.elements) encode(bytes, entry);
  }
}
struct Reader {
  const uint8_t* at;
  const uint8_t* end;
  template<class T> bool read(T& output) {
    if (size_t(end - at) < sizeof output) return false;
    std::memcpy(&output, at, sizeof output); at += sizeof output;
    return true;
  }
  bool text(std::string& output) {
    uint32_t bytes;
    if (!read(bytes) || bytes > size_t(end - at)) return false;
    output.assign(reinterpret_cast<const char*>(at), bytes); at += bytes;
    return true;
  }
  bool textView(const char*& data, uint32_t& bytes) {
    if (!read(bytes) || bytes > size_t(end - at)) return false;
    data = reinterpret_cast<const char*>(at); at += bytes;
    return true;
  }
  bool skipText() {
    uint32_t bytes;
    if (!read(bytes) || bytes > size_t(end - at)) return false;
    at += bytes;
    return true;
  }
  bool skipValue(unsigned depth = 0) {
    uint32_t kind;
    if (depth > 256 || !read(kind) || kind > kBoundScalar) return false;
    if (kind == kNumber || kind == kBoolean || kind == kOpaqueArray) {
      double n;
      if (!read(n)) return false;
      if (kind == kBoolean && n != 0 && n != 1) return false;
      if (kind == kOpaqueArray && (!std::isfinite(n) || n < 0 || std::floor(n) != n)) return false;
    } else if (kind == kString) {
      if (!skipText()) return false;
    } else if (kind == kBoundScalar) {
      double n;
      if (!read(n) || !skipText()) return false;
    } else if (kind == kObject || kind == kArray) {
      uint32_t count;
      if (!read(count) || count > size_t(end - at) / (kind == kObject ? 8 : 4)) return false;
      if (kind == kObject) {
        uint32_t small[16];
        std::vector<uint32_t> large;
        for (uint32_t index = 0; index < count; ++index) {
          uint32_t field;
          if (!read(field)) return false;
          if (count <= 16) {
            for (uint32_t prev = 0; prev < index; ++prev)
              if (small[prev] == field) return false;
            small[index] = field;
          } else {
            large.push_back(field);
          }
          if (!skipValue(depth + 1)) return false;
        }
        if (count > 16) {
          std::sort(large.begin(), large.end());
          if (std::adjacent_find(large.begin(), large.end()) != large.end()) return false;
        }
      } else {
        for (uint32_t index = 0; index < count; ++index)
          if (!skipValue(depth + 1)) return false;
      }
    }
    return true;
  }
  bool value(PaintValue& output, int slot, unsigned depth = 0) {
    uint32_t kind;
    if (depth > 256 || !read(kind) || kind > kBoundScalar) return false;
    output.kind = kind; output.slot = slot;
    if (kind == kNumber || kind == kBoolean || kind == kOpaqueArray) {
      if (!read(output.number)) return false;
      if (kind == kBoolean && output.number != 0 && output.number != 1) return false;
      if (kind == kOpaqueArray && (!std::isfinite(output.number) || output.number < 0 || std::floor(output.number) != output.number)) return false;
    }
    if (kind == kString && !text(output.text)) return false;
    if (kind == kBoundScalar) {
      output.projected = true;
      if (!read(output.number) || !text(output.text)) return false;
    }
    if (kind == kObject || kind == kArray) {
      uint32_t count;
      if (!read(count) || count > size_t(end - at) / (kind == kObject ? 8 : 4)) return false;
      if (kind == kObject) output.members.reserve(count);
      else output.elements.reserve(count);
      for (uint32_t index = 0; index < count; ++index) {
        uint32_t field;
        if (kind == kObject && !read(field)) return false;
        PaintValue child;
        if (!value(child, slot, depth + 1)) return false;
        if (kind == kObject) { if (!output.members.emplace(field, std::move(child)).second) return false; }
        else output.elements.push_back(std::move(child));
      }
    }
    return true;
  }
  bool rootProps(PaintValue& output, int slot, uint32_t stripDefaultKind) {
    if (!stripDefaultKind || size_t(end - at) < sizeof(uint32_t)) return value(output, slot);
    uint32_t kind;
    std::memcpy(&kind, at, sizeof kind);
    if (kind != kObject) return value(output, slot);
    at += sizeof kind;
    uint32_t count;
    if (!read(count) || count > size_t(end - at) / 8) return false;
    constexpr uint32_t kTypeField = paintField("__type");
    constexpr uint32_t kView = paintField("view");
    constexpr uint32_t kText = paintField("text");
    constexpr uint32_t kImage = paintField("image");
    constexpr uint32_t kScroll = paintField("scrollview");
    const auto redundantType = [&](const char* data, uint32_t bytes) -> bool {
      return (stripDefaultKind == kView && bytes == 4 && std::memcmp(data, "view", 4) == 0) ||
          (stripDefaultKind == kText && bytes == 4 && std::memcmp(data, "text", 4) == 0) ||
          (stripDefaultKind == kImage && bytes == 5 && std::memcmp(data, "image", 5) == 0) ||
          (stripDefaultKind == kScroll && bytes == 10 && std::memcmp(data, "scrollview", 10) == 0);
    };
    if (count == 1) {
      const uint8_t* saved = at;
      uint32_t field, childKind;
      const char* data = nullptr;
      uint32_t bytes = 0;
      if (read(field) && field == kTypeField && read(childKind) && childKind == kString &&
          textView(data, bytes) && redundantType(data, bytes)) {
        output.kind = kUndefined;
        output.slot = slot;
        return true;
      }
      at = saved;
    }
    output.kind = kObject;
    output.slot = slot;
    bool skippedType = false;
    if (count > 1) output.members.reserve(count);
    for (uint32_t index = 0; index < count; ++index) {
      uint32_t field;
      if (!read(field)) return false;
      if (field == kTypeField) {
        if (skippedType || output.members.contains(kTypeField)) return false;
        const uint8_t* saved = at;
        uint32_t childKind;
        const char* data = nullptr;
        uint32_t bytes = 0;
        if (read(childKind) && childKind == kString && textView(data, bytes) &&
            redundantType(data, bytes)) {
          skippedType = true;
          continue;
        }
        at = saved;
      }
      PaintValue child;
      if (!value(child, slot, 1)) return false;
      if (!output.members.emplace(field, std::move(child)).second) return false;
    }
    if (skippedType && output.members.empty()) output.kind = kUndefined;
    return true;
  }
};
struct Record {
  uint32_t kind = 0, flags = 0;
  std::array<double,12> values;
  PaintValue props;
  uint32_t canvasMask = 0;
  CanvasNodeProps canvas;
};
inline constexpr uint32_t kStickyHiddenWire = 1u << 27;
inline constexpr uint32_t kRemoveClippedWire = 1u << 29;
inline constexpr uint32_t kPlacementChildWire = 1u << 30;
inline constexpr uint32_t kPlacementOriginWire = 1u << 31;
inline constexpr uint32_t kCanvasNoteScaleMask = 3u;
inline constexpr uint32_t kCanvasOutlineBit = 1u << 2;
inline constexpr uint32_t kCanvasPropsBit = 1u << 4;
inline constexpr uint32_t kCanvasMaskAllowed =
    kCanvasNoteScaleMask | kCanvasOutlineBit | kCanvasPropsBit;

inline float canonicalFloat(float value) {
  return std::isnan(value) ? std::numeric_limits<float>::quiet_NaN()
                           : (value == 0.0f ? 0.0f : value);
}

inline bool isRedundantRemoteType(const PaintValue& value, uint32_t defaultKind) {
  if (value.kind != kString) return false;
  constexpr uint32_t kView = paintField("view");
  constexpr uint32_t kText = paintField("text");
  constexpr uint32_t kImage = paintField("image");
  constexpr uint32_t kScroll = paintField("scrollview");
  return (defaultKind == kView && value.text == "view") ||
      (defaultKind == kText && value.text == "text") ||
      (defaultKind == kImage && value.text == "image") ||
      (defaultKind == kScroll && value.text == "scrollview");
}
inline void encodeRemoteRootProps(Bytes& bytes, const PaintValue& value, uint32_t defaultKind) {
  if (value.kind != kObject) {
    encode(bytes, value);
    return;
  }
  constexpr uint32_t kTypeField = paintField("__type");
  if (value.members.size() == 1) {
    const auto& entry = *value.members.begin();
    if (entry.first == kTypeField && isRedundantRemoteType(entry.second, defaultKind)) {
      append(bytes, static_cast<uint32_t>(kUndefined));
      return;
    }
    if (entry.first == kGlassHostLeaf) {
      encode(bytes, entry.second);
      return;
    }
    append(bytes, static_cast<uint32_t>(kObject));
    append(bytes, static_cast<uint32_t>(1));
    append(bytes, entry.first);
    encode(bytes, entry.second);
    return;
  }
  if (value.members.size() == 2) {
    auto it = value.members.begin();
    const auto& first = *it;
    const auto& second = *(++it);
    const std::pair<const uint32_t, PaintValue>* other = nullptr;
    if (first.first == kTypeField && isRedundantRemoteType(first.second, defaultKind))
      other = &second;
    else if (second.first == kTypeField && isRedundantRemoteType(second.second, defaultKind))
      other = &first;
    if (!other) {
      encode(bytes, value);
      return;
    }
    if (other->first == kGlassHostLeaf) {
      encode(bytes, other->second);
      return;
    }
    append(bytes, static_cast<uint32_t>(kObject));
    append(bytes, static_cast<uint32_t>(1));
    append(bytes, other->first);
    encode(bytes, other->second);
    return;
  }
  const auto typeIt = value.members.find(kTypeField);
  if (typeIt == value.members.end() || !isRedundantRemoteType(typeIt->second, defaultKind)) {
    encode(bytes, value);
    return;
  }
  append(bytes, static_cast<uint32_t>(kObject));
  const size_t count = value.members.size() - 1;
  append(bytes, static_cast<uint32_t>(count));
  if (count <= 16) {
    std::pair<uint32_t, const PaintValue*> small[16];
    size_t n = 0;
    for (const auto& entry : value.members)
      if (entry.first != kTypeField) small[n++] = {entry.first, &entry.second};
    sortPaintEntries(small, n);
    for (size_t i = 0; i < n; ++i) { append(bytes, small[i].first); encode(bytes, *small[i].second); }
  } else {
    std::vector<std::pair<uint32_t, const PaintValue*>> large;
    large.reserve(count);
    for (const auto& entry : value.members)
      if (entry.first != kTypeField) large.emplace_back(entry.first, &entry.second);
    sortPaintEntries(large.data(), large.size());
    for (const auto& entry : large) { append(bytes, entry.first); encode(bytes, *entry.second); }
  }
}
inline uint32_t importedPaintVisibility(const peach_core_scene::NodeRecord& node, uint32_t flags) {
  if (!(node.flags & peach_core_scene::kImportedFabricDrawnByParent)) return flags;
  return (flags & ~kNodeHidden) | (node.hidden() ? kNodeHidden : 0u);
}
inline uint32_t computeWireFlags(const peach_core_scene::NodeRecord& node, int slot,
                                 const PaintNodeFacts& facts, bool hasLayout) {
  const auto interaction = uint32_t(node.values[peach_core_scene::kInteractionFacts]);
  // the painter imports geometry without the author's css layout nodes.
  const bool aboveInFlow = hasLayout
      ? cssPaintsAboveInFlow(slot, peach_scene::scene_doubles[slot * peach_scene::kF64Stride + peach_scene::kOpacity])
      : (facts.flags & kNodeCssAboveInFlow) != 0;
  return (facts.flags & ~kNodeCssAboveInFlow) |
      (aboveInFlow ? kNodeCssAboveInFlow : 0u) |
      ((interaction & peach_core_scene::kStickyHiddenOnScroll) ? kStickyHiddenWire : 0u) |
      ((interaction & peach_core_scene::kRemoveClippedSubviews) ? kRemoveClippedWire : 0u) |
      ((node.flags & peach_core_scene::kNativePlacementChild) ? kPlacementChildWire : 0u) |
      ((node.flags & peach_core_scene::kNativePlacementOrigin) ? kPlacementOriginWire : 0u);
}
inline uint32_t computeWireFlags(const peach_core_scene::NodeRecord& node, int slot,
                                 const PaintNodeFacts& facts) {
  return computeWireFlags(node, slot, facts, peach_layout::hasAnyNode());
}
inline void appendCanvasTail(Bytes& bytes, const CanvasNodeProps& canvas, uint32_t canvasMask) {
  if (canvasMask == 0) return;
  append(bytes, canvasMask);
  if (canvasMask & kCanvasPropsBit) {
    append(bytes, canonicalFloat(canvas.minZoom));
    append(bytes, canonicalFloat(canvas.captionLift));
    append(bytes, canonicalFloat(canvas.rimShadowZoom));
    append(bytes, canonicalFloat(canvas.outlineWidth));
    append(bytes, canonicalFloat(canvas.outlineRadius));
    append(bytes, canonicalFloat(canvas.outlineMaxRadius));
    append(bytes, canonicalFloat(canvas.labelWidth));
    append(bytes, canonicalFloat(canvas.labelClearance));
  }
}
inline bool sameWireDouble(const uint8_t* wireAt, double local) {
  const double canonical = std::isnan(local) ? std::numeric_limits<double>::quiet_NaN() : local;
  return std::memcmp(wireAt, &canonical, sizeof canonical) == 0;
}

inline bool sameBytes64(const void* lhs, const void* rhs, size_t length) {
  const auto* a = static_cast<const uint8_t*>(lhs);
  const auto* b = static_cast<const uint8_t*>(rhs);
  size_t i = 0;
  for (; i + 8 <= length; i += 8) {
    uint64_t wa, wb;
    std::memcpy(&wa, a + i, 8);
    std::memcpy(&wb, b + i, 8);
    if (wa != wb) return false;
  }
  for (; i < length; ++i)
    if (a[i] != b[i]) return false;
  return true;
}

inline uint8_t* defaultPackBuffer() {
  alignas(8) static uint8_t buf[116];
  static bool initialized = false;
  if (!initialized) {
    const uint32_t hdr[4] = {1u, 0u, 0u, 116u};
    const double vals[12] = {0, 0, 0, std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(), 0, 0, 0, 0, 0, 0, 1.0};
    const uint32_t undef = kUndefined;
    std::memcpy(buf, hdr, sizeof hdr);
    std::memcpy(buf + 16, vals, sizeof vals);
    std::memcpy(buf + 112, &undef, sizeof undef);
    initialized = true;
  }
  return buf;
}
inline const uint8_t* defaultValuesBytes() {
  return defaultPackBuffer() + 16;
}
inline void copyResolvedValues(uint8_t* dst, const PaintNodeFacts& facts, double sx, double sy,
                               bool defaultValues) {
  if (defaultValues) {
    std::memcpy(dst, defaultValuesBytes(), 12 * sizeof(double));
    return;
  }
  constexpr double kQuietNaN = std::numeric_limits<double>::quiet_NaN();
  const double values[12] = {
      facts.refreshPull, facts.stretchX, facts.stretchY,
      std::isnan(facts.contentWidth) ? kQuietNaN : facts.contentWidth,
      std::isnan(facts.contentHeight) ? kQuietNaN : facts.contentHeight,
      double(facts.uikitScroll), facts.wireSubtreeRevision, facts.styleEpoch, facts.contentEpoch,
      sx, sy, facts.zoomScale};
  std::memcpy(dst, values, sizeof values);
}
inline void packIntoResolved(Bytes& bytes, const PaintNodeFacts& facts, uint32_t flags,
                             double sx, double sy, const PaintValue* propsPtr, bool emptyProps,
                             const CanvasNodeProps& canvas, bool hasProps,
                             bool remote, uint32_t defaultKind, bool defaultValues = false) {
  bytes.clear();
  if (bytes.capacity() < 128) bytes.reserve(128);
  constexpr size_t kHeaderBytes = 4 * sizeof(uint32_t);
  constexpr size_t kValuesBytes = 12 * sizeof(double);
  constexpr double kQuietNaN = std::numeric_limits<double>::quiet_NaN();
  const uint32_t canvasMask =
      (static_cast<uint32_t>(facts.noteScale) & kCanvasNoteScaleMask) |
      (facts.canvasOutline ? kCanvasOutlineBit : 0u) |
      (hasProps ? kCanvasPropsBit : 0u);
  if (emptyProps && canvasMask == 0) {
    bytes.resize(kHeaderBytes + kValuesBytes + sizeof(uint32_t));
    const uint32_t fixedHeader[4] = {1u, facts.kind, flags, uint32_t(bytes.size())};
    std::memcpy(bytes.data(), fixedHeader, sizeof fixedHeader);
    copyResolvedValues(bytes.data() + kHeaderBytes, facts, sx, sy, defaultValues);
    const uint32_t undef = kUndefined;
    std::memcpy(bytes.data() + kHeaderBytes + kValuesBytes, &undef, sizeof undef);
    return;
  }
  if (!emptyProps && canvasMask == 0 && remote && propsPtr->kind == kObject) {
    constexpr uint32_t kTypeField = paintField("__type");
    const size_t sz = propsPtr->members.size();
    if (sz >= 1 && sz <= 5) {
      std::pair<uint32_t, const PaintValue*> scalars[4];
      size_t count = 0;
      bool allScalar = true;
      for (const auto& entry : propsPtr->members) {
        if (entry.first == kTypeField && isRedundantRemoteType(entry.second, defaultKind))
          continue;
        if (entry.first == kGlassHostLeaf ||
            (entry.second.kind != kBoolean && entry.second.kind != kNumber) ||
            count == 4) {
          allScalar = false;
          break;
        }
        scalars[count++] = {entry.first, &entry.second};
      }
      if (allScalar && count > 0) {
        for (size_t i = 1; i < count; ++i) {
          const auto key = scalars[i];
          size_t j = i;
          while (j > 0 && scalars[j - 1].first > key.first) {
            scalars[j] = scalars[j - 1];
            --j;
          }
          scalars[j] = key;
        }
        const size_t total = kHeaderBytes + kValuesBytes + 2 * sizeof(uint32_t) +
            count * (2 * sizeof(uint32_t) + sizeof(double));
        bytes.resize(total);
        const uint32_t fixedHeader[4] = {1u, facts.kind, flags, uint32_t(total)};
        std::memcpy(bytes.data(), fixedHeader, sizeof fixedHeader);
        copyResolvedValues(bytes.data() + kHeaderBytes, facts, sx, sy, defaultValues);
        uint8_t* dst = bytes.data() + kHeaderBytes + kValuesBytes;
        const uint32_t objHead[2] = {static_cast<uint32_t>(kObject), static_cast<uint32_t>(count)};
        std::memcpy(dst, objHead, sizeof objHead);
        dst += sizeof objHead;
        for (size_t i = 0; i < count; ++i) {
          const uint32_t fh[2] = {scalars[i].first, static_cast<uint32_t>(scalars[i].second->kind)};
          std::memcpy(dst, fh, sizeof fh);
          dst += sizeof fh;
          const double num = std::isnan(scalars[i].second->number) ? kQuietNaN : scalars[i].second->number;
          std::memcpy(dst, &num, sizeof num);
          dst += sizeof num;
        }
        return;
      }
    }
  }
  const uint32_t header[4] = {1u, facts.kind, flags, 0u};
  bytes.resize(kHeaderBytes + kValuesBytes);
  std::memcpy(bytes.data(), header, sizeof header);
  copyResolvedValues(bytes.data() + kHeaderBytes, facts, sx, sy, defaultValues);
  if (emptyProps) append(bytes, static_cast<uint32_t>(kUndefined));
  else if (remote) encodeRemoteRootProps(bytes, *propsPtr, defaultKind);
  else encode(bytes, *propsPtr);
  appendCanvasTail(bytes, canvas, canvasMask);
  const uint32_t size = bytes.size();
  std::memcpy(bytes.data() + 12, &size, sizeof size);
}

// a slot-bound scroll view packs the offset it was bound at, so its record
// changes only when the binding does
inline void packInto(Bytes& bytes, const peach_core_scene::NodeRecord& node, int slot,
                     std::optional<std::array<double, 2>> boundScroll = std::nullopt,
                     bool remote = false, uint32_t defaultKind = 0) {
  const auto& facts = nodeFacts(slot);
  const auto flags = computeWireFlags(node, slot, facts);
  const double sx = boundScroll ? (*boundScroll)[0] : facts.scrollX;
  const double sy = boundScroll ? (*boundScroll)[1] : facts.scrollY;
  const auto* propsPtr = findPaintPropsConst(slot);
  const bool emptyProps = !propsPtr || propsPtr->kind == kUndefined;
  const auto& canvas = canvasProps(slot);
  packIntoResolved(bytes, facts, flags, sx, sy, propsPtr, emptyProps, canvas, hasCanvasProps(canvas),
                   remote, defaultKind);
}
constexpr uint64_t mixHash64(uint64_t value, uint64_t word) {
  value = (value ^ word) * 0xff51afd7ed558ccdull;
  return value ^ (value >> 32);
}
inline constexpr uint64_t kEmptyTailHash =
    mixHash64(0x9e3779b97f4a7c15ull, uint64_t(static_cast<uint32_t>(kUndefined)));
inline uint64_t hashPackedStep(uint64_t value, const uint8_t* bytes, size_t length) {
  for (; length >= 8; bytes += 8, length -= 8) {
    uint64_t word;
    std::memcpy(&word, bytes, 8);
    value = mixHash64(value, word);
  }
  if (length) {
    uint64_t tail = 0;
    std::memcpy(&tail, bytes, length);
    value = mixHash64(value, tail);
  }
  return value;
}
inline uint64_t defaultValuesHash() {
  static const uint64_t kHash =
      hashPackedStep(0x9e3779b97f4a7c15ull, defaultValuesBytes(), 96);
  return kHash;
}
inline uint64_t finishPackedHash(uint64_t tailHash, uint64_t hdr0, uint64_t hdr1,
                                 uint64_t valuesHash, size_t totalBytes) {
  uint64_t h = mixHash64(tailHash, hdr0);
  h = mixHash64(h, hdr1);
  h = mixHash64(h, valuesHash);
  h = mixHash64(h, totalBytes);
  return h | 1ull;
}
inline uint64_t hashPacked(std::span<const uint8_t> bytes, bool defaultValues) {
  const uint64_t valuesHash = defaultValues
      ? defaultValuesHash()
      : hashPackedStep(0x9e3779b97f4a7c15ull, bytes.data() + 16, 96);
  const uint64_t tailHash =
      hashPackedStep(0x9e3779b97f4a7c15ull, bytes.data() + 112, bytes.size() - 112);
  uint64_t hdr0, hdr1;
  std::memcpy(&hdr0, bytes.data(), 8);
  std::memcpy(&hdr1, bytes.data() + 8, 8);
  return finishPackedHash(tailHash, hdr0, hdr1, valuesHash, bytes.size());
}
struct PackedPaintProps {
  std::span<const uint8_t> bytes;
  bool defaultValues = false;
  uint64_t hash = 0;
};
struct PackedPropsCacheEntry {
  uint32_t internId = 0;
  uint32_t kind = 0;
  uint32_t flags = 0;
  uint32_t defaultKind = 0;
  bool remote = false;
  bool isDefault = false;
  uint64_t hash = 0;
  Bytes bytes;
};
struct PackedPropsCache {
  static constexpr size_t kSets = 256;
  static constexpr size_t kWays = 4;
  std::array<PackedPropsCacheEntry, kSets * kWays> entries{};
  std::array<uint8_t, kSets> cursor{};
};
inline PackedPropsCache& packedPropsCache() {
  static PackedPropsCache cache{};
  return cache;
}
struct PackedTailCacheEntry {
  uint32_t internId = 0;
  uint32_t defaultKind = 0;
  bool remote = false;
  uint64_t tailHash = 0;
  Bytes tail;
};
struct PackedTailCache {
  static constexpr size_t kSets = 128;
  static constexpr size_t kWays = 4;
  std::array<PackedTailCacheEntry, kSets * kWays> entries{};
  std::array<uint8_t, kSets> cursor{};
};
inline PackedTailCache& packedTailCache() {
  static PackedTailCache cache{};
  return cache;
}
inline uint8_t* packedScratchBuf() {
  alignas(8) static uint8_t buf[4096];
  return buf;
}
inline PackedPaintProps packSpan(Bytes& bytes, const peach_core_scene::NodeRecord& node, int slot,
                                 std::optional<std::array<double, 2>> boundScroll = std::nullopt,
                                 bool remote = false, uint32_t defaultKind = 0,
                                 bool hasLayout = true, bool hasCanvas = true) {
  const auto& facts = nodeFacts(slot);
  const auto flags = computeWireFlags(node, slot, facts, hasLayout);
  const double sx = boundScroll ? (*boundScroll)[0] : facts.scrollX;
  const double sy = boundScroll ? (*boundScroll)[1] : facts.scrollY;
  const auto* propsPtr = findPaintPropsConst(slot);
  static const CanvasNodeProps kEmptyCanvas{};
  const auto& canvas = hasCanvas ? canvasProps(slot) : kEmptyCanvas;
  const bool hasProps = hasCanvas && hasCanvasProps(canvas);
  const bool defaultVals =
      facts.refreshPull == 0 && facts.stretchX == 0 && facts.stretchY == 0 &&
      std::isnan(facts.contentWidth) && std::isnan(facts.contentHeight) &&
      facts.uikitScroll == 0 && facts.wireSubtreeRevision == 0 &&
      facts.styleEpoch == 0 && facts.contentEpoch == 0 &&
      sx == 0 && sy == 0 && facts.zoomScale == 1.0;
  const bool noCanvas = facts.noteScale == CanvasNoteScale::none && !facts.canvasOutline && !hasProps;
  const bool nullProps = !propsPtr || propsPtr->kind == kUndefined;
  if (nullProps && noCanvas) {
    if (defaultVals && flags == 0 && facts.kind == defaultKind) {
      uint8_t* defaultBuf = defaultPackBuffer();
      std::memcpy(defaultBuf + 4, &facts.kind, sizeof facts.kind);
      return {{defaultBuf, 116}, true, 0};
    }
    uint8_t* dst = packedScratchBuf();
    const uint32_t fixedHeader[4] = {1u, facts.kind, flags, 116u};
    std::memcpy(dst, fixedHeader, sizeof fixedHeader);
    uint64_t valuesHash;
    if (defaultVals) {
      std::memcpy(dst + 16, defaultValuesBytes(), 96);
      valuesHash = defaultValuesHash();
    } else {
      constexpr double kQuietNaN = std::numeric_limits<double>::quiet_NaN();
      const double vals[12] = {
          facts.refreshPull, facts.stretchX, facts.stretchY,
          std::isnan(facts.contentWidth) ? kQuietNaN : facts.contentWidth,
          std::isnan(facts.contentHeight) ? kQuietNaN : facts.contentHeight,
          double(facts.uikitScroll), facts.wireSubtreeRevision, facts.styleEpoch, facts.contentEpoch,
          sx, sy, facts.zoomScale};
      std::memcpy(dst + 16, vals, sizeof vals);
      valuesHash = 0x9e3779b97f4a7c15ull;
      for (int i = 0; i < 12; ++i) {
        uint64_t w;
        std::memcpy(&w, vals + i, 8);
        valuesHash = mixHash64(valuesHash, w);
      }
    }
    const uint32_t undef = static_cast<uint32_t>(kUndefined);
    std::memcpy(dst + 112, &undef, sizeof undef);
    uint64_t hdr0, hdr1;
    std::memcpy(&hdr0, fixedHeader, 8);
    std::memcpy(&hdr1, fixedHeader + 2, 8);
    return {{dst, 116}, defaultVals,
            finishPackedHash(kEmptyTailHash, hdr0, hdr1, valuesHash, 116)};
  }
  if (defaultVals && noCanvas) {
    const uint32_t internKey = propsPtr->internId;
    if (internKey != 0) {
      auto& cache = packedPropsCache();
      uint64_t h = (uint64_t(internKey) << 32) ^ facts.kind;
      h = (h ^ ((uint64_t(flags) << 32) | defaultKind)) * 0xff51afd7ed558ccdull;
      h ^= (h >> 32) ^ (remote ? 0x9e3779b97f4a7c15ull : 0ull);
      const size_t set = h & (PackedPropsCache::kSets - 1);
      const size_t base = set * PackedPropsCache::kWays;
      size_t emptyWay = PackedPropsCache::kWays;
      for (size_t w = 0; w < PackedPropsCache::kWays; ++w) {
        auto& entry = cache.entries[base + w];
        if (entry.internId == 0) {
          if (emptyWay == PackedPropsCache::kWays) emptyWay = w;
          continue;
        }
        if (entry.internId == internKey && entry.kind == facts.kind &&
            entry.flags == flags && entry.defaultKind == defaultKind &&
            entry.remote == remote) {
          if (entry.isDefault) {
            uint8_t* defaultBuf = defaultPackBuffer();
            std::memcpy(defaultBuf + 4, &facts.kind, sizeof facts.kind);
            return {{defaultBuf, 116}, true, 0};
          }
          return {entry.bytes, true, entry.hash};
        }
      }
      const bool emptyProps =
          remote && propsPtr->kind == kObject && propsPtr->members.size() == 1 &&
          propsPtr->members.begin()->first == paintField("__type") &&
          isRedundantRemoteType(propsPtr->members.begin()->second, defaultKind);
      const size_t way = emptyWay < PackedPropsCache::kWays
          ? emptyWay : (cache.cursor[set]++ & (PackedPropsCache::kWays - 1));
      auto& slotEntry = cache.entries[base + way];
      slotEntry.internId = internKey;
      slotEntry.kind = facts.kind;
      slotEntry.flags = flags;
      slotEntry.defaultKind = defaultKind;
      slotEntry.remote = remote;
      if (emptyProps && flags == 0 && facts.kind == defaultKind) {
        slotEntry.isDefault = true;
        slotEntry.hash = 0;
        slotEntry.bytes.clear();
        uint8_t* defaultBuf = defaultPackBuffer();
        std::memcpy(defaultBuf + 4, &facts.kind, sizeof facts.kind);
        return {{defaultBuf, 116}, true, 0};
      }
      slotEntry.isDefault = false;
      packIntoResolved(slotEntry.bytes, facts, flags, sx, sy, propsPtr, emptyProps, canvas, false,
                       remote, defaultKind, true);
      slotEntry.hash = hashPacked(slotEntry.bytes, true);
      return {slotEntry.bytes, true, slotEntry.hash};
    }
  }
  if (!nullProps && propsPtr->internId != 0 && noCanvas) {
    const uint32_t keyDefault = remote ? defaultKind : 0u;
    auto& tcache = packedTailCache();
    uint64_t th = (uint64_t(propsPtr->internId) << 32) ^ keyDefault;
    th = (th ^ (remote ? 0x9e3779b97f4a7c15ull : 0ull)) * 0xff51afd7ed558ccdull;
    th ^= th >> 32;
    const size_t set = th & (PackedTailCache::kSets - 1);
    const size_t base = set * PackedTailCache::kWays;
    size_t emptyWay = PackedTailCache::kWays;
    const PackedTailCacheEntry* cachedEntry = nullptr;
    for (size_t w = 0; w < PackedTailCache::kWays; ++w) {
      auto& entry = tcache.entries[base + w];
      if (entry.internId == 0) {
        if (emptyWay == PackedTailCache::kWays) emptyWay = w;
        continue;
      }
      if (entry.internId == propsPtr->internId && entry.defaultKind == keyDefault &&
          entry.remote == remote) {
        cachedEntry = &entry;
        break;
      }
    }
    if (!cachedEntry) {
      const bool emptyProps =
          remote && propsPtr->kind == kObject && propsPtr->members.size() == 1 &&
          propsPtr->members.begin()->first == paintField("__type") &&
          isRedundantRemoteType(propsPtr->members.begin()->second, defaultKind);
      packIntoResolved(bytes, facts, flags, sx, sy, propsPtr, emptyProps, canvas, false, remote,
                       defaultKind, defaultVals);
      const size_t way = emptyWay < PackedTailCache::kWays
          ? emptyWay : (tcache.cursor[set]++ & (PackedTailCache::kWays - 1));
      auto& slotEntry = tcache.entries[base + way];
      slotEntry.internId = propsPtr->internId;
      slotEntry.defaultKind = keyDefault;
      slotEntry.remote = remote;
      slotEntry.tail.assign(bytes.begin() + 112, bytes.end());
      slotEntry.tailHash = hashPackedStep(0x9e3779b97f4a7c15ull, slotEntry.tail.data(),
                                          slotEntry.tail.size());
      uint64_t hdr0, hdr1;
      std::memcpy(&hdr0, bytes.data(), 8);
      std::memcpy(&hdr1, bytes.data() + 8, 8);
      const uint64_t valuesHash = defaultVals
          ? defaultValuesHash()
          : hashPackedStep(0x9e3779b97f4a7c15ull, bytes.data() + 16, 96);
      return {bytes, defaultVals, finishPackedHash(slotEntry.tailHash, hdr0, hdr1, valuesHash, bytes.size())};
    }
    const size_t tailSize = cachedEntry->tail.size();
    const size_t total = 112 + tailSize;
    uint8_t* dst = total <= 4096 ? packedScratchBuf() : (bytes.resize(total), bytes.data());
    const uint32_t fixedHeader[4] = {1u, facts.kind, flags, uint32_t(total)};
    std::memcpy(dst, fixedHeader, sizeof fixedHeader);
    uint64_t valuesHash;
    if (defaultVals) {
      std::memcpy(dst + 16, defaultValuesBytes(), 96);
      valuesHash = defaultValuesHash();
    } else {
      constexpr double kQuietNaN = std::numeric_limits<double>::quiet_NaN();
      const double vals[12] = {
          facts.refreshPull, facts.stretchX, facts.stretchY,
          std::isnan(facts.contentWidth) ? kQuietNaN : facts.contentWidth,
          std::isnan(facts.contentHeight) ? kQuietNaN : facts.contentHeight,
          double(facts.uikitScroll), facts.wireSubtreeRevision, facts.styleEpoch, facts.contentEpoch,
          sx, sy, facts.zoomScale};
      std::memcpy(dst + 16, vals, sizeof vals);
      valuesHash = 0x9e3779b97f4a7c15ull;
      for (int i = 0; i < 12; ++i) {
        uint64_t w;
        std::memcpy(&w, vals + i, 8);
        valuesHash = mixHash64(valuesHash, w);
      }
    }
    std::memcpy(dst + 112, cachedEntry->tail.data(), tailSize);
    uint64_t hdr0, hdr1;
    std::memcpy(&hdr0, fixedHeader, 8);
    std::memcpy(&hdr1, fixedHeader + 2, 8);
    return {{dst, total}, defaultVals,
            finishPackedHash(cachedEntry->tailHash, hdr0, hdr1, valuesHash, total)};
  }
  const bool emptyProps = nullProps ||
      (remote && propsPtr->kind == kObject && propsPtr->members.size() == 1 &&
       propsPtr->members.begin()->first == paintField("__type") &&
       isRedundantRemoteType(propsPtr->members.begin()->second, defaultKind));
  if (emptyProps && flags == 0 && defaultVals && noCanvas) {
    uint8_t* defaultBuf = defaultPackBuffer();
    std::memcpy(defaultBuf + 4, &facts.kind, sizeof facts.kind);
    const std::span<const uint8_t> span{defaultBuf, 116};
    return {span, true, facts.kind == defaultKind ? 0ull : hashPacked(span, true)};
  }
  packIntoResolved(bytes, facts, flags, sx, sy, propsPtr, emptyProps, canvas, hasProps, remote,
                   defaultKind, defaultVals);
  return {bytes, defaultVals, hashPacked(bytes, defaultVals)};
}
inline Bytes pack(const peach_core_scene::NodeRecord& node, int slot,
                  std::optional<std::array<double, 2>> boundScroll = std::nullopt,
                  bool remote = false, uint32_t defaultKind = 0) {
  Bytes bytes;
  packInto(bytes, node, slot, boundScroll, remote, defaultKind);
  return bytes;
}
inline constexpr size_t kScrollOffset = 4 * sizeof(uint32_t) + 9 * sizeof(double);
inline constexpr size_t kRevisionOffset = 4 * sizeof(uint32_t) + 6 * sizeof(double);
inline constexpr uint32_t kRetainedPaintFlags = kNodeLiveCapture | kNodeRtl;

inline void adoptRevisionsOnly(int slot, const uint8_t* bytes, bool adoptScroll = false) {
  auto facts = nodeFacts(slot);
  std::memcpy(&facts.wireSubtreeRevision, bytes + kRevisionOffset, sizeof(double));
  std::memcpy(&facts.styleEpoch, bytes + kRevisionOffset + sizeof(double), sizeof(double));
  if (adoptScroll) {
    std::memcpy(&facts.scrollX, bytes + kScrollOffset, sizeof(double));
    std::memcpy(&facts.scrollY, bytes + kScrollOffset + sizeof(double), sizeof(double));
  }
  setPaintNode(slot, facts);
}
inline void clearScrollOffset(Bytes& bytes) {
  if (bytes.size() >= kScrollOffset + 2 * sizeof(double))
    std::memset(bytes.data() + kScrollOffset, 0, 2 * sizeof(double));
}
inline bool decode(const uint8_t* bytes, size_t length, Record& result, int slot = -1,
                   uint32_t stripDefaultKind = 0) {
  if (length < 16 + 12 * sizeof(double) + sizeof(uint32_t)) return false;
  Reader reader{bytes, bytes + length};
  uint32_t version, size;
  if (!reader.read(version) || version != 1 || !reader.read(result.kind) || !reader.read(result.flags) || !reader.read(size) ||
      size > length || size < 16 + 12 * sizeof(double) + sizeof(uint32_t) || length - size >= 8) return false;
  if (!std::all_of(bytes + size, bytes + length, [](uint8_t byte) { return byte == 0; })) return false;
  reader.end = bytes + size;
  for (double& value : result.values) if (!reader.read(value)) return false;
  if (!(result.values[5] == 0 || result.values[5] == 1) ||
      !reader.rootProps(result.props, slot, stripDefaultKind)) return false;
  result.canvasMask = 0;
  result.canvas = {};
  if (reader.at < reader.end) {
    if (!reader.read(result.canvasMask) || result.canvasMask == 0 ||
        (result.canvasMask & ~kCanvasMaskAllowed) != 0 ||
        (result.canvasMask & kCanvasNoteScaleMask) > static_cast<uint32_t>(CanvasNoteScale::anchor))
      return false;
    if (result.canvasMask & kCanvasPropsBit) {
      if (!reader.read(result.canvas.minZoom) || !reader.read(result.canvas.captionLift) ||
          !reader.read(result.canvas.rimShadowZoom) || !reader.read(result.canvas.outlineWidth) ||
          !reader.read(result.canvas.outlineRadius) || !reader.read(result.canvas.outlineMaxRadius) ||
          !reader.read(result.canvas.labelWidth) || !reader.read(result.canvas.labelClearance))
        return false;
    }
  }
  return reader.at == reader.end;
}
inline uint64_t tailHash(const uint8_t* bytes, size_t length) {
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
struct DecodedTailEntry {
  bool populated = false;
  uint64_t hash = 0;
  uint32_t version = 0;
  uint32_t stripDefaultKind = 0;
  std::vector<uint8_t> tail;
  std::shared_ptr<PaintValue> props;
  bool webViewCapture = false;
  bool glassCover = false;
  bool textInput = false;
  uint32_t canvasMask = 0;
  CanvasNodeProps canvas{};
};
struct DecodedTailCache {
  static constexpr size_t kSets = 512;
  static constexpr size_t kWays = 4;
  static constexpr size_t kTotal = kSets * kWays;
  static constexpr uint32_t kIndexMask = kTotal - 1;
  static constexpr uint32_t kVersionShift = 11;
  static constexpr uint32_t kVersionMax = 0x7ffffu;
  std::array<DecodedTailEntry, kTotal> entries{};
  std::array<uint8_t, kSets> cursor{};

  static int32_t packHint(size_t index, uint32_t version) {
    return static_cast<int32_t>((version << kVersionShift) | static_cast<uint32_t>(index));
  }
  static uint32_t nextVersion(uint32_t v) { return v >= kVersionMax ? 1u : v + 1u; }
};
inline DecodedTailCache& decodedTailCache() {
  static const auto cache = std::make_unique<DecodedTailCache>();
  return *cache;
}
inline bool decodeTailInto(const uint8_t* tail, size_t tailLen, uint32_t stripDefaultKind,
                           DecodedTailEntry& target) {
  Reader reader{tail, tail + tailLen};
  PaintValue props;
  if (!reader.rootProps(props, -1, stripDefaultKind)) return false;
  uint32_t canvasMask = 0;
  CanvasNodeProps canvas{};
  if (reader.at < reader.end) {
    if (!reader.read(canvasMask) || canvasMask == 0 ||
        (canvasMask & ~kCanvasMaskAllowed) != 0 ||
        (canvasMask & kCanvasNoteScaleMask) > static_cast<uint32_t>(CanvasNoteScale::anchor))
      return false;
    if (canvasMask & kCanvasPropsBit) {
      if (!reader.read(canvas.minZoom) || !reader.read(canvas.captionLift) ||
          !reader.read(canvas.rimShadowZoom) || !reader.read(canvas.outlineWidth) ||
          !reader.read(canvas.outlineRadius) || !reader.read(canvas.outlineMaxRadius) ||
          !reader.read(canvas.labelWidth) || !reader.read(canvas.labelClearance))
        return false;
    }
  }
  if (reader.at != reader.end) return false;
  target.stripDefaultKind = stripDefaultKind;
  if (props.defined()) {
    target.webViewCapture = webViewCaptureProp(props);
    target.glassCover = validGlassCoverValue(props.get("__peachCoversGlass"));
    target.textInput = props.get("_isTextInput").truthy();
    if (!target.glassCover && isStaticInternablePaintValue(props))
      props.internId = nextPaintPropsInternId();
    target.props = std::make_shared<PaintValue>(std::move(props));
  } else {
    target.webViewCapture = false;
    target.glassCover = false;
    target.textInput = false;
    target.props.reset();
  }
  target.canvasMask = canvasMask;
  target.canvas = canvas;
  return true;
}
inline uint32_t normalizeStripKind(uint32_t kind) {
  constexpr uint32_t kView = paintField("view");
  constexpr uint32_t kText = paintField("text");
  constexpr uint32_t kImage = paintField("image");
  constexpr uint32_t kScroll = paintField("scrollview");
  return (kind == kView || kind == kText || kind == kImage || kind == kScroll) ? kind : 0;
}
inline bool isRedundantDefaultTypeTail(const uint8_t* tail, size_t tailLen, uint32_t stripKind) {
  if (!stripKind || tailLen < 24 || tailLen > 30) return false;
  uint32_t words[5];
  std::memcpy(words, tail, sizeof words);
  constexpr uint32_t kTypeField = paintField("__type");
  if (words[0] != kObject || words[1] != 1 || words[2] != kTypeField || words[3] != kString)
    return false;
  const uint32_t strLen = words[4];
  if (20u + strLen != tailLen) return false;
  constexpr uint32_t kView = paintField("view");
  constexpr uint32_t kText = paintField("text");
  constexpr uint32_t kImage = paintField("image");
  constexpr uint32_t kScroll = paintField("scrollview");
  const uint8_t* s = tail + 20;
  return (stripKind == kView && strLen == 4 && std::memcmp(s, "view", 4) == 0) ||
      (stripKind == kText && strLen == 4 && std::memcmp(s, "text", 4) == 0) ||
      (stripKind == kImage && strLen == 5 && std::memcmp(s, "image", 5) == 0) ||
      (stripKind == kScroll && strLen == 10 && std::memcmp(s, "scrollview", 10) == 0);
}
inline int32_t validateAndCache(const uint8_t* bytes, size_t length, bool stripDefault = false) {
  constexpr size_t kPrefix = 16 + 12 * sizeof(double);
  if (length < kPrefix + sizeof(uint32_t)) return -1;
  uint32_t header[4];
  std::memcpy(header, bytes, sizeof header);
  const uint32_t version = header[0], kind = header[1], size = header[3];
  if (version != 1 || size > length || size < kPrefix + sizeof(uint32_t) || length - size >= 8)
    return -1;
  for (size_t i = size; i < length; ++i)
    if (bytes[i] != 0) return -1;
  double uikitScroll;
  std::memcpy(&uikitScroll, bytes + 16 + 5 * sizeof(double), sizeof uikitScroll);
  if (!(uikitScroll == 0 || uikitScroll == 1)) return -1;
  const uint8_t* const tail = bytes + kPrefix;
  const size_t tailLen = size - kPrefix;
  if (tailLen == sizeof(uint32_t)) {
    uint32_t kindWord;
    std::memcpy(&kindWord, tail, sizeof kindWord);
    if (kindWord == kUndefined) return 0;
  }
  const uint32_t stripKind = stripDefault ? normalizeStripKind(kind) : 0;
  if (isRedundantDefaultTypeTail(tail, tailLen, stripKind)) return 0;
  if (tailLen <= 2048) {
    auto& cache = decodedTailCache();
    const uint64_t h = tailHash(tail, tailLen) ^ (uint64_t(stripKind) * 0x9e3779b97f4a7c15ull);
    const size_t set = h & (DecodedTailCache::kSets - 1);
    const size_t base = set * DecodedTailCache::kWays;
    size_t emptyWay = DecodedTailCache::kWays;
    for (size_t w = 0; w < DecodedTailCache::kWays; ++w) {
      auto& entry = cache.entries[base + w];
      if (!entry.populated) {
        if (emptyWay == DecodedTailCache::kWays) emptyWay = w;
        continue;
      }
      if (entry.hash == h && entry.stripDefaultKind == stripKind &&
          entry.tail.size() == tailLen &&
          sameBytes64(entry.tail.data(), tail, tailLen))
        return DecodedTailCache::packHint(base + w, entry.version);
    }
    DecodedTailEntry decoded;
    if (!decodeTailInto(tail, tailLen, stripKind, decoded)) return -1;
    const size_t way = emptyWay < DecodedTailCache::kWays
        ? emptyWay : (cache.cursor[set]++ & (DecodedTailCache::kWays - 1));
    const size_t idx = base + way;
    decoded.version = DecodedTailCache::nextVersion(cache.entries[idx].version);
    decoded.populated = true;
    decoded.hash = h;
    decoded.tail.assign(tail, tail + tailLen);
    cache.entries[idx] = std::move(decoded);
    return DecodedTailCache::packHint(idx, cache.entries[idx].version);
  }
  Reader reader{tail, tail + tailLen};
  if (!reader.skipValue()) return -1;
  if (reader.at < reader.end) {
    uint32_t canvasMask;
    if (!reader.read(canvasMask) || canvasMask == 0 ||
        (canvasMask & ~kCanvasMaskAllowed) != 0 ||
        (canvasMask & kCanvasNoteScaleMask) > static_cast<uint32_t>(CanvasNoteScale::anchor))
      return -1;
    if (canvasMask & kCanvasPropsBit) {
      float fields[8];
      if (!reader.read(fields)) return -1;
    }
  }
  return reader.at == reader.end ? 0 : -1;
}
inline bool valid(const uint8_t* bytes, size_t length) {
  return validateAndCache(bytes, length, false) >= 0;
}
inline void adopt(peach_core_scene::NodeRecord& node, int slot, const uint8_t* bytes, size_t length,
                  bool isCreated = false, bool stripDefault = false, int32_t cacheHint = 0) {
  using namespace peach_core_scene;
  constexpr size_t kPrefix = 16 + 12 * sizeof(double);
  uint32_t header[4];
  std::memcpy(header, bytes, sizeof header);
  const uint32_t wireKind = header[1];
  const uint32_t wireFlags = header[2];
  const uint32_t wireSize = header[3];
  const uint32_t stripDefaultKind = stripDefault ? normalizeStripKind(wireKind) : 0;
  double values[12];
  std::memcpy(values, bytes + 16, sizeof values);

  const uint8_t* const tail = bytes + kPrefix;
  const size_t tailLen = wireSize - kPrefix;
  static const DecodedTailEntry kEmptyDecodedTail{};
  std::optional<DecodedTailEntry> localEntry;
  const DecodedTailEntry* decoded = nullptr;
  DecodedTailEntry* cacheSlot = nullptr;
  uint64_t h = 0;
  if (cacheHint > 0) {
    auto& cache = decodedTailCache();
    const size_t idx = static_cast<size_t>(cacheHint) & DecodedTailCache::kIndexMask;
    const uint32_t ver = static_cast<uint32_t>(cacheHint) >> DecodedTailCache::kVersionShift;
    auto& hinted = cache.entries[idx];
    if (ver != 0 && hinted.version == ver && hinted.stripDefaultKind == stripDefaultKind)
      decoded = &hinted;
  }
  if (!decoded) {
    if (tailLen == sizeof(uint32_t)) {
      uint32_t kindWord;
      std::memcpy(&kindWord, tail, sizeof kindWord);
      if (kindWord == kUndefined) decoded = &kEmptyDecodedTail;
    } else if (isRedundantDefaultTypeTail(tail, tailLen, stripDefaultKind)) {
      decoded = &kEmptyDecodedTail;
    }
  }
  if (!decoded && tailLen <= 2048) {
    auto& cache = decodedTailCache();
    h = tailHash(tail, tailLen) ^ (uint64_t(stripDefaultKind) * 0x9e3779b97f4a7c15ull);
    const size_t set = h & (DecodedTailCache::kSets - 1);
    const size_t base = set * DecodedTailCache::kWays;
    size_t emptyWay = DecodedTailCache::kWays;
    for (size_t w = 0; w < DecodedTailCache::kWays; ++w) {
      auto& entry = cache.entries[base + w];
      if (!entry.populated) {
        if (emptyWay == DecodedTailCache::kWays) emptyWay = w;
        continue;
      }
      if (entry.hash == h && entry.stripDefaultKind == stripDefaultKind &&
          entry.tail.size() == tailLen &&
          sameBytes64(entry.tail.data(), tail, tailLen)) {
        decoded = &entry;
        break;
      }
    }
    if (!decoded) {
      const size_t way = emptyWay < DecodedTailCache::kWays
          ? emptyWay : (cache.cursor[set]++ & (DecodedTailCache::kWays - 1));
      cacheSlot = &cache.entries[base + way];
    }
  }
  if (!decoded) {
    DecodedTailEntry& target = cacheSlot ? *cacheSlot : localEntry.emplace();
    decodeTailInto(tail, tailLen, stripDefaultKind, target);
    if (cacheSlot) {
      target.version = DecodedTailCache::nextVersion(target.version);
      target.populated = true;
      target.hash = h;
      target.tail.assign(tail, tail + tailLen);
    }
    decoded = &target;
  }

  if (static_cast<size_t>(slot) >= paintNodeFacts.size())
    ensurePaintCapacity(static_cast<size_t>(slot) + 1);
  auto& facts = paintNodeFacts[slot];
  if (facts.kind != wireKind) {
    const bool wasPortal = isPortalNodeKind(facts.kind);
    const bool isPortal = isPortalNodeKind(wireKind);
    if (wasPortal != isPortal) livePortalSlotCount += isPortal ? 1u : static_cast<uint32_t>(-1);
    facts.kind = wireKind;
  }
  // promotion belongs to this side's layer pass, which flips it only while these facts show it
  facts.flags = (wireFlags & ~(kStickyHiddenWire | kRemoveClippedWire |
      kPlacementChildWire | kPlacementOriginWire | kNodePromoted)) |
      (facts.flags & kRetainedPaintFlags) |
      (!isCreated && node.read(kPromotedLayer) ? kNodePromoted : 0u);
  if (!isCreated || (wireFlags & (kPlacementChildWire | kPlacementOriginWire))) {
    node.flags = (node.flags & ~(kNativePlacementChild | kNativePlacementOrigin)) |
        ((wireFlags & kPlacementChildWire) ? kNativePlacementChild : 0u) |
        ((wireFlags & kPlacementOriginWire) ? kNativePlacementOrigin : 0u);
  }
  if (!isCreated || (wireFlags & (kStickyHiddenWire | kRemoveClippedWire))) {
    node.values[kInteractionFacts] =
        (uint32_t(node.values[kInteractionFacts]) & ~(kStickyHiddenOnScroll | kRemoveClippedSubviews)) |
        (wireFlags & kStickyHiddenWire ? kStickyHiddenOnScroll : 0u) |
        (wireFlags & kRemoveClippedWire ? kRemoveClippedSubviews : 0u);
  }
  facts.refreshPull = values[0]; facts.stretchX = values[1]; facts.stretchY = values[2];
  facts.contentWidth = values[3]; facts.contentHeight = values[4]; facts.uikitScroll = values[5];
  facts.wireSubtreeRevision = values[6]; facts.styleEpoch = values[7]; facts.contentEpoch = values[8];
  if (isCreated || node.read(kScrollSlotBase) <= 0) {
    facts.scrollX = values[9];
    facts.scrollY = values[10];
  }
  facts.zoomScale = values[11];
  facts.noteScale = static_cast<CanvasNoteScale>(decoded->canvasMask & kCanvasNoteScaleMask);
  facts.canvasOutline = (decoded->canvasMask & kCanvasOutlineBit) != 0;
  facts.webViewCapture = decoded->webViewCapture;
  if ((facts.flags & kNodeRefreshHolding) || facts.refreshPull > 0)
    trackRefreshPaint(slot, facts);
  if ((decoded->canvasMask & kCanvasPropsBit) || !isCreated) setCanvasProps(slot, decoded->canvas);
  if (decoded->props) {
    if (decoded->glassCover) {
      markGlassCoverSlot(slot);
    } else if (!isCreated) {
      untrackGlassCoverSlot(slot);
    }
    setSharedPaintProps(slot, decoded->props);
  } else if (!isCreated) {
    untrackGlassCoverSlot(slot);
    erasePaintProps(slot);
  }
  const bool isTi = (facts.flags & kNodeTextInput) != 0 || decoded->textInput;
  if (isTi || (!isCreated && !textInputSlots.empty())) trackTextInputSlot(slot, isTi);
  if (node.flags & peach_core_scene::kImportedFabricDrawnByParent) {
    facts.flags = importedPaintVisibility(node, facts.flags);
  } else if (!isCreated || (facts.flags & kNodeHidden)) {
    node.write(peach_core_scene::kHidden, (facts.flags & kNodeHidden) != 0);
  }
}
inline bool sameOwnPaintProps(const peach_core_scene::NodeRecord& node, int slot,
                             const uint8_t* bytes, size_t length, bool compareStyleEpoch = true,
                             bool ignoreScrollOffset = false, bool stripDefault = false,
                             int32_t cacheHint = 0) {
  const auto& facts = nodeFacts(slot);
  static const CanvasNodeProps kEmptyCanvas{};
  const bool checkCanvas = hasAnyCanvasProps();
  const auto& canvas = checkCanvas ? canvasProps(slot) : kEmptyCanvas;
  const bool hasProps = checkCanvas && hasCanvasProps(canvas);
  if (facts.kind == 0 && facts.noteScale == CanvasNoteScale::none &&
      !facts.canvasOutline && !hasProps)
    return false;
  constexpr size_t kPrefixBytes = 4 * sizeof(uint32_t) + 12 * sizeof(double);
  if (length < kPrefixBytes + sizeof(uint32_t)) return false;

  uint32_t header[4];
  std::memcpy(header, bytes, sizeof header);
  if (header[0] != 1 || header[1] != facts.kind) return false;
  const uint32_t wireSize = header[3];
  if (wireSize < kPrefixBytes + sizeof(uint32_t) || length < wireSize || length - wireSize >= 8)
    return false;

  const uint32_t expectedFlags = computeWireFlags(node, slot, facts);
  const uint32_t held = kNodePromoted | (expectedFlags & kRetainedPaintFlags);
  const uint32_t wireFlags = importedPaintVisibility(node, header[2]);
  if ((expectedFlags & ~held) != (wireFlags & ~held)) return false;

  const uint8_t* const d = bytes + sizeof header;
  if (!sameWireDouble(d + 0 * sizeof(double), facts.refreshPull) ||
      !sameWireDouble(d + 1 * sizeof(double), facts.stretchX) ||
      !sameWireDouble(d + 2 * sizeof(double), facts.stretchY) ||
      !sameWireDouble(d + 3 * sizeof(double), facts.contentWidth) ||
      !sameWireDouble(d + 4 * sizeof(double), facts.contentHeight) ||
      !sameWireDouble(d + 5 * sizeof(double), double(facts.uikitScroll)) ||
      (compareStyleEpoch && !sameWireDouble(d + 7 * sizeof(double), facts.styleEpoch)) ||
      !sameWireDouble(d + 8 * sizeof(double), facts.contentEpoch) ||
      !sameWireDouble(d + 11 * sizeof(double), facts.zoomScale))
    return false;
  if (!ignoreScrollOffset && !(node.read(peach_core_scene::kScrollSlotBase) > 0)) {
    if (!sameWireDouble(d + 9 * sizeof(double), facts.scrollX) ||
        !sameWireDouble(d + 10 * sizeof(double), facts.scrollY))
      return false;
  }

  const uint32_t canvasMask =
      (static_cast<uint32_t>(facts.noteScale) & kCanvasNoteScaleMask) |
      (facts.canvasOutline ? kCanvasOutlineBit : 0u) |
      (hasProps ? kCanvasPropsBit : 0u);
  const auto& props = nodeProps(slot);
  const uint8_t* const wireTail = bytes + kPrefixBytes;
  const size_t wireTailLen = wireSize - kPrefixBytes;
  const uint32_t stripKind = stripDefault ? normalizeStripKind(facts.kind) : 0u;
  const bool emptyProps = props.kind == kUndefined || props.kind == kPaintFunction ||
      (props.kind == kPaintLive && props.elements.empty());
  if (canvasMask == 0) {
    if (emptyProps) {
      if (wireTailLen == sizeof(uint32_t)) {
        uint32_t propKind;
        std::memcpy(&propKind, wireTail, sizeof propKind);
        return propKind == static_cast<uint32_t>(kUndefined);
      }
      if (stripKind && isRedundantDefaultTypeTail(wireTail, wireTailLen, stripKind)) return true;
      return false;
    }
    if (!stripKind && props.kind == kObject && props.members.empty()) {
      if (wireTailLen != 2 * sizeof(uint32_t)) return false;
      uint32_t emptyObject[2];
      std::memcpy(emptyObject, wireTail, sizeof emptyObject);
      return emptyObject[0] == static_cast<uint32_t>(kObject) && emptyObject[1] == 0;
    }
  }
  if (stripKind) {
    static const DecodedTailEntry kEmptyDecodedTail{};
    std::optional<DecodedTailEntry> localEntry;
    const DecodedTailEntry* decoded = nullptr;
    if (cacheHint > 0) {
      auto& cache = decodedTailCache();
      const size_t idx = static_cast<size_t>(cacheHint) & DecodedTailCache::kIndexMask;
      const uint32_t ver = static_cast<uint32_t>(cacheHint) >> DecodedTailCache::kVersionShift;
      auto& hinted = cache.entries[idx];
      if (ver != 0 && hinted.version == ver && hinted.stripDefaultKind == stripKind)
        decoded = &hinted;
    }
    if (!decoded) {
      if (wireTailLen == sizeof(uint32_t)) {
        uint32_t kindWord;
        std::memcpy(&kindWord, wireTail, sizeof kindWord);
        if (kindWord == kUndefined) decoded = &kEmptyDecodedTail;
      } else if (isRedundantDefaultTypeTail(wireTail, wireTailLen, stripKind)) {
        decoded = &kEmptyDecodedTail;
      }
    }
    if (!decoded && wireTailLen <= 2048) {
      auto& cache = decodedTailCache();
      const uint64_t h = tailHash(wireTail, wireTailLen) ^
          (uint64_t(stripKind) * 0x9e3779b97f4a7c15ull);
      const size_t base = (h & (DecodedTailCache::kSets - 1)) * DecodedTailCache::kWays;
      for (size_t w = 0; w < DecodedTailCache::kWays; ++w) {
        auto& entry = cache.entries[base + w];
        if (entry.populated && entry.hash == h && entry.stripDefaultKind == stripKind &&
            entry.tail.size() == wireTailLen &&
            sameBytes64(entry.tail.data(), wireTail, wireTailLen)) {
          decoded = &entry;
          break;
        }
      }
    }
    if (!decoded) {
      if (!decodeTailInto(wireTail, wireTailLen, stripKind, localEntry.emplace())) return false;
      decoded = &*localEntry;
    }
    if (decoded->canvasMask != canvasMask) return false;
    if (canvasMask & kCanvasPropsBit) {
      thread_local Bytes cA, cB;
      cA.clear(); cB.clear();
      appendCanvasTail(cA, canvas, canvasMask);
      appendCanvasTail(cB, decoded->canvas, canvasMask);
      if (cA != cB) return false;
    }
    if (!decoded->props) return emptyProps;
    if (emptyProps) return false;
    if (decoded->props.get() == &props ||
        (decoded->props->internId != 0 && decoded->props->internId == props.internId))
      return true;
    thread_local Bytes tA, tB;
    tA.clear(); tB.clear();
    encode(tA, props);
    encode(tB, *decoded->props);
    return tA == tB;
  }

  thread_local Bytes tail;
  tail.clear();
  encode(tail, props);
  appendCanvasTail(tail, canvas, canvasMask);
  return wireTailLen == tail.size() && std::memcmp(tail.data(), wireTail, tail.size()) == 0;
}
}
#endif
