#include "peach_core_closure_fields.h"
#include "host_scroll.h"
#include "../../native/core/peach_core_scroll.h"
#include "../../native/core/style/gradient_style.h"
#include "../core/core.h"
#include "../peach_core_mount.h"
#include "../mount/stream.h"
#include "../core/css.h"
#include "../style/paint_style.h"
#include "../style/transform_style.h"
#include "../value/values.h"
#include "../../native/scene_table.h"
#include "../../native/scene_geometry.h"
#include "../../native/layout/layout.h"
#include "../../native/paint/walk_order.h"
#include "../../native/jobs.h"
#include "../../native/composite/layer_tree.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>
#include <vector>
#include <yoga/YGEnums.h>

using namespace peach_core_impl;
using namespace peach_scene;

extern "C" int peach_scene_geometry_write(int slot, int kind, double x, double y,
                                          double width, double height, int animated);
extern "C" void peach_scene_bounds_changed(int slot);
extern "C" int peach_scene_flags_write(int slot, int kind, int value, int on);

namespace {
int scrollSlot(peach_core* core, peach_node node) {
  const int slot = slotOf(core, node);
  return slot >= 0 && core->table->slot(slot).kind == PEACH_NODE_SCROLL ? slot : -1;
}
}  // namespace

namespace peach_core_impl {
static int cssOverflow(peach_core* core, int slot, bool horizontal) {
  return peach_layout::usesCssLayout(slot)
      ? peach_core_style::cssOverflow(core->cold[slot].layout(), horizontal)
      : PEACH_ENUM_overflow_visible;
}

static bool userOverflow(int mode) {
  return mode == PEACH_ENUM_overflow_scroll || mode == PEACH_ENUM_overflow_auto;
}

static auto cssScrollPosition(peach_core* core, int slot) {
  return std::lower_bound(core->active->cssScrolls.begin(), core->active->cssScrolls.end(), slot,
    [](const CssScroll& scroll, int32_t wanted) { return scroll.slot < wanted; });
}

CssScroll* cssScrollFor(peach_core* core, int slot) {
  const auto found = cssScrollPosition(core, slot);
  return found != core->active->cssScrolls.end() && found->slot == slot ? &*found : nullptr;
}

static void scrollLayoutChanged(peach_core* core, CssScroll& state, bool demand = false,
                                bool anchor = false);
static double layoutAnchorDelta(peach_core* core, int scroll, const LayoutScrollAnchor& anchor);

uint8_t cssSnapAxes(peach_core* core, const CssScroll& scroll) {
  const auto style = core->css.snapStyles.find(scroll.slot);
  return style == core->css.snapStyles.end() ? 0 : uint8_t(style->second.axes) & scroll.programAxes;
}

double cssScrollPadding(const CssSnapStyle& style, int edge, double span) {
  return std::max(0.0, style.padding[edge] + span * style.fraction[edge]);
}

std::array<double, 4> cssScrollPadding(peach_core* core, int slot, double width, double height) {
  const auto found = core->css.snapStyles.find(slot);
  if (found == core->css.snapStyles.end()) return {};
  const auto* d = core->table->doubles(slot);
  const auto* border = d + kBorderWidths;
  width = std::max(0.0, width - border[1] - border[3]);
  height = std::max(0.0, height - border[0] - border[2]);
  const auto& style = found->second;
  return {cssScrollPadding(style, 0, height), cssScrollPadding(style, 1, width),
    cssScrollPadding(style, 2, height), cssScrollPadding(style, 3, width)};
}

static void collectSnapAreas(peach_core* core, CssScroll& scroll, int slot, double x, double y) {
  for (int child = core->table->integers(slot)[kFirstChild]; child >= 0;
       child = core->table->integers(child)[kNextSibling]) {
    using namespace peach_core_style;
    const auto& layout = core->cold[child].layout();
    if ((layout.unit[k_display] && layout.value[k_display] == PEACH_ENUM_display_none) ||
        (layout.unit[k_position] && layout.value[k_position] == PEACH_ENUM_position_fixed)) continue;
    const auto* d = core->table->doubles(child);
    const double left = x + d[kX], top = y + d[kY];
    const auto found = core->css.snapStyles.find(child);
    if (found != core->css.snapStyles.end()) {
      const auto& style = found->second;
      if (style.align[0] || style.align[1]) {
        scroll.snapAreas.push_back({{left + d[kTranslateX] - style.margin[3], top + d[kTranslateY] - style.margin[0]},
          {left + d[kTranslateX] + d[kWidth] + style.margin[1], top + d[kTranslateY] + d[kHeight] + style.margin[2]},
          {uint8_t(style.align[0]), uint8_t(style.align[1])}, bool(style.stop)});
      }
    }
    if (!isScrollContainer(core, child)) collectSnapAreas(core, scroll, child, left, top);
  }
}

double cssSnapOffset(peach_core* core, int slot, int axis, double goal, double cross, double start) {
  if (core->css.snapStyles.empty()) return goal;
  auto* scroll = cssScrollFor(core, slot);
  if (!scroll || !(scroll->programAxes & (1 << axis))) return goal;
  if (scroll->overflowDirty) scrollLayoutChanged(core, *scroll, true);
  const auto found = core->css.snapStyles.find(slot);
  if (found == core->css.snapStyles.end() || !(int(found->second.axes) & (1 << axis))) return goal;
  const auto& style = found->second;
  const auto* d = core->table->doubles(slot);
  const double viewport = d[kWidth + axis];
  const double limit = std::max(0.0, scroll->content[axis] - viewport);
  if (limit == 0) return goal;
  // a right-to-left box scrolls from 0 down to -limit
  const bool rtl = rightToLeft(core, slot);
  const auto within = [rtl](double offset, int along, double range) {
    return rtl && along == 0 ? std::clamp(offset, -range, 0.0) : std::clamp(offset, 0.0, range);
  };
  goal = within(goal, axis, limit);
  const double crossSize = d[kWidth + (1 - axis)];
  cross = within(cross, 1 - axis, std::max(0.0, scroll->content[1 - axis] - crossSize));
  if (!scroll->snapAreasValid) {
    scroll->snapAreas.clear();
    collectSnapAreas(core, *scroll, slot, 0, 0);
    scroll->snapAreasValid = true;
  }
  const int leading = axis ? 0 : 3, trailing = axis ? 2 : 1;
  const double port = viewport - d[kBorderWidths + leading] - d[kBorderWidths + trailing];
  const double low = d[kBorderWidths + leading] + cssScrollPadding(style, leading, port);
  const double high = viewport - d[kBorderWidths + trailing] -
    cssScrollPadding(style, trailing, port);
  const double crossEnd = cross + crossSize;
  double best = goal, distance = style.mandatory ? INFINITY : port / 3;
  double stop = goal;
  const bool forward = goal > start;
  for (const auto& area : scroll->snapAreas) {
    const int align = area.align[axis];
    if (!align || area.start[1 - axis] >= crossEnd || area.end[1 - axis] <= cross) continue;
    const double first = area.start[axis] - low, last = area.end[axis] - high;
    const double position = align == 1 ? first : align == 3 ? last : (first + last) * .5;
    const double offset = within(position, axis, limit);
    if (area.stop && (forward ? start < offset && offset < stop : stop < offset && offset < start))
      stop = offset;
    const double target = last > first ? std::clamp(goal, within(first, axis, limit),
      within(last, axis, limit)) : offset;
    if (std::abs(goal - target) < distance) {
      best = target;
      distance = std::abs(goal - target);
    }
  }
  return stop == goal ? best : stop;
}

void cssScrollTarget(peach_core* core, peach_node node, uint8_t axes, double& x, double& y, double fromX, double fromY) {
  const int slot = slotOf(core, node);
  if (slot < 0) return;
  if (axes & 1) x = cssSnapOffset(core, slot, 0, x, y, fromX);
  if (axes & 2) y = cssSnapOffset(core, slot, 1, y, x, fromY);
}

void cssSnapWheel(peach_core* core, CssScroll& scroll, double x, double y, double time) {
  if (!scroll.wheelEnd) {
    if (!(cssSnapAxes(core, scroll) & scroll.userAxes)) return;
    scroll.wheelStart = {x, y};
  }
  scroll.wheelEnd = time + 100;
  core->active->cssWheelDeadline = std::min(core->active->cssWheelDeadline, scroll.wheelEnd);
}

void cssSettleWheels(peach_core* core, double time) {
  core->active->cssWheelDeadline = INFINITY;
  for (auto& scroll : core->active->cssScrolls) {
    if (!scroll.wheelEnd) continue;
    if (scroll.wheelEnd > time) {
      core->active->cssWheelDeadline = std::min(core->active->cssWheelDeadline, scroll.wheelEnd);
      continue;
    }
    scroll.wheelEnd = 0;
    const auto* d = core->table->doubles(scroll.slot);
    double x = d[kScrollX], y = d[kScrollY];
    if (x != scroll.wheelStart[0] && (scroll.userAxes & 1))
      x = cssSnapOffset(core, scroll.slot, 0, x, y, NAN);
    if (y != scroll.wheelStart[1] && (scroll.userAxes & 2))
      y = cssSnapOffset(core, scroll.slot, 1, y, x, NAN);
    if (x != d[kScrollX] || y != d[kScrollY])
      core->active->input->scroll_to(scroll.slot, x, y, false, time, PEACH_SCROLL_USER);
  }
}

static void projectCss(peach_core* core, int slot, peach_paint::CssPaintParent projection);

static bool slotSetContains(const std::vector<uint32_t>& index, int slot) {
  return slot >= 0 && static_cast<size_t>(slot) < index.size() && index[slot] != 0;
}

static void slotSetInsert(std::vector<int32_t>& nodes, std::vector<uint32_t>& index, int slot) {
  if (slot < 0) return;
  if (static_cast<size_t>(slot) >= index.size()) index.resize(static_cast<size_t>(slot) + 1, 0);
  if (index[slot] != 0) return;
  nodes.push_back(slot);
  index[slot] = static_cast<uint32_t>(nodes.size());
}

static void slotSetErase(std::vector<int32_t>& nodes, std::vector<uint32_t>& index, int slot) {
  if (!slotSetContains(index, slot)) return;
  const uint32_t pos = index[slot] - 1;
  const int32_t last = nodes.back();
  nodes[pos] = last;
  index[last] = pos + 1;
  nodes.pop_back();
  index[slot] = 0;
}

void cssPositionRetire(peach_core* core, int slot) {
  if (!core->active->cssScrolls.empty()) {
    const auto scroll = cssScrollPosition(core, slot);
    if (scroll != core->active->cssScrolls.end() && scroll->slot == slot) core->active->cssScrolls.erase(scroll);
  }
  if (!core->css.snapStyles.empty()) core->css.snapStyles.erase(slot);
  if (!core->active->cssSticky.empty())
    std::erase_if(core->active->cssSticky, [slot](const CssSticky& sticky) { return sticky.slot == slot; });
  slotSetErase(core->active->cssPositionNodes, core->active->cssPositionNodeIndex, slot);
  projectCss(core, slot, {});
}

bool isScrollContainer(peach_core* core, int slot) {
  if (core->table->slot(slot).kind == PEACH_NODE_SCROLL) return true;
  const auto* css = cssScrollFor(core, slot);
  return css && css->programAxes;
}

UserScroll userScroll(peach_core* core, int slot, bool includeHostViews) {
  if (core->table->slot(slot).kind == PEACH_NODE_SCROLL) {
    if (core->active->hostScroll && !includeHostViews) return {};
    const auto& props = core->active->input->props(slot);
    if (!props.scroll_enabled) return {};
    return {props.horizontal ? 1 : 2, nullptr};
  }
  auto* css = cssScrollFor(core, slot);
  return {css ? css->userAxes : 0, css};
}

int cssPosition(const peach_core* core, int slot) {
  using namespace peach_core_style;
  const auto& style = core->cold[slot].layout();
  return style.unit[k_position] ? int(style.value[k_position]) : PEACH_ENUM_position_static;
}

static bool cssAbsoluteContainingBlock(int slot, int position) {
  return position != PEACH_ENUM_position_static || peach_layout::formsFixedContainingBlock(slot);
}

namespace {
struct ScrollExtent {
  double left = 0, top = 0, right = 0, bottom = 0;
  void include(double x, double y, double endX, double endY) {
    left = std::min(left, x);
    top = std::min(top, y);
    right = std::max(right, endX);
    bottom = std::max(bottom, endY);
  }
};

constexpr ScrollExtent emptyExtent{INFINITY, INFINITY, -INFINITY, -INFINITY};
// a scroller over long unvirtualized content walks every descendant, so wide children split across the pool.
constexpr size_t parallelContentChildren = 64;

ScrollExtent cssContentSize(peach_core* core, int slot, bool containsAbsolute,
                            double padX = 0, double padY = 0, bool clipped = false,
                            double scrollWidth = -1);

void includeContentChild(peach_core* core, int child, ScrollExtent& extent, bool containsAbsolute,
                         double padX, double padY, bool clipped, double scrollWidth) {
  const auto* i = core->table->integers(child);
  const auto* d = core->table->doubles(child);
  const auto& style = core->cold[child].layout();
  using namespace peach_core_style;
  if (style.unit[k_display] && style.value[k_display] == PEACH_ENUM_display_none) return;
  const int position = cssPosition(core, child);
  if (position == PEACH_ENUM_position_fixed) return;
  const double x = d[kX], y = d[kY];
  const bool hasChildren = i[kFirstChild] >= 0;
  if (clipped && position != PEACH_ENUM_position_absolute) {
    if (hasChildren && !cssAbsoluteContainingBlock(child, position)) {
      const auto escaped = cssContentSize(core, child, containsAbsolute, padX, padY, true);
      extent.include(x + escaped.left, y + escaped.top,
                     x + escaped.right, y + escaped.bottom);
    }
    return;
  }
  const bool clips = i[kFlags] & kOverflowClip;
  // an absolute descendant escapes a clip outside its containing block.
  const int clipAxis = i[kOverflowClipAxis];
  const auto clipStyle = clips ? overflowClipStyle(child) : OverflowClipStyle{};
  const bool expands = clipStyle.margin && !isScrollContainer(core, child);
  ScrollExtent overflow;
  if (hasChildren) {
    if (!clips || clipAxis != ClipBoth || expands)
      overflow = cssContentSize(core, child, containsAbsolute || cssAbsoluteContainingBlock(child, position));
    else if (containsAbsolute && !core->active->cssPositionNodes.empty() &&
             !cssAbsoluteContainingBlock(child, position))
      overflow = cssContentSize(core, child, true, padX, padY, true);
  }
  if (clips && (clipAxis != ClipBoth || expands)) {
    const auto edges = overflowClipInsets(child, d + kBorderWidths, i[kPaintBits] & kPaintClipBorderBox);
    if (clipAxis != ClipY) {
      overflow.left = std::max(overflow.left, edges[3]);
      overflow.right = std::min(overflow.right, d[kWidth] - edges[1]);
    }
    if (clipAxis != ClipX) {
      overflow.top = std::max(overflow.top, edges[0]);
      overflow.bottom = std::min(overflow.bottom, d[kHeight] - edges[2]);
    }
  }
  const bool margins = scrollWidth >= 0 && position != PEACH_ENUM_position_absolute;
  const double endMargin = margins ? peach_layout::cssEndMargin(child, scrollWidth, true) : 0;
  const double bottomMargin = margins ? peach_layout::cssEndMargin(child, scrollWidth, false) : 0;
  const double left = std::min(0.0, overflow.left), top = std::min(0.0, overflow.top);
  extent.include(x + left, y + top,
                 x + std::max(d[kWidth] + std::max(0.0, endMargin + padX), overflow.right),
                 y + std::max(d[kHeight] + std::max(0.0, bottomMargin + padY), overflow.bottom));
  if (!(i[kFlags] & kTransform)) return;
  const double right = std::max(d[kWidth], overflow.right);
  const double bottom = std::max(d[kHeight], overflow.bottom);
  peach_rect projected;
  if (right > left && bottom > top &&
      projectedBounds(d + kMatrix, left, top, right - left, bottom - top, projected))
    extent.include(x + projected.x, y + projected.y,
                   x + projected.x + projected.width, y + projected.y + projected.height);
}

ScrollExtent cssContentSize(peach_core* core, int slot, bool containsAbsolute,
                            double padX, double padY, bool clipped, double scrollWidth) {
  const bool cacheable = padX == 0 && padY == 0 && scrollWidth < 0 &&
      size_t(slot) < core->active->cssContentExtents.size();
  const auto* slotInts = core->table->integers(slot);
  const auto* slotDoubles = core->table->doubles(slot);
  const uint8_t key = uint8_t((containsAbsolute ? 1u : 0u) | (clipped ? 2u : 0u) |
      (!core->active->cssPositionNodes.empty() ? 4u : 0u));
  if (cacheable) {
    const auto& cached = core->active->cssContentExtents[size_t(slot)];
    if (cached.tag == slotInts[kTag] && cached.boundsGen == slotDoubles[kBoundsGen] &&
        cached.subGen == slotDoubles[kSubGen] && cached.key == key)
      return {cached.left, cached.top, cached.right, cached.bottom};
  }
  ScrollExtent extent = clipped ? emptyExtent : ScrollExtent{};
  const int first = slotInts[kFirstChild];
  const auto& extentCache = core->active->cssContentExtents;
  size_t misses = 0;
  for (int child = first; child >= 0 && misses < 16;
       child = core->table->integers(child)[kNextSibling]) {
    const auto* ci = core->table->integers(child);
    if (ci[kFirstChild] < 0) continue;
    const auto* cd = core->table->doubles(child);
    if (size_t(child) >= extentCache.size() ||
        extentCache[size_t(child)].tag != ci[kTag] ||
        extentCache[size_t(child)].boundsGen != cd[kBoundsGen] ||
        extentCache[size_t(child)].subGen != cd[kSubGen])
      ++misses;
  }
  if (misses < 16) {
    for (int child = first; child >= 0; child = core->table->integers(child)[kNextSibling])
      includeContentChild(core, child, extent, containsAbsolute, padX, padY, clipped, scrollWidth);
  } else {
    std::vector<int> children;
    for (int child = first; child >= 0; child = core->table->integers(child)[kNextSibling])
      children.push_back(child);
    if (children.size() < parallelContentChildren) {
      for (int child : children)
        includeContentChild(core, child, extent, containsAbsolute, padX, padY, clipped, scrollWidth);
    } else {
      // min and max reduce to the same extent in any order.
      std::vector<ScrollExtent> parts(children.size(), emptyExtent);
      peach_jobs::parallel_for(children.size(), 16, [&](size_t begin, size_t end) {
        for (size_t index = begin; index < end; ++index)
          includeContentChild(core, children[index], parts[index], containsAbsolute, padX, padY, clipped, scrollWidth);
      });
      for (const auto& part : parts) extent.include(part.left, part.top, part.right, part.bottom);
    }
  }
  if (cacheable) {
    core->active->cssContentExtents[size_t(slot)] = {
        extent.left, extent.top, extent.right, extent.bottom,
        slotDoubles[kBoundsGen], slotDoubles[kSubGen], slotInts[kTag], key};
  }
  return extent;
}
}

double scrollContentExtent(peach_core* core, int slot, bool horizontal) {
  if (core->table->slot(slot).kind == PEACH_NODE_SCROLL)
    return peach::input::content_extent(slot, horizontal);
  auto* css = cssScrollFor(core, slot);
  if (css && css->overflowDirty) scrollLayoutChanged(core, *css, true);
  return css ? css->content[!horizontal] : 0;
}

std::pair<double, double> scrollableOverflowEnd(peach_core* core, int slot) {
  if (isScrollContainer(core, slot)) {
    const auto* border = core->table->doubles(slot) + kBorderWidths;
    return {scrollContentExtent(core, slot, true) - border[1],
            scrollContentExtent(core, slot, false) - border[2]};
  }
  const size_t cap = static_cast<size_t>(core->table->capacity());
  if (core->active->cssContentExtents.size() < cap)
    core->active->cssContentExtents.resize(cap);
  const auto content = cssContentSize(core, slot, cssAbsoluteContainingBlock(slot, cssPosition(core, slot)));
  return {content.right, content.bottom};
}

void cssScrollStyleChanged(peach_core* core, int slot) {
  using namespace peach_core_style;
  const auto& style = core->cold[slot].layout();
  const bool authored = style.unit[k_overflow] || style.unit[k_overflowX] || style.unit[k_overflowY];
  const int x = authored ? cssOverflow(core, slot, true) : PEACH_ENUM_overflow_visible;
  const int y = authored ? cssOverflow(core, slot, false) : PEACH_ENUM_overflow_visible;
  auto* i = core->table->integers(slot);
  const bool contains = overflowClipStyle(slot).containsPaint && peach_layout::acceptsTransform(slot);
  const int clipAxis = contains ? ClipBoth :
      x == PEACH_ENUM_overflow_clip && y == PEACH_ENUM_overflow_visible ? ClipX :
      y == PEACH_ENUM_overflow_clip && x == PEACH_ENUM_overflow_visible ? ClipY : ClipBoth;
  if (peach_layout::usesCssLayout(slot) && core->table->slot(slot).kind != PEACH_NODE_SCROLL) {
    const bool clip = contains || (authored && (x != PEACH_ENUM_overflow_visible || y != PEACH_ENUM_overflow_visible));
    if (clip != bool(i[kFlags] & kOverflowClip)) {
      if (clip) {
        i[kFlags] |= kOverflowClip;
        i[kPaintBits] = (i[kPaintBits] | kPaintClip) & ~kPaintClipBorderBox;
      } else {
        i[kFlags] &= ~kOverflowClip;
        i[kPaintBits] &= ~(kPaintClip | kPaintClipBorderBox);
      }
      peach_layout::inlineContentChanged(slot);
      paintChanged(core, slot);
      layersChanged(core, slot);
    }
  }
  if (std::exchange(i[kOverflowClipAxis], clipAxis) != clipAxis) {
    peach_layout::inlineContentChanged(slot);
    paintChanged(core, slot);
    layersChanged(core, slot);
  }
  if (core->table->slot(slot).kind != PEACH_NODE_BOX) return;
  const bool scrollX = userOverflow(x) || x == PEACH_ENUM_overflow_hidden;
  const bool scrollY = userOverflow(y) || y == PEACH_ENUM_overflow_hidden;
  peach_layout::setCssScrollAxes(slot, scrollX == scrollY ? -1 : scrollX ? 1 : 2);
  if (!scrollX && !scrollY) return;
  const auto found = cssScrollPosition(core, slot);
  if (found == core->active->cssScrolls.end() || found->slot != slot)
    core->active->cssScrolls.insert(found, CssScroll{slot});
}

static void scrollLayoutChanged(peach_core* core, CssScroll& state, bool demand, bool anchor) {
  state.overflowDirty = false;
  state.snapAreasValid = false;
  const int slot = state.slot;
  const auto* d = core->table->doubles(slot);
  const int xMode = cssOverflow(core, slot, true), yMode = cssOverflow(core, slot, false);
  const bool xUser = userOverflow(xMode), yUser = userOverflow(yMode);
  const bool xScroll = xUser || xMode == PEACH_ENUM_overflow_hidden;
  const bool yScroll = yUser || yMode == PEACH_ENUM_overflow_hidden;
  if (!xScroll && !yScroll) {
    if (!state.programAxes) return;
    state.userAxes = 0;
    if (state.programAxes & 1) state.savedX = d[kScrollX];
    if (state.programAxes & 2) state.savedY = d[kScrollY];
    state.programAxes = 0;
    core->active->cssPositionProjectionDirty = true;
    painterBackgroundScroll(slot, {});
    core->active->input->stop_scroll(slot);
    if (d[kScrollX] || d[kScrollY]) scrolled(core, slot, 0, 0, 0, 0, core->active->time, PEACH_SCROLL_LAYOUT);
    return;
  }
  const uint8_t programAxes = uint8_t(xScroll) | (uint8_t(yScroll) << 1);
  const uint8_t axes = uint8_t(xUser) | (uint8_t(yUser) << 1);
  const bool lazyHidden = !axes && !state.userAxes && state.programAxes == programAxes &&
      d[kScrollX] == 0 && d[kScrollY] == 0 && state.savedX == 0 && state.savedY == 0 &&
      !peach_style_store::backgroundHasLocalAttachment(slot);
  if (!demand && lazyHidden) {
    state.overflowDirty = true;
    return;
  }
  double padding[2]{};
  peach_layout::cssTrailingPadding(slot, padding);
  double insets[4]{};
  peach_layout::contentInsets(slot, insets, nullptr);
  const size_t cap = static_cast<size_t>(core->table->capacity());
  if (core->active->cssContentExtents.size() < cap)
    core->active->cssContentExtents.resize(cap);
  const auto content = cssContentSize(core, slot,
      cssAbsoluteContainingBlock(slot, cssPosition(core, slot)), padding[0], padding[1], false,
      std::max(0.0, d[kWidth] - insets[1] - insets[3]));
  // a right-to-left scroller rests at its right edge and scrolls to the overflow past its left
  // edge, so scrollLeft runs negative toward the start
  const bool rtl = xScroll && rightToLeft(core, slot);
  const std::array<double, 2> extent{
    !xScroll ? d[kWidth] : rtl ? d[kWidth] - content.left : content.right + d[kBorderWidths + 1],
    yScroll ? content.bottom + d[kBorderWidths + 2] : d[kHeight],
  };
  if ((!demand || !lazyHidden) && (state.content != extent || state.userAxes != axes || !state.programAxes)) {
    layersChanged(core, slot);
    painterBackgroundScroll(slot, extent);
  }
  state.content = extent;
  state.userAxes = axes;
  const double maxX = std::max(0.0, extent[0] - d[kWidth]);
  const double maxY = std::max(0.0, extent[1] - d[kHeight]);
  const bool xDrag = xUser && maxX > 0, yDrag = yUser && maxY > 0;
  const bool interactive = xDrag || yDrag;
  if (axes) {
    const auto& previous = core->active->input->props(slot);
    const bool horizontal = xDrag && (!yDrag || previous.horizontal);
    if (previous.horizontal != horizontal || !interactive) core->active->input->stop_scroll(slot);
    peach::scroll::ScrollProps props;
    props.horizontal = horizontal;
    props.bounces = false;
    props.scroll_enabled = interactive;
    core->active->input->set_props(slot, props);
  } else {
    core->active->input->stop_scroll(slot);
  }
  if (state.programAxes & 1) state.savedX = d[kScrollX];
  if (state.programAxes & 2) state.savedY = d[kScrollY];
  if (anchor && yScroll) {
    const auto found = core->active->layoutScrollAnchors.find(slot);
    if (found != core->active->layoutScrollAnchors.end()) {
      state.savedY += layoutAnchorDelta(core, slot, found->second);
      core->active->layoutScrollAnchors.erase(found);
    }
  }
  // the host's bounce runs past the content until it settles, so a layout pass during its drag
  // or momentum keeps that overscroll instead of snapping it to the edge.
  const bool moving = state.hostMoving;
  const double lowX = rtl ? -maxX : 0, highX = rtl ? 0 : maxX;
  const double x = std::clamp(state.savedX, moving ? std::min(lowX, d[kScrollX]) : lowX,
                              moving ? std::max(highX, d[kScrollX]) : highX);
  const double y = std::clamp(state.savedY, moving ? std::min(0.0, d[kScrollY]) : 0.0,
                              moving ? std::max(maxY, d[kScrollY]) : maxY);
  // positioned boxes are hosted by their scroller, which this box now is
  if (!state.programAxes) core->active->cssPositionProjectionDirty = true;
  state.programAxes = programAxes;
  if (x != d[kScrollX] || y != d[kScrollY]) {
    core->active->input->stop_scroll(slot);
    scrolled(core, slot, x, y, 0, 0, core->active->time, PEACH_SCROLL_LAYOUT);
  }
}

void markCssTransformOverflow(peach_core* core, int slot, bool perspective) {
  if (core->active->cssScrolls.empty()) return;
  if (perspective) {
    if (auto* state = cssScrollFor(core, slot); state && state->programAxes)
      core->active->cssTransformOverflowDirty = state->overflowDirty = true;
  }
  for (int at = core->table->integers(slot)[kParent]; at >= 0;
       at = core->table->integers(at)[kParent]) {
    if (!(core->table->integers(at)[kFlags] & kOverflowClip)) continue;
    if (auto* state = cssScrollFor(core, at); state && state->programAxes)
      core->active->cssTransformOverflowDirty = state->overflowDirty = true;
    break;
  }
}

void refreshCssTransformOverflow(peach_core* core) {
  if (!core->active->cssTransformOverflowDirty) return;
  core->active->cssTransformOverflowDirty = false;
  for (auto& scroll : core->active->cssScrolls)
    if (scroll.overflowDirty) scrollLayoutChanged(core, scroll);
}

static void projectCss(peach_core* core, int slot, peach_paint::CssPaintParent projection) {
  using namespace peach_paint;
  const auto before = cssPaintProjection(slot);
  const int parent = projection.host;
  const int previous = before.host;
  if (previous == parent && before.containing == projection.containing) return;
#if defined(PEACH_CORE_GPU)
  core->active->backingWrites.recording = false;
#endif
  if (static_cast<size_t>(slot) >= cssPaintParents.size()) cssPaintParents.resize(slot + 1);
  cssPaintParents[slot] = projection;
  if ((parent >= 0) != (previous >= 0)) {
    if (parent >= 0) slotSetInsert(core->active->cssProjectedNodes, core->active->cssProjectedNodeIndex, slot);
    else slotSetErase(core->active->cssProjectedNodes, core->active->cssProjectedNodeIndex, slot);
  }
  layersChanged(core, slot);
  if (previous == parent) return;
  peach_scene_flags_write(slot, 2, kHoisted, parent >= 0);
  auto& counts = core->active->cssProjectionCounts;
  if (parent >= 0) {
    if (static_cast<size_t>(parent) >= counts.size()) counts.resize(static_cast<size_t>(parent) + 1);
    if (counts[parent]++ == 0) peach_scene_flags_write(parent, 2, kHoistHost, 1);
  }
  if (previous >= 0 && --counts[previous] == 0) peach_scene_flags_write(previous, 2, kHoistHost, 0);
  painterStackingParent(slot, previous, parent);
  if (previous >= 0) layersChanged(core, previous);
  if (parent >= 0) layersChanged(core, parent);
  const int authored = core->table->integers(slot)[kParent];
  paintStyleOrderChanged(core, authored);
}

bool cssStackingContext(peach_core* core, int slot) {
  const auto* d = core->table->doubles(slot);
  const int position = cssPosition(core, slot);
  return d[kZIndex] || peach_paint::hasZeroStacking(slot) ||
      d[kOpacity] < 1 || peach_layout::formsFixedContainingBlock(slot) ||
      position == PEACH_ENUM_position_fixed || position == PEACH_ENUM_position_sticky ||
      peach_paint::cssPaintEffects(slot);
}

static bool cssDepthPlane(peach_core* core, int slot) {
  if (!peach_layout::acceptsTransform(slot)) return false;
  int parent = core->table->integers(slot)[kParent];
  while (parent >= 0 && (core->table->integers(parent)[kFlags] & kDisplayContents))
    parent = core->table->integers(parent)[kParent];
  return transformStylePreservesDepth(core, parent);
}

void cssProjectionSubtreeChanged(peach_core* core, int slot) {
  if (!core->active->cssPositionProjectionDirty) core->active->cssProjectionRoots.push_back(slot);
}

void cssPositionStyleChanged(peach_core* core, int slot) {
  cssProjectionSubtreeChanged(core, slot);
  const bool tracked = slotSetContains(core->active->cssPositionNodeIndex, slot);
  if (peach_layout::usesCssLayout(slot) &&
      (cssPosition(core, slot) != PEACH_ENUM_position_static || cssStackingContext(core, slot))) {
    if (!tracked) slotSetInsert(core->active->cssPositionNodes, core->active->cssPositionNodeIndex, slot);
  } else if (tracked) {
    slotSetErase(core->active->cssPositionNodes, core->active->cssPositionNodeIndex, slot);
    projectCss(core, slot, {});
  }
}

void refreshCssPositionProjection(peach_core* core, bool containerMoved) {
  const bool dirty = std::exchange(core->active->cssPositionProjectionDirty, false);
  auto& roots = core->active->cssProjectionRootsTaken;
  roots.clear();
  roots.swap(core->active->cssProjectionRoots);
  painterCssBlendContexts(core);
  if (!dirty && (roots.empty() || core->active->cssPositionNodes.empty())) {
    if (containerMoved)
      for (const int slot : core->active->cssProjectedNodes)
        layersProjectedPlacementChanged(core, slot);
    return;
  }
  if (core->active->cssPositionNodes.empty()) return;
  const int root = slotOf(core, core->active->root);
  const int viewport = slotOf(core, core->active->container);
  const bool ios = core->active->device.personality == PEACH_PERSONALITY_IOS;
  const bool nativeViews = core->active->layerStream != nullptr;
  const bool scrollLayers = nativeViews || painterCompositesScroll(core);
#ifndef PEACH_NO_CSS_CASCADE
  const int documentViewport = cssStyleDocumentViewport(core);
#else
  constexpr int documentViewport = -1;
#endif
  // the walk reads only style and tree facts, so positioned boxes sharing ancestors
  // resolve each ancestor once per refresh
  enum : uint8_t {
    kWalkFacts = 1, kHidden = 2, kPagerPage = 4, kHostFacts = 8, kHost = 16, kScroll = 32,
    kAbsoluteBlock = 64, kAncestors = 128,
  };
  auto& facts = core->active->cssProjectionFacts;
  const auto cap = static_cast<size_t>(capacity(core));
  if (facts.size() < cap) facts.resize(cap, 0);
  auto& touched = core->active->cssProjectionTouched;
  touched.clear();
  // 1 inside a changed subtree, 2 outside; each slot resolves once per refresh
  auto& scope = core->active->cssProjectionScope;
  if (scope.size() < cap) scope.resize(cap, 0);
  auto& scopePath = core->active->cssProjectionPath;
  scopePath.clear();
  if (!dirty)
    for (const int slot : roots)
      if (static_cast<size_t>(slot) < cap && !scope[slot]) {
        scope[slot] = 1;
        touched.push_back(slot);
      }
  const auto inScope = [&](int slot) {
    int at = slot;
    for (; at >= 0 && !scope[at]; at = core->table->integers(at)[kParent]) scopePath.push_back(at);
    const uint8_t result = at >= 0 ? scope[at] : 2;
    for (const int visited : scopePath) scope[visited] = result;
    touched.insert(touched.end(), scopePath.begin(), scopePath.end());
    scopePath.clear();
    return result == 1;
  };
  const auto walkFacts = [&](int at) {
    uint8_t& known = facts[at];
    if (!(known & kWalkFacts)) {
      if (!known) touched.push_back(at);
      using namespace peach_core_style;
      const auto& style = core->cold[at].layout();
      known |= kWalkFacts;
      if (style.unit[k_display] && style.value[k_display] == PEACH_ENUM_display_none) known |= kHidden;
      if (inputPagerPage(core, at)) known |= kPagerPage;
    }
    return known;
  };
  const auto hostFacts = [&](int at) {
    uint8_t& known = facts[at];
    if (!(known & kHostFacts)) {
      if (!known) touched.push_back(at);
      known |= kHostFacts;
      if (cssAbsoluteContainingBlock(at, cssPosition(core, at)) || at == viewport) known |= kAbsoluteBlock;
      if (scrollLayers && isScrollContainer(core, at)) known |= kScroll;
      // transformed descendants move and clip with their native list row.
      if ((scrollLayers && core->cold[at].listRow) ||
          (!core->active->inputPagers.empty() && core->active->inputPagers.contains(at)) || at == viewport ||
          (ios && at != root && !peach_layout::usesCssLayout(at)) || cssStackingContext(core, at) ||
          cssDepthPlane(core, at) ||
          layersHasPlatformFact(core, core->table->handle(at), LayerPlatformFact::capture))
        known |= kHost;
    }
    return known;
  };
  using Ancestors = Surface::CssProjectionAncestors;
  auto& ancestors = core->active->cssProjectionAncestors;
  ancestors.clear();
  auto& ancestorIndex = core->active->cssProjectionAncestorIndex;
  auto& path = core->active->cssProjectionPath;
  path.clear();
  const auto resolveAncestors = [&](int parent) {
    if (ancestorIndex.size() < facts.size()) ancestorIndex.resize(facts.size());
    Ancestors result;
    int at = parent;
    for (; at >= 0 && !(facts[at] & kAncestors); at = core->table->integers(at)[kParent]) {
      path.push_back(at);
      if ((walkFacts(at) & (kHidden | kPagerPage)) || at == viewport) break;
    }
    if (at >= 0 && (facts[at] & kAncestors)) result = ancestors[ancestorIndex[at]];
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
      const int slot = *it;
      if (facts[slot] & kHidden) {
        result.hidden = true;
      } else if (facts[slot] & kPagerPage) {
        result.host.fill(slot);
        result.absoluteHost.fill(slot);
      } else if (!result.hidden) {
        // a subtree that escapes a native scroller must paint outside it too.
        if (result.host != result.absoluteHost &&
            cssPosition(core, slot) == PEACH_ENUM_position_absolute)
          result.host = result.absoluteHost;
        const uint8_t known = hostFacts(slot);
        for (int negative = 0; negative < 2; ++negative) {
          const bool host = (known & kHost) || (negative && slot == documentViewport);
          if (host || (known & kScroll)) result.host[negative] = slot;
          // a native scroll can host an absolute box only after its containing block is in scope.
          if (known & kAbsoluteBlock) result.absoluteHost[negative] = result.host[negative];
          else if (host) result.absoluteHost[negative] = slot;
        }
        if (known & kAbsoluteBlock) result.containing = slot;
      }
      ancestorIndex[slot] = static_cast<uint32_t>(ancestors.size());
      ancestors.push_back(result);
      facts[slot] |= kAncestors;
    }
    path.clear();
    return result;
  };
  for (int slot : core->active->cssPositionNodes) {
    if (slot == root) continue;
    if (!dirty && !inScope(slot)) {
      if (containerMoved && peach_paint::cssPaintProjection(slot).host >= 0)
        layersProjectedPlacementChanged(core, slot);
      continue;
    }
    const int position = cssPosition(core, slot);
    const bool negative = core->table->doubles(slot)[kZIndex] < 0;
    const int parent = core->table->integers(slot)[kParent];
    int containing = -1;
    int host = -1;
    if (position == PEACH_ENUM_position_fixed) {
      containing = peach_layout::fixedContainingBlock(slot);
      if (containing < 0) containing = viewport;
      host = containing;
      // a fixed box stays in its enclosing stacking context (css 2.2 §9.9.1) when
      // nothing between that context and its containing block scrolls or clips it,
      // paints with a fixed ancestor on the same containing block, and stays in a
      // native parent box that a host may present apart from the root, such as a
      // dialog shown in its own window
      int stackingHost = -1;
      for (int at = parent; at >= 0 && at != containing && at != root;
           at = core->table->integers(at)[kParent]) {
        const bool scrollsOrClips =
            isScrollContainer(core, at) || (core->table->integers(at)[kFlags] & kOverflowClip);
        if (at == parent && !peach_layout::usesCssLayout(at)) {
          host = at;
          stackingHost = -1;
          break;
        }
        if (cssPosition(core, at) == PEACH_ENUM_position_fixed) {
          const int block = peach_layout::fixedContainingBlock(at);
          if ((block < 0 ? viewport : block) == containing) {
            host = (stackingHost >= 0 && !scrollsOrClips) ? stackingHost : at;
            stackingHost = -1;
            break;
          }
        }
        if (stackingHost < 0 &&
            !(core->table->integers(at)[kFlags] & kDisplayContents) &&
            cssStackingContext(core, at)) {
          stackingHost = at;
        }
        if (stackingHost >= 0 && scrollsOrClips) {
          stackingHost = -1;
        }
      }
      if (stackingHost >= 0) host = stackingHost;
      bool withinContaining = false;
      bool withinHost = false;
      for (int at = slot; at >= 0; at = core->table->integers(at)[kParent]) {
        const uint8_t walk = walkFacts(at);
        if (walk & kHidden) {
          host = -1;
          break;
        }
        if (at == slot) continue;
        withinContaining |= at == containing;
        withinHost |= at == host;
        // a native pager page carries all of its descendants on the same moving view.
        if (walk & kPagerPage) {
          if (!withinContaining) containing = at;
          if (host < 0 || !withinHost) host = at;
          break;
        }
        if (host < 0 && ((hostFacts(at) & (kHost | kScroll)) || (negative && at == documentViewport)))
          host = at;
        if (at == viewport) break;
      }
    } else if (!(walkFacts(slot) & kHidden)) {
      const auto projection = resolveAncestors(parent);
      if (!projection.hidden) {
        if (position == PEACH_ENUM_position_absolute) {
          host = projection.absoluteHost[negative];
          containing = projection.containing;
        } else {
          host = projection.host[negative];
        }
      }
    }
    if (parent < 0 || host == parent) host = -1;
    projectCss(core, slot, host < 0 ? peach_paint::CssPaintParent{} :
                                    peach_paint::CssPaintParent{host, containing});
    if (host >= 0 && containerMoved) layersProjectedPlacementChanged(core, slot);
  }
  for (const int slot : touched) facts[slot] = scope[slot] = 0;
  touched.clear();
  roots.clear();
}

