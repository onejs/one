#include "../../native/core/style/gradient_style.h"
#include "../../native/core/style/border_style.h"
#include "../../native/core/style/visual_style.h"
#include "stream.h"
#include "../style/transform_style.h"
#include "../core/css.h"
#include "../peach_core_layers.h"
#include "../peach_core_closure.h"
#include "../peach_core_accessibility.h"
#include "../accessibility/accessibility.h"
#include "../peach_core_focus.h"
#include "../text/text_record.h"
#include "../paint/polyline.h"
#include "peach_core_closure_fields.h"
#include "../core/core.h"
#include "../input/host_scroll.h"
#include "../../native/layout/layout.h"
#include "../../native/core/resources.h"
#include "../style/shadow_style.h"
#include "../style/outline_style.h"
#include "../style/visual_style.h"
#include "../../native/composite/layer_tree.h"
#include "../../native/paint/css_border_dash.h"
#include "../../native/paint/paint_facts.h"
#include "../../native/scene_table.h"
#include "../../native/scene_paint_matrix.h"
#include "../../native/paint/walk_order.h"
#include "../../native/scene_bounds.h"
#if defined(__ANDROID__)
#include "../../native/paint/border_image.h"
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

using namespace peach_scene;
using namespace peach_composite;
using namespace peach_core_impl;

#if defined(__APPLE__)
bool peach_core_impl::layersNeedView(peach_core* core, int slot) {
  // descendants take a scheme from the nearest view, so the box that changes it needs one
  if (mountInterfaceStyle(core, slot, layerParent(core, slot)) != PEACH_MOUNT_INTERFACE_UNSPECIFIED) return true;
  if (peach_style_store::visualVisibility(slot) != PEACH_ENUM_visibility_visible) return false;
  if (core->cold[slot].observe & PEACH_CLOSURE_TOUCH) return true;
#ifndef PEACH_NO_CSS_CASCADE
  if (cssStyleHitSlop(core, slot)) return true;
#endif
  if (!(core->cold[slot].focusFlags & PEACH_FOCUS_FOCUSABLE) || core->cold[slot].tabIndex < 0)
    return false;
  return peach_focus_tabbable(core, core->table->handle(slot));
}
#endif

namespace {
bool mountsCssScrolls(const Surface& surface) {
#if defined(SK_BUILD_FOR_MAC)
  if (surface.hostCssScroll) return true;
#endif
  return surface.device.personality == PEACH_PERSONALITY_IOS;
}

bool mountScrollViewport(peach_core* core, int slot, bool projectPeers = false) {
  if (core->table->slot(slot).kind == PEACH_NODE_SCROLL) return true;
  if ((!projectPeers && !mountsCssScrolls(*core->active)) ||
      !(core->table->integers(slot)[kFlags] & kOverflowClip)) return false;
  const auto* css = cssScrollFor(core, slot);
  return css && css->userAxes;
}

bool scrollsContent(peach_core* core, int slot) {
  const auto* css = cssScrollFor(core, slot);
  if (!css) return true;
  const auto* d = core->table->doubles(slot);
  return ((css->userAxes & 1) && css->content[0] > d[peach_scene::kWidth]) ||
      ((css->userAxes & 2) && css->content[1] > d[peach_scene::kHeight]);
}

// a drawn viewport holds its whole content in one texture, so a css scroller with more content
// than android's default 8192px webgpu texture holds mounts a view for each child instead
bool fitsOneTexture(peach_core* core, int slot) {
  constexpr double kMaxTexture = 8192;
  const auto* css = cssScrollFor(core, slot);
  const double scale = core->active->device.scale;
  return !css || (css->content[0] * scale <= kMaxTexture && css->content[1] * scale <= kMaxTexture);
}

constexpr int kUnplaced = std::numeric_limits<int>::min();
constexpr uint8_t kChangeClean = 0, kChangeInlineTint = 1, kChangeTransform = 2, kChangeFull = 4,
                  kChangeCullWindow = 8, kChangePaint = 16, kChangeHit = 32;
constexpr uint8_t kChangePaintOnly = kChangeInlineTint | kChangePaint | kChangeHit;
// a parent of so many children passes over those that rest
constexpr size_t kManyChildren = 16;
// a read that moves so few slots settles the hoisted ones around them alone
constexpr size_t kFewChanges = 64;
// finding those may take this share of the walk over all hoisted slots
constexpr size_t kHoistedShare = 4;
struct VisibilityWindow {
  peach_damage::Damage create{}, reclaim{};
  double x = 0, y = 0, margin = 0;
  double scaleX = 1, scaleY = 1;
  // a scroll node also lays out its subtree from its own offset and zoom.
  double scrollX = 0, scrollY = 0, zoom = 0;
  bool parentHasPaintBounds = false, parentPinned = false;
  bool operator==(const VisibilityWindow&) const = default;
};
// what a parent of many last asked its children with, and the narrowest margin one of them has had since
struct ChildrenWindow {
  VisibilityWindow window;
  // a parent that begins to turn stands where it stood, while its children don't
  bool axisAligned = false;
  double margin = INFINITY;
};
struct VisibilityState {
  uint64_t dirtyRead = 0;
  uint64_t unclippedPass = 0;
  uint64_t paintRead = 0;
  uint64_t nearHoistedPass = 0;
  int parent = -1;
  uint32_t siblingIndex = 0;
  uint32_t emittedDescendants = 0;
  bool culled = false;
  // culled for where it is, not for being hidden
  bool far = false;
  bool outsideScroller = false;
  bool nearHoisted = false;
  bool paintVisible = false;
  bool skippedChildren = false;
  // answers the same until it changes or its parent asks with another window
  bool rests = false;
  // compact fast-path for fixed full/none clips so culled leaf subtrees allocate no VisibilityWindow
  uint8_t fixedReuse = 0;
  std::unique_ptr<VisibilityWindow> window;
};
struct PlacedChildren {
  std::vector<int> order;
  bool hasHoles = false;
};
struct PeerState {
  peach_layer_peer mounted{};
  uint32_t reasons = 0;
  uint32_t subtree = 0;
  bool dirty = false;
  bool viewport = false;
  bool fitsTexture = true;
  bool effect = false, effectsInside = false;
  // android's own scroll view and the views in it show a viewport without effects
  bool needsDrawing() const { return viewport && fitsTexture && subtree == 1 && effectsInside; }
};
// the composited record exists only while the slot is emitted, so the per-slot table stays small
// for the many slots that are culled or never mount.
struct EmittedLayer {
  std::array<double, kLayerFields> fields{};
  std::vector<double> paint, scroll;
  PlacedChildren placedChildren;
  uint64_t vectorRevision = 0;
  uint64_t accessibilityRevision = 0;
  std::optional<std::array<double, 4>> projectedClip;
  double projectedX = 0, projectedY = 0;
};
struct Entry {
  peach_node node = 0;
  uint8_t change = kChangeClean;
  uint8_t interfaceStyle = PEACH_MOUNT_INTERFACE_UNSPECIFIED;
  bool emitted = false;
  bool hiddenDetached = false;
  bool paintReadsStamp = false;
  bool projected = false;
#if defined(__APPLE__)
  bool preservesDepth = false;
  bool needsView = false;
#endif
  bool nativeCullWindow = false;
  uint32_t parent = kRootLayer;
  int placedIn = kUnplaced;
  uint32_t placedIndex = 0;
  int kind = kBackingLayer;
  uint32_t hit = 0;
  uint64_t orderedRead = 0;
  uint64_t extentRead = 0;
  peach_damage::Damage extent = peach_damage::kNoDamage;
  std::vector<int32_t> children;
  std::unique_ptr<EmittedLayer> record;
  bool placeable() const { return emitted && !hiddenDetached; }
};
struct ExtentOrigin {
  uint64_t read = 0;
  double x = 0, y = 0, scaleX = 1, scaleY = 1;
  bool axisAligned = false;
};
uint32_t layer(int slot) { return uint32_t(slot) * 2 + 2; }
// a canvas anchor keeps its screen size and fades with the nearest canvas camera's scale, as
// the paint walk draws it (native/scene_paint_matrix.h)
bool canvasAnchor(int slot) {
  return peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor;
}
double canvasAnchorOpacity(int slot) {
  return canvasAnchor(slot) ? peach_paint::canvasProps(slot).anchorOpacity(canvasCameraScale(slot)) : 1;
}
// the layer matrix from a node's 3x3 scene matrix, with an anchor's camera projection applied;
// the matrix lanes hold a transform only while the node has one
void sceneLayerMatrix(int slot, const int32_t* i, const double* d, double scale, double* target) {
  static constexpr double kIdentity[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  double projected[9];
  const double* m = canvasNoteMatrix(slot, i[kFlags] & kTransform ? d + peach_scene::kMatrix : kIdentity, projected);
  target[0] = m[0]; target[1] = m[3]; target[3] = m[6] / scale;
  target[4] = m[1]; target[5] = m[4]; target[7] = m[7] / scale;
  target[12] = m[2] * scale; target[13] = m[5] * scale; target[15] = m[8];
}
bool equal(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return false;
  for (size_t at = 0; at < a.size(); ++at)
    if (a[at] != b[at] && !(std::isnan(a[at]) && std::isnan(b[at]))) return false;
  return true;
}
}

void peach_core_impl::scrollNodeValues(peach_core* core, int slot, double node, std::vector<double>& scroll) {
  scroll.clear();
  if (!isScrollContainer(core, slot)) return;
  const bool css = core->table->slot(slot).kind != PEACH_NODE_SCROLL;
  const auto& props = core->active->input->props(slot);
  scroll.resize(kScrollValues, std::numeric_limits<double>::quiet_NaN());
  scroll[kScrollNodeId] = node;
  scroll[kScrollParentNodeId] = -1;
  for (int field = kScrollSlotX; field <= kScrollSlotLayoutRevision; ++field) scroll[field] = 0;
  scroll[kScrollContentWidth] = scrollContentExtent(core, slot, true);
  scroll[kScrollContentHeight] = scrollContentExtent(core, slot, false);
  const auto shift = core->active->scrollShifts.find(slot);
  const double correction = shift == core->active->scrollShifts.end() ? 0 : shift->second;
  scroll[kScrollContentShiftX] = props.horizontal ? correction : 0;
  scroll[kScrollContentShiftY] = props.horizontal ? 0 : correction;
  scroll[kScrollContentInset] = props.adjusted_inset_top;
  scroll[kScrollContentInset + 1] = props.adjusted_inset_left;
  scroll[kScrollContentInset + 2] = props.adjusted_inset_bottom;
  scroll[kScrollContentInset + 3] = props.adjusted_inset_right;
  const auto* viewport = core->table->doubles(slot);
  const auto padding = cssScrollPadding(core, slot, viewport[peach_scene::kWidth], viewport[peach_scene::kHeight]);
  for (int edge = 0; edge < 4; ++edge)
    scroll[kScrollIndicatorInset + ((4 - edge) % 4)] = padding[edge];
  scroll[kScrollAlwaysBounce] = props.always_bounce ? double(*props.always_bounce) : std::numeric_limits<double>::quiet_NaN();
  scroll[kScrollSnapToInterval] = props.snap_to_interval.value_or(0);
  scroll[kScrollSnapToAlignment] = static_cast<int>(props.snap_to_alignment);
  scroll[kScrollDecelerationKind] = static_cast<int>(props.deceleration_rate.kind);
  scroll[kScrollDecelerationRate] = props.deceleration_rate.value;
  scroll[kScrollOverScrollMode] = 0;
  uint32_t flags = kScrollEnabled | kScrollBounces | kScrollSnapToStart | kScrollSnapToEnd;
  if (props.horizontal) flags |= kScrollHorizontal;
  if (props.paging_enabled) flags |= kScrollPagingEnabled;
  if (props.directional_lock_enabled) flags |= kScrollDirectionalLockEnabled;
  if (!props.scroll_enabled) flags &= ~kScrollEnabled;
  if (!props.bounces) flags &= ~kScrollBounces;
  if (!props.snap_to_start) flags &= ~kScrollSnapToStart;
  if (!props.snap_to_end) flags &= ~kScrollSnapToEnd;
  if (props.disable_interval_momentum) flags |= kScrollDisableIntervalMomentum;
  if (css) {
    const auto& state = *cssScrollFor(core, slot);
    const auto axes = state.userAxes;
    const auto snap = cssSnapAxes(core, state) & axes;
    const auto presentation = cssStyleScrollPresentation(core, slot);
    const auto bounce = presentation.bounceAxes & axes;
    flags = (axes & 1 ? kScrollCssUserX : 0) | (axes & 2 ? kScrollCssUserY : 0);
    if (scroll[kScrollContentWidth] > viewport[peach_scene::kWidth] && rightToLeft(core, slot))
      flags |= kScrollRtl;
    flags |= (snap & 1 ? kScrollCssSnapX : 0) | (snap & 2 ? kScrollCssSnapY : 0);
    flags |= (bounce & 1 ? kScrollCssBounceX : 0) | (bounce & 2 ? kScrollCssBounceY : 0);
    if (!presentation.showsIndicators) flags |= kScrollCssHideIndicators;
    if (axes) flags |= kScrollEnabled;
  }
  scroll[kScrollFlags] = flags;
  scroll.insert(scroll.end(), props.snap_to_offsets.begin(), props.snap_to_offsets.end());
}

struct peach_core_impl::LayerStream {
  std::vector<Entry> entries;
  std::vector<VisibilityState> visibilityStates;
  std::vector<ExtentOrigin> origins;
  std::vector<int> pending, captured;
  // emitted canvas anchors, re-sent when a canvas camera's transform changes
  std::unordered_set<int> anchors;
  std::vector<double> operations;
  std::vector<double> paintScratch, scrollScratch;
  std::unordered_set<int> placements;
  std::unordered_set<int> hoistedSlots;
  std::vector<int> prevNearHoisted, nextNearHoisted;
  // the hoisted slots emitted or taken out since they were last settled
  std::vector<int> unsettledHoisted;
  std::vector<int> movedSlots, movedPath;
  // reads in a row in which few slots changed
  uint32_t quietReads = 0;
  std::unordered_map<int, ChildrenWindow> childrenWindows;
  std::unordered_map<int, std::pair<double, double>> scrollCullOffsets;
  PlacedChildren placedRoot;
  uint64_t read = 0;
  int paintRoot = -1;
  uint64_t unclippedPass = 1;
  uint64_t farRevision = 0;
  uint64_t cullRevision = 0;
  uint64_t nearHoistedPass = 0;
  uint64_t nearHoistedFar = 0, nearHoistedCull = 0;
  double scale = 0;
  double width = 0, height = 0;
  bool initialized = false;
  bool accessibilityClientAttached = false;
  bool hasCullState = false;
  bool scrollAffectsPaint = false;
  bool scrollAffectsVirtualViews = false;
  bool visibilityReset = true, visibilityDark = false;
  bool reuseVisibility = false;
  std::unordered_map<peach_node, uint8_t> platformFacts;
  std::array<uint32_t, 8> platformFactCounts{};
  std::vector<peach_node> platformAttachmentSnapshot;
  peach_node focused = 0;
  // all that the controls next to the focus were read from, a move of the focus counted with the stops
  struct TabOrder {
    uint64_t tree = 0, disabled = 0, stops = 0;
    bool operator==(const TabOrder&) const = default;
  } tabOrder;
  std::array<peach_node, 4> nextToFocus{};
  uint64_t tabStopRevision = 0;
  std::vector<PeerState> peerStates;
  std::vector<peach_layer_peer> peerChanges;
  std::vector<int> dirtyPeerCounts;
  std::unordered_set<int> changedScopes;
  std::vector<int> contactSlots, nextContactSlots;
  bool projectPeers = false;
  bool projectPeersOnly = false;
  bool hostDraws = false;
#if defined(__APPLE__)
  bool listPreparationPending = false;
#endif

