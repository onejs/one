#pragma once

#include "../../native/paint/walk_order.h"
#include "../../native/scene_table.h"
#include "PeachLayerRadii.h"
#include <vector>

// the rounded overflow clips of the ancestors a projected child skips, cut the way
// the paint walk's clipOverflowBox cuts them, in its mount parent's child space.
// null when every clip is square, so the clip host's rect alone clips.
inline CGPathRef PeachCreateProjectedClipPath(int32_t slot, CGRect clip) {
  using namespace peach_scene;
  const auto projection = peach_paint::cssPaintProjection(slot);
  if (projection.host < 0) return nullptr;
  struct Ancestor { int32_t at; double x, y; };
  std::vector<Ancestor> ancestors;
  const auto placement = peach_paint::projectedPlacement(slot, projection,
      +[](void* context, int32_t at, double x, double y) {
        static_cast<std::vector<Ancestor>*>(context)->push_back({at, x, y});
      }, &ancestors);
  SkPath shape = SkPath::Rect(SkRect::MakeXYWH(clip.origin.x, clip.origin.y, clip.size.width, clip.size.height));
  bool rounded = false;
  for (const auto& ancestor : ancestors) {
    const int32_t* i = scene_integers + ancestor.at * kI32Stride;
    const double* d = scene_doubles + ancestor.at * kF64Stride;
    if (i[kOverflowClipAxis] != ClipBoth) continue;
    const double x = ancestor.x + placement.x, y = ancestor.y + placement.y;
    const double width = d[kWidth], height = d[kHeight];
    auto box = peach_paint::cssRoundedBox(ancestor.at, x, y, width, height);
    if (!box && std::any_of(d + kRadii, d + kRadii + 4, [](double radius) { return radius > 0; })) {
      box.emplace(peach_paint::CssRoundedBox{SkRect::MakeXYWH(x, y, width, height), {}});
      for (size_t corner = 0; corner < box->corners.size(); ++corner) {
        const double radius = std::min(d[kRadii + corner], std::min(width, height) / 2);
        box->corners[corner] = {radius, radius};
      }
    }
    if (!box) continue;
    const auto edges = overflowClipInsets(ancestor.at, d + kBorderWidths, i[kPaintBits] & kPaintClipBorderBox);
    const auto inner = box->inset(edges.data(), true);
    if (!inner.curves && inner.rrect().isRect()) continue;
    const auto cut = Op(shape, inner.path(), kIntersect_SkPathOp);
    if (!cut) continue;
    shape = *cut;
    rounded = true;
  }
  return rounded ? PeachCGPath(shape) : nullptr;
}

inline void PeachSetProjectedPath(CALayer* host, CGPathRef path) {
  CAShapeLayer* mask = [host.mask isKindOfClass:CAShapeLayer.class]
      ? static_cast<CAShapeLayer*>(host.mask) : [CAShapeLayer layer];
  const CGRect bounds = host.bounds;
  if (!CGRectEqualToRect(mask.frame, bounds)) mask.frame = bounds;
  if (!mask.path || !CGPathEqualToPath(mask.path, path)) mask.path = path;
  if (host.mask != mask) host.mask = mask;
}

// masks a clip host framed at its clip rect with that clip's contour. the mask
// spans the host's bounds, so its origin is the rect's origin.
inline void PeachMaskProjectedClip(CALayer* host, CGPathRef shape, CGRect clip,
                                   void (*apply)(CALayer*, CGPathRef) = PeachSetProjectedPath) {
  CGRect rect;
  if (!shape || (host.masksToBounds && CGPathIsRect(shape, &rect) && CGRectEqualToRect(rect, clip))) {
    if (host.mask) host.mask = nil;
    return;
  }
  const CGAffineTransform local = CGAffineTransformMakeTranslation(-clip.origin.x, -clip.origin.y);
  CGPathRef path = CGPathCreateCopyByTransformingPath(shape, &local);
  apply(host, path);
  CGPathRelease(path);
}
