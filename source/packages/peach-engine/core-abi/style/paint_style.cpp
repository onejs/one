#include "paint_style.h"
#include "peach_core_closure_fields.h"
#include "../input/host_scroll.h"
#include "../mount/stream.h"
#include "../../native/scene_table.h"
#include "../../native/layout/layout.h"
#include "../../native/paint/walk_order.h"
#include <algorithm>
#include <cmath>

using namespace peach_core_impl;
using namespace peach_scene;

extern "C" {
void peach_scene_presentation_changed(int);
void peach_scene_child_order_changed(int);
}

struct peach_core_impl::PaintStyles {
  std::vector<double> z;
};

namespace {
double& authoredZ(peach_core* core, int slot) {
  auto& z = core->paintStyles->z;
  if (slot >= static_cast<int>(z.size())) z.resize(capacity(core), NAN);
  return z[slot];
}
int32_t* ints(peach_core* core, int slot) { return core->table->integers(slot); }
double* lanes(peach_core* core, int slot) { return core->table->doubles(slot); }
int displayOf(peach_core* core, int slot) {
  const auto& layout = core->cold[slot].layout();
  return layout.unit[peach_core_style::k_display]
    ? static_cast<int>(layout.value[peach_core_style::k_display]) : PEACH_ENUM_display_flex;
}

void refreshChildZ(peach_core* core, int slot) {
  const auto& z = core->paintStyles->z;
  for (int child = ints(core, slot)[kFirstChild]; child >= 0; child = ints(core, child)[kNextSibling]) {
    if (child < static_cast<int>(z.size()) && !std::isnan(z[child]))
      paintStylePosition(core, child);
    if (displayOf(core, child) == PEACH_ENUM_display_contents)
      refreshChildZ(core, child);
  }
}

// a box folds its opacity into a lone fill, any other node draws a layer
void refreshOpacityMode(peach_core* core, int slot, bool childless) {
  auto& bits = ints(core, slot)[kPaintBits];
  const bool fold = core->table->slot(slot).kind == PEACH_NODE_BOX && childless &&
    (bits & (kPaintFill | kPaintGradient | kPaintShadow | kPaintBorder | kPaintOutline)) == kPaintFill &&
    core->table->floats(slot)[kFill + 3] > 0;
  bits = (bits & ~(kPaintFold | kPaintLayer)) | (fold ? kPaintFold : kPaintLayer);
}
}  // namespace

PaintStyles* peach_core_impl::paintStylesCreate() { return new PaintStyles; }
void peach_core_impl::paintStylesDestroy(PaintStyles* styles) {
  decltype(peach_paint::zeroStackingItems){}.swap(peach_paint::zeroStackingItems);
  delete styles;
}

bool peach_core_impl::paintStyleOwns(const peach_closure_style_entry& entry) {
  return entry.field == PEACH_FIELD_opacity || entry.field == PEACH_FIELD_zIndex;
}

bool peach_core_impl::paintStyleValid(const peach_closure_style_entry& entry) {
  return entry.unit == peach_core_style::kUnitUnset || entry.unit == peach_core_style::kUnitNumber;
}

bool peach_core_impl::paintStyle(peach_core* core, int slot, const peach_closure_style_entry& entry) {
  if (entry.field == PEACH_FIELD_opacity) {
    const double value = entry.unit == peach_core_style::kUnitUnset ? 1 : std::clamp(entry.value[0], 0.0, 1.0);
    auto* d = lanes(core, slot);
    if ((d[kOpacity] < 1) != (value < 1) && peach_layout::usesCssLayout(slot))
      paintStyleOrderChanged(core, ints(core, slot)[kParent]);
    if (d[kOpacity] != value) peach_scene_presentation_changed(slot);
    d[kOpacity] = value;
  } else if (entry.field == PEACH_FIELD_zIndex) {
    authoredZ(core, slot) = entry.unit == peach_core_style::kUnitUnset ? NAN : entry.value[0];
    paintStylePosition(core, slot);
  } else {
    return false;
  }
  return true;
}

void peach_core_impl::paintStyleAdopt(peach_core* core, int slot) {
  lanes(core, slot)[kShadowOpacity] = 1;
  ints(core, slot)[kPaintBits] |= kPaintLayer;
}

void peach_core_impl::paintStyleChildren(peach_core* core, int slot, size_t count) {
  refreshOpacityMode(core, slot, count == 0);
  if (count && !core->paintStyles->z.empty()) refreshChildZ(core, slot);
}

void peach_core_impl::paintStyleFill(peach_core* core, int slot) {
  refreshOpacityMode(core, slot, ints(core, slot)[kFirstChild] < 0);
}

void peach_core_impl::paintStyleOrderChanged(peach_core* core, int parent) {
  if (parent < 0) return;
  peach_scene_child_order_changed(parent);
  layersChanged(core, parent);
}

void peach_core_impl::paintStylePosition(peach_core* core, int slot) {
  const auto& layout = core->cold[slot].layout();
  const bool positioned = !layout.unit[peach_core_style::k_position] ||
    static_cast<uint32_t>(layout.value[peach_core_style::k_position]) != PEACH_ENUM_position_static;
  const int parent = ints(core, slot)[kParent];
  const auto& authored = core->paintStyles->z;
  const double declared = slot < static_cast<int>(authored.size()) ? authored[slot] : NAN;
  bool stackingItem = false;
  if (!std::isnan(declared) && !positioned && peach_layout::usesCssLayout(slot)) {
    for (int at = parent; at >= 0; at = ints(core, at)[kParent]) {
      const int display = displayOf(core, at);
      if (display == PEACH_ENUM_display_contents) continue;
      stackingItem = display == PEACH_ENUM_display_flex || display == PEACH_ENUM_display_inline_flex ||
          display == PEACH_ENUM_display_grid || display == PEACH_ENUM_display_inline_grid;
      break;
    }
  }
  const double z = (positioned || stackingItem) && !std::isnan(declared) ? declared : 0;
  const bool changed = peach_paint::setZeroStackingItem(slot, (stackingItem || (positioned && peach_layout::usesCssLayout(slot))) && declared == 0);
  auto* d = lanes(core, slot);
  if (!changed && d[kZIndex] == z) return;
  if ((d[kZIndex] < 0) != (z < 0) && peach_layout::usesCssLayout(slot))
    cssProjectionSubtreeChanged(core, slot);
  d[kZIndex] = z;
  const int host = peach_paint::cssPaintParent(slot);
  paintStyleOrderChanged(core, host >= 0 ? host : parent);
  cssPositionStyleChanged(core, slot);
}

void peach_core_impl::paintStyleDisplay(peach_core* core, int slot) {
  if (!core->paintStyles->z.empty()) refreshChildZ(core, slot);
}

void peach_core_impl::paintStyleRetire(peach_core* core, int slot) {
  auto& z = core->paintStyles->z;
  if (slot < static_cast<int>(z.size())) z[slot] = NAN;
  peach_paint::clearZeroStacking(slot);
}