  // a box between a child and its mount parent dirties that parent when it moves only while the
  // parent mounts the box too, so a child lifted out of such boxes moves with a dirty parent.
  bool liftedWithinMountParent(peach_core* core, int slot, int mountParent) const {
    if (mountParent < 0) return false;
    for (int box = core->table->integers(slot)[kParent]; box != mountParent;
         box = core->table->integers(box)[kParent]) {
      if (box < 0) return false;
      int mounted = box;
      while (mounted >= 0 && mounted != mountParent && size_t(mounted) < visibilityStates.size())
        mounted = visibilityStates[mounted].parent;
      if (mounted != mountParent) return false;
    }
    return true;
  }
  static bool intersects(const peach_damage::Damage& a, const peach_damage::Damage& b) {
    if (a.none || b.none) return false;
    return a.full || b.full || (a.right > b.left && a.left < b.right && a.bottom > b.top && a.top < b.bottom);
  }
  static peach_damage::Damage intersect(const peach_damage::Damage& a, const peach_damage::Damage& b) {
    if (!intersects(a, b)) return peach_damage::kNoDamage;
    if (a.full) return b;
    if (b.full) return a;
    return {std::max(a.left, b.left), std::max(a.top, b.top),
      std::min(a.right, b.right), std::min(a.bottom, b.bottom), false, false};
  }
  // how far a window must move toward a clip it misses before the two meet
  static double windowGap(const peach_damage::Damage& clip, const peach_damage::Damage& window) {
    if (clip.full || clip.none || window.full || window.none || intersects(clip, window)) return INFINITY;
    return std::max({window.left - clip.right, clip.left - window.right,
      window.top - clip.bottom, clip.top - window.bottom});
  }
  static double clipMovement(const peach_damage::Damage& old, const peach_damage::Damage& next,
                             double x, double y) {
    if (old.full || old.none) return 0;
    return std::max({std::abs(next.left - old.left - x), std::abs(next.top - old.top - y),
      std::abs(next.right - old.right - x), std::abs(next.bottom - old.bottom - y)});
  }
  const ExtentOrigin& origin(peach_core* core, int slot) {
    auto& out = origins[slot];
    if (out.read != read) computeOrigin(core, slot, out);
    return out;
  }
  [[gnu::noinline]] void computeOrigin(peach_core* core, int slot, ExtentOrigin& out) {
    out = {.read = read};
    const auto* i = core->table->integers(slot);
    const auto* d = core->table->doubles(slot);
    const int flags = i[kFlags];
    const bool presented = flags & kPresentedBox;
    out.x = d[presented ? kPresentedX : kX];
    out.y = d[presented ? kPresentedY : kY];
    if (flags & kTransform) {
      const auto* matrix = d + peach_scene::kMatrix;
      if (!(matrix[0] > 0 && matrix[4] > 0 && matrix[1] == 0 && matrix[3] == 0 &&
            matrix[6] == 0 && matrix[7] == 0 && matrix[8] == 1)) return;
      out.x += matrix[2];
      out.y += matrix[5];
      out.scaleX = matrix[0];
      out.scaleY = matrix[4];
    } else if (flags & kTransformUnbounded) {
      return;
    }
    int parent = i[kParent];
    if (parent >= 0 && !(flags & kPortalView)) {
      const auto projection = peach_paint::cssPaintProjection(slot);
      if (projection.host >= 0 && projection.containing >= 0 && projection.containing != parent) {
        const auto placement = peach_paint::projectedPlacement(slot, projection);
        out.x += placement.x;
        out.y += placement.y;
        parent = projection.host;
      }
      const auto& ancestor = origin(core, parent);
      if (!ancestor.axisAligned) return;
      const auto* p = core->table->doubles(parent);
      const double zoom = p[kZoomScale] > 0 ? p[kZoomScale] : 1;
      out.x = ancestor.x + ancestor.scaleX * (out.x * zoom - p[kScrollX]);
      out.y = ancestor.y + ancestor.scaleY * (out.y * zoom - p[kScrollY]);
      out.scaleX *= ancestor.scaleX * zoom;
      out.scaleY *= ancestor.scaleY * zoom;
    }
    out.axisAligned = std::isfinite(out.x) && std::isfinite(out.y) &&
      std::isfinite(out.scaleX) && std::isfinite(out.scaleY) && out.scaleX > 0 && out.scaleY > 0;
  }
  static peach_damage::Damage project(int slot, const ExtentOrigin& position,
                                     double left, double top, double right, double bottom) {
    if (!position.axisAligned) return visualDamage(slot, left, top, right, bottom, false);
    if (!(right > left && bottom > top)) return peach_damage::kNoDamage;
    const peach_damage::Damage box{left * position.scaleX + position.x, top * position.scaleY + position.y,
      right * position.scaleX + position.x, bottom * position.scaleY + position.y, false, false};
    return std::isfinite(box.left) && std::isfinite(box.top) &&
        std::isfinite(box.right) && std::isfinite(box.bottom) ? box : peach_damage::kFullDamage;
  }
  bool culls() const { return !accessibilityClientAttached; }
  static constexpr uint8_t kTabStop = uint8_t(LayerPlatformFact::field) | uint8_t(LayerPlatformFact::control);
  uint8_t facts(peach_node node) const {
    if (platformFacts.empty()) return 0;
    const auto found = platformFacts.find(node);
    return found == platformFacts.end() ? 0 : found->second;
  }
  bool hasFact(peach_node node, LayerPlatformFact fact) const {
    const uint8_t mask = uint8_t(fact);
    if (!mask || !platformFactCounts[__builtin_ctz(mask)]) return false;
    return (facts(node) & mask) != 0;
  }
  // a platform part can draw anywhere, as a menu or a presented screen does, unless the host says it is framed.
  // a framed one is a leaf, so that it would place its children means nothing
  static bool drawsPastFrame(uint8_t own) {
    if (!(own & uint8_t(LayerPlatformFact::framed))) return own != 0;
    return own & (uint8_t(LayerPlatformFact::input) | uint8_t(LayerPlatformFact::capture));
  }
  void setFactBits(peach_node node, uint8_t previous, uint8_t next) {
    for (uint8_t diff = previous ^ next; diff; diff &= uint8_t(diff - 1)) {
      const int bit = __builtin_ctz(diff);
      if (next & (1u << bit)) ++platformFactCounts[bit];
      else --platformFactCounts[bit];
    }
    if ((previous ^ next) & kTabStop) ++tabStopRevision;
    if (next) platformFacts.insert_or_assign(node, next);
    else platformFacts.erase(node);
  }
  void eraseFacts(peach_node node) {
    if (platformFacts.empty()) return;
    const auto found = platformFacts.find(node);
    if (found == platformFacts.end()) return;
    for (uint8_t bits = found->second; bits; bits &= uint8_t(bits - 1))
      --platformFactCounts[__builtin_ctz(bits)];
    platformFacts.erase(found);
  }
  // a hidden element has no extent of its own, while a view below it holds what a person did there
  bool holdsPlatformView(peach_core* core, int slot) const {
    if (platformFacts.empty()) return false;
    if (facts(core->table->handle(slot))) return true;
    auto* table = core->table.get();
    for (const auto& [handle, _] : platformFacts) {
      for (int at = slotOf(core, handle); at >= 0; at = table->integers(at)[kParent])
        if (at == slot) return true;
    }
    return false;
  }
  bool focusedInput(peach_core* core, int slot) const {
    return core->active->focus.slot == slot &&
        ((core->cold[slot].focusFlags & PEACH_FOCUS_TYPED) ||
            (facts(core->table->handle(slot)) &
                (uint8_t(LayerPlatformFact::input) | uint8_t(LayerPlatformFact::framed))));
  }
  uint32_t countOf(LayerPlatformFact fact) const { return platformFactCounts[__builtin_ctz(uint8_t(fact))]; }
  bool holdsTabStops() const { return countOf(LayerPlatformFact::field) || countOf(LayerPlatformFact::control); }
  const peach_damage::Damage& extent(peach_core* core, int slot) {
    auto& entry = entries[slot];
    if (entry.extentRead == read) return entry.extent;
    entry.extentRead = read;
    const auto& info = core->table->slot(slot);
    const auto& node = core->cold[slot];
    const auto* i = core->table->integers(slot);
    if (info.state != peach_core_scene::State::live) return entry.extent = peach_damage::kNoDamage;
    if (node.textAttachmentClipped || i[kPaintKind] == kKindSkip)
      return entry.extent = projectPeersOnly && holdsPlatformView(core, slot)
          ? peach_damage::kFullDamage : peach_damage::kNoDamage;
    const uint8_t own = facts(core->table->handle(slot));
    if (node.hasMotions() || (node.listRow && listPinned(core, slot)) ||
        drawsPastFrame(own) || focusedInput(core, slot) ||
        ((own & kTabStop) && std::ranges::find(nextToFocus, core->table->handle(slot)) != nextToFocus.end()) ||
        i[kTextRole] == kTextAttachment || mountScrollViewport(core, slot, projectPeers) ||
        (!contactSlots.empty() && std::binary_search(contactSlots.begin(), contactSlots.end(), slot)))
      return entry.extent = peach_damage::kFullDamage;
    const auto* d = core->table->doubles(slot);
    const auto& position = origin(core, slot);
    const auto frame = project(slot, position, 0, 0, d[peach_scene::kWidth], d[peach_scene::kHeight]);
    auto result = frame;
    const double pad = info.kind == PEACH_NODE_TEXT ? node.fontSize : 0;
    const int bits = i[kPaintBits];
    if (bits & kPaintShadow) {
      LegacyShadow shadow{};
      if (shadowStyleLegacy(core->shadowStyles, core, slot, shadow)) {
        const double spread = std::max(0.0, shadow.radius) * 3;
        result = peach_damage::join(result, project(slot, position, shadow.offsetX - spread, shadow.offsetY - spread,
          d[peach_scene::kWidth] + shadow.offsetX + spread, d[peach_scene::kHeight] + shadow.offsetY + spread));
      }
      for (const auto& box : shadowStyleBoxes(core->shadowStyles, core, slot)) {
        const auto* color = core->active->device.dark ? box.dark : box.light;
        if (box.inset || color[3] <= 0 || d[peach_scene::kWidth] + 2 * box.spread <= 0 ||
            d[peach_scene::kHeight] + 2 * box.spread <= 0) continue;
        const double reach = box.spread + box.blur * 1.5;
        result = peach_damage::join(result, project(slot, position, box.offsetX - reach, box.offsetY - reach,
          d[peach_scene::kWidth] + box.offsetX + reach, d[peach_scene::kHeight] + box.offsetY + reach));
      }
    }
    if (bits & kPaintOutline) {
      const auto& outline = outlineStyleRecord(core->outlineStyles, core, slot);
      const double offset = std::max(0.0, outline.offset + outline.width);
      result = peach_damage::join(result, project(slot, position, -offset, -offset,
        d[peach_scene::kWidth] + offset, d[peach_scene::kHeight] + offset));
    }
    if (pad > 0) result = peach_damage::join(result,
      project(slot, position, -pad, -pad, d[peach_scene::kWidth] + pad, d[peach_scene::kHeight] + pad));
    auto clip = peach_damage::kFullDamage;
    if ((bits & kPaintClip) && i[kOverflowClipAxis] == ClipBoth) {
      if (peach_layout::usesCssLayout(slot)) {
        const auto insets = overflowClipInsets(slot, d + kBorderWidths, bits & kPaintClipBorderBox);
        clip = project(slot, position, insets[3], insets[0], d[peach_scene::kWidth] - insets[1],
            d[peach_scene::kHeight] - insets[2]);
      } else {
        clip = frame;
      }
    }
    for (int child : entry.children) {
      auto childBounds = extent(core, child);
      if (!clip.full && !childBounds.full) childBounds = intersect(childBounds, clip);
      result = peach_damage::join(result, childBounds);
    }
    return entry.extent = result;
  }
  bool isHoisted(peach_core* core, int slot) const {
    if (slot < 0 || size_t(slot) >= visibilityStates.size() || !live(core, slot)) return false;
    const int paintParent = visibilityStates[slot].parent;
    return paintParent >= 0 && paintParent != core->table->integers(slot)[kParent];
  }
  void syncHoisted(peach_core* core, int slot) {
    if (!projectPeersOnly) return;
    if (isHoisted(core, slot)) hoistedSlots.insert(slot);
    else if (hoistedSlots.erase(slot)) setFar(core, slot, visibilityStates[slot].outsideScroller, false);
  }
  peach_damage::Damage scrollWindow(peach_core* core, int slot, double outset) {
    const auto* d = core->table->doubles(slot);
    const double w = d[peach_scene::kWidth], h = d[peach_scene::kHeight];
    return project(slot, origin(core, slot), -w * outset, -h * outset, w * (1 + outset), h * (1 + outset));
  }
  double reclaimOutset(peach_core* core) const {
    return core->active->device.personality == PEACH_PERSONALITY_IOS ? 1.5 : 3;
  }
  // a positioned box escapes the overflow clips below its containing block.
  bool outsideScroller(peach_core* core, int slot) {
    const int parent = visibilityStates[slot].parent;
    const auto projection = peach_paint::cssPaintProjection(slot);
    bool withinContaining = projection.containing < 0, escaped = false;
    for (int at = core->table->integers(slot)[kParent]; at >= 0 && at != parent;
         at = core->table->integers(at)[kParent]) {
      withinContaining |= at == projection.containing;
      if (mountScrollViewport(core, at, projectPeers)) {
        const auto& bounds = extent(core, slot);
        if (bounds.full) return false;
        const double outset = entries[slot].emitted ? reclaimOutset(core) : 1;
        if (withinContaining) {
          if (!intersects(bounds, scrollWindow(core, at, outset))) return true;
        } else if (!escaped) {
          // an offscreen absolute label must not pin its entire row in the native view tree.
          const auto& device = core->active->device;
          if (!intersects(bounds, {-device.width * outset, -device.height * outset,
                device.width * (1 + outset), device.height * (1 + outset), false, false})) return true;
          escaped = true;
        }
      }
      if (facts(core->table->handle(at))) break;
    }
    return false;
  }
  bool isPaintFar(int slot) const {
    for (int at = slot; at >= 0 && size_t(at) < visibilityStates.size();
         at = visibilityStates[at].parent)
      if (visibilityStates[at].far || visibilityStates[at].outsideScroller) return true;
    return false;
  }
  bool isNodeFar(int slot) const {
    if (slot < 0 || size_t(slot) >= visibilityStates.size()) return false;
    if (visibilityStates[slot].nearHoisted) return false;
    return isPaintFar(slot);
  }
  void settleHoisted(peach_core* core, int slot) {
    setFar(core, slot, visibilityStates[slot].outsideScroller, isHoisted(core, slot) && outsideScroller(core, slot));
  }
  // slots that only moved change how far a hoisted one is where it is one of them, stands in one or
  // holds one. each has a transform and so paints all that stands in it. answers false where finding
  // those takes a share of the walk over all of them
  bool settleHoistedAround(peach_core* core, std::span<const int> moved) {
    size_t steps = hoistedSlots.size() / kHoistedShare;
    const uint64_t pass = ++nearHoistedPass;
    const auto visit = [&](int slot) {
      if (!steps) return false;
      --steps;
      if (hoistedSlots.contains(slot)) settleHoisted(core, slot);
      return true;
    };
    for (const int slot : moved) {
      for (int at = visibilityStates[slot].parent; at >= 0; at = visibilityStates[at].parent)
        if (!visit(at)) return false;
      movedPath.assign(1, slot);
      while (!movedPath.empty()) {
        const int at = movedPath.back();
        movedPath.pop_back();
        if (std::exchange(visibilityStates[at].nearHoistedPass, pass) == pass) continue;
        if (!visit(at)) return false;
        movedPath.insert(movedPath.end(), entries[at].children.begin(), entries[at].children.end());
      }
    }
    for (const int slot : unsettledHoisted) settleHoisted(core, slot);
    return true;
  }
  // a host mount walks dom children while culling follows paint order, so any dom ancestor of a
  // near hoisted descendant (such as a positioned box in display: contents or a fixed bar in a
  // scrolled footer) must stay unskipped until that descendant goes far or leaves
  // `moved` names the slots of a read in which nothing but transforms changed
  void refreshNearHoisted(peach_core* core, std::optional<std::span<const int>> moved) {
    if (!projectPeersOnly) return;
    const bool settled = moved && settleHoistedAround(core, *moved);
    unsettledHoisted.clear();
    if (settled && nearHoistedFar == farRevision && nearHoistedCull == cullRevision) return;
    ++nearHoistedPass;
    nextNearHoisted.clear();
    // settle all the hoisted parents before asking which paths are near.
    if (!settled) for (auto it = hoistedSlots.begin(); it != hoistedSlots.end();) {
      const int slot = *it;
      const bool hoisted = isHoisted(core, slot);
      setFar(core, slot, visibilityStates[slot].outsideScroller, hoisted && outsideScroller(core, slot));
      if (hoisted) ++it;
      else it = hoistedSlots.erase(it);
    }
    for (const int slot : hoistedSlots) {
      const int paintParent = visibilityStates[slot].parent;
      if (isPaintFar(slot) || (isCulled(slot) && !holdsPlatformView(core, slot))) continue;
      for (int at = core->table->integers(slot)[kParent];
           at >= 0 && at != paintParent && size_t(at) < visibilityStates.size();
           at = core->table->integers(at)[kParent]) {
        if (std::exchange(visibilityStates[at].nearHoistedPass, nearHoistedPass) != nearHoistedPass)
          nextNearHoisted.push_back(at);
      }
    }
    for (int slot : nextNearHoisted) {
      auto& state = visibilityStates[slot];
      if (!std::exchange(state.nearHoisted, true)) {
        ++farRevision;
        if (live(core, slot)) mountChanged(core, core->table->integers(slot)[kParent], kMountSelf);
      }
    }
    for (int slot : prevNearHoisted) {
      if (size_t(slot) >= visibilityStates.size()) continue;
      auto& state = visibilityStates[slot];
      if (state.nearHoistedPass == nearHoistedPass) continue;
      if (std::exchange(state.nearHoisted, false)) {
        ++farRevision;
        if (live(core, slot)) mountChanged(core, core->table->integers(slot)[kParent], kMountSelf);
      }
    }
    prevNearHoisted.swap(nextNearHoisted);
    nearHoistedFar = farRevision;
    nearHoistedCull = cullRevision;
  }
  bool isCulled(int slot) const {
    if (!hasCullState) return false;
    for (int at = slot; at >= 0 && size_t(at) < visibilityStates.size(); at = visibilityStates[at].parent)
      if (visibilityStates[at].culled) return true;
    return false;
  }
  void setFar(peach_core* core, int slot, bool& state, bool far) {
    if (std::exchange(state, far) == far) return;
    ++farRevision;
    // android's mount makes the view of one that came near, and lets go of one that went, below its parent
    if (live(core, slot)) {
      mountChanged(core, core->table->integers(slot)[kParent], kMountSelf);
      // a retained nearHoisted wrapper keeps its own view while its non-hoisted subtree inherits far
      if (visibilityStates[slot].nearHoisted) mountChanged(core, slot, kMountSubtree);
    }
  }
  bool draws(const PeerState& peer) const { return hostDraws && peer.needsDrawing(); }
  void adjustEmittedDescendants(int parent, int32_t delta) {
    if (!delta) return;
    for (int at = parent; at >= 0 && size_t(at) < visibilityStates.size(); at = visibilityStates[at].parent)
      visibilityStates[at].emittedDescendants =
          static_cast<uint32_t>(static_cast<int32_t>(visibilityStates[at].emittedDescendants) + delta);
  }
  void setEmitted(int slot, bool emitted) {
    if (std::exchange(entries[slot].emitted, emitted) == emitted) return;
    if (size_t(slot) < visibilityStates.size())
      adjustEmittedDescendants(visibilityStates[slot].parent, emitted ? 1 : -1);
    // an emitted slot is let go of further out than one is taken in
    if (quietReads && !hoistedSlots.empty() && hoistedSlots.contains(slot)) {
      unsettledHoisted.push_back(slot);
      if (unsettledHoisted.size() > kFewChanges) quietReads = 0;
    }
  }
  // asks the children of a parent of many, those that rest only once it asks with another window.
  // apart from visibility, whose frame it would grow for every slot
  [[gnu::noinline]] double visibilityOfMany(peach_core* core, int slot, const peach_damage::Damage& createClip,
                                            const peach_damage::Damage& reclaimClip, const ExtentOrigin& position,
                                            bool hasPaintBounds, bool pinned, bool forceMark, bool& cleanUnclipped) {
    const auto& entry = entries[slot];
    const auto* d = core->table->doubles(slot);
    const VisibilityWindow window{createClip, reclaimClip, position.x, position.y, 0, position.scaleX, position.scaleY,
      d[kScrollX], d[kScrollY], d[kZoomScale], hasPaintBounds, pinned};
    auto& asked = childrenWindows[slot];
    const bool same = reuseVisibility && !forceMark && !(entry.change & ~kChangePaintOnly) &&
        asked.window == window && asked.axisAligned == position.axisAligned;
    if (!same) asked = {window, position.axisAligned};
    double margin = INFINITY;
    for (const int child : entry.children) {
      const auto& state = visibilityStates[child];
      if (!same || state.dirtyRead == read || !state.rests) {
        const double kept = visibility(core, child, createClip, reclaimClip, hasPaintBounds, pinned, forceMark);
        if (kept > 0) asked.margin = std::min(asked.margin, kept);
        else margin = 0;
      }
      if (cleanUnclipped && state.unclippedPass != unclippedPass) cleanUnclipped = false;
    }
    return std::min(margin, asked.margin);
  }
  double visibility(peach_core* core, int slot, const peach_damage::Damage& createClip,
                    const peach_damage::Damage& reclaimClip,
                    bool parentHasPaintBounds = true, bool pinned = false, bool forceMark = false) {
    auto& state = visibilityStates[slot];
    const bool unclipped = createClip.full && reclaimClip.full;
    if (!forceMark && unclipped && state.unclippedPass == unclippedPass && state.dirtyRead != read)
      return INFINITY;
    const bool fixedClips = (createClip.full || createClip.none) && (reclaimClip.full || reclaimClip.none);
    const uint8_t fixedKey = fixedClips
        ? uint8_t(1u | (createClip.full ? 2u : 0u) | (reclaimClip.full ? 4u : 0u) |
                  (parentHasPaintBounds ? 8u : 0u) | (pinned ? 16u : 0u))
        : 0;
    if (!forceMark && reuseVisibility && state.dirtyRead != read) {
      if (fixedKey && state.fixedReuse == fixedKey && !mountScrollViewport(core, slot, projectPeers))
        return INFINITY;
      if (const auto* previous = state.window.get(); previous && previous->margin > 0 &&
          previous->parentHasPaintBounds == parentHasPaintBounds && previous->parentPinned == pinned) {
        const bool scrollNode = mountScrollViewport(core, slot, projectPeers);
        const auto* d = core->table->doubles(slot);
        if ((!scrollNode || (d[kScrollX] == previous->scrollX && d[kScrollY] == previous->scrollY &&
             d[kZoomScale] == previous->zoom)) &&
            previous->create.full == createClip.full && previous->create.none == createClip.none &&
            previous->reclaim.full == reclaimClip.full && previous->reclaim.none == reclaimClip.none) {
          if (fixedClips && !scrollNode) return previous->margin;
          const auto& position = origin(core, slot);
          if (position.axisAligned && previous->scaleX == position.scaleX && previous->scaleY == position.scaleY) {
            const auto dx = position.x - previous->x, dy = position.y - previous->y;
            const auto movement = std::max(clipMovement(previous->create, createClip, dx, dy),
              clipMovement(previous->reclaim, reclaimClip, dx, dy));
            if (movement < previous->margin) return previous->margin - movement;
          }
        }
      }
    }
    const auto& info = core->table->slot(slot);
    if (info.state != peach_core_scene::State::live) {
      if (!std::exchange(state.culled, true)) {
        ++cullRevision;
        if (entries[slot].emitted) mark(slot);
      }
      state.unclippedPass = 0;
      state.rests = false;
      state.fixedReuse = 0;
      if (state.window) state.window->margin = 0;
      return 0;
    }
    auto& entry = entries[slot];
    const auto* i = core->table->integers(slot);
    const auto& node = core->cold[slot];
    const bool hasPaintBounds = parentHasPaintBounds && !node.textAttachmentClipped && i[kPaintKind] != kKindSkip;
    const bool scroll = mountScrollViewport(core, slot, projectPeers);
    const bool clipsChildren = !scroll && core->active->device.personality == PEACH_PERSONALITY_IOS &&
        info.kind == PEACH_NODE_BOX && !peach_layout::usesCssLayout(slot) &&
        (i[kPaintBits] & kPaintClip) && i[kOverflowClipAxis] == ClipBoth;
    const bool parentPinned = pinned;
    pinned = pinned || (node.listRow && listPinned(core, slot));
    static constexpr ExtentOrigin fixed;
    const auto& position = fixedClips && !scroll && !clipsChildren ? fixed : origin(core, slot);
    const bool stable = (fixedClips || position.axisAligned) &&
      liftedWithinMountParent(core, slot, state.parent) && !(i[kFlags] & kPortalView);
    const auto& clip = entry.emitted ? reclaimClip : createClip;
    bool culled = !pinned && !clip.full && !hasPaintBounds;
    bool boundsFull = pinned || !hasPaintBounds;
    double margin = stable ? INFINITY : 0;
    if (!pinned && clip.none && !culled) {
      const bool full = extent(core, slot).full;
      boundsFull |= full;
      culled = !full;
      if (!culled) margin = 0;
    } else if (!pinned && !clip.full && !culled) {
      const auto* d = core->table->doubles(slot);
      auto bounds = project(slot, position, 0, 0, d[peach_scene::kWidth], d[peach_scene::kHeight]);
      if (!intersects(bounds, clip)) {
        bounds = extent(core, slot);
        culled = !intersects(bounds, clip);
      }
      boundsFull |= bounds.full;
      if (bounds.full) margin = 0;
      else if (stable && !bounds.none) {
        const double edge = std::min({bounds.right - clip.left, clip.right - bounds.left,
          bounds.bottom - clip.top, clip.bottom - bounds.top});
        margin = std::max(0.0, std::abs(edge) - 0.00001);
      }
    }
    const bool wasCulled = state.culled;
    state.culled = culled;
    setFar(core, slot, state.far, culled && hasPaintBounds);
    if (wasCulled != culled) ++cullRevision;
    if ((wasCulled != culled && (entry.emitted || !culled)) || (forceMark && !culled && !entry.emitted))
      mark(slot);
    // a culled, non-emitted subtree whose extent is bounded contains no pinned/full-damage
    // descendants and no emitted layers to tear down, so skip visiting its children until it enters view.
    if (culled && !entry.emitted && state.emittedDescendants == 0 && !scroll && !clipsChildren && !boundsFull) {
      state.skippedChildren = true;
      state.unclippedPass = 0;
      if (margin > 0) {
        state.rests = true;
        if (fixedKey && margin == INFINITY) {
          state.fixedReuse = fixedKey;
          state.window.reset();
        } else {
          state.fixedReuse = 0;
          const auto* d = core->table->doubles(slot);
          if (!state.window) state.window = std::make_unique<VisibilityWindow>();
          *state.window = {createClip, reclaimClip, position.x, position.y, margin, position.scaleX, position.scaleY,
            d[kScrollX], d[kScrollY], d[kZoomScale], parentHasPaintBounds, parentPinned};
        }
      } else {
        state.rests = false;
        state.fixedReuse = 0;
        if (state.window) state.window->margin = 0;
      }
      return margin;
    }
    const bool childForceMark = forceMark || std::exchange(state.skippedChildren, false);
    // child placement from a native container starts a new geometry space. a host of views does not
    // say which of its containers place, so each of them may.
    const uint8_t placing = projectPeersOnly ? 0xff : uint8_t(LayerPlatformFact::placement);
    const bool nativePlacement = hasPaintBounds && (facts(core->table->handle(slot)) & placing);
    auto childrenCreateClip = culled ? peach_damage::kNoDamage : nativePlacement ? peach_damage::kFullDamage : createClip;
    auto childrenReclaimClip = culled ? peach_damage::kNoDamage : nativePlacement ? peach_damage::kFullDamage : reclaimClip;
    if (scroll) {
      const auto* d = core->table->doubles(slot);
      scrollCullOffsets[slot] = {d[kScrollX], d[kScrollY]};
      entry.nativeCullWindow = !culled;
      const bool inheritedClip = !createClip.full || !reclaimClip.full;
      for (int parent = slot; entry.nativeCullWindow && parent >= 0;
           parent = core->table->integers(parent)[kParent]) {
        const auto flags = core->table->integers(parent)[kFlags];
        // a programmatically scrolled ancestor can move an inherited clip too.
        if ((parent != slot && mountScrollViewport(core, parent, projectPeers)) ||
            (flags & kTransformUnbounded) || (inheritedClip && cssScrollFor(core, parent))) {
          entry.nativeCullWindow = false;
        } else if (flags & kTransform) {
          // a translation moves the viewport and its overscan together.
          const auto* matrix = core->table->doubles(parent) + peach_scene::kMatrix;
          entry.nativeCullWindow = matrix[0] == 1 && matrix[1] == 0 &&
              matrix[3] == 0 && matrix[4] == 1 &&
              matrix[6] == 0 && matrix[7] == 0 && matrix[8] == 1;
        }
      }
      const auto createWindow = scrollWindow(core, slot, 1);
      const auto reclaimWindow = scrollWindow(core, slot, reclaimOutset(core));
      // children culled under a window that misses the clip keep no edge margin of their own.
      margin = std::min({margin, windowGap(childrenCreateClip, createWindow),
        windowGap(childrenReclaimClip, reclaimWindow)});
      childrenCreateClip = intersect(childrenCreateClip, createWindow);
      childrenReclaimClip = intersect(childrenReclaimClip, reclaimWindow);
    } else if (clipsChildren && position.axisAligned) {
      const auto* d = core->table->doubles(slot);
      const auto bounds = project(slot, position, 0, 0, d[peach_scene::kWidth], d[peach_scene::kHeight]);
      margin = std::min({margin, windowGap(childrenCreateClip, bounds), windowGap(childrenReclaimClip, bounds)});
      childrenCreateClip = intersect(childrenCreateClip, bounds);
      childrenReclaimClip = intersect(childrenReclaimClip, bounds);
    }
    bool cleanUnclipped = unclipped && !scroll && !clipsChildren;
    if (entry.children.size() >= kManyChildren) {
      margin = std::min(margin, visibilityOfMany(core, slot, childrenCreateClip, childrenReclaimClip, position,
        hasPaintBounds, pinned, childForceMark, cleanUnclipped));
    } else for (int child : entry.children) {
      margin = std::min(margin, visibility(core, child, childrenCreateClip, childrenReclaimClip,
        hasPaintBounds, pinned, childForceMark));
      if (cleanUnclipped && visibilityStates[child].unclippedPass != unclippedPass) cleanUnclipped = false;
    }
    state.unclippedPass = cleanUnclipped ? unclippedPass : 0;
    // every descendant keeps the same culling decision within the narrowest edge margin.
    if (margin > 0) {
      // a scroller's offset moves with no change of its own
      state.rests = !scroll;
      if (fixedKey && !scroll && margin == INFINITY) {
        state.fixedReuse = fixedKey;
        state.window.reset();
      } else {
        state.fixedReuse = 0;
        const auto* d = core->table->doubles(slot);
        if (!state.window) state.window = std::make_unique<VisibilityWindow>();
        *state.window = {createClip, reclaimClip, position.x, position.y, margin, position.scaleX, position.scaleY,
          d[kScrollX], d[kScrollY], d[kZoomScale], parentHasPaintBounds, parentPinned};
      }
    } else {
      state.rests = false;
      state.fixedReuse = 0;
      if (state.window) state.window->margin = 0;
    }
    return margin;
  }

