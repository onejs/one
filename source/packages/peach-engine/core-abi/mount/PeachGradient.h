#pragma once
#import <QuartzCore/QuartzCore.h>
#include "../../native/composite/layer_types.h"
#include "PeachLayerRadii.h"
#include <algorithm>
#include <array>
#include <type_traits>
#include <vector>

template <typename Path>
CGPathRef PeachBackgroundPath(CGRect bounds, std::array<CGSize, 4> corners, const double* insets,
                              Path&& path) {
  if (!insets) return path(bounds, corners);
  const double top = insets[0] * bounds.size.height, right = insets[1] * bounds.size.width;
  const double bottom = insets[2] * bounds.size.height, left = insets[3] * bounds.size.width;
  CGRect box = CGRectMake(bounds.origin.x + left, bounds.origin.y + top,
      bounds.size.width - left - right, bounds.size.height - top - bottom);
  if (CGRectIsEmpty(box) || box.size.width < 0 || box.size.height < 0) return CGPathCreateMutable();
  for (int corner = 0; corner < 4; ++corner) {
    corners[corner].width = std::max(0.0, corners[corner].width - (corner == 0 || corner == 3 ? left : right));
    corners[corner].height = std::max(0.0, corners[corner].height - (corner < 2 ? top : bottom));
  }
  return path(box, corners);
}

template <typename Path>
CALayer* PeachPlaceBackgroundLayer(CALayer* content, CGRect bounds, const double* tile,
                                   const double* insets, const std::array<CGSize, 4>& corners,
                                   Path&& path) {
  content.frame = bounds;
  CALayer* result = content;
  if (tile && (tile[0] != 0 || tile[1] != 0 || tile[2] != 1 || tile[3] != 1 ||
               tile[4] != 1 || tile[5] != 1)) {
    content.frame = CGRectMake(tile[0] * bounds.size.width, tile[1] * bounds.size.height,
        tile[2] * bounds.size.width, tile[3] * bounds.size.height);
    for (int axis = 0; axis < 2; ++axis) {
      CAReplicatorLayer* copies = [CAReplicatorLayer layer];
      copies.frame = bounds;
      copies.instanceCount = NSInteger(tile[4 + axis]);
      copies.instanceTransform = CATransform3DMakeTranslation(
          axis == 0 ? tile[6] * bounds.size.width : 0,
          axis == 1 ? tile[7] * bounds.size.height : 0, 0);
      [copies addSublayer:result];
      result = copies;
    }
  }
  CGPathRef shape = PeachBackgroundPath(bounds, corners, insets, path);
  CGRect box;
  // a mask costs an offscreen pass every frame, and the layer's own bounds clip a plain rectangle without one.
  if (CGPathIsRect(shape, &box) && CGRectEqualToRect(box, bounds)) result.masksToBounds = YES;
  else {
    CAShapeLayer* mask = [CAShapeLayer layer];
    mask.path = shape;
    result.mask = mask;
  }
  CGPathRelease(shape);
  return result;
}

inline CALayer* PeachPlaceBorderImagePiece(CALayer* image, const double* piece, CGFloat scale) {
  const CGRect frame = CGRectMake(piece[4] / scale, piece[5] / scale, piece[6] / scale, piece[7] / scale);
  const double* tile = piece + 8;
  if (tile[0] == 0 && tile[1] == 0 && tile[2] == 1 && tile[3] == 1) {
    image.frame = frame;
    return image;
  }
  const CGRect bounds = CGRectMake(0, 0, frame.size.width, frame.size.height);
  CALayer* tiled = PeachPlaceBackgroundLayer(image, bounds, tile, nullptr, {},
      [](CGRect rect, const std::array<CGSize, 4>&) { return CGPathCreateWithRect(rect, nullptr); });
  tiled.frame = frame;
  return tiled;
}

struct PeachGradientStop {
  double loc, r, g, b, a;
  bool operator==(const PeachGradientStop& o) const {
    return loc == o.loc && r == o.r && g == o.g && b == o.b && a == o.a;
  }
};

