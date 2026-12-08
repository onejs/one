#pragma once
#import <QuartzCore/QuartzCore.h>
#include "../../native/paint/box_geometry.h"
#include "../../native/composite/layer_types.h"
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

template <class Path>
CALayer* PeachBoxShadow(const double* v, CGFloat scale, CGRect bounds,
    const std::array<CGSize, 4>& corners, Path path, const std::array<CGFloat, 4>& widths = {},
    CALayer* shadow = nil, bool css = false,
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
  if (!shadow) shadow = [CALayer layer];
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
  CGPathRef cutout;
  if (inset) {
    CGMutablePathRef ring = CGPathCreateMutable();
    const CGFloat pad = std::max({std::abs(v[0]), std::abs(v[1]), v[2] * 2}) * 3 / scale + 1;
    CGPathAddRect(ring, nullptr, CGRectInset(footprint, -pad, -pad));
    if (shadowPath) CGPathAddPath(ring, nullptr, shadowPath);
    shadow.shadowPath = ring;
    CGPathRelease(ring);
    cutout = path(footprint, footprintCorners, false);
  } else {
    shadow.shadowPath = shadowPath;
    CGPathRef shape = path(bounds, corners, false);
    CGMutablePathRef ring = CGPathCreateMutableCopy(shape);
    CGPathRef padding = path(CGRectInset(shadowRect, -2 * (v[2] * 2 / scale + 1), -2 * (v[2] * 2 / scale + 1)), shadowCorners, false);
    CGPathAddPath(ring, nullptr, padding);
    cutout = ring;
    CGPathRelease(shape); CGPathRelease(padding);
  }
  CALayer* mask = maskCoverage ? maskCoverage(shadow.mask, cutout, scale, !inset) : nil;
  if (!mask) {
    CAShapeLayer* vector = [shadow.mask isKindOfClass:CAShapeLayer.class] ? (CAShapeLayer*)shadow.mask : [CAShapeLayer layer];
    vector.fillRule = inset ? kCAFillRuleNonZero : kCAFillRuleEvenOdd;
    vector.path = cutout;
    mask = vector;
  }
  CGPathRelease(cutout);
  if (shadow.mask != mask) shadow.mask = mask;
  if (shadowPath) CGPathRelease(shadowPath);
  CGColorRelease(color);
  return shadow;
}
