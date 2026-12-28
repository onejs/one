#include "block_layout.h"

#include <algorithm>
#include <array>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace peach_block {
namespace {

// a float's margin box, and its shape-outside area when it has one
struct FloatRect {
  double left, top, right, bottom;
  unsigned side;
  int32_t area = -1;
  bool initialLetter = false;
};
struct FloatSpace {
  std::vector<FloatRect> boxes;
  std::vector<FloatArea> areas;
  double lastTop = -INFINITY;
  double clearance(unsigned sides, unsigned initialSides = 0) const {
    double bottom = -INFINITY;
    for (const auto& box : boxes)
      if (box.side & (box.initialLetter ? initialSides : sides)) bottom = std::max(bottom, box.bottom);
    return bottom;
  }
  // shapes narrows line boxes by float areas (css shapes 1 section 3); other
  // floats and formatting contexts avoid margin boxes. shaped reports a float
  // area narrowing the opportunity
  FloatRect opportunity(double left, double right, double top, double height, bool shapes = false,
                        bool* shaped = nullptr) const {
    FloatRect out{left, top, right, INFINITY, 0};
    for (const auto& box : boxes) {
      if (box.top >= top + height || box.bottom <= top || box.bottom <= box.top || box.right <= box.left) continue;
      double start = box.left, end = box.right;
      if (kInlineLayout && shapes && box.area >= 0) {
        if (!areas[box.area].excluded(top, top + height, start, end)) continue;
        // blink's layout unit truncates the area's float extent
        start = std::clamp(std::trunc(start * 64) / 64, box.left, box.right);
        end = std::clamp(std::trunc(end * 64) / 64, box.left, box.right);
        if (shaped) *shaped = true;
      }
      if (box.side == 1) out.left = std::max(out.left, end);
      else out.right = std::min(out.right, start);
      out.bottom = std::min(out.bottom, box.bottom);
    }
    return out;
  }
  FloatRect place(double left, double right, double top, double width, double height,
                  unsigned side, unsigned clear, bool initialLetter = false) {
    if (!initialLetter) top = std::max({top, lastTop, clearance(clear, side)});
    const double band = initialLetter ? std::max(1.0 / 64, height) : 1.0 / 64;
    for (;;) {
      FloatRect room = opportunity(left, right, top, band);
      if (std::max(0.0, room.right - room.left) >= width || !std::isfinite(room.bottom)) {
        const double x = side == 1 ? room.left : std::max(room.left, room.right) - width;
        FloatRect box{x, top, x + std::max(0.0, width), top + std::max(0.0, height), side};
        box.initialLetter = initialLetter;
        boxes.push_back(box);
        if (!initialLetter) lastTop = top;
        return box;
      }
      top = room.bottom;
    }
  }
};

// a length against a base, NaN when it is auto or a percentage of an
// indefinite base, truncated to blink's layout unit
double resolve(Length length, double base) {
  return std::trunc(length.resolve(base) * 64) / 64;
}
double orZero(double value) { return std::isnan(value) ? 0 : value; }

// adjoining margins collapse to the largest positive plus the most negative
struct Margin {
  double positive = 0;
  double negative = 0;
  void add(double value) {
    if (value > 0) positive = std::max(positive, value);
    else negative = std::min(negative, value);
  }
  void add(const Margin& other) {
    positive = std::max(positive, other.positive);
    negative = std::min(negative, other.negative);
  }
  double value() const { return positive + negative; }
};

struct Edges {
  double top, right, bottom, left;
};

Edges padding(const Style& s, double base) {
  return {orZero(resolve(s.padding[kTop], base)), orZero(resolve(s.padding[kRight], base)),
          orZero(resolve(s.padding[kBottom], base)), orZero(resolve(s.padding[kLeft], base))};
}

// percentages of the containing block's width, for vertical margins too
Edges margins(const Style& s, double base) {
  return {orZero(resolve(s.margin[kTop], base)), orZero(resolve(s.margin[kRight], base)),
          orZero(resolve(s.margin[kBottom], base)), orZero(resolve(s.margin[kLeft], base))};
}

InlineItem inlineEdge(const Style& style, int32_t node, double width, bool rtl, bool closing) {
  const auto side = rtl != closing ? kRight : kLeft;
  InlineItem item{closing ? InlineItem::kClose : InlineItem::kOpen, false, 0, node};
  item.margin = orZero(resolve(style.margin[side], width));
  item.inner = orZero(resolve(style.padding[side], width)) + style.border[side];
  return item;
}

// gives the float just placed its shape-outside area, resolved against the
// containing block's width as its margins are
void attachShape(Tree& tree, int32_t node, FloatSpace& floats, const Style& s, double containing) {
  if (!kInlineLayout || !s.shape) return;
  FloatRect& box = floats.boxes.back();
  const Edges m = margins(s, containing), p = padding(s, containing);
  double rx[4]{}, ry[4]{};
  if (s.shape->type == 'b')
    tree.cornerRadii(node, box.right - box.left - m.left - m.right, box.bottom - box.top - m.top - m.bottom, rx, ry);
  const BoxEdges border{m.top + s.border[kTop], m.right + s.border[kRight], m.bottom + s.border[kBottom],
                        m.left + s.border[kLeft]};
  const BoxEdges insets[3]{{m.top, m.right, m.bottom, m.left}, border,
      {border.top + p.top, border.right + p.right, border.bottom + p.bottom, border.left + p.left}};
  box.area = static_cast<int32_t>(floats.areas.size());
  floats.areas.push_back(resolveFloatArea(*s.shape, std::max(0.0, orZero(resolve(s.shapeMargin, containing))),
                                          box.left, box.top, box.right, box.bottom, insets, rx, ry));
}

void distributeAutoMargins(const Style& s, Edges& m, double room) {
  const bool autoLeft = s.margin[kLeft].unit == kAuto;
  const bool autoRight = s.margin[kRight].unit == kAuto;
  room = std::max(0.0, room);
  if (autoLeft) m.left = autoRight ? room / 2 : room;
  if (autoRight) m.right = autoLeft ? room / 2 : room;
}

bool tableContainer(const Style& s) {
  return s.table.role == kTable || s.table.role == kInlineTable;
}

bool startsContext(const Style& s) { return s.independent || s.sizeContainment || s.floatSide || s.display == kInlineBlock || s.display == kAtomic ||
      s.position == kAbsolute; }

// an absolutely positioned box waiting for its containing block: its static
// position and its parent's origin, both in the current box's border box.
// a flex box waits for the ones it holds, at its own origin
struct Pending {
  int32_t node;
  double staticX;
  double staticY;
  double parentX;
  double parentY;
  bool staticRight = false;
  bool holder = false;
};

struct Laid {
  double width;
  double height;
  Margin top;
  Margin bottom;
  // the top and bottom margins adjoin, so the box's margins collapse through it
  bool through;
  // its last line box's baseline below its border box top, NaN without one
  double baseline = NAN;
  double firstBaseline = NAN;
};

bool inlineLevel(const Style& s) {
  return kInlineLayout && (s.display == kInline || s.display == kInlineBlock || s.display == kText);
}

// a block-level box inside an inline box, which splits the inline formatting
// context before item at (css 2 9.2.1.1)
struct Split {
  size_t at;
  int32_t node;
  int32_t parent;
};

struct InitialLetterBox {
  double indent, rise, offset, bottom, lineHeight, baseline;
};

// a run of inline-level children: the inline formatting contexts of the
// anonymous block boxes around its splits
struct Run {
  struct AnonymousTable { int32_t container; std::vector<int32_t> children; };
  struct Atomic { Laid laid; std::vector<Pending> inner; };
  std::vector<InlineItem> items;
  // the item index of each item's enclosing open item, -1 for the container
  std::vector<int32_t> parents;
  // an atomic item's box and the absolutely positioned boxes waiting on it
  std::vector<Atomic> atomics;
  // absolutely positioned boxes in the run, their enclosing open items, the
  // item position each sits at and its static top in the flowing box
  std::vector<int32_t> absolutes;
  std::vector<int32_t> absoluteParents;
  std::vector<size_t> absoluteAt;
  std::vector<double> absoluteTop;
  std::vector<double> absoluteLeft;
  std::vector<Split> splits;
  std::vector<AnonymousTable> tables;
  int32_t initialLetterContainer = -1;
  InitialLetterBox initialLetter{};
  size_t initialLetterItem = SIZE_MAX;
};

// a block-level box stacked in the flow, at its border box origin in the
// flowing box's border box
struct Stacked {
  double x = 0;
  double y = 0;
  Laid laid{};
  std::vector<Pending> inner;
};

// the open items around position at of a run, outermost first
std::vector<int32_t> openAt(const Run& run, size_t at) {
  std::vector<int32_t> open;
  for (size_t index = 0; index < at; ++index) {
    if (run.items[index].kind == InlineItem::kOpen) open.push_back(static_cast<int32_t>(index));
    if (run.items[index].kind == InlineItem::kClose && !open.empty()) open.pop_back();
  }
  return open;
}

// the items of [from, to), wrapped in edgeless open and close items for the
// boxes the splits around it leave open. global maps each to its run item, -1
// for closes
void segment(const Run& run, size_t from, size_t to, std::vector<InlineItem>& items,
             std::vector<int32_t>& global) {
  for (const int32_t open : openAt(run, from)) {
    InlineItem edge = run.items[open];
    edge.margin = edge.inner = 0;
    edge.continuation = true;
    items.push_back(edge);
    global.push_back(open);
  }
  for (size_t index = from; index < to; ++index) {
    items.push_back(run.items[index]);
    global.push_back(run.items[index].kind == InlineItem::kClose ? -1 : static_cast<int32_t>(index));
  }
  const std::vector<int32_t> open = openAt(run, to);
  for (auto it = open.rbegin(); it != open.rend(); ++it) {
    InlineItem edge = run.items[*it];
    edge.kind = InlineItem::kClose;
    edge.margin = edge.inner = 0;
    items.push_back(edge);
    global.push_back(-1);
  }
}

class Exclusions final : public LineSpace {
 public:
  Exclusions(FloatSpace& floats, Tree& tree, const std::vector<InlineItem>& items,
             std::vector<InlineRect>& rects, double left, double width, double top, bool rtl,
             const InitialLetterBox* initial)
      : floats_(floats), tree_(tree), items_(items), rects_(rects), saved_(rects),
        count_(floats.boxes.size()), lastTop_(floats.lastTop),
        left_(left), width_(width), top_(top), rtl_(rtl), initial_(initial),
        initialTop_(initial ? std::max(0.0, floats.clearance(0, 3) - top) + initial->rise : 0) {}
  double initialLineTop() const override { return initialTop_; }
  InlineRect available(double top, double height, double required) override {
    double y = top_ + (initial_ ? std::max(top, initialTop_) : top);
    for (;;) {
      bool shaped = false;
      const FloatRect room = floats_.opportunity(left_, left_ + width_, y,
                                                std::max(1.0 / 64, height), true, &shaped);
      const double width = std::max(0.0, room.right - room.left);
      // floats that overlap leave an empty line at the inline start's float edge
      const double x = rtl_ && room.right < room.left ? room.right : room.left;
      if (width >= required || !std::isfinite(room.bottom))
        return {x - left_, y - top_, width, height};
      // as blink, a line that misses beside a float area retries a pixel lower
      y = shaped ? std::min(room.bottom, y + 1) : room.bottom;
    }
  }
  double clearance(unsigned sides) const override {
    return floats_.clearance(sides, sides) - top_;
  }
  void resetLine() override {
    floats_.boxes.resize(count_);
    floats_.lastTop = lastTop_;
    rects_ = saved_;
  }
  void commitLine() override {
    count_ = floats_.boxes.size();
    lastTop_ = floats_.lastTop;
    saved_ = rects_;
  }
  void placeFloat(int32_t node, double top, double height, double prefix) override {
    size_t index = 0;
    while (index < items_.size() && items_[index].node != node) ++index;
    const InlineItem& item = items_[index];
    const Style& s = tree_.style(node);
    const size_t count = floats_.boxes.size();
    const double lastTop = floats_.lastTop;
    if (item.initialLetter) {
      const auto side = rtl_ ? 2u : 1u;
      const auto box = floats_.place(left_, left_ + width_, top_ + top - initial_->rise,
                                    item.width + initial_->indent, initial_->bottom, side, 0, true);
      const double capTop = box.top - top_;
      // a cap deferred by neighboring floats carries the first line with it.
      initialTop_ = capTop + initial_->rise;
      const double x = box.left - left_ + (rtl_ ? 0 : initial_->indent);
      rects_[index] = {x, capTop + initial_->offset, item.width, item.ascent};
      return;
    }
    const auto side = physicalFloatSide(s.floatSide, rtl_);
    const auto clear = physicalFloatSide(s.clear, rtl_);
    FloatRect box = floats_.place(left_, left_ + width_, top_ + top,
                                  item.width, item.ascent, side, clear);
    attachShape(tree_, node, floats_, s, width_);
    const FloatRect room = floats_.opportunity(left_, left_ + width_, top_ + top,
                                               std::max(1.0 / 64, height), true);
    if (prefix > std::max(0.0, room.right - room.left)) {
      floats_.boxes.resize(count);
      floats_.lastTop = lastTop;
      box = floats_.place(left_, left_ + width_, top_ + top + height,
                           item.width, item.ascent, side, clear);
      attachShape(tree_, node, floats_, s, width_);
    }
    rects_[index] = {box.left - left_, box.top - top_, item.width, item.ascent};
  }
 private:
  FloatSpace& floats_;
  Tree& tree_;
  const std::vector<InlineItem>& items_;
  std::vector<InlineRect>& rects_;
  std::vector<InlineRect> saved_;
  size_t count_;
  double lastTop_;
  double left_, width_, top_;
  bool rtl_;
  const InitialLetterBox* initial_;
  double initialTop_;
};

struct Origin { double x = 0, y = 0; };
struct FloatScope {
  FloatSpace& current;
  Origin& origin;
  double& floor;
  double savedFloor;
  FloatSpace saved;
  Origin savedOrigin;
  bool isolate;
  FloatScope(FloatSpace& space, Origin& offset, double& clearance, bool independent)
      : current(space), origin(offset), floor(clearance), savedFloor(clearance), savedOrigin(offset), isolate(independent) {
    if (isolate) { std::swap(current, saved); origin = {}; floor = -INFINITY; }
  }
  ~FloatScope() { if (isolate) { std::swap(current, saved); origin = savedOrigin; floor = savedFloor; } }
};

class Layout {
 public:
  explicit Layout(Tree& tree, int32_t root = -1) : tree_(tree), root_(root) {}

  // flow children of a container: display contents passes its own through
  void flowChildren(int32_t node, std::vector<int32_t>& out) {
    const int32_t count = tree_.childCount(node);
    for (int32_t index = 0; index < count; ++index) {
      const int32_t child = tree_.child(node, index);
      if (tree_.skipInMeasure(child)) continue;
      const Style& s = tree_.style(child);
      if (s.display == kNone) {
        tree_.place(child, 0, 0, 0, 0);
      } else if (s.display == kContents) {
        tree_.place(child, 0, 0, 0, 0);
        flowChildren(child, out);
      } else {
        out.push_back(child);
      }
    }
  }

