#include "authored_layout.h"
#include "../core/style/style_entries.h"
#include "../core/style/peach_core_closure_fields.h"
#include "layout.h"
#include "block_layout.h"

#include <cmath>
#include <cstring>
#include <string_view>
#include <utility>

namespace peach_core_style {
namespace {
#define PEACH_LAYOUT_KEY(name, kind) static_assert(static_cast<int>(k_##name) == static_cast<int>(peach_layout_style::k_##name));
#include "style_keys.inc"
#undef PEACH_LAYOUT_KEY
static_assert(kLayoutKeyCount == static_cast<int>(peach_layout_style::kKeyCount));

enum class Kind : uint8_t { number, ordinal, dimension, bound, length, margin };

Kind kindOf(LayoutKey key) {
  static constexpr Kind kinds[] = {
#define PEACH_LAYOUT_KEY(name, kind) Kind::kind,
#include "style_keys.inc"
#undef PEACH_LAYOUT_KEY
  };
  return kinds[key];
}

uint32_t members(LayoutKey key) {
  using namespace peach_layout_style;
  switch (key) {
    case k_direction: return kEnum_direction_COUNT;
    case k_flexDirection: return kEnum_flexDirection_COUNT;
    case k_alignItems: return kEnum_alignItems_COUNT;
    case k_alignContent: return kEnum_alignContent_COUNT;
    case k_justifyContent: return kEnum_justifyContent_COUNT;
    case k_alignSelf: return kEnum_alignSelf_COUNT;
    case k_flexWrap: return kEnum_flexWrap_COUNT;
    case k_position: return kEnum_position_COUNT;
    case k_overflow: case k_overflowX: case k_overflowY: return kEnum_overflow_COUNT;
    case k_display: return kEnum_display_COUNT;
    case k_boxSizing: return kEnum_boxSizing_COUNT;
    case k_float: return kEnum_float_COUNT;
    case k_clear: return kEnum_clear_COUNT;
    default: return 0;
  }
}

}  // namespace

int cssOverflow(const Authored& style, bool horizontal) {
  if (style.unit[k_display] && (style.value[k_display] == PEACH_ENUM_display_none ||
      style.value[k_display] == PEACH_ENUM_display_contents ||
      style.value[k_display] == PEACH_ENUM_display_inline)) return PEACH_ENUM_overflow_visible;
  const auto key = horizontal ? k_overflowX : k_overflowY;
  if (style.unit[key]) return style.value[key];
  return style.unit[k_overflow] ? style.value[k_overflow] : PEACH_ENUM_overflow_visible;
}

BoxStyle boxStyle(uint32_t field) {
  switch (field) {
    case PEACH_FIELD_containerType: return BoxStyle::Containment;
    case PEACH_FIELD__cssReplacedSize: return BoxStyle::ReplacedSize;
    case PEACH_FIELD__cssReplacedRatio: return BoxStyle::ReplacedRatio;
    case PEACH_FIELD_tableLayout: return BoxStyle::TableLayout;
    case PEACH_FIELD_initialLetter: return BoxStyle::InitialLetter;
    case PEACH_FIELD_borderCollapse: return BoxStyle::TableBorder;
    case PEACH_FIELD_borderSpacing: return BoxStyle::TableSpacing;
    case PEACH_FIELD_captionSide: return BoxStyle::TableCaption;
    case PEACH_FIELD__tableSpan: return BoxStyle::TableSpan;
    case PEACH_FIELD__tableHiddenBorders: return BoxStyle::TableHiddenBorders;
    default: return BoxStyle::None;
  }
}

void applyBoxStyle(int slot, BoxStyle style, uint32_t unit, const double* values) {
  using namespace peach_layout;
  const bool unset = unit == kUnitUnset;
  const double first = unset ? 0 : values[0], second = unset ? 0 : values[1];
  switch (style) {
    case BoxStyle::Containment: setSizeContainment(slot, first); break;
    case BoxStyle::InitialLetter:
      setInitialLetter(slot, {first, !unset && values[2] != 0 && values[2] != 2 ? second : std::ceil(first)});
      break;
    case BoxStyle::ReplacedSize: setReplacedDefaults(slot, first, second, unset ? 0 : values[2]); break;
    case BoxStyle::ReplacedRatio: setReplacedFallbackRatio(slot, first); break;
    case BoxStyle::TableLayout: setTableStyle(slot, TableProperty::Layout, first); break;
    case BoxStyle::TableBorder: setTableStyle(slot, TableProperty::Border, first); break;
    case BoxStyle::TableSpacing: setTableStyle(slot, TableProperty::Spacing, first, second); break;
    case BoxStyle::TableCaption: setTableStyle(slot, TableProperty::CaptionSide, first); break;
    case BoxStyle::TableSpan: setTableStyle(slot, TableProperty::Span, unset ? 1 : first, unset ? 1 : second); break;
    case BoxStyle::TableHiddenBorders: setTableStyle(slot, TableProperty::HiddenBorders, first); break;
    case BoxStyle::None: break;
  }
}

size_t LayoutPool::Hash::operator()(const Authored& style) const {
  const std::hash<std::string_view> hash;
  return hash({reinterpret_cast<const char*>(style.unit), sizeof style.unit}) ^
         hash({reinterpret_cast<const char*>(style.value), sizeof style.value});
}

bool LayoutPool::Equal::operator()(const Authored& left, const Authored& right) const {
  return std::memcmp(left.unit, right.unit, sizeof left.unit) == 0 &&
         std::memcmp(left.value, right.value, sizeof left.value) == 0;
}

const Authored* LayoutPool::replace(const Authored* previous, const Authored& style) {
  const Equal equal;
  if (equal(*previous, style)) return previous;
  if (equal(style, kDefaultLayout)) {
    release(previous);
    return &kDefaultLayout;
  }
  size_t* shared = nullptr;
  if (previous != &kDefaultLayout) {
    auto old = rows_.find(*previous);
    if (old->second == 1) {
      auto spare = rows_.extract(old);
      spare.key() = style;
      auto result = rows_.insert(std::move(spare));
      if (!result.inserted) ++result.position->second;
      return &result.position->first;
    }
    shared = &old->second;
  }
  auto next = rows_.try_emplace(style, 0).first;
  ++next->second;
  if (shared) --*shared;
  return &next->first;
}

LayoutPool::Hold LayoutPool::hold(const Authored* style) {
  if (style == &kDefaultLayout) return {};
  auto& uses = rows_.find(*style)->second;
  ++uses;
  return {style, &uses};
}

void LayoutPool::release(const Authored* style) {
  if (style == &kDefaultLayout) return;
  auto row = rows_.find(*style);
  if (--row->second == 0) rows_.erase(row);
}

void clear(Authored& style) { std::memset(&style, 0, sizeof style); }

LayoutKey layoutKey(uint32_t field) {
  switch (field) {
#define PEACH_LAYOUT_KEY(name, kind) \
  case peach_style_store::field(#name): \
    return k_##name;
#include "style_keys.inc"
#undef PEACH_LAYOUT_KEY
    default:
      return kLayoutKeyCount;
  }
}

bool set(Authored& style, LayoutKey key, uint32_t unit, double value) {
  if (key >= kLayoutKeyCount) return false;
  if (unit == kUnitUnset) {
    style.unit[key] = 0;
    style.value[key] = 0;
    return true;
  }
  const Kind kind = kindOf(key);
  bool valid;
  switch (unit) {
    case kUnitNumber:
      valid = kind == Kind::number ||
              (kind == Kind::ordinal && value >= 0 && value < members(key) &&
               value == std::floor(value));
      break;
    case kUnitPoint: case kUnitPercent:
      valid = kind != Kind::number && kind != Kind::ordinal;
      break;
    case peach_layout_style::kUnitIntrinsic:
      valid = (kind == Kind::dimension || kind == Kind::bound) && value >= 1 && value <= 3 &&
          value == std::floor(value);
      break;
    case peach_layout_style::kUnitCalculated:
      valid = kind != Kind::number && kind != Kind::ordinal;
      value = key;
      break;
    case kUnitAuto:
      valid = kind == Kind::dimension || kind == Kind::margin;
      value = 0;
      break;
    default:
      valid = false;
  }
  if (!valid || !std::isfinite(value)) return false;
  style.unit[key] = static_cast<uint8_t>(unit + 1);
  style.value[key] = static_cast<float>(value);
  return true;
}

void encode(const Authored& style, float* values, uint8_t* units, uint8_t* enums, uint32_t flags) {
  peach_layout_style::encode(style, values, units, enums, flags);
}
}  // namespace peach_core_style