  void ensure(int slot) {
    if (slot < 0 || entries.size() > size_t(slot)) return;
    entries.resize(size_t(slot) + 1);
    visibilityStates.resize(entries.size());
    if (projectPeers) peerStates.resize(entries.size());
  }
  void mark(int slot, uint8_t change = kChangeFull) {
    if (slot < 0) return;
    ensure(slot);
    auto& pendingChange = entries[slot].change;
    if (pendingChange == kChangeClean) pending.push_back(slot);
    pendingChange |= change;
  }
  void markPeerSubtree(peach_core* core, int slot) {
    if (slot < 0 || size_t(slot) >= entries.size()) return;
    mark(slot);
    if (!live(core, slot)) return;
    std::vector<int32_t> scratch;
    for (int child : mountChildren(core, slot, scratch)) markPeerSubtree(core, child);
  }
  void markPeerCount(int slot) {
    for (int at = slot; at >= 0; at = visibilityStates[at].parent) {
      if (std::exchange(peerStates[at].dirty, true)) break;
      dirtyPeerCounts.push_back(at);
    }
  }
  bool inside(int slot, int ancestor) const {
    for (int at = slot; at >= 0; at = visibilityStates[at].parent)
      if (at == ancestor) return true;
    return false;
  }
  bool mounts(peach_core* core, int parent, int child) {
    if (!live(core, parent)) return false;
    std::vector<int32_t> scratch;
    const auto children = mountChildren(core, parent, scratch);
    return std::ranges::find(children, child) != children.end();
  }
  int setParent(peach_core* core, int slot, int parent) {
    // a read updates one parent at a time, so when two nodes trade places, or their reused slots do,
    // the new parent can still sit inside the slot. cut the outdated link, which the read then renews
    if (visibilityStates[slot].parent != parent && !entries[slot].children.empty() && inside(parent, slot)) {
      int moved = parent;
      for (int above = visibilityStates[moved].parent; above != slot && mounts(core, above, moved);
           above = visibilityStates[moved].parent)
        moved = above;
      setParent(core, moved, -1);
      mark(moved);
    }
    const int previous = std::exchange(visibilityStates[slot].parent, parent);
    if (previous != parent) {
      const int32_t subtree = (entries[slot].emitted ? 1 : 0) +
          static_cast<int32_t>(visibilityStates[slot].emittedDescendants);
      if (subtree) {
        adjustEmittedDescendants(previous, -subtree);
        adjustEmittedDescendants(parent, subtree);
      }
      if (const auto* peer = projectPeers ? &peerStates[slot] : nullptr;
          peer && (peer->subtree || peer->effect || peer->effectsInside)) {
        markPeerCount(previous);
        markPeerCount(parent);
      }
    }
    syncHoisted(core, slot);
    return previous;
  }
  uint32_t peerCount(int slot) {
    auto& peer = peerStates[slot];
    if (!std::exchange(peer.dirty, false)) return peer.subtree;
    const bool drew = draws(peer);
    uint32_t count = peer.viewport || peer.reasons;
    peer.effectsInside = false;
    for (int child : entries[slot].children) {
      if (visibilityStates[child].parent != slot) continue;
      count += peerCount(child);
      peer.effectsInside |= peerStates[child].effect || peerStates[child].effectsInside;
    }
    peer.subtree = count;
    if (entries[slot].emitted && drew != draws(peer)) changedScopes.insert(slot);
    return count;
  }
  void topology(peach_core* core, int parent, std::span<const int32_t> next) {
    ensure(parent);
    int maxSlot = parent;
    for (int child : next) if (child > maxSlot) maxSlot = child;
    for (int slot : entries[parent].children) if (slot > maxSlot) maxSlot = slot;
    ensure(maxSlot);
    mark(parent);
    placements.insert(core->table->handle(parent) == core->active->container ? -1 : parent);
    auto& previous = entries[parent].children;
    const size_t prefix = std::ranges::mismatch(previous, next).in1 - previous.begin();
    for (size_t index = prefix; index < next.size(); ++index) {
      const int child = next[index];
      auto& state = visibilityStates[child];
      if (setParent(core, child, parent) != parent) {
        if (projectPeers) markPeerSubtree(core, child);
        else mark(child);
      }
      state.siblingIndex = uint32_t(index);
    }
    for (int slot : std::span(previous).subspan(prefix)) {
      auto& state = visibilityStates[slot];
      if (state.parent != parent ||
          (state.siblingIndex < next.size() && next[state.siblingIndex] == slot)) continue;
      setParent(core, slot, -1);
      if (projectPeers) markPeerSubtree(core, slot);
      else mark(slot);
    }
    previous.resize(prefix);
    const auto suffix = next.subspan(prefix);
    previous.insert(previous.end(), suffix.begin(), suffix.end());
  }
  std::span<const int32_t> mountChildren(peach_core* core, int slot, std::vector<int32_t>& scratch) {
    if (core->table->slot(slot).kind != PEACH_NODE_TEXT || !textShaper(core))
      return painterChildOrder(core, slot, scratch);
    if (textSpan(core, slot)) return {};
    const auto collect = [&](auto&& self, int parent) -> void {
      std::vector<int32_t> order;
      for (int child : painterChildOrder(core, parent, order)) {
        if (textSpan(core, child) && core->table->slot(child).kind == PEACH_NODE_TEXT)
          self(self, child);
        else scratch.push_back(child);
      }
    };
    collect(collect, slot);
    return scratch;
  }
  void seed(peach_core* core, int slot, int parent = -1) {
    mark(slot);
    setParent(core, slot, parent);
    std::vector<int32_t> scratch;
    const auto children = mountChildren(core, slot, scratch);
    for (int child : children) seed(core, child, slot);
    if (!std::ranges::equal(entries[slot].children, children)) topology(core, slot, children);
  }
  void order(peach_core* core, int parent) {
    // child order cannot change during one read; siblings share their parent.
    if (!live(core, parent)) return;
    ensure(parent);
    if (std::exchange(entries[parent].orderedRead, read) == read) return;
    const auto* node = core->table->integers(parent);
    if (entries[parent].children.empty() && node[kFirstChild] < 0 && !(node[kFlags] & kHoistHost)) return;
    std::vector<int32_t> scratch;
    const auto children = mountChildren(core, parent, scratch);
    if (!std::ranges::equal(entries[parent].children, children)) topology(core, parent, children);
  }
  std::unordered_set<peach_node> retiringRoots;

