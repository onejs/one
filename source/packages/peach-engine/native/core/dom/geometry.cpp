#include "geometry.h"
#include "../css/css_host.h"
#include "../style/peach_core_closure_fields.h"
#include "../../layout/block_layout.h"
#include "../../layout/layout.h"
#include "../../paint/walk_order.h"
#include "../../scene_table.h"
#include <algorithm>
#include <cmath>

using namespace peach_core_impl;
using namespace peach_scene;

namespace {

// the ancestor a walk moves to, stopping at the surface container
int parentOf(const DomTree& tree, int slot) {
  return slot == tree.container() ? -1 : tree.parent(slot);
}

int cssValue(const DomTree& tree, int slot, int field, int fallback) {
  const auto& style = tree.authoredLayout(slot);
  return style.unit[field] ? int(style.value[field]) : fallback;
}

// the node's own box in its local space: its inline fragments' bounds when an
// inline formatting context split it
peach_rect localBox(int slot, const double* d) {
  const auto* fragments = peach_layout::inlineFragments(slot);
  if (!fragments || fragments->empty()) return {0, 0, d[kWidth], d[kHeight]};
  double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
  for (const auto& piece : *fragments) {
    if (std::isnan(piece.width)) continue;
    left = std::min(left, piece.x);
    top = std::min(top, piece.y);
    right = std::max(right, piece.x + piece.width);
    bottom = std::max(bottom, piece.y + piece.height);
  }
  return left <= right ? peach_rect{left, top, right - left, bottom - top}
                       : peach_rect{0, 0, d[kWidth], d[kHeight]};
}

// cssom view's offsetParent: the nearest ancestor that contains absolutely
// positioned descendants, else the client root, which plays body
int offsetParent(const DomTree& tree, int slot) {
  using namespace peach_core_style;
  if (cssValue(tree, slot, k_position, PEACH_ENUM_position_static) == PEACH_ENUM_position_fixed)
    return -1;
  const int body = tree.root();
  for (int at = parentOf(tree, slot); at >= 0; at = parentOf(tree, at)) {
    if (at == body) return at;
    if (cssValue(tree, at, k_position, PEACH_ENUM_position_static) != PEACH_ENUM_position_static ||
        peach_layout::formsFixedContainingBlock(at))
      return at;
  }
  return -1;
}

int scrollIntoViewParent(const DomTree& tree, int slot) {
  using namespace peach_core_style;
  switch (cssValue(tree, slot, k_position, PEACH_ENUM_position_static)) {
    case PEACH_ENUM_position_fixed: return peach_layout::fixedContainingBlock(slot);
    case PEACH_ENUM_position_absolute: return offsetParent(tree, slot);
    default: return parentOf(tree, slot);
  }
}

double scrollPadding(const CssSnapStyle& style, int edge, double span) {
  return std::max(0.0, style.padding[edge] + span * style.fraction[edge]);
}

// one axis of cssom view's scroll-into-view position: the offset that aligns
// the element's span [low, high) in the scrollport [portLow, portHigh)
double alignedOffset(peach_scroll_align align, double offset, double low, double high,
                     double portLow, double portHigh) {
  const double size = high - low, port = portHigh - portLow;
  if (align == PEACH_SCROLL_ALIGN_NEAREST) {
    if (low >= portLow && high <= portHigh) return offset;
    if (low < portLow && high > portHigh) return offset;
    align = (low < portLow) == (size <= port) ? PEACH_SCROLL_ALIGN_START : PEACH_SCROLL_ALIGN_END;
  }
  if (align == PEACH_SCROLL_ALIGN_START) return std::round(offset + low - portLow);
  if (align == PEACH_SCROLL_ALIGN_END) return std::round(offset + high - portHigh);
  return std::round(offset + (low + high - portLow - portHigh) / 2);
}

// the padding box on the surface, where a box clips its overflow
peach_rect paddingRect(const DomTree& tree, int slot) {
  const auto box = nodeClientRect(tree, slot);
  const auto* border = tree.doubles(slot) + kBorderWidths;
  return {box.x + border[3], box.y + border[0], std::max(0.0, box.width - border[1] - border[3]),
          std::max(0.0, box.height - border[0] - border[2])};
}

// edge-inclusive: rects that only touch still intersect, with no area
bool intersect(peach_rect& rect, const peach_rect& clip) {
  const double left = std::max(rect.x, clip.x), top = std::max(rect.y, clip.y);
  const double right = std::min(rect.x + rect.width, clip.x + clip.width);
  const double bottom = std::min(rect.y + rect.height, clip.y + clip.height);
  if (right < left || bottom < top) return false;
  rect = {left, top, right - left, bottom - top};
  return true;
}

bool liveRendered(const DomTree& tree, int slot) {
  return slot >= 0 && tree.live(slot) && nodeRendered(tree, slot);
}

// the intersection observer spec's "compute the intersection" for one registration
peach_intersection measure(GeometryHost& host, const IntersectionObservation& observation) {
  peach_intersection out{};
  int root = -1;
  if (observation.root) {
    root = host.resolve(observation.root);
    if (!liveRendered(host, root)) return out;
    out.root = host.integers(root)[kFlags] & kOverflowClip ? paddingRect(host, root)
                                                           : nodeClientRect(host, root);
  } else {
    out.root = {0, 0, host.device().width, host.device().height};
  }
  const double base[4] = {out.root.height, out.root.width, out.root.height, out.root.width};
  double margin[4];
  for (int side = 0; side < 4; ++side)
    margin[side] = observation.percent & (1u << side)
                       ? observation.margins[side] * base[side] / 100
                       : observation.margins[side];
  out.root = {out.root.x - margin[3], out.root.y - margin[0],
              out.root.width + margin[1] + margin[3], out.root.height + margin[0] + margin[2]};
  const int target = host.resolve(observation.target);
  if (!liveRendered(host, target)) return out;
  out.bounds = nodeClientRect(host, target);
  auto rect = out.bounds;
  bool reached = root < 0;
  for (int at = parentOf(host, target); at >= 0; at = parentOf(host, at)) {
    if (at == root) {
      reached = true;
      break;
    }
    if ((host.integers(at)[kFlags] & kOverflowClip) && !intersect(rect, paddingRect(host, at)))
      return out;
  }
  if (!reached || !intersect(rect, out.root)) return out;
  out.intersection = rect;
  out.intersecting = 1;
  const double area = out.bounds.width * out.bounds.height;
  const double rawRatio = area > 0 ? rect.width * rect.height / area : 1.0;
  out.ratio = std::isfinite(rawRatio) ? std::clamp(rawRatio, 0.0, 1.0) : 0.0;
  return out;
}

}  // namespace

