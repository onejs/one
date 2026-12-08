#pragma once

#include "../paint/svg_images.h"
#include "../../native/paint/css_mask.h"
#include "../../native/paint/border_image.h"
#include <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkPixmap.h"

inline void PeachApplyImageSampling(CALayer* layer, bool nearest) {
  NSString* filter = nearest ? kCAFilterNearest : kCAFilterLinear;
  layer.minificationFilter = filter;
  layer.magnificationFilter = filter;
}

inline sk_sp<SkImage> PeachSkRasterImage(CGImageRef source) {
  if (!source) return {};
  const auto info = SkImageInfo::Make(CGImageGetWidth(source), CGImageGetHeight(source),
      kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
  auto data = SkData::MakeUninitialized(info.computeMinByteSize());
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  const CGBitmapInfo format = kCGImageAlphaPremultipliedLast | CGBitmapInfo(kCGBitmapByteOrder32Big);
  CGContextRef context = data && space ? CGBitmapContextCreate(data->writable_data(),
      info.width(), info.height(), 8, info.minRowBytes(), space, format) : nullptr;
  if (space) CGColorSpaceRelease(space);
  if (!context) return {};
  CGContextSetBlendMode(context, kCGBlendModeCopy);
  CGContextDrawImage(context, CGRectMake(0, 0, info.width(), info.height()), source);
  CGContextRelease(context);
  return SkImages::RasterFromData(info, std::move(data), info.minRowBytes());
}

inline CGImageRef PeachRasterCGImage(const sk_sp<SkImage>& image) {
  SkPixmap pixels;
  if (!image || !image->peekPixels(&pixels)) return nullptr;
  CGDataProviderRef provider = CGDataProviderCreateWithData(
      image.get(), pixels.addr(), pixels.computeByteSize(),
      [](void* owner, const void*, size_t) { static_cast<SkImage*>(owner)->unref(); });
  if (!provider) return nullptr;
  image->ref();
  CGColorSpaceRef colorSpace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  const CGBitmapInfo format = kCGImageAlphaPremultipliedLast | CGBitmapInfo(kCGBitmapByteOrder32Big);
  CGImageRef output = CGImageCreate(pixels.width(), pixels.height(), 8, 32, pixels.rowBytes(),
                                   colorSpace, format, provider, nullptr, false, kCGRenderingIntentDefault);
  CGColorSpaceRelease(colorSpace);
  CGDataProviderRelease(provider);
  return output;
}

inline CGImageRef PeachSvgCGImage(peach_core* core, peach_resource id, CGSize viewport, double scale) {
  return PeachRasterCGImage(peach_core_impl::painterSvgRaster(core, id,
      SkSize::Make(viewport.width, viewport.height), scale));
}

inline CGImageRef PeachBorderImageCGImage(int slot) {
  const auto image = peach_paint::cssBorderImagePosition(slot);
  if (image == peach_paint::cssBorderImages.end() || image->slot != slot) return nullptr;
  return PeachRasterCGImage(image->image);
}

inline CALayer* PeachRasterBackgroundLayer(CGRect bounds, int slot, CGFloat scale, bool dark) {
  CALayer* layer = [CALayer layer];
  layer.frame = bounds;
  layer.contentsScale = scale;
  if (CGImageRef image = PeachRasterCGImage(peach_paint::rasterCssBackground(slot, scale, dark))) {
    layer.contents = (__bridge id)image;
    CGImageRelease(image);
  }
  return layer;
}

inline void PeachApplyBorderAreaMask(CALayer* layer, CGSize size, int slot, CGFloat scale,
                                    bool text, sk_sp<SkImage>& raster) {
  if (!raster) raster = peach_paint::rasterCssBorderArea(slot, scale, text);
  CALayer* mask = layer.mask ?: [CALayer layer];
  mask.frame = (CGRect){CGPointZero, size};
  CGImageRef pixels = PeachRasterCGImage(raster);
  mask.contents = (__bridge id)pixels;
  if (pixels) CGImageRelease(pixels);
  layer.mask = mask;
}