  bool awaitingRetirement(peach_core* core, int slot) const {
    if (retiringRoots.empty()) return false;
    for (int at = slot; at >= 0; at = core->table->integers(at)[kParent]) {
      if (retiringRoots.contains(core->table->handle(at))) return true;
    }
    return false;
  }

#if defined(__APPLE__)
  bool insideAuthoredBranch(peach_core* core, int slot, int root) const {
    for (int at = slot; at >= 0; at = core->table->integers(at)[kParent])
      if (at == root) return true;
    return false;
  }

  void detachHiddenBacking(int slot, std::vector<double>& ops) {
    auto& entry = entries[slot];
    if (!entry.emitted || std::exchange(entry.hiddenDetached, true)) return;
    if (entry.placedIn != kUnplaced) {
      unplace(slot);
      ops.insert(ops.end(), {kOpParent, double(layer(slot)), kNoParent, -1});
    }
  }

  bool retainHiddenBacking(peach_core* core, int slot, std::vector<double>& ops) {
    if (!live(core, slot)) return false;
    for (int ancestor = slot; ancestor >= 0; ancestor = core->table->integers(ancestor)[kParent]) {
      const auto& cold = core->cold[ancestor];
      if (!cold.activityHidden) continue;
      const auto& layout = cold.layout();
      constexpr auto display = peach_core_style::k_display;
      if (!layout.unit[display] || layout.value[display] != PEACH_ENUM_display_none) continue;
      const auto& entry = entries[slot];
      if (slot == ancestor) {
        detachHiddenBacking(slot, ops);
        for (const int projected : core->active->cssProjectedNodes) {
          if (size_t(projected) >= entries.size() || !entries[projected].emitted ||
              !insideAuthoredBranch(core, projected, ancestor)) continue;
          if (!insideAuthoredBranch(core, entries[projected].placedIn, ancestor))
            detachHiddenBacking(projected, ops);
        }
      } else if (entry.emitted && entry.placedIn != kUnplaced &&
                 !insideAuthoredBranch(core, entry.placedIn, ancestor)) {
        detachHiddenBacking(slot, ops);
      }
      return true;
    }
    return false;
  }
#endif