bool peach_core_impl::nodeRendered(const DomTree& tree, int slot) {
  using namespace peach_core_style;
  for (int at = slot; at >= 0; at = parentOf(tree, at)) {
    const int display = cssValue(tree, at, k_display, -1);
    if (display == PEACH_ENUM_display_none ||
        (at == slot && display == PEACH_ENUM_display_contents))
      return false;
  }
  return true;
}

peach_rect peach_core_impl::projectNodeBox(const DomTree& tree, int slot, peach_rect box, int stop,
                                           bool ignorePresentation) {
  double corners[4][2] = {{box.x, box.y}, {box.x + box.width, box.y},
                          {box.x, box.y + box.height}, {box.x + box.width, box.y + box.height}};
  const int container = tree.container();
  bool transformed = false;
  double ox = 0.0, oy = 0.0;
  size_t steps = 0;
  for (int at = slot; at >= 0 && at != container && at != stop && steps < 4096; ++steps) {
    const auto* d = tree.doubles(at);
    const int flags = tree.integers(at)[kFlags];
    const bool presentation = ignorePresentation && (flags & kPresentationLayerTransform);
    if (!presentation && (flags & kTransform)) {
      if (!transformed) {
        for (auto& [cx, cy] : corners) {
          cx += ox;
          cy += oy;
        }
        ox = oy = 0.0;
        transformed = true;
      } else if (ox != 0.0 || oy != 0.0) {
        for (auto& [cx, cy] : corners) {
          cx += ox;
          cy += oy;
        }
        ox = oy = 0.0;
      }
      const double* m = d + kMatrix;
      for (auto& [cx, cy] : corners) {
        const double w = m[6] * cx + m[7] * cy + m[8];
        if (!(w > 0)) return {};
        const double px = (m[0] * cx + m[1] * cy + m[2]) / w;
        cy = (m[3] * cx + m[4] * cy + m[5]) / w;
        cx = px;
      }
    } else if (!presentation) {
      ox += d[kTranslateX];
      oy += d[kTranslateY];
    }
    // a native container's cell places this box, so the host's frame ends the walk
    if (double hostX, hostY; stop < 0 && tree.hostPlacement(at, hostX, hostY)) {
      ox += hostX;
      oy += hostY;
      break;
    }
    ox += d[flags & kPresentedBox ? kPresentedX : kX];
    oy += d[flags & kPresentedBox ? kPresentedY : kY];
    const int projected = peach_paint::cssPaintParent(at);
    // Screen-space projection walks the visual scene parent so adopted subtrees
    // (e.g. a sheet's content inside SheetCard) include their container's frame.
    const int parent = projected >= 0 ? projected
        : stop >= 0 ? tree.parent(at)
                    : tree.integers(at)[kParent];
    if (parent < 0) break;
    if (projected >= 0) {
      const auto place = peach_paint::projectedPlacement(at);
      ox += place.x;
      oy += place.y;
    }
    const auto* pd = tree.doubles(parent);
    ox -= pd[kScrollX];
    oy -= pd[kScrollY];
    at = parent;
  }
  if (!transformed) return {box.x + ox, box.y + oy, box.width, box.height};
  double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
  for (const auto& [cx, cy] : corners) {
    left = std::min(left, cx + ox);
    top = std::min(top, cy + oy);
    right = std::max(right, cx + ox);
    bottom = std::max(bottom, cy + oy);
  }
  return {left, top, right - left, bottom - top};
}

