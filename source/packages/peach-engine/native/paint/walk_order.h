#ifndef PEACH_PAINT_WALK_ORDER_H_
#define PEACH_PAINT_WALK_ORDER_H_

#include <stdint.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>
#include "include/core/SkColor.h"
#include "../layout/layout.h"
#include "../scene_table.h"
#include "paint_facts.h"

// the paint walk's order and placement, which hit testing reads so a touch
// lands on what draws on top
namespace peach_paint {

// the one solid color behind everything a node shows, or none when anything else could paint there
std::optional<SkColor4f> solidColorBehind(int slot);

#if defined(PEACH_CORE_GPU)
struct ScrollForeground {
    int slot;
    int x, y, width, height;
    double parentX, parentY;
};
struct ScrollViewport {
    double x, y, width, height;
    double contentX, contentY;
    std::array<float, 4> clear;
    std::optional<ScrollForeground> foreground;
};
bool retainedScrollViewport(int root, int slot, int width, int height, double scale, bool paintRoot,
                            bool allowForeground, bool compositedScroll, std::span<const int32_t> excluded,
                            ScrollViewport& viewport);
// what a kept backing last painted of a box and of the boxes in it, in the backing's own points
struct PaintedBox {
    int slot = -1, tag = 0;
    // it draws and clips nothing, so its own size and place show only through its children
    bool plain = false;
    double self = 0, sub = 0, bounds = 0;
    std::array<double, 4> frame{};
    std::array<double, 4> ink{};
    std::vector<PaintedBox> children;
};
// brings `last` up to the children of `root` and appends the areas that no longer match it;
// false when some change has no known area, which leaves the whole backing to repaint
bool paintedChanges(int root, PaintedBox& last, std::vector<std::array<double, 4>>& areas);
#endif

extern std::vector<uint8_t> zeroStackingItems;
enum class ZeroStacking : uint8_t { Explicit = 1, AnimatedOpacity = 2, ViewTransition = 4, WillChangeOpacity = 8 };
struct CssPaintParent {
    int32_t host = -1;
    int32_t containing = -1;
};
extern std::vector<CssPaintParent> cssPaintParents;
// by stacking host, the css boxes projected to paint in it
extern std::vector<std::vector<int32_t>> cssStackingMembers;

inline CssPaintParent cssPaintProjection(int32_t slot) {
    return static_cast<std::size_t>(slot) < cssPaintParents.size() ?
        cssPaintParents[slot] : CssPaintParent{};
}

inline int32_t cssPaintParent(int32_t slot) {
    return cssPaintProjection(slot).host;
}

inline int32_t nativePlacementParent(int32_t slot) {
    const auto projection = cssPaintProjection(slot);
    return projection.containing == slot ? projection.host : -1;
}

inline int32_t nativeInputParent(int32_t slot) {
    const int32_t placed = nativePlacementParent(slot);
    return placed >= 0 ? placed :
        peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kParent];
}

// the realm that lays out a css box projects it and the realm that imports its
// scene receives that projection; both keep the host's member list and flags here
bool setCssPaintParent(int32_t slot, CssPaintParent next);
// a retiring slot leaves its host, and its members paint under their own parents
void retireCssPaintParent(int32_t slot);

struct ProjectedPlacement {
    double x = 0, y = 0;
    double left = -INFINITY, top = -INFINITY, right = INFINITY, bottom = INFINITY;
    bool clips = false;
};

using ProjectedClip = void (*)(void*, int32_t, double, double);

[[gnu::noinline]] inline ProjectedPlacement projectedPlacement(
    int32_t slot, CssPaintParent projection, ProjectedClip clip = nullptr, void* context = nullptr) {
    using namespace peach_scene;
    ProjectedPlacement result;
    // a mounted uikit view supplies the origin of its authored fabric child.
    if (projection.containing == slot) {
        const auto* d = scene_doubles + slot * kF64Stride;
        const bool shown = scene_integers[slot * kI32Stride + kFlags] & kPresentedBox;
        result.x = -d[shown ? kPresentedX : kX];
        result.y = -d[shown ? kPresentedY : kY];
        return result;
    }
    bool withinContaining = projection.containing < 0;
    for (int at = scene_integers[slot * kI32Stride + kParent]; at >= 0 && at != projection.host;
         at = scene_integers[at * kI32Stride + kParent]) {
        const auto* i = scene_integers + at * kI32Stride;
        const auto* d = scene_doubles + at * kF64Stride;
        withinContaining |= at == projection.containing;
        const double scrollX = withinContaining ? d[kScrollX] : 0;
        const double scrollY = withinContaining ? d[kScrollY] : 0;
        const bool shown = withinContaining && (i[kFlags] & kPresentedBox);
        if (withinContaining && (i[kFlags] & kOverflowClip)) {
            if (clip) clip(context, at, scrollX - result.x, scrollY - result.y);
            const auto edges = overflowClipInsets(at, d + kBorderWidths, i[kPaintBits] & kPaintClipBorderBox);
            if (i[kOverflowClipAxis] != ClipY) {
                result.left = std::max(result.left, scrollX + edges[3]);
                result.right = std::min(result.right, scrollX + d[kWidth] - edges[1]);
            }
            if (i[kOverflowClipAxis] != ClipX) {
                result.top = std::max(result.top, scrollY + edges[0]);
                result.bottom = std::min(result.bottom, scrollY + d[kHeight] - edges[2]);
            }
            result.clips = true;
        }
        const double x = d[shown ? kPresentedX : kX] - scrollX;
        const double y = d[shown ? kPresentedY : kY] - scrollY;
        result.x += x;
        result.y += y;
        result.left += x;
        result.right += x;
        result.top += y;
        result.bottom += y;
    }
    return result;
}

