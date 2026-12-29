#include "visual_style.h"
#include "style_entries.h"
#include "style_store.h"
#include "style_policy.h"
#include "style_sample_fields.h"
#include "../scene_slots.h"
#include "../../layout/style_record.h"
#include "../../paint/boundary_policy.h"
#include "../../paint/paint_facts.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

extern "C" int peach_style_family_cache(int slot, unsigned family, int operation);

namespace peach_style_store {

namespace {

struct Color {
  bool present = false;
  float schemes[4][4]{{0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}};

  const float* forScheme(bool dark) const {
    return schemes[2 * int(peach_paint::policyContext.increaseContrast) + int(dark)];
  }
};

}  // namespace

struct VisualRecord {
  int boxSizing = 0;             // 0=border-box, 1=content-box
  int objectFit = -1;            // -1=unset, 0..4 objectFit code
  int objectFitResizeMode = -1;  // -1=unset, 0..5 resizeMode code
  bool pixelatedImages = false;
  bool cloneDecoration = false;
  uint8_t visibility = PEACH_ENUM_visibility_visible;
  int styleResizeMode = -1;      // -1=unset, 0..5 resizeMode code
  int display = peach_layout_style::kEnum_display_flex;
  int pointerEvents = -1;        // -1=unset, 0=auto, 1=none, 2=box-none, 3=box-only
  bool hasMixBlendMode = false;
  int mixBlendMode = 0;
  VisualIsolation isolation = kNoIsolation;
  int backfaceVisibility = 0;    // 0=visible, 1=hidden
  int userInterfaceStyle = 0;    // 0=unset, 1=light, 2=dark
  double outlineWidth = 0.0;
  double outlineOffset = 0.0;
  int outlineStrokeCode = 0;     // 0=solid, 1=dashed, 2=dotted
  Color outlineColor;
  Color color;
  Color tintColor;
};

namespace {

VisualRecord g_scratch;

const VisualRecord& recordForRead(int slot) {
  return slot < 0 ? g_scratch : readDerivedStyle(slot, &DerivedStyleRecords::visual);
}

std::span<const std::string_view> enumMembers(uint32_t f) {
  static constexpr std::string_view decoration[] = {kDecorationBreakNames[0], kDecorationBreakNames[1]};
  static constexpr std::string_view box[] = {"border-box", "content-box"};
  static constexpr std::string_view object[] = {"contain", "cover", "fill", "scale-down", "none"};
  static constexpr std::string_view imageRendering[] = {"auto", "pixelated", "crisp-edges"};
  static constexpr std::string_view resize[] = {"cover", "contain", "stretch", "center", "repeat", "none"};
  static constexpr std::string_view pointer[] = {"auto", "none", "box-none", "box-only"};
  static constexpr std::string_view display[] = {"flex", "none", "contents", "block", "flow-root", "inline", "inline-block",
    "grid", "inline-grid", "inline-flex", "table", "inline-table", "table-row-group",
    "table-header-group", "table-footer-group", "table-row", "table-column-group",
    "table-column", "table-cell", "table-caption", "list-item"};
  static constexpr auto blend = [] {
    constexpr std::string_view base[] = PEACH_ENUM_mixBlendMode_NAMES;
    std::array<std::string_view, kUIKitBlendCount> modes{};
    std::copy_n(base, std::size(base), modes.begin());
    std::copy_n(kUIKitBlendNames, std::size(kUIKitBlendNames), modes.begin() + std::size(base));
    return modes;
  }();
  static constexpr std::string_view visibility[] = PEACH_ENUM_visibility_NAMES;
  static constexpr std::string_view isolation[] = {"auto", "isolate"};
  static constexpr std::string_view backface[] = {"visible", "hidden"};
  static constexpr std::string_view scheme[] = {"light", "dark"};
  static constexpr std::string_view outline[] = {"solid", "dashed", "dotted", "double"};
  static_assert(std::size(box) == peach_layout_style::kEnum_boxSizing_COUNT);
  static_assert(std::size(display) == peach_layout_style::kEnum_display_COUNT);
  switch (f) {
    case kBoxDecorationBreak: return decoration;
    case field("boxSizing"): return box;
    case field("objectFit"): return object;
    case field("imageRendering"): return imageRendering;
    case field("resizeMode"): return resize;
    case field("pointerEvents"): return pointer;
    case field("display"): return display;
    case PEACH_FIELD_visibility: return visibility;
    case field("mixBlendMode"): return blend;
    case field("isolation"): return isolation;
    case field("backfaceVisibility"): return backface;
    case field("userInterfaceStyle"): return scheme;
    case field("outlineStyle"): return outline;
    default: return {};
  }
}

Color VisualRecord::* colorField(uint32_t f) {
  switch (f) {
    case field("outlineColor"): return &VisualRecord::outlineColor;
    case field("color"): return &VisualRecord::color;
    case field("tintColor"): return &VisualRecord::tintColor;
    default: return nullptr;
  }
}

}  // namespace

bool visualStyleOwns(uint32_t f) {
  return !enumMembers(f).empty() || colorField(f) || f == field("outlineWidth") ||
         f == field("outlineOffset");
}

int visualStyleOrdinal(uint32_t field, std::string_view value) {
  return styleOrdinal(value, enumMembers(field));
}

bool visualStyleValid(const peach_style_entry& entry) {
  if (entry.unit == PEACH_STYLE_UNSET) return true;
  if (colorField(entry.field)) return isStyleColor(entry, true);
  if (entry.unit == PEACH_STYLE_TEXT) return true;
  if (entry.unit != PEACH_STYLE_NUMBER) return false;
  const int count = enumMembers(entry.field).size();
  if (!count) return true;
  const double ordinal = entry.value[0];
  return ordinal >= 0 && ordinal < count && std::floor(ordinal) == ordinal;
}

bool stageVisualStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags) {
  using namespace peach_paint;
  using peach_style_policy::Value;
  if (!sampleFlags && (style.laneIdentity || (style.flags & kAnimatedStyle))) return false;
  std::array<peach_style_entry, std::size(visualSampleFields)> entries{};
  bool present = false;
  bool palettes = false;
  for (size_t index = 0; index < std::size(visualSampleFields); ++index) {
    auto& entry = entries[index];
    entry.field = visualSampleFields[index].id;
    entry.unit = PEACH_STYLE_UNSET;
    const auto* key = style.key(entry.field);
    if (!key) continue;
    const auto& value = key->value;
    const bool colorInput = colorField(entry.field) != nullptr;
    const bool dynamicColor = colorInput && plainPaintColorVariants(*key);
    if (!sampleFlags && ((key->flags & (kKeyAccessor | kKeyLive)) ||
                        ((key->flags & kKeyObject) && !dynamicColor))) return false;
    if (!sampleFlags) present |= value.defined();
    if (value.kind == kUndefined || value.kind == kNull) continue;
    if (colorInput) {
      palettes |= dynamicColor;
      if (sampleFlags || dynamicColor) continue;
      const auto color = value.kind == kNumber ? peach_style_policy::rgba(value.number) :
          value.kind == kString ? peach_style_policy::cssColor(value.text) : Value{};
      if (color.kind == PEACH_SERVICE_ARRAY) {
        entry.unit = PEACH_STYLE_NUMBER;
        for (unsigned channel = 0; channel < 4; ++channel) entry.value[channel] = color.items[channel].number;
      }
    } else if (entry.field == field("outlineWidth") || entry.field == field("outlineOffset")) {
      const auto length = peach_style_policy::scalar(value.kind == kNumber ? Value(value.number) :
          value.kind == kString ? Value(value.text) : Value{}, 1);
      if (std::isfinite(length)) {
        entry.unit = PEACH_STYLE_NUMBER;
        entry.value[0] = length;
      }
    } else if (value.kind == kString) {
      const int ordinal = visualStyleOrdinal(entry.field, value.text);
      if (ordinal >= 0) {
        entry.unit = PEACH_STYLE_NUMBER;
        entry.value[0] = ordinal;
      }
    }
  }
  if (sampleFlags) present = sampleFlags & 16;
  constexpr unsigned family = 1, needsClear = 1, authoredPresence = 1u << 8, sampled = 1u << 9;
  if (!present && !peach_style_family_cache(slot, family, needsClear)) return true;
  if (sampleFlags || palettes) {
    std::vector<peach_style_entry> record;
    record.reserve(entries.size() + 4);
    for (const auto& entry : entries) {
      const auto* key = style.key(entry.field);
      if (colorField(entry.field) && key && present) {
        if (const auto* variants = plainPaintColorVariants(*key)) {
          appendDynamicPaintStyleColor(record, entry.field, *variants);
          continue;
        }
        if (sampleFlags) {
          appendPaintStyleColor(record, entry.field, key->value);
          continue;
        }
      }
      record.push_back(entry);
    }
    return peach_core_scene::stageStyleFamily(slot, record.data(), record.size() * sizeof(peach_style_entry),
        family | (present ? authoredPresence | (sampleFlags & 1 ? sampled : 0) : 0)) == PEACH_OK;
  }
  return peach_core_scene::stageStyleFamily(slot, entries.data(), sizeof(entries),
      family | (present ? authoredPresence : 0)) == PEACH_OK;
}