peach_rect peach_core_impl::nodeClientRect(const DomTree& tree, int slot, bool ignorePresentation) {
  return projectNodeBox(tree, slot, localBox(slot, tree.doubles(slot)), -1, ignorePresentation);
}

peach_rect peach_core_impl::nodeClientRectIn(const DomTree& tree, int slot, int stop) {
  return projectNodeBox(tree, slot, localBox(slot, tree.doubles(slot)), stop);
}

size_t peach_core_impl::nodeClientRects(const DomTree& tree, int slot, peach_rect* out,
                                        size_t capacity) {
  if (!nodeRendered(tree, slot)) return 0;
  size_t count = 0;
  if (const auto* fragments = peach_layout::inlineFragments(slot)) {
    for (const auto& piece : *fragments) {
      if (std::isnan(piece.width)) continue;
      if (out && count < capacity)
        out[count] = projectNodeBox(tree, slot, {piece.x, piece.y, piece.width, piece.height});
      ++count;
    }
  }
  if (count) return count;
  if (out && capacity) out[0] = nodeClientRect(tree, slot);
  return 1;
}

size_t peach_core_impl::nodeScrollIntoView(GeometryHost& host, int slot, peach_scroll_align block,
                                           peach_scroll_align inline_align,
                                           peach_scroll_target* out, size_t cap) {
  if (!nodeRendered(host, slot)) return 0;
  auto element = nodeClientRect(host, slot);
  if (const auto* style = host.snapStyle(slot)) {
    const auto& margin = style->margin;
    element.x -= margin[3];
    element.y -= margin[0];
    element.width += margin[3] + margin[1];
    element.height += margin[0] + margin[2];
  }
  size_t count = 0;
  size_t steps = 0;
  for (int at = scrollIntoViewParent(host, slot); at >= 0 && steps < 4096;
       at = scrollIntoViewParent(host, at), ++steps) {
    if (!host.isScrollContainer(at)) continue;
    const auto* d = host.doubles(at);
    const auto* border = d + kBorderWidths;
    const auto box = nodeClientRect(host, at);
    double portLeft = box.x + border[3], portTop = box.y + border[0];
    double portRight = box.x + box.width - border[1], portBottom = box.y + box.height - border[2];
    if (const auto* style = host.snapStyle(at)) {
      const double width = portRight - portLeft, height = portBottom - portTop;
      portLeft += scrollPadding(*style, 3, width);
      portTop += scrollPadding(*style, 0, height);
      portRight -= scrollPadding(*style, 1, width);
      portBottom -= scrollPadding(*style, 2, height);
    }
    if (portRight <= portLeft) portRight = portLeft + 1.0 / 64;
    if (portBottom <= portTop) portBottom = portTop + 1.0 / 64;
    const auto [right, bottom] = host.scrollableOverflowEnd(at);
    const double maxX = std::max(0.0, right - d[kWidth] + border[1]);
    const double maxY = std::max(0.0, bottom - d[kHeight] + border[2]);
    const double rawX = alignedOffset(inline_align, d[kScrollX], element.x,
                                      element.x + element.width, portLeft, portRight);
    const double rawY = alignedOffset(block, d[kScrollY], element.y,
                                      element.y + element.height, portTop, portBottom);
    const double x = std::isfinite(rawX) ? std::clamp(rawX, 0.0, maxX) : 0.0;
    const double y = std::isfinite(rawY) ? std::clamp(rawY, 0.0, maxY) : 0.0;
    if (out && count < cap) out[count] = {host.handle(at), x, y};
    ++count;
    element.x -= x - d[kScrollX];
    element.y -= y - d[kScrollY];
  }
  return count;
}