  bool visible(peach_core* core, int slot) {
    if (!live(core, slot) || isCulled(slot) || core->table->integers(slot)[kPaintKind] == kKindSkip) return false;
    const auto hidden = [&](int current) {
      const auto& node = core->cold[current];
      constexpr auto display = peach_core_style::k_display;
      return node.hiddenByParent || node.textAttachmentClipped ||
          (node.layout().unit[display] && node.layout().value[display] == PEACH_ENUM_display_none);
    };
    if (hidden(slot)) return false;
    if (slot == paintRoot) return true;
    const int parent = core->table->integers(slot)[kParent];
    auto* parentState = size_t(parent) < visibilityStates.size() ? &visibilityStates[parent] : nullptr;
    bool parentVisible = false;
    for (int current = parent; current >= 0; current = core->table->integers(current)[kParent]) {
      if (size_t(current) < visibilityStates.size() && visibilityStates[current].paintRead == read) {
        parentVisible = visibilityStates[current].paintVisible;
        break;
      }
      if (hidden(current)) break;
      if (current == paintRoot) {
        parentVisible = true;
        break;
      }
    }
    if (parentState) {
      parentState->paintRead = read;
      parentState->paintVisible = parentVisible;
    }
    return parentVisible;
  }
  PlacedChildren& placedChildren(int parent) {
    return parent < 0 ? placedRoot : entries[parent].record->placedChildren;
  }
  void unplace(int slot) {
    auto& entry = entries[slot];
    if (entry.placedIn == kUnplaced) return;
    if (entry.placedIn >= 0 && !entries[entry.placedIn].record) {
      entry.placedIn = kUnplaced;
      return;
    }
    auto& siblings = placedChildren(entry.placedIn);
    // a commit can retire many siblings before the next order is emitted.
    siblings.order[entry.placedIndex] = -1;
    siblings.hasHoles = true;
    entry.placedIn = kUnplaced;
  }
  // a destroyed layer leaves the receiver's tree and its sublayers lose their parent.
  void destroyed(int slot) {
    unplace(slot);
    if (!entries[slot].record) return;
    auto& children = entries[slot].record->placedChildren;
    for (int child : children.order)
      if (child >= 0) entries[child].placedIn = kUnplaced;
    children.order.clear();
    children.hasHoles = false;
  }
  uint32_t nativeViewReasons(peach_core* core, int slot) const {
    uint32_t reasons = focusedInput(core, slot) ? PEACH_LAYER_FIRST_RESPONDER : 0;
    const auto kind = core->table->slot(slot).kind;
    if (kind == PEACH_NODE_SCROLL || kind == PEACH_NODE_LEAF || facts(core->table->handle(slot)) ||
        (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeExternalPaint))
      reasons |= PEACH_LAYER_PLATFORM_VIEW;
    return reasons;
  }
  void syncPeerReasons(peach_core* core, int slot) {
    auto& peer = peerStates[slot];
    const bool previous = peer.viewport || peer.reasons, effect = peer.effect;
    const bool drew = draws(peer);
    const bool mounted = live(core, slot);
    peer.reasons = mounted ? nativeViewReasons(core, slot) : 0;
    peer.viewport = mounted && mountScrollViewport(core, slot, true) && scrollsContent(core, slot);
    peer.fitsTexture = !peer.viewport || fitsOneTexture(core, slot);
#if defined(__ANDROID__)
    peer.effect = mounted && layersPaintEffect(core, slot);
#endif
    if (previous != bool(peer.viewport || peer.reasons) || effect != peer.effect) markPeerCount(slot);
    if (entries[slot].emitted && drew != draws(peer)) changedScopes.insert(slot);
  }
  void updatePeer(peach_core* core, int slot) {
    auto& peer = peerStates[slot];
    auto& previous = peer.mounted;
    const uint32_t reasons = peer.reasons;
    const bool needsDrawing = peer.needsDrawing();
    core->active->drawnEffects |= needsDrawing;
    const bool drawsContent = needsDrawing && hostDraws;
    if (!reasons && !drawsContent) {
      if (previous.node) peerChanges.push_back({previous.node, previous.parent, 0});
      previous = {};
      return;
    }
    const peach_node handle = core->table->handle(slot);
    peach_node parent = 0;
    for (int at = layerParent(core, slot); at >= 0; at = layerParent(core, at)) {
      if (nativeViewReasons(core, at)) {
        parent = core->table->handle(at);
        break;
      }
    }
    if (previous.node == handle && previous.parent == parent && previous.reasons == reasons &&
        previous.draws_content == drawsContent) return;
    if (previous.node && previous.node != handle) peerChanges.push_back({previous.node, previous.parent, 0});
    previous = {handle, parent, reasons, drawsContent};
    peerChanges.push_back(previous);
  }
  void remove(peach_core* core, int slot, std::vector<double>& ops, bool detached = false) {
    auto& entry = entries[slot];
    if (projectPeers) {
      auto& peer = peerStates[slot].mounted;
      if (peer.node) peerChanges.push_back({peer.node, peer.parent, 0});
      peer = {};
    }
    if (!entry.emitted) return;
    anchors.erase(slot);
    if (detached && entry.record) {
      // later commits may have recycled slots from the former child order.
      // unplace marks each child in this order as it retires.
      for (const int child : entry.record->placedChildren.order)
        if (child >= 0) remove(core, child, ops, true);
    }
    setEmitted(slot, false);
    entry.hiddenDetached = false;
#if defined(__ANDROID__)
    if (projectPeersOnly && core->table->handle(slot) == entry.node &&
        core->table->slot(slot).kind == PEACH_NODE_TEXT)
      painterSetDrawnText(core, slot, false);
#endif
    if (!projectPeersOnly) {
      destroyed(slot);
      if (entry.kind == kGroupLayer) ops.insert(ops.end(), {kOpDestroy, double(layer(slot) + 1)});
      ops.insert(ops.end(), {kOpDestroy, double(layer(slot))});
    }
    entry.record.reset();
    scrollCullOffsets.erase(slot);
    if (!detached) for (int child : entry.children) remove(core, child, ops);
  }
  void capture(peach_core* core, int slot, std::vector<double>& ops, bool reparent = false,
               uint8_t change = kChangeFull) {
    if (core->table->handle(slot) == core->active->container) return;
    auto& entry = entries[slot];
    if (projectPeersOnly) {
      if (!visible(core, slot)) { remove(core, slot, ops); return; }
      updatePeer(core, slot);
      const auto node = core->table->handle(slot);
      const bool fresh = !entry.emitted || entry.node != node;
      setEmitted(slot, true);
      entry.node = node;
#if defined(__ANDROID__)
      if (core->table->slot(slot).kind == PEACH_NODE_TEXT) {
        bool drawn = false;
        for (int at = visibilityStates[slot].parent; at >= 0; at = visibilityStates[at].parent) {
          const auto& parent = peerStates[at];
          if (!parent.viewport) continue;
          drawn = draws(parent);
          break;
        }
        painterSetDrawnText(core, slot, drawn);
      }
#endif
      if (fresh) for (int child : entry.children) capture(core, child, ops, true);
      return;
    }
    if (change == kChangeTransform && !reparent && entry.emitted && !isCulled(slot) &&
        !entry.paintReadsStamp && entry.node == core->table->handle(slot) && live(core, slot)
#if defined(__APPLE__)
        && !entry.preservesDepth &&
        !(core->active->device.personality == PEACH_PERSONALITY_IOS && transformStylePreservesDepth(core, slot))
#endif
    ) {
      const auto* i = core->table->integers(slot);
      const auto* d = core->table->doubles(slot);
      const double opacity = d[peach_scene::kOpacity] * canvasAnchorOpacity(slot);
      if (entry.record->fields[peach_composite::kOpacity] != opacity) {
        entry.record->fields[peach_composite::kOpacity] = opacity;
        ops.insert(ops.end(), {kOpSet, double(layer(slot)), double(peach_composite::kOpacity), opacity});
      }
      double matrix[16]{};
      for (int axis = 0; axis < 4; ++axis) matrix[axis * 5] = 1;
      const bool anchor = canvasAnchor(slot);
      if (!anchor && core->cold[slot].hasTransform) {
        if (transformStyleSingular(core, slot)) {
          std::fill_n(matrix, 15, 0.0);
        } else {
#if defined(__APPLE__)
          transformStyleDepthMatrix(core, slot, matrix);
          const bool ios = core->active->device.personality == PEACH_PERSONALITY_IOS;
          const int parentSlot = entry.parent == kRootLayer
              ? slotOf(core, core->active->container) : int((entry.parent - 2) / 2);
          if (ios && peach_layout::usesCssLayout(slot) &&
              !transformStylePreservesDepth(core, parentSlot)) {
            matrix[2] = matrix[6] = matrix[14] = 0;
          }
#else
          std::copy_n(transformStyleMatrix(core, slot), 16, matrix);
#endif
        }
        for (int axis = 0; axis < 3; ++axis) {
          matrix[12 + axis] *= scale;
          matrix[axis * 4 + 3] /= scale;
        }
      } else if (anchor || (i[kFlags] & kTransform)) {
        sceneLayerMatrix(slot, i, d, scale, matrix);
      }
      constexpr int base = peach_composite::kMatrix;
      int first = 0;
      while (first < 16 && entry.record->fields[base + first] == matrix[first]) ++first;
      if (first < 16) {
        int end = 16;
        while (end > first && entry.record->fields[base + end - 1] == matrix[end - 1]) --end;
        std::copy_n(matrix + first, end - first, entry.record->fields.data() + base + first);
        if (end == first + 1) {
          ops.insert(ops.end(), {kOpSet, double(layer(slot)), double(base + first), matrix[first]});
        } else {
          ops.insert(ops.end(), {kOpSetRange, double(layer(slot)), double(base + first), double(end - first)});
          ops.insert(ops.end(), matrix + first, matrix + end);
        }
      }
      return;
    }
    if (change == kChangeHit && !reparent && entry.emitted && !entry.hiddenDetached &&
        entry.node == core->table->handle(slot) && live(core, slot)) {
      const uint32_t hit = hitStyle(core, slot).mount;
      if (std::exchange(entry.hit, hit) != hit)
        ops.insert(ops.end(), {kOpSet, double(layer(slot)), peach_composite::kWidth,
                               entry.record->fields[peach_composite::kWidth]});
      return;
    }
    if (!visible(core, slot)) {
#if defined(__APPLE__)
      if (!projectPeers && core->active->hiddenActivityRoots && retainHiddenBacking(core, slot, ops)) return;
#endif
      if (!awaitingRetirement(core, slot)) remove(core, slot, ops);
      return;
    }
    if (projectPeers) updatePeer(core, slot);
    reparent |= std::exchange(entry.hiddenDetached, false);
    if (change == kChangeInlineTint && entry.emitted && entry.kind == kBackingLayer &&
        entry.node == core->table->handle(slot) && entry.record->paint.size() == 4 &&
        entry.record->paint[0] == double(kPaintTextItem) && entry.record->paint[3] < 0) {
      const double revision = -double(core->cold[slot].inlineTextRevision);
      if (entry.record->paint[3] != revision) {
        entry.record->paint[3] = revision;
        ops.insert(ops.end(), {kOpPaint, double(layer(slot)), 4, entry.record->paint[0], entry.record->paint[1],
                               entry.record->paint[2], revision});
      }
      return;
    }
    const auto* i = core->table->integers(slot);
    const auto* d = core->table->doubles(slot);
    const auto* f = core->table->floats(slot);
    const int parentSlot = layerParent(core, slot);
    const bool root = core->table->handle(parentSlot) == core->active->container;
    if (!root && !entries[parentSlot].emitted) capture(core, parentSlot, ops);
    const size_t firstOp = ops.size();
    const uint32_t parent = root ? kRootLayer : layer(parentSlot);
    const int kind = i[kPaintBits] & kPaintClip ? kGroupLayer : kBackingLayer;
    const bool fresh = !entry.emitted || entry.node != core->table->handle(slot) || entry.kind != kind;
    if (fresh) {
      if (entry.emitted) {
        destroyed(slot);
        if (entry.kind == kGroupLayer) ops.insert(ops.end(), {kOpDestroy, double(layer(slot) + 1)});
        ops.insert(ops.end(), {kOpDestroy, double(layer(slot))});
      }
      ops.insert(ops.end(), {kOpCreate, double(layer(slot)), double(kind)});
      if (kind == kGroupLayer) {
        ops.insert(ops.end(), {kOpCreate, double(layer(slot) + 1), kBackingLayer,
          kOpParent, double(layer(slot) + 1), double(layer(slot)), 0});
      }
      entry.node = core->table->handle(slot);
      setEmitted(slot, true);
      if (!entry.record) entry.record = std::make_unique<EmittedLayer>();
      entry.kind = kind;
    }
    auto& record = *entry.record;
    const bool placementChanged = fresh || reparent || entry.parent != parent;
    if (placementChanged) {
      placements.insert(root ? -1 : parentSlot);
      entry.parent = parent;
    }
    std::array<double, kLayerFields> fields{};
    const auto rowPresentation = listPresentation(core, slot);
    const bool anchor = canvasAnchor(slot);
    if (anchor) anchors.insert(slot);
    fields[peach_composite::kOpacity] = d[peach_scene::kOpacity] * rowPresentation.opacity * canvasAnchorOpacity(slot);
    const bool presented = i[kFlags] & kPresentedBox;
    const auto placement = peach_paint::projectedPlacement(slot);
    fields[peach_composite::kTranslateX] = (d[presented ? kPresentedX : kX] + placement.x) * scale;
    fields[peach_composite::kTranslateY] = (d[presented ? kPresentedY : kY] + placement.y) * scale;
    fields[peach_composite::kWidth] = d[peach_scene::kWidth] * scale;
    fields[peach_composite::kHeight] = d[peach_scene::kHeight] * scale;
    fields[kScale] = 1;
    if (!presented && rowPresentation.offset == 0) {
      // css layout keeps 1/64 point edges, and a layer between device pixels clips
      // hairline borders or resamples soft; snap static box edges once in the core
      peach_layout::snapMountedAxis(fields[peach_composite::kTranslateX], fields[peach_composite::kWidth], 1);
      peach_layout::snapMountedAxis(fields[peach_composite::kTranslateY], fields[peach_composite::kHeight], 1);
    } else {
      fields[rowPresentation.horizontal ? peach_composite::kTranslateX : peach_composite::kTranslateY] +=
          rowPresentation.offset * scale;
    }
    for (int axis = 0; axis < 4; ++axis) fields[peach_composite::kMatrix + axis * 5] = 1;
    const bool hasTransform = core->cold[slot].hasTransform;
#if defined(__APPLE__)
    const bool ios = core->active->device.personality == PEACH_PERSONALITY_IOS;
    const bool preservesDepth = ios && transformStylePreservesDepth(core, slot);
    const bool depthChanged = std::exchange(entry.preservesDepth, preservesDepth) != preservesDepth;
    if (!anchor && (hasTransform || preservesDepth)) {
#else
    if (!anchor && hasTransform) {
#endif
      auto* target = fields.data() + peach_composite::kMatrix;
      if (transformStyleSingular(core, slot)) {
        std::fill_n(target, 15, 0.0);
      } else {
#if defined(__APPLE__)
        transformStyleDepthMatrix(core, slot, target);
        if (ios && !preservesDepth && peach_layout::usesCssLayout(slot) &&
            !transformStylePreservesDepth(core, parentSlot)) {
          target[2] = target[6] = target[14] = 0;
        }
#else
        std::copy_n(transformStyleMatrix(core, slot), 16, target);
#endif
      }
      for (int axis = 0; axis < 3; ++axis) {
        target[12 + axis] *= scale;
        target[axis * 4 + 3] /= scale;
      }
    } else if (anchor || (i[kFlags] & kTransform)) {
      sceneLayerMatrix(slot, i, d, scale, fields.data() + peach_composite::kMatrix);
    }
    fields[kRadius] = d[kRadii] * scale;
    fields[kContinuous] = d[kShape] >= 0;
    for (int corner = 1; corner < 4; ++corner) fields[kCornerRadii + corner - 1] = d[kRadii + corner] * scale;
    const int firstField = kind == kGroupLayer ? kTexture : peach_composite::kOpacity;
    if (fresh) {
      ops.insert(ops.end(), {kOpSetRange, double(layer(slot)), double(firstField), double(kBindingCount - firstField)});
      ops.insert(ops.end(), fields.begin() + firstField, fields.begin() + kBindingCount);
    } else for (int field = firstField; field < kBindingCount;) {
      if (record.fields[field] == fields[field]) {
        ++field;
        continue;
      }
      const int start = field++;
      constexpr int matrix = peach_composite::kMatrix;
      constexpr int matrixEnd = matrix + 16;
      const bool matrixChanged = start >= matrix && start < matrixEnd;
      if (matrixChanged) {
        field = matrixEnd;
        while (record.fields[field - 1] == fields[field - 1]) --field;
      } else {
        const int limit = start < matrix ? matrix : kBindingCount;
        while (field < limit && record.fields[field] != fields[field]) ++field;
      }
      if (field == start + 1)
        ops.insert(ops.end(), {kOpSet, double(layer(slot)), double(start), fields[start]});
      else {
        ops.insert(ops.end(), {kOpSetRange, double(layer(slot)), double(start), double(field - start)});
        ops.insert(ops.end(), fields.begin() + start, fields.begin() + field);
      }
      if (matrixChanged) field = matrixEnd;
    }
    constexpr int matrixStart = peach_composite::kMatrix;
    constexpr int matrixEnd = matrixStart + 16;
    if (kind == kGroupLayer && (fresh ||
        !std::equal(fields.begin() + peach_composite::kTranslateY + 1, fields.begin() + matrixStart,
                    record.fields.begin() + peach_composite::kTranslateY + 1) ||
        !std::equal(fields.begin() + matrixEnd, fields.begin() + kBindingCount, record.fields.begin() + matrixEnd))) {
      auto paintFields = fields;
      paintFields[peach_composite::kOpacity] = 1;
      paintFields[peach_composite::kTranslateX] = paintFields[peach_composite::kTranslateY] = 0;
      std::fill_n(paintFields.data() + matrixStart, 16, 0);
      for (int axis = 0; axis < 4; ++axis) paintFields[matrixStart + axis * 5] = 1;
      ops.insert(ops.end(), {kOpSetRange, double(layer(slot) + 1), peach_composite::kOpacity,
        double(kBindingCount - peach_composite::kOpacity)});
      ops.insert(ops.end(), paintFields.begin() + peach_composite::kOpacity, paintFields.begin() + kBindingCount);
    }
    record.fields = fields;
    auto& paint = paintScratch;
    paint.clear();
    const bool ownVisible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
    const int paintBits = ownVisible ? i[kPaintBits] : 0;
    if (visualStyleRecord(core->visualStyles, core, slot).backfaceVisibility == PEACH_ENUM_backfaceVisibility_hidden)
      paint.insert(paint.end(), {kPaintHideBackfaceItem, 0});
#if defined(__APPLE__)
    const auto cssRadii = peach_style_store::cssCornerRadii(slot, d[peach_scene::kWidth],
        d[peach_scene::kHeight], peach_layout::usesCssLayout(slot));
    if (cssRadii) {
      const auto* curves = peach_style_store::cssCornerCurvatures(slot);
      paint.insert(paint.end(), {kPaintCornerRadiiItem, curves ? 12.0 : 8.0});
      for (const auto& radius : *cssRadii)
        paint.insert(paint.end(), {radius.width * scale, radius.height * scale});
      if (curves) paint.insert(paint.end(), curves->begin(), curves->end());
    }
#endif
    LegacyShadow shadow{};
    if (ownVisible && shadowStyleLegacy(core->shadowStyles, core, slot, shadow)) {
      paint.insert(paint.end(), {kPaintShadowItem, 9, shadow.offsetX * scale, shadow.offsetY * scale,
        shadow.radius * scale, 0, shadow.color[0], shadow.color[1], shadow.color[2], shadow.color[3], 0});
    }
    const auto& boxes = shadowStyleBoxes(core->shadowStyles, core, slot);
    const auto boxShadows = [&](bool inset) {
      if (!ownVisible) return;
      for (auto box = boxes.rbegin(); box != boxes.rend(); ++box) {
        if (box->inset != inset) continue;
        const auto* color = core->active->device.dark ? box->dark : box->light;
        paint.insert(paint.end(), {kPaintBoxShadowItem, 10, box->offsetX * scale, box->offsetY * scale,
          box->blur * scale / 2, box->spread * scale, color[0], color[1], color[2], color[3], double(box->inset),
          double(peach_paint::canvasProps(slot).rimShadowZoom > 0)});
      }
    };
    boxShadows(false);
#if defined(__APPLE__)
    bool paintReadsStamp = false;
    const bool blendedBackground = (paintBits & kPaintGradient) &&
        !peach_style_store::backgroundBlendModes(slot).empty();
    if (blendedBackground) {
      paintReadsStamp = true;
      paint.insert(paint.end(), {kPaintBlendedBackgroundItem, 3, double(slot), d[kPaintInputStamp],
                                 double(core->active->device.dark)});
    } else if (paintBits & kPaintGradient) {
      painterBackgroundTextPaint(core, slot, paint);
      if (peach_style_store::backgroundHasBorderAreaClip(slot)) {
        paintReadsStamp = true;
        paint.insert(paint.end(), {kPaintBorderAreaMaskItem, 2, double(slot), d[kPaintInputStamp]});
      }
    }
#else
    bool paintReadsStamp = false;
    constexpr bool blendedBackground = false;
#endif
    if (!blendedBackground && (paintBits & kPaintFill)) {
      const auto insets = (paintBits & kPaintGradient) ? layersFillInsets(core, slot) : std::nullopt;
      const auto clip = peach_style_store::backgroundClip(slot);
#if defined(__APPLE__)
      const bool lines = !peach_style_store::backgroundClipsText(clip) && painterInlineFillClip(core, slot, paint);
#else
      constexpr bool lines = false;
#endif
      const int flags = (peach_style_store::backgroundClipsText(clip) || lines ? kPaintGlyphClipped : 0)
          | (peach_style_store::backgroundClipsBorderArea(clip) ? kPaintBorderAreaClipped : 0);
      paint.insert(paint.end(), {double(kPaintFillItem | flags), insets ? 8.0 : 4.0,
          f[kFill], f[kFill + 1], f[kFill + 2], f[kFill + 3]});
      if (insets) paint.insert(paint.end(), insets->begin(), insets->end());
    }
    if (!blendedBackground && (paintBits & kPaintGradient)) painterGradientPaint(core, slot, paint);
    boxShadows(true);
    if ((paintBits & kPaintBorder) && !painterBorderImagePaint(core, slot, paint)
#if defined(__APPLE__)
        && !painterInlineBorder(core, slot, paint)
#endif
    ) {
      paint.insert(paint.end(), {kPaintBorderItem, 21});
      for (int side = 0; side < 4; ++side) paint.push_back(d[kBorderWidths + side] * scale);
      for (int channel = 0; channel < 16; ++channel) paint.push_back(f[kBorderColors + channel]);
      int stroke = (paintBits >> kPaintBorderStyleShift) & kPaintBorderStyleMask;
#if defined(__APPLE__)
      const int squareStroke = peach_paint::cssSquareBorderStroke(stroke, d + kBorderWidths);
      if (ios && squareStroke != stroke && (paintBits & kPaintBorderUniform) &&
          !cssRadii && d[kShape] < 0 && peach_layout::usesCssLayout(slot) &&
          peach_paint::hasUniformSquareBorder(d + kBorderWidths, d + kRadii))
        stroke = squareStroke;
#endif
      paint.push_back(stroke);
    }
    if (paintBits & kPaintOutline) {
      const auto& outline = outlineStyleRecord(core->outlineStyles, core, slot);
      paint.insert(paint.end(), {kPaintOutlineItem, 7, outline.width * scale, outline.offset * scale,
        outline.color[0], outline.color[1], outline.color[2], outline.color[3], double(outline.style)});
    }
    if (ownVisible && core->table->slot(slot).kind == PEACH_NODE_TEXT) {
      const auto* record = textRecord(core, slot);
      if (peach_layout::inBlockFlow(slot))
        paint.insert(paint.end(), {kPaintTextItem, 2, double(slot), -double(core->cold[slot].inlineTextRevision)});
      else if (record)
        paint.insert(paint.end(), {kPaintTextItem, 2, double(slot), core->cold[slot].localPaintRevision});
    }
    if (ownVisible && core->table->slot(slot).kind == PEACH_NODE_IMAGE) {
      ImageDraw image{};
      if (imageDraw(core, slot, image))
        paint.insert(paint.end(), {double(kPaintImageItem | (image.pixelated ? kPaintNearest : 0)),
          11, double(image.image), 1, double(image.resizeMode),
          image.tint[0], image.tint[1], image.tint[2], image.tint[3],
          0, 0, image.imageWidth, image.imageHeight});
    }
    const auto line = polylineRead(core, slot);
    if (ownVisible && line.count) {
      paint.insert(paint.end(), {kPaintPolylineItem, double(11 + line.count * 2),
        line.color[0], line.color[1], line.color[2], line.color[3], line.width * scale,
        double(line.cap), double(line.join), line.miter_limit, line.trim_start, line.trim_end, double(line.count)});
      for (size_t point = 0; point < line.count; ++point)
        paint.insert(paint.end(), {line.points[point].x * scale, line.points[point].y * scale});
    }
    [[maybe_unused]] const bool filteredFill = core->table->slot(slot).kind == PEACH_NODE_BOX &&
        i[kFirstChild] < 0 && paint.size() == 6 && paint[0] == kPaintFillItem &&
        painterFilterFill(core, slot, paint);
#if defined(__APPLE__)
    if (ownVisible && peach_paint::cssHasForegroundFilter(slot) && !peach_paint::cssHasBackdropFilter(slot) && !filteredFill) {
      const auto kind = core->table->slot(slot).kind;
      if (kind == PEACH_NODE_BOX || (kind == PEACH_NODE_IMAGE && resourceOf(core, imageShown(core, slot)))) {
        paintReadsStamp = true;
        paint.insert(paint.end(), {kPaintFilterImageItem, 1, d[kSelfGen]});
      }
    }
    painterLayerMasks(core, slot, paint);
    if (rowPresentation.clipping) {
      const bool horizontal = rowPresentation.horizontal;
      const double extent = d[horizontal ? peach_scene::kWidth : peach_scene::kHeight];
      const auto [visible, fade] = peach::list::revealEdge(extent, rowPresentation);
      if (fade > 0.5 && d[peach_scene::kWidth] > 0 && d[peach_scene::kHeight] > 0) {
        const double from = (visible - fade) / extent, to = visible / extent;
        // op 2 intersects with any mask the row's style already has
        paint.insert(paint.end(), {kPaintGradientMaskItem, 20, 2, 0, 0,
          d[peach_scene::kWidth] * scale, d[peach_scene::kHeight] * scale,
          horizontal ? from : 0, horizontal ? 0 : from, horizontal ? to : 0, horizontal ? 0 : to, 2,
          0, 0, 0, 0, 1, 1, 0, 0, 0, 0});
      } else {
        const double width = (horizontal ? visible : d[peach_scene::kWidth]) * scale;
        const double height = (horizontal ? d[peach_scene::kHeight] : visible) * scale;
        paint.insert(paint.end(), {kPaintClipPathItem, 14, 1, kClipMove, 0, 0,
          kClipLine, width, 0, kClipLine, width, height, kClipLine, 0, height, kClipClose});
      }
    }
    if (ownVisible && peach_paint::cssHasBackdropFilter(slot))
      paint.insert(paint.end(), {kPaintBackdropItem, 0});
#endif
    entry.paintReadsStamp = paintReadsStamp;
    const auto vectorRevision = core->cold[slot].vectorRevision();
#if defined(__APPLE__)
    if (preservesDepth) paint.insert(paint.end(), {kPaintPreserveDepthItem, 0});
#endif
    if (fresh || record.paint != paint || record.vectorRevision != vectorRevision) {
      if (!fresh || !paint.empty()) {
        ops.insert(ops.end(), {kOpPaint, double(layer(slot) + (kind == kGroupLayer ? 1 : 0)), double(paint.size())});
        ops.insert(ops.end(), paint.begin(), paint.end());
      }
      record.paint.swap(paint);
      record.vectorRevision = vectorRevision;
    }
    auto& scroll = scrollScratch;
    scrollNodeValues(core, slot, layer(slot), scroll);
    if (fresh || !equal(record.scroll, scroll)) {
      if (!fresh || !scroll.empty()) {
        ops.insert(ops.end(), {kOpScrollNode, double(layer(slot)), double(scroll.size())});
        ops.insert(ops.end(), scroll.begin(), scroll.end());
      }
      record.scroll.swap(scroll);
    }
    auto* css = cssScrollFor(core, slot);
    const bool offsetChanged = css && std::exchange(css->offsetDirty, false);
    const uint32_t hit = hitStyle(core, slot).mount;
    const auto interfaceStyle = mountInterfaceStyle(core, slot, parentSlot);
    const auto accessibility = core->cold[slot].accessibilityRevision();
    const bool accessibilityChanged = record.accessibilityRevision != accessibility;
    const auto clip = placement.clips
        ? std::optional{std::array{placement.left, placement.top, placement.right, placement.bottom}}
        : std::nullopt;
    bool needsViewChanged = false;
#if defined(__APPLE__)
    const auto nodeKind = core->table->slot(slot).kind;
    if (ios && (nodeKind == PEACH_NODE_BOX || nodeKind == PEACH_NODE_IMAGE))
      needsViewChanged = std::exchange(entry.needsView, layersNeedView(core, slot)) != entry.needsView;
#endif
    // metadata can change without pixels; replay a field so native mounts read it.
    const bool projected = peach_paint::cssPaintParent(slot) >= 0;
    if (!fresh && (entry.hit != hit || entry.interfaceStyle != interfaceStyle ||
                   accessibilityChanged || needsViewChanged || offsetChanged ||
                   projected != entry.projected || clip != record.projectedClip ||
                   (!placementChanged && clip && ops.size() == firstOp)))
      ops.insert(ops.end(), {kOpSet, double(layer(slot)), peach_composite::kWidth, fields[peach_composite::kWidth]});
    entry.hit = hit;
    entry.interfaceStyle = interfaceStyle;
    entry.projected = projected;
    record.projectedClip = clip;
    record.projectedX = placement.x;
    record.projectedY = placement.y;
    record.accessibilityRevision = accessibility;
#if defined(__APPLE__)
    if (fresh || depthChanged) for (int child : entry.children) capture(core, child, ops, fresh);
#else
    if (fresh) for (int child : entry.children) capture(core, child, ops, true);
#endif
  }

  void compactPlacements(PlacedChildren& children) {
    if (!std::exchange(children.hasHoles, false)) return;
    std::erase(children.order, -1);
    for (uint32_t at = 0; at < children.order.size(); ++at)
      entries[children.order[at]].placedIndex = at;
  }

  // moves only the children outside the longest run the receiver already holds in order, so an
  // insertion does not reparent every sibling after it.
  void place(int key, uint32_t parent, uint32_t offset, const std::vector<int32_t>& children, std::vector<double>& ops) {
    auto& placed = placedChildren(key);
    compactPlacements(placed);
    auto& current = placed.order;
    if (current.empty()) {
      current.reserve(children.size());
      for (int child : children) {
        if (!entries[child].placeable()) continue;
        unplace(child);
        ops.insert(ops.end(), {kOpParent, double(layer(child)), double(parent), double(current.size() + offset)});
        entries[child].placedIndex = current.size();
        current.push_back(child);
        entries[child].placedIn = key;
      }
      return;
    }
    if (std::ranges::equal(current, children)) return;
    const auto move = [&](int child, int before) {
      unplace(child);
      compactPlacements(placed);
      const uint32_t index = before == kUnplaced ? 0 : entries[before].placedIndex + 1;
      current.insert(current.begin() + index, child);
      entries[child].placedIn = key;
      for (uint32_t next = index; next < current.size(); ++next)
        entries[current[next]].placedIndex = next;
      ops.insert(ops.end(), {kOpParent, double(layer(child)), double(parent), double(index + offset)});
    };
    bool reordered = false;
    uint32_t nextIndex = 0;
    for (int child : children) {
      const auto& entry = entries[child];
      if (!entry.placeable() || entry.placedIn != key) continue;
      if (entry.placedIndex < nextIndex) {
        reordered = true;
        break;
      }
      nextIndex = entry.placedIndex + 1;
    }
    int before = kUnplaced;
    if (!reordered) {
      for (size_t at = 0; at < children.size();) {
        const int child = children[at++];
        if (!entries[child].placeable()) continue;
        if (entries[child].placedIn != key) {
          const auto first = at - 1;
          while (at < children.size() && entries[children[at]].placeable() && entries[children[at]].placedIn != key) ++at;
          if (at == first + 1) {
            move(child, before);
          } else {
            const uint32_t start = before == kUnplaced ? 0 : entries[before].placedIndex + 1;
            for (size_t i = first; i < at; ++i) unplace(children[i]);
            current.insert(current.begin() + start, children.begin() + first, children.begin() + at);
            const auto end = start + (at - first);
            for (uint32_t i = start; i < end; ++i) {
              const int moved = current[i];
              entries[moved].placedIn = key;
              ops.insert(ops.end(), {kOpParent, double(layer(moved)), double(parent), double(i + offset)});
            }
            for (uint32_t i = start; i < current.size(); ++i)
              entries[current[i]].placedIndex = i;
          }
        }
        before = children[at - 1];
      }
      return;
    }
    std::vector<int> desired;
    desired.reserve(children.size());
    for (int child : children)
      if (entries[child].placeable()) desired.push_back(child);
    std::vector<size_t> tails, previous(desired.size(), SIZE_MAX);
    for (size_t at = 0; at < desired.size(); ++at) {
      const auto& entry = entries[desired[at]];
      if (entry.placedIn != key) continue;
      const auto run = std::lower_bound(tails.begin(), tails.end(), entry.placedIndex,
        [&](size_t tail, uint32_t value) { return entries[desired[tail]].placedIndex < value; });
      if (run != tails.begin()) previous[at] = *(run - 1);
      if (run == tails.end()) tails.push_back(at); else *run = at;
    }
    std::vector<bool> stays(desired.size());
    for (size_t at = tails.back(); at != SIZE_MAX; at = previous[at]) stays[at] = true;
    for (size_t at = 0; at < desired.size(); ++at) {
      const int child = desired[at];
      if (!stays[at]) move(child, before);
      before = child;
    }
  }
  void placeChildren(peach_core* core, int root, std::vector<double>& ops) {
    if (placements.empty()) return;
    struct Parent { int slot, depth; };
    std::vector<Parent> parents;
    parents.reserve(placements.size());
    for (int slot : placements) {
      if (slot >= 0 && !entries[slot].emitted) continue;
      int depth = 0;
      for (int ancestor = slot; ancestor >= 0; ancestor = core->table->integers(ancestor)[kParent]) ++depth;
      parents.push_back({slot, depth});
    }
    std::sort(parents.begin(), parents.end(), [](const Parent& a, const Parent& b) { return a.depth < b.depth; });
    for (const auto& parent : parents) {
      if (parent.slot < 0) place(-1, kRootLayer, 0, entries[root].children, ops);
      else place(parent.slot, layer(parent.slot), entries[parent.slot].kind == kGroupLayer ? 1 : 0,
                 entries[parent.slot].children, ops);
    }
    placements.clear();
  }
};

#if defined(__ANDROID__)
void peach_core_impl::mountChanged(peach_core* core, int slot, uint8_t change) {
  auto& changes = core->active->mountChanges;
  for (int at = slot; at >= 0; at = core->table->integers(at)[kParent], change = kMountInside) {
    if (size_t(at) >= changes.size()) changes.resize(size_t(at) + 1);
    if (!changes[at]) core->active->mountChangedSlots.push_back(at);
    if ((changes[at] & change) == change && change == kMountInside) return;
    changes[at] |= change;
  }
}
#else
void peach_core_impl::mountChanged(peach_core*, int, uint8_t) {}
#endif

std::optional<std::array<double, 4>> peach_core_impl::layersFillInsets(peach_core* core, int slot) {
  namespace style = peach_style_store;
  const auto* d = core->table->doubles(slot);
  const double width = d[peach_scene::kWidth], height = d[peach_scene::kHeight];
  if (!(width > 0 && height > 0)) return std::nullopt;
  double content[4]{}, adjusted[4];
  if (style::backgroundClip(slot) == style::BackgroundBox::Content) peach_layout::contentInsets(slot, content, nullptr);
  const auto* insets = style::backgroundLayerClip(slot, -1, width, height, d + kBorderWidths, content,
      style::backgroundScroll(slot, width, height, d + kScrollX), adjusted);
  if (!insets) return std::nullopt;
  return style::relativeBackgroundInsets(insets, width, height);
}

void peach_core_impl::layersChanged(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSelf);
  if (!core->active->layerStream) return;
  const bool first = core->active->layerStream->pending.empty();
  core->active->layerStream->mark(slot);
  if (first && core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
  const int parent = core->table->integers(slot)[kParent];
  if (parent >= 0 && core->table->slot(parent).kind == PEACH_NODE_SCROLL)
    core->active->layerStream->mark(parent);
  for (int current = parent; current >= 0 &&
       core->table->slot(current).kind == PEACH_NODE_TEXT; current = core->table->integers(current)[kParent])
    core->active->layerStream->mark(current);
}

void peach_core_impl::layersAppearanceChanged(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSubtree);
  layersChanged(core, slot);
  auto* stream = core->active->layerStream;
  if (!stream || size_t(slot) >= stream->entries.size()) return;
  for (const int child : stream->entries[slot].children)
    if (size_t(child) < stream->entries.size()) stream->mark(child);
}
void peach_core_impl::layersProjectedPlacementChanged(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSelf);
  auto* stream = core->active->layerStream;
  if (!stream) return;
  if (size_t(slot) < stream->entries.size()) {
    const auto& entry = stream->entries[slot];
    // the host needs the shape of every inherited clip even when the offset is unchanged.
    if (entry.emitted && entry.record && entry.projected && !entry.record->projectedClip &&
        entry.node == core->table->handle(slot)) {
      const auto placement = peach_paint::projectedPlacement(slot);
      if (!placement.clips && placement.x == entry.record->projectedX && placement.y == entry.record->projectedY) return;
    }
  }
  layersChanged(core, slot);
}
void peach_core_impl::layersPaintChanged(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSelf);
  auto* stream = core->active->layerStream;
  if (!stream) return;
  const bool first = stream->pending.empty();
  stream->mark(slot, kChangePaint);
  if (first && core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
  for (int current = core->table->integers(slot)[kParent]; current >= 0 &&
       core->table->slot(current).kind == PEACH_NODE_TEXT; current = core->table->integers(current)[kParent])
    stream->mark(current, kChangePaint);
}
// an ancestor's pointer events moved. a layer that is not emitted reads its hit mode when it is.
void peach_core_impl::layersHitChanged(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSelf);
  auto* stream = core->active->layerStream;
  if (!stream) return;
  if (stream->projectPeers) return layersChanged(core, slot);
  if (size_t(slot) >= stream->entries.size() || !stream->entries[slot].emitted) return;
  const bool first = stream->pending.empty();
  stream->mark(slot, kChangeHit);
  if (first && core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
}
void peach_core_impl::layersInlineTintChanged(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSelf);
  auto* stream = core->active->layerStream;
  if (!stream) return;
  const bool first = stream->pending.empty();
  stream->mark(slot, kChangeInlineTint);
  if (first && core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
}
void peach_core_impl::layersTransformChanged(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSelf);
  auto* stream = core->active->layerStream;
  if (!stream) return;
  const bool first = stream->pending.empty();
  stream->mark(slot, kChangeTransform);
  if (first && core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
  const int parent = core->table->integers(slot)[kParent];
  if (parent >= 0 && core->table->slot(parent).kind == PEACH_NODE_SCROLL)
    stream->mark(parent);
  for (int current = parent; current >= 0 &&
       core->table->slot(current).kind == PEACH_NODE_TEXT; current = core->table->integers(current)[kParent])
    stream->mark(current);
  // anchors size and fade from the camera scale, so a camera move re-sends them
  if (peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::camera) {
    std::erase_if(stream->anchors, [&](int anchor) {
      if (!canvasAnchor(anchor) || !stream->entries[anchor].emitted) return true;
      stream->mark(anchor, kChangeTransform);
      return false;
    });
  }
}
bool peach_core_impl::layersScroll(peach_core* core) {
  return !core->active->nativeScrollNodes.empty() ||
      std::ranges::any_of(core->active->cssScrolls, [](const auto& scroll) { return scroll.userAxes != 0; });
}
bool peach_core_impl::layersNodeFar(peach_core* core, int slot) {
  const auto* stream = core->active->layerStream;
  return stream && stream->isNodeFar(slot);
}
uint64_t peach_core_impl::layersFarRevision(peach_core* core) {
  const auto* stream = core->active->layerStream;
  return stream ? stream->farRevision : 0;
}
namespace {
peach_damage::Damage scrollSight(peach_core* core, peach_core_impl::LayerStream* stream,
                                 int slot, const peach_damage::Damage& sight) {
  // a platform view may show its children elsewhere than the core lays them out
  const auto& around = stream->facts(core->table->handle(slot)) ? peach_damage::kFullDamage : sight;
  if (!mountScrollViewport(core, slot, stream->projectPeers)) return around;
  // a scroll the frame has not heard of yet, such as a key's, still shows what is mounted
  constexpr double kAhead = 0.25;
  const auto* d = core->table->doubles(slot);
  const double w = d[peach_scene::kWidth], h = d[peach_scene::kHeight];
  return LayerStream::intersect(around, LayerStream::project(slot, stream->origin(core, slot),
      -w * kAhead, -h * kAhead, w * (1 + kAhead), h * (1 + kAhead)));
}
peach_damage::Damage paintSight(peach_core* core, peach_core_impl::LayerStream* stream, int slot) {
  std::vector<int> chain;
  for (int at = stream->visibilityStates[slot].parent;
       at >= 0 && size_t(at) < stream->visibilityStates.size();
       at = stream->visibilityStates[at].parent)
    chain.push_back(at);
  auto sight = peach_damage::kFullDamage;
  for (auto at = chain.rbegin(); at != chain.rend(); ++at)
    sight = scrollSight(core, stream, *at, sight);
  return sight;
}
}
peach_damage::Damage peach_core_impl::layersSight(peach_core* core, int slot, const peach_damage::Damage& sight) {
  auto* stream = core->active->layerStream;
  if (!stream || !stream->hasCullState || size_t(slot) >= stream->origins.size()) return peach_damage::kFullDamage;
  const auto& base = stream->isHoisted(core, slot) ? paintSight(core, stream, slot) : sight;
  return scrollSight(core, stream, slot, base);
}
bool peach_core_impl::layersInSight(peach_core* core, int slot, const peach_damage::Damage& sight) {
  auto* stream = core->active->layerStream;
  if (!stream || size_t(slot) >= std::min(stream->entries.size(), stream->origins.size())) return true;
  if (size_t(slot) < stream->visibilityStates.size() && stream->visibilityStates[slot].nearHoisted)
    return true;
  if (size_t(slot) < stream->visibilityStates.size() && stream->visibilityStates[slot].outsideScroller)
    return false;
  const auto& active = stream->hasCullState && stream->isHoisted(core, slot)
      ? paintSight(core, stream, slot) : sight;
  return active.full || LayerStream::intersects(stream->extent(core, slot), active);
}
bool peach_core_impl::layersOutOfSight(peach_core* core, int slot) {
  auto* stream = core->active->layerStream;
  const bool usePaint = stream && stream->hasCullState && size_t(slot) < stream->visibilityStates.size() &&
      stream->visibilityStates[slot].parent >= 0;
  std::vector<int> path;
  for (int at = slot; at >= 0;
       at = usePaint && size_t(at) < stream->visibilityStates.size()
           ? stream->visibilityStates[at].parent : core->table->integers(at)[kParent])
    path.push_back(at);
  auto sight = peach_damage::kFullDamage;
  for (auto at = path.rbegin(); at != path.rend(); ++at) {
    if (!layersInSight(core, *at, sight)) return true;
    sight = layersSight(core, *at, sight);
  }
  return false;
}
#if defined(__APPLE__)
bool peach_core_impl::layersNodeCulled(peach_core* core, int slot) {
  const auto* stream = core->active->layerStream;
  return stream && stream->hasCullState && slot >= 0 && size_t(slot) < stream->visibilityStates.size() &&
      stream->isCulled(slot);
}
#endif