inline ProjectedPlacement projectedPlacement(int32_t slot) {
    const auto projection = cssPaintProjection(slot);
    return projection.host < 0 ? ProjectedPlacement{} : projectedPlacement(slot, projection);
}

inline bool setZeroStackingItem(int32_t slot, bool stacks,
                                ZeroStacking reason = ZeroStacking::Explicit) {
    if (static_cast<std::size_t>(slot) >= zeroStackingItems.size()) {
        if (!stacks) return false;
        zeroStackingItems.resize(slot + 1);
    }
    const auto previous = zeroStackingItems[slot];
    const auto flag = static_cast<uint8_t>(reason);
    const auto next = stacks ? previous | flag : previous & ~flag;
    zeroStackingItems[slot] = next;
    return bool(previous) != bool(next);
}

inline void clearZeroStacking(int32_t slot) {
    if (static_cast<std::size_t>(slot) < zeroStackingItems.size()) zeroStackingItems[slot] = 0;
}

inline bool hasZeroStacking(int32_t slot) {
    return static_cast<std::size_t>(slot) < zeroStackingItems.size() && zeroStackingItems[slot];
}

bool cssPaintEffects(int32_t slot);
bool cssHasForegroundFilter(int32_t slot);
bool cssHasBackdropFilter(int32_t slot);
bool startCssFilterTransition(int32_t slot, bool backdrop, int count);
bool sampleCssFilterTransition(int32_t slot, bool backdrop, double fraction, bool complete);
void appendCssFilterKeyframe(int32_t slot, bool backdrop, int count, bool first, bool last, bool url);
bool sampleCssFilterKeyframes(int32_t slot, bool backdrop, double position, double eased);
// a css filter's operations as the `_filter` entry a compositor in another realm draws from
void appendCssFilterStyle(int32_t slot, std::vector<peach_style_entry>& entries);
bool cssFilterSolidFill(int32_t slot, const float* fill, float* result, double* shadow);
// the standard deviation of a css filter's first blur, 0 without one
double cssFilterBlur(int32_t slot);
// the standard deviation of a css backdrop's widest blur, 0 without one
double cssBackdropBlur(int32_t slot);

inline bool cssPaintsAboveInFlow(int32_t slot, double opacity) {
    if (!peach_layout::hasAnyNode() || !peach_layout::holdsNode(slot))
        return nodeFacts(slot).flags & kNodeCssAboveInFlow;
    return peach_layout::paintsAboveInFlow(slot, opacity) ||
        (peach_layout::usesCssLayout(slot) && cssPaintEffects(slot));
}

inline bool paintsAboveInFlow(int32_t slot, double opacity) {
    return hasZeroStacking(slot) || cssPaintsAboveInFlow(slot, opacity);
}

inline bool childPaintOrderLess(int32_t a, const double* ad, int32_t b, const double* bd, bool flex) {
    using namespace peach_scene;
    const double az = ad[kZIndex], bz = bd[kZIndex];
    if (az != bz) return az < bz;
    if (az == 0) {
        const bool above = paintsAboveInFlow(a, ad[kOpacity]);
        if (above != paintsAboveInFlow(b, bd[kOpacity])) return !above;
    }
    return flex && peach_layout::flexItemOrder(a) < peach_layout::flexItemOrder(b);
}

// a parent's children back to front: a stacking host's children and hoisted
// members, then zIndex, css positioning and order, then tree order
const std::vector<int32_t>& paintOrder(int parent);
void appendHoistedMembers(int host, std::vector<int32_t>& children);
bool hasFabricHoistMembers(int slot);
// kHoisted and kHoistHost from both owners, the css projection and fabric
// stacking, so neither clears a bit the other still holds. true when one changed
bool syncHoistFlags(int slot);
// a portal host's hosted portal views in getPortalPlan's order, or null
const std::vector<int32_t>* hostedPortalViews(int host);
// a root's app portal views in paint order, as slot, tag and level rows, or null
const std::vector<int32_t>* appPortalRows(int root);
struct AppPortalOrder {
    uint64_t revision = 0;
    const std::unordered_map<int, int>* slotToRow = nullptr;
};
AppPortalOrder appPortalOrder(int root);
// a hoisted member's parent origin below its stacking host's child origin
void hoistedEntryOrigin(int host, int child, double& x, double& y);
double stickyHeaderTranslateY(int slot);

}  // namespace peach_paint

#endif  // PEACH_PAINT_WALK_ORDER_H_
