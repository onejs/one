#import "PeachDrawnRow.h"

#import <IOSurface/IOSurfaceRef.h>
#import <objc/runtime.h>

#include <cmath>
#include <deque>
#include <memory>
#include <vector>

#import "PeachText.h"

@protocol PeachAsyncImageView <NSObject>
@optional
@property(nonatomic, readonly) BOOL isPendingImage;
@property(nonatomic, copy) void (^onAsyncImageReady)(void);
@end

namespace {

// what one layer draws, captured on the main thread and replayed into a bitmap off it
struct DrawnLayer {
  CGAffineTransform toParent = CGAffineTransformIdentity;
  CGRect bounds = CGRectZero;
  float opacity = 1;
  bool clips = false;
  bool edgeAntialiasing = false;
  CGFloat radius = 0;
  CACornerMask corners = 0;
  bool continuous = false;
  id background;  // CGColorRef
  CGFloat borderWidth = 0;
  id borderColor;  // CGColorRef
  id contents;     // CGImageRef
  id tintColor;    // CGColorRef for UIImageView template rendering
  CGRect contentsRect = CGRectMake(0, 0, 1, 1);
  CGRect contentsCenter = CGRectMake(0, 0, 1, 1);
  NSString* gravity;
  CGFloat contentsScale = 1;
  // an alpha mask drawn from an image or vector path over the layer's bounds
  id maskImage;  // CGImageRef
  id maskPath;   // CGPathRef
  bool maskEvenOdd = false;
  CGRect maskFrame = CGRectZero;
  CGRect maskContentsCenter = CGRectMake(0, 0, 1, 1);
  CGFloat maskContentsScale = 1;
  // or the plain layer that masks it, by its fill or by its border alone
  std::vector<DrawnLayer> maskLayer;
  // explicit shadowPath (PeachBoxShadow, native shadow, textShadow)
  id shadowPath;   // CGPathRef
  id shadowColor;  // CGColorRef
  float shadowOpacity = 0;
  CGSize shadowOffset = CGSizeZero;
  CGFloat shadowRadius = 0;
  // CAGradientLayer
  NSArray* gradientColors;
  NSArray<NSNumber*>* gradientLocations;
  CGPoint gradientStart = CGPointZero, gradientEnd = CGPointZero;
  // CAShapeLayer
  id path;  // CGPathRef
  id fillColor, strokeColor;
  bool evenOdd = false;
  CGFloat lineWidth = 0, miterLimit = 10;
  CGLineCap lineCap = kCGLineCapButt;
  CGLineJoin lineJoin = kCGLineJoinMiter;
  std::vector<DrawnLayer> sublayers;
};

enum class Capture { Drawn, Pending, Unsupported };

CGLineCap lineCapFor(NSString* cap) {
  if ([cap isEqualToString:kCALineCapRound]) return kCGLineCapRound;
  if ([cap isEqualToString:kCALineCapSquare]) return kCGLineCapSquare;
  return kCGLineCapButt;
}

CGLineJoin lineJoinFor(NSString* join) {
  if ([join isEqualToString:kCALineJoinRound]) return kCGLineJoinRound;
  if ([join isEqualToString:kCALineJoinBevel]) return kCGLineJoinBevel;
  return kCGLineJoinMiter;
}

bool isImage(id contents) {
  return contents && CFGetTypeID((__bridge CFTypeRef)contents) == CGImageGetTypeID();
}

bool drawsShadow(CALayer* layer) {
  CGColorRef color = layer.shadowColor;
  return layer.shadowOpacity > 0 && color && CGColorGetAlpha(color) > 0;
}

// a view whose interaction UIKit needs live keeps the row live; gesture recognizers move to proxies
bool viewsAreDrawable(UIView* view) {
  if (view.interactions.count || [view isKindOfClass:UIControl.class] ||
      [view isKindOfClass:UIScrollView.class] || [view isKindOfClass:UITextView.class] ||
      [view isKindOfClass:UIVisualEffectView.class] || view.isFirstResponder)
    return false;
  const char* name = object_getClassName(view);
  if (name && std::strstr(name, "_UIHostingView") != nullptr) return false;
  for (UIView* subview in view.subviews)
    if (!viewsAreDrawable(subview)) return false;
  return true;
}

bool isDefaultContentsCenter(CGRect r) {
  return std::abs(r.origin.x) < 1e-6 && std::abs(r.origin.y) < 1e-6 &&
         std::abs(r.size.width - 1) < 1e-6 && std::abs(r.size.height - 1) < 1e-6;
}

bool isValidContentsCenter(CGRect r) {
  return r.origin.x >= -1e-6 && r.origin.y >= -1e-6 && r.size.width >= 0 && r.size.height >= 0 &&
         r.origin.x + r.size.width <= 1 + 1e-6 && r.origin.y + r.size.height <= 1 + 1e-6;
}

Capture capture(CALayer* layer, DrawnLayer& out, bool axisAligned = true, bool uniformScale = true) {
  if ([layer isKindOfClass:CATiledLayer.class] || layer.animationKeys.count || layer.filters.count ||
      layer.backgroundFilters.count || layer.compositingFilter || layer.geometryFlipped ||
      !CATransform3DIsAffine(layer.transform) || !CATransform3DIsIdentity(layer.sublayerTransform) ||
      !isValidContentsCenter(layer.contentsCenter))
    return Capture::Unsupported;
  const CGAffineTransform affine = CATransform3DGetAffineTransform(layer.transform);
  const bool nextAxisAligned =
      axisAligned && std::abs(affine.b) <= 1e-9 && std::abs(affine.c) <= 1e-9 && affine.a > 0 && affine.d != 0;
  const CGFloat scaleX = std::hypot(affine.a, affine.b);
  const CGFloat scaleY = std::hypot(affine.c, affine.d);
  const bool nextUniformScale = uniformScale && scaleX > 0 && std::abs(scaleX - scaleY) <= 1e-4 * scaleX;
  if (drawsShadow(layer)) {
    if (!layer.shadowPath || !nextUniformScale || !std::isfinite(layer.shadowRadius) || layer.shadowRadius < 0 ||
        !std::isfinite(layer.shadowOffset.width) || !std::isfinite(layer.shadowOffset.height))
      return Capture::Unsupported;
    out.shadowPath = CFBridgingRelease(CGPathCreateCopy(layer.shadowPath));
    out.shadowColor = (__bridge id)layer.shadowColor;
    out.shadowOpacity = layer.shadowOpacity;
    out.shadowOffset = layer.shadowOffset;
    out.shadowRadius = layer.shadowRadius;
  }
  if ([layer isKindOfClass:CAGradientLayer.class]) {
    auto* gradient = static_cast<CAGradientLayer*>(layer);
    if (gradient.type != kCAGradientLayerAxial) return Capture::Unsupported;
    out.gradientColors = gradient.colors;
    out.gradientLocations = gradient.locations;
    out.gradientStart = gradient.startPoint;
    out.gradientEnd = gradient.endPoint;
  } else if ([layer isKindOfClass:CAShapeLayer.class]) {
    auto* shape = static_cast<CAShapeLayer*>(layer);
    if (shape.lineDashPattern.count || shape.strokeStart != 0 || shape.strokeEnd != 1) return Capture::Unsupported;
    out.path = (__bridge id)shape.path;
    out.fillColor = (__bridge id)shape.fillColor;
    out.strokeColor = (__bridge id)shape.strokeColor;
    out.evenOdd = [shape.fillRule isEqualToString:kCAFillRuleEvenOdd];
    out.lineWidth = shape.lineWidth;
    out.miterLimit = shape.miterLimit;
    out.lineCap = lineCapFor(shape.lineCap);
    out.lineJoin = lineJoinFor(shape.lineJoin);
  } else if (layer.class != CALayer.class && ![layer isKindOfClass:PeachPassiveParagraphLayer.class] &&
             !layer.needsDisplay && !layer.contents && layer.delegate &&
             ![(id)layer.delegate isKindOfClass:UIView.class]) {
    return Capture::Unsupported;
  }
  if (layer.needsDisplay) [layer displayIfNeeded];
  if (layer.contents && !isImage(layer.contents)) return Capture::Unsupported;
  // a paragraph whose raster has not landed yet draws nothing; wait for it
  // instead of shelving a blank bitmap (its arrival invalidates the row)
  if ([layer isKindOfClass:PeachPassiveParagraphLayer.class] && !static_cast<PeachPassiveParagraphLayer*>(layer).hasInk &&
      !layer.mask && !CGRectIsEmpty(layer.bounds))
    return Capture::Pending;
  id delegate = layer.delegate;
  if ([delegate isKindOfClass:UIView.class] && [delegate respondsToSelector:@selector(isPendingImage)] &&
      [delegate isPendingImage]) {
    if ([delegate respondsToSelector:@selector(setOnAsyncImageReady:)]) {
      __weak UIView<PeachAsyncImageView>* weakImage = delegate;
      [delegate setOnAsyncImageReady:^{
        UIView<PeachAsyncImageView>* image = weakImage;
        if (!image) return;
        // a symbol can signal readiness again on every layout.
        image.onAsyncImageReady = nil;
        PeachDrawnRowContentsChanged(image.layer);
      }];
    }
    return Capture::Pending;
  }
  if ([delegate isKindOfClass:UIImageView.class]) {
    UIImageView* imageView = static_cast<UIImageView*>(delegate);
    UIImage* img = imageView.image;
    if (img && img.renderingMode == UIImageRenderingModeAlwaysTemplate) {
      UITraitCollection* traits = imageView.window || imageView.traitCollection.userInterfaceStyle != UIUserInterfaceStyleUnspecified
          ? imageView.traitCollection : UITraitCollection.currentTraitCollection;
      UIColor* tint = imageView.tintColor ?: UIColor.labelColor;
      out.tintColor = (__bridge id)[tint resolvedColorWithTraitCollection:traits].CGColor;
    }
  }
  if (CALayer* mask = layer.mask) {
    if (mask.hidden || mask.opacity < 1 || mask.mask || mask.sublayers.count ||
        !CATransform3DIsIdentity(mask.transform) || drawsShadow(mask))
      return Capture::Unsupported;
    if ([mask isKindOfClass:CAShapeLayer.class]) {
      auto* shape = static_cast<CAShapeLayer*>(mask);
      CGColorRef fill = shape.fillColor;
      CGColorRef stroke = shape.strokeColor;
      CGColorRef bg = shape.backgroundColor;
      if (shape.masksToBounds || !shape.path || !fill || CGColorGetAlpha(fill) < 1 - 1e-6 ||
          (stroke && CGColorGetAlpha(stroke) > 0 && shape.lineWidth > 0) ||
          (bg && CGColorGetAlpha(bg) > 0) || !CGPointEqualToPoint(shape.bounds.origin, CGPointZero))
        return Capture::Unsupported;
      out.maskPath = CFBridgingRelease(CGPathCreateCopy(shape.path));
      out.maskEvenOdd = [shape.fillRule isEqualToString:kCAFillRuleEvenOdd];
      out.maskFrame = shape.frame;
    } else if (mask.class == CALayer.class && !mask.contents) {
      DrawnLayer plain;
      const auto opaque = [](id color) { return color && CGColorGetAlpha((__bridge CGColorRef)color) == 1; };
      if (capture(mask, plain, nextAxisAligned, nextUniformScale) != Capture::Drawn ||
          (plain.background ? !opaque(plain.background) : plain.borderWidth <= 0 || !opaque(plain.borderColor)))
        return Capture::Unsupported;
      out.maskLayer.push_back(std::move(plain));
    } else {
      if (!isImage(mask.contents) || !CGRectEqualToRect(mask.contentsRect, CGRectMake(0, 0, 1, 1)) ||
          ![mask.contentsGravity isEqualToString:kCAGravityResize] || !isValidContentsCenter(mask.contentsCenter))
        return Capture::Unsupported;
      const bool hasNineSlice = !isDefaultContentsCenter(mask.contentsCenter);
      if (hasNineSlice && (!nextAxisAligned || mask.contentsScale <= 0)) return Capture::Unsupported;
      out.maskImage = mask.contents;
      out.maskFrame = mask.frame;
      out.maskContentsCenter = mask.contentsCenter;
      out.maskContentsScale = mask.contentsScale > 0 ? mask.contentsScale : 1;
    }
  }
  const CGRect bounds = layer.bounds;
  const CGPoint anchor = layer.anchorPoint, position = layer.position;
  CGAffineTransform transform = CGAffineTransformMakeTranslation(position.x, position.y);
  transform = CGAffineTransformConcat(CATransform3DGetAffineTransform(layer.transform), transform);
  transform = CGAffineTransformConcat(CGAffineTransformMakeTranslation(
      -(bounds.origin.x + anchor.x * bounds.size.width), -(bounds.origin.y + anchor.y * bounds.size.height)), transform);
  out.toParent = transform;
  out.bounds = bounds;
  out.opacity = layer.opacity;
  out.clips = layer.masksToBounds;
  out.edgeAntialiasing = layer.allowsEdgeAntialiasing;
  out.radius = layer.cornerRadius;
  out.corners = layer.maskedCorners;
  out.continuous = [layer.cornerCurve isEqualToString:kCACornerCurveContinuous];
  out.background = (__bridge id)layer.backgroundColor;
  out.borderWidth = layer.borderWidth;
  out.borderColor = (__bridge id)layer.borderColor;
  out.contents = layer.contents;
  out.contentsRect = layer.contentsRect;
  out.contentsCenter = layer.contentsCenter;
  out.gravity = layer.contentsGravity;
  out.contentsScale = layer.contentsScale;
  if (out.contents && ![out.gravity isEqualToString:kCAGravityResize] &&
      ![out.gravity isEqualToString:kCAGravityTopLeft] && ![out.gravity isEqualToString:kCAGravityCenter])
    return Capture::Unsupported;
  if (out.contents && !isDefaultContentsCenter(out.contentsCenter) &&
      (!nextAxisAligned || out.contentsScale <= 0 || ![out.gravity isEqualToString:kCAGravityResize] ||
       !CGRectEqualToRect(out.contentsRect, CGRectMake(0, 0, 1, 1))))
    return Capture::Unsupported;
  bool pending = false;
  for (CALayer* sublayer in layer.sublayers) {
    if (sublayer.hidden || sublayer.opacity <= 0) continue;
    DrawnLayer child;
    switch (capture(sublayer, child, nextAxisAligned, nextUniformScale)) {
      case Capture::Unsupported: return Capture::Unsupported;
      case Capture::Pending: pending = true; break;
      case Capture::Drawn: break;
    }
    out.sublayers.push_back(std::move(child));
  }
  return pending ? Capture::Pending : Capture::Drawn;
}

// core animation fills a straight layer edge without antialiasing: a device pixel is covered when its
// centre is inside, so the edge lands on the pixel grid. curved corners stay antialiased.
CGRect snapToPixels(CGContextRef context, CGRect rect) {
  const CGAffineTransform m = CGContextGetCTM(context);
  if (std::abs(m.b) > 1e-9 || std::abs(m.c) > 1e-9 || m.a == 0 || m.d == 0) return rect;
  const CGRect device = CGRectApplyAffineTransform(rect, m);
  const CGFloat x0 = std::ceil(CGRectGetMinX(device) - 0.5), x1 = std::floor(CGRectGetMaxX(device) + 0.5);
  const CGFloat y0 = std::ceil(CGRectGetMinY(device) - 0.5), y1 = std::floor(CGRectGetMaxY(device) + 0.5);
  if (x1 <= x0 || y1 <= y0) return CGRectNull;
  return CGRectApplyAffineTransform(CGRectMake(x0, y0, x1 - x0, y1 - y0), CGAffineTransformInvert(m));
}

CGPathRef createShape(const DrawnLayer& layer, CGRect rect) {
  if (CGRectIsNull(rect)) return CGPathCreateMutable();
  const CGFloat radius = MIN(layer.radius, MIN(rect.size.width, rect.size.height) / 2);
  if (radius <= 0) return CGPathCreateWithRect(rect, nullptr);
  constexpr CACornerMask all = kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner | kCALayerMinXMaxYCorner |
      kCALayerMaxXMaxYCorner;
  if (layer.continuous || (layer.corners & all) != all) {
    UIRectCorner corners = 0;
    if (layer.corners & kCALayerMinXMinYCorner) corners |= UIRectCornerTopLeft;
    if (layer.corners & kCALayerMaxXMinYCorner) corners |= UIRectCornerTopRight;
    if (layer.corners & kCALayerMinXMaxYCorner) corners |= UIRectCornerBottomLeft;
    if (layer.corners & kCALayerMaxXMaxYCorner) corners |= UIRectCornerBottomRight;
    UIBezierPath* path = corners == UIRectCornerAllCorners
        ? [UIBezierPath bezierPathWithRoundedRect:rect cornerRadius:radius]
        : [UIBezierPath bezierPathWithRoundedRect:rect byRoundingCorners:corners cornerRadii:CGSizeMake(radius, radius)];
    return CGPathCreateCopy(path.CGPath);
  }
  return CGPathCreateWithRoundedRect(rect, radius, radius, nullptr);
}

// maps a destination sample position in [0, destLen] into [0, srcLen] using Core Animation's 9-slice contentsCenter.
double sampleNineSliceAxis(double p, double destLen, double srcLen, double cStart, double cSize, double scaleRatio) {
  if (std::abs(cStart) < 1e-6 && std::abs(cSize - 1) < 1e-6) return p * (srcLen / destLen);
  const double s0 = std::clamp(cStart, 0.0, 1.0) * srcLen;
  const double sMid = std::clamp(cSize, 0.0, 1.0 - std::clamp(cStart, 0.0, 1.0)) * srcLen;
  const double s1 = std::max(0.0, srcLen - s0 - sMid);
  const double d0 = s0 * scaleRatio;
  const double d1 = s1 * scaleRatio;
  if (d0 + d1 >= destLen) {
    const double total = d0 + d1;
    const double cut = total > 0 ? destLen * (d0 / total) : 0;
    if (p < cut && cut > 0) return (p / cut) * s0;
    const double tail = destLen - cut;
    return (srcLen - s1) + (tail > 0 ? ((p - cut) / tail) * s1 : 0);
  }
  if (p < d0) return p / scaleRatio;
  if (p > destLen - d1) return (srcLen - s1) + (p - (destLen - d1)) / scaleRatio;
  const double dMid = destLen - d0 - d1;
  return s0 + (p - d0) * (sMid / dMid);
}

// core animation samples a layer's backing bilinearly, clamped at its edges, into the device pixels whose
// centres the layer covers. a text raster is often a fraction of a pixel wider than its bounds, so resampling it
// the same way here, and drawing the result unscaled, keeps its edges as core animation shows them.
CGImageRef createDeviceSample(CGContextRef context, CGImageRef image, CGRect rect, CGRect* user,
                              CGRect contentsCenter = CGRectMake(0, 0, 1, 1), CGFloat contentsScale = 1) {
  const CGAffineTransform m = CGContextGetCTM(context);
  if (std::abs(m.b) > 1e-9 || std::abs(m.c) > 1e-9 || m.a <= 0 || m.d == 0) return nullptr;
  // device columns, and device rows counted downwards, have pixel boundaries at whole numbers
  const auto column = [&](double x) { return m.a * x + m.tx; };
  const auto row = [&](double y) { return m.d > 0 ? m.d * y + m.ty : -(m.d * y + m.ty); };
  const auto userX = [&](double c) { return (c - m.tx) / m.a; };
  const auto userY = [&](double r) { return m.d > 0 ? (r - m.ty) / m.d : (-r - m.ty) / m.d; };
  const double left = column(CGRectGetMinX(rect)), right = column(CGRectGetMaxX(rect));
  const double top = row(CGRectGetMinY(rect)), bottom = row(CGRectGetMaxY(rect));
  const size_t sw = CGImageGetWidth(image), sh = CGImageGetHeight(image);
  const double c0 = std::ceil(left - 0.5), c1 = std::floor(right - 0.5);
  const double r0 = std::ceil(top - 0.5), r1 = std::floor(bottom - 0.5);
  if (c1 < c0 || r1 < r0 || !sw || !sh || bottom <= top || right <= left) return nullptr;
  const size_t dw = size_t(c1 - c0) + 1, dh = size_t(r1 - r0) + 1;
  *user = CGRectMake(userX(c0), std::min(userY(r0), userY(r1 + 1)), userX(c1 + 1) - userX(c0),
                     std::abs(userY(r1 + 1) - userY(r0)));
  const bool defaultCenter = isDefaultContentsCenter(contentsCenter);
  const double scale = contentsScale > 0 ? contentsScale : 1;
  const double ratioX = std::abs(m.a) / scale, ratioY = std::abs(m.d) / scale;
  if (std::abs(left - c0) < 1e-6 && std::abs(top - r0) < 1e-6 && std::abs(right - left - sw) < 1e-6 &&
      std::abs(bottom - top - sh) < 1e-6 &&
      (defaultCenter || (std::abs(ratioX - 1) < 1e-6 && std::abs(ratioY - 1) < 1e-6)))
    return CGImageRetain(image);
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  const uint32_t info = uint32_t(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big;
  std::vector<uint8_t> source(sw * sh * 4), out(dw * dh * 4);
  CGContextRef reader = CGBitmapContextCreate(source.data(), sw, sh, 8, sw * 4, space, info);
  CGContextSetBlendMode(reader, kCGBlendModeCopy);
  CGContextDrawImage(reader, CGRectMake(0, 0, sw, sh), image);
  CGContextRelease(reader);
  const double destW = right - left, destH = bottom - top;
  const double cx = contentsCenter.origin.x, cy = contentsCenter.origin.y;
  const double cw = contentsCenter.size.width, ch = contentsCenter.size.height;
  for (size_t y = 0; y < dh; ++y) {
    const double py = r0 + y + 0.5 - top;
    const double srcY = defaultCenter ? py * (sh / destH) : sampleNineSliceAxis(py, destH, sh, cy, ch, ratioY);
    const double v = std::clamp(srcY - 0.5, 0.0, double(sh - 1));
    const size_t v0 = size_t(v), v1 = std::min(v0 + 1, sh - 1);
    const double fv = v - v0;
    for (size_t x = 0; x < dw; ++x) {
      const double px = c0 + x + 0.5 - left;
      const double srcX = defaultCenter ? px * (sw / destW) : sampleNineSliceAxis(px, destW, sw, cx, cw, ratioX);
      const double u = std::clamp(srcX - 0.5, 0.0, double(sw - 1));
      const size_t u0 = size_t(u), u1 = std::min(u0 + 1, sw - 1);
      const double fu = u - u0;
      for (int k = 0; k < 4; ++k) {
        const double upper = source[(v0 * sw + u0) * 4 + k] * (1 - fu) + source[(v0 * sw + u1) * 4 + k] * fu;
        const double lower = source[(v1 * sw + u0) * 4 + k] * (1 - fu) + source[(v1 * sw + u1) * 4 + k] * fu;
        out[(y * dw + x) * 4 + k] = uint8_t(std::lround(upper * (1 - fv) + lower * fv));
      }
    }
  }
  CGContextRef writer = CGBitmapContextCreate(out.data(), dw, dh, 8, dw * 4, space, info);
  CGImageRef sampled = CGBitmapContextCreateImage(writer);
  CGContextRelease(writer);
  CGColorSpaceRelease(space);
  return sampled;
}

// draws an image upright in a context whose y axis points down
void drawUpright(CGContextRef context, CGImageRef image, CGRect rect, CGColorRef tint = nullptr) {
  CGContextSaveGState(context);
  CGContextTranslateCTM(context, rect.origin.x, rect.origin.y + rect.size.height);
  CGContextScaleCTM(context, 1, -1);
  const CGRect local = CGRectMake(0, 0, rect.size.width, rect.size.height);
  if (tint) {
    CGContextClipToMask(context, local, image);
    CGContextSetFillColorWithColor(context, tint);
    CGContextFillRect(context, local);
  } else {
    CGContextDrawImage(context, local, image);
  }
  CGContextRestoreGState(context);
}

void drawContents(CGContextRef context, const DrawnLayer& layer) {
  auto image = (__bridge CGImageRef)layer.contents;
  auto tint = (__bridge CGColorRef)layer.tintColor;
  CGImageRef cropped = nullptr;
  if (!CGRectEqualToRect(layer.contentsRect, CGRectMake(0, 0, 1, 1))) {
    const CGFloat width = CGImageGetWidth(image), height = CGImageGetHeight(image);
    const CGRect r = layer.contentsRect;
    cropped = CGImageCreateWithImageInRect(image, CGRectMake(r.origin.x * width, r.origin.y * height,
                                                             r.size.width * width, r.size.height * height));
    if (!cropped) return;
    image = cropped;
  }
  CGRect rect = layer.bounds;
  if (![layer.gravity isEqualToString:kCAGravityResize]) {
    const CGSize size = CGSizeMake(CGImageGetWidth(image) / layer.contentsScale,
                                   CGImageGetHeight(image) / layer.contentsScale);
    rect = [layer.gravity isEqualToString:kCAGravityCenter]
        ? CGRectMake(CGRectGetMidX(rect) - size.width / 2, CGRectGetMidY(rect) - size.height / 2, size.width, size.height)
        : CGRectMake(rect.origin.x, rect.origin.y, size.width, size.height);
  }
  CGRect user;
  if (CGImageRef sampled = createDeviceSample(context, image, rect, &user, layer.contentsCenter, layer.contentsScale)) {
    drawUpright(context, sampled, user, tint);
    CGImageRelease(sampled);
  } else {
    drawUpright(context, image, rect, tint);
  }
  if (cropped) CGImageRelease(cropped);
}

// core animation rounds a gradient with the layer's corners, as it does a background color
void drawGradient(CGContextRef context, const DrawnLayer& layer, CGPathRef shape) {
  if (layer.gradientColors.count < 1) return;
  std::vector<CGFloat> locations;
  if (layer.gradientLocations.count == layer.gradientColors.count) {
    for (NSNumber* location in layer.gradientLocations) locations.push_back(location.doubleValue);
  } else {
    const size_t count = layer.gradientColors.count;
    for (size_t index = 0; index < count; ++index) locations.push_back(count > 1 ? CGFloat(index) / (count - 1) : 0);
  }
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGGradientRef gradient = CGGradientCreateWithColors(space, (__bridge CFArrayRef)layer.gradientColors, locations.data());
  CGColorSpaceRelease(space);
  if (!gradient) return;
  const CGRect r = layer.bounds;
  const CGPoint start = CGPointMake(r.origin.x + layer.gradientStart.x * r.size.width,
                                    r.origin.y + layer.gradientStart.y * r.size.height);
  const CGPoint end = CGPointMake(r.origin.x + layer.gradientEnd.x * r.size.width,
                                  r.origin.y + layer.gradientEnd.y * r.size.height);
  CGContextSaveGState(context);
  CGContextAddPath(context, shape);
  CGContextClip(context);
  CGContextDrawLinearGradient(context, gradient, start, end,
                              kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
  CGContextRestoreGState(context);
  CGGradientRelease(gradient);
}

void drawShape(CGContextRef context, const DrawnLayer& layer) {
  auto path = (__bridge CGPathRef)layer.path;
  if (!path) return;
  if (auto fill = (__bridge CGColorRef)layer.fillColor; fill && CGColorGetAlpha(fill) > 0) {
    CGContextAddPath(context, path);
    CGContextSetFillColorWithColor(context, fill);
    if (layer.evenOdd) CGContextEOFillPath(context);
    else CGContextFillPath(context);
  }
  if (auto stroke = (__bridge CGColorRef)layer.strokeColor; stroke && CGColorGetAlpha(stroke) > 0 && layer.lineWidth > 0) {
    CGContextAddPath(context, path);
    CGContextSetStrokeColorWithColor(context, stroke);
    CGContextSetLineWidth(context, layer.lineWidth);
    CGContextSetLineCap(context, layer.lineCap);
    CGContextSetLineJoin(context, layer.lineJoin);
    CGContextSetMiterLimit(context, layer.miterLimit);
    CGContextStrokePath(context);
  }
}

void drawShadow(CGContextRef context, const DrawnLayer& layer, CGPathRef clipShape) {
  auto path = (__bridge CGPathRef)layer.shadowPath;
  auto color = (__bridge CGColorRef)layer.shadowColor;
  if (!path || !color || layer.shadowOpacity <= 0) return;
  const CGFloat alpha = CGColorGetAlpha(color) * layer.shadowOpacity;
  if (alpha <= 0) return;
  CGColorRef shadowColor = CGColorCreateCopyWithAlpha(color, alpha);
  if (!shadowColor) return;
  CGContextSaveGState(context);
  if (layer.clips) {
    CGContextAddPath(context, clipShape);
    CGContextClip(context);
  }
  if (layer.shadowRadius <= 0) {
    if (layer.shadowOffset.width != 0 || layer.shadowOffset.height != 0)
      CGContextTranslateCTM(context, layer.shadowOffset.width, layer.shadowOffset.height);
    CGContextAddPath(context, path);
    CGContextSetFillColorWithColor(context, shadowColor);
    CGContextFillPath(context);
  } else {
    const CGAffineTransform m = CGContextGetCTM(context);
    const CGFloat scaleX = std::hypot(m.a, m.b);
    const CGRect pathBox = CGPathGetPathBoundingBox(path);
    if (!CGRectIsEmpty(pathBox) && !CGRectIsNull(pathBox) && scaleX > 0) {
      const CGFloat bitmapSpan = std::max(CGBitmapContextGetWidth(context), CGBitmapContextGetHeight(context)) / scaleX;
      // shift the caster far off-canvas and compensate in shadowOffset so only the shadow lands in the bitmap.
      const CGFloat shift = std::ceil(std::max(0.0, double(CGRectGetMaxX(layer.bounds))) -
                                      double(CGRectGetMinX(pathBox)) + double(pathBox.size.width) +
                                      double(bitmapSpan) + std::abs(double(layer.shadowOffset.width)) +
                                      double(layer.shadowRadius) * 6.0 + 4096.0);
      const CGFloat devOffX = m.a * layer.shadowOffset.width + m.c * layer.shadowOffset.height;
      const CGFloat devOffY = m.b * layer.shadowOffset.width + m.d * layer.shadowOffset.height;
      const CGFloat devShiftX = m.a * shift;
      const CGFloat devShiftY = m.b * shift;
      // Core Graphics shadow blur parameter matches Core Animation's Gaussian shadowRadius at ~2.15 * sigma * scale.
      constexpr CGFloat kShadowBlurScale = 2.15;
      CGContextSetShadowWithColor(context, CGSizeMake(devOffX - devShiftX, devOffY - devShiftY),
                                  layer.shadowRadius * kShadowBlurScale * scaleX, shadowColor);
      CGContextTranslateCTM(context, shift, 0);
      CGContextAddPath(context, path);
      CGContextSetRGBFillColor(context, 0, 0, 0, 1);
      CGContextFillPath(context);
    }
  }
  CGContextRestoreGState(context);
  CGColorRelease(shadowColor);
}

// core animation draws a border inside the bounds
void addBorder(CGContextRef context, const DrawnLayer& layer, CGPathRef shape) {
  CGContextAddPath(context, shape);
  CGRect inner = CGRectInset(layer.bounds, layer.borderWidth, layer.borderWidth);
  if (!layer.edgeAntialiasing && !CGRectIsEmpty(inner)) inner = snapToPixels(context, inner);
  if (CGRectIsEmpty(inner)) return;
  DrawnLayer innerShape;
  innerShape.radius = MAX(0, layer.radius - layer.borderWidth);
  innerShape.corners = layer.corners;
  innerShape.continuous = layer.continuous;
  CGPathRef hole = createShape(innerShape, inner);
  CGContextAddPath(context, hole);
  CGPathRelease(hole);
}

void clipToLayer(CGContextRef context, const DrawnLayer& mask) {
  CGContextConcatCTM(context, mask.toParent);
  CGPathRef shape = createShape(mask, mask.edgeAntialiasing ? mask.bounds : snapToPixels(context, mask.bounds));
  if (mask.background) {
    CGContextAddPath(context, shape);
    CGContextClip(context);
  } else {
    addBorder(context, mask, shape);
    CGContextEOClip(context);
  }
  CGPathRelease(shape);
  CGContextConcatCTM(context, CGAffineTransformInvert(mask.toParent));
}

void draw(CGContextRef context, const DrawnLayer& layer) {
  CGContextSaveGState(context);
  CGContextConcatCTM(context, layer.toParent);
  const bool group = layer.opacity < 1;
  if (group) {
    CGContextSetAlpha(context, layer.opacity);
    CGContextBeginTransparencyLayer(context, nullptr);
  }
  if (layer.maskImage) {
    // clip in the mask's own upright space, then return to the layer's
    CGRect frame = layer.maskFrame;
    CGImageRef mask = createDeviceSample(context, (__bridge CGImageRef)layer.maskImage, frame, &frame,
                                         layer.maskContentsCenter, layer.maskContentsScale);
    if (!mask) mask = CGImageRetain((__bridge CGImageRef)layer.maskImage);
    const CGAffineTransform flip = CGAffineTransformMake(1, 0, 0, -1, frame.origin.x, frame.origin.y + frame.size.height);
    CGContextConcatCTM(context, flip);
    CGContextClipToMask(context, CGRectMake(0, 0, frame.size.width, frame.size.height), mask);
    CGImageRelease(mask);
    CGContextConcatCTM(context, CGAffineTransformInvert(flip));
  } else if (layer.maskPath) {
    const CGPoint origin = layer.maskFrame.origin;
    if (origin.x != 0 || origin.y != 0) CGContextTranslateCTM(context, origin.x, origin.y);
    CGContextAddPath(context, (__bridge CGPathRef)layer.maskPath);
    if (layer.maskEvenOdd) CGContextEOClip(context);
    else CGContextClip(context);
    if (origin.x != 0 || origin.y != 0) CGContextTranslateCTM(context, -origin.x, -origin.y);
  } else if (!layer.maskLayer.empty()) {
    clipToLayer(context, layer.maskLayer.front());
  }
  const bool snaps = !layer.edgeAntialiasing;
  const CGRect bounds = snaps ? snapToPixels(context, layer.bounds) : layer.bounds;
  CGPathRef shape = createShape(layer, bounds);
  if (layer.shadowPath) drawShadow(context, layer, shape);
  if (auto background = (__bridge CGColorRef)layer.background; background && CGColorGetAlpha(background) > 0) {
    CGContextAddPath(context, shape);
    CGContextSetFillColorWithColor(context, background);
    CGContextFillPath(context);
  }
  if (layer.clips) {
    CGContextAddPath(context, shape);
    CGContextClip(context);
  }
  if (layer.gradientColors) drawGradient(context, layer, shape);
  if (layer.path) drawShape(context, layer);
  if (layer.contents) drawContents(context, layer);
  for (const auto& sublayer : layer.sublayers) draw(context, sublayer);
  if (layer.borderWidth > 0) {
    auto border = (__bridge CGColorRef)layer.borderColor;
    if (border && CGColorGetAlpha(border) > 0) {
      // over contents and sublayers
      addBorder(context, layer, shape);
      CGContextSetFillColorWithColor(context, border);
      CGContextEOFillPath(context);
    }
  }
  CGPathRelease(shape);
  if (group) CGContextEndTransparencyLayer(context);
  CGContextRestoreGState(context);
}

dispatch_queue_t drawQueue() {
  static dispatch_queue_t queue = dispatch_queue_create(
      "one.ios.drawn-rows", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
  return queue;
}

char kDrawnRowKey;
}

// a row drawing in an IOSurface, which the render server maps rather than copies
@interface PeachDrawnRowBitmap : NSObject
@property(nonatomic, strong) id surface;
@property(nonatomic) CGSize size;
@property(nonatomic) CGFloat scale;
@property(nonatomic) UIUserInterfaceStyle style;
@end
@implementation PeachDrawnRowBitmap
@end

static PeachDrawnRowBitmap* drawBitmap(CGSize size, CGFloat scale, UIUserInterfaceStyle style, const DrawnLayer& layer) {
  const size_t width = size_t(std::ceil(size.width * scale)), height = size_t(std::ceil(size.height * scale));
  if (!width || !height) return nil;
  const size_t rowBytes = IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, width * 4);
  IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef) @{
    (id)kIOSurfaceWidth: @(width),
    (id)kIOSurfaceHeight: @(height),
    (id)kIOSurfaceBytesPerElement: @4,
    (id)kIOSurfaceBytesPerRow: @(rowBytes),
    (id)kIOSurfacePixelFormat: @(uint32_t('BGRA')),
  });
  if (!surface) return nil;
  IOSurfaceLock(surface, 0, nullptr);
  static CGColorSpaceRef const space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef context = CGBitmapContextCreate(IOSurfaceGetBaseAddress(surface), width, height, 8, rowBytes, space,
      uint32_t(kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Little);
  CGContextClearRect(context, CGRectMake(0, 0, width, height));
  CGContextTranslateCTM(context, 0, height);
  CGContextScaleCTM(context, scale, -scale);
  draw(context, layer);
  CGContextRelease(context);
  IOSurfaceUnlock(surface, 0, nullptr);
  PeachDrawnRowBitmap* bitmap = [PeachDrawnRowBitmap new];
  bitmap.surface = CFBridgingRelease(surface);
  bitmap.size = size;
  bitmap.scale = scale;
  bitmap.style = style;
  return bitmap;
}

// a row's last drawing, kept with the row so it moves between cells drawn
@interface PeachDrawnRowCache : NSObject
@property(nonatomic, strong) PeachDrawnRowBitmap* image;
@property(nonatomic) BOOL stale;
@property(nonatomic) BOOL preparing;
@property(nonatomic) BOOL prepareScheduled;
@property(nonatomic) uint64_t generation;
@property(nonatomic) uint64_t preparingGeneration;
@property(nonatomic) CGSize preparingSize;
@property(nonatomic) CGFloat preparingScale;
@property(nonatomic) UIUserInterfaceStyle preparingStyle;
@property(nonatomic) CGFloat prepareScale;
@property(nonatomic, weak) PeachDrawnRowView* owner;
@end
@implementation PeachDrawnRowCache
@end

static PeachDrawnRowCache* rowCache(UIView* row, bool create) {
  PeachDrawnRowCache* cache = objc_getAssociatedObject(row, &kDrawnRowKey);
  if (!cache && create) {
    cache = [PeachDrawnRowCache new];
    objc_setAssociatedObject(row, &kDrawnRowKey, cache, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  return cache;
}

@interface PeachDrawnRowShelf : UIView
@property(nonatomic, weak) PeachDrawnRowView* owner;
@end
@implementation PeachDrawnRowShelf
@end

// stands in for one accessibility element or group of the shelved row, at its place over the drawing
@interface PeachDrawnRowElement : UIAccessibilityElement
@property(nonatomic, strong) id source;
@property(nonatomic) CGRect rect;  // in the drawn view
@property(nonatomic, weak) UIView* owner;
@property(nonatomic) BOOL element;
@property(nonatomic, copy) NSArray* children;
@end
@implementation PeachDrawnRowElement
- (CGRect)accessibilityFrame {
  UIView* owner = self.owner;
  return owner ? UIAccessibilityConvertFrameToScreenCoordinates(self.rect, owner) : CGRectZero;
}
- (BOOL)isAccessibilityElement { return self.element; }
- (NSArray*)accessibilityElements { return self.children; }
- (UIAccessibilityContainerType)accessibilityContainerType { return [self.source accessibilityContainerType]; }
// read through when asked, so a live update is read as it is now
- (NSString*)accessibilityLabel { return [self.source accessibilityLabel]; }
- (NSString*)accessibilityValue { return [self.source accessibilityValue]; }
- (NSString*)accessibilityHint { return [self.source accessibilityHint]; }
- (UIAccessibilityTraits)accessibilityTraits { return [self.source accessibilityTraits]; }
- (NSString*)accessibilityIdentifier { return [self.source accessibilityIdentifier]; }
- (NSString*)accessibilityLanguage { return [self.source accessibilityLanguage]; }
- (NSArray<UIAccessibilityCustomAction*>*)accessibilityCustomActions { return [self.source accessibilityCustomActions]; }
- (BOOL)accessibilityActivate {
  return [self.source accessibilityActivate];
}
- (void)accessibilityIncrement { [self.source accessibilityIncrement]; }
- (void)accessibilityDecrement { [self.source accessibilityDecrement]; }
@end

// an empty view over the drawing at a shelved view's place, carrying that view's gesture recognizers
@interface PeachDrawnRowProxy : UIView
@property(nonatomic, weak) UIView* source;
@end
@implementation PeachDrawnRowProxy
// a proxy whose recognizers moved on passes touches to the proxies and drawing beneath it
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  UIView* hit = [super hitTest:point withEvent:event];
  return hit == self && !self.gestureRecognizers.count ? nil : hit;
}
@end

static void enqueueDrawnRowDraw(PeachDrawnRowView* view);

@implementation PeachDrawnRowView {
  PeachDrawnRowShelf* _shelf;
  NSUInteger _touches;
  // a change between live and drawn that waits for the touch to end
  enum class Deferred { None, Show, Live } _deferred;
  NSMapTable<UIView*, PeachDrawnRowProxy*>* _proxies;
  __weak UIView* _row;
  uint64_t _revision;
  uint64_t _drawnRevision;
  bool _scheduled;
  bool _drawing;
  bool _shelved;
  bool _needsLive;
  NSArray* _elements;
}

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.layer.contentsGravity = kCAGravityTopLeft;
    _proxies = [NSMapTable weakToStrongObjectsMapTable];
    _shelf = [[PeachDrawnRowShelf alloc] initWithFrame:frame];
    _shelf.owner = self;
  }
  return self;
}