void cssScrollAndPositionLayoutChanged(peach_core* core, bool containerMoved,
                                       const std::unordered_set<int>* affected) {
  const bool transformOverflow = std::exchange(core->active->cssTransformOverflowDirty, false);
  if (affected && !transformOverflow) {
    for (const int slot : *affected)
      if (auto* scroll = cssScrollFor(core, slot)) scrollLayoutChanged(core, *scroll, false, true);
  } else {
    for (auto& scroll : core->active->cssScrolls) scrollLayoutChanged(core, scroll, false, true);
  }
  refreshCssPositionProjection(core, containerMoved);
  painterFixedBackgroundsMoved(core, -1);
}

void cssProjectedScrollChanged(peach_core* core, int scroll) {
  painterFixedBackgroundsMoved(core, scroll);
  for (int slot : core->active->cssProjectedNodes) {
    const auto p = peach_paint::cssPaintProjection(slot);
    if (p.host == p.containing) continue;
    for (int at = core->table->integers(slot)[kParent]; at >= 0 && at != p.host;
         at = core->table->integers(at)[kParent]) {
      if (at != scroll) continue;
#if defined(PEACH_CORE_GPU)
      // the projection can paint under a different backing from the scroll.
      core->active->backingWrites.recording = false;
#endif
      peach_scene_bounds_changed(slot);
      layersChanged(core, slot);
      break;
    }
  }
}