void visualStyleSet(DerivedStyleRecords* styles, const peach_style_entry& entry) {
  VisualRecord& r = styles ? writeDerivedStyle(styles->visual) : g_scratch;
  const auto members = enumMembers(entry.field);
  const int ordinal = members.empty() ? -1 : styleOrdinal(entry, members);
  const bool unset = entry.unit == PEACH_STYLE_UNSET;
  switch (entry.field) {
    case kBoxDecorationBreak: r.cloneDecoration = ordinal == kDecorationClone; return;
    case field("boxSizing"): r.boxSizing = ordinal == 1 ? 1 : 0; return;
    case field("objectFit"):
      r.objectFit = ordinal;
      r.objectFitResizeMode = ordinal < 0 ? -1 : resizeModeForObjectFit(ordinal, 5);
      return;
    case field("imageRendering"): r.pixelatedImages = ordinal > 0; return;
    case field("resizeMode"): r.styleResizeMode = ordinal; return;
    case field("pointerEvents"): r.pointerEvents = ordinal; return;
    case PEACH_FIELD_visibility:
      r.visibility = ordinal < 0 ? PEACH_ENUM_visibility_visible : ordinal;
      return;
    case field("display"): r.display = ordinal < 0 ? 0 : ordinal; return;
    case field("mixBlendMode"):
      r.hasMixBlendMode = ordinal >= 0;
      r.mixBlendMode = ordinal < 0 ? 0 : ordinal;
      return;
    case field("isolation"):
      r.isolation = ordinal == 1 ? kIsolate : kNoIsolation;
      if (ordinal == 1 && entry.unit == PEACH_STYLE_NUMBER) {
        if (entry.value[1] == 1) r.isolation = kIsolateLinear;
        if (entry.value[1] == 2) r.isolation = kIsolateExtendedLinear;
      }
      return;
    case field("backfaceVisibility"): r.backfaceVisibility = ordinal == 1 ? 1 : 0; return;
    case field("userInterfaceStyle"): r.userInterfaceStyle = ordinal + 1; return;
    case field("outlineWidth"): {
      const double width = styleScalar(entry, 1);
      r.outlineWidth = std::isfinite(width) && width > 0 ? width : 0.0;
      return;
    }
    case field("outlineOffset"): {
      const double offset = styleScalar(entry, 1);
      r.outlineOffset = std::isfinite(offset) ? offset : 0.0;
      return;
    }
    case field("outlineStyle"): r.outlineStrokeCode = ordinal < 0 ? 0 : ordinal; return;
    default: break;
  }
  const auto member = colorField(entry.field);
  if (!member) return;
  Color& color = r.*member;
  if (unset) {
    color = Color{};
    return;
  }
  color.present = true;
  readStyleColorPalette(entry, color.schemes);
}

