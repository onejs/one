#include "style_entries.h"
#include "style_store.h"
#include "style_policy.h"
#include "backdrop_style.h"
#include "border_style.h"
#include "color_parse.h"
#include "effect_style.h"
#include "gradient_style.h"
#include "layout_style.h"
#include "transform_style.h"
#include "text_style.h"
#include "shadow_style.h"
#include "visual_style.h"
#include "../../paint/paint_values.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace peach_style_store {

bool isStyleScalar(const peach_style_entry& entry) {
  return entry.unit == PEACH_STYLE_NUMBER || entry.unit == PEACH_STYLE_TEXT ||
      entry.unit == PEACH_STYLE_UNSET;
}

double styleScalar(const peach_style_entry& entry, int mode) {
  if (entry.unit == PEACH_STYLE_NUMBER) return entry.value[0];
  if (entry.unit == PEACH_STYLE_TEXT)
    return peach_style_policy::scalar(peach_style_policy::Value(std::string(styleText(entry))), mode);
  return peach_style_policy::nan;
}

int styleOrdinal(std::string_view value, std::span<const std::string_view> members) {
  const auto found = std::find(members.begin(), members.end(), value);
  return found == members.end() ? -1 : static_cast<int>(found - members.begin());
}

int styleOrdinal(const peach_style_entry& entry, std::span<const std::string_view> members) {
  if (entry.unit == PEACH_STYLE_TEXT) return styleOrdinal(styleText(entry), members);
  if (entry.unit != PEACH_STYLE_NUMBER) return -1;
  const double v = entry.value[0];
  if (!std::isfinite(v) || v < 0 || v >= static_cast<double>(members.size())) return -1;
  return static_cast<int>(v);
}

bool isStyleColorSource(const peach_style_entry& entry) {
  return entry.unit == PEACH_STYLE_TEXT || entry.unit == PEACH_STYLE_UNSET ||
      (entry.unit == PEACH_STYLE_ARGB && entry.value[0] >= 0 &&
       entry.value[0] <= UINT32_MAX && std::floor(entry.value[0]) == entry.value[0]);
}

bool isStyleColor(const peach_style_entry& entry, bool supportsContrast) {
  if (entry.unit != PEACH_STYLE_LIST)
    return entry.unit == PEACH_STYLE_NUMBER || entry.unit == PEACH_STYLE_DARK ||
        isStyleColorSource(entry);
  if (entry.value[0] != 2 && !(supportsContrast && entry.value[0] == 4)) return false;
  const auto* source = &entry + 1;
  for (int i = 0; i < entry.value[0]; ++i) {
    if (!isStyleColorSource(*source)) return false;
    source += styleSpan<false>(source, 1);
  }
  return true;
}

void readStyleColorSource(const peach_style_entry& entry, float rgba[4]) {
  if (entry.unit == PEACH_STYLE_TEXT && parseStyleColor(styleText(entry), rgba)) return;
  if (entry.unit == PEACH_STYLE_ARGB && std::isfinite(entry.value[0]) &&
      entry.value[0] >= 0 && entry.value[0] <= UINT32_MAX) {
    const auto argb = uint32_t(entry.value[0]);
    rgba[0] = float(double((argb >> 16) & 255) / 255);
    rgba[1] = float(double((argb >> 8) & 255) / 255);
    rgba[2] = float(double(argb & 255) / 255);
    rgba[3] = float(double(argb >> 24) / 255);
    return;
  }
  std::fill_n(rgba, 4, 0.0f);
}

void readStyleColor(const peach_style_entry& entry, float light[4], float dark[4]) {
  if (entry.unit == PEACH_STYLE_LIST) {
    const auto* source = &entry + 1;
    readStyleColorSource(*source, light);
    readStyleColorSource(*(source + styleSpan<false>(source, 1)), dark);
    return;
  }
  if (entry.unit == PEACH_STYLE_NUMBER || entry.unit == PEACH_STYLE_DARK)
    std::copy_n(entry.value, 4, dark);
  else readStyleColorSource(entry, dark);
  if (entry.unit != PEACH_STYLE_DARK) std::copy_n(dark, 4, light);
}

void readStyleColorPalette(const peach_style_entry& entry, float (&colors)[4][4]) {
  if (entry.unit == PEACH_STYLE_LIST && entry.value[0] == 4) {
    const auto* source = &entry + 1;
    for (auto& color : colors) {
      readStyleColorSource(*source, color);
      source += styleSpan<false>(source, 1);
    }
    return;
  }
  readStyleColor(entry, colors[0], colors[1]);
  if (entry.unit != PEACH_STYLE_DARK) std::copy_n(colors[0], 4, colors[2]);
  std::copy_n(colors[1], 4, colors[3]);
}

