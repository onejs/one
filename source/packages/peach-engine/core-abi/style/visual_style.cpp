#include "visual_style.h"
#include "peach_core_closure_fields.h"
#include "../../native/scene_table.h"
#include "../../native/core/style/slot_records.h"
#include "../../native/core/style/visual_style.h"

#include <cmath>
#include <vector>

using namespace peach_core_impl;
using namespace peach_scene;

struct peach_core_impl::VisualStyles {
  peach_style_store::SlotRecords<VisualRecord> records;
};

namespace {

VisualRecord& recordAt(VisualStyles* styles, peach_core* core, int slot) {
  auto& records = styles->records;
  if (static_cast<size_t>(slot) >= records.size()) records.resize(static_cast<size_t>(capacity(core)));
  return records.write(static_cast<size_t>(slot));
}

}  // namespace

VisualStyles* peach_core_impl::visualStylesCreate() { return new VisualStyles; }
void peach_core_impl::visualStylesDestroy(VisualStyles* styles) { delete styles; }

bool peach_core_impl::visualStyleOwns(const peach_closure_style_entry& entry) {
  switch (entry.field) {
    case PEACH_FIELD_appearance:
    case PEACH_FIELD_boxSizing:
    case peach_style_store::kBoxDecorationBreak:
    case PEACH_FIELD_objectFit:
    case PEACH_FIELD_pointerEvents:
    case PEACH_FIELD_mixBlendMode:
    case PEACH_FIELD_isolation:
    case PEACH_FIELD_backfaceVisibility:
    case PEACH_FIELD_borderCurve:
    case PEACH_FIELD_userInterfaceStyle:
    case PEACH_FIELD_appRegion:
    case PEACH_FIELD_visibility:
      return true;
    default:
      return false;
  }
}

bool peach_core_impl::visualStyleValid(const peach_closure_style_entry& entry) {
  if (entry.unit == peach_core_style::kUnitUnset) return true;
  switch (entry.field) {
    case PEACH_FIELD_appearance:
      return entry.unit == 0 && (entry.value[0] == PEACH_ENUM_appearance_auto || entry.value[0] == PEACH_ENUM_appearance_none);
    case peach_style_store::kBoxDecorationBreak:
      return entry.unit == 0 && (entry.value[0] == 0 || entry.value[0] == peach_style_store::kDecorationClone);
    case PEACH_FIELD_boxSizing:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_boxSizing_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_objectFit:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_objectFit_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_pointerEvents:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_pointerEvents_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_mixBlendMode:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_mixBlendMode_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_isolation:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_isolation_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_backfaceVisibility:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_backfaceVisibility_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_borderCurve:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_borderCurve_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_userInterfaceStyle:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_userInterfaceStyle_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_visibility:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_visibility_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    case PEACH_FIELD_appRegion:
      return entry.unit == 0 && entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_appRegion_COUNT &&
             std::floor(entry.value[0]) == entry.value[0];
    default:
      return false;
  }
}