namespace {
void presentSticky(peach_core* core, int slot, double x, double y) {
  const auto* d = core->table->doubles(slot);
  if (!peach_scene_geometry_write(slot, 4, d[kX] + x, d[kY] + y, d[kWidth], d[kHeight], x != 0 || y != 0))
    return;
  peach_scene_bounds_changed(slot);
  const double stamp = ++core->boundsGen;
  for (int at = slot; at >= 0; at = core->table->integers(at)[kParent]) {
    auto* lanes = core->table->doubles(at);
    lanes[kBoundsGen] = stamp;
    lanes[kBoundedVersion] = -1;
  }
  paintChanged(core, slot);
  core->active->intersectionsDirty = true;
  layersChanged(core, slot);
}
}

void takeCssStickyStyle(peach_core* core, int slot) {
  const auto& style = core->cold[slot].layout();
  using namespace peach_core_style;
  const auto found = std::find_if(core->active->cssSticky.begin(), core->active->cssSticky.end(),
    [slot](const CssSticky& sticky) { return sticky.slot == slot; });
  if (style.unit[k_position] && style.value[k_position] == PEACH_ENUM_position_sticky &&
      peach_layout::usesCssLayout(slot)) {
    auto& sticky = found == core->active->cssSticky.end() ?
      core->active->cssSticky.emplace_back(CssSticky{slot}) : *found;
    peach_layout::takeCssStickyInsets(sticky.inset.data(), sticky.units.data());
  } else if (found != core->active->cssSticky.end()) {
    core->active->cssSticky.erase(found);
    presentSticky(core, slot, 0, 0);
  }
}

