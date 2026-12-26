#pragma once

#include "host.h"
#include "../../scene_table.h"
#include <algorithm>
#include <array>
#include <utility>
#include <vector>

struct peach_resize_box {
  peach_rect content;
  double border_width, border_height, pixel_width, pixel_height;
};

extern "C" peach_status peach_node_resize_box(peach_core*, peach_node, peach_resize_box*);

namespace peach_core_impl {

struct CssSnapStyle;

struct IntersectionObservation {
  uint32_t id;
  peach_node target, root;
  double margins[4];
  uint32_t percent;
  std::vector<double> thresholds;
  // the spec's previousThresholdIndex, -1 until the first check reports
  int index = -1;
  peach_intersection reported{};
};

struct Intersections {
  std::vector<IntersectionObservation> observations;
};

inline void writeIntersectionEvent(peach_event& event, uint32_t id,
                                   [[maybe_unused]] const peach_intersection& geometry) {
  event.data.intersection.id = id;
#if defined(__APPLE__)
  event.data.intersection.geometry = geometry;
#endif
}

struct ResizeTarget {
  peach_node node;
  std::array<double, 6> size;
};

struct ResizeTargets {
  std::vector<ResizeTarget> boxes;
  void observe(peach_node node, bool observed);
};

// a scene-table host adds the scrollable overflow, scroll snap styles and the
// intersection event queue to the tree facts
class GeometryHost : public DomTree {
 public:
  explicit GeometryHost(Intersections*& intersections) : intersections(intersections) {}

  Intersections*& intersections;

  // where the slot's scrollable overflow ends, from its padding box's origin
  virtual std::pair<double, double> scrollableOverflowEnd(int slot) = 0;
  // per-axis [min, max] scroll offset bounds (e.g. [-max, 0] for RTL CSS horizontal scrollers)
  virtual std::pair<double, double> scrollRange(int slot, bool horizontal) {
    const auto* d = doubles(slot);
    const auto* border = d + peach_scene::kBorderWidths;
    const auto [right, bottom] = scrollableOverflowEnd(slot);
    const double max = horizontal ? std::max(0.0, right - d[peach_scene::kWidth] + border[1])
                                  : std::max(0.0, bottom - d[peach_scene::kHeight] + border[2]);
    return {0.0, max};
  }
  virtual const CssSnapStyle* snapStyle(int slot) const = 0;
  virtual void intersectionChanged(uint32_t id, peach_node target, const peach_intersection& geometry) = 0;
};

// a box in the slot's border box space to the surface (or to an ancestor slot
// when stop >= 0), through every ancestor's transform and scroll offset
peach_rect projectNodeBox(const DomTree&, int slot, peach_rect box, int stop = -1,
                          bool ignorePresentation = false);
// getBoundingClientRect: the slot's box, or its inline fragments' bounds
peach_rect nodeClientRect(const DomTree&, int slot, bool ignorePresentation = false);
peach_rect nodeClientRectIn(const DomTree&, int slot, int stop);
bool nodeRendered(const DomTree&, int slot);

// each takes a live slot outside a transaction
size_t nodeClientRects(const DomTree&, int slot, peach_rect* out, size_t capacity);
size_t nodeScrollIntoView(GeometryHost&, int slot, peach_scroll_align block,
                          peach_scroll_align inline_align, peach_scroll_target* out, size_t cap);
void nodeReadGeometry(GeometryHost&, int slot, peach_element_geometry* out);
peach_resize_box nodeResizeBox(const DomTree&, int slot);
std::vector<peach_node> changedResizeTargets(const DomTree&, ResizeTargets&);

peach_status observeIntersection(GeometryHost&, uint32_t id, peach_node target, peach_node root,
                                 const double margins[4], uint32_t percent_sides,
                                 const double* thresholds, size_t threshold_count);
void unobserveIntersection(Intersections*, uint32_t id);
peach_status readIntersection(const Intersections*, uint32_t id, peach_intersection* out);
// checks every registration and queues an event for each that changed
bool intersectionsUpdate(GeometryHost&);
void intersectionsDestroy(Intersections*&);

// computes scroll targets around slot using chromium's CenterIfNeeded rules
// (respecting scroll-padding, scroll-margin, and keeping oversized elements stationary)
size_t nodeRevealTargets(GeometryHost&, int slot, peach_scroll_target* out, size_t cap);

template <class ScrollTo>
void nodeReveal(GeometryHost& host, int slot, ScrollTo scrollTo) {
  peach_scroll_target stack[16];
  const size_t total = nodeRevealTargets(host, slot, stack, std::size(stack));
  std::vector<peach_scroll_target> heap;
  const peach_scroll_target* targets = stack;
  if (total > std::size(stack)) {
    heap.resize(total);
    nodeRevealTargets(host, slot, heap.data(), heap.size());
    targets = heap.data();
  }
  for (size_t i = 0; i < total; ++i) scrollTo(targets[i].node, targets[i].x, targets[i].y);
}

}  // namespace peach_core_impl