  struct TableGrid;
  void tableWidths(int32_t node, double& min, double& max,
                   const std::vector<int32_t>* anonymous = nullptr);
  void measureTable(const TableGrid& grid, double& min, double& max);
  double tableContents(int32_t node, double width, double height, double left, double top,
                       std::vector<Pending>& pending, double& baseline,
                       const std::vector<int32_t>* anonymous = nullptr,
                       TableGrid* measured = nullptr, const Edges* insets = nullptr);
  Laid layoutTable(int32_t node, const Style& style, double cbWidth, double cbHeight,
                   double available, std::vector<Pending>& pending);
  std::vector<int32_t> tableRun(const std::vector<int32_t>& children, size_t& index);
  bool tableWhitespace(int32_t node) {
    auto* engine = tree_.inlineEngine();
    return engine && tree_.style(node).display == kText && engine->whitespaceOnly(node);
  }

  // lays out node's children in its content box at (left, top) of its border
  // box. collapse says whether the first and last children's margins may
  // collapse with the node's (it starts no context and has no border or
  // padding on that side); their margins then come back in top and bottom,
  // and through says whether every child collapsed through. baseline is the
  // last line box's baseline in the node's border box. returns the content
  // height, excluding a bottom margin that collapsed out
  double flow(int32_t node, double width, double height, double left, double top,
              bool collapseTop, bool collapseBottom, Margin& outTop, Margin& outBottom,
              bool& through, std::vector<Pending>& pending, double& baseline,
              double* firstBaseline = nullptr, bool needsLastBaseline = false,
              const std::vector<int32_t>* selectedChildren = nullptr) {
    const Style& container = tree_.style(node);
    if (!selectedChildren && tableContainer(container)) {
      through = false;
      const double used = tableContents(node, width, height, left, top, pending, baseline);
      if (firstBaseline) *firstBaseline = baseline;
      return used;
    }
    std::vector<int32_t> ownChildren;
    if (!selectedChildren) flowChildren(node, ownChildren);
    const auto& children = selectedChildren ? *selectedChildren : ownChildren;
    if (children.size() == 1 && tree_.style(children.front()).singleLinePlaceholder) {
      const int32_t child = children.front();
      const auto& style = tree_.style(child);
      const bool rtl = tree_.rightToLeft(node);
      std::vector<Pending> inner;
      const auto laid = layoutChild(child, style, width, height, inner, width, true, needsLastBaseline);
      const double offset = std::isfinite(height) ? (height - laid.height) / 2 : 0;
      placeChild(child, style, left, top + offset, laid, width, height, rtl, inner, pending);
      baseline = top + offset + laid.baseline;
      if (firstBaseline) *firstBaseline = top + offset + laid.firstBaseline;
      through = false;
      return laid.height;
    }
    if (children.size() == 1 && tree_.style(children.front()).sliderTrack) {
      const int32_t track = children.front();
      const auto& style = tree_.style(track);
      const bool rtl = tree_.rightToLeft(node);
      const Edges m = margins(style, width);
      std::vector<Pending> inner;
      const auto laid = layoutChild(track, style, width, height, inner, width, false, false);
      const double outer = laid.height + m.top + m.bottom;
      const double offset = m.top + (std::isfinite(height) ? (height - outer) / 2 : 0);
      placeChild(track, style, left + horizontalMargin(style, m, width, laid.width, rtl), top + offset, laid,
                 width, height, rtl, inner, pending);
      baseline = NAN;
      if (firstBaseline) *firstBaseline = NAN;
      through = false;
      return outer;
    }
    const int32_t marker = !children.empty() && tree_.style(children.front()).outsideMarker ? children.front() : -1;
    double markerBaseline;
    if (marker >= 0 && !firstBaseline) firstBaseline = &markerBaseline;
    FloatScope scope(floats_, origin_, clearFloor_, startsContext(container) || node == root_);
    FloatSpace& floats = floats_;
    const bool rtl = tree_.rightToLeft(node);
    double cursor = 0;
    Margin margin;
    bool atTop = true;
    bool firstLine = true;
    bool bottomBlocked = false;
    baseline = NAN;
    if (firstBaseline) *firstBaseline = NAN;
    std::vector<int32_t> runChildren;
    // stacks a block-level child after what came before, collapsing margins
    const auto stack = [&](int32_t child, const Style& s, Stacked& out, bool inlineSplit = false) {
      firstLine = false;
      const Edges m = margins(s, width);
      const Origin parent = origin_;
      const double parentFloor = clearFloor_;
      const double childFloor = std::max(parentFloor, floats.clearance(physicalFloatSide(s.clear, rtl), s.clear ? 3 : 0));
      const double floor = childFloor - parent.y - top;
      const auto position = [&](const Laid& laid) {
        Margin before = margin;
        before.add(laid.top);
        double y = atTop && collapseTop ? cursor : cursor + before.value();
        const bool hadClearance = !cleared_.empty() && cleared_.contains(child);
        if (y < floor || hadClearance ||
            (laid.through && s.clear && (inlineSplit ? cursor : 0) + before.value() < floor) ||
            (atTop && collapseTop && s.clear && y == floor)) {
          if (!hadClearance) cleared_.insert(child);
          y = std::max(y, floor);
        }
        return y;
      };
      const size_t count = floats.boxes.size();
      const double lastTop = floats.lastTop;
      FloatSpace estimate;
      const bool isolated = !startsContext(s);
      const bool trackEstimate = isolated && (count > 0 || estimateDepth_ > 0);
      bool cached = false;
      if (trackEstimate && !estimates_.empty()) {
        if (const auto found = estimates_.find(child); found != estimates_.end() &&
            found->second.width == width &&
            (found->second.height == height || (std::isnan(found->second.height) && std::isnan(height)))) {
          out.laid = found->second.laid;
          cached = true;
        }
      }
      const bool needsFirstBaseline = firstBaseline && std::isnan(*firstBaseline);
      if (isolated && !cached) {
        std::swap(floats, estimate);
        origin_ = {};
        clearFloor_ = -INFINITY;
      }
      if (!cached) {
        if (trackEstimate) ++estimateDepth_;
        out.laid = layoutChild(child, s, width, height, out.inner, NAN, needsFirstBaseline, needsLastBaseline);
        if (trackEstimate) --estimateDepth_;
      }
      if (isolated && !cached) {
        std::swap(floats, estimate);
        origin_ = parent;
        clearFloor_ = parentFloor;
        if (trackEstimate) estimates_.insert_or_assign(child, Estimate{width, height, out.laid});
      }
      out.x = left + horizontalMargin(s, m, width, out.laid.width, rtl);
      double y = position(out.laid);
      if (isolated && (count || cached)) {
        for (;;) {
          floats.boxes.resize(count);
          floats.lastTop = lastTop;
          out.inner.clear();
          origin_ = {parent.x + out.x, parent.y + top + y};
          clearFloor_ = childFloor;
          out.laid = layoutChild(child, s, width, height, out.inner, NAN, needsFirstBaseline, needsLastBaseline);
          origin_ = parent;
          clearFloor_ = parentFloor;
          const double next = position(out.laid);
          if (next == y) break;
          y = next;
        }
      } else if (isolated) {
        for (FloatRect box : estimate.boxes) {
          const double dx = parent.x + out.x, dy = parent.y + top + y;
          box.left += dx;
          box.right += dx;
          box.top += dy;
          box.bottom += dy;
          if (box.area >= 0) {
            FloatArea area = estimate.areas[box.area];
            area.offset(dx, dy);
            box.area = static_cast<int32_t>(floats.areas.size());
            floats.areas.push_back(std::move(area));
          }
          floats.boxes.push_back(box);
          if (!box.initialLetter) floats.lastTop = box.top;
        }
      }
      if (startsContext(s) && count) {
        const double cbLeft = parent.x + left;
        const double cbRight = cbLeft + width;
        double extent = 1.0 / 64;
        for (;;) {
          FloatRect room = floats.opportunity(cbLeft, cbRight,
              parent.y + top + y, extent);
          room.right = std::max(room.left, room.right);
          const bool affected = room.left != cbLeft || room.right != cbRight;
          const double edgeLeft = affected ? std::max(room.left, cbLeft + std::max(0.0, m.left))
              : cbLeft + m.left;
          const double edgeRight = affected ? std::min(room.right, cbRight - std::max(0.0, m.right))
              : cbRight - m.right;
          const double available = std::max(0.0, edgeRight - edgeLeft) + m.left + m.right;
          out.inner.clear();
          out.laid = layoutChild(child, s, width, height, out.inner, available, needsFirstBaseline, needsLastBaseline);
          out.x = edgeLeft - parent.x + horizontalMargin(s, m, available, out.laid.width, rtl) - m.left;
          const double nextExtent = std::max(1.0 / 64, out.laid.height);
          if (nextExtent > extent) { extent = nextExtent; continue; }
          if (!affected || (out.x + parent.x >= room.left &&
              out.x + parent.x + out.laid.width <= room.right)) break;
          y = room.bottom - parent.y - top;
          extent = 1.0 / 64;
          cleared_.insert(child);
        }
      }
      const Laid& laid = out.laid;
      const bool clearance = !cleared_.empty() && cleared_.contains(child);
      Margin before = margin;
      before.add(laid.top);
      if (clearance) {
        bottomBlocked = laid.through;
        cursor = y + laid.height;
        margin = laid.bottom;
        if (laid.through) {
          cursor = y - laid.top.value();
          margin.add(laid.top);
        }
        atTop = false;
      } else if (laid.through) {
        margin = before;
        margin.add(laid.bottom);
        if (atTop && collapseTop) { outTop.add(laid.top); outTop.add(laid.bottom); }
      } else {
        bottomBlocked = false;
        if (atTop && collapseTop) outTop.add(before);
        cursor = y + laid.height;
        margin = laid.bottom;
        atTop = false;
        if (!std::isnan(laid.baseline)) baseline = top + y + laid.baseline;
      }
      out.y = top + y;
      if (needsFirstBaseline) *firstBaseline = out.y + laid.firstBaseline;
    };
    // each anonymous block box has no margins, border or padding, and
    // collapses through when it has no line boxes (css 2 9.4.2)
    const auto flush = [&] {
      if (!kInlineLayout || runChildren.empty()) return;
      Run run;
      run.initialLetterContainer = firstLine ? node : -1;
      for (const int32_t child : runChildren) addInline(run, child, -1, width, height, false, rtl);
      runChildren.clear();
      const auto advanceLines = [&](const InlineLines& lines, double& y) {
        if (!lines.lines) return;
        firstLine = false;
        if (atTop && collapseTop) {
          outTop.add(margin);
          y = cursor;
        }
        cursor = y + lines.height;
        margin = {};
        atTop = false;
        baseline = top + y + lines.lastBaseline;
        if (firstBaseline && std::isnan(*firstBaseline))
          *firstBaseline = top + y + lines.firstBaseline;
      };
      if (!tree_.placing() && floats.boxes.empty() && run.splits.empty() && run.absolutes.empty() &&
          std::ranges::none_of(run.items, [](const InlineItem& item) {
            return item.kind == InlineItem::kAtomicInline || item.kind == InlineItem::kFloat;
          })) {
        InlineLines lines;
        double y = atTop && collapseTop ? cursor : cursor + margin.value();
        tree_.inlineEngine()->layout(node, run.items, width, firstLine, InlineLayout::Measure, lines, {});
        advanceLines(lines, y);
        return;
      }
      const auto mode = tree_.placing() ? InlineLayout::Place : InlineLayout::Geometry;
      // each item's fragments joined in the node's border box
      std::vector<InlineRect> rects(run.items.size());
      std::vector<size_t> elided;
      // an inline box's empty fragment counts only when it has no other, and
      // a box with neither sits where its last segment starts
      std::vector<InlineRect> empty(run.items.size());
      std::vector<InlineRect> phantom(run.items.size());
      std::vector<std::vector<InlineRect>> pieces(run.items.size());
      std::vector<double> lastTop(run.items.size(), NAN);
      std::vector<Stacked> blocks(run.splits.size());
      double runTop = NAN;
      size_t from = 0;
      double splitTop = 0;
      bool splitClearance = false;
      uint64_t inkRevision = 0;
      for (size_t index = 0; index <= run.splits.size(); ++index) {
        const size_t to = index < run.splits.size() ? run.splits[index].at : run.items.size();
        std::vector<InlineItem> segmentItems;
        std::vector<int32_t> segmentToRun;
        if (!run.splits.empty()) segment(run, from, to, segmentItems, segmentToRun);
        const auto& items = run.splits.empty() ? run.items : segmentItems;
        const auto globalIndex = [&](size_t item) -> int32_t {
          if (!run.splits.empty()) return segmentToRun[item];
          return items[item].kind == InlineItem::kClose ? -1 : static_cast<int32_t>(item);
        };
        std::vector<size_t> cursors, absolutes;
        const size_t prefix = openAt(run, from).size();
        for (size_t abs = 0; abs < run.absolutes.size(); ++abs) {
          const size_t at = run.absoluteAt[abs];
          if (!std::isnan(run.absoluteTop[abs]) || at < from || at > to) continue;
          absolutes.push_back(abs);
          cursors.push_back(prefix + at - from);
        }
        InlineLines lines;
        double y = atTop && collapseTop ? cursor : cursor + margin.value();
        const bool placesFloats = std::ranges::any_of(items, [](const InlineItem& item) {
          return item.kind == InlineItem::kFloat;
        });
        std::vector<InlineRect> floatRects(placesFloats ? items.size() : 0);
        const bool hasInitial = run.initialLetterItem >= from && run.initialLetterItem < to;
        Exclusions space(floats, tree_, items, floatRects, origin_.x + left, width,
                          origin_.y + top + y, rtl, hasInitial ? &run.initialLetter : nullptr);
        const bool hasFloats = !floats.boxes.empty() || placesFloats;
        // lines below and above every float lay out as they do without floats,
        // so a context the floats miss keeps its float-free layout
        bool laid = false;
        if (hasFloats && cursors.empty() && std::none_of(items.begin(), items.end(),
              [](const InlineItem& item) { return item.kind == InlineItem::kFloat || item.clear; })) {
          tree_.inlineEngine()->layout(node, items, width, firstLine, mode, lines, cursors);
          // empty lines still sit at a float's edge, so they take a minimal band
          const double contextTop = origin_.y + top + y, height = std::max(1.0 / 64, lines.height);
          laid = std::none_of(floats.boxes.begin(), floats.boxes.end(), [&](const FloatRect& box) {
            return box.bottom > box.top && box.right > box.left && box.top < contextTop + height &&
                box.bottom > contextTop;
          });
        }
        if (!laid)
          tree_.inlineEngine()->layout(node, items, width, firstLine && !hasInitial, mode, lines, cursors,
                                      hasFloats ? &space : nullptr);
        if (run.items.size() == 1 && run.splits.empty()) inkRevision = lines.inkRevision;
        for (size_t i = 0; i < items.size(); ++i) {
          if (items[i].kind != InlineItem::kFloat) continue;
          if (std::isnan(floatRects[i].width))
            space.placeFloat(items[i].node, items[i].initialLetter ? space.initialLineTop() : lines.height, 0, 0);
          lines.rects[i] = floatRects[i];
        }
        if (hasInitial && !lines.lines) {
          lines.lines = 1;
          lines.height = space.initialLineTop() + run.initialLetter.lineHeight;
          lines.firstBaseline = lines.lastBaseline = space.initialLineTop() + run.initialLetter.baseline;
        }
        advanceLines(lines, y);
        if (std::isnan(runTop)) runTop = top + y;
        for (size_t cursor = 0; cursor < absolutes.size(); ++cursor) {
          const size_t abs = absolutes[cursor];
          const Style& style = tree_.style(run.absolutes[abs]);
          const bool inLine = style.inlineStaticPosition || inlineLevel(style);
          run.absoluteLeft[abs] = left + (inLine ? lines.cursors[cursor].x : rtl ? width : 0);
          run.absoluteTop[abs] = top + y + (inLine ? lines.cursors[cursor].y
              : lines.cursors[cursor].precedingLineEnd);
        }
        for (size_t item = 0; item < items.size(); ++item) {
          const int32_t global = globalIndex(item);
          if (global < 0) continue;
          lastTop[global] = top + y;
          const InlineRect& r = lines.rects[item];
          if (std::isnan(r.width)) continue;
          if (std::binary_search(lines.phantom.begin(), lines.phantom.end(), item)) {
            phantom[global] = {left + r.x, top + y + r.y, 0, 0};
            continue;
          }
          // an inline box's fragment is its content area with its vertical
          // padding and border
          double above = 0, below = 0;
          if (items[item].kind == InlineItem::kOpen) {
            const Style& s = tree_.style(items[item].node);
            const Edges p = padding(s, width);
            above = p.top + s.border[kTop];
            below = p.bottom + s.border[kBottom];
          }
          join(r.width == 0 && items[item].kind == InlineItem::kOpen ? empty[global] : rects[global],
               left + r.x, left + r.x + r.width, top + y + r.y - above,
               top + y + r.y + r.height + below);
          for (const InlineRect& piece : lines.fragments[item])
            pieces[global].push_back({left + piece.x, top + y + piece.y - above, piece.width,
                                      piece.height + above + below});
        }
        for (size_t item : lines.elided) {
          const int32_t global = globalIndex(item);
          if (global >= 0) elided.push_back(global);
        }
        if (index < run.splits.size()) {
          Stacked& block = blocks[index];
          if (!index || run.splits[index - 1].at != to) {
            splitTop = top + cursor;
            splitClearance = false;
          }
          stack(run.splits[index].node, tree_.style(run.splits[index].node), block, true);
          const bool clearance = !cleared_.empty() && cleared_.contains(run.splits[index].node);
          splitClearance |= clearance;
          // a cleared anonymous wrapper has nonnegative height; its end margin may escape
          if (splitClearance && (index + 1 == run.splits.size() || run.splits[index + 1].at != to)) {
            if (bottomBlocked) {
              cursor = std::max(splitTop - top, cursor + margin.value());
              margin = {};
            } else cursor = std::max(splitTop - top, cursor);
          }
          const double bandTop = splitClearance ? splitTop : block.y;
          // each inline box around it spans the line at its border box,
          // unless it has no height
          if (block.y + block.laid.height > bandTop)
            for (const int32_t open : openAt(run, to))
              join(rects[open], left, left + width, bandTop, block.y + block.laid.height);
        }
        from = to;
      }
      for (size_t item = 0; item < rects.size(); ++item) {
        if (!std::isnan(rects[item].width)) continue;
        rects[item] = empty[item];
        if (std::isnan(rects[item].width)) rects[item] = phantom[item];
        if (std::isnan(rects[item].width) && run.items[item].kind == InlineItem::kOpen)
          rects[item] = {left, lastTop[item], 0, 0};
      }
      if (!run.splits.empty()) {
        // a split inline without box decorations takes its descendants' bounds
        for (size_t item = rects.size(); item-- > 0;) {
          const int32_t parent = run.parents[item];
          const InlineRect& rect = rects[item];
          if (parent < 0 || run.items[item].kind != InlineItem::kOpen || std::isnan(rect.width)) continue;
          const int32_t slot = run.items[parent].node;
          const Style& s = tree_.style(slot);
          if (s.position != kStatic || tree_.paintsInlineBox(slot)) continue;
          bool decorated = false;
          for (int side = 0; side < 4; ++side)
            decorated |= s.border[side] != 0 || orZero(resolve(s.margin[side], width)) != 0 ||
                         orZero(resolve(s.padding[side], width)) != 0;
          if (!decorated)
            join(rects[parent], rect.x, rect.x + rect.width, rect.y, rect.y + rect.height);
        }
      }
      placeRun(run, rects, pieces, blocks, elided, left, runTop, width, height, rtl, inkRevision, pending);
    };
    for (size_t index = marker >= 0 ? 1 : 0; index < children.size(); ++index) {
      const int32_t child = children[index];
      const Style& s = tree_.style(child);
      if (s.table.role >= kRowGroup && s.position != kAbsolute) {
        flush();
        const auto run = tableRun(children, index);
        double min, max;
        tableWidths(node, min, max, &run);
        const double used = std::clamp(width, min, max);
        const double y = atTop && collapseTop ? cursor : cursor + margin.value();
        if (atTop && collapseTop) outTop.add(margin);
        double tableBaseline;
        cursor = y + tableContents(node, used, NAN, left + (rtl ? width - used : 0), top + y,
                                  pending, tableBaseline, &run);
        if (!std::isnan(tableBaseline)) baseline = tableBaseline;
        if (firstBaseline && std::isnan(*firstBaseline)) *firstBaseline = tableBaseline;
        margin = {};
        atTop = firstLine = bottomBlocked = false;
        continue;
      }
      if (s.floatSide && s.position != kAbsolute) {
        if (kInlineLayout && !runChildren.empty()) {
          runChildren.push_back(child);
          continue;
        }
        std::vector<Pending> inner;
        const Laid laid = layoutInlineBlock(child, s, width, height, inner);
        const Edges m = margins(s, width);
        const double y = top + (atTop && collapseTop ? 0 : cursor + margin.value());
        const FloatRect box = floats.place(origin_.x + left, origin_.x + left + width, origin_.y + y,
            laid.width + m.left + m.right, laid.height + m.top + m.bottom,
            physicalFloatSide(s.floatSide, rtl), physicalFloatSide(s.clear, rtl));
        attachShape(tree_, child, floats, s, width);
        placeChild(child, s, box.left + m.left - origin_.x, box.top + m.top - origin_.y, laid,
                   width, height, rtl, inner, pending);
        continue;
      }
      if (inlineLevel(s) || (kInlineLayout && s.position == kAbsolute &&
          (s.inlineStaticPosition || !runChildren.empty()))) {
        runChildren.push_back(child);
        continue;
      }
      if (s.position == kAbsolute) {
        if (s.fixed) ++fixedCount_;
        const double y = atTop && collapseTop ? 0 : cursor + margin.value();
        pending.push_back({child, rtl ? left + width : left, top + y, 0, 0, rtl});
        continue;
      }
      flush();
      Stacked block;
      stack(child, s, block);
      placeChild(child, s, block.x, block.y, block.laid, width, height, rtl, block.inner, pending);
    }
    flush();
    if (marker >= 0) {
      const auto& style = tree_.style(marker);
      std::vector<Pending> inner;
      const auto laid = layoutInlineBlock(marker, style, width, height, inner);
      const double y = std::isfinite(*firstBaseline) && std::isfinite(laid.baseline) ?
          *firstBaseline - laid.baseline : top;
      placeChild(marker, style, rtl ? left + width : left - laid.width, y, laid, width, height, rtl, inner, pending);
    }
    const double floatBottom = floats.clearance(3, 3) - origin_.y - top;
    const bool containsFloats = startsContext(tree_.style(node)) || node == root_;
    const auto contain = [&](double value) { return containsFloats ? std::max(value, floatBottom) : value; };
    through = atTop;
    if (atTop && collapseTop) {
      // nothing separates the top from the bottom: what is left joins the top
      outBottom = margin;
      return 0;
    }
    if (collapseBottom && !bottomBlocked) {
      outBottom.add(margin);
      return contain(cursor);
    }
    return contain(cursor + margin.value());
  }