bool peach_core_impl::visualStyle(VisualStyles* styles, peach_core* core, int slot,
    const peach_closure_style_entry& entry) {
  VisualRecord& r = recordAt(styles, core, slot);
  const VisualRecord defaults;
  const bool unset = entry.unit == peach_core_style::kUnitUnset;

  switch (entry.field) {
    // the page reads this from the computed style, to choose whether a control mounts
    case PEACH_FIELD_appearance: break;
    case peach_style_store::kBoxDecorationBreak:
      if (!core->cold[slot].layoutDirty) core->active->layoutDirty.push_back(slot);
      core->cold[slot].layoutDirty = core->cold[slot].inlineDirty = true;
      break;
    case PEACH_FIELD_boxSizing:
      r.boxSizing = unset ? defaults.boxSizing : static_cast<uint32_t>(entry.value[0]);
      r.hasBoxSizing = !unset;
      break;
    case PEACH_FIELD_objectFit: {
      r.objectFit = unset ? defaults.objectFit : static_cast<uint32_t>(entry.value[0]);
      r.hasObjectFit = !unset;
      peach_closure_style_entry imgEntry = entry;
      imgEntry.field = PEACH_FIELD_resizeMode;
      if (unset) {
        imgEntry.unit = peach_core_style::kUnitUnset;
      } else {
        imgEntry.unit = 0;
        imgEntry.value[0] = peach_style_store::resizeModeForObjectFit(r.objectFit, PEACH_ENUM_resizeMode_center);
      }
      imageStyle(core, slot, imgEntry);
      break;
    }
    case PEACH_FIELD_pointerEvents:
      r.pointerEvents = unset ? defaults.pointerEvents : static_cast<uint32_t>(entry.value[0]);
      r.hasPointerEvents = !unset;
      break;
    case PEACH_FIELD_mixBlendMode:
      r.mixBlendMode = unset ? defaults.mixBlendMode : static_cast<uint32_t>(entry.value[0]);
      r.hasMixBlendMode = !unset;
      break;
    case PEACH_FIELD_isolation:
      r.isolation = unset ? defaults.isolation : static_cast<uint32_t>(entry.value[0]);
      r.hasIsolation = !unset;
      break;
    case PEACH_FIELD_backfaceVisibility:
      r.backfaceVisibility = unset ? defaults.backfaceVisibility : static_cast<uint32_t>(entry.value[0]);
      r.hasBackfaceVisibility = !unset;
      break;
    case PEACH_FIELD_borderCurve: {
      r.borderCurve = unset ? defaults.borderCurve : static_cast<uint32_t>(entry.value[0]);
      r.hasBorderCurve = !unset;
      int32_t& bits = core->table->integers(slot)[kPaintBits];
      if (r.borderCurve == PEACH_ENUM_borderCurve_continuous) {
        bits &= ~kPaintCaRounded;
      } else if (r.borderCurve == PEACH_ENUM_borderCurve_circular &&
                 core->active->device.personality != PEACH_PERSONALITY_ANDROID) {
        bits |= kPaintCaRounded;
      }
      break;
    }
    case PEACH_FIELD_userInterfaceStyle:
      r.userInterfaceStyle = unset ? PEACH_MOUNT_INTERFACE_UNSPECIFIED :
          entry.value[0] == PEACH_ENUM_userInterfaceStyle_dark ? PEACH_MOUNT_INTERFACE_DARK : PEACH_MOUNT_INTERFACE_LIGHT;
      break;
    case PEACH_FIELD_appRegion:
      r.appRegion = unset ? defaults.appRegion : static_cast<uint32_t>(entry.value[0]);
      break;
    case PEACH_FIELD_visibility: break;
    default:
      return false;
  }
  return true;
}

const VisualRecord& peach_core_impl::visualStyleRecord(VisualStyles* styles, peach_core*, int slot) {
  static const VisualRecord kDefault{};
  if (!styles || slot < 0) return kDefault;
  return styles->records.read(static_cast<size_t>(slot));
}

peach_mount_interface_style peach_core_impl::mountInterfaceStyle(peach_core* core, int slot, int parent) {
  const auto style = visualStyleRecord(core->visualStyles, core, slot).userInterfaceStyle;
  if (style) return static_cast<peach_mount_interface_style>(style);

  using Style = CssInterfaceStyle;
  const auto own = core->cold[slot].cssInterfaceStyle;
  if (own == Style::Inherit) return PEACH_MOUNT_INTERFACE_UNSPECIFIED;
  while (parent >= 0) {
    const auto& layout = core->cold[parent].layout();
    const auto display = peach_core_style::k_display;
    if (!layout.unit[display] || layout.value[display] != PEACH_ENUM_display_contents) break;
    parent = core->table->integers(parent)[kParent];
  }
  const auto inherited = parent >= 0 ? core->cold[parent].cssInterfaceStyle : Style::Inherit;
  if (own == inherited || (own >= Style::SystemLight &&
      (inherited == Style::Inherit || inherited >= Style::SystemLight)))
    return PEACH_MOUNT_INTERFACE_UNSPECIFIED;
  return own == Style::Dark || own == Style::SystemDark ? PEACH_MOUNT_INTERFACE_DARK
      : PEACH_MOUNT_INTERFACE_LIGHT;
}

void peach_core_impl::visualStyleRetire(VisualStyles* styles, int slot) {
  if (styles && slot >= 0) styles->records.reset(static_cast<size_t>(slot));
}