double visualOutlineWidth(int slot) { return recordForRead(slot).outlineWidth; }
int visualBlendMode(int slot) { return recordForRead(slot).mixBlendMode; }
bool visualHasBlendMode(int slot) { return recordForRead(slot).hasMixBlendMode; }
VisualIsolation visualIsolation(int slot) { return recordForRead(slot).isolation; }

OutlineStroke visualOutline(int slot, bool dark) {
  const VisualRecord& r = recordForRead(slot);
  OutlineStroke stroke;
  stroke.width = r.outlineWidth;
  stroke.offset = r.outlineOffset;
  stroke.style = r.outlineStrokeCode;
  const Color& source = r.outlineColor.present ? r.outlineColor : r.color;
  std::copy_n(source.forScheme(dark), 4, stroke.color);
  return stroke;
}
bool visualColor(int slot, bool dark, float rgba[4]) {
  const Color& color = recordForRead(slot).color;
  if (color.present) std::copy_n(color.forScheme(dark), 4, rgba);
  return color.present;
}
const float* visualTintColor(int slot, bool dark) {
  const Color& color = recordForRead(slot).tintColor;
  return color.present ? color.forScheme(dark) : nullptr;
}
bool clonesDecoration(int slot) { return recordForRead(slot).cloneDecoration; }
int visualBoxSizing(int slot) { return recordForRead(slot).boxSizing; }
int visualObjectFit(int slot) { return recordForRead(slot).objectFit; }
int visualObjectFitMode(int slot) { return recordForRead(slot).objectFitResizeMode; }
bool visualPixelatedImages(int slot) { return recordForRead(slot).pixelatedImages; }
int visualResizeMode(int slot) { return recordForRead(slot).styleResizeMode; }

int visualPointerEvents(int slot) { return recordForRead(slot).pointerEvents; }
int visualDisplay(int slot) { return recordForRead(slot).display; }
#ifndef PEACH_NO_CSS_CASCADE
int visualVisibility(int slot) { return recordForRead(slot).visibility; }
#endif
int visualInterfaceStyle(int slot) { return recordForRead(slot).userInterfaceStyle; }

void visualDamageOutsets(int slot, DamageOutsets& outsets) {
  if (slot < -1) return;
  const auto& visual = recordForRead(slot);
  if (visual.outlineWidth <= 0) return;
  const double radius = std::max(0.0, visual.outlineOffset + visual.outlineWidth);
  if (std::isfinite(radius)) outsets.expand(radius, radius, radius, radius);
}

}  // namespace peach_style_store

extern "C" EMSCRIPTEN_KEEPALIVE int peach_visual_read(int slot) {
  using namespace peach_style_store;
  const auto& visual = recordForRead(slot);
  double* out = outputBuffer();
  out[0] = visual.objectFitResizeMode;
  out[1] = visual.styleResizeMode;
  out[2] = visual.pointerEvents;
  out[3] = visual.userInterfaceStyle;
  out[4] = visual.outlineWidth;
  return visual.pointerEvents;
}
