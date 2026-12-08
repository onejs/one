#import "PeachVector.h"
#include <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
#else
#import <UIKit/UIKit.h>
#endif
#include "../../native/core/vector/picture.h"
#include "../../native/core/vector/vector.h"
#include "../../native/paint/css_clip.h"
#include "../../native/paint/mask_luminance.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"
#import <objc/runtime.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>
#include <unordered_map>
#include <vector>

namespace {
#if TARGET_OS_OSX
using VectorImage = NSImage;
void drawImage(CGContextRef ctx, VectorImage* image, CGRect rect) {
  [NSGraphicsContext saveGraphicsState];
  NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:ctx flipped:YES];
  [image drawInRect:rect fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
    fraction:1 respectFlipped:YES hints:nil];
  [NSGraphicsContext restoreGraphicsState];
}
#else
using VectorImage = UIImage;
void drawImage(CGContextRef ctx, VectorImage* image, CGRect rect) {
  UIGraphicsPushContext(ctx);
  [image drawInRect:rect];
  UIGraphicsPopContext();
}
#endif

template<class Draw>
bool drawSkia(CGContextRef ctx, CGRect box, Draw draw) {
  const CGRect visible = CGRectIntersection(box, CGContextGetClipBoundingBox(ctx));
  if (CGRectIsEmpty(visible)) return false;
  const auto transform = CGContextGetCTM(ctx);
  const double sx = std::hypot(transform.a, transform.b), sy = std::hypot(transform.c, transform.d);
  const double width = std::ceil(visible.size.width * sx), height = std::ceil(visible.size.height * sy);
  if (!(width > 0 && height > 0 && width * height <= 16 * 1024 * 1024)) return false;
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef bitmap = CGBitmapContextCreate(nullptr, size_t(width), size_t(height), 8, 0, space,
                                                  kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(space);
  if (!bitmap) return false;
  const auto info = SkImageInfo::Make(int(width), int(height), kRGBA_8888_SkColorType,
                                      kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
  auto surface = SkSurfaces::WrapPixels(info, CGBitmapContextGetData(bitmap),
                                        CGBitmapContextGetBytesPerRow(bitmap));
  bool painted = false;
  if (surface) {
    auto* canvas = surface->getCanvas();
    canvas->clear(SK_ColorTRANSPARENT);
    canvas->scale(width / visible.size.width, height / visible.size.height);
    canvas->translate(-visible.origin.x, -visible.origin.y);
    painted = draw(canvas);
    surface.reset();
  }
  CGImageRef image = painted ? CGBitmapContextCreateImage(bitmap) : nullptr;
  CGContextRelease(bitmap);
  if (!image) return false;
#if TARGET_OS_OSX
  VectorImage* bitmapImage = [[VectorImage alloc] initWithCGImage:image size:NSZeroSize];
#else
  VectorImage* bitmapImage = [VectorImage imageWithCGImage:image];
#endif
  drawImage(ctx, bitmapImage, visible);
  CGImageRelease(image);
  return true;
}

bool hasFilter(const double* words, size_t count) {
  for (size_t at = 0; at < count;) {
    const int op = int(words[at]);
    const size_t size = size_t(words[at + 1]);
    const double* a = words + at + 2;
    if (op == PEACH_VECTOR_SAVE && size > 7) return true;
    if (op == PEACH_VECTOR_MASK) {
      const size_t target = size_t(a[7]);
      if (hasFilter(a + 8, target) || hasFilter(a + 8 + target, size - 8 - target))
        return true;
    }
    at += size + 2;
  }
  return false;
}

struct Brush {
  const double* data = nullptr;
  int op = PEACH_VECTOR_SOLID;
};
void paint(CGContextRef ctx, CGPathRef path, Brush brush, bool evenOdd, const double* stroke, size_t count, double opacity) {
  if (!brush.data || CGPathIsEmpty(path)) return;
  CGContextSaveGState(ctx);
  CGContextSetAlpha(ctx, opacity);
  CGContextAddPath(ctx, path);
  if (stroke) {
    CGContextSetLineWidth(ctx, stroke[0]);
    CGContextSetLineCap(ctx, static_cast<CGLineCap>(int(stroke[1])));
    CGContextSetLineJoin(ctx, static_cast<CGLineJoin>(int(stroke[2])));
    CGContextSetMiterLimit(ctx, stroke[3]);
    CGContextSetLineDash(ctx, stroke[5], count > 6 ? stroke + 6 : nullptr, count - 6);
  }
  const double* a = brush.data;
  if (brush.op == PEACH_VECTOR_SOLID) {
    if (stroke) {
      CGContextSetRGBStrokeColor(ctx, a[0], a[1], a[2], a[3]);
      CGContextStrokePath(ctx);
    } else {
      CGContextSetRGBFillColor(ctx, a[0], a[1], a[2], a[3]);
      if (evenOdd) CGContextEOFillPath(ctx); else CGContextFillPath(ctx);
    }
  } else {
    if (stroke) CGContextReplacePathWithStrokedPath(ctx);
    if (evenOdd && !stroke) CGContextEOClip(ctx); else CGContextClip(ctx);
    const CGRect box = CGPathGetPathBoundingBox(path);
    if (!a[0]) {
      CGContextTranslateCTM(ctx, box.origin.x, box.origin.y);
      CGContextScaleCTM(ctx, box.size.width, box.size.height);
    }
    const bool radial = brush.op == PEACH_VECTOR_RADIAL;
    const double* m = a + (radial ? 7 : 5);
    CGContextConcatCTM(ctx, CGAffineTransformMake(m[0], m[1], m[2], m[3], m[4], m[5]));
    const size_t stops = size_t(m[6]);
    std::vector<CGFloat> colors(stops * 4), offsets(stops);
    for (size_t i = 0; i < stops; ++i) {
      const double* stop = m + 7 + i * 5;
      offsets[i] = stop[0];
      for (int c = 0; c < 4; ++c) colors[i * 4 + c] = stop[1 + c];
    }
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGGradientRef gradient = CGGradientCreateWithColorComponents(space, colors.data(), offsets.data(), stops);
    const auto start = CGPointMake(a[1], a[2]), end = CGPointMake(a[3], a[4]);
    const CGGradientDrawingOptions options = kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation;
    if (radial) CGContextDrawRadialGradient(ctx, gradient, start, a[5], end, a[6], options);
    else CGContextDrawLinearGradient(ctx, gradient, start, end, options);
    CGGradientRelease(gradient); CGColorSpaceRelease(space);
  }
  CGContextRestoreGState(ctx);
}

void drawCommands(CGContextRef ctx, const double* words, size_t count, CGRect* bounds = nullptr) {
  const auto toStart = bounds ? CGAffineTransformInvert(CGContextGetCTM(ctx)) : CGAffineTransformIdentity;
  const auto include = [&](CGRect rect) {
    if (bounds) {
      const auto relative = CGAffineTransformConcat(CGContextGetCTM(ctx), toStart);
      *bounds = CGRectUnion(*bounds, CGRectApplyAffineTransform(rect, relative));
    }
  };
  CGMutablePathRef path = CGPathCreateMutable();
  Brush brush;
  std::vector<bool> groups;
  for (size_t at = 0; at < count;) {
    const int op = int(words[at]);
    const size_t n = size_t(words[at + 1]);
    const double* a = words + at + 2;
    switch (op) {
      case PEACH_VECTOR_SAVE: {
        CGContextSaveGState(ctx);
        CGContextConcatCTM(ctx, CGAffineTransformMake(a[1], a[2], a[3], a[4], a[5], a[6]));
        groups.push_back(a[0] < 1);
        if (groups.back()) { CGContextSetAlpha(ctx, a[0]); CGContextBeginTransparencyLayer(ctx, nullptr); }
        break;
      }
      case PEACH_VECTOR_RESTORE:
        if (groups.back()) CGContextEndTransparencyLayer(ctx);
        groups.pop_back(); CGContextRestoreGState(ctx); break;
      case PEACH_VECTOR_BEGIN: CGPathRelease(path); path = CGPathCreateMutable(); break;
      case PEACH_VECTOR_MOVE: CGPathMoveToPoint(path, nullptr, a[0], a[1]); break;
      case PEACH_VECTOR_LINE: CGPathAddLineToPoint(path, nullptr, a[0], a[1]); break;
      case PEACH_VECTOR_CUBIC: CGPathAddCurveToPoint(path, nullptr, a[0], a[1], a[2], a[3], a[4], a[5]); break;
      case PEACH_VECTOR_QUAD: CGPathAddQuadCurveToPoint(path, nullptr, a[0], a[1], a[2], a[3]); break;
      case PEACH_VECTOR_CLOSE: CGPathCloseSubpath(path); break;
      case PEACH_VECTOR_SOLID:
      case PEACH_VECTOR_LINEAR:
      case PEACH_VECTOR_RADIAL: brush = {a, op}; break;
      case PEACH_VECTOR_FILL:
        if (bounds) include(CGPathGetPathBoundingBox(path));
        paint(ctx, path, brush, a[0], nullptr, 0, a[1]);
        break;
      case PEACH_VECTOR_STROKE:
        if (a[0] > 0) {
          if (bounds) include(CGPathGetPathBoundingBox(path));
          paint(ctx, path, brush, false, a, n, a[4]);
        }
        break;
      case PEACH_VECTOR_IMAGE: {
        const auto bytes = peach_vector::unpackBytes(a + 7, size_t(a[6]));
        VectorImage* image = [[VectorImage alloc] initWithData:[NSData dataWithBytes:bytes.data() length:bytes.size()]];
        if (!image || !image.size.width || !image.size.height) break;
        const auto box = peach_vector::imageBox(a, image.size.width, image.size.height);
        include(CGRectMake(a[0], a[1], a[2], a[3]));
        CGContextSaveGState(ctx);
        CGContextClipToRect(ctx, CGRectMake(a[0], a[1], a[2], a[3]));
        drawImage(ctx, image, CGRectMake(box.x, box.y, box.width, box.height));
        CGContextRestoreGState(ctx);
        break;
      }
      case PEACH_VECTOR_SHADER: {
        const auto box = CGRectMake(a[0], a[1], a[2], a[3]);
        if (drawSkia(ctx, box, [&](SkCanvas* canvas) { return peachDrawVectorShader(canvas, a); }))
          include(box);
        break;
      }
      case PEACH_VECTOR_MASK: {
        const size_t targetWords = size_t(a[7]);
        const double* target = a + 8;
        if (a[1] == peach_vector::kBasicShapeRegion) {
          CGContextSaveGState(ctx);
          if (const auto clip = peachVectorBasicClip(a)) {
            CGContextBeginPath(ctx);
            peach_paint::css_clip::visitPath(*clip, [&](SkPath::Verb verb, const SkPoint* p) {
              switch (verb) {
                case SkPath::kMove_Verb: CGContextMoveToPoint(ctx, p[0].x(), p[0].y()); break;
                case SkPath::kLine_Verb: CGContextAddLineToPoint(ctx, p[0].x(), p[0].y()); break;
                case SkPath::kQuad_Verb: CGContextAddQuadCurveToPoint(ctx, p[0].x(), p[0].y(), p[1].x(), p[1].y()); break;
                case SkPath::kCubic_Verb: CGContextAddCurveToPoint(ctx, p[0].x(), p[0].y(), p[1].x(), p[1].y(), p[2].x(), p[2].y()); break;
                case SkPath::kClose_Verb: CGContextClosePath(ctx); break;
                default: break;
              }
            });
            if (clip->isEmpty()) CGContextClipToRect(ctx, CGRectZero);
            else if (clip->getFillType() == SkPathFillType::kEvenOdd) CGContextEOClip(ctx);
            else CGContextClip(ctx);
          }
          CGRect targetBounds = CGRectNull;
          drawCommands(ctx, target, targetWords, bounds ? &targetBounds : nullptr);
          CGContextRestoreGState(ctx);
          if (bounds && !CGRectIsNull(targetBounds)) include(targetBounds);
          break;
        }
        const bool needsBounds = bounds || a[1] == peach_vector::kObjectRegion || a[2];
        CGContextBeginTransparencyLayer(ctx, nullptr);
        CGRect targetBounds = CGRectNull;
        drawCommands(ctx, target, targetWords, needsBounds ? &targetBounds : nullptr);
        const CGRect clip = CGContextGetClipBoundingBox(ctx);
        const CGRect device = CGRectIntegral(CGContextConvertRectToDeviceSpace(ctx, clip));
        const double width = device.size.width, height = device.size.height;
        CGContextRef bitmap = nullptr;
        if (width > 0 && height > 0 && width * height <= 16 * 1024 * 1024) {
          CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
          bitmap = CGBitmapContextCreate(nullptr, size_t(width), size_t(height), 8, 0, space,
                                         kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
          CGColorSpaceRelease(space);
        }
        if (bitmap) {
          const auto transform = CGContextGetCTM(ctx);
          CGContextTranslateCTM(bitmap, -device.origin.x, -device.origin.y);
          CGContextConcatCTM(bitmap, transform);
          const CGRect geometry = CGRectIsNull(targetBounds) ? CGRectZero : targetBounds;
          if (a[1] != peach_vector::kUnboundedRegion) {
            const auto box = peach_vector::maskBox(a, {
              geometry.origin.x, geometry.origin.y, geometry.size.width, geometry.size.height,
            });
            CGContextClipToRect(bitmap, CGRectMake(box.x, box.y, box.width, box.height));
          }
          const double* maskWords = target + targetWords;
          if (a[2] == double(peach_vector::kTransformedObjectContent)) {
            CGContextConcatCTM(bitmap, CGAffineTransformMake(maskWords[0], maskWords[1], maskWords[2],
                maskWords[3], maskWords[4], maskWords[5]));
            maskWords += 6;
          }
          if (a[2]) {
            CGContextTranslateCTM(bitmap, geometry.origin.x, geometry.origin.y);
            CGContextScaleCTM(bitmap, geometry.size.width, geometry.size.height);
          }
          drawCommands(bitmap, maskWords, a + n - maskWords);
          if (!a[0]) {
            const auto rows = CGBitmapContextGetBytesPerRow(bitmap);
            auto* pixels = static_cast<uint8_t*>(CGBitmapContextGetData(bitmap));
            for (size_t y = 0; y < size_t(height); ++y) {
              auto* pixel = pixels + y * rows;
              for (size_t x = 0; x < size_t(width); ++x, pixel += 4) {
                pixel[3] = std::lround(peach_paint::maskLuminance(pixel[0], pixel[1], pixel[2]));
                pixel[0] = pixel[1] = pixel[2] = 0;
              }
            }
          }
          CGImageRef mask = CGBitmapContextCreateImage(bitmap);
          CGContextRelease(bitmap);
          if (mask) {
            CGContextSaveGState(ctx);
            CGContextConcatCTM(ctx, CGAffineTransformInvert(transform));
            CGContextSetBlendMode(ctx, kCGBlendModeDestinationIn);
            CGContextDrawImage(ctx, device, mask);
            CGContextRestoreGState(ctx);
            CGImageRelease(mask);
          } else {
            CGContextClearRect(ctx, clip);
          }
        } else {
          CGContextClearRect(ctx, clip);
        }
        CGContextEndTransparencyLayer(ctx);
        if (bounds && !CGRectIsNull(targetBounds)) include(targetBounds);
        break;
      }
    }
    at += 2 + n;
  }
  CGPathRelease(path);
}
}

void peachVectorDraw(CGContextRef ctx, const double* words, size_t count, CGSize size) {
  if (count < 8 || size.width <= 0 || size.height <= 0) return;
  const auto box = CGRectMake(0, 0, size.width, size.height);
  if (hasFilter(words + 8, count - 8) && drawSkia(ctx, box, [&](SkCanvas* canvas) {
    peachDrawVector(canvas, words, count, size.width, size.height);
    return true;
  })) return;
  CGContextSaveGState(ctx);
  CGContextClipToRect(ctx, box);
  const auto frame = peach_vector::viewport(words, size.width, size.height);
  CGContextTranslateCTM(ctx, frame.x, frame.y); CGContextScaleCTM(ctx, frame.width, frame.height);
  drawCommands(ctx, words + 8, count - 8);
  CGContextRestoreGState(ctx);
}

@interface PeachVectorLayer : CALayer {
@public
  std::vector<double> record;
  uint64_t revision;
}
@end
@implementation PeachVectorLayer
- (void)drawInContext:(CGContextRef)context {
  peachVectorDraw(context, record.data(), record.size(), self.bounds.size);
}
@end

#if !TARGET_OS_OSX
namespace {
constexpr size_t kVectorCacheMaxEntries = 256;
constexpr size_t kVectorCacheMaxEdge = 128;
constexpr size_t kVectorCacheMaxBytes = 64 * 1024;

struct VectorCacheKey {
  uint64_t hash = 0;
  size_t pw = 0;
  size_t ph = 0;
  double logicalW = 0;
  double logicalH = 0;
  std::vector<uint8_t> bytes;
  bool matches(uint64_t h, size_t w, size_t he, double lw, double lh, const uint8_t* data, size_t len) const {
    return hash == h && pw == w && ph == he && logicalW == lw && logicalH == lh &&
           bytes.size() == len && (len == 0 || std::memcmp(bytes.data(), data, len) == 0);
  }
};

struct VectorCacheEntry {
  VectorCacheKey key;
  CGImageRef image = nullptr;
  VectorCacheEntry() = default;
  VectorCacheEntry(VectorCacheKey k, CGImageRef img) : key(std::move(k)), image(img) {}
  VectorCacheEntry(VectorCacheEntry&& other) noexcept
      : key(std::move(other.key)), image(other.image) {
    other.image = nullptr;
  }
  VectorCacheEntry& operator=(VectorCacheEntry&& other) noexcept {
    if (this != &other) {
      if (image) CGImageRelease(image);
      key = std::move(other.key);
      image = other.image;
      other.image = nullptr;
    }
    return *this;
  }
  VectorCacheEntry(const VectorCacheEntry&) = delete;
  VectorCacheEntry& operator=(const VectorCacheEntry&) = delete;
  ~VectorCacheEntry() {
    if (image) CGImageRelease(image);
  }
};

uint64_t hashVectorRecord(const uint8_t* bytes, size_t length, size_t pw, size_t ph, double lw, double lh) {
  uint64_t h = 14695981039346656037ULL;
  auto mix = [&](uint64_t v) {
    h ^= v;
    h *= 1099511628211ULL;
  };
  uint64_t lwBits = 0, lhBits = 0;
  std::memcpy(&lwBits, &lw, sizeof(lwBits));
  std::memcpy(&lhBits, &lh, sizeof(lhBits));
  mix(pw);
  mix(ph);
  mix(lwBits);
  mix(lhBits);
  mix(length);
  for (size_t i = 0; i < length; ++i) {
    h ^= bytes[i];
    h *= 1099511628211ULL;
  }
  return h;
}

using VectorCacheList = std::list<VectorCacheEntry>;
struct VectorImageCache {
  VectorCacheList lru;
  std::unordered_map<uint64_t, std::vector<VectorCacheList::iterator>> index;

  void clear() {
    index.clear();
    lru.clear();
  }

  CGImageRef getOrRender(const uint8_t* bytes, size_t length, CGSize size, size_t pw, size_t ph) {
    const double lw = double(size.width);
    const double lh = double(size.height);
    const uint64_t h = hashVectorRecord(bytes, length, pw, ph, lw, lh);
    if (auto bucket = index.find(h); bucket != index.end()) {
      for (auto it : bucket->second) {
        if (it->key.matches(h, pw, ph, lw, lh, bytes, length)) {
          lru.splice(lru.end(), lru, it);
          return it->image;
        }
      }
    }
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(
        nullptr, pw, ph, 8, 0, space,
        uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Host));
    CGColorSpaceRelease(space);
    if (!ctx) return nullptr;
    CGContextTranslateCTM(ctx, 0, double(ph));
    CGContextScaleCTM(ctx, double(pw) / size.width, -(double(ph) / size.height));
    peachVectorDraw(ctx, reinterpret_cast<const double*>(bytes), length / sizeof(double), size);
    CGImageRef image = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    if (!image) return nullptr;

    if (lru.size() >= kVectorCacheMaxEntries) {
      auto oldest = lru.begin();
      if (auto bucket = index.find(oldest->key.hash); bucket != index.end()) {
        auto& vec = bucket->second;
        vec.erase(std::remove(vec.begin(), vec.end(), oldest), vec.end());
        if (vec.empty()) index.erase(bucket);
      }
      lru.erase(oldest);
    }
    VectorCacheKey key{h, pw, ph, lw, lh, std::vector<uint8_t>(bytes, bytes + length)};
    lru.emplace_back(std::move(key), image);
    auto inserted = std::prev(lru.end());
    index[h].push_back(inserted);
    return inserted->image;
  }
};

VectorImageCache& sharedVectorImageCache() {
  static VectorImageCache* cache = nullptr;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    cache = new VectorImageCache();
    [NSNotificationCenter.defaultCenter
        addObserverForName:UIApplicationDidReceiveMemoryWarningNotification
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(__unused NSNotification* note) {
                  cache->clear();
                }];
  });
  return *cache;
}

