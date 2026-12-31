#include "host_scroll.h"
#include "../core/core.h"
#include "../core/dom_host.h"
#include "../../native/core/css/css_host.h"
#include "../../native/core/dom/geometry.h"

using namespace peach_core_impl;

namespace {

class ClosureGeometryHost final : public ClosureDomHost<GeometryHost> {
 public:
  explicit ClosureGeometryHost(peach_core* core) : ClosureDomHost(core, core->active->intersections) {}

  std::pair<double, double> scrollableOverflowEnd(int slot) override {
    return peach_core_impl::scrollableOverflowEnd(core_, slot);
  }
  std::pair<double, double> scrollRange(int slot, bool horizontal) override {
    if (!core_->active->input) return GeometryHost::scrollRange(slot, horizontal);
    const auto range = core_->active->input->scroll_range(slot, horizontal);
    return {range.min, range.max};
  }
  const CssSnapStyle* snapStyle(int slot) const override {
    const auto style = core_->css.snapStyles.find(slot);
    return style == core_->css.snapStyles.end() ? nullptr : &style->second;
  }
  void intersectionChanged(uint32_t id, peach_node target, const peach_intersection& geometry) override {
    peach_event value{PEACH_EVENT_INTERSECTION, core_->active->surface, target, core_->active->time};
    value.data.intersection = {id, geometry};
    event(core_, value);
  }
};

// a live slot of the node's surface outside a transaction, laid out, or -1
int settledSlot(peach_core* core, peach_node handle) {
  if (core->active->transaction) return -1;
  const int slot = slotOf(core, handle);
  if (slot < 0 || !live(core, slot)) return -1;
  settleLayout(core);
  return slot;
}

}  // namespace

peach_rect peach_core_impl::projectNodeBox(peach_core* core, int slot, peach_rect box) {
  ClosureGeometryHost host(core);
  return projectNodeBox(host, slot, box);
}

bool peach_core_impl::intersectionsUpdate(peach_core* core) {
  if (!core->active->intersections || !core->active->intersectionsDirty || core->active->transaction)
    return false;
  core->active->intersectionsDirty = false;
  ClosureGeometryHost host(core);
  return intersectionsUpdate(host);
}

void peach_core_impl::intersectionsDestroy(peach_core* core) {
  intersectionsDestroy(core->active->intersections);
}

void peach_core_impl::resizeTargetObserve(peach_core* core, peach_node node, bool observe) {
  auto*& targets = core->active->resizeTargets;
  if (!targets && observe) targets = new ResizeTargets;
  if (targets) targets->observe(node, observe);
}

void peach_core_impl::resizeTargetsUpdate(peach_core* core) {
  auto* targets = core->active->resizeTargets;
  if (!targets || targets->boxes.empty()) return;
  ClosureDomHost<DomTree> host(core);
  for (const auto node : changedResizeTargets(host, *targets))
    event(core, peach_event{PEACH_EVENT_RESIZE, core->active->surface, node, core->active->time});
}

void peach_core_impl::resizeTargetsDestroy(peach_core* core) {
  delete core->active->resizeTargets;
  core->active->resizeTargets = nullptr;
}

void peach_core_impl::revealNode(peach_core* core, int slot) {
  settleLayout(core);
  ClosureGeometryHost host(core);
  nodeReveal(host, slot, [&](peach_node target, double x, double y) {
    const int at = slotOf(core, target);
    if (at < 0) return;
    const auto* d = core->table->doubles(at);
    if (x == d[peach_scene::kScrollX] && y == d[peach_scene::kScrollY]) return;
    programScroll(core, at, x, y, false);
  });
}

extern "C" size_t peach_node_scroll_into_view(peach_core* core, peach_node handle, peach_scroll_align block,
                                              peach_scroll_align inline_align, peach_scroll_target* out,
                                              size_t cap) {
  const SurfaceScope scope(core, handle);
  if (!core || block > PEACH_SCROLL_ALIGN_NEAREST || inline_align > PEACH_SCROLL_ALIGN_NEAREST) return 0;
  const int slot = settledSlot(core, handle);
  if (slot < 0) return 0;
  ClosureGeometryHost host(core);
  return nodeScrollIntoView(host, slot, block, inline_align, out, cap);
}

bool peach_core_impl::scrollsWith(peach_core* core, int box, int slot) {
  ClosureGeometryHost host(core);
  while (slot >= 0 && slot != box) slot = scrollIntoViewParent(host, slot);
  return slot >= 0;
}

extern "C" size_t peach_node_client_rects(peach_core* core, peach_node handle, peach_rect* out, size_t capacity) {
  const SurfaceScope scope(core, handle);
  if (!scope) return 0;
  const int slot = settledSlot(core, handle);
  if (slot < 0) return 0;
  ClosureGeometryHost host(core);
  return nodeClientRects(host, slot, out, capacity);
}

extern "C" peach_status peach_node_bounding_client_rect(peach_core* core, peach_node handle, peach_rect* out) {
  const SurfaceScope scope(core, handle);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || core->active->transaction) return PEACH_E_STATE;
  settleLayout(core);
  ClosureGeometryHost host(core);
  *out = nodeRendered(host, slot) ? nodeClientRect(host, slot) : peach_rect{};
  return PEACH_OK;
}

extern "C" peach_status peach_node_read_geometry(peach_core* core, peach_node handle, peach_element_geometry* out) {
  const SurfaceScope scope(core, handle);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || core->active->transaction) return PEACH_E_STATE;
  settleLayout(core);
  ClosureGeometryHost host(core);
  nodeReadGeometry(host, slot, out);
  return PEACH_OK;
}

extern "C" peach_status peach_node_resize_box(peach_core* core, peach_node handle, peach_resize_box* out) {
  const SurfaceScope scope(core, handle);
  if (!scope || !out) return PEACH_E_INVALID;
  const int slot = settledSlot(core, handle);
  if (slot < 0) return PEACH_E_STATE;
  ClosureDomHost<DomTree> host(core);
  *out = nodeResizeBox(host, slot);
  return PEACH_OK;
}

extern "C" peach_status peach_core_observe_intersection(peach_core* core, uint32_t id, peach_node target,
                                                        peach_node root, const double margins[4],
                                                        uint32_t percent_sides, const double* thresholds,
                                                        size_t threshold_count) {
  const SurfaceScope scope(core, target);
  if (!core || !margins || (threshold_count && !thresholds) || percent_sides > 15) return PEACH_E_INVALID;
  if (!scope || (root && surfaceSlot(core, root) < 0)) return PEACH_E_STALE_HANDLE;
  ClosureGeometryHost host(core);
  const auto status = observeIntersection(host, id, target, root, margins, percent_sides, thresholds, threshold_count);
  if (status == PEACH_OK) core->active->intersectionsDirty = true;
  return status;
}

extern "C" peach_status peach_core_unobserve_intersection(peach_core* core, uint32_t id) {
  if (!core) return PEACH_E_INVALID;
  unobserveIntersection(core->active->intersections, id);
  core->active->intersectionsDirty = true;
  return PEACH_OK;
}

extern "C" peach_status peach_core_read_intersection(peach_core* core, uint32_t id, peach_intersection* out) {
  if (!core) return PEACH_E_INVALID;
  return readIntersection(core->active->intersections, id, out);
}