void refreshCssStickyLayout(peach_core* core) {
  if (core->active->cssSticky.empty()) return;
  const int root = slotOf(core, core->active->container);
  for (auto& sticky : core->active->cssSticky) {
    sticky.depth = 0;
    sticky.scroll = root;
    sticky.containing = -1;
    using namespace peach_core_style;
    const auto& own = core->cold[sticky.slot].layout();
    const auto tablePart = [](double display) {
      return display >= PEACH_ENUM_display_table_row_group && display <= PEACH_ENUM_display_table_cell;
    };
    const bool inTable = own.unit[k_display] && tablePart(own.value[k_display]);
    for (int at = core->table->integers(sticky.slot)[kParent]; at >= 0;
         at = core->table->integers(at)[kParent]) {
      ++sticky.depth;
      if (sticky.scroll == root && isScrollContainer(core, at)) sticky.scroll = at;
      if (sticky.containing >= 0) continue;
      const auto& style = core->cold[at].layout();
      const auto display = style.unit[k_display] ? style.value[k_display] : PEACH_ENUM_display_block;
      if (display == PEACH_ENUM_display_contents || display == PEACH_ENUM_display_inline ||
          (inTable && tablePart(display))) continue;
      sticky.containing = at;
    }
  }
  std::sort(core->active->cssSticky.begin(), core->active->cssSticky.end(),
    [](const CssSticky& a, const CssSticky& b) { return a.depth < b.depth; });
  positionCssSticky(core);
}

