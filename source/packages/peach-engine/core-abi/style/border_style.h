#pragma once

// the border half of a node's style record: side widths, corner radii, color
// and stroke style, resolved into the scene lanes and paint bits. the widths
// yoga reads also reach layout_style, which owns their layout.
#include "../core/core.h"

namespace peach_core_impl {
struct BorderStyles;
BorderStyles* borderStylesCreate();
void borderStylesDestroy(BorderStyles* styles);
// whether the entry is a field this extension reads, and a value it takes
bool borderStyleOwns(const peach_closure_style_entry& entry);
bool borderStyleValid(const peach_closure_style_entry& entry);
bool borderStyle(BorderStyles* styles, peach_core* core, int slot, const peach_closure_style_entry& entry);
// the node's writing direction, which sides its start and end widths take
void borderStyleDirection(BorderStyles* styles, peach_core* core, int slot, bool rightToLeft);
void borderStyleImage(BorderStyles* styles, peach_core* core, int slot, bool image);
void borderStyleRetire(BorderStyles* styles, int slot);
}  // namespace peach_core_impl