static peach_rect contentBox(int slot, const double* d) {
  double insets[4]{};
  // a scene commit can expose this element before its first layout pass.
  if (peach_layout::holdsNode(slot)) peach_layout::contentInsets(slot, insets, nullptr);
  return {insets[3], insets[0], std::max(0.0, d[kWidth] - insets[1] - insets[3]),
          std::max(0.0, d[kHeight] - insets[0] - insets[2])};
}

peach_resize_box peach_core_impl::nodeResizeBox(const DomTree& host, int slot) {
  if (!nodeRendered(host, slot)) return {};
  const auto* d = host.doubles(slot);
  const auto finite = [](double value) { return std::isfinite(value) ? value : 0.0; };
  const auto border = localBox(slot, d);
  auto content = contentBox(slot, d);
  content.x = finite(content.x - d[kBorderWidths + 3]);
  content.y = finite(content.y - d[kBorderWidths]);
  content.width = finite(content.width);
  content.height = finite(content.height);
  const double borderWidth = finite(border.width);
  const double borderHeight = finite(border.height);
  const double scale = finite(host.device().scale);
  return {content, borderWidth, borderHeight, std::round(content.width * scale),
          std::round(content.height * scale)};
}

void ResizeTargets::observe(peach_node node, bool observed) {
  const auto at = std::lower_bound(boxes.begin(), boxes.end(), node,
      [](const ResizeTarget& target, peach_node value) { return target.node < value; });
  if (at != boxes.end() && at->node == node) {
    if (observed) at->size[0] = NAN;
    else boxes.erase(at);
  } else if (observed) boxes.insert(at, {node, {NAN}});
}

std::vector<peach_node> peach_core_impl::changedResizeTargets(const DomTree& host, ResizeTargets& targets) {
  std::vector<peach_node> changed;
  auto kept = targets.boxes.begin();
  for (auto at = targets.boxes.begin(); at != targets.boxes.end(); ++at) {
    const auto node = at->node;
    const int slot = host.resolve(node);
    if (slot < 0 || !host.live(slot)) {
      changed.push_back(node);
      continue;
    }
    const auto box = nodeResizeBox(host, slot);
    const std::array size{box.content.width, box.content.height, box.border_width,
                         box.border_height, box.pixel_width, box.pixel_height};
    if (at->size != size) {
      at->size = size;
      changed.push_back(node);
    }
    if (kept != at) *kept = *at;
    ++kept;
  }
  targets.boxes.erase(kept, targets.boxes.end());
  return changed;
}

