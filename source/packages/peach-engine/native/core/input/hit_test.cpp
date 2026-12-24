#include "hit_test.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "../../scene_table.h"
#include "../../scene_geometry.h"
#include "../../scene_paint_matrix.h"
#include "../../layout/layout.h"
#include "../../paint/paint_facts.h"
#include "../../paint/portal_frame.h"
#include "../../paint/walk_order.h"
#include "../style/visual_style.h"
#include "../scene_slots.h"
#include "../node_record.h"
#include "../node_stacking.h"
#include "../uikit_commit.h"

namespace peach::hit {
namespace {

using namespace peach_scene;

const Record kEmpty;
std::vector<peach_node> dirtyHandle;
std::vector<int> dirtySlots;
std::vector<peach_node> dirtyList;
std::vector<int> bound_scrolls;
std::vector<uint8_t> bound_scroll_present;

const peach_portals::FramePlan& portalPlanForInput(int root) {
  if (root < 0) {
    static const peach_portals::FramePlan empty;
    return empty;
  }
  const auto& clocks = peach_core_scene::sceneSlots().clocks;
  return peach_portals::prepareFramePlan(root, clocks[0], clocks[3], clocks[5]);
}

const int32_t* ints(int slot) { return scene_integers + slot * kI32Stride; }
const double* doubles(int slot) { return scene_doubles + slot * kF64Stride; }
bool hiddenLayer(int slot) { return (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeHidden) != 0; }

bool hasContextPress(int slot) {
  auto fn = controller_hit_hooks().handlesContextPress;
  return fn && fn(peach_core_scene::sceneSlots().handle(slot));
}

bool hasMenuTap(int slot) {
  auto fn = controller_hit_hooks().handlesTap;
  return fn && fn(peach_core_scene::sceneSlots().handle(slot));
}

using Point = ScreenPoint;

// inverseTransformPoint: the point in the box's untransformed space through
// T(x, y) * L * T(-x, -y) with L as presented, NaN where the matrix is
// singular or the point lies behind the perspective horizon
Point inverseTransform(Host& host, bool presenting, int slot, uint32_t flags, double px, double py,
                       double x, double y) {
  const int32_t sceneFlags = ints(slot)[kFlags];
  if (!(sceneFlags & kTransform)) return {px, py};
  const double* l = doubles(slot) + kMatrix;
  double presented[9];
  if ((sceneFlags & kPresentedBox) || (presenting && (flags & kAnimatedTransform))) {
    if (!host.presentedMatrix(slot, presented)) return {px, py};
    l = presented;
  }
  l = canvasNoteMatrix(slot, l, presented);
  const double m0 = l[0] + x * l[6];
  const double m1 = l[1] + x * l[7];
  const double m3 = l[3] + y * l[6];
  const double m4 = l[4] + y * l[7];
  const double matrix[] = {
      m0, m1, l[2] + x * l[8] - m0 * x - m1 * y,
      m3, m4, l[5] + y * l[8] - m3 * x - m4 * y,
      l[6], l[7], l[8] - l[6] * x - l[7] * y,
  };
  return unprojectPoint(matrix, px, py);
}

// contentShapeContainsPoint for the analytic shapes
bool shapeContains(uint32_t shape, Point p, double x, double y, double w, double h) {
  if (!(w > 0 && h > 0)) return false;
  switch (shape) {
    case kShapeCircle:
      return std::hypot(p.x - (x + w / 2), p.y - (y + h / 2)) <= std::fmin(w, h) / 2;
    case kShapeRect:
      return p.x >= x && p.x <= x + w && p.y >= y && p.y <= y + h;
    case kShapeEllipse:
      return std::pow((p.x - (x + w / 2)) / (w / 2), 2) +
                 std::pow((p.y - (y + h / 2)) / (h / 2), 2) <=
             1;
    case kShapeCapsule: {
      const double radius = std::fmin(w, h) / 2;
      const double centerX = x + w / 2, centerY = y + h / 2;
      const double halfSpan = std::fmax(w, h) / 2 - radius;
      const double along = w >= h ? p.x - centerX : p.y - centerY;
      const double across = w >= h ? p.y - centerY : p.x - centerX;
      return std::hypot(along - std::fmax(-halfSpan, std::fmin(halfSpan, along)), across) <=
             radius;
    }
  }
  return false;
}

// an empty box takes no touch, as CGRectContainsPoint and android's Rect.contains answer
bool rectContains(Point p, double x, double y, double w, double h, const Record& record) {
  const double maxX = x + w + record.slop[1];
  const double maxY = y + h + record.slop[2];
  if (!(maxX > x - record.slop[3] && maxY > y - record.slop[0])) return false;
  const bool exclusive = record.flags & kMaxEdgesExclusive;
  return p.x >= x - record.slop[3] && (exclusive ? p.x < maxX : p.x <= maxX) &&
         p.y >= y - record.slop[0] && (exclusive ? p.y < maxY : p.y <= maxY);
}

// swiftui samples a touch in 4pt rings; the stored text hit reaches the 16pt ring
constexpr int kTouchRings = 4;
constexpr double kTouchRingStep = 4;
constexpr double kTouchExtent = kTouchRings * kTouchRingStep;
const auto kSwiftUITextTouchSamples = [] {
  std::array<Point, 2 * kTouchRings * (kTouchRings + 1)> offsets{};
  size_t index = 0;
  for (int ring = 1; ring <= kTouchRings; ring++) {
    const int count = 4 * ring;
    const double distance = kTouchRingStep * ring;
    for (int sample = 0; sample < count; sample++) {
      const double angle = 2 * std::numbers::pi * sample / count;
      offsets[index++] = {distance * std::cos(angle), distance * std::sin(angle)};
    }
  }
  return offsets;
}();

bool textContainsTouch(Point p, double width, double height) {
  if (p.x >= 0 && p.x <= width && p.y >= 0 && p.y <= height) return true;
  for (const Point offset : kSwiftUITextTouchSamples) {
    const double x = p.x + offset.x;
    const double y = p.y + offset.y;
    if (x >= 0 && x <= width && y >= 0 && y <= height) return true;
  }
  return false;
}

bool drawsTextAt(int slot, double px, double py, bool samplesTouch, int depth = 0) {
  if (depth >= 512) return false;
  const double extent = samplesTouch ? kTouchExtent : 0;
  for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
    const uint32_t flags = get(child).flags;
    if ((flags & kView) && peach_style_store::visualDisplay(child) == 2) {
      if (drawsTextAt(child, px, py, samplesTouch, depth + 1)) return true;
      continue;
    }
    const double* d = doubles(child);
    const double x = d[kX], y = d[kY];
    const double width = d[kWidth], height = d[kHeight];
    if (px < x - extent || px > x + width + extent ||
        py < y - extent || py > y + height + extent)
      continue;
    if ((flags & kText) &&
        (!samplesTouch || textContainsTouch({px - x, py - y}, width, height)))
      return true;
    if ((flags & kView) && (flags & (kSwiftUIFrame | kSwiftUILayout)) &&
        drawsTextAt(child, px - x, py - y, samplesTouch, depth + 1))
      return true;
  }
  return false;
}

// fabric may place individual descendants of an adopted react branch in
// a parallel uikit container. its empty space belongs to the authored branch.
bool onlyPlacesSiblingContent(int slot) {
  const int parent = ints(slot)[kParent];
  int host = ints(slot)[kFirstChild];
  if (parent < 0 || host < 0) return false;
  for (; host >= 0; host = ints(host)[kNextSibling]) {
    if (!(ints(host)[kFlags] & kHoistHost) || ints(host)[kFirstChild] >= 0 ||
        size_t(host) >= peach_paint::cssStackingMembers.size()) return false;
    const auto& members = peach_paint::cssStackingMembers[host];
    if (members.empty()) return false;
    for (const int child : members) {
      if (peach_paint::nativePlacementParent(child) != host) return false;
      int at = ints(child)[kParent];
      while (at >= 0 && at != slot && at != parent) at = ints(at)[kParent];
      if (at != parent) return false;
    }
  }
  return true;
}

bool gapTakesNoTouch(int slot, double px, double py) {
  const Record& record = get(slot);
  const uint32_t flags = record.flags;
  if (!(flags & kView) || ((flags >> kShapeShift) & kShapeMask) != kShapeNone ||
      (flags & (kDrawsFill | kPaintedBox)))
    return false;
  if (!(flags & kHitDrawnOnly)) {
    if ((flags & kResponder) || record.localTouchPhases || hasContextPress(slot) || hasMenuTap(slot)) return false;
    if (!record.press && !record.gesture && !(flags & (kScrollView | kTextInputHost)) &&
        !ints(slot)[kPaintBits] && onlyPlacesSiblingContent(slot)) return true;
    bool inside = false;
    for (int ancestor = ints(slot)[kParent]; ancestor >= 0 && !inside;
         ancestor = ints(ancestor)[kParent])
      inside = get(ancestor).flags & kHitDrawnOnly;
    if (!inside)
      return (flags & (kSwiftUILayout | kSwiftUIFrame)) &&
             !drawsTextAt(slot, px, py, flags & kSwiftUITapTarget);
  }
  const double* d = doubles(slot);
  return !(px < record.padding[0] || px > d[kWidth] - record.padding[1] ||
           py < record.padding[2] || py > d[kHeight] - record.padding[3]);
}

// a native box that only places a react view. that view keeps its authored children here, while
// fabric may mount them beside it, so uikit's answer for the box says nothing about them.
bool placesReactView(int slot) {
  if (size_t(slot) >= peach_paint::cssStackingMembers.size()) return false;
  const auto& members = peach_paint::cssStackingMembers[slot];
  return std::any_of(members.begin(), members.end(),
                     [&](int child) { return peach_paint::nativePlacementParent(child) == slot; });
}

struct Walk {
  Host& host;
  const Query& query;
  int portalRoot;
  int hostedRoot;
};

// fabric can mount the children of a layout-only view without mounting its box.
bool hasPointerBox(int slot, uint32_t flags) {
  if (!(flags & kView) || peach_paint::nativePlacementParent(slot) >= 0) return true;
  auto& table = peach_core_scene::sceneSlots();
  const auto handle = table.handle(slot);
  const auto* record = table.record(handle);
  return (record && record->fabricPlacedRemotely) || peach_node_stacking::formsView(handle);
}

uint32_t pointerEvents(int slot, int styled) {
  if (hiddenLayer(slot)) return kPointerNone;
  return styled < 0 ? get(slot).flags & kPointerMask : uint32_t(styled);
}

bool inheritsCssPointerNone(int slot) {
  for (int at = ints(slot)[kParent]; at >= 0; at = ints(at)[kParent]) {
    const auto flags = get(at).flags;
    if (flags & kPortalView) break;
    if (flags & kCssPointerNone) return true;
    if (peach_style_store::visualPointerEvents(at) == int(kPointerAuto)) break;
  }
  return false;
}

bool hoistedAncestorBlocksHit(const Walk& walk, int host, int child) {
  for (int at = ints(child)[kParent]; at >= 0 && at != host; at = ints(at)[kParent]) {
    const uint32_t flags = get(at).flags;
    if (hiddenRecord(at, flags)) return true;
    if (flags & kPortalView) break;
    if (at == walk.query.exclude) return true;
    const int display = peach_style_store::visualDisplay(at);
    if (display == 1) return true;
    const uint32_t mode = pointerEvents(at, peach_style_store::visualPointerEvents(at));
    if (mode == kPointerNone || (mode == kPointerBoxOnly && display != 2)) return true;
    if (walk.query.minimumOpacity > 0 && !(doubles(at)[kOpacity] >= walk.query.minimumOpacity))
      return true;
  }
  return false;
}

bool visit(Walk& walk, int slot, double px, double py, double parentX, double parentY,
           bool inheritsNone, Result& out);

// firstChildHit: a host's hosted portals, then its children topmost first
bool childHit(Walk& walk, int slot, double px, double py, double childX, double childY,
              bool inheritsNone, Result& out) {
  if (ints(slot)[kFlags] & peach_scene::kPortalHost) {
    if (const std::vector<int32_t>* portals = walk.host.hostedPortals(slot)) {
      for (size_t index = portals->size(); index-- > 0;) {
        const int portal = (*portals)[index];
        if (portal < 0) continue;
        const int previousRoot = walk.portalRoot, previousHosted = walk.hostedRoot;
        walk.portalRoot = walk.hostedRoot = portal;
        const bool hit = visit(walk, portal, px, py, childX - doubles(portal)[kX],
                               childY - doubles(portal)[kY], false, out);
        walk.portalRoot = previousRoot;
        walk.hostedRoot = previousHosted;
        if (hit) return true;
      }
    }
  }
  const std::vector<int32_t>& order = walk.host.paintOrder(slot);
  const bool hoistHost = ints(slot)[kFlags] & kHoistHost;
  for (size_t index = order.size(); index-- > 0;) {
    const int child = order[index];
    // a view a native owner mounts hits as that owner's subview, apart from its React ancestors
    const bool hoisted = ints(child)[kParent] != slot && peach_paint::nativePlacementParent(child) != slot;
    if (hoisted && hoistedAncestorBlocksHit(walk, slot, child)) continue;
    double x = childX, y = childY;
    if (hoistHost) walk.host.entryOrigin(slot, child, x, y);
    const bool childInheritsNone = hoisted ? inheritsCssPointerNone(child) : inheritsNone;
    if (visit(walk, child, px, py, x, y, childInheritsNone, out)) return true;
  }
  return false;
}

bool visit(Walk& walk, int slot, double px, double py, double parentX, double parentY,
           bool inheritsNone, Result& out) {
  const auto* i = ints(slot);
  if (i[kTextRole] == kTextFragment) return false;
  const Record& record = get(slot);
  const uint32_t flags = record.flags;
  if (hiddenRecord(slot, flags)) return false;
  const bool portalView = flags & kPortalView;
  if (portalView && slot != walk.portalRoot) return false;
  if (slot == walk.query.exclude) return false;
  const int styled = peach_style_store::visualPointerEvents(slot);
  const bool cssNone = (flags & kCssPointerNone) || (inheritsNone && styled != int(kPointerAuto));
  const uint32_t authored = pointerEvents(slot, styled);
  const uint32_t mode = cssNone && authored == kPointerAuto ? kPointerBoxNone : authored;
  const int display = peach_style_store::visualDisplay(slot);
  if (mode == kPointerNone || display == 1) return false;
  if (walk.query.minimumOpacity > 0) {
    double opacity = doubles(slot)[kOpacity];
    if (peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor) {
      const auto& caption = peach_paint::canvasProps(slot);
      if (caption.labelWidth >= 0) opacity *= caption.anchorOpacity(canvasCameraScale(slot));
    }
    if (!(opacity >= walk.query.minimumOpacity)) return false;
  }
  if (portalView && slot != walk.hostedRoot) parentX = parentY = 0;

  const double* d = doubles(slot);
  const double x = parentX + d[kX];
  double y = parentY + d[kY];
  if (flags & kSticky) y += walk.host.stickyTranslateY(slot);
  const double w = d[kWidth], h = d[kHeight];
  const Point local =
      inverseTransform(walk.host, walk.query.presenting, slot, flags, px, py, x, y);
  // a compiled view can reject its entire subtree, even when a drawn subview covers the point.
  if ((flags & kUIKitHitTest) && !placesReactView(slot)) {
    std::array point{local.x - x, local.y - y};
    if (peach_uikit::input(peach_core_scene::sceneSlots().handle(slot), peach_uikit::Input::hitTest,
                           0, std::as_writable_bytes(std::span(point))) == 0) return false;
  }
  const uint32_t shape = (flags >> kShapeShift) & kShapeMask;
  bool inBounds;
  if (shape == kShapeNone) {
    inBounds = rectContains(local, x, y, w, h, record);
  } else {
    inBounds = shape >= kShapePath
                   ? walk.host.shapeContains(slot, local.x, local.y, x, y)
                   : shapeContains(shape, local, x, y, w, h);
    // the view's content is hit-tested inside its shape only
    if (!inBounds) return false;
  }
  const bool contents = display == 2;
  const bool contentsPressable = contents && (flags & kContentsPressable);
  const bool root = flags & kRoot;
  // a textkit inline text run has no native view; its paragraph targets it
  const int parent = i[kParent];
  const bool nativeBox = !(parent >= 0 && walk.query.textKit && (flags & kIOSInlineText) &&
                           (get(parent).flags & kText) && !(get(parent).flags & kTextInputHost));
  const bool ownVisible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
  const bool ownGeometry =
      ownVisible && nativeBox && (inBounds || ((flags & kSvgShape) &&
                                 walk.host.svgContains(slot, local.x, local.y, x, y)));
  const auto self = [&] {
    out = {slot, local.x - x, local.y - y};
    return true;
  };

  if (mode == kPointerBoxOnly && !contents) return !cssNone && ownGeometry && !root && self();
  if (!cssNone && contentsPressable && ownVisible && inBounds && !root &&
      ((flags & kResponder) || record.localTouchPhases || hasContextPress(slot) || hasMenuTap(slot))) return self();
  const bool clips = i[kFlags] & kOverflowClip;
  const int clipAxis = i[kOverflowClipAxis];
  const bool clipsCss = clips && (clipAxis != ClipBoth || peach_layout::usesCssLayout(slot));
  const bool borderClip = i[kPaintBits] & kPaintClipBorderBox;
  const auto customClip = clips && !clipsCss && !borderClip
      ? customOverflowClipInsets(slot, d + kBorderWidths) : std::nullopt;
  if (!inBounds && ((clips && !clipsCss && !customClip) || (flags & kScrollView)) &&
      !((flags & kScrollView) && !(w > 0 && h > 0) && walk.host.degenerateClip(slot)))
    return false;

  bool visibleChildren = true;
  if (clipsCss || customClip) {
    const auto edges = customClip ? *customClip : overflowClipInsets(slot, d + kBorderWidths, borderClip);
    visibleChildren =
        (clipAxis == ClipY || (local.x >= x + edges[3] && local.x < x + w - edges[1])) &&
        (clipAxis == ClipX || (local.y >= y + edges[0] && local.y < y + h - edges[2]));
  }

  const double zoom = d[kZoomScale];
  const double childX = x - d[kScrollX], childY = y - d[kScrollY];
  const bool zoomed = std::isfinite(zoom) && zoom > 0 && zoom != 1;
  const double childPX = zoomed ? (local.x - childX) / zoom + childX : local.x;
  const double childPY = zoomed ? (local.y - childY) / zoom + childY : local.y;
  if (visibleChildren && childHit(walk, slot, childPX, childPY, childX, childY, cssNone, out)) return true;

  if (mode == kPointerBoxNone) return false;
  if ((flags & kText) && ownGeometry) {
    double inlineX, inlineY;
    const int run = walk.host.inlineText(slot, local.x, local.y, x, y, inlineX, inlineY);
    if (run >= 0) {
      out = {run, inlineX, inlineY};
      return true;
    }
  }
  // a portal view is peach chrome with no native view of its own
  return (!contents || contentsPressable) && ownGeometry && !root && !portalView &&
         hasPointerBox(slot, flags) && !gapTakesNoTouch(slot, local.x - x, local.y - y) && self();
}

}  // namespace