- (void)beginTouch { ++_touches; }

- (void)endTouch {
  if (--_touches) return;
  const Deferred deferred = _deferred;
  _deferred = Deferred::None;
  UIView* row = _row;
  if (deferred == Deferred::Live) [self goLive];
  if (deferred != Deferred::Show || !row || _needsLive) return;
  PeachDrawnRowCache* cache = rowCache(row, false);
  if (cache.image && !cache.stale) [self showImage:cache.image row:row];
  else [self invalidate];
}

// the drawing cannot stand in for the row; it goes live, once no finger is on it
- (void)dropToLive {
  if (_touches && _shelved) _deferred = Deferred::Live;
  else [self goLive];
}

- (UIView*)shelf { return _shelf; }

- (UIView*)hostFor:(UIView*)row {
  return _shelved && row == _row ? _shelf : self.superview;
}

- (void)layoutSubviews {
  [super layoutSubviews];
  if (!CGRectEqualToRect(_shelf.frame, self.frame)) _shelf.frame = self.frame;
}

- (void)setFrame:(CGRect)frame {
  const BOOL resized = !CGSizeEqualToSize(frame.size, self.frame.size);
  [super setFrame:frame];
  _shelf.frame = frame;
  if (resized && ![self showCachedRow]) [self scheduleDraw];
}