namespace {
void appendPaintColorSource(std::vector<peach_style_entry>& entries, uint32_t id,
                            const peach_paint::PaintValue& value) {
  using namespace peach_paint;
  if (value.kind == kString) appendStyleText(entries, id, value.text);
  else if (value.kind == kNumber)
    entries.push_back({id, PEACH_STYLE_ARGB, {double(peach_style_policy::unsignedColor(value.number))}});
  else entries.push_back({id, PEACH_STYLE_UNSET, {}});
}
}

void appendPaintStyleColor(std::vector<peach_style_entry>& entries, uint32_t id,
                           const peach_paint::PaintValue& color) {
  if (color.kind != peach_paint::kObject) {
    appendPaintColorSource(entries, id, color);
    return;
  }
  entries.push_back({id, PEACH_STYLE_LIST, {2}});
  appendPaintColorSource(entries, 0, color.get("light"));
  appendPaintColorSource(entries, 0, color.get("dark"));
}

void appendDynamicPaintStyleColor(std::vector<peach_style_entry>& entries, uint32_t id,
                                  const peach_paint::PaintValue& variants) {
  entries.push_back({id, PEACH_STYLE_LIST, {4}});
  for (bool contrast : {false, true})
    for (bool dark : {false, true})
      appendPaintColorSource(entries, 0, peach_paint::dynamicColorVariant(variants, dark, contrast));
}

namespace {
struct ValidStyleCacheEntry {
  size_t hash = 0;
  bool guestLayer = false;
  std::vector<peach_style_entry> entries;
};
size_t validEntryHash(const peach_style_entry& entry, size_t position) {
  uint64_t words[5];
  static_assert(sizeof words == sizeof entry);
  std::memcpy(words, &entry, sizeof words);
  uint64_t h = (words[0] + 0x9e3779b97f4a7c15ull) * (words[1] ^ 0xa0761d6478bd642full);
  h ^= (words[2] + 0xe7037ed1a0b428dbull) * (words[3] ^ 0x8ebc6af09c88c6e3ull);
  h ^= (words[4] + 0x589965cc75374cc3ull) * ((position + 1) * 0x1d8e4e27c47d124full);
  h ^= h >> 32;
  h *= 0xd6e8feb86659fd93ull;
  return static_cast<size_t>(h ^ (h >> 32));
}
}  // namespace

// a field several families read (writingDirection, color) reaches each
bool styleRecordValid(const peach_style_entry* entries, size_t count, bool guestLayer) {
  if (count > 0 && !entries) return false;
  ValidStyleCacheEntry* cached = nullptr;
  size_t cacheHash = 0;
  // perf: key validCache by guestLayer too so UIKit/SwiftUI guest style records hit the
  // validation memo instead of re-validating every entry of repeated style payloads.
  if (count > 0 && count <= 64) {
    static std::array<ValidStyleCacheEntry, 1024> validCache{};
    cacheHash = validEntryHash(entries[0], 0) ^ validEntryHash(entries[count / 2], count / 2) ^
        validEntryHash(entries[count - 1], count) ^ (guestLayer ? 0x9e3779b97f4a7c15ull : 0ull);
    cached = &validCache[cacheHash & (validCache.size() - 1)];
    if (cached->hash == cacheHash && cached->guestLayer == guestLayer &&
        cached->entries.size() == count) {
      bool same = true;
      const auto* a = reinterpret_cast<const uint8_t*>(cached->entries.data());
      const auto* b = reinterpret_cast<const uint8_t*>(entries);
      const size_t total = count * sizeof(*entries);
      for (size_t i = 0; i < total; i += 8) {
        uint64_t wa, wb;
        std::memcpy(&wa, a + i, 8);
        std::memcpy(&wb, b + i, 8);
        if (wa != wb) { same = false; break; }
      }
      if (same) return true;
    }
  }
  for (size_t index = 0; index < count;) {
    const peach_style_entry& entry = entries[index];
    const size_t length = styleSpan(&entry, count - index);
    if (!length) return false;
    if (guestLayer && guestBooleanField(entry.field)) {
      if (entry.unit != PEACH_STYLE_UNSET && !guestBooleanValue(entry)) return false;
    } else if (guestLayer && (entry.field == field("opacity") || entry.field == field("zIndex") ||
                       entry.field == field("overflow") || entry.field == field("_accessibilitySortPriority"))) {
      if (entry.unit != PEACH_STYLE_UNSET &&
          (entry.unit != PEACH_STYLE_NUMBER || !std::isfinite(entry.value[0]))) return false;
    } else if (guestLayer && entry.field == field("accessibilityLiveRegion")) {
      if (entry.unit != PEACH_STYLE_UNSET) {
        if (entry.unit != PEACH_STYLE_TEXT) return false;
        const auto text = styleText(entry);
        if (text != "polite" && text != "assertive" && text != "none") return false;
      }
    } else if (backdropStyleOwns(entry.field)) {
      if (!backdropStyleValid(entry)) return false;
    } else if (transformStyleOwns(entry.field)) {
      if (!transformStyleValid(&entry, length)) return false;
    } else if (gradientStyleOwns(entry.field)) {
      if (!gradientStyleValid(&entry, length)) return false;
    } else if (shadowStyleOwns(entry.field)) {
      if (!shadowStyleValid(&entry, length)) return false;
    } else if (effectStyleOwns(entry.field)) {
      if (!effectStyleValid(&entry, length)) return false;
    } else if (layoutStyleOwns(entry.field)) {
      if (!layoutStyleValid(&entry, length)) return false;
    } else {
      const bool text = textStyleOwns(entry.field);
      if (text && !textStyleValid(&entry, length)) return false;
      const bool visual = visualStyleOwns(entry.field);
      const bool border = borderStyleOwns(entry.field);
      if (!(visual || border || text) || (visual && !visualStyleValid(entry)) ||
          (border && !borderStyleValid(&entry, length)))
        return false;
    }
    index += length;
  }
  if (cached) {
    cached->hash = cacheHash;
    cached->guestLayer = guestLayer;
    cached->entries.assign(entries, entries + count);
  }
  return true;
}