void peach_core_impl::layersNativeScrolled(peach_core* core, int slot, double x, double y) {
  mountChanged(core, slot, kMountSelf);
  auto* stream = core->active->layerStream;
  if (!stream) return;
  if (stream->scrollAffectsPaint || peach_style_store::backgroundHasLocalAttachment(slot))
    return layersChanged(core, slot);
  if (stream->culls() && stream->hasCullState && size_t(slot) < stream->entries.size()) {
    if (mountScrollViewport(core, slot, stream->projectPeers)) {
      const auto& entry = stream->entries[slot];
      const auto* d = core->table->doubles(slot);
      const auto cullIt = stream->scrollCullOffsets.find(slot);
      const double cullX = cullIt != stream->scrollCullOffsets.end() ? cullIt->second.first : 0.0;
      const double cullY = cullIt != stream->scrollCullOffsets.end() ? cullIt->second.second : 0.0;
      // visibility mounts a viewport of overscan on each side.
      const bool insideWindow = entry.nativeCullWindow &&
          std::abs(x - cullX) < d[peach_scene::kWidth] * 0.5 &&
          std::abs(y - cullY) < d[peach_scene::kHeight] * 0.5;
      if (!insideWindow) {
        if (!entry.nativeCullWindow || entry.paintReadsStamp || (entry.record && entry.record->projectedClip))
          return layersChanged(core, slot);
        // uikit has moved the viewport; only its visibility window needs refreshing.
        const bool first = stream->pending.empty();
        stream->mark(slot, kChangeCullWindow);
        if (first && core->services.request_frame)
          core->services.request_frame(core->services.user, core->active->surface);
        return;
      }
    } else {
      // program-only scrollers can move against an inherited culling window.
      for (int parent = core->table->integers(slot)[kParent]; parent >= 0;
           parent = core->table->integers(parent)[kParent]) {
        if (mountScrollViewport(core, parent, stream->projectPeers)) return layersChanged(core, slot);
      }
    }
  }
  if (stream->scrollAffectsVirtualViews && core->services.request_frame)
    core->services.request_frame(core->services.user, core->active->surface);
}
// a host that reads layers mounts native views, so positioned boxes stay in the
// native scroll views that clip them (refreshCssPositionProjection)
static peach_core_impl::LayerStream& openLayerStream(peach_core* core) {
  if (!core->active->layerStream) {
    core->active->layerStream = new peach_core_impl::LayerStream;
    core->active->cssPositionProjectionDirty = true;
  }
  return *core->active->layerStream;
}
void peach_core_impl::layersObserveNativeScroll(peach_core* core, bool paint, bool virtualViews) {
  if (!core) return;
  if (!core->active->layerStream && !paint && !virtualViews) return;
  auto& stream = openLayerStream(core);
  stream.scrollAffectsPaint = paint;
  stream.scrollAffectsVirtualViews = virtualViews;
}
void peach_core_impl::layersDetachForRetirement(peach_core* core, peach_node root) {
  auto* stream = core->active->layerStream;
  if (!stream) return;
  const int slot = surfaceSlot(core, root);
  if (slot < 0 || root == core->active->root || core->table->integers(slot)[kParent] >= 0) return;
  stream->retiringRoots.insert(root);
  const auto detach = [&](int branch) {
    if (size_t(branch) >= stream->entries.size()) return false;
    const auto& entry = stream->entries[branch];
    if (!entry.emitted || entry.node != core->table->handle(branch) || entry.placedIn == kUnplaced)
      return false;
    stream->unplace(branch);
    stream->operations.insert(stream->operations.end(), {kOpParent, double(layer(branch)), kNoParent, -1});
    stream->mark(branch);
    return true;
  };
  const auto detachChildren = [&](auto&& visit, int branch) -> void {
    if (detach(branch)) return;
    const auto* node = core->table->integers(branch);
    if (!(node[kFlags] & kDisplayContents)) return;
    for (int child = node[kFirstChild]; child >= 0; child = core->table->integers(child)[kNextSibling])
      visit(visit, child);
  };
  detachChildren(detachChildren, slot);

  // projected backings can sit outside their authored branch in the mount tree.
  const auto belongsToBranch = [&](int candidate) {
    for (int parent = candidate; parent >= 0; parent = core->table->integers(parent)[kParent])
      if (parent == slot) return true;
    return false;
  };
  for (const int projected : core->active->cssProjectedNodes) {
    if (size_t(projected) >= stream->entries.size() || !belongsToBranch(projected)) continue;
    if (!belongsToBranch(stream->entries[projected].placedIn)) detach(projected);
  }
}