- (BOOL)hostRow:(UIView*)row {
  if (row == _row) return NO;
  [self returnRecognizers];
  BOOL shelved = NO;
  if (UIView* previous = _row) {
    shelved = previous.superview == _shelf;
    if (shelved) [previous removeFromSuperview];
    // a row that already moved to another cell belongs to that cell's view
    PeachDrawnRowCache* shown = rowCache(previous, false);
    if (shown.owner == self) shown.owner = nil;
  }
  _row = row;
  _deferred = Deferred::None;
  _shelved = false;
  _elements = nil;
  self.layer.contents = nil;
  self.hidden = YES;
  if (row) {
    PeachDrawnRowCache* cache = rowCache(row, true);
    cache.owner = self;
    if (![self showCachedRow]) [self scheduleDraw];
  }
  return shelved;
}

- (void)traitCollectionDidChange:(UITraitCollection*)previous {
  [super traitCollectionDidChange:previous];
  if ([self.traitCollection hasDifferentColorAppearanceComparedToTraitCollection:previous]) {
    _shelf.overrideUserInterfaceStyle = self.traitCollection.userInterfaceStyle;
    [self invalidate];
  }
}

- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) _shelf.overrideUserInterfaceStyle = self.traitCollection.userInterfaceStyle;
}

- (BOOL)showCachedRow {
  UIView* row = _row;
  if (!row || _needsLive) return NO;
  PeachDrawnRowCache* cache = rowCache(row, false);
  PeachDrawnRowBitmap* image = cache.image;
  const CGFloat scale = self.window.screen.scale ?: UIScreen.mainScreen.scale;
  const UIUserInterfaceStyle style = self.traitCollection.userInterfaceStyle;
  if (!image || cache.stale || !CGSizeEqualToSize(image.size, self.bounds.size) ||
      image.scale != scale || image.style != style)
    return NO;
  _drawnRevision = _revision;
  [self showImage:image row:row];
  return YES;
}