  // the containing block's direction determines which margin gives way (css 2 10.3.3)
  double horizontalMargin(const Style& s, Edges m, double width, double borderWidth, bool rtl) {
    distributeAutoMargins(s, m, width - borderWidth - m.left - m.right);
    return rtl ? width - borderWidth - m.right : m.left;
  }

  Size replacedContent(int32_t node, const Style& s, double cbWidth, double cbHeight) {
    const Edges p = padding(s, cbWidth);
    const double extraX = p.left + p.right + s.border[kLeft] + s.border[kRight];
    const double extraY = p.top + p.bottom + s.border[kTop] + s.border[kBottom];
    auto intrinsic = tree_.intrinsicSize(node);
    if (!std::isnan(s.containedSize.width)) {
      intrinsic.size.width = s.containedSize.width;
      if (!std::isnan(s.containedSize.height)) intrinsic.size.height = s.containedSize.height;
      intrinsic.ratio = 0;
    }
    const Size preferred{contentLength(s.width, s.contentBox, extraX, cbWidth),
                         contentLength(s.height, s.contentBox, extraY, cbHeight)};
    if (intrinsic.ratio > 0 && intrinsic.size.width == 0 && intrinsic.size.height == 0 &&
        std::isnan(preferred.width) && std::isnan(preferred.height) && std::isfinite(cbWidth)) {
      const Edges m = margins(s, cbWidth);
      intrinsic.size.width = std::max(0.0, cbWidth - extraX - m.left - m.right);
      intrinsic.size.height = intrinsic.size.width / intrinsic.ratio;
    }
    const Size minimum{orZero(contentLength(s.minWidth, s.contentBox, extraX, cbWidth)),
                       orZero(contentLength(s.minHeight, s.contentBox, extraY, cbHeight))};
    const auto size = resolveReplacedSize(intrinsic, preferred, minimum,
        {contentLength(s.maxWidth, s.contentBox, extraX, cbWidth),
         contentLength(s.maxHeight, s.contentBox, extraY, cbHeight)},
        s.aspectRatio > 0 ? s.aspectRatio : intrinsic.ratio > 0 ? 0 : s.replacedFallbackRatio,
        s.contentBox ? Size{0, 0} : Size{extraX, extraY});
    return {std::trunc(size.width * 64) / 64, std::trunc(size.height * 64) / 64};
  }

  Laid layoutReplaced(int32_t node, const Style& s, double cbWidth, double cbHeight) {
    const Size size = replacedContent(node, s, cbWidth, cbHeight);
    const Edges p = padding(s, cbWidth), m = margins(s, cbWidth);
    Laid laid{size.width + p.left + p.right + s.border[kLeft] + s.border[kRight],
        size.height + p.top + p.bottom + s.border[kTop] + s.border[kBottom], {}, {}, false};
    laid.top.add(m.top);
    laid.bottom.add(m.bottom);
    return laid;
  }

  // a block-level child's size in a containing block of width and height
  Laid layoutChild(int32_t node, const Style& s, double cbWidth, double cbHeight,
                   std::vector<Pending>& pending, double available,
                   bool needsFirstBaseline, bool needsLastBaseline) {
    if (s.replaced) return layoutReplaced(node, s, cbWidth, cbHeight);
    if (tableContainer(s)) return layoutTable(node, s, cbWidth, cbHeight, available, pending);
    const Edges m = margins(s, cbWidth);
    if (s.inlineAtomic) {
      Laid laid = layoutInlineBlock(node, s, cbWidth, cbHeight, pending);
      laid.firstBaseline = laid.baseline;
      laid.top.add(m.top);
      laid.bottom.add(m.bottom);
      return laid;
    }
    const bool canCache = estimateDepth_ == 0 && floats_.boxes.empty() && !std::isfinite(clearFloor_);
    const BlockChildInputs cacheInputs{
        cbWidth, cbHeight, available, tree_.rightToLeft(node), needsFirstBaseline, needsLastBaseline};
    if (canCache) {
      BlockChildResult cached{};
      if (tree_.blockChildRetained(node, cacheInputs, cached)) {
        return {cached.width, cached.height, {cached.topPositive, cached.topNegative},
                {cached.bottomPositive, cached.bottomNegative}, cached.through,
                cached.baseline, cached.firstBaseline};
      }
    }
    const size_t pendingBefore = pending.size();
    const size_t fixedBefore = fixedCount_;
    const auto saveCache = [&](const Laid& laid) {
      if (canCache && floats_.boxes.empty() && pending.size() == pendingBefore && fixedCount_ == fixedBefore) {
        tree_.rememberBlockChild(node, cacheInputs,
            {laid.width, laid.height, laid.top.positive, laid.top.negative,
             laid.bottom.positive, laid.bottom.negative, laid.through,
             laid.baseline, laid.firstBaseline});
      }
    };
    if (s.display == kAtomic) {
      const Edges p = padding(s, cbWidth);
      const double extra = p.left + p.right + s.border[kLeft] + s.border[kRight];
      const Edges b{s.border[kTop], s.border[kRight], s.border[kBottom], s.border[kLeft]};
      double firstBaseline = NAN;
      const double width = blockWidth(node, s, m, p, b, cbWidth, cbHeight, available) + extra;
      const Size size = tree_.layoutAtomic(node, width, cbWidth, cbHeight, NAN,
                                          needsFirstBaseline || needsLastBaseline ? &firstBaseline : nullptr);
      Laid laid{size.width, size.height, {}, {}, false, firstBaseline, firstBaseline};
      laid.top.add(m.top);
      laid.bottom.add(m.bottom);
      saveCache(laid);
      return laid;
    }
    const Edges p = padding(s, cbWidth);
    const Edges b{s.border[kTop], s.border[kRight], s.border[kBottom], s.border[kLeft]};
    const double contentWidth = blockWidth(node, s, m, p, b, cbWidth, cbHeight, available);
    const double specified = specifiedHeight(s, p, b, cbHeight);
    const bool ratioHeight = std::isnan(specified) && s.aspectRatio > 0;
    const double ownHeight = ratioHeight ? heightFromRatio(s, p, b, cbHeight, contentWidth) : specified;
    const bool context = startsContext(s);
    const bool collapseTop = !context && b.top == 0 && p.top == 0;
    // a percentage of an indefinite height behaves as auto
    const bool collapseBottom = !context && b.bottom == 0 && p.bottom == 0 && std::isnan(ownHeight);
    Margin top, bottom;
    bool through = false;
    double baseline, firstBaseline = NAN;
    const bool ownAbsolutes = canCache && (s.position != kStatic || s.fixedContainingBlock);
    std::vector<Pending> localPending;
    auto& flowPending = ownAbsolutes ? localPending : pending;
    const size_t waiting = flowPending.size();
    double content = flow(node, contentWidth, ownHeight, b.left + p.left, b.top + p.top,
                          collapseTop, collapseBottom, top, bottom, through, flowPending, baseline,
                          needsFirstBaseline ? &firstBaseline : nullptr, needsLastBaseline && !s.clips);
    const double height = usedHeight(s, p, b, cbHeight, ownHeight, content, ratioHeight);
    if (s.centersContent && height > content)
      flowCentered(node, contentWidth, ownHeight, b.left + p.left, b.top + p.top + (height - content) / 2,
                   flowPending, waiting, baseline, needsFirstBaseline ? &firstBaseline : nullptr,
                   needsLastBaseline && !s.clips);
    Laid laid{contentWidth + p.left + p.right + b.left + b.right,
              height + p.top + p.bottom + b.top + b.bottom, {}, {}, false, baseline, firstBaseline};
    // as in blink, a block that clips gives an inline-block around it the
    // baseline at its bottom margin edge (css 2 10.8.1)
    if (s.clips) laid.baseline = laid.height + m.bottom;
    laid.top.add(m.top);
    laid.top.add(top);
    laid.bottom.add(m.bottom);
    // as in blink, a min or max height that changes the height drops the last
    // child's bottom margin instead of letting it collapse out
    if (height == content) laid.bottom.add(bottom);
    // a box whose top and bottom margins adjoin: no border, padding, height or
    // in-flow content between them (css 2 8.3.1)
    const double minHeight = orZero(resolve(s.minHeight, cbHeight));
    laid.through = collapseTop && !context && b.bottom == 0 && p.bottom == 0 && through &&
                   laid.height == 0 && minHeight <= 0;
    if (ownAbsolutes && !localPending.empty())
      resolveAbsolute(node, s, laid.width, laid.height, localPending);
    saveCache(laid);
    return laid;
  }

