#ifndef PEACH_CORE_STYLE_STYLE_ENTRIES_H_
#define PEACH_CORE_STYLE_STYLE_ENTRIES_H_

// peach_txn_set_style's entries, routed to the style store family that reads
// each field. fields are their key's FNV-1a hash (src/engine/style-field-ids.ts)
// and enums their member's position in one-runtime/src/core/style/style_schema.json.

#include "../peach_core.h"
#include "style_fields.h"

#include <stddef.h>
#include <stdint.h>

#include <cmath>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace peach_paint { struct PaintValue; }

namespace peach_style_store {

// the entries an entry spans with its payload words and list items, or 0 when
// they overrun `count` or a head holds a nonfinite value. inline so the core
// abi walks records with the same rule without linking the stores
template <bool Validate = true>
inline size_t styleSpan(const peach_style_entry* entry, size_t count, int depth = 0) {
  if constexpr (Validate) {
    if (!count || depth > 2) return 0;
    for (double value : entry->value)
      if (!std::isfinite(value)) return 0;
  } else if (entry->unit != PEACH_STYLE_TEXT && entry->unit != PEACH_STYLE_NUMBERS &&
             entry->unit != PEACH_STYLE_LIST) {
    return 1;
  }
  const auto isCount = [](double value, size_t limit) {
    return value >= 0 && value <= static_cast<double>(limit) && std::floor(value) == value;
  };
  const double length = entry->value[0];
  const size_t bytesLeft = (count - 1) * sizeof(peach_style_entry);
  if (entry->unit == PEACH_STYLE_TEXT || entry->unit == PEACH_STYLE_NUMBERS) {
    const size_t width = entry->unit == PEACH_STYLE_TEXT ? 1 : sizeof(double);
    if constexpr (Validate) if (!isCount(length, bytesLeft / width)) return 0;
    return 1 + (static_cast<size_t>(length) * width + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry);
  }
  if (entry->unit != PEACH_STYLE_LIST) return 1;
  if constexpr (Validate) if (!isCount(length, count - 1)) return 0;
  size_t used = 1;
  for (size_t item = 0; item < static_cast<size_t>(length); ++item) {
    const size_t next = styleSpan<Validate>(entry + used, count - used, depth + 1);
    if constexpr (Validate) if (!next) return 0;
    used += next;
  }
  return used;
}
// a text entry's bytes and a numbers entry's float64s, in the words after it
inline std::string_view styleText(const peach_style_entry& entry) {
  return {reinterpret_cast<const char*>(&entry + 1), static_cast<size_t>(entry.value[0])};
}
inline const double* styleNumbers(const peach_style_entry& entry) {
  return reinterpret_cast<const double*>(&entry + 1);
}

inline void appendStyleText(std::vector<peach_style_entry>& entries, uint32_t id,
                            std::string_view text, double b = 0, double c = 0, double d = 0) {
  entries.push_back({id, PEACH_STYLE_TEXT, {double(text.size()), b, c, d}});
  const size_t start = entries.size();
  entries.resize(start + (text.size() + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
  if (!text.empty()) std::memcpy(entries.data() + start, text.data(), text.size());
}

inline void appendStyleNumbers(std::vector<peach_style_entry>& entries, uint32_t id,
                               std::span<const double> values, double option = 0) {
  entries.push_back({id, PEACH_STYLE_NUMBERS, {double(values.size()), option}});
  const size_t start = entries.size();
  entries.resize(start + (values.size_bytes() + sizeof(peach_style_entry) - 1) /
                             sizeof(peach_style_entry));
  if (!values.empty()) std::memcpy(entries.data() + start, values.data(), values.size_bytes());
}

bool isStyleScalar(const peach_style_entry& entry);
double styleScalar(const peach_style_entry& entry, int mode);
int styleOrdinal(const peach_style_entry& entry, std::span<const std::string_view> members);
int styleOrdinal(std::string_view value, std::span<const std::string_view> members);
bool isStyleColorSource(const peach_style_entry& entry);
bool isStyleColor(const peach_style_entry& entry, bool supportsContrast = false);
void readStyleColorSource(const peach_style_entry& entry, float rgba[4]);
void readStyleColor(const peach_style_entry& entry, float light[4], float dark[4]);
void readStyleColorPalette(const peach_style_entry& entry, float (&colors)[4][4]);
void appendPaintStyleColor(std::vector<peach_style_entry>& entries, uint32_t id,
                           const peach_paint::PaintValue& color);
void appendDynamicPaintStyleColor(std::vector<peach_style_entry>& entries, uint32_t id,
                                  const peach_paint::PaintValue& variants);

inline bool guestBooleanField(uint32_t id) {
  switch (id) {
    case field("_swiftUIText"): case field("_uikitLabel"): case field("_uikitLabelCenteredShrink"):
    case field("_allowFontScaling"): case field("_textViewBlock"): case field("_swiftUIExactLineHeight"):
    case field("_swiftUIRunFont"):
    case field("_preserveLiquidGlassForeground"):
    case field("_portalSourceHidden"): case field("_uikitAccessibilityAutomationChild"):
    case field("_accessibilityReadsChildren"): case field("_accessibilityReadsFirst"):
    case field("_swiftUIMenuPrimaryAction"):
    case field("_accessibilityLayered"): case field("_swiftUIAccessibilityButtonFrame"):
    case field("_swiftUIAccessibilityFormRowText"): case field("selectable"):
      return true;
    default: return false;
  }
}

inline bool guestBooleanValue(const peach_style_entry& entry) {
  return entry.unit == PEACH_STYLE_NUMBER && (entry.value[0] == 0 || entry.value[0] == 1);
}

// whether each field's family reads it and takes its units and values
bool styleRecordValid(const peach_style_entry* entries, size_t count, bool guestLayer = false);
// writes a valid record into the slot's records; slot -1 is the scratch record
void applyStyleEntries(int slot, const peach_style_entry* entries, size_t count);
// replays only per-slot side effects (shadow, transform, gradient, backdrop, effect, layout hooks)
bool isSlotEffectStyleField(uint32_t field);
void applyStyleSlotEffects(int slot, const peach_style_entry* entries, size_t count);
uint32_t authoredStyleId(int slot);
const std::vector<peach_style_entry>& authoredStyleEntriesById(uint32_t id);
uint64_t authoredStyleRevision(int slot);
std::vector<peach_style_entry> authoredStyleEntries(int slot);

}  // namespace peach_style_store

#endif