- (void)setNeedsLive:(BOOL)needsLive {
  if (_needsLive == needsLive) return;
  _needsLive = needsLive;
  if (needsLive) [self goLive];
  else [self invalidate];
}

- (void)goLive {
  _deferred = Deferred::None;
  [self returnRecognizers];
  UIView* row = _row;
  _shelved = false;
  _elements = nil;
  self.hidden = YES;
  self.layer.contents = nil;
  UIView* host = self.superview;
  if (row && host && row.superview == _shelf) [host insertSubview:row belowSubview:self];
}

- (void)invalidate {
  if (UIView* row = _row) rowCache(row, false).stale = YES;
  [self scheduleDraw];
}

- (void)scheduleDraw {
  ++_revision;
  if (_scheduled || _needsLive || !_row) return;
  _scheduled = true;
  enqueueDrawnRowDraw(self);
}

- (void)draw {
  _scheduled = false;
  UIView* row = _row;
  if (!row || _needsLive || _drawing || _drawnRevision == _revision || [self showCachedRow]) return;
  // shelved rows sit outside any window, so flush pending subview layout (e.g. UIProgressView fill) before capture.
  if (_shelved || !row.window) [row layoutIfNeeded];
  const CGRect bounds = self.bounds;
  const CGFloat scale = self.window.screen.scale ?: UIScreen.mainScreen.scale;
  const UIUserInterfaceStyle style = self.traitCollection.userInterfaceStyle;
  _shelf.overrideUserInterfaceStyle = style;
  if (PeachDrawnRowCache* cache = rowCache(row, false);
      cache && cache.preparing && cache.preparingGeneration == cache.generation &&
      CGSizeEqualToSize(cache.preparingSize, bounds.size) && cache.preparingScale == scale &&
      cache.preparingStyle == style)
    return;
  if (CGRectIsEmpty(bounds) || !viewsAreDrawable(row)) {
    [self dropToLive];
    return;
  }
  auto layer = std::make_shared<DrawnLayer>();
  // capture the row as it sits in the drawing's coordinates
  switch (capture(row.layer, *layer)) {
    case Capture::Unsupported: [self dropToLive]; return;
    // a text raster on its way invalidates the row again when it lands
    case Capture::Pending: return;
    case Capture::Drawn: break;
  }
  const uint64_t revision = _revision;
  _drawing = true;
  __weak PeachDrawnRowView* weakSelf = self;
  dispatch_async(drawQueue(), ^{
    PeachDrawnRowBitmap* image = drawBitmap(bounds.size, scale, style, *layer);
    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf show:image revision:revision row:row]; });
  });
}