  // flows a node's content again from the top its centered place gives it
  void flowCentered(int32_t node, double width, double height, double left, double top,
                    std::vector<Pending>& pending, size_t waiting, double& baseline,
                    double* firstBaseline = nullptr, bool needsLastBaseline = false) {
    pending.resize(waiting);
    Margin unusedTop, unusedBottom;
    bool through;
    flow(node, width, height, left, top, false, false, unusedTop, unusedBottom, through, pending, baseline,
         firstBaseline, needsLastBaseline);
  }

  // an inline-block in a containing block (css 2 10.3.9, 10.6.6, 10.8.1): a
  // shrink-to-fit width, and its last line box's baseline unless it clips
  Laid layoutInlineBlock(int32_t node, const Style& s, double cbWidth, double cbHeight,
                         std::vector<Pending>& pending) {
    if (s.replaced) return layoutReplaced(node, s, cbWidth, cbHeight);
    if (tableContainer(s)) return layoutTable(node, s, cbWidth, cbHeight, cbWidth, pending);
    const Edges m = margins(s, cbWidth);
    const Edges p = padding(s, cbWidth);
    const Edges b{s.border[kTop], s.border[kRight], s.border[kBottom], s.border[kLeft]};
    const double extra = p.left + p.right + b.left + b.right;
    const bool atomic = s.usesAtomicLayout();
    const double available = cbWidth - m.left - m.right - extra;
    double width = widthLength(node, s, s.width, extra, cbWidth, cbHeight, available);
    if (std::isnan(width)) width = autoWidthFromRatio(node, s, p, b, cbWidth, cbHeight);
    if (std::isnan(width))
      width = keywordWidth(node, s, kShrinkToFit, extra, cbWidth, cbHeight, available);
    width = clampWidth(s, extra, cbWidth, width, node, cbHeight, available);
    if (atomic) {
      double baseline = NAN;
      const Size size = tree_.layoutAtomic(node, width + extra, cbWidth, cbHeight, NAN, &baseline);
      return {size.width, size.height, {}, {}, false, baseline};
    }
    const double specified = specifiedHeight(s, p, b, cbHeight);
    const bool ratioHeight = std::isnan(specified) && s.aspectRatio > 0;
    const double ownHeight = ratioHeight ? heightFromRatio(s, p, b, cbHeight, width) : specified;
    Margin unusedTop, unusedBottom;
    bool through;
    double baseline;
    const size_t waiting = pending.size();
    const double content = flow(node, width, ownHeight, b.left + p.left, b.top + p.top, false,
                                false, unusedTop, unusedBottom, through, pending, baseline, nullptr, !s.clips);
    const double height = usedHeight(s, p, b, cbHeight, ownHeight, content, ratioHeight);
    if (s.centersContent && height > content)
      flowCentered(node, width, ownHeight, b.left + p.left, b.top + p.top + (height - content) / 2,
                   pending, waiting, baseline, nullptr, !s.clips);
    return {width + extra, height + p.top + p.bottom + b.top + b.bottom, {}, {}, false,
            s.clips ? NAN : baseline};
  }

  // adds an inline-level box and its descendants to a run. measuring gives
  // atomic items their outer min-content and max-content widths instead of
  // laying them out
  void addInline(Run& run, int32_t node, int32_t parent, double cbWidth, double cbHeight,
                 bool measuring, bool rtl) {
    const Style& s = tree_.style(node);
    const auto push = [&](InlineItem item) {
      run.items.push_back(item);
      run.parents.push_back(parent);
    };
    if (s.position == kAbsolute) {
      if (s.fixed) ++fixedCount_;
      run.absolutes.push_back(node);
      run.absoluteParents.push_back(parent);
      run.absoluteAt.push_back(run.items.size());
      run.absoluteTop.push_back(NAN);
      run.absoluteLeft.push_back(NAN);
      return;
    }
    if (s.floatSide) {
      InlineItem item{InlineItem::kFloat, false, 0, node};
      const Edges m = margins(s, cbWidth);
      std::vector<Pending> inner;
      const Laid laid = layoutInlineBlock(node, s, cbWidth, cbHeight, inner);
      item.width = laid.width + m.left + m.right;
      item.ascent = laid.height + m.top + m.bottom;
      push(item);
      run.atomics.push_back({laid, std::move(inner)});
      return;
    }
    if (s.display == kText) {
      push({InlineItem::kRun, false, physicalFloatSide(s.clear, rtl), node});
      return;
    }
    if (s.display == kBlock || s.display == kAtomic) {
      run.initialLetterContainer = -1;
      run.splits.push_back({run.items.size(), node, parent});
      return;
    }
    if (run.initialLetterContainer >= 0 && s.initialLetter.size > 0 && inlineLevel(s) && !s.replaced &&
        std::ranges::all_of(run.items, [&](const InlineItem& item) {
          return item.kind != InlineItem::kRun || tree_.inlineEngine()->whitespaceOnly(item.node);
        })) {
      auto& engine = *tree_.inlineEngine();
      const auto paragraph = std::exchange(run.initialLetterContainer, -1);
      const auto [baseline, lineHeight, scale, indent] =
          engine.initialLetterMetrics(paragraph, node, s.initialLetter.size, cbWidth);
      const double previousScale = engine.setInitialLetterScale(scale);
      std::vector<Pending> inner;
      if (measuring) {
        InlineItem item{InlineItem::kAtomicInline, false, 0, node};
        contribution(node, s, item.minWidth, item.width, cbHeight);
        push(item);
      } else {
        const Edges m = margins(s, cbWidth);
        FloatScope scope(floats_, origin_, clearFloor_, true);
        const Laid laid = layoutInlineBlock(node, s, cbWidth, cbHeight, inner);
        InlineItem item{InlineItem::kFloat, false, 0, node};
        item.initialLetter = true;
        item.width = laid.width + m.left + m.right;
        item.ascent = laid.height + m.top + m.bottom;
        const double size = s.initialLetter.size, sink = s.initialLetter.sink;
        const double roundedSize = std::ceil(size);
        const double rise = std::max(0.0, roundedSize - sink) * lineHeight;
        const double capBaseline = std::isfinite(laid.baseline) ? laid.baseline : laid.height;
        const double offset = roundedSize < sink ? sink * lineHeight - laid.height
            : baseline + std::trunc((size - 1) * lineHeight * 64) / 64 - capBaseline;
        const double bottom = std::max(1.0 / 64, offset + item.ascent);
        run.initialLetter = {indent, rise, offset, bottom, lineHeight, baseline};
        run.initialLetterItem = run.items.size();
        push(item);
        run.atomics.push_back({laid, std::move(inner)});
      }
      engine.setInitialLetterScale(previousScale);
      return;
    }
    if (s.display == kInline && !s.replaced) {
      const int32_t open = static_cast<int32_t>(run.items.size());
      push(inlineEdge(s, node, cbWidth, rtl, false));
      std::vector<int32_t> children;
      flowChildren(node, children);
      for (size_t index = 0; index < children.size(); ++index) {
        const auto child = children[index];
        const auto& style = tree_.style(child);
        if (style.table.role >= kRowGroup && style.position != kAbsolute) {
          addInlineTable(run, node, open, tableRun(children, index), cbWidth, measuring);
        } else {
          addInline(run, child, open, cbWidth, cbHeight, measuring, rtl);
        }
      }
      push(inlineEdge(s, node, cbWidth, rtl, true));
      return;
    }
    run.initialLetterContainer = -1;
    InlineItem item{InlineItem::kAtomicInline, false, 0, node};
    if (measuring) {
      contribution(node, s, item.minWidth, item.width, cbHeight);
      push(item);
      return;
    }
    std::vector<Pending> inner;
    const Laid laid = layoutInlineBlock(node, s, cbWidth, cbHeight, inner);
    const Edges m = margins(s, cbWidth);
    item.width = item.minWidth = m.left + laid.width + m.right;
    // without a baseline, the bottom margin edge sits on the baseline
    item.ascent = m.top + (std::isnan(laid.baseline) ? laid.height + m.bottom : laid.baseline);
    item.descent = m.top + laid.height + m.bottom - item.ascent;
    push(item);
    run.atomics.push_back({laid, std::move(inner)});
  }

  void addInlineTable(Run& run, int32_t node, int32_t parent, std::vector<int32_t> children,
                      double available, bool measuring) {
    InlineItem item{InlineItem::kAtomicInline, false, 0, node};
    item.anonymousTable = true;
    tableWidths(node, item.minWidth, item.width, &children);
    if (!measuring) {
      item.width = std::clamp(available, item.minWidth, item.width);
      std::vector<Pending> pending;
      double baseline;
      const double height = tableContents(node, item.width, NAN, 0, 0, pending, baseline, &children);
      item.ascent = std::isnan(baseline) ? height : baseline;
      item.descent = height - item.ascent;
    }
    run.items.push_back(item);
    run.parents.push_back(parent);
    run.tables.push_back({node, std::move(children)});
  }

  // the containing block a positioned inline box gives its absolute descendants: from its first
  // line's start padding edge to its last line's end padding edge (css 2 10.1)
  InlineRect inlineContainingBlock(int32_t node, const Style& s, const InlineRect& whole,
                                   const std::vector<InlineRect>& pieces) {
    const InlineRect& first = pieces.empty() ? whole : pieces.front();
    const InlineRect& last = pieces.empty() ? whole : pieces.back();
    const bool rtl = tree_.rightToLeft(node);
    const InlineRect& start = rtl ? last : first;
    const InlineRect& end = rtl ? first : last;
    const double left = start.x + s.border[kLeft], top = first.y + s.border[kTop];
    return {left, top, std::max(0.0, end.x + end.width - s.border[kRight] - left),
            std::max(0.0, last.y + last.height - s.border[kBottom] - top)};
  }

  // places a laid out run's boxes from their fragments joined in the node's
  // border box; a box without one sits at the run's start (left, top)
  void placeRun(Run& run, const std::vector<InlineRect>& rects,
                std::vector<std::vector<InlineRect>>& pieces, std::vector<Stacked>& blocks,
                const std::vector<size_t>& elided,
                double left, double top, double cbWidth, double cbHeight, bool rtl,
                uint64_t inkRevision, std::vector<Pending>& pending) {
    const size_t count = run.items.size();
    // each open item's border box origin before its relative offset, which
    // its descendants are placed from
    std::vector<double> originX(count, 0), originY(count, 0);
    const auto parentOrigin = [&](int32_t parent, double& x, double& y) {
      x = parent < 0 ? 0 : originX[parent];
      y = parent < 0 ? 0 : originY[parent];
    };
    // each open item's nearest positioned inline box, itself included, and that box's area
    std::vector<int32_t> holders(count, -1);
    std::vector<InlineRect> areas(count);
    std::vector<std::pair<int32_t, Pending>> held;
    std::vector<Pending> waiting;
    // hands on the absolute boxes a child of the parent item left, from the parent's origin
    const auto handOn = [&](int32_t parent) {
      double px, py;
      parentOrigin(parent, px, py);
      const int32_t holder = parent < 0 ? -1 : holders[parent];
      for (Pending& entry : waiting) {
        entry.staticX += px;
        entry.staticY += py;
        entry.parentX += px;
        entry.parentY += py;
        if (holder < 0) pending.push_back(entry);
        else held.emplace_back(holder, entry);
      }
      waiting.clear();
    };
    size_t table = 0, atomic = 0;
    for (size_t index = 0; index < count; ++index) {
      const InlineItem& item = run.items[index];
      const InlineRect& r = rects[index];
      double px, py;
      parentOrigin(run.parents[index], px, py);
      const bool fragment = !std::isnan(r.width);
      const double x = fragment ? r.x : left, y = fragment ? r.y : top;
      if (item.kind == InlineItem::kRun || item.kind == InlineItem::kOpen) {
        double dx = 0, dy = 0;
        if (item.kind == InlineItem::kOpen) {
          const auto& style = tree_.style(item.node);
          relativeOffset(style, cbWidth, cbHeight, rtl, dx, dy);
          if (style.recordMarginBox) {
            const auto m = margins(style, cbWidth);
            tree_.marginBox(item.node, 0, m.right, 0, m.left);
          }
          originX[index] = x;
          originY[index] = y;
          if (style.position != kStatic) {
            holders[index] = static_cast<int32_t>(index);
            areas[index] = inlineContainingBlock(item.node, style,
                {x, y, fragment ? r.width : 0, fragment ? r.height : 0}, pieces[index]);
          } else if (run.parents[index] >= 0) {
            holders[index] = holders[run.parents[index]];
          }
          tree_.elideInline(item.node, false);
        }
        tree_.place(item.node, x + dx - px, y + dy - py, fragment ? r.width : 0,
                    fragment ? r.height : 0);
        for (InlineRect& piece : pieces[index]) {
          piece.x -= x;
          piece.y -= y;
        }
        tree_.fragments(item.node, std::move(pieces[index]), inkRevision);
      } else if (item.anonymousTable) {
        const auto& model = run.tables[table++];
        double baseline;
        tableContents(model.container, item.width, NAN, x - px, y - py, waiting, baseline, &model.children);
        handOn(run.parents[index]);
      } else if (item.kind == InlineItem::kAtomicInline || item.kind == InlineItem::kFloat) {
        const Style& s = tree_.style(item.node);
        const Edges m = margins(s, cbWidth);
        const bool hidden = item.kind == InlineItem::kAtomicInline &&
            std::ranges::find(elided, index) != elided.end();
        auto& box = run.atomics[atomic++];
        placeChild(item.node, s, x + m.left - px, y + m.top - py, box.laid, cbWidth,
                   cbHeight, rtl, box.inner, waiting, hidden);
        handOn(run.parents[index]);
      }
    }
    for (size_t index = 0; index < run.splits.size(); ++index) {
      const Split& split = run.splits[index];
      Stacked& block = blocks[index];
      double px, py;
      parentOrigin(split.parent, px, py);
      placeChild(split.node, tree_.style(split.node), block.x - px, block.y - py, block.laid,
                 cbWidth, cbHeight, rtl, block.inner, waiting);
      handOn(split.parent);
    }
    for (size_t index = 0; index < run.absolutes.size(); ++index) {
      const int32_t parent = run.absoluteParents[index];
      double px, py;
      parentOrigin(parent, px, py);
      const double x = run.absoluteLeft[index], y = run.absoluteTop[index];
      const Pending entry{run.absolutes[index], std::isnan(x) ? left + (rtl ? cbWidth : 0) : x,
          std::isnan(y) ? top : y, px, py, rtl};
      if (parent < 0 || holders[parent] < 0) pending.push_back(entry);
      else held.emplace_back(holders[parent], entry);
    }
    if (!tree_.placing()) return;
    for (const auto& [holder, entry] : held) {
      const InlineRect& area = areas[holder];
      placeAbsolute(entry, area.width, area.height, area.x, area.y,
                    tree_.rightToLeft(run.items[holder].node));
    }
  }