bool peach_core_impl::layersAwaitRetirement(peach_core* core, peach_node node) {
  auto* stream = core->active->layerStream;
  if (!stream || stream->retiringRoots.empty()) return false;
  const int slot = surfaceSlot(core, node);
  return slot >= 0 && stream->awaitingRetirement(core, slot);
}

void peach_core_impl::layersRetire(peach_core* core, int slot) {
  mountChanged(core, slot, kMountSelf);
  if (!core->active->layerStream) return;
  auto& stream = *core->active->layerStream;
  stream.eraseFacts(core->table->handle(slot));
  if (size_t(slot) < stream.entries.size())
    stream.remove(core, slot, stream.operations, stream.awaitingRetirement(core, slot));
  if (!stream.retiringRoots.empty()) stream.retiringRoots.erase(core->table->handle(slot));
  if (!stream.childrenWindows.empty()) stream.childrenWindows.erase(slot);
  stream.mark(slot);
}
void peach_core_impl::layersDestroy(peach_core* core) { delete core->active->layerStream; core->active->layerStream = nullptr; }

#if defined(__ANDROID__)
bool peach_core_impl::layersPaintEffect(peach_core* core, int slot) {
  using namespace peach_scene;
  const auto border = peach_paint::cssBorderImagePosition(slot);
  return peach_paint::cssPaintEffects(slot) ||
      (border != peach_paint::cssBorderImages.end() && border->slot == slot) ||
      peach_style_store::backgroundHasTextClip(slot) || peach_style_store::backgroundHasBorderAreaClip(slot) ||
      (core->table->integers(slot)[kPaintBits] & (kPaintGlass | kPaintMaterial));
}
#endif
bool peach_core_impl::layersDrawsContent(peach_core* core, peach_node node) {
  const auto* stream = core->active->layerStream;
  const int slot = slotOf(core, node);
  if (!stream || slot < 0 || size_t(slot) >= stream->peerStates.size()) return false;
  const auto& peer = stream->peerStates[slot].mounted;
  return peer.node == node && peer.draws_content;
}

int peach_core_impl::hostedCssScrollAxis(peach_core* core, int slot) {
  const auto* css = slot < 0 ? nullptr : cssScrollFor(core, slot);
  return css ? css->userAxes - 1 : -1;
}

double peach_core_impl::hostedCssScrollOrigin(peach_core* core, int slot) {
  const int axis = hostedCssScrollAxis(core, slot);
  if (axis < 0 || axis == 1 || !rightToLeft(core, slot)) return 0;
  return std::max(0., cssScrollFor(core, slot)->content[0] - core->table->doubles(slot)[peach_scene::kWidth]);
}

bool peach_core_impl::layersDrawsNode(peach_core* core, peach_node node) {
  const SurfaceScope scope(core, node);
  if (!scope || !core->active->layerStream || !core->active->layerStream->projectPeers) return false;
  const int slot = slotOf(core, node);
  if (slot < 0 || !live(core, slot)) return false;
  for (int parent = layerParent(core, slot); parent >= 0;
       parent = layerParent(core, parent)) {
    if (layersDrawsContent(core, core->table->handle(parent))) return true;
  }
  return false;
}

#if defined(__APPLE__)
bool peach_core_impl::layersListPreparationPending(peach_core* core) {
  const auto* stream = core->active->layerStream;
  return stream && stream->listPreparationPending;
}
void peach_core_impl::layersSetListPreparationPending(peach_core* core, bool pending) {
  if (auto* stream = core->active->layerStream) stream->listPreparationPending = pending;
}

int peach_core_impl::layersListRowExtent(peach_core* core, int row, peach_rect& frame) {
  auto* stream = core->active->layerStream;
  if (!stream || !stream->culls() || row < 0 || size_t(row) >= stream->entries.size()) return -1;
  const auto presentation = listPresentation(core, row);
  if (presentation.offset || presentation.clipping || presentation.opacity != 1) return -1;
  int scroll = core->table->integers(row)[kParent];
  for (; scroll >= 0 && core->table->slot(scroll).kind != PEACH_NODE_SCROLL;
       scroll = core->table->integers(scroll)[kParent]) {}
  if (scroll < 0 || size_t(scroll) >= stream->entries.size() || !stream->entries[scroll].nativeCullWindow)
    return -1;
  const auto& viewport = stream->origin(core, scroll);
  if (!viewport.axisAligned) return -1;
  const auto& extent = stream->extent(core, row);
  if (extent.none || extent.full) return -1;
  const auto cullIt = stream->scrollCullOffsets.find(scroll);
  const double cullX = cullIt != stream->scrollCullOffsets.end() ? cullIt->second.first : 0.0;
  const double cullY = cullIt != stream->scrollCullOffsets.end() ? cullIt->second.second : 0.0;
  frame = {cullX + (extent.left - viewport.x) / viewport.scaleX,
           cullY + (extent.top - viewport.y) / viewport.scaleY,
           (extent.right - extent.left) / viewport.scaleX,
           (extent.bottom - extent.top) / viewport.scaleY};
  return scroll;
}
#endif

bool peach_core_impl::layersPending(peach_core* core) {
  const auto& surface = *core->active;
  const auto* stream = surface.layerStream;
  if (!stream || !stream->initialized || surface.commitLayoutPending || surface.leafLayoutPending ||
      surface.cssPositionProjectionDirty || !stream->pending.empty() || stream->focused != surface.focus.handle ||
      !stream->operations.empty() || !stream->placements.empty()) return true;
  const auto& device = surface.device;
  return stream->scale != device.scale || stream->width != std::ceil(device.width * device.scale) ||
      stream->height != std::ceil(device.height * device.scale);
}

extern "C" peach_status peach_layers_reset(peach_core* core, peach_surface surface) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  std::unique_ptr<LayerStream> previous(std::exchange(core->active->layerStream, nullptr));
  if (previous) {
    auto& stream = openLayerStream(core);
    stream.platformFacts = std::move(previous->platformFacts);
    stream.platformFactCounts = previous->platformFactCounts;
    stream.platformAttachmentSnapshot = std::move(previous->platformAttachmentSnapshot);
    stream.accessibilityClientAttached = previous->accessibilityClientAttached;
  }
  return PEACH_OK;
}
extern "C" peach_status peach_mount_virtual_view(peach_core* core, peach_node node, peach_virtual_view_record* out) {
  const SurfaceScope scope(core, node);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || core->active->transaction) return PEACH_E_STATE;
  settleLayout(core);
  int scroll = core->table->integers(slot)[kParent];
  while (scroll >= 0 && core->table->slot(scroll).kind != PEACH_NODE_SCROLL)
    scroll = core->table->integers(scroll)[kParent];
  *out = {};
  const auto* d = core->table->doubles(slot);
  double x[4] = {0, d[peach_scene::kWidth], 0, d[peach_scene::kWidth]};
  double y[4] = {0, 0, d[peach_scene::kHeight], d[peach_scene::kHeight]};
  for (int current = slot; current >= 0 && current != scroll; current = core->table->integers(current)[kParent]) {
    const auto* i = core->table->integers(current);
    const auto* values = core->table->doubles(current);
    if (i[kFlags] & kTransformUnbounded) return PEACH_OK;
    const auto* m = values + peach_scene::kMatrix;
    const bool presented = i[kFlags] & kPresentedBox;
    for (int corner = 0; corner < 4; ++corner) {
      if (current != slot) {
        const double zoom = values[kZoomScale] > 0 ? values[kZoomScale] : 1;
        x[corner] = x[corner] * zoom - values[kScrollX];
        y[corner] = y[corner] * zoom - values[kScrollY];
      }
      if (i[kFlags] & kTransform) {
        const double px = x[corner], py = y[corner];
        const double z = m[6] * px + m[7] * py + m[8];
        if (!(z > 0) || !std::isfinite(z)) return PEACH_OK;
        x[corner] = (m[0] * px + m[1] * py + m[2]) / z;
        y[corner] = (m[3] * px + m[4] * py + m[5]) / z;
      }
      x[corner] += values[presented ? kPresentedX : kX];
      y[corner] += values[presented ? kPresentedY : kY];
      if (!std::isfinite(x[corner]) || !std::isfinite(y[corner])) return PEACH_OK;
    }
  }
  const auto left = *std::min_element(x, x + 4), top = *std::min_element(y, y + 4);
  out->target = {left, top, *std::max_element(x, x + 4) - left, *std::max_element(y, y + 4) - top};
  if (scroll < 0) return PEACH_OK;
  const auto* viewport = core->table->doubles(scroll);
  out->threshold = {viewport[kScrollX], viewport[kScrollY], viewport[peach_scene::kWidth], viewport[peach_scene::kHeight]};
  const auto overlaps = [&](const peach_rect& rect) {
    return out->target.x < rect.x + rect.width && rect.x < out->target.x + out->target.width &&
      out->target.y < rect.y + rect.height && rect.y < out->target.y + out->target.height;
  };
  if ((core->active->layerStream && !core->active->layerStream->culls()) || overlaps(out->threshold)) return PEACH_OK;
  out->threshold.x -= viewport[peach_scene::kWidth] * 5;
  out->threshold.y -= viewport[peach_scene::kHeight] * 5;
  out->threshold.width *= 11;
  out->threshold.height *= 11;
  out->mode = overlaps(out->threshold) ? 1 : 2;
  if (out->mode == 2) out->threshold = {};
  return PEACH_OK;
}
void peach_core_impl::layersSetPlatformFact(peach_core* core, peach_node node,
    LayerPlatformFact fact, bool present) {
  const SurfaceScope scope(core, node);
  if (!scope) return;
  const int slot = surfaceSlot(core, node);
  if (slot < 0) return;
  if (!present && !core->active->layerStream) return;
  auto& stream = openLayerStream(core);
  const uint8_t mask = uint8_t(fact);
  const uint8_t previous = stream.facts(node);
  const uint8_t next = present ? previous | mask : previous & ~mask;
  if (previous == next) return;
  stream.setFactBits(node, previous, next);
  if (!live(core, slot)) return;
  if (fact == LayerPlatformFact::capture) {
    core->active->cssPositionProjectionDirty = true;
    if (present) refreshCssPositionProjection(core, false);
  }
  layersChanged(core, slot);
  if (stream.projectPeers && bool(previous) != bool(next)) stream.markPeerSubtree(core, slot);
}

void peach_core_impl::layersSetPlatformAttachments(peach_core* core, std::span<const peach_node> nodes) {
  auto& stream = openLayerStream(core);
  auto& previous = stream.platformAttachmentSnapshot;
  // the Android platform registry publishes its keys in increasing order.
  for (peach_node node : previous)
    if (!std::ranges::binary_search(nodes, node))
      layersSetPlatformFact(core, node, LayerPlatformFact::attachment, false);
  for (peach_node node : nodes)
    if (!std::ranges::binary_search(previous, node))
      layersSetPlatformFact(core, node, LayerPlatformFact::attachment, true);
  previous.assign(nodes.begin(), nodes.end());
}