- (void)show:(PeachDrawnRowBitmap*)image revision:(uint64_t)revision row:(UIView*)row {
  _drawing = false;
  if (row != _row || _needsLive) {
    if (_row && !_needsLive && _drawnRevision != _revision) [self scheduleDraw];
    return;
  }
  _drawnRevision = revision;
  PeachDrawnRowCache* cache = rowCache(row, true);
  ++cache.generation;
  cache.image = image;
  cache.stale = _revision != revision;
  [self showImage:image row:row];
  if (_revision != revision) [self invalidate];
}

- (void)showImage:(PeachDrawnRowBitmap*)image row:(UIView*)row {
  if (!_shelved && _touches) {
    _deferred = Deferred::Show;
    return;
  }
  _deferred = Deferred::None;
  {
    PeachDisableActionsScope noActions;
    self.layer.contentsScale = image.scale;
    self.layer.contents = image.surface;
    self.hidden = NO;
    if (!_shelved) {
      _shelved = true;
      [_shelf addSubview:row];
    }
    [self proxyRecognizersIn:row];
  }
  _elements = nil;
}

- (UIView*)proxyFor:(UIView*)source {
  if (PeachDrawnRowProxy* proxy = [_proxies objectForKey:source]) return proxy;
  UIView* parent = self;
  UIView* anchor = _shelf;
  for (UIView* ancestor = source.superview; ancestor && ancestor != _shelf; ancestor = ancestor.superview) {
    if (PeachDrawnRowProxy* proxy = [_proxies objectForKey:ancestor]) {
      parent = proxy;
      anchor = ancestor;
      break;
    }
  }
  PeachDrawnRowProxy* proxy = [[PeachDrawnRowProxy alloc] initWithFrame:[source convertRect:source.bounds toView:anchor]];
  proxy.source = source;
  [parent addSubview:proxy];
  // proxies are made on demand, so ones made earlier for views inside `source` move into its proxy
  for (UIView* sibling in parent.subviews.copy) {
    if (sibling == proxy || ![sibling isKindOfClass:PeachDrawnRowProxy.class]) continue;
    UIView* inner = ((PeachDrawnRowProxy*)sibling).source;
    if (![inner isDescendantOfView:source]) continue;
    [proxy addSubview:sibling];
    sibling.frame = [inner convertRect:inner.bounds toView:source];
  }
  [_proxies setObject:proxy forKey:source];
  return proxy;
}