void set(int slot, Record record) {
  if (slot < 0) return;
  auto& table = peach_core_scene::sceneSlots();
  auto* node = table.record(table.handle(slot));
  if (!node) return;
  if (node->hit) {
    record.localTouchPhases = node->hit->localTouchPhases;
    *node->hit = std::move(record);
  } else {
    node->hit = std::make_unique<Record>(std::move(record));
  }
}

void mark_dirty(peach_node node) {
  auto& table = peach_core_scene::sceneSlots();
  const int slot = table.resolve(node);
  if (slot < 0) return;
  const auto* record = table.record(node);
  if (!record || (record->flags & peach_core_scene::kFragmentRecord)) return;
  if (static_cast<size_t>(slot) >= dirtyHandle.size())
    dirtyHandle.resize(static_cast<size_t>(slot) + 1, PEACH_NODE_NONE);
  if (dirtyHandle[slot] == node) return;
  dirtyHandle[slot] = node;
  dirtySlots.push_back(slot);
  dirtyList.push_back(node);
}
std::vector<peach_node> dirty_nodes() {
  for (const int slot : dirtySlots) dirtyHandle[slot] = PEACH_NODE_NONE;
  dirtySlots.clear();
  std::vector<peach_node> nodes;
  nodes.swap(dirtyList);
  return nodes;
}
void setLocalTouchPhases(peach_node handle, uint32_t phases) {
  auto& table = peach_core_scene::sceneSlots();
  if (table.resolve(handle) < 0) return;
  auto* node = table.record(handle);
  if (!node) return;
  if (!node->hit && phases) node->hit = std::make_unique<Record>();
  if (node->hit) node->hit->localTouchPhases = phases & kPressTouchPhases;
}

