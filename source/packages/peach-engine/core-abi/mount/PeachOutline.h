#pragma once
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <array>
#include "../../native/paint/box_geometry.h"

template <class Path>
CAShapeLayer* PeachOutline(const double* data, CGFloat scale, CGRect bounds,
                          std::array<CGSize, 4> corners, Path pathFor, CAShapeLayer* outline = nil) {
  const CGFloat width = data[0] / scale;
  const CGFloat stroke = data[6] == 3 ? peach_box::doubleStripeWidth(width) : width;
  const CGFloat growth = data[1] / scale + stroke * 0.5;
  const auto contour = [&](CGFloat growth) -> CGPathRef {
    const CGRect rect = CGRectInset(bounds, -growth, -growth);
    if (CGRectIsEmpty(rect)) return nullptr;
    auto radii = corners;
    for (auto& corner : radii) {
      if (corner.width > 0) corner.width = std::max(0.0, corner.width + growth);
      if (corner.height > 0) corner.height = std::max(0.0, corner.height + growth);
    }
    return pathFor(rect, radii);
  };
  CGPathRef path = contour(growth);
  if (stroke < width) {
    if (CGPathRef outer = contour(growth + width - stroke)) {
      CGMutablePathRef combined = CGPathCreateMutableCopy(outer);
      if (path) {
        CGPathAddPath(combined, nullptr, path);
        CGPathRelease(path);
      }
      CGPathRelease(outer);
      path = combined;
    }
  }
  if (!path) return nil;
  if (!outline) outline = [CAShapeLayer layer];
  outline.path = path;
  CGPathRelease(path);
  outline.fillColor = nil;
  CGColorRef color = CGColorCreateSRGB(data[2], data[3], data[4], data[5]);
  outline.strokeColor = color;
  CGColorRelease(color);
  outline.lineWidth = stroke;
  outline.lineDashPattern = data[6] == 1 ? @[@(width * 3), @(width * 3)] :
      data[6] == 2 ? @[@0, @(width * 2)] : nil;
  outline.lineCap = data[6] == 2 ? kCALineCapRound : kCALineCapButt;
  return outline;
}