// in tree order, so a proxy nests in the proxy of its nearest ancestor that has one
- (void)proxyRecognizersIn:(UIView*)view {
  if (view.gestureRecognizers.count || [_proxies objectForKey:view]) {
    PeachDrawnRowProxy* proxy = (PeachDrawnRowProxy*)[self proxyFor:view];
    UIView* anchor = proxy.superview == self ? _shelf : ((PeachDrawnRowProxy*)proxy.superview).source;
    const CGRect frame = [view convertRect:view.bounds toView:anchor];
    if (!CGRectEqualToRect(proxy.frame, frame)) proxy.frame = frame;
    for (UIGestureRecognizer* recognizer in view.gestureRecognizers.copy) {
      [view removeGestureRecognizer:recognizer];
      [proxy addGestureRecognizer:recognizer];
    }
  }
  for (UIView* subview in view.subviews) [self proxyRecognizersIn:subview];
}

- (void)returnRecognizers {
  for (UIView* source in _proxies.keyEnumerator.allObjects) {
    PeachDrawnRowProxy* proxy = [_proxies objectForKey:source];
    for (UIGestureRecognizer* recognizer in proxy.gestureRecognizers.copy) {
      [proxy removeGestureRecognizer:recognizer];
      [source addGestureRecognizer:recognizer];
    }
  }
  for (PeachDrawnRowProxy* proxy in _proxies.objectEnumerator.allObjects) [proxy removeFromSuperview];
  [_proxies removeAllObjects];
}