  // css 2 10.3.3 and 10.4: the content width of a block-level box
  double blockWidth(int32_t node, const Style& s, const Edges& m, const Edges& p, const Edges& b,
                    double cbWidth, double cbHeight, double available) {
    const double extra = p.left + p.right + b.left + b.right;
    const double autoWidth = std::max(0.0, (std::isnan(available) ? cbWidth : available) - extra -
        (s.margin[kLeft].unit == kAuto ? 0 : m.left) - (s.margin[kRight].unit == kAuto ? 0 : m.right));
    double width = widthLength(node, s, s.width, extra, cbWidth, cbHeight, autoWidth);
    if (std::isnan(width)) width = autoWidthFromRatio(node, s, p, b, cbWidth, cbHeight);
    if (std::isnan(width)) width = s.formControl ? s.containedSize.width : autoWidth;
    return clampWidth(s, extra, cbWidth, width, node, cbHeight, autoWidth);
  }

  // a box-sizing length as a content length, NaN for auto
  static double contentLength(Length length, bool contentBox, double extra, double base) {
    const double value = resolve(length, base);
    if (std::isnan(value)) return NAN;
    return contentBox ? value : std::max(0.0, value - extra);
  }

  // css 2 §10.3.5
  static constexpr Length kShrinkToFit{NAN, kFitContent};

  double atomicWidth(int32_t node, Unit keyword, double extra, double cbWidth, double cbHeight) {
    return std::max(0.0, tree_.contentWidth(node, {cbWidth, cbHeight}, keyword) - extra);
  }

  // the content width that a keyword gives a box in the room available. a border box height can decide the whole
  // width of an atomic box
  double keywordWidth(int32_t node, const Style& s, Length length, double extra, double cbWidth,
                      double cbHeight, double available, double borderHeight = NAN) {
    double min, max;
    if (s.replaced) {
      min = max = tree_.intrinsicSize(node).size.width;
    } else if (s.usesAtomicLayout()) {
      if (length.unit == kMinContent) return atomicWidth(node, kMinContent, extra, cbWidth, cbHeight);
      max = std::isnan(borderHeight) ? atomicWidth(node, kMaxContent, extra, cbWidth, cbHeight)
          : tree_.layoutAtomic(node, NAN, cbWidth, cbHeight, borderHeight).width - extra;
      if (length.unit == kMaxContent || std::isnan(available) || max <= available) return max;
      min = atomicWidth(node, kMinContent, extra, cbWidth, cbHeight);
    } else {
      contentWidths(node, min, max, cbWidth, cbHeight);
    }
    return intrinsicWidth(length, available, min, max);
  }

  double widthLength(int32_t node, const Style& s, Length length, double extra, double cbWidth,
                     double cbHeight, double available) {
    if (!length.intrinsic() || node < 0) return contentLength(length, s.contentBox, extra, cbWidth);
    return keywordWidth(node, s, length, extra, cbWidth, cbHeight, available);
  }

  double clampWidth(const Style& s, double extra, double cbWidth, double width,
                    int32_t node = -1, double cbHeight = NAN, double available = NAN) {
    const double max = widthLength(node, s, s.maxWidth, extra, cbWidth, cbHeight, available);
    if (!std::isnan(max)) width = std::min(width, max);
    const double min = widthLength(node, s, s.minWidth, extra, orZero(cbWidth), cbHeight, available);
    if (!std::isnan(min)) width = std::max(width, min);
    return std::max(0.0, width);
  }

  // the content height a height property gives, NaN for auto or a percentage
  // of an indefinite containing block
  double specifiedHeight(const Style& s, const Edges& p, const Edges& b, double cbHeight) {
    const double height = contentLength(s.height, s.contentBox, p.top + p.bottom + b.top + b.bottom, cbHeight);
    return std::isnan(height) ? NAN : clampHeight(s, p, b, cbHeight, height);
  }

  double clampHeight(const Style& s, const Edges& p, const Edges& b, double cbHeight,
                     double height) {
    const double extra = p.top + p.bottom + b.top + b.bottom;
    const double max = contentLength(s.maxHeight, s.contentBox, extra, cbHeight);
    if (!std::isnan(max)) height = std::min(height, max);
    const double min = contentLength(s.minHeight, s.contentBox, extra, orZero(cbHeight));
    if (!std::isnan(min)) height = std::max(height, min);
    return std::max(0.0, height);
  }

  double widthFromRatio(const Style& s, const Edges& p, const Edges& b, double height) {
    const double extraX = p.left + p.right + b.left + b.right;
    const double extraY = p.top + p.bottom + b.top + b.bottom;
    return s.contentBox ? height * s.aspectRatio : (height + extraY) * s.aspectRatio - extraX;
  }

  double autoWidthFromRatio(int32_t node, const Style& s, const Edges& p, const Edges& b,
                            double cbWidth, double cbHeight) {
    if (!(s.aspectRatio > 0)) return NAN;
    const double height = specifiedHeight(s, p, b, cbHeight);
    if (std::isnan(height)) return NAN;
    double width = widthFromRatio(s, p, b, height);
    if (!s.clips && s.display != kAtomic && std::isnan(resolve(s.minWidth, cbWidth))) {
      double min, max;
      contentWidths(node, min, max, cbWidth, cbHeight);
      width = std::max(width, min);
    }
    return width;
  }

  double heightFromRatio(const Style& s, const Edges& p, const Edges& b,
                         double cbHeight, double width) {
    const double extraX = p.left + p.right + b.left + b.right;
    const double extraY = p.top + p.bottom + b.top + b.bottom;
    const double height = s.contentBox ? width / s.aspectRatio : (width + extraX) / s.aspectRatio - extraY;
    return clampHeight(s, p, b, cbHeight, height);
  }

  double usedHeight(const Style& s, const Edges& p, const Edges& b, double cbHeight,
                    double preferred, double content, bool ratioHeight) {
    if (!std::isnan(s.containedSize.height)) content = s.containedSize.height;
    if (tableContainer(s)) return std::max(content, orZero(preferred));
    if (std::isnan(preferred)) {
      double height = clampHeight(s, p, b, cbHeight, content);
      if (s.maxHeight.intrinsic()) height = std::min(height, content);
      if (s.minHeight.intrinsic()) height = std::max(height, content);
      return height;
    }
    if (ratioHeight && !s.clips && std::isnan(resolve(s.minHeight, cbHeight)))
      return std::max(preferred, clampHeight(s, p, b, cbHeight, content));
    return preferred;
  }

  // places a laid out child at its border box origin in its parent, moved by
  // relative offsets (css 2 9.4.3), and resolves the absolutely positioned
  // boxes it contains once it is their containing block
  void placeChild(int32_t node, const Style& s, double x, double y, const Laid& laid,
                  double cbWidth, double cbHeight, bool rtl, std::vector<Pending>& inner,
                  std::vector<Pending>& pending, bool elided = false) {
    double dx = 0, dy = 0;
    relativeOffset(s, cbWidth, cbHeight, rtl, dx, dy);
    if (!std::isnan(s.sliderPosition)) {
      const Edges m = margins(s, cbWidth);
      dx += (cbWidth - laid.width - m.left - m.right) * (rtl ? -s.sliderPosition : s.sliderPosition);
    }
    x += dx;
    y += dy;
    const Edges p = padding(s, cbWidth);
    tree_.padding(node, {p.top, p.right, p.bottom, p.left});
    InlineRect content;
    const bool recordContent = s.replaced || s.sizeContainment || s.recordContentBox;
    if (recordContent) {
      content = {p.left + s.border[kLeft], p.top + s.border[kTop],
          laid.width - p.left - p.right - s.border[kLeft] - s.border[kRight],
          laid.height - p.top - p.bottom - s.border[kTop] - s.border[kBottom]};
    }
    if (s.recordMarginBox) {
      auto m = margins(s, cbWidth);
      if (!s.floatSide && s.display != kInlineBlock)
        distributeAutoMargins(s, m, cbWidth - laid.width - m.left - m.right);
      tree_.marginBox(node, m.top, m.right, m.bottom, m.left);
    }
    tree_.place(node, x, y, laid.width, laid.height, recordContent ? &content : nullptr);
    tree_.elideInline(node, elided);
    if (s.position != kStatic || s.fixedContainingBlock) {
      resolveAbsolute(node, s, laid.width, laid.height, inner);
      return;
    }
    if (s.usesAtomicLayout() && tree_.placing() && tree_.holdsOuterAbsolutes(node))
      pending.push_back({node, x, y, x, y, false, true});
    for (Pending entry : inner) {
      entry.staticX += x;
      entry.staticY += y;
      entry.parentX += x;
      entry.parentY += y;
      pending.push_back(entry);
    }
  }

  // positions the pending boxes in the padding box of a positioned box of
  // this border box (css 2 10.3.7, 10.6.4)
  void resolveAbsolute(int32_t node, const Style& s, double width, double height,
                       std::vector<Pending>& pending) {
    if (pending.empty()) return;
    const double left = s.border[kLeft], top = s.border[kTop];
    resolvePending(pending, left, top, width - left - s.border[kRight],
                   height - top - s.border[kBottom], tree_.rightToLeft(node));
  }

  void resolvePending(std::vector<Pending>& pending, double left, double top, double width,
                      double height, bool rtl) {
    if (!tree_.placing()) {
      pending.clear();
      return;
    }
    for (const Pending& entry : pending) placeAbsolute(entry, width, height, left, top, rtl);
    pending.clear();
  }

  void placeAbsolute(const Pending& entry, double cbWidth, double cbHeight, double cbLeft,
                     double cbTop, bool rtl) {
    const int32_t node = entry.node;
    if (entry.holder) {
      tree_.layoutOuterAbsolutes(node, {cbLeft - entry.staticX, cbTop - entry.staticY, cbWidth, cbHeight});
      return;
    }
    const Style& s = tree_.style(node);
    const bool hasTopInset = s.inset[kTop].unit != kUnset && s.inset[kTop].unit != kAuto;
    const bool hasBottomInset = s.inset[kBottom].unit != kUnset && s.inset[kBottom].unit != kAuto;
    const bool hasLeftInset = s.inset[kLeft].unit != kUnset && s.inset[kLeft].unit != kAuto;
    const bool hasRightInset = s.inset[kRight].unit != kUnset && s.inset[kRight].unit != kAuto;
    const bool usesCbHeight = s.replaced || s.aspectRatio > 0 || tableContainer(s) ||
        s.inset[kTop].relative() || hasBottomInset ||
        s.height.relative() || s.minHeight.relative() || s.maxHeight.relative();
    const bool hasHorizontalInset = !s.fixed && (hasLeftInset || hasRightInset);
    const bool hasVerticalInset = !s.fixed && (hasTopInset || hasBottomInset);
    const AbsoluteInputs inputs{
        cbWidth,
        usesCbHeight ? cbHeight : 0.0,
        cbLeft, cbTop,
        hasHorizontalInset ? 0.0 : entry.staticX,
        hasVerticalInset ? 0.0 : entry.staticY,
        entry.parentX, entry.parentY, rtl,
        hasHorizontalInset ? false : entry.staticRight,
    };
    if (tree_.absolutePlacementRetained(node, inputs)) return;
    if (s.fixed) {
      ++fixedCount_;
      tree_.positionedAnchor(node, {entry.staticX - entry.parentX,
                                    entry.staticY - entry.parentY}, entry.staticRight);
    }
    const Edges p = padding(s, cbWidth);
    const Edges b{s.border[kTop], s.border[kRight], s.border[kBottom], s.border[kLeft]};
    const double extraX = p.left + p.right + b.left + b.right;
    const double extraY = p.top + p.bottom + b.top + b.bottom;
    double left = resolve(s.inset[kLeft], cbWidth);
    double right = resolve(s.inset[kRight], cbWidth);
    double topInset = resolve(s.inset[kTop], cbHeight);
    const double bottomInset = resolve(s.inset[kBottom], cbHeight);
    const bool horizontalInsets = !std::isnan(left) && !std::isnan(right);
    const bool verticalInsets = !std::isnan(topInset) && !std::isnan(bottomInset);
    const auto margin = [&](int side) {
      return s.margin[side].unit == kAuto ? NAN : orZero(resolve(s.margin[side], cbWidth));
    };
    double ml = margin(kLeft), mr = margin(kRight), mt = margin(kTop), mb = margin(kBottom);
    if (std::isnan(left) && std::isnan(right)) {
      if (entry.staticRight) right = cbLeft + cbWidth - entry.staticX;
      else left = entry.staticX - cbLeft;
    }
    const double available = cbWidth - orZero(left) - orZero(right);
    double borderWidth, borderHeight;
    if (tableContainer(s)) {
      std::vector<Pending> inner;
      const Laid laid = layoutTable(node, s, cbWidth, cbHeight, available, inner);
      borderWidth = laid.width;
      borderHeight = laid.height;
      resolveAbsolute(node, s, borderWidth, borderHeight, inner);
    } else {
      const Size replaced = s.replaced ? replacedContent(node, s, cbWidth, cbHeight) : Size{NAN, NAN};
      const double availableWidth = available - orZero(ml) - orZero(mr) - extraX;
      double width = s.replaced ? replaced.width : widthLength(node, s, s.width, extraX, cbWidth, cbHeight, availableWidth);
      double height = s.replaced ? replaced.height : contentLength(s.height, s.contentBox, extraY, cbHeight);
      const bool hasRatio = !s.replaced && s.aspectRatio > 0;
      const bool hasInsetHeight = verticalInsets && std::isfinite(cbHeight);
      const bool ratioWidth = hasRatio && std::isnan(width) &&
          (!std::isnan(height) || (!horizontalInsets && hasInsetHeight));
      const bool ratioHeight = hasRatio && std::isnan(height) && !ratioWidth;
      if (std::isnan(height) && hasInsetHeight && !ratioHeight)
        height = std::max(0.0, cbHeight - topInset - bottomInset - orZero(mt) - orZero(mb) - extraY);
      if (ratioWidth) width = widthFromRatio(s, p, b, clampHeight(s, p, b, cbHeight, height));
      const bool atomic = s.usesAtomicLayout();
      if (std::isnan(width)) {
        const double borderHeightGiven =
            std::isnan(height) ? NAN : clampHeight(s, p, b, cbHeight, height) + extraY;
        width = horizontalInsets ? std::max(0.0, availableWidth)
            : keywordWidth(node, s, kShrinkToFit, extraX, cbWidth, cbHeight, availableWidth, borderHeightGiven);
      }
      width = clampWidth(s, extraX, cbWidth, width, node, cbHeight, availableWidth);
      if (ratioHeight) height = heightFromRatio(s, p, b, cbHeight, width);
      borderWidth = width + extraX;
      const double ownHeight = std::isnan(height) ? NAN : clampHeight(s, p, b, cbHeight, height);
      if (s.replaced) {
        borderHeight = height + extraY;
      } else if (atomic) {
        if (!tree_.absoluteAtomicSizeRetained(node, borderWidth, ownHeight, cbWidth, usesCbHeight, cbHeight, borderHeight)) {
          borderHeight = tree_.layoutAtomic(node, borderWidth, cbWidth, cbHeight, ownHeight + extraY).height;
        }
        tree_.rememberAbsoluteAtomicSize(node, borderWidth, ownHeight, cbWidth, usesCbHeight, cbHeight, borderHeight);
      } else {
        std::vector<Pending> inner;
        Margin unusedTop, unusedBottom;
        bool through;
        double baseline;
        const double content = flow(node, width, ownHeight, b.left + p.left, b.top + p.top, false,
                                    false, unusedTop, unusedBottom, through, inner, baseline);
        const double used = usedHeight(s, p, b, cbHeight, ownHeight, content, false);
        if (s.centersContent && used > content)
          flowCentered(node, width, ownHeight, b.left + p.left, b.top + p.top + (used - content) / 2,
                       inner, 0, baseline);
        borderHeight = used + extraY;
        resolveAbsolute(node, s, borderWidth, borderHeight, inner);
      }
    }
    if (horizontalInsets) {
      const double room = cbWidth - left - right - borderWidth;
      if (std::isnan(ml) && std::isnan(mr)) {
        ml = room >= 0 ? room / 2 : rtl ? room : 0;
        mr = room - ml;
      } else if (std::isnan(ml)) {
        ml = room - mr;
      } else if (std::isnan(mr)) {
        mr = room - ml;
      }
    }
    ml = orZero(ml);
    if (std::isnan(left) || (horizontalInsets && rtl))
      left = cbWidth - right - orZero(mr) - borderWidth - ml;
    const double staticTop = entry.staticY - cbTop;
    if (std::isnan(topInset) && std::isnan(bottomInset)) topInset = staticTop;
    if (verticalInsets) {
      const double room = cbHeight - topInset - bottomInset - borderHeight;
      if (std::isnan(mt) && std::isnan(mb)) {
        mt = mb = room / 2;
      } else if (std::isnan(mt)) {
        mt = room - mb;
      }
    }
    mt = orZero(mt);
    mb = orZero(mb);
    if (std::isnan(topInset)) topInset = cbHeight - bottomInset - mb - borderHeight - mt;
    const InlineRect content{p.left + b.left, p.top + b.top, borderWidth - extraX, borderHeight - extraY};
    if (s.recordMarginBox) tree_.marginBox(node, mt, orZero(mr), mb, ml);
    tree_.padding(node, {p.top, p.right, p.bottom, p.left});
    tree_.place(node, cbLeft + left + ml - entry.parentX, cbTop + topInset + mt - entry.parentY,
                borderWidth, borderHeight, s.replaced || s.sizeContainment || s.recordContentBox ? &content : nullptr);
    tree_.rememberAbsolutePlacement(node, inputs);
  }

