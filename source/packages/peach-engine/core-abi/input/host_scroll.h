#pragma once

#include "../../native/core/peach_core.h"
#include "../../native/core/peach_core_scroll.h"
#include <array>
#include <utility>

namespace peach_core_impl {
struct HostScrollProjection {
  std::array<double, 2> appliedShift;
  bool rawMoved;
};
peach_status reportHostScroll(peach_core* core, peach_surface surface, peach_node node,
                             peach_scroll_phase phase, double x, double y, double vx, double vy,
                             double time, peach_scroll_source source, peach_event* deferredMove,
                             const HostScrollProjection* projection = nullptr);
void publishHostScrollMove(peach_core* core, const peach_event& move);
struct CssSnapStyle;
void markCssTransformOverflow(peach_core* core, int slot, bool perspective = false);
void refreshCssTransformOverflow(peach_core* core);
bool cssStackingContext(peach_core* core, int slot);
void painterCssBlendContexts(peach_core* core);
void refreshCssPositionProjection(peach_core* core, bool containerMoved = true);
// a box's projection reads only its own and its ancestors' facts, so a change at `slot`
// re-projects the positioned boxes in its subtree
void cssProjectionSubtreeChanged(peach_core* core, int slot);
// where a box's scrollable overflow ends, from its border box origin and
// before its end border, scroll container or not
std::pair<double, double> scrollableOverflowEnd(peach_core* core, int slot);
double cssScrollPadding(const CssSnapStyle&, int edge, double span);
std::array<double, 4> cssScrollPadding(peach_core*, int slot, double width, double height);
void cssScrollTarget(peach_core* core, peach_node node, uint8_t axes, double& x, double& y, double fromX, double fromY);
}