- (UIView*)touchedRow { return _shelved ? _row : nil; }

- (UIView*)hitTestShelvedAt:(CGPoint)point {
  UIView* row = _row;
  if (!_shelved || !row) return nil;
  return [row hitTest:[row convertPoint:point fromView:_shelf] withEvent:nil] ?: row;
}

- (UIView*)gestureViewFor:(UIView*)view {
  return _shelved ? [self proxyFor:view] : view;
}

static PeachDrawnRowElement* proxyElement(id source, id container, CGRect rect, PeachDrawnRowView* owner) {
  PeachDrawnRowElement* proxy = [[PeachDrawnRowElement alloc] initWithAccessibilityContainer:container];
  proxy.source = source;
  proxy.owner = owner;
  proxy.rect = rect;
  return proxy;
}

// mirrors what accessibility reads from the shelved views: elements, labelled groups and containers
static void collectElements(id element, id container, UIView* shelf, PeachDrawnRowView* owner, NSMutableArray* out) {
  CGRect rect;
  NSArray* children;
  if ([element isKindOfClass:UIView.class]) {
    UIView* view = element;
    if (view.hidden || view.alpha <= 0.01 || view.accessibilityElementsHidden) return;
    rect = [view convertRect:view.bounds toView:shelf];
    children = view.accessibilityElements ?: view.subviews;
  } else if ([element isKindOfClass:UIAccessibilityElement.class]) {
    UIAccessibilityElement* source = element;
    if (source.accessibilityElementsHidden || ![source.accessibilityContainer isKindOfClass:UIView.class]) return;
    rect = [(UIView*)source.accessibilityContainer convertRect:source.accessibilityFrameInContainerSpace toView:shelf];
    children = source.isAccessibilityElement ? nil : source.accessibilityElements;
  } else {
    return;
  }
  const BOOL isElement = [element isAccessibilityElement];
  const BOOL labelled = [element accessibilityLabel].length > 0;
  if (!isElement && !children.count && !labelled) return;
  if (!isElement && [element accessibilityContainerType] == UIAccessibilityContainerTypeNone && !labelled) {
    for (id child in children) collectElements(child, container, shelf, owner, out);
    return;
  }
  PeachDrawnRowElement* group = proxyElement(element, container, rect, owner);
  group.element = isElement;
  NSMutableArray* members = [NSMutableArray array];
  for (id child in children) collectElements(child, group, shelf, owner, members);
  group.children = members;
  [out addObject:group];
}

- (BOOL)isAccessibilityElement { return NO; }

- (NSArray*)accessibilityElements {
  UIView* row = _row;
  if (!_shelved || !row) return nil;
  if (!_elements) {
    NSMutableArray* elements = [NSMutableArray array];
    collectElements(row, self, _shelf, self, elements);
    _elements = elements;
  }
  return _elements;
}
@end

UIView* PeachDrawnRowTouchTarget(UIView* view) {
  if ([view isKindOfClass:PeachDrawnRowProxy.class]) return static_cast<PeachDrawnRowProxy*>(view).source ?: view;
  if ([view isKindOfClass:PeachDrawnRowView.class]) return [static_cast<PeachDrawnRowView*>(view) touchedRow] ?: view;
  return view;
}

