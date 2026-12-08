#pragma once

#include "../core/core.h"
#include "peach_core_closure_fields.h"

namespace peach_core_impl {

struct OutlineStyles;

struct OutlineRecord {
  float color[4] = {0, 0, 0, 1};
  double width = 0;
  double offset = 0;
  uint32_t style = PEACH_ENUM_outlineStyle_solid;
};

OutlineStyles* outlineStylesCreate();
void outlineStylesDestroy(OutlineStyles* styles);

bool outlineStyleOwns(const peach_closure_style_entry& entry);
bool outlineStyleValid(const peach_closure_style_entry& entry);
bool outlineStyle(OutlineStyles* styles, peach_core* core, int slot, const peach_closure_style_entry& entry);
const OutlineRecord& outlineStyleRecord(OutlineStyles* styles, peach_core* core, int slot);
void outlineStyleRetire(OutlineStyles* styles, int slot);

}  // namespace peach_core_impl