  // min-content and max-content content widths of a block container
  void contentWidths(int32_t node, double& min, double& max,
                     double cbWidth = NAN, double cbHeight = NAN,
                     const std::vector<int32_t>* selectedChildren = nullptr,
                     double height = NAN) {
    const WidthConstraint space{cbWidth, cbHeight, height};
    if (!selectedChildren && tree_.measuredWidths(node, space, min, max)) return;
    measureWidths(node, min, max, cbWidth, cbHeight, selectedChildren, height);
    if (!selectedChildren) tree_.rememberWidths(node, space, min, max);
  }

  void measureWidths(int32_t node, double& min, double& max,
                     double cbWidth, double cbHeight,
                     const std::vector<int32_t>* selectedChildren, double height) {
    min = max = 0;
    const Style& own = tree_.style(node);
    if (!std::isnan(own.containedSize.width)) {
      min = max = own.containedSize.width;
      return;
    }
    if (!selectedChildren && tableContainer(own)) {
      tableWidths(node, min, max);
      return;
    }
    const Edges b{own.border[kTop], own.border[kRight], own.border[kBottom], own.border[kLeft]};
    if (std::isnan(height)) height = specifiedHeight(own, padding(own, cbWidth), b, cbHeight);
    std::vector<int32_t> ownChildren;
    if (!selectedChildren) flowChildren(node, ownChildren);
    const auto& children = selectedChildren ? *selectedChildren : ownChildren;
    Run run;
    run.initialLetterContainer = node;
    std::array<double, 2> floatWidths{};
    bool firstLine = true;
    const auto flush = [&] {
      if (!kInlineLayout || (run.items.empty() && run.splits.empty())) return;
      size_t from = 0;
      for (size_t index = 0; index <= run.splits.size(); ++index) {
        const size_t to = index < run.splits.size() ? run.splits[index].at : run.items.size();
        std::vector<InlineItem> segmentItems;
        std::vector<int32_t> global;
        if (!run.splits.empty()) segment(run, from, to, segmentItems, global);
        const auto& items = run.splits.empty() ? run.items : segmentItems;
        double itemMin, itemMax;
        tree_.inlineEngine()->widths(node, items, firstLine, itemMin, itemMax);
        if (itemMax > 0) {
          itemMax += floatWidths[0] + floatWidths[1];
          floatWidths = {};
        }
        if (index < run.splits.size()) {
          const int32_t split = run.splits[index].node;
          double splitMin, splitMax;
          firstLine = false;
          contribution(split, tree_.style(split), splitMin, splitMax, height);
          itemMin = std::max(itemMin, splitMin);
          itemMax = std::max(itemMax, splitMax);
          floatWidths = {};
        }
        min = std::max(min, itemMin);
        max = std::max(max, itemMax);
        from = to;
      }
      run = {};
    };
    const bool rtl = tree_.rightToLeft(node);
    for (size_t index = 0; index < children.size(); ++index) {
      const int32_t child = children[index];
      const Style& s = tree_.style(child);
      if (s.position == kAbsolute || s.outsideMarker) continue;
      if (s.table.role >= kRowGroup) {
        flush();
        floatWidths = {};
        const auto run = tableRun(children, index);
        double tableMin, tableMax;
        tableWidths(node, tableMin, tableMax, &run);
        min = std::max(min, tableMin);
        max = std::max(max, tableMax);
        firstLine = false;
        continue;
      }
      if (inlineLevel(s) && !s.floatSide) {
        addInline(run, child, -1, NAN, height, true, rtl);
        continue;
      }
      flush();
      double childMin, childMax;
      firstLine = false;
      contribution(child, s, childMin, childMax, height);
      if (startsContext(s)) {
        const auto clear = physicalFloatSide(s.clear, rtl);
        if (clear & 1) floatWidths[0] = 0;
        if (clear & 2) floatWidths[1] = 0;
      }
      if (s.floatSide) {
        const auto side = physicalFloatSide(s.floatSide, rtl);
        floatWidths[side - 1] += std::max(0.0, childMax);
        childMax = floatWidths[0] + floatWidths[1];
      } else {
        if (startsContext(s) && (floatWidths[0] || floatWidths[1])) {
          const auto m = margins(s, NAN);
          childMax += m.left > 0 ? std::max(0.0, floatWidths[0] - m.left) : floatWidths[0];
          childMax += m.right > 0 ? std::max(0.0, floatWidths[1] - m.right) : floatWidths[1];
        }
        floatWidths = {};
      }
      min = std::max(min, childMin);
      max = std::max(max, childMax);
    }
    flush();
  }

  // a child's outer min-content and max-content widths with indefinite width
  void contribution(int32_t node, const Style& s, double& min, double& max,
                    double cbHeight = NAN) {
    const Edges m = margins(s, NAN);
    const double outer = m.left + m.right;
    if (s.replaced) {
      max = layoutReplaced(node, s, NAN, cbHeight).width + outer;
      if (s.width.relative() || s.maxWidth.relative()) {
        const Edges p = padding(s, NAN);
        const Edges b{s.border[kTop], s.border[kRight], s.border[kBottom], s.border[kLeft]};
        const double extra = p.left + p.right + b.left + b.right;
        min = clampWidth(s, extra, NAN, 0) + extra + outer;
      } else {
        min = max;
      }
      return;
    }
    const Edges p = padding(s, NAN);
    const Edges b{s.border[kTop], s.border[kRight], s.border[kBottom], s.border[kLeft]};
    const double extra = p.left + p.right + b.left + b.right;
    double width = contentLength(s.width, s.contentBox, extra, NAN);
    if (std::isnan(width)) width = autoWidthFromRatio(node, s, p, b, NAN, cbHeight);
    if (!std::isnan(width)) {
      min = max = width;
    } else if (s.usesAtomicLayout()) {
      min = atomicWidth(node, s.width.unit == kMaxContent ? kMaxContent : kMinContent, extra, NAN, cbHeight);
      max = s.width.unit == kMinContent || s.width.unit == kMaxContent ? min
          : atomicWidth(node, kMaxContent, extra, NAN, cbHeight);
    } else {
      contentWidths(node, min, max, NAN, cbHeight);
      if (s.width.unit == kMinContent) max = min;
      else if (s.width.unit == kMaxContent) min = max;
    }
    // no room is known yet, so what fits into it is the least there can be
    min = clampWidth(s, extra, NAN, min, node, cbHeight, 0) + extra + outer;
    max = clampWidth(s, extra, NAN, max, node, cbHeight, s.maxWidth.unit == kFitContent ? NAN : 0) + extra + outer;
  }

 private:
  TableGrid tableGrid(int32_t node, const std::vector<int32_t>* anonymous);
  Tree& tree_;
  int32_t root_;
  FloatSpace floats_;
  Origin origin_;
  double clearFloor_ = -INFINITY;
  struct Estimate { double width, height; Laid laid; };
  std::unordered_map<int32_t, Estimate> estimates_;
  std::unordered_set<int32_t> cleared_;
  int estimateDepth_ = 0;
  size_t fixedCount_ = 0;
};

struct Layout::TableGrid {
  struct Track {
    int32_t column = -1, group = -1;
    double min = 0, max = 0, percent = 0;
    bool specified = false;
  };
  struct Cell {
    int32_t node;
    std::vector<int32_t> children;
    size_t column = 0, span = 1, rows = 1;
    Edges border = {};
    double height = 0, contentHeight = 0, baseline = 0;
  };
  struct Row {
    int32_t node, group;
    size_t firstCell = 0, endCell = 0;
    double height = 0, baseline = 0;
    bool hasBaseline = false, collapsed = false;
  };
  struct Border { size_t start, end; double half; int32_t owner; Side side; uint8_t priority; };
  using BorderLines = std::vector<std::vector<Border>>;
  std::vector<Track> tracks;
  std::vector<Row> rows;
  std::vector<Cell> cells;
  std::vector<int32_t> captions;
  double columnGap, rowGap;
  bool fixed;
  Edges outerBorder{};
  BorderLines horizontal, vertical;