namespace {
// the per-slot side effect an entry carries beyond its interned style record
void (*slotEffectSetter(uint32_t id))(int, const peach_style_entry*, size_t) {
  if (backdropStyleOwns(id))
    return [](int slot, const peach_style_entry* at, size_t) { backdropStyleSet(slot, *at); };
  if (transformStyleOwns(id)) return transformStyleSet;
  if (gradientStyleOwns(id)) return gradientStyleSet;
  if (shadowStyleOwns(id)) return shadowStyleSet;
  if (effectStyleOwns(id)) return effectStyleSet;
  return nullptr;
}
}  // namespace

void StylePatch::applyEntries(int slot, const peach_style_entry* entries, size_t count, StylePatch* prepared) {
  if (count > 0 && !entries) return;
  const auto before = prepared ? authoredStyleId(slot) : 0;
  if (prepared && prepared->bind(slot, before)) {
    for (const auto& op : prepared->writes_) op.set(slot, entries + op.offset, op.count);
    return;
  }
  bool skipSlotEffects = false;
  auto* styles = slot < 0 ? nullptr : retainStyleEntries(slot, entries, count, &skipSlotEffects);
  const bool write = slot < 0 || styles;
  const bool collect = prepared && prepared->results_.empty();
  if (!write && skipSlotEffects && !collect) {
    if (prepared) prepared->remember(slot, before);
    return;
  }
  bool border = false;
  bool slotEffects = false;
  for (size_t index = 0; index < count;) {
    const peach_style_entry& entry = entries[index];
    const size_t length = styleSpan<false>(&entry, count - index);
    if (!length || length > count - index) break;
    if (Setter set = slotEffectSetter(entry.field)) {
      slotEffects = true;
      set(slot, &entry, length);
      if (collect) prepared->writes_.push_back({index, length, set});
    } else if (write && layoutStyleOwns(entry.field)) {
      layoutStyleSet(slot, styles, &entry, length);
    } else if (write) {
      if (textStyleOwns(entry.field)) textStyleSet(styles, &entry, length);
      if (visualStyleOwns(entry.field)) visualStyleSet(styles, entry);
      if (borderStyleOwns(entry.field)) {
        borderStyleSet(styles, entry);
        border = true;
      }
    }
    index += length;
  }
  if (border) borderStyleResolve(styles);
  if (styles && slotEffects) markAuthoredSlotEffects(slot);
  if (prepared) prepared->remember(slot, before);
}

void applyStyleEntries(int slot, const peach_style_entry* entries, size_t count) {
  StylePatch::applyEntries(slot, entries, count, nullptr);
}

bool isSlotEffectStyleField(uint32_t id) { return slotEffectSetter(id) != nullptr; }

void applyStyleSlotEffects(int slot, const peach_style_entry* entries, size_t count) {
  if (count > 0 && !entries) return;
  for (size_t index = 0; index < count;) {
    const size_t length = styleSpan<false>(&entries[index], count - index);
    if (!length || length > count - index) break;
    if (const auto set = slotEffectSetter(entries[index].field)) set(slot, &entries[index], length);
    index += length;
  }
}

void StylePatch::apply(int slot, const peach_style_entry* entries, size_t count) {
  applyEntries(slot, entries, count, this);
}

}  // namespace peach_style_store