void positionCssSticky(peach_core* core, int changedScroll) {
  for (const auto& sticky : core->active->cssSticky) {
    const int scroll = sticky.scroll;
    if (scroll < 0 || (changedScroll >= 0 && scroll != changedScroll)) continue;
    const int slot = sticky.slot;
    const int parent = core->table->integers(slot)[kParent];
    if (parent < 0 || sticky.containing < 0) continue;
    const double* d = core->table->doubles(slot);
    double normal[] = {d[kX], d[kY]};
    double local[] = {d[kX], d[kY]};
    for (int at = parent; at >= 0 && at != sticky.containing; at = core->table->integers(at)[kParent]) {
      const auto* box = core->table->doubles(at);
      local[0] += box[kX];
      local[1] += box[kY];
    }
    for (int at = parent; at >= 0 && at != scroll; at = core->table->integers(at)[kParent]) {
      const double* ancestor = core->table->doubles(at);
      const bool presented = core->table->integers(at)[kFlags] & kPresentedBox;
      normal[0] += ancestor[presented ? kPresentedX : kX];
      normal[1] += ancestor[presented ? kPresentedY : kY];
    }
    const auto* viewport = core->table->doubles(scroll);
    const auto* containing = core->table->doubles(sticky.containing);
    double insets[4]{};
    peach_layout::contentInsets(sticky.containing, insets, nullptr);
    double port[4]{};
    peach_layout::contentInsets(scroll, port, nullptr);
    double delta[2]{};
    for (int axis = 0; axis < 2; ++axis) {
      const double leading = port[axis ? 0 : 3];
      const double trailing = port[axis ? 2 : 1];
      const double extent = std::max(0.0, viewport[kWidth + axis] - leading - trailing);
      const auto inset = [&](int side) {
        const double value = sticky.inset[side];
        if (sticky.units[side] == YGUnitCalculated) {
          const auto* calculation = peach_layout::cssLengthCalculation(slot, value);
          return calculation ? double((*calculation)(extent)) : NAN;
        }
        return sticky.units[side] == YGUnitPercent ? value * extent * 0.01 : value;
      };
      const double start = inset(axis), end = inset(axis + 2);
      const double box = d[kWidth + axis];
      const double origin = viewport[kScrollX + axis] + leading;
      double low = origin + (std::isnan(start) ? 0 : start);
      double high = origin + extent - (std::isnan(end) ? 0 : end) - box;
      if (high < low) {
        if (!axis && peach_layout::rightToLeft(scroll)) low = high;
        else high = low;
      }
      if (!std::isnan(start)) delta[axis] = std::max(0.0, low - normal[axis]);
      if (!std::isnan(end)) delta[axis] = std::min(delta[axis], high - normal[axis]);
      double childEnd = containing[kWidth + axis];
      if (sticky.containing == scroll && isScrollContainer(core, scroll))
        childEnd = std::max(childEnd, scrollContentExtent(core, scroll, axis == 0));
      delta[axis] = std::clamp(delta[axis],
        std::min(0.0, insets[axis ? 0 : 3] - local[axis]),
        std::max(0.0, childEnd - insets[axis ? 2 : 1] - local[axis] - box));
    }
    presentSticky(core, slot, delta[0], delta[1]);
  }
}