// core animation and core graphics interpolate gradient stops in straight rgba,
// whereas css color 4 and skia interpolate in premultiplied alpha. carry the
// adjacent opaque color onto transparent stops and sample mixed-alpha spans so
// light-to-transparent fades do not turn gray.
inline std::vector<PeachGradientStop> PeachPremultipliedGradientStops(const double* values, size_t stopCount) {
  std::vector<PeachGradientStop> out;
  out.reserve(stopCount);
  auto push = [&](const PeachGradientStop& s) {
    if (out.empty() || !(out.back() == s)) out.push_back(s);
  };
  auto read = [&](size_t i) -> PeachGradientStop {
    const auto* v = values + 5 + i * 5;
    return {v[0], v[1], v[2], v[3], v[4]};
  };
  if (stopCount == 1) {
    push(read(0));
    return out;
  }
  for (size_t i = 0; i + 1 < stopCount; ++i) {
    const auto s0 = read(i), s1 = read(i + 1);
    if (s0.loc == s1.loc) {
      push(s0);
      push(s1);
    } else if (s0.a == 0 && s1.a > 0) {
      push({s0.loc, s1.r, s1.g, s1.b, 0});
      push(s1);
    } else if (s0.a > 0 && s1.a == 0) {
      push(s0);
      push({s1.loc, s0.r, s0.g, s0.b, 0});
    } else if (s0.a > 0 && s1.a > 0 && s0.a != s1.a &&
               (s0.r != s1.r || s0.g != s1.g || s0.b != s1.b)) {
      push(s0);
      for (int k = 1; k < 8; ++k) {
        const double u = k / 8.0;
        const double a = (1 - u) * s0.a + u * s1.a;
        push({
          (1 - u) * s0.loc + u * s1.loc,
          ((1 - u) * s0.r * s0.a + u * s1.r * s1.a) / a,
          ((1 - u) * s0.g * s0.a + u * s1.g * s1.a) / a,
          ((1 - u) * s0.b * s0.a + u * s1.b * s1.a) / a,
          a,
        });
      }
      push(s1);
    } else {
      push(s0);
      push(s1);
    }
  }
  return out;
}

template <typename Path, typename Coverage = std::nullptr_t>
CALayer* PeachGradient(const double* values, size_t count, CGRect bounds,
                       const std::array<CGSize, 4>& corners, bool circular, Path&& path, Coverage coverage = nullptr) {
  CAGradientLayer* gradient = [CAGradientLayer layer];
  gradient.startPoint = CGPointMake(values[0], values[1]);
  gradient.endPoint = CGPointMake(values[2], values[3]);
  NSMutableArray* colors = [NSMutableArray array];
  NSMutableArray<NSNumber*>* locations = [NSMutableArray array];
  bool translucent = true;
  for (const auto& stop : PeachPremultipliedGradientStops(values, size_t(values[4]))) {
    [locations addObject:@(stop.loc)];
    CGColorRef color = CGColorCreateSRGB(stop.r, stop.g, stop.b, stop.a);
    [colors addObject:(__bridge id)color];
    CGColorRelease(color);
    translucent &= stop.a < 1;
  }
  gradient.colors = colors;
  gradient.locations = locations;
  const size_t stopsEnd = 5 + size_t(values[4]) * 5;
  const peach_composite::GradientPaintGeometry geometry{stopsEnd, count - stopsEnd};
  const double* tile = geometry.tiled() ? geometry.tile(values) : nullptr;
  CALayer* content = gradient;
  if (geometry.shaped() && values[stopsEnd] == double(peach_composite::kGradientRadial)) {
    gradient.type = kCAGradientLayerRadial;
  } else if (geometry.shaped()) {
    gradient.type = kCAGradientLayerConic;
    const CGFloat width = bounds.size.width * (tile ? tile[2] : 1);
    const CGFloat height = bounds.size.height * (tile ? tile[3] : 1);
    if (width != height) {
      // core animation measures angles in unit coordinates, so crop a square to the tile.
      const CGFloat side = std::max(width, height);
      gradient.frame = CGRectMake(0, 0, side, side);
      gradient.startPoint = CGPointMake(values[0] * width / side, values[1] * height / side);
      gradient.endPoint = CGPointMake(values[2] * width / side, values[3] * height / side);
      content = [CALayer layer];
      content.masksToBounds = YES;
      [content addSublayer:gradient];
    }
  }
  const double* insets = geometry.clipped() ? geometry.clip(values) : nullptr;
  // opaque gradients retain the path's corner coverage.
  if (circular && content == gradient && (!insets || std::all_of(insets, insets + 4,
      [](double inset) { return inset == 0; })) && (!tile ||
      (tile[0] == 0 && tile[1] == 0 && tile[2] == 1 && tile[3] == 1 && tile[4] == 1 && tile[5] == 1))) {
    if (const auto rounding = PeachCircularRounding(bounds.size, corners)) {
      gradient.frame = bounds;
      if (translucent && rounding->radius) {
        PeachSetLayerRounding(gradient, *rounding);
        return gradient;
      }
      if constexpr (!std::is_same_v<Coverage, std::nullptr_t>) {
        if (!rounding->radius) return gradient;
        if (rounding->mask == PeachLayerRounding::allCorners) {
          gradient.mask = coverage(gradient, bounds, rounding->radius);
          if (gradient.mask) return gradient;
        }
      }
    }
  }
  return PeachPlaceBackgroundLayer(content, bounds, tile,
      insets, corners, path);
}
