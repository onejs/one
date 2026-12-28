#pragma once
#import <QuartzCore/QuartzCore.h>
#include "../../native/paint/box_geometry.h"
#include "../../native/composite/layer_types.h"
#include "PeachLayerRadii.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

inline std::array<CGFloat, 4> PeachBoxShadowBorderWidths(
    const std::vector<double>& paint, int borderItem, CGFloat scale) {
  for (size_t at = 0; at < paint.size(); at += 2 + size_t(paint[at + 1])) {
    const int kind = int(paint[at]) & peach_composite::kPaintKindMask;
    if (kind != borderItem && kind != peach_composite::kPaintCssBorderImageItem &&
        kind != peach_composite::kPaintGeneratedBorderImageItem) continue;
    return {paint[at + 2] / scale, paint[at + 3] / scale,
            paint[at + 4] / scale, paint[at + 5] / scale};
  }
  return {};
}

// a layer's own corners mask most shadows without a picture or a path: a border covers what lies around the box of an
// outer shadow, and a fill the padding box of an inset one.
inline CALayer* PeachShadowMask(CALayer* existing, CGRect box, PeachLayerRounding rounding, CGFloat border) {
  CALayer* mask = [existing isMemberOfClass:CALayer.class] ? existing : [CALayer layer];
  mask.frame = CGRectInset(box, -border, -border);
  mask.borderWidth = border;
  mask.backgroundColor = border > 0 ? nil : CGColorGetConstantColor(kCGColorBlack);
  if (rounding.radius > 0) rounding.radius += border;
  PeachSetLayerRounding(mask, rounding);
  return mask;
}

template <class Path>
CALayer* PeachBoxShadow(const double* v, CGFloat scale, CGRect bounds,
    const std::array<CGSize, 4>& corners, Path path, const std::array<CGFloat, 4>& widths = {},
    CALayer* shadow = nil, bool css = false, bool curved = false,
    CALayer* (*maskCoverage)(CALayer*, CGPathRef, CGFloat, BOOL) = nullptr) {
  const BOOL inset = v[8] != 0;
  CGRect footprint = bounds;
  auto footprintCorners = corners;
  if (inset) {
    footprint.origin.x += widths[3];
    footprint.origin.y += widths[0];
    footprint.size.width -= widths[1] + widths[3];
    footprint.size.height -= widths[0] + widths[2];
    if (footprint.size.width <= 0 || footprint.size.height <= 0) return nil;
    for (int corner = 0; corner < 4; ++corner) {
      auto& radius = footprintCorners[corner];
      radius.width = MAX(0, radius.width - widths[corner == 0 || corner == 3 ? 3 : 1]);
      radius.height = MAX(0, radius.height - widths[corner < 2 ? 0 : 2]);
    }
  }
  const CGFloat spread = v[3] / scale * (inset ? -1 : 1);
  const CGRect shadowRect = CGRectOffset(CGRectInset(footprint, -spread, -spread), v[0] / scale, v[1] / scale);
  const bool hasShadowPath = shadowRect.size.width > 0 && shadowRect.size.height > 0;
  if (!inset && !hasShadowPath) return nil;
  const auto rounding = curved ? std::nullopt : PeachCircularRounding(footprint.size, footprintCorners);
  // a sharp inset shadow around the whole box is a border, which needs no mask.
  // core animation draws a border of partial pixels unevenly.
  if (inset && rounding && v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == std::round(v[3])) {
    if (spread >= 0) return nil;
    CALayer* ring = shadow && !shadow.mask ? shadow : [CALayer layer];
    ring.frame = footprint;
    ring.contentsScale = scale;
    ring.borderWidth = -spread;
    CGColorRef edge = CGColorCreateSRGB(v[4], v[5], v[6], v[7]);
    ring.borderColor = edge;
    CGColorRelease(edge);
    PeachSetLayerRounding(ring, *rounding);
    return ring;
  }
  if (!shadow || !shadow.mask) shadow = [CALayer layer];
  shadow.frame = bounds;
  shadow.contentsScale = scale;
  CGColorRef color = CGColorCreateSRGB(v[4], v[5], v[6], v[7]);
  shadow.shadowColor = color;
  shadow.shadowOpacity = 1;
  shadow.shadowOffset = CGSizeZero;
  shadow.shadowRadius = v[2] / scale;
  auto shadowCorners = footprintCorners;
  for (auto& radius : shadowCorners) {
    const double coverage = CGRectIsEmpty(footprint) ? 0 : 2 * std::min(radius.width / footprint.size.width,
                                                                     radius.height / footprint.size.height);
    radius = css ? CGSizeMake(peach_box::cssSpreadRadius(radius.width, spread, coverage),
                             peach_box::cssSpreadRadius(radius.height, spread, coverage))
                 : CGSizeMake(peach_box::spreadRadius(radius.width, spread),
                              peach_box::spreadRadius(radius.height, spread));
  }
  CGPathRef shadowPath = hasShadowPath ? path(shadowRect, shadowCorners, inset) : nullptr;
  if (inset) {
    CGMutablePathRef ring = CGPathCreateMutable();
    const CGFloat pad = std::max({std::abs(v[0]), std::abs(v[1]), v[2] * 2}) * 3 / scale + 1;
    CGPathAddRect(ring, nullptr, CGRectInset(footprint, -pad, -pad));
    if (shadowPath) CGPathAddPath(ring, nullptr, shadowPath);
    shadow.shadowPath = ring;
    CGPathRelease(ring);
  } else shadow.shadowPath = shadowPath;
  const CGFloat blur = 2 * (v[2] * 2 / scale + 1);
  const CGRect reach = CGRectInset(shadowRect, -blur, -blur);
  CALayer* mask = nil;
  if (rounding) {
    // the border's outer corners are round, and hold the shadow's square ones.
    const CGRect around = CGRectUnion(footprint, reach);
    const CGFloat across = std::max(CGRectGetMinX(footprint) - CGRectGetMinX(around),
                                    CGRectGetMaxX(around) - CGRectGetMaxX(footprint));
    const CGFloat down = std::max(CGRectGetMinY(footprint) - CGRectGetMinY(around),
                                  CGRectGetMaxY(around) - CGRectGetMaxY(footprint));
    const CGFloat radius = rounding->radius;
    const CGFloat border = std::max(CGFloat(1), std::ceil(std::hypot(across + radius, down + radius) - radius));
    mask = PeachShadowMask(shadow.mask, footprint, *rounding, inset ? 0 : border);
  } else {
    CGMutablePathRef cutout = CGPathCreateMutable();
    CGPathRef shape = path(footprint, footprintCorners, false);
    CGPathAddPath(cutout, nullptr, shape);
    CGPathRelease(shape);
    if (!inset) {
      CGPathRef padding = path(reach, shadowCorners, false);
      CGPathAddPath(cutout, nullptr, padding);
      CGPathRelease(padding);
    }
    if (maskCoverage) mask = maskCoverage(shadow.mask, cutout, scale, !inset);
    if (!mask) {
      CAShapeLayer* vector = [shadow.mask isKindOfClass:CAShapeLayer.class]
          ? (CAShapeLayer*)shadow.mask : [CAShapeLayer layer];
      vector.fillRule = inset ? kCAFillRuleNonZero : kCAFillRuleEvenOdd;
      vector.path = cutout;
      mask = vector;
    }
    CGPathRelease(cutout);
  }
  if (shadow.mask != mask) shadow.mask = mask;
  if (shadowPath) CGPathRelease(shadowPath);
  CGColorRelease(color);
  return shadow;
}