bool peach_core_impl::layersWatchTabStops(peach_core* core) {
  const auto* stream = core->active->layerStream;
  return stream && core->active->focus.handle && stream->holdsTabStops();
}
void peach_core_impl::layersFocusMoved(peach_core* core) {
  auto* stream = core->active->layerStream;
  if (!stream || stream->focused == core->active->focus.handle || !stream->holdsTabStops()) return;
  ++stream->tabStopRevision;
  if (core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
}
void peach_core_impl::layersTabStopsChanged(peach_core* core) {
  if (auto* stream = core->active->layerStream) ++stream->tabStopRevision;
}

bool peach_core_impl::layersHavePlatformAttachments(peach_core* core) {
  const auto* stream = core->active->layerStream;
  return stream && !stream->platformFacts.empty();
}

bool peach_core_impl::layersHasPlatformFact(peach_core* core, peach_node node, LayerPlatformFact fact) {
  const auto* stream = core->active->layerStream;
  return stream && stream->hasFact(node, fact);
}

void peach_core_impl::layersSetAccessibilityClient(peach_core* core, peach_surface surface, bool attached) {
  const SurfaceScope scope(core, surface);
  if (!scope || (!attached && !core->active->layerStream)) return;
  auto& stream = openLayerStream(core);
  if (std::exchange(stream.accessibilityClientAttached, attached) == attached) return;
  stream.visibilityReset = true;
  const int root = surfaceSlot(core, core->active->root);
  if (root >= 0) stream.seed(core, root);
}

void peach_core_impl::layersSetDrawn(peach_core* core, bool drawn) {
  auto& stream = openLayerStream(core);
  if (std::exchange(stream.hostDraws, drawn) == drawn) return;
  for (size_t slot = 0; slot < stream.peerStates.size(); ++slot)
    if (stream.peerStates[slot].needsDrawing()) stream.markPeerSubtree(core, int(slot));
}

extern "C" peach_status peach_layers_read(peach_core* core, peach_surface surface,
                                          peach_layers_visit visit, void* user,
                                          peach_layers_peer_visit peers) {
  const SurfaceScope scope(core, surface);
  if (!scope || (!visit && !peers)) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  auto& stream = openLayerStream(core);
  if (stream.initialized && stream.projectPeersOnly != !visit) return PEACH_E_STATE;
  stream.projectPeersOnly = !visit;
  settleLayout(core);
  if (core->active->cssPositionProjectionDirty) refreshCssPositionProjection(core);
  const auto remount = [&](peach_node node) {
    const int slot = surfaceSlot(core, node);
    if (slot < 0) return;
    if (stream.projectPeers) stream.markPeerSubtree(core, slot);
    else stream.mark(slot);
  };
  const auto focused = core->active->focus.handle;
  if (const auto previous = std::exchange(stream.focused, focused); previous != focused) {
    remount(previous);
    remount(focused);
  }
  if (stream.holdsTabStops()) {
    const LayerStream::TabOrder order{core->topologyRevision,
#ifndef PEACH_NO_CSS_CASCADE
        cssStyleDisabledRevision(core),
#else
        0,
#endif
        stream.tabStopRevision};
    if (std::exchange(stream.tabOrder, order) != order) {
      const auto nextToFocus = layersTabNeighbors(core);
      if (const auto previous = std::exchange(stream.nextToFocus, nextToFocus); previous != nextToFocus) {
        std::ranges::for_each(previous, remount);
        std::ranges::for_each(nextToFocus, remount);
      }
    }
  }
  auto& ops = stream.operations;
  const int container = slotOf(core, core->active->container);
  const bool beginPeers = peers && !std::exchange(stream.projectPeers, true);
  if (beginPeers) stream.peerStates.resize(stream.entries.size());
  if (!stream.initialized || stream.scale != core->active->device.scale || beginPeers) {
    stream.initialized = true;
    stream.scale = core->active->device.scale;
    if (container >= 0) stream.seed(core, container);
  }
  const double width = std::ceil(core->active->device.width * stream.scale);
  const double height = std::ceil(core->active->device.height * stream.scale);
  if (width != stream.width || height != stream.height) {
    stream.width = width; stream.height = height;
    if (visit) ops.insert(ops.end(), {kOpSurface, width, height, 1});
  }
  if (!stream.pending.empty()) {
    ++stream.read;
    bool geometryChanged = stream.visibilityReset ||
        stream.visibilityDark != core->active->device.dark;
    for (size_t at = 0; at < stream.pending.size(); ++at) {
      const int slot = stream.pending[at];
      const uint8_t change = stream.entries[slot].change;
      if ((change & ~kChangePaintOnly) != 0 ||
          size_t(slot) >= stream.visibilityStates.size() ||
          (!stream.entries[slot].emitted && !stream.isCulled(slot))) {
        geometryChanged = true;
      }
      if (!live(core, slot) || !(change & kChangeFull)) continue;
      stream.order(core, slot);
      const int parent = layerParent(core, slot);
      if (parent >= 0) stream.order(core, parent);
      stream.syncHoisted(core, slot);
    }
    const int root = slotOf(core, core->active->root);
    stream.paintRoot = root;
    const bool culls = stream.culls() && (stream.projectPeers || mountsCssScrolls(*core->active)
        ? layersScroll(core) : !core->active->nativeScrollNodes.empty());
    if (root >= 0 && (culls || stream.hasCullState)) {
      if (culls) {
        auto& nextContacts = stream.nextContactSlots;
        auto& contacts = stream.contactSlots;
        core->active->input->retained_slots(nextContacts);
        const bool contactsChanged = contacts != nextContacts;
        if (geometryChanged || contactsChanged || culls != stream.hasCullState) {
          stream.quietReads = stream.pending.size() <= kFewChanges && !contactsChanged ? stream.quietReads + 1 : 0;
          // the walk below marks more slots, so what the read began with is asked first
          bool movesAlone = stream.quietReads > 1 && stream.hasCullState && !stream.visibilityReset &&
              stream.pending.size() * kHoistedShare <= stream.hoistedSlots.size();
          stream.movedSlots.clear();
          for (size_t at = 0; movesAlone && at < stream.pending.size(); ++at) {
            const uint8_t change = stream.entries[stream.pending[at]].change & ~kChangePaintOnly;
            if (change == kChangeTransform) stream.movedSlots.push_back(stream.pending[at]);
            else if (change) movesAlone = false;
          }
          stream.origins.resize(capacity(core));
          const bool changedDark = std::exchange(stream.visibilityDark, core->active->device.dark) != core->active->device.dark;
          const bool reset = std::exchange(stream.visibilityReset, false);
          if (reset) ++stream.unclippedPass;
          stream.reuseVisibility = !changedDark && !reset;
          if (!reset) {
            const auto revisit = [&](int slot) {
              for (int current = slot; current >= 0 && size_t(current) < stream.visibilityStates.size();
                   current = stream.visibilityStates[current].parent) {
                auto& state = stream.visibilityStates[current];
                state.unclippedPass = 0;
                if (std::exchange(state.dirtyRead, stream.read) == stream.read) break;
              }
            };
            for (int slot : stream.pending) {
              if ((stream.entries[slot].change & ~kChangePaintOnly) != 0 ||
                  (!stream.entries[slot].emitted && !stream.isCulled(slot)))
                revisit(slot);
            }
            if (contactsChanged) {
              for (int slot : contacts)
                if (!std::binary_search(nextContacts.begin(), nextContacts.end(), slot)) revisit(slot);
              for (int slot : nextContacts)
                if (!std::binary_search(contacts.begin(), contacts.end(), slot)) revisit(slot);
            }
          }
          contacts.swap(nextContacts);
          for (int child : stream.entries[container].children)
            stream.visibility(core, child, peach_damage::kFullDamage, peach_damage::kFullDamage);
          stream.hasCullState = true;
          stream.refreshNearHoisted(core, movesAlone
              ? std::optional(std::span<const int>(stream.movedSlots)) : std::nullopt);
        }
      } else {
        // detached slots are no longer visited when the last native scroller goes away.
        for (size_t slot = 0; slot < stream.visibilityStates.size(); ++slot) {
          stream.setFar(core, int(slot), stream.visibilityStates[slot].far, false);
          stream.setFar(core, int(slot), stream.visibilityStates[slot].outsideScroller, false);
          stream.visibilityStates[slot].nearHoisted = false;
          stream.visibilityStates[slot].nearHoistedPass = 0;
          const bool wasCulled = std::exchange(stream.visibilityStates[slot].culled, false);
          const bool hadSkipped = std::exchange(stream.visibilityStates[slot].skippedChildren, false);
          if (wasCulled || hadSkipped) {
            stream.mark(int(slot));
            if (hadSkipped) {
              std::vector<int> stack(stream.entries[slot].children.begin(), stream.entries[slot].children.end());
              while (!stack.empty()) {
                const int desc = stack.back();
                stack.pop_back();
                if (size_t(desc) >= stream.visibilityStates.size()) continue;
                stream.visibilityStates[desc].culled = false;
                stream.visibilityStates[desc].skippedChildren = false;
                stream.mark(desc);
                for (int c : stream.entries[desc].children) stack.push_back(c);
              }
            }
          }
        }
        stream.prevNearHoisted.clear();
        stream.visibilityReset = true;
      }
      stream.hasCullState = culls;
    } else {
      // nothing revisited these nodes, so the next culled read starts over
      stream.visibilityReset = true;
    }
  }
  if (stream.projectPeers) {
    for (int slot : stream.pending) stream.syncPeerReasons(core, slot);
    for (int slot : stream.dirtyPeerCounts) stream.peerCount(slot);
    stream.dirtyPeerCounts.clear();
    for (int slot : stream.changedScopes) stream.markPeerSubtree(core, slot);
    stream.changedScopes.clear();
  }
  stream.captured.swap(stream.pending);
  for (int slot : stream.captured) {
    const uint8_t change = std::exchange(stream.entries[slot].change, kChangeClean) & ~kChangeCullWindow;
    if (change) stream.capture(core, slot, ops, false, change);
  }
  stream.captured.clear();
  if (visit) {
    stream.placeChildren(core, container, ops);
    if (!ops.empty()) visit(user, ops.data(), ops.size());
  } else stream.placements.clear();
  ops.clear();
  if (peers && !stream.peerChanges.empty()) {
    peers(user, stream.peerChanges.data(), stream.peerChanges.size());
    stream.peerChanges.clear();
  }
  return PEACH_OK;
}

// bounds within scope's visible box, as the host view that draws scope sits there
static peach_damage::Damage androidAccessibilityBounds(peach_core* core, int slot, int scope, int container, double pixelScale) {
  const auto pixel = [pixelScale](double value) {
    return static_cast<float>(std::floor(value * pixelScale + 0.5));
  };
  float left = 0, top = 0, right = 0, bottom = 0;
  for (int current = slot; current >= 0 && current != container;
       current = core->table->integers(current)[kParent]) {
    const auto* i = core->table->integers(current);
    if (i[kFlags] & kDisplayContents) continue;
    const auto* d = core->table->doubles(current);
    const bool presented = i[kFlags] & kPresentedBox;
    const double x = d[presented ? kPresentedX : kX];
    const double y = d[presented ? kPresentedY : kY];
    const float px = pixel(x), py = pixel(y);
    const float width = pixel(x + d[peach_scene::kWidth]) - px;
    const float height = pixel(y + d[peach_scene::kHeight]) - py;
    if (current == slot) {
      right = width;
      bottom = height;
    } else {
      const float sx = pixel(d[kScrollX]), sy = pixel(d[kScrollY]);
      left -= sx; right -= sx;
      top -= sy; bottom -= sy;
      if (i[kFlags] & kOverflowClip) {
        if (i[kOverflowClipAxis] != ClipY) {
          left = std::clamp(left, 0.f, width);
          right = std::clamp(right, left, width);
        }
        if (i[kOverflowClipAxis] != ClipX) {
          top = std::clamp(top, 0.f, height);
          bottom = std::clamp(bottom, top, height);
        }
      }
    }
    if (current == scope) break;
    if (i[kFlags] & kTransform) {
      const auto* m = d + peach_scene::kMatrix;
      // Android uses setAnimationMatrix for other transforms, which View.getMatrix excludes.
      if (float(m[0]) == 1 && float(m[4]) == 1 && float(m[8]) == 1 &&
          float(m[1]) == 0 && float(m[3]) == 0 && float(m[6]) == 0 && float(m[7]) == 0) {
        const float tx = float(m[2]) * float(pixelScale), ty = float(m[5]) * float(pixelScale);
        left += tx; right += tx;
        top += ty; bottom += ty;
      }
    }
    left += px; right += px;
    top += py; bottom += py;
    if (i[kFlags] & kPortalView) break;
  }
  return {left / pixelScale, top / pixelScale, right / pixelScale, bottom / pixelScale, false, false};
}

extern "C" peach_status peach_layers_accessibility(peach_core* core, peach_surface surface,
    peach_node root, peach_layer_accessibility_revision* revision,
    peach_layers_accessibility_visit visit, void* user) {
  const SurfaceScope scope(core, surface);
  if (!scope || !revision || !visit) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  const auto& stream = openLayerStream(core);
  if (!stream.projectPeers) return PEACH_E_STATE;
  const int first = root ? surfaceSlot(core, root) : slotOf(core, core->active->container);
  if (first < 0 || size_t(first) >= stream.entries.size() || !live(core, first))
    return PEACH_E_STALE_HANDLE;
  const peach_layer_accessibility_revision next{stream.read, core->active->transactionGeneration, core->boundsGen};
  if (revision->projection == next.projection && revision->transaction == next.transaction &&
      revision->bounds == next.bounds) return PEACH_OK;
  *revision = next;
  const int container = slotOf(core, core->active->container);
  const peach_damage::Damage viewport{0, 0, core->active->device.width,
      core->active->device.height, false, false};
  const auto childOf = [&](int slot) { return core->table->integers(slot)[kFirstChild]; };
  const auto nextOf = [&](int slot) { return core->table->integers(slot)[kNextSibling]; };
  // the tree follows the document, not what was painted: a clipped, culled or see-through
  // element keeps its node, as it does in a browser's tree. a test id gives any box one, as it
  // names the box's view in a scroller made of views
  const auto walk = [&](auto&& self, int slot, peach_node parent) -> void {
    if (size_t(slot) >= stream.peerStates.size() || !live(core, slot)) return;
    const auto handle = core->table->handle(slot);
    const bool nativePeer = stream.peerStates[slot].mounted.reasons != 0;
    const bool scopeRoot = slot == first && (!root || nativePeer || stream.peerStates[slot].mounted.draws_content);
    if (!scopeRoot && nativePeer) return;
    const auto& cold = core->cold[slot];
    constexpr auto display = peach_core_style::k_display;
    if (cold.hiddenByParent ||
        (cold.layout().unit[display] && cold.layout().value[display] == PEACH_ENUM_display_none)) return;
    peach_accessibility_record record{};
    if (peach_accessibility_read(core, handle, &record) != PEACH_OK ||
        (record.flags & PEACH_ACCESSIBILITY_HIDDEN)) return;
    const auto own = core->table->slot(slot).kind;
    const bool runs = accessibilityTextRuns(core, slot);
    const auto kind = runs ? PEACH_NODE_TEXT : own;
    const bool element = !(record.flags & PEACH_ACCESSIBILITY_EXCLUDED) &&
        (kind == PEACH_NODE_TEXT || record.container || record.role || record.label.len ||
         record.action_count || record.semantic_role.len ||
         (record.flags & (PEACH_ACCESSIBILITY_ELEMENT | PEACH_ACCESSIBILITY_GROUP)));
    if (!scopeRoot && (element || record.identifier.len)) {
      const auto* geometry = core->table->doubles(slot);
      const auto* fields = core->table->integers(slot);
      const bool presented = fields[kFlags] & kPresentedBox;
      const auto& device = core->active->device;
      const auto bounds = device.personality == PEACH_PERSONALITY_ANDROID
          ? androidAccessibilityBounds(core, slot, first, container, device.scale)
          : LayerStream::intersect(viewport, peach_scene::visualDamage(slot, 0, 0,
              geometry[presented ? kPresentedWidth : peach_scene::kWidth],
              geometry[presented ? kPresentedHeight : peach_scene::kHeight]));
      if (!bounds.none) {
        const peach_layer_accessibility_node node{handle, parent,
            {bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top}, kind, !element};
        visit(user, &node);
        parent = handle;
      }
    }
    // a text node's children are its spans, read with its text; only the inline views it places stand apart
    if (own == PEACH_NODE_TEXT)
      for (int child : stream.entries[slot].children) self(self, child, parent);
    else if (!runs)
      for (int child = childOf(slot); child >= 0; child = nextOf(child)) self(self, child, parent);
  };
  walk(walk, first, PEACH_NODE_NONE);
  return PEACH_OK;
}