const Record& get(int slot) {
  const auto& table = peach_core_scene::sceneSlots();
  if (slot < 0 || static_cast<size_t>(slot) >= table.capacity()) return kEmpty;
  const auto& node = table.slot(slot).record;
  return node && node->hit ? *node->hit : kEmpty;
}

PointerEligibility pointer_eligibility(int slot) {
  if (slot < 0) return {};
  const int styled = peach_style_store::visualPointerEvents(slot);
  const auto own = pointerEvents(slot, styled);
  bool receiver = (own == kPointerAuto || own == kPointerBoxOnly) &&
                  (styled == int(kPointerAuto) || !inheritsCssPointerNone(slot));
  bool owner = false;
  for (int at = ints(slot)[kParent]; at >= 0; at = ints(at)[kParent]) {
    if (get(at).flags & kPortalView) break;
    const auto mode = pointerEvents(at, peach_style_store::visualPointerEvents(at));
    if (mode == kPointerNone) receiver = owner = false;
    else if (mode == kPointerBoxOnly && peach_style_store::visualDisplay(at) != 2) {
      receiver = false;
      owner = true;
    }
  }
  return {receiver && hasPointerBox(slot, get(slot).flags), owner};
}

int menu_scroll_exclusion(int slot) {
  if (!(get(slot).flags & kMenuScrollPassthrough)) return -1;
  while (!(get(slot).flags & kMenuRoot)) {
    const int parent = ints(slot)[kParent];
    if (parent < 0) break;
    slot = parent;
  }
  return slot;
}