  void appendRow(int32_t node, int32_t group) {
    rows.push_back({node, group, cells.size(), cells.size()});
  }
  std::span<Cell> cellsOf(const Row& row) {
    return std::span(cells).subspan(row.firstCell, row.endCell - row.firstCell);
  }
  static const Border* winner(const std::vector<Border>& line, size_t start, size_t end) {
    const Border* chosen = nullptr;
    for (const auto& border : line)
      if (border.start < end && start < border.end &&
          (!chosen || border.half > chosen->half ||
           (border.half == chosen->half && border.priority > chosen->priority))) chosen = &border;
    return chosen;
  }
  static double borderHalf(const std::vector<Border>& line, size_t start, size_t end) {
    const auto* border = winner(line, start, end);
    if (!border) return 0;
    if (std::isfinite(border->half)) return border->half;
    double half = 0;
    for (size_t segment = start; segment < end; ++segment) {
      const auto* part = winner(line, segment, segment + 1);
      if (part && std::isfinite(part->half)) half = std::max(half, part->half);
    }
    return half;
  }
};

std::vector<int32_t> Layout::tableRun(const std::vector<int32_t>& children, size_t& index) {
  const size_t start = index;
  std::vector<int32_t> run{children[index]};
  for (size_t at = index + 1; at < children.size(); ++at) {
    const int32_t next = children[at];
    const auto& style = tree_.style(next);
    if (style.table.role >= kRowGroup && style.position != kAbsolute) {
      index = at;
    } else if (!tableWhitespace(next)) break;
    run.push_back(next);
  }
  run.resize(index - start + 1);
  return run;
}

Layout::TableGrid Layout::tableGrid(int32_t node, const std::vector<int32_t>* anonymous) {
  const Style empty;
  const Style& style = anonymous ? empty : tree_.style(node);
  TableGrid grid{{}, {}, {}, {}, style.table.collapse ? 0 : style.table.columnSpacing,
                                  style.table.collapse ? 0 : style.table.rowSpacing,
                                  style.table.fixed && !std::isnan(style.width.value)};
  std::vector<int32_t> ownChildren;
  if (!anonymous) flowChildren(node, ownChildren);
  const auto& children = anonymous ? *anonymous : ownChildren;
  const auto isGroup = [](TableRole role) { return role >= kRowGroup && role <= kFooterGroup; };
  const auto omitWhitespace = [&](int32_t child) {
    if (!tableWhitespace(child)) return false;
    tree_.place(child, 0, 0, 0, 0);
    return true;
  };
  const auto column = [&](int32_t col, int32_t group) {
    const auto& s = tree_.style(col >= 0 ? col : group);
    const Length groupWidth = group >= 0 ? tree_.style(group).width : Length{};
    const Length width = std::isnan(s.width.value) ? groupWidth : s.width;
    const double points = width.unit == kPoint ? width.value : 0;
    const double percent = width.unit == kPercent ? width.value : 0;
    const double min = s.minWidth.unit == kPoint ? s.minWidth.value : 0;
    for (uint16_t i = 0; i < s.table.columns; ++i)
      grid.tracks.push_back({col, group, min, std::max(min, points), percent, width.unit == kPoint});
  };
  const auto appendCell = [&](TableGrid::Row& row, int32_t child) {
    const auto& s = tree_.style(child);
    if (s.table.role != kCell) {
      if (row.firstCell == row.endCell || grid.cells.back().node >= 0) {
        grid.cells.push_back({-1});
        ++row.endCell;
      }
      grid.cells.back().children.push_back(child);
      return;
    }
    const double scale = style.table.collapse ? 0.5 : 1;
    grid.cells.push_back({child, {}, 0, s.table.columns, s.table.rows,
        {s.border[kTop] * scale, s.border[kRight] * scale,
         s.border[kBottom] * scale, s.border[kLeft] * scale}});
    ++row.endCell;
  };
  const auto appendRow = [&](int32_t row, int32_t group) {
    std::vector<int32_t> cells;
    flowChildren(row, cells);
    grid.appendRow(row, group);
    for (int32_t child : cells)
      if (!omitWhitespace(child)) appendCell(grid.rows.back(), child);
  };
  const auto appendRows = [&](const std::vector<int32_t>& items, int32_t group) {
    bool anonymous = false;
    for (int32_t child : items) {
      if (omitWhitespace(child)) continue;
      const auto role = tree_.style(child).table.role;
      if (role == kRow) {
        appendRow(child, group);
      } else if (group < 0 && role == kCaption) {
        grid.captions.push_back(child);
      } else if (group < 0 && role == kColumn) {
        column(child, -1);
      } else if (group < 0 && role == kColumnGroup) {
        std::vector<int32_t> columns;
        flowChildren(child, columns);
        bool hasColumns = false;
        for (int32_t item : columns) {
          if (omitWhitespace(item) || tree_.style(item).table.role != kColumn) continue;
          column(item, child);
          hasColumns = true;
        }
        if (!hasColumns) column(-1, child);
      } else if (group < 0 && isGroup(role)) {
        std::vector<int32_t> rows;
        flowChildren(child, rows);
        size_t reserved = grid.rows.size();
        for (int32_t item : rows) {
          if (omitWhitespace(item)) continue;
          if (tree_.style(item).table.role == kRow) {
            appendRow(item, child);
            reserved = grid.rows.size();
          } else {
            if (reserved == grid.rows.size()) grid.appendRow(-1, child);
            appendCell(grid.rows.back(), item);
          }
        }
      } else {
        if (!anonymous) grid.appendRow(-1, group);
        appendCell(grid.rows.back(), child);
        anonymous = true;
        continue;
      }
      anonymous = false;
    }
  };
  std::vector<int32_t> sections;
  for (int32_t child : children)
    if (tree_.style(child).table.role == kHeaderGroup) sections.push_back(child);
  for (int32_t child : children) {
    const auto role = tree_.style(child).table.role;
    if (role != kHeaderGroup && role != kFooterGroup) sections.push_back(child);
  }
  for (int32_t child : children)
    if (tree_.style(child).table.role == kFooterGroup) sections.push_back(child);
  appendRows(sections, -1);

  std::vector<size_t> occupied;
  for (size_t first = 0, end; first < grid.rows.size(); first = end) {
    end = first + 1;
    const auto group = grid.rows[first].group;
    while (end < grid.rows.size() && grid.rows[end].group == group) ++end;
    for (size_t index = first; index < end; ++index) {
      auto& row = grid.rows[index];
      size_t col = 0;
      for (auto& cell : grid.cellsOf(row)) {
        while (col < occupied.size() && occupied[col] > index) ++col;
        cell.column = col;
        cell.rows = cell.rows ? std::min(cell.rows, end - index) : end - index;
        col += cell.span;
        if (grid.tracks.size() < col) grid.tracks.resize(col);
        if (occupied.size() < col) occupied.resize(col);
        std::fill(occupied.begin() + cell.column, occupied.begin() + col, index + cell.rows);
      }
    }
  }
  if (style.table.collapse) {
    const auto colCount = grid.tracks.size(), rowCount = grid.rows.size();
    grid.horizontal.resize(rowCount + 1);
    grid.vertical.resize(colCount + 1);
    const bool rtl = tree_.rightToLeft(node);
    const Side left = rtl ? kRight : kLeft, right = rtl ? kLeft : kRight;
    const auto edges = [&](int32_t owner, size_t c1, size_t c2, size_t r1, size_t r2) {
      if (owner < 0 || c1 == c2 || r1 == r2) return;
      const auto& box = tree_.style(owner);
      const auto& border = box.border;
      const auto role = box.table.role;
      const uint8_t part = role == kCell ? 6 : role == kRow ? 5 : isGroup(role) ? 4
          : role == kColumn ? 3 : role == kColumnGroup ? 2 : 1;
      const uint8_t priority = (2 - std::min<uint8_t>(box.table.borderStroke, 2)) * 8 + part;
      const auto add = [&](std::vector<TableGrid::Border>& line, Side side, size_t start, size_t end) {
        const double half = box.table.hiddenBorders & (1 << side) ? INFINITY : border[side] / 2;
        if (half) line.push_back({start, end, half, owner, side, priority});
      };
      add(grid.horizontal[r1], kTop, c1, c2);
      add(grid.horizontal[r2], kBottom, c1, c2);
      add(grid.vertical[c1], left, r1, r2);
      add(grid.vertical[c2], right, r1, r2);
    };
    edges(node, 0, colCount, 0, rowCount);
    for (bool group : {true, false}) {
      for (size_t first = 0, end; first < colCount; first = end) {
        const int32_t owner = group ? grid.tracks[first].group : grid.tracks[first].column;
        end = first + 1;
        while (end < colCount && owner == (group ? grid.tracks[end].group : grid.tracks[end].column)) ++end;
        edges(owner, first, end, 0, rowCount);
      }
    }
    for (size_t first = 0, end; first < rowCount; first = end) {
      const int32_t group = grid.rows[first].group;
      end = first + 1;
      while (end < rowCount && grid.rows[end].group == group) ++end;
      edges(group, 0, colCount, first, end);
    }
    for (size_t i = 0; i < rowCount; ++i) edges(grid.rows[i].node, 0, colCount, i, i + 1);
    for (size_t i = 0; i < rowCount; ++i)
      for (const auto& cell : grid.cellsOf(grid.rows[i]))
        edges(cell.node, cell.column, cell.column + cell.span, i, i + cell.rows);
    const auto horizontalEdges = [&](Edges& b) {
      return std::pair<double&, double&>{rtl ? b.right : b.left, rtl ? b.left : b.right};
    };
    auto& b = grid.outerBorder;
    b = {style.border[kTop] / 2, style.border[kRight] / 2,
         style.border[kBottom] / 2, style.border[kLeft] / 2};
    auto [startEdge, endEdge] = horizontalEdges(b);
    for (size_t i = 0; i < grid.rows.size(); ++i) {
      for (auto& cell : grid.cellsOf(grid.rows[i])) {
        auto [first, last] = horizontalEdges(cell.border);
        cell.border.top = TableGrid::borderHalf(grid.horizontal[i], cell.column, cell.column + cell.span);
        cell.border.bottom = TableGrid::borderHalf(grid.horizontal[i + cell.rows], cell.column, cell.column + cell.span);
        first = TableGrid::borderHalf(grid.vertical[cell.column], i, i + cell.rows);
        last = TableGrid::borderHalf(grid.vertical[cell.column + cell.span], i, i + cell.rows);
      }
    }
    if (colCount && rowCount) {
      b.top = TableGrid::borderHalf(grid.horizontal.front(), 0, colCount);
      b.bottom = TableGrid::borderHalf(grid.horizontal.back(), 0, colCount);
      startEdge = TableGrid::borderHalf(grid.vertical.front(), 0, rowCount);
      endEdge = TableGrid::borderHalf(grid.vertical.back(), 0, rowCount);
    }
  }
  const Style emptyCell;
  for (size_t index = 0; index < grid.rows.size() && (!grid.fixed || !index); ++index) {
    const auto& row = grid.rows[index];
    for (const auto& cell : grid.cellsOf(row)) {
      const auto col = cell.column + cell.span;
      const Style& s = cell.node >= 0 ? tree_.style(cell.node) : emptyCell;
      const auto child = cell.node >= 0 ? cell.node : row.node >= 0 ? row.node
          : row.group >= 0 ? row.group : node;
      const auto* selected = cell.node >= 0 ? nullptr : &cell.children;
      double min = 0, max = 0;
      if (!grid.fixed) contentWidths(child, min, max, NAN, NAN, selected);
      const auto p = padding(s, NAN);
      const double edges = p.left + p.right + cell.border.left + cell.border.right;
      const double specified = orZero(contentLength(s.width, s.contentBox, edges, NAN));
      min = grid.fixed ? 0 : clampWidth(s, edges, NAN, min) + edges;
      max = clampWidth(s, edges, NAN, std::max(max, specified)) + edges;
      double minSum = (cell.span - 1) * grid.columnGap, maxSum = minSum, percentSum = 0;
      size_t autoTracks = 0;
      for (size_t i = cell.column; i < col; ++i) {
        const auto& track = grid.tracks[i];
        minSum += track.min;
        maxSum += track.max;
        percentSum += track.percent;
        if (!track.specified && !track.percent) ++autoTracks;
      }
      const double percent = s.width.unit == kPercent ? s.width.value : 0;
      const double minExtra = std::max(0.0, min - minSum) / cell.span;
      const double maxExtra = std::max(0.0, max - maxSum) / (autoTracks ? autoTracks : cell.span);
      for (size_t i = cell.column; i < col; ++i) {
        auto& track = grid.tracks[i];
        track.min += minExtra;
        if ((!track.specified && !track.percent) || !autoTracks) {
          track.max += maxExtra;
          track.percent += std::max(0.0, percent - percentSum) / (autoTracks ? autoTracks : cell.span);
          track.specified |= s.width.unit == kPoint && cell.span == 1;
        }
        track.max = std::max(track.min, track.max);
      }
    }
  }
  double availablePercent = 100;
  for (auto& track : grid.tracks) {
    track.percent = std::clamp(track.percent, 0.0, availablePercent);
    availablePercent -= track.percent;
  }
  return grid;
}

void Layout::tableWidths(int32_t node, double& min, double& max,
                         const std::vector<int32_t>* anonymous) {
  measureTable(tableGrid(node, anonymous), min, max);
}

void Layout::measureTable(const TableGrid& grid, double& min, double& max) {
  min = max = grid.tracks.empty() ? 0 : (grid.tracks.size() + 1) * grid.columnGap;
  double fraction = 0, percentWidth = 0, nonPercentWidth = 0;
  for (const auto& track : grid.tracks) {
    min += track.min;
    max += track.max;
    const double ratio = std::min(1 - fraction, track.percent / 100);
    if (ratio > 0) {
      fraction += ratio;
      percentWidth = std::max(percentWidth, track.max / ratio);
    } else {
      nonPercentWidth += track.max;
    }
  }
  if (fraction > 0) {
    const double trackWidth = nonPercentWidth > 0
        ? std::max(percentWidth, nonPercentWidth / (1 - fraction)) : percentWidth;
    max = std::max(max, trackWidth + (grid.tracks.size() + 1) * grid.columnGap);
  }
  for (int32_t caption : grid.captions) {
    double captionMin, captionMax;
    contribution(caption, tree_.style(caption), captionMin, captionMax);
    min = std::max(min, captionMin);
    max = std::max(max, min);
  }
}

Laid Layout::layoutTable(int32_t node, const Style& s, double cbWidth, double cbHeight,
                        double available, std::vector<Pending>& pending) {
  auto grid = tableGrid(node, nullptr);
  double min, max;
  measureTable(grid, min, max);
  const Edges p = s.table.collapse ? Edges{} : padding(s, cbWidth), m = margins(s, cbWidth);
  const Edges b = s.table.collapse ? grid.outerBorder
      : Edges{s.border[kTop], s.border[kRight], s.border[kBottom], s.border[kLeft]};
  const double extra = p.left + p.right + b.left + b.right;
  double width = contentLength(s.width, s.contentBox, extra, cbWidth);
  const double space = (std::isnan(available) ? cbWidth : available) - m.left - m.right - extra;
  if (std::isnan(width)) width = s.width.intrinsic() ? intrinsicWidth(s.width, space, min, max) : std::min(max, space);
  if (s.maxWidth.intrinsic()) width = std::min(width, intrinsicWidth(s.maxWidth, space, min, max));
  if (s.minWidth.intrinsic()) width = std::max(width, intrinsicWidth(s.minWidth, space, min, max));
  width = std::max(min, clampWidth(s, extra, cbWidth, width));
  double height = specifiedHeight(s, p, b, cbHeight);
  if (std::isnan(height) && std::isfinite(resolve(s.minHeight, orZero(cbHeight))))
    height = clampHeight(s, p, b, cbHeight, 0);
  double baseline;
  const Edges insets{p.top + b.top, p.right + b.right, p.bottom + b.bottom, p.left + b.left};
  const double content = tableContents(node, width, height, insets.left, insets.top,
                                       pending, baseline, nullptr, &grid, &insets);
  Laid out{width + extra, content + insets.top + insets.bottom, {}, {}, false, baseline, baseline};
  out.top.add(m.top);
  out.bottom.add(m.bottom);
  return out;
}

double Layout::tableContents(int32_t node, double width, double height, double left, double top,
                            std::vector<Pending>& pending, double& baseline,
                            const std::vector<int32_t>* anonymous, TableGrid* measured,
                            const Edges* insets) {
  TableGrid fresh;
  if (!measured) fresh = tableGrid(node, anonymous);
  auto& grid = measured ? *measured : fresh;
  const auto& s = tree_.style(node);
  const double inner = std::max(0.0, width - (grid.tracks.size() + 1) * grid.columnGap);
  std::array<double, 4> sums{};
  const auto guesses = [&](const TableGrid::Track& track) {
    const double ratio = std::max(track.min, inner * track.percent / 100);
    return std::array<double, 4>{track.min, ratio,
      track.percent ? ratio : track.specified ? track.max : track.min,
      track.percent ? ratio : track.max};
  };
  size_t autos = 0;
  double autoWidth = 0;
  for (const auto& track : grid.tracks) {
    const auto values = guesses(track);
    for (size_t i = 0; i < sums.size(); ++i) sums[i] += values[i];
    if (!track.percent && !track.specified) {
      ++autos;
      autoWidth += track.max;
    }
  }
  size_t upper = 1;
  while (upper + 1 < sums.size() && sums[upper] < inner) ++upper;
  const double difference = sums[upper] - sums[upper - 1];
  const double fraction = difference > 0 ? std::clamp((inner - sums[upper - 1]) / difference, 0.0, 1.0) : 0;
  const double extra = std::max(0.0, inner - sums.back());
  std::vector<double> positions{0};
  double running = 0;
  for (auto& track : grid.tracks) {
    const auto values = guesses(track);
    double size = values[upper - 1] + (values[upper] - values[upper - 1]) * fraction;
    if (!track.percent && !track.specified && autos)
      size += extra * (!grid.fixed && autoWidth > 0 ? track.max / autoWidth : 1.0 / autos);
    else if (!autos)
      size += extra * (sums.back() > 0 ? values.back() / sums.back() : 1.0 / grid.tracks.size());
    running += size;
    const double end = std::trunc((running + 1e-9) * 64) / 64;
    running += grid.columnGap;
    positions.push_back(end + grid.columnGap);
  }
  const double gridWidth = positions.back() - (grid.tracks.empty() ? 0 : grid.columnGap);
  const bool rtl = tree_.rightToLeft(node);
  const auto spanWidth = [&](size_t col, size_t span) {
    return positions[col + span] - positions[col] - grid.columnGap;
  };
  const auto spanLeft = [&](size_t col, size_t span) {
    return rtl ? gridWidth - positions[col] - spanWidth(col, span) : positions[col];
  };
  const Style emptyCell;
  const auto layoutCell = [&](TableGrid::Row& row, TableGrid::Cell& cell, double x, double y,
                              double allocated, double offset, bool place) {
    const bool anonymous = cell.node < 0;
    const auto child = !anonymous ? cell.node : row.node >= 0 ? row.node : row.group >= 0 ? row.group : node;
    const Style& cellStyle = anonymous ? emptyCell : tree_.style(child);
    const auto p = padding(cellStyle, width);
    const auto b = cell.border;
    const double cellWidth = spanWidth(cell.column, cell.span);
    const double bodyWidth = std::max(0.0, cellWidth - p.left - p.right - b.left - b.right);
    const double vertical = p.top + p.bottom + b.top + b.bottom;
    const double cellHeight = contentLength(cellStyle.height, cellStyle.contentBox, vertical, height);
    const double bodyHeight = allocated - vertical;
    double last, first;
    Margin unusedTop, unusedBottom;
    bool through;
    std::vector<Pending> innerPending;
    Layout cellLayout(tree_, child);
    const double body = cellLayout.flow(child, bodyWidth,
        place && (std::isfinite(height) || std::isfinite(cellHeight)) ? std::max(0.0, bodyHeight) : NAN,
        p.left + b.left + (anonymous ? x : 0),
        p.top + b.top + offset + (anonymous ? y : 0),
        false, false, unusedTop, unusedBottom, through, innerPending, last, &first,
        false, anonymous ? &cell.children : nullptr);
    if (!place) {
      cell.height = std::max(body, orZero(cellHeight)) + vertical;
      cell.contentHeight = body + vertical;
      cell.baseline = first;
    } else if (anonymous) {
      pending.insert(pending.end(), innerPending.begin(), innerPending.end());
    } else {
      Laid laid{cellWidth, allocated, {}, {}, false};
      placeChild(child, cellStyle, x, y, laid, cellWidth, allocated, rtl,
                 innerPending, pending);
    }
  };
  for (auto& row : grid.rows) {
    row.collapsed = (row.node >= 0 && tree_.style(row.node).collapseVisibility) ||
        (row.group >= 0 && tree_.style(row.group).collapseVisibility);
    row.height = row.node >= 0 ? orZero(resolve(tree_.style(row.node).height, height)) : 0;
    double below = 0;
    for (auto& cell : grid.cellsOf(row)) {
      layoutCell(row, cell, 0, 0, NAN, 0, false);
      if (cell.rows == 1) row.height = std::max(row.height, cell.height);
      if (!std::isnan(cell.baseline) &&
          (cell.node < 0 || tree_.style(cell.node).table.align == kCellBaseline)) {
        row.hasBaseline = true;
        row.baseline = std::max(row.baseline, cell.baseline);
        if (cell.rows == 1) below = std::max(below, cell.contentHeight - cell.baseline);
      }
    }
    row.height = std::max(row.height, row.baseline + below);
  }
  for (size_t i = 0; i < grid.rows.size(); ++i) {
    for (const auto& cell : grid.cellsOf(grid.rows[i])) {
      if (cell.rows <= 1) continue;
      double size = (cell.rows - 1) * grid.rowGap;
      for (size_t n = i; n < i + cell.rows; ++n) size += grid.rows[n].height;
      if (size < cell.height) grid.rows[i + cell.rows - 1].height += cell.height - size;
    }
  }
  for (size_t first = 0, end; first < grid.rows.size(); first = end) {
    const auto group = grid.rows[first].group;
    end = first + 1;
    while (end < grid.rows.size() && grid.rows[end].group == group) ++end;
    if (group < 0) continue;
    const double specified = orZero(resolve(tree_.style(group).height, height));
    double size = (end - first - 1) * grid.rowGap;
    for (size_t i = first; i < end; ++i) size += grid.rows[i].height;
    const double extra = std::max(0.0, specified - size) / (end - first);
    for (size_t i = first; i < end; ++i) grid.rows[i].height += extra;
  }
  size_t visibleRows = 0;
  double gridHeight = 0;
  for (const auto& row : grid.rows) {
    if (row.collapsed) continue;
    ++visibleRows;
    gridHeight += row.height;
  }
  if (visibleRows) gridHeight += (visibleRows + 1) * grid.rowGap;
  const double extraHeight = visibleRows ? std::max(0.0, orZero(height) - gridHeight) / visibleRows : 0;
  const Edges tablePadding = anonymous ? Edges{} : padding(s, width);
  const double right = anonymous ? 0 : insets ? insets->right : tablePadding.right + s.border[kRight];
  const double bottomEdge = anonymous ? 0 : insets ? insets->bottom : tablePadding.bottom + s.border[kBottom];
  const double captionWidth = anonymous ? width : width + left + right;
  const double captionLeft = anonymous ? left : 0;
  double y = anonymous ? top : 0;
  const auto captions = [&](bool bottom) {
    for (int32_t caption : grid.captions) {
      const auto& style = tree_.style(caption);
      if (style.table.captionBottom != bottom) continue;
      std::vector<Pending> innerPending;
      const auto laid = layoutChild(caption, style, captionWidth, NAN, innerPending,
                                    captionWidth, false, false);
      const auto m = margins(style, captionWidth);
      y += laid.top.value();
      placeChild(caption, style, captionLeft + horizontalMargin(style, m, captionWidth, laid.width, rtl),
                 y, laid, captionWidth, NAN, rtl, innerPending, pending);
      y += laid.height + laid.bottom.value();
    }
  };
  captions(false);
  if (!anonymous) y += top;
  const double gridTop = y;
  const double gridLeft = left + grid.columnGap;
  std::vector<double> rows{gridTop + (visibleRows ? grid.rowGap : 0)};
  for (const auto& row : grid.rows)
    rows.push_back(rows.back() + (row.collapsed ? 0 : row.height + extraHeight + grid.rowGap));
  if (!grid.horizontal.empty() && !grid.tracks.empty() && !grid.rows.empty()) {
    std::vector<CollapsedBorder> borders;
    const auto column = [&](size_t i) { return gridLeft + (rtl ? gridWidth - positions[i] : positions[i]); };
    const auto crossingHalf = [](const TableGrid::BorderLines& across, size_t line, size_t at) {
      return TableGrid::borderHalf(across[line], at ? at - 1 : 0, at + 1);
    };
    const auto segments = [&](const TableGrid::BorderLines& lines, const TableGrid::BorderLines& across,
                              size_t count, bool horizontal) {
      for (size_t line = 0; line < lines.size(); ++line) {
        if (lines[line].empty()) continue;
        for (size_t first = 0, end; first < count; first = end) {
          const auto* edge = TableGrid::winner(lines[line], first, first + 1);
          end = first + 1;
          if (!edge || !std::isfinite(edge->half)) continue;
          while (end < count && edge == TableGrid::winner(lines[line], end, end + 1)) ++end;
          const double start = crossingHalf(across, first, line);
          const double finish = crossingHalf(across, end, line);
          const double half = edge->half;
          const double a = horizontal ? column(first) : rows[first];
          const double b = horizontal ? column(end) : rows[end];
          const double low = std::min(a, b) - (a <= b ? start : finish);
          const double high = std::max(a, b) + (a <= b ? finish : start);
          const InlineRect rect = horizontal ? InlineRect{low, rows[line] - half, high - low, half * 2}
              : InlineRect{column(line) - half, low, half * 2, high - low};
          borders.push_back({rect, edge->owner, edge->side});
        }
      }
    };
    segments(grid.horizontal, grid.vertical, grid.tracks.size(), true);
    segments(grid.vertical, grid.horizontal, grid.rows.size(), false);
    tree_.collapsedBorders(node, std::move(borders), true);
  } else if (!anonymous && s.table.collapse) {
    tree_.collapsedBorders(node, {}, false);
  }
  baseline = NAN;
  for (size_t i = 0; i < grid.rows.size(); ++i) {
    if (grid.rows[i].collapsed) continue;
    baseline = grid.rows[i].hasBaseline ? rows[i] + grid.rows[i].baseline : rows[i + 1] - grid.rowGap;
    break;
  }
  for (size_t first = 0, end; first < grid.rows.size(); first = end) {
    const auto group = grid.rows[first].group;
    end = first + 1;
    while (end < grid.rows.size() && grid.rows[end].group == group) ++end;
    double sectionHeight = height;
    if (group >= 0) {
      const auto& groupStyle = tree_.style(group);
      sectionHeight = resolve(groupStyle.height, height);
      double dx = 0, dy = 0;
      relativeOffset(groupStyle, gridWidth, height, rtl, dx, dy);
      tree_.place(group, gridLeft + dx, rows[first] + dy, gridWidth,
                  std::max(0.0, rows[end] - rows[first] - grid.rowGap));
    }
    for (size_t i = first; i < end; ++i) {
      auto& row = grid.rows[i];
      const double x = group >= 0 ? 0 : gridLeft;
      const double rowTop = rows[i] - (group >= 0 ? rows[first] : 0);
      if (row.node >= 0) {
        double dx = 0, dy = 0;
        relativeOffset(tree_.style(row.node), gridWidth, sectionHeight, rtl, dx, dy);
        tree_.place(row.node, x + dx, rowTop + dy, gridWidth, row.collapsed ? 0 : row.height + extraHeight);
      }
      for (auto& cell : grid.cellsOf(row)) {
        const double allocated = std::max(0.0, rows[i + cell.rows] - rows[i] - grid.rowGap);
        const auto align = cell.node >= 0 ? tree_.style(cell.node).table.align : kCellBaseline;
        const double room = std::max(0.0, allocated - cell.contentHeight);
        const double offset = align == kCellMiddle ? room / 2 : align == kCellBottom ? room
            : align == kCellBaseline && !std::isnan(cell.baseline) ? row.baseline - cell.baseline : 0;
        layoutCell(row, cell, spanLeft(cell.column, cell.span) + (row.node < 0 ? x : 0),
                   row.node < 0 ? rowTop : 0, allocated, offset, true);
      }
    }
  }
  y = rows.back();
  if (!visibleRows) y = gridTop + orZero(height);
  const double columnsHeight = std::max(0.0, y - gridTop - 2 * grid.rowGap);
  for (size_t start = 0, end; start < grid.tracks.size(); start = end) {
    const auto group = grid.tracks[start].group;
    end = start + 1;
    if (group >= 0) {
      while (end < grid.tracks.size() && grid.tracks[end].group == group) ++end;
      tree_.place(group, gridLeft + spanLeft(start, end - start), gridTop + grid.rowGap,
                  spanWidth(start, end - start), columnsHeight);
    }
    for (size_t i = start, j; i < end; i = j) {
      j = i + 1;
      const auto column = grid.tracks[i].column;
      if (column < 0) continue;
      while (j < end && grid.tracks[j].column == column) ++j;
      const double x = spanLeft(i, j - i) + (group >= 0 ? -spanLeft(start, end - start) : gridLeft);
      tree_.place(column, x, group >= 0 ? 0 : gridTop + grid.rowGap,
                  spanWidth(i, j - i), columnsHeight);
    }
  }
  y += bottomEdge;
  captions(true);
  return y - top - bottomEdge;
}

}  // namespace