void shiftScroll(peach_core* core, int slot, bool horizontal, double delta, double velocity) {
  if (!core->active->hostScroll) {
    core->active->input->shift(slot, delta, core->active->time);
    return;
  }
  core->active->scrollShifts[slot] += delta;
  const double* d = core->table->doubles(slot);
  scrolled(core, slot, d[kScrollX] + (horizontal ? delta : 0), d[kScrollY] + (horizontal ? 0 : delta),
           horizontal ? velocity : 0, horizontal ? 0 : velocity, core->active->time, PEACH_SCROLL_LAYOUT);
}

void programScroll(peach_core* core, int slot, double x, double y, bool allowOverflow) {
  const double* offset = core->table->doubles(slot) +
      (core->active->input->props(slot).horizontal ? kScrollX : kScrollY);
  const double before = *offset;
  core->active->input->scroll_to(slot, x, y, allowOverflow, core->active->time);
  // a platform's list or ScrollView keeps its own offset and follows only the shift
  if (core->active->hostScroll && core->table->slot(slot).kind == PEACH_NODE_SCROLL && *offset != before)
    core->active->scrollShifts[slot] += *offset - before;
}

static bool anchorExcluded(peach_core* core, int slot, int scroll) {
  using namespace peach_core_style;
  const auto& style = core->cold[slot].layout();
  const auto position = cssPosition(core, slot);
  if (position == PEACH_ENUM_position_absolute) {
    int parent = core->table->integers(slot)[kParent];
    for (; parent >= 0 && parent != scroll; parent = core->table->integers(parent)[kParent])
      if (cssAbsoluteContainingBlock(parent, cssPosition(core, parent))) break;
    if (parent == scroll && !cssAbsoluteContainingBlock(scroll, cssPosition(core, scroll)))
      return true;
  }
  return position == PEACH_ENUM_position_fixed || position == PEACH_ENUM_position_sticky ||
    (style.unit[k_display] && style.value[k_display] == PEACH_ENUM_display_none) ||
    !cssStyleScrollPresentation(core, slot).overflowAnchor;
}

