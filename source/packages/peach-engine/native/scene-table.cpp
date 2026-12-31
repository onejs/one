#include "paint/replay_observation.h"
#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

#include "core/control_placement.h"
#include "core/node_record.h"
#include "core/scene_slots.h"
#include "core/style/visual_style.h"
#include "layout/layout.h"
#include "scene_bounds.h"
#include "scene_table.h"
#include "scene_transform.h"
#include "scene_probes.h"
#include "shared_transitions.h"
#include "paint/box_geometry.h"
#include "paint/classify_policy.h"
#include "paint/paint_facts.h"
#include "paint/retained_state.h"
#include "paint/walk_order.h"

namespace peach_paint {
std::vector<uint8_t> zeroStackingItems;
std::vector<CssPaintParent> cssPaintParents;
std::vector<std::vector<int32_t>> cssStackingMembers;
}

extern "C" void peach_scene_child_order_changed(int parent);
extern "C" int peach_scene_dirty(int slot, int kind, int geometry);
extern "C" int peach_scene_flags_write(int slot, int kind, int value, int on);

namespace peach_paint {
namespace {
std::vector<uint32_t> cssStackingMemberPos;

void leaveCssHost(int32_t slot, int32_t host) {
    if (static_cast<size_t>(slot) < cssStackingMemberPos.size()) {
        if (const uint32_t entry = cssStackingMemberPos[slot]; entry != 0) {
            auto& list = cssStackingMembers[host];
            const size_t idx = entry - 1;
            const int32_t last = list.back();
            list[idx] = last;
            cssStackingMemberPos[last] = entry;
            list.pop_back();
            cssStackingMemberPos[slot] = 0;
        }
    }
    syncHoistFlags(host);
    peach_scene_child_order_changed(host);
}
}  // namespace

bool setCssPaintParent(int32_t slot, CssPaintParent next) {
    const auto before = cssPaintProjection(slot);
    if (before.host == next.host && before.containing == next.containing) return false;
    if (static_cast<size_t>(slot) >= cssPaintParents.size()) cssPaintParents.resize(slot + 1);
    cssPaintParents[slot] = next;
    peach_scene_child_order_changed(peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kParent]);
    peach_scene_dirty(slot, 0, 1);
    if (before.host == next.host) return true;
    syncHoistFlags(slot);
    if (before.host >= 0) leaveCssHost(slot, before.host);
    if (next.host >= 0) {
        const auto size = static_cast<size_t>(next.host) + 1;
        if (cssStackingMembers.size() < size) cssStackingMembers.resize(size);
        if (cssStackingMemberPos.size() <= static_cast<size_t>(slot)) cssStackingMemberPos.resize(static_cast<size_t>(slot) + 1);
        cssStackingMemberPos[slot] = static_cast<uint32_t>(cssStackingMembers[next.host].size() + 1);
        cssStackingMembers[next.host].push_back(slot);
        syncHoistFlags(next.host);
        peach_scene_child_order_changed(next.host);
    }
    return true;
}

void retireCssPaintParent(int32_t slot) {
    if (const int32_t host = cssPaintParent(slot); host >= 0) {
        cssPaintParents[slot] = {};
        leaveCssHost(slot, host);
    }
    if (static_cast<size_t>(slot) >= cssStackingMembers.size() || cssStackingMembers[slot].empty()) return;
    const auto members = std::move(cssStackingMembers[slot]);
    cssStackingMembers[slot].clear();
    for (const int32_t member : members) {
        if (static_cast<size_t>(member) < cssStackingMemberPos.size()) cssStackingMemberPos[member] = 0;
        cssPaintParents[member] = {};
        syncHoistFlags(member);
        peach_scene_child_order_changed(peach_scene::scene_integers[member * peach_scene::kI32Stride + peach_scene::kParent]);
    }
    syncHoistFlags(slot);
}
}  // namespace peach_paint

using peach_damage::Damage;
using peach_damage::kFullDamage;
using peach_damage::kNoDamage;

namespace peach_scene {
uint64_t parentWriteRevision = 0;
}

namespace peach_paint {
std::vector<std::string> paintStrings{std::string()};
std::unordered_map<std::string, uint32_t> paintNames;
std::vector<std::shared_ptr<PaintValue>> paintProps;
std::unordered_map<uint64_t, PaintValue> pendingNodePaint;
std::vector<int> glassCoverSlots;
std::vector<uint8_t> glassCoverPresent;
uint64_t glassCoverGeneration = 1;
std::unordered_map<int, RootGlassCoverCache> rootGlassCovers;
std::unordered_map<int, PaintRootFacts> paintRootFacts;
std::unordered_map<int, GlassContainerFacts> glassContainerFacts;
std::vector<std::shared_ptr<PaintStyleFacts>> paintStyleFacts;
std::vector<PaintNodeFacts> paintNodeFacts;
uint32_t livePortalSlotCount = 0;
uint32_t liveGlassStyleCount = 0;
uint32_t liveMirrorStyleCount = 0;
std::vector<CanvasNodeProps> canvasNodeProps;
std::map<PaintNodeOwner, int> paintNodeSlots;
std::unordered_map<int, ExternalPaint> externalPaintSubtrees;
std::unordered_map<int, SvgPathExtent> svgPathExtents;
std::unordered_map<int, MirrorSource> paintMirrorSources;
}

namespace peach_replay {
std::vector<Row> rows;
std::unordered_map<uint32_t, sk_sp<SkPicture>> pictures;
std::unordered_map<uint32_t, sk_sp<SkImage>> images;
}

