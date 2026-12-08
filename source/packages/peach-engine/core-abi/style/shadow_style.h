#pragma once

// the shadow half of a node's style record: core animation's legacy shadow
// (shadowColor, shadowOffset, shadowOpacity, shadowRadius) with CALayer's
// defaults, and android's elevation. the painter reads the resolved shadow
// to write the walk's shadow record.
#include "../core/core.h"
#include "../../native/core/style/shadow_style.h"

namespace peach_core_impl {
struct ShadowStyles;
// the legacy shadow a node casts: its color with shadowOpacity applied, the
// offset in points and the blur radius
struct LegacyShadow {
  float color[4];
  double offsetX, offsetY, radius;
};

using peach_style_store::BoxShadowItem;

ShadowStyles* shadowStylesCreate();
void shadowStylesDestroy(ShadowStyles* styles);
// whether the entry is a field this extension reads, and a value it takes.
bool shadowStyleOwns(const peach_closure_style_entry& entry);
bool shadowStyleValid(const peach_closure_style_entry& entry);
bool shadowStyle(ShadowStyles* styles, peach_core* core, int slot, const peach_closure_style_entry& entry);
// whether the node casts a legacy shadow, which shadowOpacity above zero and
// a visible color make it do
bool shadowStyleLegacy(ShadowStyles* styles, peach_core* core, int slot, LegacyShadow& shadow);
// the node's elevation, 0 when it has none
double shadowStyleElevation(ShadowStyles* styles, peach_core* core, int slot);
bool boxShadowStyleValid(const peach_style_entry& entry, size_t count);
void boxShadowStyle(ShadowStyles* styles, peach_core* core, int slot, const peach_style_entry& entry);
const std::vector<BoxShadowItem>& shadowStyleBoxes(ShadowStyles* styles, peach_core* core, int slot);
void shadowStyleRetire(ShadowStyles* styles, int slot);
}  // namespace peach_core_impl