static int selectLayoutAnchor(peach_core* core, int parent, int scroll, const peach_core_scene::Txn* txn,
                              const std::array<double, 4>& region, double x, double y) {
  using namespace peach_core_style;
  for (int slot = core->table->integers(parent)[kFirstChild]; slot >= 0;
       slot = core->table->integers(slot)[kNextSibling]) {
    if (core->table->slot(slot).kind == PEACH_NODE_TEXT || core->cold[slot].listRow ||
        anchorExcluded(core, slot, scroll)) continue;
    const auto* d = core->table->doubles(slot);
    const auto& style = core->cold[slot].layout();
    const auto* i = core->table->integers(slot);
    const bool contents = i[kFlags] & kDisplayContents;
    const bool inlineBox = style.unit[k_display] && style.value[k_display] == PEACH_ENUM_display_inline;
    const double left = x + d[kX], top = y + d[kY];
    const double right = left + d[kWidth], bottom = top + d[kHeight];
    const bool visible = left < region[2] && right > region[0] && top < region[3] && bottom > region[1];
    if (!(visible || contents || inlineBox)) continue;
    // as in a browser, a node the commit moves or removes cannot hold the view
    if (txn && txn->relinks(core->table->handle(slot))) continue;
    const bool eligible = visible && !contents && !inlineBox && right > left && bottom > top;
    if (eligible && left >= region[0] && top >= region[1] && right <= region[2] && bottom <= region[3])
      return slot;
    if (!isScrollContainer(core, slot))
      if (const int child = selectLayoutAnchor(core, slot, scroll, txn, region, left, top); child >= 0)
        return child;
    if (eligible) return slot;
  }
  return -1;
}

static uint64_t anchorStyle(peach_core* core, int slot, int scroll) {
  using namespace peach_core_style;
  uint64_t hash = 14695981039346656037ull;
  const auto mix = [&](uint64_t value) { hash = (hash ^ value) * 1099511628211ull; };
  for (int at = slot; at >= 0; at = core->table->integers(at)[kParent]) {
    const auto& layout = core->cold[at].layout();
    mix(core->table->handle(at));
    // css scroll anchoring suppression properties on the path to the scroller.
    for (int field = k_width; field <= k_insetBlockEnd; ++field)
      if (layout.unit[field]) {
        mix(field);
        mix(layout.unit[field]);
        mix(std::bit_cast<uint32_t>(layout.value[field]));
      }
    if (core->cold[at].hasTransform) {
      const auto* transform = transformStyleMatrix(core, at);
      for (int field = 0; field < 9; ++field) mix(std::bit_cast<uint64_t>(transform[field]));
    }
    if (at == scroll) break;
  }
  return hash;
}

static bool hasScrollViewport(const double* bounds) {
  return bounds[kWidth] > 0 && bounds[kHeight] > 0;
}

static void captureLayoutAnchor(peach_core* core, int scroll, bool oneScroll, const peach_core_scene::Txn* txn = nullptr) {
  const auto* d = core->table->doubles(scroll);
  if (!hasScrollViewport(d)) return;
  const auto& props = core->active->input->props(scroll);
  const bool horizontal = oneScroll && props.horizontal;
  const int axis = horizontal ? 0 : 1;
  const double leadingInset = horizontal ? props.adjusted_inset_left : props.adjusted_inset_top;
  if (d[kScrollX + axis] <= -leadingInset ||
      !cssStyleScrollPresentation(core, scroll).overflowAnchor) return;
  std::array<double, 4> region{
    d[kScrollX] + d[kBorderWidths + 3], d[kScrollY] + d[kBorderWidths],
    d[kScrollX] + d[kWidth] - d[kBorderWidths + 1],
    d[kScrollY] + d[kHeight] - d[kBorderWidths + 2],
  };
  const auto padding = cssScrollPadding(core, scroll, d[kWidth], d[kHeight]);
  region[0] += padding[3];
  region[1] += padding[0];
  region[2] -= padding[1];
  region[3] -= padding[2];
  const int slot = selectLayoutAnchor(core, scroll, scroll, txn, region, 0, 0);
  if (slot < 0) return;
  double origin = 0;
  for (int at = slot; at != scroll; at = core->table->integers(at)[kParent])
    origin += core->table->doubles(at)[kX + axis];
  core->active->layoutScrollAnchors.emplace(scroll, LayoutScrollAnchor{
    core->table->handle(slot), origin, anchorStyle(core, slot, scroll), horizontal});
}

static double layoutAnchorDelta(peach_core* core, int scroll, const LayoutScrollAnchor& anchor) {
  if (!hasScrollViewport(core->table->doubles(scroll)) ||
      !cssStyleScrollPresentation(core, scroll).overflowAnchor) return 0;
  const int slot = slotOf(core, anchor.node);
  const int coordinate = anchor.horizontal ? kX : kY;
  double origin = 0;
  int at = slot;
  for (; at >= 0 && at != scroll; at = core->table->integers(at)[kParent]) {
    if (anchorExcluded(core, at, scroll)) return 0;
    origin += core->table->doubles(at)[coordinate];
  }
  return at == scroll && anchorStyle(core, slot, scroll) == anchor.style ? origin - anchor.origin : 0;
}

static void captureExplicitAnchor(peach_core* core, int scroll, ScrollAnchor& anchor) {
  anchor.child = 0;
  const auto* viewport = core->table->doubles(scroll);
  if (!hasScrollViewport(viewport)) return;
  const int content = slotOf(core, anchor.content);
  if (content < 0 || core->table->integers(content)[kParent] != scroll) return;
  const bool horizontal = core->active->input->props(scroll).horizontal;
  const int origin = horizontal ? kX : kY;
  const int extent = horizontal ? kWidth : kHeight;
  const double offset = viewport[horizontal ? kScrollX : kScrollY] -
                        core->table->doubles(content)[origin];
  uint32_t index = 0;
  for (int child = core->table->integers(content)[kFirstChild]; child >= 0;
       child = core->table->integers(child)[kNextSibling], ++index) {
    if (index < anchor.minIndex) continue;
    const double* box = core->table->doubles(child);
    if (box[origin] + box[extent] <= offset &&
        core->table->integers(child)[kNextSibling] >= 0) continue;
    anchor.child = core->table->handle(child);
    anchor.origin = box[origin];
    break;
  }
}

void captureScrollAnchors(peach_core* core, const peach_core_scene::Txn* txn) {
  core->active->layoutScrollAnchors.clear();
  if (core->active->hostCssScroll && core->active->device.personality == PEACH_PERSONALITY_IOS) {
    for (const auto& css : core->active->cssScrolls)
      if (css.programAxes & 2) captureLayoutAnchor(core, css.slot, false, txn);
    for (int slot : core->active->nativeScrollNodes)
      if (cssStyleScrollPresentation(core, slot).oneScroll && !core->active->scrollAnchors.contains(slot))
        captureLayoutAnchor(core, slot, true, txn);
  }
  for (auto& [scroll, anchor] : core->active->scrollAnchors)
    captureExplicitAnchor(core, scroll, anchor);
}

void captureScrollAnchors(peach_core* core, std::span<const peach_layout::NativeFrame> frames,
                          std::unordered_set<int>& visited) {
  auto& surface = *core->active;
  const bool automatic = surface.hostCssScroll && surface.device.personality == PEACH_PERSONALITY_IOS;
  if (!automatic && surface.scrollAnchors.empty()) return;
  for (const auto& frame : frames) {
    if (!frame.moved) continue;
    for (int at = frame.slot; at >= 0 && visited.insert(at).second;
         at = core->table->integers(at)[kParent]) {
      if (const auto explicitAnchor = surface.scrollAnchors.find(at);
          explicitAnchor != surface.scrollAnchors.end()) {
        captureExplicitAnchor(core, at, explicitAnchor->second);
      } else if (automatic && core->table->slot(at).kind == PEACH_NODE_SCROLL &&
                 cssStyleScrollPresentation(core, at).oneScroll) {
        captureLayoutAnchor(core, at, true);
      } else if (automatic) {
        const auto* css = cssScrollFor(core, at);
        if (css && (css->programAxes & 2)) captureLayoutAnchor(core, at, false);
      }
    }
  }
}

