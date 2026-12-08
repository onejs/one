#pragma once

#include "../core/core.h"
#include "../peach_core_mount.h"
#include "peach_core_closure_fields.h"

namespace peach_core_impl {

struct VisualStyles;

struct VisualRecord {
  uint32_t boxSizing = PEACH_ENUM_boxSizing_border_box;
  uint32_t objectFit = PEACH_ENUM_objectFit_cover;
  uint32_t pointerEvents = PEACH_ENUM_pointerEvents_auto;
  uint32_t mixBlendMode = PEACH_ENUM_mixBlendMode_normal;
  uint32_t isolation = PEACH_ENUM_isolation_auto;
  uint32_t backfaceVisibility = PEACH_ENUM_backfaceVisibility_visible;
  uint32_t borderCurve = PEACH_ENUM_borderCurve_circular;
  uint32_t userInterfaceStyle = 0;
  uint32_t appRegion = PEACH_ENUM_appRegion_none;
  bool hasBoxSizing = false;
  bool hasObjectFit = false;
  bool hasPointerEvents = false;
  bool hasMixBlendMode = false;
  bool hasIsolation = false;
  bool hasBackfaceVisibility = false;
  bool hasBorderCurve = false;
};

VisualStyles* visualStylesCreate();
void visualStylesDestroy(VisualStyles* styles);

bool visualStyleOwns(const peach_closure_style_entry& entry);
bool visualStyleValid(const peach_closure_style_entry& entry);
bool visualStyle(VisualStyles* styles, peach_core* core, int slot, const peach_closure_style_entry& entry);
const VisualRecord& visualStyleRecord(VisualStyles* styles, peach_core* core, int slot);
peach_mount_interface_style mountInterfaceStyle(peach_core* core, int slot, int parent);
void visualStyleRetire(VisualStyles* styles, int slot);

}  // namespace peach_core_impl
