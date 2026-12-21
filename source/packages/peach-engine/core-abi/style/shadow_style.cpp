#include "shadow_style.h"
#include "peach_core_closure_fields.h"
#include "../../native/scene_table.h"
#include "../../native/core/style/slot_records.h"
#include "../../native/core/style/style_entries.h"

#include <cmath>
#include <vector>

using namespace peach_core_impl;
using namespace peach_scene;

namespace {
// CALayer's defaults
struct ShadowAuthored {
  float color[4] = {0, 0, 0, 1};
  double offsetX = 0, offsetY = -3;
  double opacity = 0;
  double radius = 3;
  double elevation = 0;
  std::vector<BoxShadowItem> boxes;
};
}  // namespace

struct peach_core_impl::ShadowStyles {
  peach_style_store::SlotRecords<ShadowAuthored> authored;
};

namespace {
ShadowAuthored& authoredAt(ShadowStyles* styles, peach_core* core, int slot) {
  auto& authored = styles->authored;
  if (static_cast<size_t>(slot) >= authored.size()) authored.resize(static_cast<size_t>(capacity(core)));
  return authored.write(static_cast<size_t>(slot));
}
}  // namespace

ShadowStyles* peach_core_impl::shadowStylesCreate() { return new ShadowStyles; }
void peach_core_impl::shadowStylesDestroy(ShadowStyles* styles) { delete styles; }

bool peach_core_impl::shadowStyleOwns(const peach_closure_style_entry& entry) {
  switch (entry.field) {
    case PEACH_FIELD_shadowColor:
    case PEACH_FIELD_shadowOffset:
    case PEACH_FIELD_shadowOpacity:
    case PEACH_FIELD_shadowRadius:
    case PEACH_FIELD_elevation:
    case PEACH_FIELD_boxShadow:
      return true;
    default:
      return false;
  }
}

bool peach_core_impl::shadowStyleValid(const peach_closure_style_entry& entry) {
  if (entry.unit == peach_core_style::kUnitUnset) return true;
  if (entry.field == PEACH_FIELD_shadowColor) return validColor(entry);
  if (entry.unit != peach_core_style::kUnitNumber) return false;
  const double value = entry.value[0];
  if (entry.field == PEACH_FIELD_shadowOffset)
    return std::isfinite(value) && std::isfinite(entry.value[1]);
  if (!std::isfinite(value)) return false;
  if (entry.field == PEACH_FIELD_shadowOpacity) return value >= 0 && value <= 1;
  return value >= 0;
}

bool peach_core_impl::shadowStyle(ShadowStyles* styles, peach_core* core, int slot,
    const peach_closure_style_entry& entry) {
  ShadowAuthored& a = authoredAt(styles, core, slot);
  const ShadowAuthored defaults;
  const bool unset = entry.unit == peach_core_style::kUnitUnset;
  switch (entry.field) {
    case PEACH_FIELD_shadowColor:
      for (int channel = 0; channel < 4; channel++)
        a.color[channel] = unset ? defaults.color[channel] : static_cast<float>(entry.value[channel]);
      break;
    case PEACH_FIELD_shadowOffset:
      a.offsetX = unset ? defaults.offsetX : entry.value[0];
      a.offsetY = unset ? defaults.offsetY : entry.value[1];
      break;
    case PEACH_FIELD_shadowOpacity:
      a.opacity = unset ? defaults.opacity : entry.value[0];
      break;
    case PEACH_FIELD_shadowRadius:
      a.radius = unset ? defaults.radius : entry.value[0];
      break;
    case PEACH_FIELD_elevation: {
      a.elevation = unset ? defaults.elevation : entry.value[0];
      int32_t& flags = core->table->integers(slot)[kFlags];
      flags = a.elevation > 0 ? flags | kElevationShadow : flags & ~kElevationShadow;
      break;
    }
    default:
      return false;
  }

  const bool shadowed = (a.color[3] * static_cast<float>(a.opacity) > 0) || (a.elevation > 0) || !a.boxes.empty();
  int32_t& bits = core->table->integers(slot)[kPaintBits];
  if (shadowed) {
    bits |= kPaintShadow;
  } else {
    bits &= ~kPaintShadow;
  }
  return true;
}

bool peach_core_impl::shadowStyleLegacy(ShadowStyles* styles, peach_core*, int slot,
    LegacyShadow& shadow) {
  const auto* a = styles && slot >= 0 ? styles->authored.find(static_cast<size_t>(slot)) : nullptr;
  if (!a) return false;
  const float alpha = a->color[3] * static_cast<float>(a->opacity);
  if (alpha <= 0) return false;
  shadow = {{a->color[0], a->color[1], a->color[2], alpha}, a->offsetX, a->offsetY, a->radius};
  return true;
}

double peach_core_impl::shadowStyleElevation(ShadowStyles* styles, peach_core*, int slot) {
  const auto* a = styles && slot >= 0 ? styles->authored.find(static_cast<size_t>(slot)) : nullptr;
  return a ? a->elevation : 0;
}

bool peach_core_impl::boxShadowStyleValid(const peach_style_entry& entry, size_t count) {
  if (entry.unit == PEACH_STYLE_UNSET) return count == 1;
  if (entry.unit != PEACH_STYLE_LIST || count != 1 + size_t(entry.value[0]) * 7) return false;
  const auto* item = &entry + 1;
  for (size_t index = 0; index < size_t(entry.value[0]); ++index, item += 7) {
    if (item->unit != PEACH_STYLE_LIST || item->value[0] != 6 || (item->value[1] != 0 && item->value[1] != 1)) return false;
    for (int length = 1; length <= 4; ++length)
      if (item[length].unit != PEACH_STYLE_NUMBER) return false;
    if (item[3].value[0] < 0 || item[5].unit != PEACH_STYLE_NUMBER || item[6].unit != PEACH_STYLE_DARK) return false;
    for (int color = 5; color <= 6; ++color)
      for (double channel : item[color].value) if (channel < 0 || channel > 1) return false;
  }
  return true;
}

void peach_core_impl::boxShadowStyle(ShadowStyles* styles, peach_core* core, int slot, const peach_style_entry& entry) {
  auto& boxes = authoredAt(styles, core, slot).boxes;
  boxes.clear();
  if (entry.unit != PEACH_STYLE_UNSET) {
    const auto* item = &entry + 1;
    for (size_t index = 0; index < size_t(entry.value[0]); ++index, item += 7)
      boxes.push_back(peach_style_store::numericBoxShadow(item));
  }
  peach_closure_style_entry refresh{PEACH_FIELD_shadowOpacity, peach_core_style::kUnitNumber, {authoredAt(styles, core, slot).opacity, 0, 0, 0}};
  shadowStyle(styles, core, slot, refresh);
}

const std::vector<BoxShadowItem>& peach_core_impl::shadowStyleBoxes(ShadowStyles* styles, peach_core*, int slot) {
  static const std::vector<BoxShadowItem> kEmpty;
  const auto* a = styles && slot >= 0 ? styles->authored.find(static_cast<size_t>(slot)) : nullptr;
  return a ? a->boxes : kEmpty;
}

void peach_core_impl::shadowStyleRetire(ShadowStyles* styles, int slot) {
  if (styles && slot >= 0) styles->authored.reset(static_cast<size_t>(slot));
}