bool widthIndependentInlineItems(Tree& tree, int32_t parent, bool rtl, std::vector<InlineItem>& items) {
  const auto dependsOnWidth = [](Length value) { return value.unit == kPercent && value.value != 0; };
  for (int32_t index = 0, count = tree.childCount(parent); index < count; ++index) {
    const auto child = tree.child(parent, index);
    const auto& style = tree.style(child);
    if (style.display == kNone) continue;
    if (style.display == kContents) {
      if (!widthIndependentInlineItems(tree, child, rtl, items)) return false;
      continue;
    }
    if (style.position == kAbsolute || style.floatSide || style.initialLetter.size > 0 || style.table.role >= kRowGroup)
      return false;
    if (style.display == kText) {
      items.push_back({InlineItem::kRun, false, physicalFloatSide(style.clear, rtl), child});
      continue;
    }
    if (style.display != kInline || style.replaced ||
        dependsOnWidth(style.margin[kLeft]) || dependsOnWidth(style.margin[kRight]) ||
        dependsOnWidth(style.padding[kLeft]) || dependsOnWidth(style.padding[kRight])) return false;
    items.push_back(inlineEdge(style, child, NAN, rtl, false));
    if (!widthIndependentInlineItems(tree, child, rtl, items)) return false;
    items.push_back(inlineEdge(style, child, NAN, rtl, true));
  }
  return true;
}

void relativeOffset(const Style& s, double cbWidth, double cbHeight, bool rtl,
                    double& dx, double& dy) {
  if (s.position != kRelative) return;
  const double left = resolve(s.inset[kLeft], cbWidth);
  const double right = resolve(s.inset[kRight], cbWidth);
  const double top = resolve(s.inset[kTop], cbHeight);
  const double bottom = resolve(s.inset[kBottom], cbHeight);
  if (!std::isnan(right) && (rtl || std::isnan(left))) dx = -right;
  else dx = orZero(left);
  dy = !std::isnan(top) ? top : !std::isnan(bottom) ? -bottom : 0;
}

Size resolveReplacedSize(IntrinsicSize source, Size preferred, Size minimum, Size maximum,
                         double ratio, Size ratioInsets) {
  Size intrinsic = source.size;
  if (ratio > 0) {
    intrinsic.width += ratioInsets.width;
    intrinsic.height = intrinsic.width / ratio;
    preferred.width += ratioInsets.width;
    preferred.height += ratioInsets.height;
    minimum.width += ratioInsets.width;
    minimum.height += ratioInsets.height;
    maximum.width += ratioInsets.width;
    maximum.height += ratioInsets.height;
  } else {
    ratioInsets = {0, 0};
    ratio = source.ratio;
  }
  const auto max = [](double min, double max) {
    return std::isnan(max) ? INFINITY : std::max(min, max);
  };
  maximum = {max(minimum.width, maximum.width), max(minimum.height, maximum.height)};
  const auto clampW = [&](double value) { return std::clamp(value, minimum.width, maximum.width); };
  const auto clampH = [&](double value) { return std::clamp(value, minimum.height, maximum.height); };
  const bool autoWidth = std::isnan(preferred.width), autoHeight = std::isnan(preferred.height);
  Size used;
  if (autoWidth && autoHeight) {
    if (ratio > 0 && intrinsic.width > 0 && intrinsic.height > 0) {
      // css 2 10.4: preserve the ratio unless the axes' constraints conflict
      const double low = std::max(minimum.width / intrinsic.width, minimum.height / intrinsic.height);
      const double high = std::min(maximum.width / intrinsic.width, maximum.height / intrinsic.height);
      const double scale = low > 1 && high < 1 ? 1 : low > 1 ? low : high < 1 ? high : 1;
      intrinsic.width *= scale;
      intrinsic.height *= scale;
    }
    used = {clampW(intrinsic.width), clampH(intrinsic.height)};
  } else if (autoWidth) {
    const double height = clampH(preferred.height);
    used = {clampW(ratio > 0 ? height * ratio : intrinsic.width), height};
  } else {
    const double width = clampW(preferred.width);
    const double height = autoHeight ? (ratio > 0 ? width / ratio : intrinsic.height) : preferred.height;
    used = {width, clampH(height)};
  }
  return {used.width - ratioInsets.width, used.height - ratioInsets.height};
}

double layoutContents(Tree& tree, int32_t root, double width, double height,
                      const double inset[4], double positionedHeight, double* firstBaseline,
                      ContainingBlock* containing) {
  Layout layout(tree, root);
  std::vector<Pending> pending;
  Margin unusedTop, unusedBottom;
  bool through;
  double baseline;
  const double laid = layout.flow(root, width, height, inset[kLeft], inset[kTop], false, false,
                                     unusedTop, unusedBottom, through, pending, baseline, firstBaseline);
  // the padding box: the content box and the padding inside the border
  const Style& s = tree.style(root);
  if (s.centersContent && height > laid)
    layout.flowCentered(root, width, height, inset[kLeft], inset[kTop] + (height - laid) / 2, pending, 0,
                        baseline, firstBaseline);
  const double content = std::isnan(s.containedSize.height) ? laid : s.containedSize.height;
  if (containing) {
    containing->used = !pending.empty();
    for (Pending& entry : pending) {
      entry.staticX += containing->rootOrigin.x;
      entry.staticY += containing->rootOrigin.y;
      entry.parentX += containing->rootOrigin.x;
      entry.parentY += containing->rootOrigin.y;
    }
    layout.resolvePending(pending, containing->box.x, containing->box.y,
                          containing->box.width, containing->box.height, containing->rtl);
  } else {
    const double left = s.border[kLeft], top = s.border[kTop];
    const double containingHeight = std::isnan(positionedHeight)
        ? (std::isnan(height) ? content : height) : positionedHeight;
    layout.resolvePending(pending, left, top,
                          width + inset[kLeft] + inset[kRight] - left - s.border[kRight],
                          containingHeight + inset[kTop] + inset[kBottom] - top - s.border[kBottom],
                          tree.rightToLeft(root));
  }
  return content;
}

void layoutPositioned(Tree& tree, int32_t node, const InlineRect& containing,
                      InlinePoint staticPosition, InlinePoint parent, bool rtl, bool staticRight) {
  Layout(tree, node).placeAbsolute({node, staticPosition.x, staticPosition.y, parent.x, parent.y,
                                  staticRight}, containing.width, containing.height,
                                  containing.x, containing.y, rtl);
}

void contentWidths(Tree& tree, int32_t root, double& min, double& max, double height) {
  Layout(tree).contentWidths(root, min, max, NAN, NAN, nullptr, height);
}

}  // namespace peach_block