NSDictionary<NSString*, id<CAAction>>* vectorLayerNoActions() {
  static NSDictionary<NSString*, id<CAAction>>* actions = nil;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    actions = @{@"bounds": NSNull.null, @"position": NSNull.null, @"contents": NSNull.null};
  });
  return actions;
}
}  // namespace

@interface PeachVectorCacheState : NSObject {
@public
  uint64_t revision;
  size_t pw;
  size_t ph;
  CGSize logicalSize;
  BOOL directContents;
  CALayer* imageLayer;
}
@end
@implementation PeachVectorCacheState
@end
#endif

void peachVectorShow(CALayer* parent, peach_core* core, peach_node node, CGSize size, CGFloat scale) {
  static char key;
  PeachVectorLayer* layer = objc_getAssociatedObject(parent, &key);
  const uint8_t* bytes = nullptr; size_t length = 0; uint64_t revision = 0;
  if (peach_vector_read(core, node, &bytes, &length, &revision) != PEACH_OK) return;
#if !TARGET_OS_OSX
  static char cacheKey;
  PeachVectorCacheState* state = objc_getAssociatedObject(parent, &cacheKey);
  if (!length || size.width <= 0 || size.height <= 0 || scale <= 0) {
    if (state) {
      if (state->directContents) {
        parent.contents = nil;
        state->directContents = NO;
      }
      if (state->imageLayer) {
        [state->imageLayer removeFromSuperlayer];
        state->imageLayer = nil;
      }
      state->revision = 0;
      state->pw = 0;
      state->ph = 0;
      state->logicalSize = CGSizeZero;
    }
    if (layer) {
      [layer removeFromSuperlayer];
      objc_setAssociatedObject(parent, &key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return;
  }
  const size_t pw = std::max<size_t>(1, size_t(std::lround(size.width * scale)));
  const size_t ph = std::max<size_t>(1, size_t(std::lround(size.height * scale)));
  if (length <= kVectorCacheMaxBytes && pw <= kVectorCacheMaxEdge && ph <= kVectorCacheMaxEdge) {
    if (layer) {
      [layer removeFromSuperlayer];
      objc_setAssociatedObject(parent, &key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      layer = nil;
    }
    NSArray<CALayer*>* subs = parent.sublayers;
    const BOOL canUseDirect =
        subs.count == 0 ||
        (state && state->imageLayer && subs.count == 1 && subs.firstObject == state->imageLayer);
    if (state && state->revision == revision && state->pw == pw && state->ph == ph &&
        CGSizeEqualToSize(state->logicalSize, size) && state->directContents == canUseDirect) {
      if (canUseDirect && parent.contents != nil) {
        if (parent.contentsScale != scale) parent.contentsScale = scale;
        return;
      }
      if (!canUseDirect && state->imageLayer && state->imageLayer.superlayer == parent &&
          state->imageLayer.contents != nil) {
        const CGRect target = CGRectMake(0, 0, size.width, size.height);
        if (!CGRectEqualToRect(state->imageLayer.frame, target)) state->imageLayer.frame = target;
        if (state->imageLayer.contentsScale != scale) state->imageLayer.contentsScale = scale;
        return;
      }
    }
    if (CGImageRef image = sharedVectorImageCache().getOrRender(bytes, length, size, pw, ph)) {
      if (!state) {
        state = [PeachVectorCacheState new];
        objc_setAssociatedObject(parent, &cacheKey, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      }
      if (canUseDirect) {
        if (state->imageLayer) {
          [state->imageLayer removeFromSuperlayer];
          state->imageLayer = nil;
        }
        parent.contents = (__bridge id)image;
        parent.contentsScale = scale;
        parent.contentsGravity = kCAGravityResize;
        state->directContents = YES;
      } else {
        if (state->directContents) {
          parent.contents = nil;
          state->directContents = NO;
        }
        if (!state->imageLayer) {
          state->imageLayer = [CALayer layer];
          state->imageLayer.actions = vectorLayerNoActions();
          state->imageLayer.contentsGravity = kCAGravityResize;
        }
        if (state->imageLayer.superlayer != parent) [parent addSublayer:state->imageLayer];
        state->imageLayer.frame = CGRectMake(0, 0, size.width, size.height);
        state->imageLayer.contentsScale = scale;
        state->imageLayer.contents = (__bridge id)image;
      }
      state->revision = revision;
      state->pw = pw;
      state->ph = ph;
      state->logicalSize = size;
      return;
    }
  } else if (state) {
    if (state->directContents) {
      parent.contents = nil;
      state->directContents = NO;
    }
    if (state->imageLayer) {
      [state->imageLayer removeFromSuperlayer];
      state->imageLayer = nil;
    }
    state->revision = 0;
    state->pw = 0;
    state->ph = 0;
    state->logicalSize = CGSizeZero;
  }
#endif
  if (!layer && !length) return;
  if (!layer) {
    layer = [PeachVectorLayer layer];
    layer.actions = @{@"bounds": NSNull.null, @"position": NSNull.null, @"contents": NSNull.null};
    [parent addSublayer:layer];
    objc_setAssociatedObject(parent, &key, layer, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  const BOOL changed = layer->revision != revision || !CGSizeEqualToSize(layer.bounds.size, size) || layer.contentsScale != scale;
  if (layer->revision != revision) {
    layer->record.resize(length / sizeof(double));
    if (length) std::memcpy(layer->record.data(), bytes, length);
    layer->revision = revision;
  }
  layer.frame = CGRectMake(0, 0, size.width, size.height);
  layer.contentsScale = scale;
  if (changed) [layer setNeedsDisplay];
}
