#pragma once

#include "../../native/composite/layer_tree.h"
#include "../../native/paint/css_clip.h"
#include "../../native/paint/css_rounded_box.h"
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

struct PeachLayerRounding {
  static constexpr CACornerMask allCorners = kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner |
      kCALayerMaxXMaxYCorner | kCALayerMinXMaxYCorner;
  CGFloat radius = 0;
  CACornerMask mask = allCorners;
};

inline std::optional<PeachLayerRounding> PeachCircularRounding(
    CGSize size, const std::array<CGSize, 4>& corners) {
  constexpr CACornerMask masks[] = {kCALayerMinXMinYCorner, kCALayerMaxXMinYCorner,
      kCALayerMaxXMaxYCorner, kCALayerMinXMaxYCorner};
  CGFloat radius = 0;
  CACornerMask mask = 0;
  for (size_t i = 0; i < corners.size(); ++i) {
    const auto [width, height] = corners[i];
    if (width != height) return std::nullopt;
    if (!width) continue;
    if (radius && radius != width) return std::nullopt;
    radius = width;
    mask |= masks[i];
  }
  if (!radius) return PeachLayerRounding{};
  const CGFloat halfSide = std::min(size.width, size.height) / 2;
  if (radius > halfSide) {
    if (mask != PeachLayerRounding::allCorners) return std::nullopt;
    radius = std::max(CGFloat(0), halfSide);
  }
  return PeachLayerRounding{radius, mask};
}

inline void PeachSetLayerRounding(CALayer* layer, PeachLayerRounding rounding,
                                  CALayerCornerCurve curve = kCACornerCurveCircular) {
  if (layer.cornerRadius != rounding.radius) layer.cornerRadius = rounding.radius;
  if (layer.maskedCorners != rounding.mask) layer.maskedCorners = rounding.mask;
  if (![layer.cornerCurve isEqualToString:curve]) layer.cornerCurve = curve;
}

inline std::array<CGPoint, 4> PeachBorderJoins(CGSize size, const double (&widths)[4],
                                               const std::array<CGSize, 4>& corners) {
  // two sides meet on the line from the outer corner through the inner one, up to where it enters the inner ellipse.
  // a side with a bare neighbor paints the whole corner.
  std::array<CGPoint, 4> inside;
  for (int corner = 0; corner < 4; ++corner) {
    const double x = widths[corner == 0 || corner == 3 ? 3 : 1], y = widths[corner < 2 ? 0 : 2];
    const CGSize radius = corners[corner];
    const double across = x / (radius.width - x), down = y / (radius.height - y);
    const double reach = x <= 0 || y <= 0 ? 0 : radius.width <= x || radius.height <= y ? 1 :
        1 + 1 / (across + down + std::sqrt(2 * across * down));
    const double dx = reach ? x * reach : x > 0 ? std::max<double>(x, radius.width) : 0;
    const double dy = reach ? y * reach : y > 0 ? std::max<double>(y, radius.height) : 0;
    inside[corner] = CGPointMake(corner == 0 || corner == 3 ? dx : size.width - dx,
        corner < 2 ? dy : size.height - dy);
  }
  return inside;
}

struct PeachCssCorners {
  std::optional<std::array<double, 8>> radii;
  std::optional<peach_paint::css_corner::Curvatures> curves;
};

inline PeachCssCorners PeachLayerCssCorners(const peach_composite::LayerModel& model, double scale) {
  const auto& words = *model.paint;
  for (size_t at = 0; at < words.size(); at += 2 + size_t(words[at + 1])) {
    if (words[at] != double(peach_composite::kPaintCornerRadiiItem)) continue;
    PeachCssCorners result;
    auto& radii = result.radii.emplace();
    for (size_t i = 0; i < radii.size(); ++i) radii[i] = words[at + 2 + i] / scale;
    if (words[at + 1] == 12) {
      auto& curves = result.curves.emplace();
      for (size_t i = 0; i < curves.size(); ++i) curves[i] = words[at + 10 + i];
    }
    return result;
  }
  return {};
}

inline peach_paint::CssRoundedBox PeachCssBox(CGRect rect, const std::array<CGSize, 4>& radii,
                                            const peach_paint::css_corner::Curvatures& curves) {
  peach_paint::CssRoundedBox box{SkRect::MakeXYWH(rect.origin.x, rect.origin.y,
      rect.size.width, rect.size.height), {}, &curves};
  for (size_t corner = 0; corner < radii.size(); ++corner)
    box.corners[corner] = {radii[corner].width, radii[corner].height};
  return box;
}

// the path of a clip item, in points. its first value asks for the even-odd rule
inline CGPathRef PeachPaintClipPath(const double* v, int count, double scale) {
  using namespace peach_composite;
  CGMutablePathRef path = CGPathCreateMutable();
  for (int offset = 1; offset < count;) {
    const int verb = int(v[offset++]);
    const auto* p = v + offset;
    switch (verb) {
      case kClipMove: CGPathMoveToPoint(path, nullptr, p[0] / scale, p[1] / scale); break;
      case kClipLine: CGPathAddLineToPoint(path, nullptr, p[0] / scale, p[1] / scale); break;
      case kClipQuad: CGPathAddQuadCurveToPoint(path, nullptr, p[0] / scale, p[1] / scale, p[2] / scale, p[3] / scale); break;
      case kClipCubic: CGPathAddCurveToPoint(path, nullptr, p[0] / scale, p[1] / scale, p[2] / scale, p[3] / scale, p[4] / scale, p[5] / scale); break;
      case kClipClose: CGPathCloseSubpath(path); break;
    }
    offset += kClipCoordinates[verb];
  }
  return path;
}

inline CGPathRef PeachCGPath(const SkPath& source) {
  CGMutablePathRef path = CGPathCreateMutable();
  peach_paint::css_clip::visitPath(source, [&](SkPath::Verb verb, const SkPoint* p) {
    switch (verb) {
      case SkPath::kMove_Verb: CGPathMoveToPoint(path, nullptr, p[0].x(), p[0].y()); break;
      case SkPath::kLine_Verb: CGPathAddLineToPoint(path, nullptr, p[0].x(), p[0].y()); break;
      case SkPath::kQuad_Verb: CGPathAddQuadCurveToPoint(path, nullptr, p[0].x(), p[0].y(), p[1].x(), p[1].y()); break;
      case SkPath::kCubic_Verb:
        CGPathAddCurveToPoint(path, nullptr, p[0].x(), p[0].y(), p[1].x(), p[1].y(), p[2].x(), p[2].y());
        break;
      case SkPath::kClose_Verb: CGPathCloseSubpath(path); break;
      default: break;
    }
  });
  return path;
}

inline CGPathRef PeachCssCornerPath(const peach_paint::CssRoundedBox& box) {
  return PeachCGPath(box.path());
}

inline CGPathRef PeachInsetCssCornerPath(CGRect bounds, CGRect inner,
    const std::array<CGSize, 4>& radii, const peach_paint::css_corner::Curvatures& curves) {
  const double edges[] = {inner.origin.y - bounds.origin.y, CGRectGetMaxX(bounds) - CGRectGetMaxX(inner),
      CGRectGetMaxY(bounds) - CGRectGetMaxY(inner), inner.origin.x - bounds.origin.x};
  return PeachCssCornerPath(PeachCssBox(bounds, radii, curves).inset(edges));
}