void peach_core_impl::nodeReadGeometry(GeometryHost& host, int slot, peach_element_geometry* out) {
  if (!out) return;
  *out = {};
  if (!nodeRendered(host, slot)) return;
  const auto* d = host.doubles(slot);
  const auto box = localBox(slot, d);
  out->client_rect = nodeClientRect(host, slot);
  const int parent = offsetParent(host, slot);
  double x = box.x, y = box.y;
  for (int at = slot; at >= 0 && at != parent; at = parentOf(host, at)) {
    x += host.doubles(at)[kX];
    y += host.doubles(at)[kY];
  }
  if (parent >= 0 && parent != host.root()) {
    x -= host.doubles(parent)[kBorderWidths + 3];
    y -= host.doubles(parent)[kBorderWidths + 0];
  }
  out->offset_rect = {x, y, box.width, box.height};
  out->content_box = contentBox(slot, d);
  out->offset_parent = parent >= 0 ? host.handle(parent) : PEACH_NODE_NONE;
  const auto* border = d + kBorderWidths;
  out->client_left = border[3];
  out->client_top = border[0];
  out->client_width = std::max(0.0, d[kWidth] - border[1] - border[3]);
  out->client_height = std::max(0.0, d[kHeight] - border[0] - border[2]);
  const auto [right, bottom] = host.scrollableOverflowEnd(slot);
  out->scroll_width = std::max(out->client_width, right - border[3]);
  out->scroll_height = std::max(out->client_height, bottom - border[0]);
  if (host.isScrollContainer(slot)) {
    out->scroll_left = d[kScrollX];
    out->scroll_top = d[kScrollY];
  }
}

bool peach_core_impl::intersectionsUpdate(GeometryHost& host) {
  if (!host.intersections || host.inTransaction()) return false;
  struct PendingNotification {
    uint32_t id;
    peach_node target;
    peach_intersection measured;
  };
  std::vector<PendingNotification> pending;
  for (auto& observation : host.intersections->observations) {
    auto measured = measure(host, observation);
    const auto& thresholds = observation.thresholds;
    const int index = !measured.intersecting
                          ? 0
                          : int(std::upper_bound(thresholds.begin(), thresholds.end(),
                                                 measured.ratio) -
                                thresholds.begin());
    // chromium reports intersecting by the threshold index, so a touching
    // target below every threshold keeps its edge rect without intersecting
    measured.intersecting = index > 0;
    if (index == observation.index) continue;
    observation.index = index;
    observation.reported = measured;
    pending.push_back({observation.id, observation.target, measured});
  }
  for (const auto& item : pending)
    host.intersectionChanged(item.id, item.target, item.measured);
  return !pending.empty();
}

peach_status peach_core_impl::observeIntersection(GeometryHost& host, uint32_t id,
                                                  peach_node target, peach_node root,
                                                  const double margins[4], uint32_t percent_sides,
                                                  const double* thresholds,
                                                  size_t threshold_count) {
  if (!margins || (threshold_count && !thresholds) || percent_sides > 15) return PEACH_E_INVALID;
  for (size_t i = 0; i < threshold_count; ++i)
    if (!(thresholds[i] >= 0 && thresholds[i] <= 1) || (i && thresholds[i] < thresholds[i - 1]))
      return PEACH_E_INVALID;
  for (int side = 0; side < 4; ++side)
    if (!std::isfinite(margins[side])) return PEACH_E_INVALID;
  if (!host.intersections) host.intersections = new Intersections;
  auto& observations = host.intersections->observations;
  std::erase_if(observations, [&](const auto& observation) { return observation.id == id; });
  auto& observation = observations.emplace_back();
  observation.id = id;
  observation.target = target;
  observation.root = root;
  std::copy(margins, margins + 4, observation.margins);
  observation.percent = percent_sides;
  observation.thresholds.assign(thresholds, thresholds + threshold_count);
  if (observation.thresholds.empty()) observation.thresholds.push_back(0);
  host.requestFrame();
  return PEACH_OK;
}

void peach_core_impl::unobserveIntersection(Intersections* intersections, uint32_t id) {
  if (intersections)
    std::erase_if(intersections->observations,
                  [&](const auto& observation) { return observation.id == id; });
}

peach_status peach_core_impl::readIntersection(const Intersections* intersections, uint32_t id,
                                               peach_intersection* out) {
  if (!out) return PEACH_E_INVALID;
  if (intersections)
    for (const auto& observation : intersections->observations)
      if (observation.id == id) {
        *out = observation.reported;
        return PEACH_OK;
      }
  return PEACH_E_STALE_HANDLE;
}

void peach_core_impl::intersectionsDestroy(Intersections*& intersections) {
  delete intersections;
  intersections = nullptr;
}