void restoreScrollAnchors(peach_core* core) {
  auto& anchors = core->active->layoutScrollAnchors;
  for (const auto& [scroll, anchor] : anchors) {
    if (core->table->slot(scroll).kind != PEACH_NODE_SCROLL) continue;
    const double delta = layoutAnchorDelta(core, scroll, anchor);
    if (delta != 0) {
      const auto range = core->active->input->scroll_range(scroll, anchor.horizontal);
      const double offset = core->table->doubles(scroll)[anchor.horizontal ? kScrollX : kScrollY];
      const double adjustment = std::clamp(offset + delta, range.min, range.max) - offset;
      if (adjustment != 0) shiftScroll(core, scroll, anchor.horizontal, adjustment, 0);
    }
  }
  anchors.clear();
  for (auto& [scroll, anchor] : core->active->scrollAnchors) {
    if (!anchor.child) continue;
    const int child = slotOf(core, std::exchange(anchor.child, PEACH_NODE_NONE));
    const int content = slotOf(core, anchor.content);
    if (child < 0 || content < 0 || !hasScrollViewport(core->table->doubles(scroll)) ||
        core->table->integers(child)[kParent] != content ||
        core->table->integers(content)[kParent] != scroll) continue;
    const bool horizontal = core->active->input->props(scroll).horizontal;
    const double delta = core->table->doubles(child)[horizontal ? kX : kY] - anchor.origin;
    if (std::abs(delta) > 0.5) shiftScroll(core, scroll, horizontal, delta, 0);
  }
}
}  // namespace peach_core_impl

extern "C" peach_status peach_mount_scroll_anchor(peach_core* core, peach_node scroll,
                                                   peach_node content, uint32_t min_index,
                                                   double autoscroll_to_top_threshold) {
  const peach_core_impl::SurfaceScope scope(core, scroll);
  const int slot = scrollSlot(core, scroll);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (core->active->transaction) return PEACH_E_STATE;
  if (!content) {
    core->active->scrollAnchors.erase(slot);
    return PEACH_OK;
  }
  const int content_slot = slotOf(core, content);
  if (content_slot < 0 || core->table->integers(content_slot)[kParent] != slot)
    return PEACH_E_INVALID;
  core->active->scrollAnchors[slot] = {content, min_index, autoscroll_to_top_threshold};
  return PEACH_OK;
}

static bool mountsScrollView(peach_core* core, int slot) {
  return core->table->slot(slot).kind == PEACH_NODE_SCROLL ||
      (core->active->hostCssScroll && isScrollContainer(core, slot));
}

extern "C" peach_status peach_scroll_host(peach_core* core, peach_surface surface, peach_scroll_host_kind kind) {
  const SurfaceScope scope(core, surface);
  if (!scope || (kind != PEACH_SCROLL_HOST_REACT_NATIVE && kind != PEACH_SCROLL_HOST_PLATFORM))
    return PEACH_E_INVALID;
  core->active->hostScroll = true;
  core->active->hostCssScroll = kind == PEACH_SCROLL_HOST_PLATFORM;
  core->active->input->reset();
  return PEACH_OK;
}
extern "C" peach_status peach_scroll_report(peach_core* core, peach_surface surface, peach_node node,
                                            peach_scroll_phase phase, double x, double y,
                                            double velocity_x, double velocity_y, double time_ms,
                                            peach_scroll_source source) {
  return reportHostScroll(core, surface, node, phase, x, y, velocity_x, velocity_y, time_ms, source, nullptr);
}

peach_status peach_core_impl::reportHostScroll(peach_core* core, peach_surface surface, peach_node node,
                                             peach_scroll_phase phase, double x, double y,
                                             double velocity_x, double velocity_y, double time_ms,
                                             peach_scroll_source source, peach_event* deferredMove,
                                             const HostScrollProjection* projection) {
  const SurfaceScope scope(core, surface);
  if (!scope || !core->active->hostScroll || phase > PEACH_SCROLL_TO_TOP ||
      source < PEACH_SCROLL_PROGRAMMATIC || source > PEACH_SCROLL_LAYOUT ||
      !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(velocity_x) || !std::isfinite(velocity_y) ||
      !std::isfinite(time_ms))
    return PEACH_E_INVALID;
  const int slot = surfaceSlot(core, node);
  if (slot < 0 || !mountsScrollView(core, slot)) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  if (phase != PEACH_SCROLL_MOVED) listsScrollPhase(core, slot, phase, velocity_x, velocity_y);
  if (phase != PEACH_SCROLL_MOVED && phase != PEACH_SCROLL_TO_TOP)
    if (auto* css = cssScrollFor(core, slot))
      css->hostMoving = phase == PEACH_SCROLL_DRAG_BEGAN || phase == PEACH_SCROLL_MOMENTUM_BEGAN;
  if (phase == PEACH_SCROLL_DRAG_BEGAN && core->active->device.personality == PEACH_PERSONALITY_IOS) {
    core->active->input->cancel_scroll_touches(slot, time_ms);
#ifndef PEACH_NO_CSS_CASCADE
    const auto owner = core->active->cssPressOwner;
    bool cancelHighlight = false;
    std::erase_if(core->active->cssPressPending, [&](const auto& press) {
      int hit = surfaceSlot(core, press.hit);
      while (hit >= 0 && hit != slot) hit = core->table->integers(hit)[kParent];
      if (hit != slot) return false;
      cancelHighlight |= press.pointer == owner;
      return true;
    });
    if (cancelHighlight) peach_mount_input_highlight(core, surface, owner, false);
#endif
  }
  const std::array<double, 2> reportedOffset{x, y};
  auto projected = reportedOffset;
  if (projection) {
    const auto correction = core->active->scrollShifts.find(slot);
    const int axis = core->active->input->props(slot).horizontal ? 0 : 1;
    // uikit can report the previous coordinate space until the new layout mounts.
    projected[axis] += (correction == core->active->scrollShifts.end() ? 0 : correction->second) -
        projection->appliedShift[axis];
  }
  const double* d = core->table->doubles(slot);
  if (d[kScrollX] != projected[0] || d[kScrollY] != projected[1]) {
    scrolled(core, slot, projected[0], projected[1], velocity_x, velocity_y, time_ms,
        source, true, deferredMove, &reportedOffset);
    const auto status = valuesScrolled(core, node, time_ms);
    if (status != PEACH_OK) return status;
  } else if (projection && projection->rawMoved) {
    reportScrollMove(core, slot, x, y, velocity_x, velocity_y, time_ms, source, deferredMove);
  }
  if (phase == PEACH_SCROLL_MOVED || !(core->cold[slot].observe & PEACH_CLOSURE_SCROLL)) return PEACH_OK;
  peach_event value{PEACH_EVENT_SCROLL, surface, node, time_ms};
  value.data.scroll = {x, y, velocity_x, velocity_y, phase, source};
  event(core, value);
  return PEACH_OK;
}

void peach_core_impl::publishHostScrollMove(peach_core* core, const peach_event& move) {
  const SurfaceScope scope(core, move.surface);
  if (!scope || core->active->transaction) return;
  const int slot = surfaceSlot(core, move.node);
  if (slot >= 0 && (core->cold[slot].observe & PEACH_CLOSURE_SCROLL)) event(core, move);
}

extern "C" size_t peach_scroll_nodes(peach_core* core, peach_surface surface, double* out, size_t capacity) {
  const SurfaceScope scope(core, surface);
  if (!scope) return 0;
  settleLayout(core);
  std::vector<double> values;
  size_t size = 0;
  const auto visit = [&](auto& self, int slot, double parent) -> void {
    if (mountsScrollView(core, slot)) {
      const peach_node node = core->table->handle(slot);
      scrollNodeValues(core, slot, double(node), values);
      values[peach_composite::kScrollParentNodeId] = parent;
      if (size + 1 + values.size() <= capacity) {
        out[size] = double(values.size());
        std::copy(values.begin(), values.end(), out + size + 1);
      }
      size += 1 + values.size();
      parent = double(node);
    }
    for (int child = core->table->integers(slot)[kFirstChild]; child >= 0;
         child = core->table->integers(child)[kNextSibling])
      self(self, child, parent);
  };
  const int root = slotOf(core, core->active->root);
  if (root >= 0) visit(visit, root, -1);
  return size;
}

extern "C" peach_status peach_scroll_owner(peach_core* core, peach_node node, peach_node stop, peach_node* scroll, uint32_t* depth) {
  if (!core || !scroll || !depth) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  if (!scope) return PEACH_E_STALE_HANDLE;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  *scroll = 0;
  *depth = 0;
  const int root = slotOf(core, stop ? stop : core->active->root);
  if (root < 0) return PEACH_E_STALE_HANDLE;
  uint32_t below = 0;
  for (int at = slot; at >= 0 && at != root;) {
    const auto* i = core->table->integers(at);
    if (at == slot || !(i[kFlags] & kDisplayContents)) ++below;
    const int parent = i[kParent];
    at = parent;
    if (parent < 0 || !mountsScrollView(core, parent)) continue;
    *scroll = core->table->handle(parent);
    *depth = below;
    return PEACH_OK;
  }
  return PEACH_OK;
}