UIView* PeachDrawnRowHitTarget(UIView* view, UIView* coordinateView, CGPoint point) {
  PeachDrawnRowView* drawn = nil;
  if ([view isKindOfClass:PeachDrawnRowView.class]) {
    drawn = static_cast<PeachDrawnRowView*>(view);
  } else if ([view isKindOfClass:PeachDrawnRowProxy.class]) {
    for (UIView* ancestor = view.superview; ancestor; ancestor = ancestor.superview) {
      if ([ancestor isKindOfClass:PeachDrawnRowView.class]) {
        drawn = static_cast<PeachDrawnRowView*>(ancestor);
        break;
      }
    }
  }
  if (!drawn) return view;
  return [drawn hitTestShelvedAt:[drawn convertPoint:point fromView:coordinateView]] ?: PeachDrawnRowTouchTarget(view);
}

bool PeachDrawnRowShows(UIView* view) {
  if (view.window) return true;
  for (UIView* ancestor = view.superview; ancestor; ancestor = ancestor.superview)
    if (PeachDrawnRowView* owner = PeachDrawnRowForShelf(ancestor)) return owner.window != nil;
  return false;
}

UIView* PeachDrawnRowGestureView(UIView* view) {
  if (!view || view.window) return view;
  for (UIView* ancestor = view.superview; ancestor; ancestor = ancestor.superview)
    if (PeachDrawnRowView* owner = PeachDrawnRowForShelf(ancestor)) return [owner gestureViewFor:view];
  return view;
}

PeachDrawnRowView* PeachDrawnRowForShelf(UIView* host) {
  return [host isKindOfClass:PeachDrawnRowShelf.class] ? static_cast<PeachDrawnRowShelf*>(host).owner : nil;
}

static void capturePreparedRow(UIView* row, PeachDrawnRowCache* cache);

struct DrawnRowWorkQueue {
  std::deque<__weak PeachDrawnRowView*> draws;
  std::deque<__weak UIView*> prepares;
  bool scheduled = false;
};

static DrawnRowWorkQueue& drawnRowWorkQueue() {
  static DrawnRowWorkQueue* queue = new DrawnRowWorkQueue();
  return *queue;
}

static void scheduleDrawnRowDrain(bool yielded);

static void drainDrawnRowQueue() {
  auto& q = drawnRowWorkQueue();
  // cap main-thread row capture per turn so scrolling stays inside the 120 Hz budget;
  // uncaptured rows remain visible live until their background raster completes.
  constexpr CFTimeInterval kBudgetSeconds = 0.002;
  const CFTimeInterval start = CACurrentMediaTime();
  bool didWork = false;
  while (!q.draws.empty()) {
    if (didWork && CACurrentMediaTime() - start >= kBudgetSeconds) break;
    PeachDrawnRowView* view = q.draws.front();
    q.draws.pop_front();
    if (!view) continue;
    [view draw];
    didWork = true;
  }
  while (!q.prepares.empty()) {
    if (didWork && CACurrentMediaTime() - start >= kBudgetSeconds) break;
    UIView* live = q.prepares.front();
    q.prepares.pop_front();
    if (!live) continue;
    PeachDrawnRowCache* current = rowCache(live, false);
    if (!current) continue;
    if (!current.owner && live.window) {
      capturePreparedRow(live, current);
      didWork = true;
    }
    current.prepareScheduled = NO;
  }
  // layout can enqueue more rows during capture. only this drain decides when to resume.
  q.scheduled = false;
  if (!q.draws.empty() || !q.prepares.empty()) scheduleDrawnRowDrain(true);
}

static void scheduleDrawnRowDrain(bool yielded) {
  auto& q = drawnRowWorkQueue();
  if (q.scheduled) return;
  q.scheduled = true;
  if (yielded) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      drainDrawnRowQueue();
    });
  } else {
    dispatch_async(dispatch_get_main_queue(), ^{ drainDrawnRowQueue(); });
  }
}

static void enqueueDrawnRowDraw(PeachDrawnRowView* view) {
  drawnRowWorkQueue().draws.push_back(view);
  scheduleDrawnRowDrain(false);
}

void PeachDrawnRowChanged(UIView* row) {
  PeachDrawnRowCache* cache = rowCache(row, false);
  if (!cache) return;
  ++cache.generation;
  cache.stale = YES;
  if (PeachDrawnRowView* owner = cache.owner) {
    [owner invalidate];
  } else if (cache.prepareScale > 0 && !cache.prepareScheduled && row.window) {
    PeachDrawnRowPrepare(row, cache.prepareScale);
  }
}

void PeachDrawnRowPrepare(UIView* row, CGFloat scale) {
  if (!row || scale <= 0) return;
  const CGSize size = row.bounds.size;
  PeachDrawnRowCache* cache = rowCache(row, true);
  cache.prepareScale = scale;
  if (cache.owner || cache.prepareScheduled) return;
  const UIUserInterfaceStyle style = row.traitCollection.userInterfaceStyle;
  if (cache.image && !cache.stale && CGSizeEqualToSize(cache.image.size, size) &&
      cache.image.scale == scale && cache.image.style == style)
    return;
  if (cache.preparing && cache.preparingGeneration == cache.generation &&
      CGSizeEqualToSize(cache.preparingSize, size) && cache.preparingScale == scale &&
      cache.preparingStyle == style)
    return;
  cache.prepareScheduled = YES;
  drawnRowWorkQueue().prepares.push_back(row);
  scheduleDrawnRowDrain(false);
}

static void capturePreparedRow(UIView* row, PeachDrawnRowCache* cache) {
  const CGSize size = row.bounds.size;
  if (size.width <= 0 || size.height <= 0) return;
  const CGFloat scale = cache.prepareScale;
  const UIUserInterfaceStyle style = row.traitCollection.userInterfaceStyle;
  [row layoutIfNeeded];
  if (!viewsAreDrawable(row)) return;
  auto layer = std::make_shared<DrawnLayer>();
  if (capture(row.layer, *layer) != Capture::Drawn) return;
  const uint64_t generation = cache.generation;
  cache.preparing = YES;
  cache.preparingGeneration = generation;
  cache.preparingSize = size;
  cache.preparingScale = scale;
  cache.preparingStyle = style;
  __weak UIView* weakRow = row;
  dispatch_async(drawQueue(), ^{
    PeachDrawnRowBitmap* image = drawBitmap(size, scale, style, *layer);
    dispatch_async(dispatch_get_main_queue(), ^{
      UIView* live = weakRow;
      if (!live) return;
      PeachDrawnRowCache* current = rowCache(live, false);
      if (!current) return;
      if (current.preparingGeneration == generation) current.preparing = NO;
      if (!image || current.generation != generation) return;
      current.image = image;
      current.stale = NO;
      [current.owner showCachedRow];
    });
  });
}

void PeachDrawnRowContentsChanged(CALayer* layer) {
  for (; layer; layer = layer.superlayer) {
    id delegate = layer.delegate;
    if (![delegate isKindOfClass:UIView.class]) continue;
    if (rowCache(delegate, false)) {
      PeachDrawnRowChanged(delegate);
      return;
    }
  }
}

CALayer* PeachDrawnRowShowing(CALayer* layer, CGRect* rect) {
  for (CALayer* ancestor = layer.superlayer; ancestor; ancestor = ancestor.superlayer) {
    PeachDrawnRowView* owner = PeachDrawnRowForShelf((UIView*)ancestor.delegate);
    if (!owner) continue;
    if (owner.hidden) return nil;
    // the shelf's frame matches the drawn view's, so shelf coordinates are the drawing's
    if (rect) *rect = [layer convertRect:*rect toLayer:ancestor];
    return owner.layer;
  }
  return nil;
}