namespace {
double touch_shift_x = 0, touch_shift_y = 0;
}

void compose_touch(double shift_x, double shift_y) {
  touch_shift_x = shift_x;
  touch_shift_y = shift_y;
}

Result touch_point(Host& host, int slot, double x, double y) {
  auto point = local_point(host, slot, x, y);
  point.x += touch_shift_x;
  point.y += touch_shift_y;
  return point;
}

Result local_point(Host& host, int slot, double x, double y, bool in_parent) {
  std::vector<int> chain;
  // a react view placed in a native container sits where that container puts it
  for (int at = slot; at >= 0; at = peach_paint::nativeInputParent(at)) {
    chain.push_back(at);
    if (get(at).flags & kPortalView) break;
  }
  double box_x = 0, box_y = 0;
  Point point{x, y};
  for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
    const int at = *it;
    const double* d = doubles(at);
    const uint32_t flags = get(at).flags;
    if (it != chain.rbegin() && peach_paint::nativePlacementParent(at) >= 0)
      host.entryOrigin(*std::prev(it), at, box_x, box_y);
    box_x += d[kX];
    box_y += d[kY];
    if (flags & kSticky) box_y += host.stickyTranslateY(at);
    if (in_parent && at == slot) return {slot, point.x - box_x + d[kX], point.y - box_y + d[kY]};
    point = inverseTransform(host, true, at, flags, point.x, point.y, box_x, box_y);
    if (at == slot) return {slot, point.x - box_x, point.y - box_y};
    box_x -= d[kScrollX];
    box_y -= d[kScrollY];
    const double zoom = d[kZoomScale];
    if (zoom != 0 && zoom != 1) {
      point.x = box_x + (point.x - box_x) / zoom;
      point.y = box_y + (point.y - box_y) / zoom;
    }
  }
  return {};
}

