#pragma once

#include "host.h"
#include "../../scene_table.h"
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

// scrolls each container around slot to show its border box, as chromium
// reveals a node that script or a key focused: scrollTo(container, x, y)
// moves one container, which the next ancestor's box then reads
template <class ScrollTo>
void nodeReveal(const DomTree& tree, int slot, ScrollTo scrollTo) {
  using namespace peach_scene;
  const auto* d = tree.doubles(slot);
  // the node's box in its parent's unscrolled border box space
  double box[4] = {d[kX], d[kY], d[kWidth], d[kHeight]};
  for (int at = tree.parent(slot); at >= 0; at = tree.parent(at)) {
    const auto* a = tree.doubles(at);
    if (tree.isScrollContainer(at)) {
      const auto* border = a + kBorderWidths;
      double target[2] = {a[kScrollX], a[kScrollY]};
      for (int axis = 0; axis < 2; ++axis) {
        const double before = border[axis ? 0 : 3], after = border[axis ? 2 : 1];
        const double view = a[kWidth + axis] - before - after;
        const double start = box[axis], end = start + box[2 + axis];
        const double low = target[axis] + before, high = low + view;
        // chromium's CenterIfNeeded: a visible node stays, a hidden one centers,
        // a partly visible one moves to the closest edge
        if (end <= low || start >= high) target[axis] = (start + end - view) / 2 - before;
        else if (start < low) target[axis] = start - before;
        else if (end > high) target[axis] = end - before - view;
      }
      scrollTo(at, target[0], target[1]);
    }
    box[0] = a[kX] + box[0] - a[kScrollX];
    box[1] = a[kY] + box[1] - a[kScrollY];
    if (at == tree.container()) break;
  }
}

}  // namespace peach_core_impl
