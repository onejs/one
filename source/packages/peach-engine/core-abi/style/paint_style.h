#pragma once

// the paint half of a node's style record that the scene lanes hold: opacity
// and z order, as src/engine/scene-table.ts writes them from the style
// schema. core.cpp registers it: style entries, adoption, child changes and
// retirement.
#include "../core/core.h"

namespace peach_core_impl {
struct PaintStyles;
PaintStyles* paintStylesCreate();
void paintStylesDestroy(PaintStyles* styles);
// whether the entry is a field this extension reads, and a value it takes
bool paintStyleOwns(const peach_closure_style_entry& entry);
bool paintStyleValid(const peach_closure_style_entry& entry);
bool paintStyle(peach_core* core, int slot, const peach_closure_style_entry& entry);
// a node's initial paint bits, after core adoption
void paintStyleAdopt(peach_core* core, int slot);
// a node's children changed: a childless box may fold its opacity into its fill
void paintStyleChildren(peach_core* core, int slot, size_t count);
// the node's fill or position changed
void paintStyleFill(peach_core* core, int slot);
void paintStylePosition(peach_core* core, int slot);
void paintStyleOrderChanged(peach_core* core, int parent);
void paintStyleDisplay(peach_core* core, int slot);
void paintStyleRetire(peach_core* core, int slot);
}  // namespace peach_core_impl