namespace {
peach_shared::Transitions sharedTransitions;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_shared_set(int slot, int boundary, int shared, int exiting) {
  sharedTransitions.set(slot, boundary, shared, exiting != 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_shared_reset() { sharedTransitions.reset(); }

extern "C" EMSCRIPTEN_KEEPALIVE int peach_shared_collect(int root, int guess) {
  return sharedTransitions.collect(root, guess != 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_shared_result() {
  return reinterpret_cast<uintptr_t>(sharedTransitions.result());
}

namespace peach_scene {
namespace {
struct OverflowClipRecord {
  OverflowClipStyle style;
  std::optional<std::array<double, 4>> importedInsets;
};
std::unordered_map<int, OverflowClipRecord> overflowClipStyles;
std::vector<uint8_t> overflowClipPresent;

inline bool hasOverflowClipStyle(int slot) {
  return slot >= 0 && static_cast<size_t>(slot) < overflowClipPresent.size() &&
         overflowClipPresent[slot] != 0;
}
inline void markOverflowClipStyle(int slot, bool on) {
  if (slot < 0) return;
  if (on && static_cast<size_t>(slot) >= overflowClipPresent.size())
    overflowClipPresent.resize(static_cast<size_t>(slot) + 1, 0);
  if (static_cast<size_t>(slot) < overflowClipPresent.size()) overflowClipPresent[slot] = on ? 1 : 0;
}

std::array<double, 4> resolveOverflowClipInsets(int slot, const double* border,
                                                const OverflowClipRecord& clip) {
  if (clip.importedInsets) return *clip.importedInsets;
  const auto& style = clip.style;
  std::array<double, 4> edges{};
  if (style.box == OverflowClipBox::Content) peach_layout::contentInsets(slot, edges.data(), nullptr);
  for (int side = 0; side < 4; ++side) {
    if (style.box == OverflowClipBox::Padding) edges[side] = border[side];
    edges[side] -= style.margin;
  }
  return edges;
}
}

OverflowClipStyle overflowClipStyle(int slot) {
  if (!hasOverflowClipStyle(slot)) return OverflowClipStyle{};
  const auto found = overflowClipStyles.find(slot);
  return found == overflowClipStyles.end() ? OverflowClipStyle{} : found->second.style;
}

bool hasAnyOverflowClipStyle() { return !overflowClipStyles.empty(); }

void setOverflowClipStyle(int slot, OverflowClipStyle style) {
  if (style == OverflowClipStyle{}) {
    if (hasOverflowClipStyle(slot)) {
      overflowClipPresent[slot] = 0;
      overflowClipStyles.erase(slot);
    }
  } else {
    markOverflowClipStyle(slot, true);
    overflowClipStyles.insert_or_assign(slot, OverflowClipRecord{style, {}});
  }
}

void clearOverflowClipStyles() {
  overflowClipStyles.clear();
  overflowClipPresent.clear();
}

std::array<double, 4> overflowClipInsets(int slot, const double* border, bool borderBox) {
  if (borderBox) return {};
  if (!hasOverflowClipStyle(slot)) return {border[0], border[1], border[2], border[3]};
  const auto found = overflowClipStyles.find(slot);
  if (found == overflowClipStyles.end()) return {border[0], border[1], border[2], border[3]};
  return resolveOverflowClipInsets(slot, border, found->second);
}

std::optional<std::array<double, 4>> customOverflowClipInsets(int slot, const double* border) {
  if (!hasOverflowClipStyle(slot)) return std::nullopt;
  const auto found = overflowClipStyles.find(slot);
  if (found == overflowClipStyles.end()) return std::nullopt;
  const auto& clip = found->second;
  if (!clip.importedInsets && clip.style.box == OverflowClipBox::Padding && !clip.style.margin)
    return std::nullopt;
  return resolveOverflowClipInsets(slot, border, clip);
}

bool adoptOverflowClipInsets(int slot, std::optional<std::array<double, 4>> insets) {
  if (!insets) {
    if (!hasOverflowClipStyle(slot)) return false;
    overflowClipPresent[slot] = 0;
    return overflowClipStyles.erase(slot) != 0;
  }
  const auto found = hasOverflowClipStyle(slot) ? overflowClipStyles.find(slot) : overflowClipStyles.end();
  if (found != overflowClipStyles.end() && found->second.importedInsets == insets) return false;
  markOverflowClipStyle(slot, true);
  overflowClipStyles.insert_or_assign(slot, OverflowClipRecord{{}, insets});
  return true;
}

const int32_t* scene_integers = nullptr;
const double* scene_doubles = nullptr;
const float* scene_floats = nullptr;

bool resizeKeepsClassification(int slot, double fromWidth, double fromHeight, double toWidth,
                               double toHeight) {
  const int32_t* i = scene_integers + slot * kI32Stride;
  if (!(i[kPaintBits] & kPaintSizeFree)) return false;
  const int kind = i[kPaintKind];
  if (kind != kKindBox && kind != kKindHost && kind != kKindMaskedView) return true;
  const double* radii = scene_doubles + slot * kF64Stride + kRadii;
  return peach_box::radiiCircular(radii, fromWidth, fromHeight) ==
         peach_box::radiiCircular(radii, toWidth, toHeight);
}

void commitLayout(int slot, const double* frame, double retainedArea, double& paintGen,
                  double& boundsGen) {
  double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
  int32_t* i = const_cast<int32_t*>(scene_integers);
  const bool sized = d[kWidth] != frame[2] || d[kHeight] != frame[3];
  const bool keeps =
      sized && resizeKeepsClassification(slot, d[kWidth], d[kHeight], frame[2], frame[3]);
  // paint-boundary.ts withinAutoRetainedArea, which an unlaid box passes
  const auto withinRetainedArea = [retainedArea](double width, double height) {
    return !width || !height || width * height <= retainedArea;
  };
  const bool retainedGate =
      withinRetainedArea(d[kWidth], d[kHeight]) != withinRetainedArea(frame[2], frame[3]);
  peach_paint::retainedGeometryChanged(slot);
  const double bounds = ++boundsGen;
  for (int current = slot; current >= 0; current = i[current * kI32Stride + kParent]) {
    double* ancestor = const_cast<double*>(scene_doubles) + current * kF64Stride;
    ancestor[kBoundsGen] = bounds;
    ancestor[kBoundedVersion] = -1;
  }
  int32_t& flags = i[slot * kI32Stride + kFlags];
  flags = (flags & ~kLayoutTransform) | (flags & kExtentTransform ? kLiveExtentStyle : 0);
  for (int lane = 0; lane < 4; ++lane) d[lane] = frame[lane];
  // a bounded transform resolves its origin and percent translates against
  // the size, as the javascript layout setter's writeTransform does. its
  // layout matrix also reads the position, so a move resolves that one again
  if ((flags & kTransformStyle) && !(flags & kTransformUnbounded)) {
    if (sized)
      resolveSlotMatrices(slot);
    else
      refreshLayoutMatrix(slot);
  }
  // as the javascript layout setter: a size reclassifies the node itself, and
  // its subtree only when the auto-retained area gate its children read flips.
  // a size-free classification survives a size that keeps its corners'
  // circularity; bounds carry the geometry.
  if (sized && (retainedGate || !keeps)) {
    const double paint = ++paintGen;
    if (retainedGate) {
      d[kSelfGen] = paint;
    } else {
      d[kKindStamp] = -1;
      d[kPaintInputStamp] = -1;
    }
    for (int current = slot; current >= 0; current = i[current * kI32Stride + kParent])
      const_cast<double*>(scene_doubles)[current * kF64Stride + kSubGen] = paint;
  }
}

namespace {

constexpr int kOriginAbsolute = 1;
constexpr int kOriginPercent = 2;
constexpr int kOriginEnd = 3;

// the last query's result for javascript: state (0 none, 1 rect, 2 full),
// left, top, right and bottom
double boundsOut[5];

void publish(const Damage& damage) {
  boundsOut[0] = damage.none ? 0 : damage.full ? 2 : 1;
  boundsOut[1] = damage.left;
  boundsOut[2] = damage.top;
  boundsOut[3] = damage.right;
  boundsOut[4] = damage.bottom;
}

}  // namespace

double resolveOrigin(double mode, double value, double offset, double size) {
  switch (static_cast<int>(mode)) {
    case kOriginAbsolute:
      return offset + value;
    case kOriginPercent:
      return offset + (size * value) / 100;
    case kOriginEnd:
      return offset + size;
    default:
      return offset + size / 2;
  }
}

void absolutePosition(int slot, bool self, double& outX, double& outY,
                      bool ignorePresentation, ScreenPoint (*sticky)(int)) {
  double x = 0, y = 0;
  for (int at = slot; at >= 0;) {
    const int32_t* i = scene_integers + at * kI32Stride;
    const double* d = scene_doubles + at * kF64Stride;
    const int flags = i[kFlags];
    const bool presented = !ignorePresentation && (flags & kPresentedBox) != 0;
    const double left = d[presented ? kPresentedX : kX];
    const double top = d[presented ? kPresentedY : kY];
    if (at != slot && (flags & kPortalView)) {
      x += left + d[kTranslateX];
      y += top + d[kTranslateY];
      break;
    }
    x += at == slot ? left : left - d[kScrollX];
    y += at == slot ? top : top - d[kScrollY];
    if ((at != slot || self) && !(ignorePresentation && (flags & kPresentationLayerTransform))) {
      x += d[kTranslateX];
      y += d[kTranslateY];
    }
    if (sticky && (flags & kStickyHeader)) {
      const auto pinned = sticky(at);
      x += pinned.x;
      y += pinned.y;
    }
    if (flags & kPortalView) break;
    at = i[kParent];
  }
  outX = x;
  outY = y;
}

Damage boundsDamage(int slot, double outset) {
  const double* d = scene_doubles + slot * kF64Stride;
  return localDamage(slot, -outset, -outset, d[kWidth] + outset, d[kHeight] + outset);
}

Damage localDamage(int slot, double left, double top, double right, double bottom) {
  const int ib = slot * kI32Stride;
  const int fb = slot * kF64Stride;
  const double width = scene_doubles[fb + kWidth];
  const double height = scene_doubles[fb + kHeight];
  if (!(width > 0) || !(height > 0)) return kNoDamage;
  double x = 0;
  double y = 0;
  absolutePosition(slot, false, x, y);
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) ||
      !std::isfinite(height) || !std::isfinite(left) || !std::isfinite(top) ||
      !std::isfinite(right) || !std::isfinite(bottom))
    return kNoDamage;
  const int flags = scene_integers[ib + kFlags];
  const bool unbounded = (flags & kTransformUnbounded) != 0;
  const bool anchor = peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor;
  if (unbounded && !(flags & kTransform)) return kFullDamage;
  if (!unbounded && !anchor && scene_integers[ib + kOpCount] == 0)
    return Damage{x + left, y + top, x + right, y + bottom, false, false};
  // the ops compose as the walk's matrix does, so an op listed after a rotate
  // or scale moves the box in the node's turned and scaled frame
  double local[9];
  const double* m = local;
  if (unbounded || anchor)
    m = localPaintMatrix(slot, local);
  else
    resolveAuthoredMatrix(slot, 0, 0, width, height, local, true);
  const double px[4] = {left, right, left, right};
  const double py[4] = {top, top, bottom, bottom};
  Damage out{INFINITY, INFINITY, -INFINITY, -INFINITY, false, false};
  for (int p = 0; p < 4; p++) {
    const double z = m[6] * px[p] + m[7] * py[p] + m[8];
    if (!(z > 0) || !std::isfinite(z)) return kFullDamage;
    const double sx = x + (m[0] * px[p] + m[1] * py[p] + m[2]) / z;
    const double sy = y + (m[3] * px[p] + m[4] * py[p] + m[5]) / z;
    if (!std::isfinite(sx) || !std::isfinite(sy)) return kNoDamage;
    out.left = std::fmin(out.left, sx);
    out.top = std::fmin(out.top, sy);
    out.right = std::fmax(out.right, sx);
    out.bottom = std::fmax(out.bottom, sy);
  }
  return out;
}

template <bool projected = false>
static Damage visualBox(int slot, double left, double top, double right, double bottom,
                        int isolatedRoot, bool backing = false,
                        bool skipSelfTransform = false) {
  bool reachedRoot = false;
  bool transformed = false;
  double l = left, t = top, r = right, b = bottom;
  double px[4], py[4];
  for (int current = slot, parent; current >= 0; current = parent) {
    const int* i = scene_integers + current * kI32Stride;
    const double* d = scene_doubles + current * kF64Stride;
    // an unbounded list paints through its resolved matrix like any other, so
    // only one still waiting for that matrix reaches past the box
    if ((i[kFlags] & kTransformUnbounded) && !(i[kFlags] & kTransform)) return kFullDamage;
    const bool presented = (i[kFlags] & kPresentedBox) != 0;
    double x = d[presented ? kPresentedX : kX];
    double y = d[presented ? kPresentedY : kY];
    parent = i[kParent];
    if constexpr (projected) {
      const auto projection = peach_paint::cssPaintProjection(current);
      if (projection.host >= 0) {
        parent = projection.host;
        const auto place = peach_paint::projectedPlacement(current, projection);
        x += place.x;
        y += place.y;
      }
    }
    if (current == isolatedRoot) {
      reachedRoot = true;
      if (backing) x = y = 0;
      else absolutePosition(current, false, x, y);
    }
    const bool hasTransform =
        (i[kFlags] & kTransform) != 0 && !(backing && reachedRoot) &&
        !(skipSelfTransform && current == slot);
    if (!transformed && !hasTransform) {
      if (current != slot) {
        const double zoom = d[kZoomScale];
        if (zoom > 0) {
          l *= zoom; r *= zoom;
          t *= zoom; b *= zoom;
        }
        const double sx = d[kScrollX], sy = d[kScrollY];
        l -= sx; r -= sx;
        t -= sy; b -= sy;
      }
      l += x; r += x;
      t += y; b += y;
    } else {
      if (!transformed) {
        px[0] = l; px[1] = r; px[2] = l; px[3] = r;
        py[0] = t; py[1] = t; py[2] = b; py[3] = b;
        transformed = true;
      }
      double local[9];
      const double* m = hasTransform ? localPaintMatrix(current, local) : nullptr;
      const double zoom = current != slot && d[kZoomScale] > 0 ? d[kZoomScale] : 1;
      const double sx = current != slot ? d[kScrollX] : 0;
      const double sy = current != slot ? d[kScrollY] : 0;
      for (int corner = 0; corner < 4; corner++) {
        if (current != slot) {
          px[corner] = px[corner] * zoom - sx;
          py[corner] = py[corner] * zoom - sy;
        }
        if (hasTransform) {
          const double cx = px[corner], cy = py[corner];
          const double z = m[6] * cx + m[7] * cy + m[8];
          if (!(z > 0) || !std::isfinite(z)) return kFullDamage;
          px[corner] = (m[0] * cx + m[1] * cy + m[2]) / z;
          py[corner] = (m[3] * cx + m[4] * cy + m[5]) / z;
        }
        px[corner] += x; py[corner] += y;
      }
    }
    if (current == isolatedRoot || (i[kFlags] & kPortalView)) break;
  }
  if (backing && !reachedRoot) return kFullDamage;
  Damage out{INFINITY, INFINITY, -INFINITY, -INFINITY, false, false};
  if (!transformed) {
    if (!std::isfinite(l) || !std::isfinite(t) || !std::isfinite(r) || !std::isfinite(b))
      return kFullDamage;
    out.left = std::min(l, r); out.top = std::min(t, b);
    out.right = std::max(l, r); out.bottom = std::max(t, b);
  } else {
    for (int corner = 0; corner < 4; corner++) {
      if (!std::isfinite(px[corner]) || !std::isfinite(py[corner])) return kFullDamage;
      out.left = std::min(out.left, px[corner]); out.top = std::min(out.top, py[corner]);
      out.right = std::max(out.right, px[corner]); out.bottom = std::max(out.bottom, py[corner]);
    }
  }
  return out;
}

enum class ClipUse { Visual, Damage, Control };

static Damage clippedBox(int slot, Damage box, ClipUse use) {
  if (box.none || box.full) return box;
  const auto parent = [use](int at) {
    if (scene_integers[at * kI32Stride + kFlags] & kPortalView) return -1;
    const int ancestor = peach_paint::parentSlot(at);
    return use == ClipUse::Control ? peach_paint::scrollParent(at, ancestor) : ancestor;
  };
  for (int current = parent(slot); current >= 0; current = parent(current)) {
    const auto* i = scene_integers + current * kI32Stride;
    if (!(i[kFlags] & kOverflowClip)) continue;
    const int axis = i[kOverflowClipAxis];
    // damage stays conservative for single-axis clips. a native control must also restrict hits.
    if (axis != ClipBoth && use != ClipUse::Control) continue;
    const auto* d = scene_doubles + current * kF64Stride;
    const bool presented = i[kFlags] & kPresentedBox;
    const auto edges = overflowClipInsets(current, d + kBorderWidths, i[kPaintBits] & kPaintClipBorderBox);
    const double right = d[presented ? kPresentedWidth : kWidth] - edges[1];
    const double bottom = d[presented ? kPresentedHeight : kHeight] - edges[2];
    if ((axis != ClipY && right <= edges[3]) || (axis != ClipX && bottom <= edges[0])) {
      if (use == ClipUse::Damage) continue;
      return kNoDamage;
    }
    const auto bounds = use == ClipUse::Control
        ? visualBox<true>(current, edges[3], edges[0], right, bottom, -1)
        : visualBox(current, edges[3], edges[0], right, bottom, -1);
    if (bounds.none) return kNoDamage;
    if (bounds.full) continue;
    if (axis != ClipY) {
      box.left = std::fmax(box.left, bounds.left);
      box.right = std::fmin(box.right, bounds.right);
    }
    if (axis != ClipX) {
      box.top = std::fmax(box.top, bounds.top);
      box.bottom = std::fmin(box.bottom, bounds.bottom);
    }
    if (box.right <= box.left || box.bottom <= box.top) return kNoDamage;
  }
  return box;
}

Damage backingDamage(int slot, const Damage& box, int root) {
  if (box.full || box.none) return box;
  return visualBox(slot, box.left, box.top, box.right, box.bottom, root, true);
}

Damage visualDamage(int slot, double left, double top, double right, double bottom, bool clip,
                    int isolatedRoot) {
  if (!(right > left && bottom > top)) return kNoDamage;
  const auto box = visualBox(slot, left, top, right, bottom, isolatedRoot);
  return clip ? clippedBox(slot, box, ClipUse::Visual) : box;
}

Damage visualDamageSkipSelf(int slot, double left, double top, double right, double bottom,
                            bool clip) {
  if (!(right > left && bottom > top)) return kNoDamage;
  const auto box = visualBox(slot, left, top, right, bottom, -1, false, true);
  return clip ? clippedBox(slot, box, ClipUse::Visual) : box;
}

static Damage presentedBox(peach_node node, bool empty, bool skipSelfTransform = false) {
  auto& scene = peach_core_scene::sceneSlots();
  const int slot = scene.resolve(node);
  if (slot < 0) return kNoDamage;
  const double* layout = scene.doubles(slot);
  const double width = layout[kWidth], height = layout[kHeight];
  if (!empty && !(width > 0 && height > 0)) return kNoDamage;
  return visualBox(slot, 0, 0, width, height, -1, false, skipSelfTransform);
}

Damage clipToOverflowAncestors(int slot, Damage damage) {
  return clippedBox(slot, damage, ClipUse::Damage);
}

}  // namespace peach_scene

using peach_scene::scene_doubles;
using peach_scene::scene_floats;
using peach_scene::scene_integers;

// the table moves on migration or capacity growth; its owner publishes the
// replacement block before the next native query or paint.
extern "C" EMSCRIPTEN_KEEPALIVE void peach_scene_set_buffers(
    const int32_t* integers,
    const double* doubles,
    const float* floats) {
  peach_replay::clear();
  scene_integers = integers;
  scene_doubles = doubles;
  scene_floats = floats;
}

// where peach_scene_bounds leaves its result
extern "C" uintptr_t peach_scene_bounds_out() {
  return reinterpret_cast<uintptr_t>(peach_scene::boundsOut);
}

// the node's bounds, including an optional extent in its own coordinates
extern "C" void peach_scene_bounds(int slot, int hasExtent, double left,
                                  double top, double right, double bottom) {
  Damage damage = peach_scene::boundsDamage(slot);
  if (hasExtent && !damage.none && !damage.full) {
    const Damage extent = peach_scene::localDamage(slot, left, top, right, bottom);
    if (!extent.none) {
      auto bounds = peach_damage::box(damage.left, damage.top, damage.right, damage.bottom);
      peach_damage::unite(
          bounds, peach_damage::box(extent.left, extent.top, extent.right, extent.bottom));
      damage = Damage{bounds.left, bounds.top, bounds.right, bounds.bottom,
                      peach_damage::isFull(bounds), false};
    }
  }
  peach_scene::publish(damage);
}

bool peach_core_scene::readPresentedBounds(peach_node node, double* rect) {
  const auto bounds = peach_scene::presentedBox(node, true);
  if (bounds.none || bounds.full) return false;
  rect[0] = bounds.left;
  rect[1] = bounds.top;
  rect[2] = bounds.right - bounds.left;
  rect[3] = bounds.bottom - bounds.top;
  return true;
}

std::optional<peach_core_scene::ControlPlacement> peach_core_scene::controlPlacement(
    peach_node node, peach_node anchor, peach_node dialog) {
  using namespace peach_scene;
  auto& scene = sceneSlots();
  const int slot = scene.resolve(node), root = scene.resolve(anchor);
  if (root < 0 || slot < 0) return std::nullopt;
  bool shown = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
  bool inDialog = !dialog;
  double opacity = 1;
  for (int at = slot;; at = scene.integers(at)[kParent]) {
    if (at < 0) return std::nullopt;
    if (scene.integers(at)[kPaintKind] == kKindSkip ||
        peach_style_store::visualDisplay(at) == PEACH_ENUM_display_none) shown = false;
    opacity *= scene.doubles(at)[kOpacity];
    if (!inDialog && scene.handle(at) == dialog) inDialog = true;
    if (at == root) break;
  }
  if (!shown || !inDialog || !(opacity > 0)) return ControlPlacement{};
  const auto* d = scene.doubles(slot);
  if (!(d[kWidth] > 0 && d[kHeight] > 0)) return ControlPlacement{};
  const auto frame = visualBox<true>(slot, 0, 0, d[kWidth], d[kHeight], -1);
  if (frame.none || frame.full) return ControlPlacement{};
  const auto& device = sceneDevice();
  auto clip = clippedBox(slot, frame, ClipUse::Control);
  clip.left = std::max(0., clip.left);
  clip.top = std::max(0., clip.top);
  clip.right = std::min(device.width, clip.right);
  clip.bottom = std::min(device.height, clip.bottom);
  if (clip.none || clip.right <= clip.left || clip.bottom <= clip.top) return ControlPlacement{};
  return ControlPlacement{{frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top},
                          {clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top}, opacity};
}

bool peach_core_scene::readRestingBounds(peach_node node, double* rect) {
  const auto bounds = peach_scene::presentedBox(node, true, true);
  if (bounds.none || bounds.full) return false;
  rect[0] = bounds.left;
  rect[1] = bounds.top;
  rect[2] = bounds.right - bounds.left;
  rect[3] = bounds.bottom - bounds.top;
  return true;
}

bool peach_core_scene::presentedBoundsContain(peach_node node, double x, double y,
                                               bool inclusive) {
  const auto bounds = peach_scene::presentedBox(node, false);
  if (bounds.none || bounds.full) return false;
  return x >= bounds.left && y >= bounds.top &&
         (inclusive ? x <= bounds.right && y <= bounds.bottom
                    : x < bounds.right && y < bounds.bottom);
}

extern "C" void peach_scene_presentation_changed(int slot);
extern "C" void peach_scene_bookkeeping_invalidate(int slot);
extern "C" void peach_scene_child_order_changed(int parent);
extern "C" void peach_scene_raster_candidate(int slot);

namespace {

// sceneLaneContract.ts describes the record peach_style_apply uses to write lanes
constexpr int kRecordStyleFlags = 0;
constexpr int kRecordPreserve = 1;
constexpr int kRecordOpacity = 2;
constexpr int kRecordShadowOpacity = 3;
constexpr int kRecordZIndex = 4;
constexpr int kRecordTranslateX = 5;
constexpr int kRecordTranslateY = 6;
constexpr int kRecordOpCount = 7;
constexpr int kRecordOriginModeX = 8;
constexpr int kRecordOriginX = 9;
constexpr int kRecordOriginModeY = 10;
constexpr int kRecordOriginY = 11;
constexpr int kRecordTransformLength = 12;
constexpr int kRecordZObject = 13;
constexpr int kRecordHasValues = 14;
constexpr int kRecordOps = 16;
constexpr int kRecordLength =
    kRecordOps + peach_scene::kMaxTransformOps * peach_scene::kTransformOpStride;

constexpr int kAppliedRetained = 1;
constexpr int kAppliedZVersion = 2;
constexpr int kAppliedBounds = 4;

double styleRecord[kRecordLength];

uint32_t nextStyleWireRevision = 0;

}  // namespace

void peach_style_capture_wire(peach_core_scene::NodeRecord& node) {
  if (!node.authoredStyleWire)
    node.authoredStyleWire = std::make_unique<peach_core_scene::PendingStyleWire>();
  auto& wire = *node.authoredStyleWire;
  do { ++nextStyleWireRevision; } while (!nextStyleWireRevision || nextStyleWireRevision == wire.revision);
  wire.revision = nextStyleWireRevision;
  int count = kRecordLength;
  while (count && styleRecord[count - 1] == 0 && !std::signbit(styleRecord[count - 1])) --count;
  wire.values.assign(styleRecord, styleRecord + count);
}

uint32_t peach_style_read_wire(peach_core_scene::NodeRecord& node, uint32_t receipt) {
  const auto& wire = node.authoredStyleWire;
  if (!wire) return 0;
  if (receipt) {
    if (wire->revision != receipt) return 0;
    node.authoredStyleWire.reset();
    return receipt;
  }
  std::copy(wire->values.begin(), wire->values.end(), styleRecord);
  std::fill(styleRecord + wire->values.size(), styleRecord + kRecordLength, 0);
  return wire->revision;
}

void peach_style_prepare_client(int slot, bool compose,
                                double z, double opacity, double shadow) {
  if (compose) {
    std::fill_n(styleRecord, kRecordLength, 0);
    styleRecord[kRecordOpacity] = std::isfinite(opacity) ? opacity : 1;
    styleRecord[kRecordShadowOpacity] = std::isfinite(shadow) ? shadow : 1;
    styleRecord[kRecordZIndex] = z;
    styleRecord[kRecordHasValues] = 1;
  }
  using namespace peach_paint;
  const auto& facts = styleFacts(slot);
  const auto authoredLane = [&](uint32_t field) {
    const auto* key = facts.key(field);
    return key && (key->flags & kKeyAuthoredLane);
  };
  const bool presentedOpacity =
      (facts.policyBits & kPolicyOpacityDriven) && peach_scene::scene_integers &&
      (peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kFlags] &
       peach_scene::kPresentationStyle);
  styleRecord[kRecordPreserve] =
      (authoredLane(paintField("transform")) ? peach_scene::kPreserveTransform : 0) |
      ((authoredLane(paintField("opacity")) || presentedOpacity) ? peach_scene::kPreserveOpacity : 0) |
      (authoredLane(paintField("_boxShadowOpacity")) ? peach_scene::kPreserveShadowOpacity : 0) |
      (authoredLane(paintField("zIndex")) ? peach_scene::kPreserveZ : 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_style_record() {
  return reinterpret_cast<uintptr_t>(styleRecord);
}

// scene-table.ts writeStyle's lane writes from the encoded record. returns the
// kApplied* bits for the bookkeeping javascript still owns: its retained
// generation, z order version and bounds generation, and an unbounded
// transform whose matrix javascript resolves
extern "C" EMSCRIPTEN_KEEPALIVE int peach_style_apply(int slot, int structuralFlags) {
  using namespace peach_scene;
  int32_t* i = const_cast<int32_t*>(scene_integers) + slot * kI32Stride;
  double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
  const double* r = styleRecord;
  const int preserve = static_cast<int>(r[kRecordPreserve]);
  int applied = 0;
  const double oldOpacity = d[kOpacity];
  const double oldShadowOpacity = d[kShadowOpacity];
  const double oldZIndex = d[kZIndex];
  const int oldFlags = i[kFlags];
  int flags = (oldFlags & structuralFlags) | static_cast<int>(r[kRecordStyleFlags]);
  if (!(preserve & kPreserveZ)) d[kZIndex] = r[kRecordZIndex];
  const bool preserveTransform = (preserve & kPreserveTransform) != 0;
  if (!preserveTransform) {
    const int count = static_cast<int>(r[kRecordOpCount]);
    for (int lane = 0; lane < count * kTransformOpStride; lane++)
      d[kTransformOps + lane] = r[kRecordOps + lane];
    d[kTranslateX] = r[kRecordTranslateX];
    d[kTranslateY] = r[kRecordTranslateY];
    i[kOpCount] = count;
  } else {
    flags |= oldFlags & (kTransformUnbounded | kTransform | kLayoutTransform);
  }
  if (!(preserve & kPreserveOpacity)) d[kOpacity] = r[kRecordOpacity];
  if (!(preserve & kPreserveShadowOpacity)) d[kShadowOpacity] = r[kRecordShadowOpacity];
  const double opacity = d[kOpacity];
  if (oldOpacity != opacity) {
    peach_scene_presentation_changed(slot);
    // the classifier can leave a transparent view's ink unprepared.
    if (oldOpacity <= 0 && opacity > 0) peach_scene_bookkeeping_invalidate(slot);
  }
  if (oldOpacity != opacity || oldShadowOpacity != d[kShadowOpacity] ||
      oldZIndex != d[kZIndex])
    applied |= kAppliedRetained;
  const int parent = i[kParent];
  const bool orderChanged =
      oldZIndex != d[kZIndex] || (oldFlags & kZDynamic) != (flags & kZDynamic);
  if (parent >= 0 && orderChanged) peach_scene_child_order_changed(parent);
  if (orderChanged || (!(preserve & kPreserveZ) && r[kRecordZObject] != 0))
    applied |= kAppliedZVersion;
  i[kFlags] = flags;
  if (preserveTransform) return applied;
  d[kOriginModeX] = r[kRecordOriginModeX];
  d[kOriginX] = r[kRecordOriginX];
  d[kOriginModeY] = r[kRecordOriginModeY];
  d[kOriginY] = r[kRecordOriginY];
  // writeTransform: the matrix at the presented or layout box
  i[kFlags] = (i[kFlags] & ~kLayoutTransform) |
              (i[kFlags] & kExtentTransform ? kLiveExtentStyle : 0);
  if (i[kFlags] & kTransformUnbounded) return applied | kStyleMatrixPending;
  const bool presented = (i[kFlags] & kPresentedBox) != 0;
  const double width = d[presented ? kPresentedWidth : kWidth];
  const double height = d[presented ? kPresentedHeight : kHeight];
  const bool authored = r[kRecordTransformLength] > 0;
  if (authored) {
    double tx = 0;
    double ty = 0;
    bool percent = false;
    for (int index = 0; index < i[kOpCount]; index++) {
      const double* op = d + kTransformOps + index * kTransformOpStride;
      if (static_cast<int>(op[0]) != kOpTranslate) continue;
      const int pct = static_cast<int>(op[3]);
      percent = percent || pct != 0;
      tx += (pct & kPctA) != 0 ? (op[1] * width) / 100 : op[1];
      ty += (pct & kPctB) != 0 ? (op[2] * height) / 100 : op[2];
    }
    if (percent) {
      d[kTranslateX] = tx;
      d[kTranslateY] = ty;
    }
  }
  const bool had = (oldFlags & kTransform) != 0;
  const bool anchor = peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor;
  if (had || authored || anchor) peach_scene_raster_candidate(slot);
  double matrix[9];
  const bool resolved =
      authored && std::isfinite(resolveOrigin(d[kOriginModeX], d[kOriginX], 0, width)) &&
      std::isfinite(resolveOrigin(d[kOriginModeY], d[kOriginY], 0, height));
  if (!resolved && !anchor) {
    if (!had) return applied;
    peach_scene_presentation_changed(slot);
    i[kFlags] &= ~kTransform;
    d[kMatrix] = 1; d[kMatrix + 1] = 0; d[kMatrix + 2] = 0;
    d[kMatrix + 3] = 0; d[kMatrix + 4] = 1; d[kMatrix + 5] = 0;
    d[kMatrix + 6] = 0; d[kMatrix + 7] = 0; d[kMatrix + 8] = 1;
    return applied | kAppliedBounds;
  }
  if (resolved) {
    resolveAuthoredMatrix(slot, 0, 0, width, height, matrix, false);
  } else {
    // walk.cpp only enters paintMatrix -> canvasNoteMatrix when kTransform is set
    matrix[0] = 1; matrix[1] = 0; matrix[2] = 0;
    matrix[3] = 0; matrix[4] = 1; matrix[5] = 0;
    matrix[6] = 0; matrix[7] = 0; matrix[8] = 1;
  }
  bool same = had;
  for (int index = 0; index < 9; index++) {
    if (d[kMatrix + index] != matrix[index]) same = false;
    d[kMatrix + index] = matrix[index];
  }
  i[kFlags] |= kTransform;
  if (same) return applied;
  peach_scene_presentation_changed(slot);
  return applied | kAppliedBounds;
}

extern "C" void peach_transform_fill_scene_record_no_tail(int slot);

// an imported node's scene style: the sender's resolved opacity, shadow opacity,
// z order and style flags over this realm's own transform record and box. the
// lanes `preserve` names stay as this realm's live leases left them
int peach_style_apply_imported(int slot, int flags, double opacity, double shadowOpacity,
                               double zIndex, int structuralFlags, int preserve) {
  std::fill_n(styleRecord, kRecordOps, 0.0);
  styleRecord[kRecordPreserve] = preserve;
  styleRecord[kRecordStyleFlags] = flags;
  styleRecord[kRecordOpacity] = opacity;
  styleRecord[kRecordShadowOpacity] = shadowOpacity;
  styleRecord[kRecordZIndex] = zIndex;
  peach_transform_fill_scene_record_no_tail(slot);
  return peach_style_apply(slot, structuralFlags);
}

extern "C" void peach_scene_bounds_changed(int slot);
extern "C" void peach_scene_presentation_changed(int slot);
extern "C" void peach_scene_raster_candidate(int slot);
extern "C" double peach_scene_bookkeeping_mark(int slot, int kind);
extern "C" void peach_scene_retained_changed(int slot);
extern "C" void peach_portal_end(int slot);

extern "C" EMSCRIPTEN_KEEPALIVE int peach_scene_dirty(int slot, int kind, int geometry) {
  if (slot < 0) return 0;
  if (kind == 3) peach_scene_child_order_changed(slot);
  if (kind == 2 || geometry) peach_scene_bounds_changed(slot);
  else peach_scene_retained_changed(slot);
  peach_scene_bookkeeping_mark(slot, kind == 0 ? 1 : kind == 2 ? 2 : 0);
  return 1;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_scene_flags_write(int slot, int kind, int value, int on) {
  using namespace peach_scene;
  if (slot < 0) return 0;
  int32_t* integers = const_cast<int32_t*>(scene_integers) + slot * kI32Stride;
  int32_t& flags = integers[kFlags];
  const auto subtree = [](int at) {
    peach_scene_dirty(at, 0, 0);
  };
  const auto order = [](int at) {
    peach_scene_dirty(at, 3, 0);
  };
  if (kind == 0) {
    if (integers[kParent] != value) ++peach_scene::parentWriteRevision;
    integers[kParent] = value;
    flags &= ~kLiveChunk;
    subtree(slot);
  } else if (kind == 1) {
    constexpr int mask = kSwiftUIOpacity | kMaskSlot | kStickyHeader | kStickyInverted |
        kVerticalScroll | kTextNode | kImageNode | kPortalHost;
    if ((flags & mask) == value) return 0;
    flags = (flags & ~mask) | value;
#if !defined(PEACH_STANDALONE_PAINT)
    if (value & kPortalHost) peach_portal_end(slot);
#endif
    subtree(slot);
  } else {
    if (bool(flags & value) == bool(on)) return 0;
    flags = on ? flags | value : flags & ~value;
    if (value == kHoistHost) order(slot);
    else {
      subtree(slot);
      order(integers[kParent]);
    }
  }
  return 1;
}

#ifndef PEACH_CORE_ABI
peach_scene::ScreenPoint peach_scene_sticky_offset(int slot);
#endif

namespace {
#ifdef PEACH_CORE_ABI
constexpr auto stickyOffset = nullptr;
#else
constexpr auto stickyOffset = peach_scene_sticky_offset;
#endif

void authoredBoundsChanged(int slot) {
  peach_scene_bounds_changed(slot);
  peach_scene_bookkeeping_mark(slot, 2);
}
}

extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_scene_absolute_position(
    int slot, int self, int ignorePresentation) {
  static double point[2];
  // a released node has no lanes to walk
  if (slot < 0) {
    point[0] = point[1] = 0;
    return point;
  }
  peach_scene::absolutePosition(slot, self != 0, point[0], point[1],
                                ignorePresentation != 0, stickyOffset);
  return point;
}

// layout, scroll, sticky, zoom and painted-box writes, in that order.
extern "C" EMSCRIPTEN_KEEPALIVE int peach_scene_geometry_write(
    int slot, int kind, double x, double y, double width, double height, int animated) {
  using namespace peach_scene;
  if (slot < 0) return 0;
  double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
  int32_t& flags = const_cast<int32_t*>(scene_integers)[slot * kI32Stride + kFlags];
  if (kind == 4) {
    const bool presented = flags & kPresentedBox;
    if (!animated && x == d[kX] && y == d[kY] && width == d[kWidth] && height == d[kHeight]) {
      if (!presented) return 0;
      flags &= ~kPresentedBox;
      d[kPresentedX] = d[kPresentedY] = d[kPresentedWidth] = d[kPresentedHeight] = 0;
    } else {
      if (presented && x == d[kPresentedX] && y == d[kPresentedY] &&
          width == d[kPresentedWidth] && height == d[kPresentedHeight]) return 0;
      d[kPresentedX] = x;
      d[kPresentedY] = y;
      d[kPresentedWidth] = width;
      d[kPresentedHeight] = height;
      flags |= kPresentedBox;
    }
    return 1;
  }
  if (kind == 0) {
    if (d[kX] == x && d[kY] == y && d[kWidth] == width && d[kHeight] == height) return 0;
    authoredBoundsChanged(slot);
    flags = (flags & ~kLayoutTransform) | (flags & kExtentTransform ? kLiveExtentStyle : 0);
    d[kX] = x;
    d[kY] = y;
    d[kWidth] = width;
    d[kHeight] = height;
  } else if (kind == 1) {
    if (d[kScrollX] == x && d[kScrollY] == y) return 0;
    peach_scene_bounds_changed(slot);
    peach_scene_bookkeeping_mark(slot, 5);
    const int beside = scene_integers[slot * kI32Stride + kNextSibling];
    const bool hidden = beside >= 0 && peach_paint::sourceHidden(beside);
    d[kScrollX] = x;
    d[kScrollY] = y;
    if (beside >= 0 && peach_paint::sourceHidden(beside) != hidden) peach_scene_dirty(beside, 0, 0);
  } else {
    const int lane = kind == 2 ? kStickyHidden : kZoomScale;
    const double value = kind == 3 && (std::isnan(x) || x == 0 || x == 1) ? 0 : x;
    if (d[lane] == value) return 0;
    authoredBoundsChanged(slot);
    d[lane] = value;
  }
  return 1;
}

// the style transform's matrix lanes at the presented box, or the layout box
// without one; `styleSlot` names the style record peach_transform_resolve reads
extern "C" int peach_scene_transform_write(int slot, int styleSlot, int potentiallyActive) {
  using namespace peach_scene;
  using namespace peach_style_store;
  if (slot < 0) return 0;
  double* lanes = const_cast<double*>(scene_doubles) + slot * kF64Stride;
  int32_t& flags = const_cast<int32_t*>(scene_integers)[slot * kI32Stride + kFlags];
  flags = (flags & ~kLayoutTransform) | (flags & kExtentTransform ? kLiveExtentStyle : 0);
  const bool presented = flags & kPresentedBox;
  resolveNodeTransform(slot, styleSlot, 0, 0, lanes[presented ? kPresentedWidth : kWidth],
      lanes[presented ? kPresentedHeight : kHeight], outputBuffer());
  const double* resolved = outputBuffer();
  const bool valid = resolved[kTResValid] == 1;
  if (valid && resolved[kTResHasPercentTranslate] == 1) {
    lanes[kTranslateX] = resolved[kTResPercentTx];
    lanes[kTranslateY] = resolved[kTResPercentTy];
  }
  const bool had = flags & kTransform;
  if (had || potentiallyActive) peach_scene_raster_candidate(slot);
  if (!valid) {
    if (!had) return 0;
    peach_scene_presentation_changed(slot);
    authoredBoundsChanged(slot);
    flags &= ~kTransform;
    lanes[kMatrix] = 1; lanes[kMatrix + 1] = 0; lanes[kMatrix + 2] = 0;
    lanes[kMatrix + 3] = 0; lanes[kMatrix + 4] = 1; lanes[kMatrix + 5] = 0;
    lanes[kMatrix + 6] = 0; lanes[kMatrix + 7] = 0; lanes[kMatrix + 8] = 1;
    return 1;
  }
  bool same = had;
  for (int index = 0; index < 9; ++index) {
    if (lanes[kMatrix + index] != resolved[kTResMatrix + index]) same = false;
    lanes[kMatrix + index] = resolved[kTResMatrix + index];
  }
  if (same) return 0;
  peach_scene_presentation_changed(slot);
  authoredBoundsChanged(slot);
  flags |= kTransform;
  return 1;
}

// the layout-sized matrix extent culling and layout damage read
extern "C" void peach_scene_layout_matrix_write(int slot, int styleSlot) {
  using namespace peach_scene;
  using namespace peach_style_store;
  if (slot < 0) return;
  const double* lanes = scene_doubles + slot * kF64Stride;
  resolveNodeTransform(slot, styleSlot, lanes[kX], lanes[kY], lanes[kWidth], lanes[kHeight],
                       outputBuffer());
  const double* resolved = outputBuffer();
  int32_t& flags = const_cast<int32_t*>(scene_integers)[slot * kI32Stride + kFlags];
  if (resolved[kTResValid] != 1) {
    flags &= ~kLayoutTransform;
    return;
  }
  std::copy_n(resolved + kTResMatrix, kLayoutMatrixStride, layoutMatrix(slot, true));
  flags |= kLayoutTransform;
}

extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_scene_paint_matrix(int slot, double x, double y) {
  using namespace peach_scene;
  if (slot < 0 || !(scene_integers[slot * kI32Stride + kFlags] & kTransform)) return nullptr;
  static double matrix[9];
  paintMatrix(slot, x, y, matrix);
  return matrix;
}

extern "C" int peach_scene_paint_extent(int, double, double, double, double, int, int);
extern "C" double* peach_scene_paint_extent_out();
extern "C" int peach_paint_ink_damage(int slot);
extern "C" void peach_paint_effect_outsets(int slot, int clips);

// clipped damage takes edges; layout queries take an origin and size
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_scene_bounds_query(
    int operation, int slot, double x, double y, double u, double v, int option) {
  enum Query { damage, visual, clipped, paintExtent, ink, effectOutsets };
  if (operation == clipped) {
    const bool full = peach_damage::isFull(peach_damage::box(x, y, u, v));
    if (slot < 0 && !full) return nullptr;
    peach_scene::publish(peach_scene::clipToOverflowAncestors(slot, {x, y, u, v, full, false}));
    return peach_scene::boundsOut;
  }
  if (slot < 0) return nullptr;
  switch (operation) {
    case damage:
      peach_scene_bounds(slot, option, x, y, x + u, y + v);
      return peach_scene::boundsOut;
    case visual:
      peach_scene::publish(peach_scene::visualDamage(slot, x, y, x + u, y + v, false, option));
      return peach_scene::boundsOut;
    case paintExtent:
      return peach_scene_paint_extent(slot, x, y, u, v, option & 1, (option >> 1) & 1)
          ? peach_scene_paint_extent_out() : nullptr;
    case ink: {
      const int kind = peach_paint_ink_damage(slot);
      if (!kind) return nullptr;
      if (kind == 1) peach_scene::publish(kFullDamage);
      else {
        const auto* bounds = peach_scene_paint_extent_out();
        peach_scene_bounds(slot, 1, bounds[0], bounds[1], bounds[2], bounds[3]);
      }
      return peach_scene::boundsOut;
    }
    case effectOutsets: {
      peach_paint_effect_outsets(slot, option);
      const auto* bounds = peach_scene_paint_extent_out();
      peach_scene::publish({bounds[0], bounds[1], bounds[2], bounds[3], false, false});
      return peach_scene::boundsOut;
    }
    default:
      return nullptr;
  }
}

namespace peach_scene_probe {
std::string geometry(int slot) {
  using namespace peach_scene;
  const double* d = scene_doubles + slot * kF64Stride;
  double x, y;
  absolutePosition(slot, true, x, y, false, stickyOffset);
  double scaleX = 1;
  if (scene_integers[slot * kI32Stride + kFlags] & kTransform) {
    double matrix[9];
    paintMatrix(slot, 0, 0, matrix);
    scaleX = std::hypot(matrix[0], matrix[3]);
  }
  return ",\"scaleX\":" + number(scaleX) +
    ",\"layout\":{\"x\":" + number(d[kX]) + ",\"y\":" + number(d[kY]) +
    ",\"width\":" + number(d[kWidth]) + ",\"height\":" + number(d[kHeight]) +
    "},\"absolute\":{\"x\":" + number(x) + ",\"y\":" + number(y) + "}}";
}
}  // namespace peach_scene_probe