Explanation explain(Host& host, const Query& query, int hit, int target) {
  for (int at = hit; at >= 0; at = ints(at)[kParent])
    if (at == target) return {kReached, hit};
  const double* box = doubles(target);
  if (!(box[kWidth] > 0 && box[kHeight] > 0)) return {kMissNotLaidOut, target};
  if (peach_style_store::visualVisibility(target) != PEACH_ENUM_visibility_visible)
    return {kMissHidden, target};
  for (int at = target; at >= 0; at = ints(at)[kParent]) {
    const uint32_t flags = get(at).flags;
    const int display = peach_style_store::visualDisplay(at);
    if (hiddenRecord(at, flags) || display == 1 ||
        (query.minimumOpacity > 0 && !(doubles(at)[kOpacity] >= query.minimumOpacity)))
      return {kMissHidden, at};
    const int styled = peach_style_store::visualPointerEvents(at);
    const uint32_t mode = pointerEvents(at, styled);
    if (mode == kPointerNone || (at == target && mode == kPointerBoxNone) ||
        (at != target && mode == kPointerBoxOnly && display != 2) ||
        (at == target && ((flags & kCssPointerNone) ||
                          (styled != int(kPointerAuto) && inheritsCssPointerNone(target)))))
      return {kMissPointerEvents, at};
    if (flags & kPortalView) break;
  }
  const Result local = local_point(host, target, query.x, query.y);
  if (local.slot < 0 || local.x < 0 || local.y < 0 || local.x > box[kWidth] || local.y > box[kHeight])
    return {kMissOutside, target};
  for (int at = ints(target)[kParent]; at >= 0; at = ints(at)[kParent]) {
    const uint32_t flags = get(at).flags;
    if ((ints(at)[kFlags] & kOverflowClip) || (flags & kScrollView)) {
      const Result clip = local_point(host, at, query.x, query.y);
      const double* d = doubles(at);
      if (clip.slot < 0 || clip.x < 0 || clip.y < 0 || clip.x > d[kWidth] || clip.y > d[kHeight])
        return {kMissClipped, at};
    }
    if (flags & kPortalView) break;
  }
  return hit >= 0 ? Explanation{kMissCovered, hit} : Explanation{kMissNothing, target};
}

Result test(Host& host, int root, const Query& query) {
  Walk walk{host, query, query.portalRoot, query.hostedRoot};
  Result out;
  if (root >= 0 &&
      visit(walk, root, query.x, query.y, 0, 0, inheritsCssPointerNone(root), out)) return out;
  return {};
}

}  // namespace peach::hit

