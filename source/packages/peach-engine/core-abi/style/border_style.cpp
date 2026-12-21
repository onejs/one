#include "border_style.h"
#include "paint_style.h"
#include "peach_core_closure_fields.h"
#include "../../native/scene_table.h"
#include "../../native/core/style/border_values.h"
#include "../../native/core/style/slot_records.h"
#include "../../native/layout/layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace peach_core_impl;
using namespace peach_scene;

namespace {
using namespace peach_style_store::border;

struct BorderAuthored {
  double width[SideCount];
  double radius[CornerCount];
  float color[SideCount][4];
  uint32_t style;
  bool rightToLeft;
  bool image;
};

BorderAuthored blank() {
  BorderAuthored authored{};
  for (double& width : authored.width) width = absent;
  for (double& radius : authored.radius) radius = absent;
  for (int side = Top; side < SideCount; ++side)
    for (float& channel : authored.color[side]) channel = std::numeric_limits<float>::quiet_NaN();
  authored.color[All][3] = 1;
  authored.style = PEACH_ENUM_borderStyle_solid;
  return authored;
}

void resolve(peach_core* core, int slot, const BorderAuthored& a) {
  bool borders = false;
  double* d = core->table->doubles(slot);
  for (int side = 0; side < 4; side++) {
    const double width = resolveWidth(a.width, side + Top, a.rightToLeft);
    const double resolved = widthWithFallback(width, a.width[All]);
    borders = borders || resolved > 0;
    d[kBorderWidths + side] = resolved;
    d[kRadii + side] = resolveRadius(a.radius, side + TopLeft);
  }
  // a box without a border carries transparent side colors
  float* f = core->table->floats(slot);
  for (int side = 0; side < 4; side++) {
    const auto& color = resolveColor(a.color, side + Top, a.rightToLeft,
                                     [](const float* rgba) { return !std::isnan(rgba[0]); });
    for (int channel = 0; channel < 4; channel++)
      f[kBorderColors + side * 4 + channel] = borders ? color[channel] : 0;
  }
  const float* colors = f + kBorderColors;
  const bool uniform = std::equal(colors, colors + 4, colors + 4) &&
    std::equal(colors, colors + 4, colors + 8) && std::equal(colors, colors + 4, colors + 12);
  constexpr int32_t mask = kPaintBorder | kPaintBorderUniform |
    (kPaintBorderStyleMask << kPaintBorderStyleShift);
  int32_t& bits = core->table->integers(slot)[kPaintBits];
  bits = (bits & ~mask) | ((borders || a.image)
    ? kPaintBorder | (uniform ? kPaintBorderUniform : 0) | (strokeCode(a.style) << kPaintBorderStyleShift)
    : 0);
  paintStyleFill(core, slot);
}
}  // namespace

struct peach_core_impl::BorderStyles {
  peach_style_store::SlotPool<BorderAuthored> authored;
};

namespace {
BorderAuthored& authoredAt(BorderStyles* styles, peach_core*, int slot) {
  return styles->authored.write(slot, blank);
}
}  // namespace

BorderStyles* peach_core_impl::borderStylesCreate() { return new BorderStyles; }
void peach_core_impl::borderStylesDestroy(BorderStyles* styles) { delete styles; }

bool peach_core_impl::borderStyleOwns(const peach_closure_style_entry& entry) {
  const int corner = radiusIndex(entry.field);
  return widthIndex(entry.field) >= 0 || (corner >= 0 && corner < CornerCount) ||
    colorIndex(entry.field) >= 0 || entry.field == PEACH_FIELD_borderStyle;
}

bool peach_core_impl::borderStyleValid(const peach_closure_style_entry& entry) {
  if (entry.unit == peach_core_style::kUnitUnset) return true;
  if (colorIndex(entry.field) >= 0) return validColor(entry);
  if (const int corner = radiusIndex(entry.field);
      corner >= 0 && corner < CornerCount && entry.unit == PEACH_STYLE_POINT) return true;
  if (entry.unit != peach_core_style::kUnitNumber) return false;
  const double value = entry.value[0];
  if (entry.field == PEACH_FIELD_borderStyle)
    return value >= 0 && value < PEACH_ENUM_borderStyle_COUNT && value == std::floor(value);
  // a motion value can carry a radius past zero; it draws clamped there, as a css radius does
  return std::isfinite(value) && (value >= 0 || radiusIndex(entry.field) >= 0);
}

bool peach_core_impl::borderStyle(BorderStyles* styles, peach_core* core, int slot,
    const peach_closure_style_entry& entry) {
  BorderAuthored& a = authoredAt(styles, core, slot);
  const bool unset = entry.unit == peach_core_style::kUnitUnset;
  if (const int side = widthIndex(entry.field); side >= 0) {
    a.width[side] = unset ? absent : entry.value[0];
  } else if (const int corner = radiusIndex(entry.field); corner >= 0 && corner < CornerCount) {
    a.radius[corner] = unset || entry.unit == PEACH_STYLE_POINT ? absent : std::max(0.0, entry.value[0]);
    peach_layout::borderRadiusChanged(slot);
  } else if (const int side = colorIndex(entry.field); side >= 0) {
    const BorderAuthored defaults = blank();
    for (int channel = 0; channel < 4; channel++)
      a.color[side][channel] = unset ? defaults.color[side][channel] : static_cast<float>(entry.value[channel]);
  } else if (entry.field == PEACH_FIELD_borderStyle) {
    a.style = unset ? PEACH_ENUM_borderStyle_solid : static_cast<uint32_t>(entry.value[0]);
  } else {
    return false;
  }
  resolve(core, slot, a);
  return true;
}

void peach_core_impl::borderStyleDirection(BorderStyles* styles, peach_core* core, int slot,
    bool rightToLeft) {
  if (auto* existing = styles->authored.find(slot)) {
    if (existing->rightToLeft == rightToLeft) return;
    existing->rightToLeft = rightToLeft;
    resolve(core, slot, *existing);
    return;
  }
  if (!rightToLeft) return;
  BorderAuthored& a = authoredAt(styles, core, slot);
  a.rightToLeft = true;
  resolve(core, slot, a);
}

void peach_core_impl::borderStyleImage(BorderStyles* styles, peach_core* core, int slot, bool image) {
  if (auto* existing = styles->authored.find(slot)) {
    if (existing->image == image) return;
    existing->image = image;
    resolve(core, slot, *existing);
    return;
  }
  if (!image) return;
  BorderAuthored& a = authoredAt(styles, core, slot);
  a.image = true;
  resolve(core, slot, a);
}

void peach_core_impl::borderStyleRetire(BorderStyles* styles, int slot) {
  styles->authored.erase(slot);
}