namespace peach::hit {

int window_slot(int root, double tag) {
  for (const auto& window : portalPlanForInput(root).windows)
    if (!window.portals.empty() && get(window.portals.front()).viewTag == tag) return window.portals.front();
  return -2;
}

int window_tree(int window) {
  if (window < 0) return -1;
  for (int root = window; root >= 0; root = ints(root)[kParent]) {
    if (ints(root)[kParent] >= 0) continue;
    for (const auto& entry : portalPlanForInput(root).windows)
      if (!entry.portals.empty() && entry.portals.front() == window) return root;
  }
  return -1;
}

namespace {

bool pan_accepts_hit(int pan, const Record& record, int pressable) {
  if (!(record.gesture & kGestureTabBarPan)) return true;
  if (pressable < 0) return false;
  const auto& table = peach_core_scene::sceneSlots();
  auto fn = controller_hit_hooks().tabOwnsRow;
  return fn && fn(table.handle(pan), table.handle(pressable));
}

}  // namespace

ControllerHitHooks& controller_hit_hooks() {
  static ControllerHitHooks hooks;
  return hooks;
}

GestureTarget gesture_target(int slot) {
  int pressable = -1;
  int scroll = -1;
  for (int at = slot; at >= 0; at = ints(at)[kParent]) {
    const Record& r = get(at);
    const bool below = pressable >= 0;
    if (!below && ((r.gesture & kGesturePressable) || hasMenuTap(at))) pressable = at;
    if ((r.gesture & kGesturePan) && pan_accepts_hit(at, r, pressable)) {
      if ((r.gesture & (kGestureDeferredX | kGestureControlTrack)) == (kGestureDeferredX | kGestureControlTrack))
        return scroll >= 0 && (get(scroll).gesture & kGestureHorizontal)
            ? GestureTarget{kScrollGesture, scroll} : GestureTarget{kDeferredPan, at};
      if ((r.gesture & kGestureYieldsToScroll) && scroll >= 0 && !(get(scroll).gesture & kGestureHorizontal))
        return {kDeferredPan, at};
      if ((r.gesture & kGestureDefersToPress) && below) {
        if (r.gesture & kGestureDefersUntilDrag) return {kDeferredPan, at};
        continue;
      }
      return {kPanGesture, at};
    }
    if ((r.flags & kScrollView) && scroll < 0) scroll = at;
    if (r.flags & kPortalView) break;
  }
  return scroll >= 0 ? GestureTarget{kScrollGesture, scroll} : GestureTarget{};
}

namespace {

// the nearest node at or above `slot` whose press facts hold `bit`, up to a portal view
int nearest_press(int slot, uint32_t bit, uint32_t flags = 0) {
  for (int at = slot; at >= 0; at = ints(at)[kParent]) {
    const Record& r = get(at);
    if (((r.press & bit) || (bit == kPressLongPress && hasContextPress(at))) &&
        (r.flags & flags) == flags) return at;
    if (r.flags & kPortalView) return -1;
  }
  return -1;
}

}  // namespace

bool has_uikit_raw_touch(int slot) {
  return nearest_press(slot, kPressUIKitRawTouch) >= 0;
}

uint32_t touch_phases(int slot) {
  uint32_t phases = 0;
  for (int up = slot; up >= 0; up = ints(up)[kParent]) {
    const Record& r = get(up);
    phases |= ((r.press >> kPressTouchShift) & kPressTouchPhases) | r.localTouchPhases;
    if ((r.flags & kPortalView) && (r.press & kPressNativeWindow)) break;
  }
  return phases;
}

PointerTargets pointer_targets(int slot) {
  PointerTargets out;
  // a lower priority press is the fallback only when no portal view ends the walk
  int fallback = -1, at = slot;
  for (; at >= 0; at = ints(at)[kParent]) {
    const Record& r = get(at);
    const uint32_t priority = hasMenuTap(at) ? 4u : (r.press & kPressPriorityMask);
    if (priority >= 2 || (r.flags & kPortalView)) break;
    if (priority > 0 && fallback < 0) fallback = at;
  }
  if (at < 0) out.pressable = fallback;
  else if (hasMenuTap(at) || (get(at).press & kPressPriorityMask) >= 2) out.pressable = at;
  out.menu = nearest_press(slot, kPressMenuPrimaryAction);
  const int long_press = nearest_press(slot, kPressLongPress);
  out.long_press = out.menu >= 0
      ? ((get(out.menu).press & kPressLongPress) || hasContextPress(out.menu) ? out.menu : -1)
      : (long_press >= 0 ? long_press : nearest_press(slot, kPressSelectableText, kText));
  if (out.long_press < 0 && out.menu < 0) {
    auto& table = peach_core_scene::sceneSlots();
    const auto layeredField = peach_paint::paintField("_accessibilityLayered");
    for (int child = slot, up = ints(slot)[kParent]; up >= 0; child = up, up = ints(up)[kParent]) {
      if (get(up).flags & kPortalView) break;
      const auto* layered = peach_paint::styleFacts(up).key(layeredField);
      if (!layered || !layered->value.truthy()) continue;
      const auto* rec = table.record(table.handle(up));
      if (!rec) break;
      for (const peach_node sibling : rec->children) {
        int cur = table.resolve(sibling);
        if (cur < 0 || cur == child) continue;
        for (int depth = 0; cur >= 0 && depth < 8; ++depth) {
          if (hasContextPress(cur)) {
            out.long_press = cur;
            break;
          }
          const auto* curRec = table.record(table.handle(cur));
          if (!curRec || curRec->children.size() != 1) break;
          cur = table.resolve(curRec->children[0]);
        }
        if (out.long_press >= 0) break;
      }
      if (out.long_press >= 0) break;
    }
  }
  out.touch_phases = touch_phases(slot);
  for (int up = slot; up >= 0 && out.swipe < 0; up = ints(up)[kParent])
    if (get(up).press & kPressSwipeUp) out.swipe = up;
  return out;
}

bool owns_control_pan(int slot) {
  int pressable = -1;
  for (int at = slot; at >= 0; at = ints(at)[kParent]) {
    const Record& r = get(at);
    if (pressable < 0 && ((r.gesture & kGesturePressable) || hasMenuTap(at))) pressable = at;
    if ((r.gesture & kGestureControl) && (r.press & kPressPan) && pan_accepts_hit(at, r, pressable))
      return true;
  }
  return false;
}

template<class IsScreen>
static PopGuard content_pop_guard_for(Host& host, int slot, IsScreen is_screen) {
  bool horizontal = false, in_screen = false;
  for (int at = slot; at >= 0 && !in_screen; at = peach_paint::nativeInputParent(at)) {
    const Record& r = get(at);
    horizontal |= (r.press & kPressPanAxisX) && (r.press & kPressPan);
    in_screen = is_screen(at, r);
  }
  if (!in_screen) return kPopOutsideScreen;
  if (horizontal) return kPopHorizontalControl;
  const auto scrollsHorizontally = [&](int candidate, const Record& r) {
    if (!(r.flags & kScrollView) || (r.press & kPressScrollDisabled)) return false;
    double zoom = r.zoom;
    host.zoomScale(candidate, zoom);
    if (!(std::isfinite(zoom) && zoom > 0)) zoom = 1;
    return host.contentWidth(candidate) * zoom - doubles(candidate)[kWidth] > 0.5;
  };
  for (int at = slot; at >= 0; at = peach_paint::nativeInputParent(at)) {
    const Record& r = get(at);
    if (scrollsHorizontally(at, r)) return kPopHorizontalScroll;
    for (int child = ints(at)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
      const Record& hosted = get(child);
      if ((hosted.press & kPressUIKitPanHosted) && scrollsHorizontally(child, hosted))
        return kPopHorizontalScroll;
    }
    if (r.flags & kPortalView) break;
  }
  return kPopAllowed;
}

PopGuard content_pop_guard(Host& host, int slot, const double* tags, size_t count) {
  return content_pop_guard_for(host, slot, [&](int, const Record& record) {
    return std::any_of(tags, tags + count, [&](double tag) {
      return tag == record.viewTag || (std::isnan(tag) && std::isnan(record.viewTag));
    });
  });
}

PopGuard content_pop_guard(Host& host, int slot, int screen) {
  return content_pop_guard_for(host, slot, [screen](int at, const Record&) { return at == screen; });
}

void view_tag_path(int slot, std::vector<double>& out) {
  for (int at = slot; at >= 0; at = ints(at)[kParent]) {
    const Record& r = get(at);
    out.push_back(r.viewTag);
    if (r.flags & kPortalView) break;
  }
}

int menu_item(int slot) {
  for (int at = slot; at >= 0; at = ints(at)[kParent]) {
    const auto& rec = get(at);
    if (rec.gesture & kGestureMenuItem) return at;
    if (rec.flags & kPortalView) break;
  }
  return -1;
}

static int scroll_in_tree(int root, double tag) {
  for (int slot = root; slot >= 0;) {
    const Record& r = get(slot);
    if ((r.flags & kScrollView) && r.viewTag == tag) return slot;
    int next = ints(slot)[kFirstChild];
    for (int up = slot; next < 0 && up != root; up = ints(up)[kParent]) next = ints(up)[kNextSibling];
    slot = next;
  }
  return -1;
}

int find_scroll(int root, double tag) {
  if (const int logical = scroll_in_tree(root, tag); logical >= 0) return logical;
  const auto& portals = portalPlanForInput(root).app;
  for (size_t row = 0; row < portals.size(); row += 2)
    if (const int portal = scroll_in_tree(portals[row], tag); portal >= 0) return portal;
  return -1;
}

ScrollPicks scroll_picks(const double* slots, size_t count, double dx, double dy) {
  const bool horizontal = std::abs(dx) > std::abs(dy);
  ScrollPicks picks;
  int enabled = 0, along = -1;
  for (size_t index = 0; index < count; index++) {
    const int slot = int(slots[index]);
    const Record& r = get(slot);
    if (r.press & kPressScrollDisabled) continue;
    if (!enabled++) picks.wheel = slot;
    if (along < 0 && ((r.gesture & kGestureBothAxes) || bool(r.gesture & kGestureHorizontal) == horizontal))
      along = slot;
  }
  if (enabled == 1) picks.sole = picks.wheel;
  if (along >= 0) picks.wheel = along;
  return picks;
}

void bind_scroll(int slot, bool bound) {
  if (slot < 0) return;
  const bool has = static_cast<size_t>(slot) < bound_scroll_present.size() &&
                   bound_scroll_present[slot] != 0;
  if (bound == has) return;
  if (!bound) {
    bound_scroll_present[slot] = 0;
    const auto at = std::find(bound_scrolls.begin(), bound_scrolls.end(), slot);
    if (at != bound_scrolls.end()) bound_scrolls.erase(at);
  } else {
    if (static_cast<size_t>(slot) >= bound_scroll_present.size())
      bound_scroll_present.resize(static_cast<size_t>(slot) + 1, 0);
    bound_scroll_present[slot] = 1;
    bound_scrolls.push_back(slot);
  }
}

const std::vector<int>& scroll_bindings() { return bound_scrolls; }
bool has_any_bound_scroll() { return !bound_scrolls.empty(); }
void restore_scroll_bindings(std::vector<int> slots) {
  bound_scrolls = std::move(slots);
  bound_scroll_present.clear();
  for (const int slot : bound_scrolls) {
    if (slot < 0) continue;
    if (static_cast<size_t>(slot) >= bound_scroll_present.size())
      bound_scroll_present.resize(static_cast<size_t>(slot) + 1, 0);
    bound_scroll_present[slot] = 1;
  }
}

std::vector<double> scroll_query_record(Host& host, int slot, double x, double y,
                                        const std::vector<double>& mirrors, bool bindings) {
  std::vector<double> out{x, y, 0};
  const auto append = [&](int scroll, double tag) {
    out.insert(out.end(), {double(scroll), tag});
    out[2]++;
  };
  for (int at = slot; at >= 0; at = peach_paint::nativeInputParent(at)) {
    const Record& r = get(at);
    if (r.flags & kScrollView) append(at, r.viewTag);
    for (int child = ints(at)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
      const Record& candidate = get(child);
      if (candidate.press & kPressUIKitPanHosted) append(child, candidate.viewTag);
    }
    if (r.flags & kPortalView) break;
  }
  out.push_back(double(mirrors.size() / 2));
  out.insert(out.end(), mirrors.begin(), mirrors.end());
  if (!bindings) return out;
  out.push_back(double(bound_scrolls.size()));
  for (const int bound : bound_scrolls) {
    double left = 0, top = 0;
    host.absoluteOrigin(bound, left, top);
    out.insert(out.end(), {double(bound), get(bound).viewTag, left, top, doubles(bound)[kWidth],
                           doubles(bound)[kHeight], 0});
    const size_t count = out.size() - 1;
    for (int at = bound; at >= 0; at = peach_paint::nativeInputParent(at)) {
      out.push_back(double(at));
      out[count]++;
      if (get(at).flags & kPortalView) break;
    }
  }
  return out;
}

int content_touch_holder(int slot) {
  int innermost = -1;
  for (int at = slot; at >= 0; at = ints(at)[kParent]) {
    const Record& r = get(at);
    if (innermost < 0 && (r.gesture & kGestureBeginsOnTouchDown)) return -1;
    if (r.flags & kScrollView) {
      if (innermost < 0) innermost = at;
      if (r.gesture & kGestureDelaysContentTouches) return innermost == slot ? -1 : innermost;
    }
    if (r.flags & kPortalView) return -1;
  }
  return -1;
}

GestureTarget held_gesture_target(int content, int holder) {
  const GestureTarget from = gesture_target(content);
  if ((from.kind == kPanGesture || from.kind == kDeferredPan) && !(get(from.slot).gesture & kGestureControl))
    for (int at = ints(from.slot)[kParent]; at >= 0; at = ints(at)[kParent])
      if (at == holder) return from;
  return gesture_target(holder);
}

double deferred_pan_start(int pan, int scroll, double dx, double dy, double step_dy, double offset_y,
                          double floor) {
  constexpr double kSlop = 12, kHysteresis = 10;
  const uint32_t gesture = get(pan).gesture;
  if ((gesture & kGestureYieldsToScroll) && (scroll & kDeferredScroll)) {
    const double remaining = std::max(0.0, offset_y - floor);
    // a zoom dismiss begins only on a drag that finds the scroll view at its
    // top (ios 27, iPhone 17 Pro: the scroll view rubber-bands past its top)
    if ((gesture & kGestureYieldsAtRest) && !(scroll & kDeferredRestedAtTop)) return NAN;
    if (scroll & kDeferredScrolling) {
      // a reversal scrolls to the top before the sheet takes the remaining
      // pull, retracing the initial upward travel as uikit's sheet recognizer does
      const double boundary = std::max(-kHysteresis, dy - step_dy + remaining);
      return step_dy <= 0 || dy <= boundary ? NAN : boundary - kHysteresis;
    }
    if (dy <= 0 || remaining > 0) return NAN;
  }
  const double adx = std::fabs(dx), ady = std::fabs(dy);
  // an axis-locked pager admits UIScrollView's 10pt slop (ScrollPersonality::touch_slop)
  const double slop = scroll & kDeferredDirectionalLock ? 10 : kSlop;
  const bool starts = gesture & kGestureDeferredX   ? adx > slop && adx >= ady
                      : gesture & kGestureDeferredY ? ady > slop && ady >= adx
                                                    : adx > kSlop || ady > kSlop;
  return starts ? 0 : NAN;
}

// a UIControl's own touch tracking (a control pan) is one a scroll view takes
// only if its touchesShouldCancelInContentView says so. a delaying scroll view
// keeps UIKit's defaults, which answer NO for any UIControl; an RN ScrollView
// turns the delay off and answers YES (ios 27 toolbar-oracle -scenario slider
// -host form and -inscroll 1). a switch keeps its touch from every scroll view:
// dragged vertically it holds its lens and toggles on lift (-scenario switch -inscroll 1)
bool releases_axis_lock(int pan, int lock, double dx, double dy) {
  if (pan >= 0) {
    const uint32_t gesture = get(pan).gesture;
    if (gesture & kGestureSwitch) return false;
    if ((gesture & (kGestureDeferredX | kGestureControlTrack)) == (kGestureDeferredX | kGestureControlTrack))
      return false;
    if (gesture & kGestureControl)
      for (int at = pan; at >= 0 && !(get(at).flags & kPortalView); at = ints(at)[kParent])
        if (get(at).flags & kScrollView) {
          if (get(at).gesture & kGestureDelaysContentTouches) return false;
          break;
        }
  }
  if (lock != 1 && lock != 2) return false;
  const double along = std::fabs(lock == 1 ? dx : dy), across = std::fabs(lock == 1 ? dy : dx);
  // past the scroll slop across the lock, more than twice the travel along it
  return across >= 8 && across > along * 2;
}

namespace {

bool window_presented(int window_root) {
  return !hiddenRecord(window_root, get(window_root).flags) && !hiddenLayer(window_root) &&
         peach_style_store::visualDisplay(window_root) != 1;
}

bool window_contains(int window_root, double x, double y) {
  const double* d = doubles(window_root);
  return x >= d[kX] && y >= d[kY] && x <= d[kX] + d[kWidth] && y <= d[kY] + d[kHeight];
}

}  // namespace

bool keyboard_window_at(int root, double x, double y) {
  if (root < 0) return false;
  for (const auto& window : portalPlanForInput(root).windows) {
    if (window.target != 1 || window.portals.empty()) continue;
    const int window_root = window.portals.front();
    if (window_presented(window_root) && window_contains(window_root, x, y)) return true;
  }
  return false;
}

static Result inside(Host& host, int portal, const Query& query) {
  Query each = query;
  each.portalRoot = portal;
  each.hostedRoot = -1;
  return test(host, portal, each);
}

Result document(Host& host, int root, const Query& query) {
  const auto& portals = portalPlanForInput(root);
  for (size_t at = portals.app.size() / 2; at-- > 0;)
    if (const Result hit = inside(host, portals.app[at * 2], query); hit.slot >= 0) return hit;
  Query tree = query;
  tree.portalRoot = tree.hostedRoot = -1;
  return test(host, root, tree);
}

Result surface(Host& host, int root, const Query& query) {
  const auto& portals = portalPlanForInput(root);
  const auto& windows = portals.windows;
  for (const int target : {1, 0}) {
    for (size_t index = windows.size(); index-- > 0;) {
      const auto& window = windows[index];
      if (window.target != target || window.portals.empty()) continue;
      const int window_root = window.portals.front();
      if ((query.window >= 0 && window_root != query.window) || window_root == query.exclude ||
          !window_presented(window_root))
        continue;
      for (size_t at = window.portals.size(); at-- > 0;)
        if (const Result hit = inside(host, window.portals[at], query); hit.slot >= 0) return hit;
      if (window_contains(window_root, query.x, query.y)) {
        const double* d = doubles(window_root);
        return {window_root, query.x - d[kX], query.y - d[kY]};
      }
    }
  }
  // a latched window that disappeared cannot retarget the pointer underneath
  if (query.window >= 0) return {};
  return document(host, root, query);
}


// a view drawn only where a native owner mounts it hits there once mounted
bool hiddenRecord(int slot, uint32_t flags) {
  if (flags & kHidden) return true;
  if (!(flags & kDrawnByParent)) return false;
  if (peach_paint::nativePlacementParent(slot) >= 0) return false;
  auto& table = peach_core_scene::sceneSlots();
  const auto* record = table.record(table.handle(slot));
  return !record || !record->fabricPlacedRemotely;
}

}  // namespace peach::hit
