#import "PeachLayerStyle.h"
#import "PeachHitTest.h"
#import "PeachImage.h"
#import "PeachGPU.h"
#import "../mount/PeachBorderDash.h"
#import "../mount/PeachBoxShadow.h"
#import "../mount/PeachLayerRadii.h"
#import "../mount/PeachGradient.h"
#import "../mount/PeachProjectedClip.h"
#import "../mount/PeachOutline.h"
#import "../mount/PeachRasterImage.h"
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#include "../../native/jobs.h"
#include "../../native/paint/css_backdrop.h"
#include "../../native/paint/css_mask.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkPicture.h"
#include "include/core/SkSerialProcs.h"
#include "include/core/SkSurface.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>
#include <span>
#include <unordered_map>
using namespace peach_composite;

BOOL PeachApplyCssBackdrop(CALayer* layer, peach_core* core, int slot, CGRect screenPixels,
                           peach_paint::CssBackdropCache& cache) {
  const auto rect = SkRect::MakeXYWH(screenPixels.origin.x, screenPixels.origin.y,
                                    screenPixels.size.width, screenPixels.size.height);
  const auto previous = cache.filtered;
  const auto captured = peach_paint::renderCssBackdrop(core, slot, rect.roundOut(), cache);
  if (!captured) return NO;
  layer.contentsRect = CGRectMake(0, 0, screenPixels.size.width / (captured->width() * cache.reduction),
                                  screenPixels.size.height / (captured->height() * cache.reduction));
  if (captured == previous && layer.contents) return YES;
  CGImageRef image = PeachRasterCGImage(captured);
  if (!image) return NO;
  layer.contents = (__bridge id)image;
  CGImageRelease(image);
  return YES;
}

@interface PeachCssFilterLayer : CALayer {
@public
  std::array<double, 2> sourceRevision;
  CGSize sourceSize;
  CGFloat sourceScale;
  BOOL current;
}
@end
@implementation PeachCssFilterLayer
@end
static char cssForegroundKey;

@interface PeachCssFilterRaster : NSObject {
@public
  sk_sp<SkImage> image;
}
@end
@implementation PeachCssFilterRaster
@end

static bool currentCssForeground(PeachCssFilterLayer* effect, const std::array<double, 2>& revision,
                                 CGFloat scale, CGSize size) {
  return effect && effect->current && effect->sourceRevision == revision &&
      effect->sourceScale == scale && CGSizeEqualToSize(effect->sourceSize, size);
}

BOOL PeachHasCurrentCssForeground(CALayer* layer, peach_core* core, int slot, CGFloat scale, CGSize size) {
  return currentCssForeground(objc_getAssociatedObject(layer, &cssForegroundKey),
                              peach_paint::cssForegroundRevision(core, slot), scale, size);
}

static bool showCssForeground(PeachCssFilterLayer* effect, const sk_sp<SkImage>& raster,
                              const SkIRect& pixels, CGFloat scale) {
  CGImageRef image = raster ? PeachRasterCGImage(raster) : nullptr;
  if (!image) return false;
  effect.frame = CGRectMake(pixels.x() / scale, pixels.y() / scale, pixels.width() / scale, pixels.height() / scale);
  effect.contentsScale = scale;
  effect.contents = (__bridge id)image;
  CGImageRelease(image);
  return true;
}

static sk_sp<SkImage> rasterFirstCssForeground(peach_paint::CssForegroundSource& source) {
  const SkImageInfo info = source.info();
  const size_t byteSize = info.computeMinByteSize();
  constexpr int lanes = 4;
  if (info.width() < 512 || byteSize < 256 * 1024) return source.raster();
  const auto picture = source.recordBox();
  if (!picture) return source.raster();
  static constexpr size_t cacheLimit = 4 * 1024 * 1024;
  static NSCache<NSData*, PeachCssFilterRaster*>* cache = [] {
    auto* result = [NSCache<NSData*, PeachCssFilterRaster*> new];
    result.totalCostLimit = cacheLimit;
    return result;
  }();
  NSData* key = nil;
  if (byteSize <= cacheLimit) {
    // the picture records the paint independently of the mounted node.
    bool hasImage = false;
    SkSerialProcs procs;
    procs.fImageCtx = &hasImage;
    procs.fImageProc = [](SkImage*, void* context) -> SkSerialReturnType {
      *static_cast<bool*>(context) = true;
      return SkData::MakeEmpty();
    };
    const auto paint = picture->serialize(&procs);
    const int dimensions[] = {info.width(), info.height()};
    if (!hasImage && paint && sizeof(dimensions) + paint->size() <= cacheLimit - byteSize) {
      auto* data = [NSMutableData dataWithBytes:dimensions length:sizeof(dimensions)];
      [data appendBytes:paint->data() length:paint->size()];
      key = data;
      if (PeachCssFilterRaster* cached = [cache objectForKey:key]) return cached->image;
    }
  }
  SkBitmap pixels;
  if (!pixels.tryAllocPixels(info)) return source.raster();
  const size_t stride = pixels.rowBytes();
  auto* buffer = static_cast<uint32_t*>(pixels.getPixels());
  std::array<bool, lanes> drawn{};
  // each raster surface owns disjoint pixel columns in the final image.
  peach_jobs::parallel_for(lanes, 1, [&](size_t first, size_t last) {
    for (size_t index = first; index < last; ++index) {
      const int left = info.width() * index / lanes;
      const int right = info.width() * (index + 1) / lanes;
      if (const auto tile = SkSurfaces::WrapPixels(info.makeWH(right - left, info.height()), buffer + left, stride)) {
        auto* canvas = tile->getCanvas();
        canvas->translate(-left, 0);
        canvas->drawPicture(picture);
        drawn[index] = true;
      }
    }
  });
  if (!std::ranges::all_of(drawn, [](bool valid) { return valid; })) return source.raster();
  pixels.setImmutable();
  auto image = pixels.asImage();
  if (image && key) {
    auto* entry = [PeachCssFilterRaster new];
    entry->image = image;
    [cache setObject:entry forKey:key cost:byteSize + key.length];
  }
  return image ? std::move(image) : source.raster();
}

BOOL PeachApplyCssForeground(CALayer* layer, peach_core* core, int slot, CGFloat scale, PeachGPU* gpu,
                             void (^retry)(void)) {
  PeachCssFilterLayer* effect = objc_getAssociatedObject(layer, &cssForegroundKey);
  if (slot < 0 && !effect) return NO;
  const CGSize size = layer.bounds.size;
  const auto revision = slot >= 0 ? peach_paint::cssForegroundRevision(core, slot) : std::array<double, 2>{};
  if (slot >= 0 && currentCssForeground(effect, revision, scale, size)) return YES;
  peach_paint::CssForegroundSource source;
  if (slot >= 0 && peach_paint::cssForegroundSource(core, slot, source)) {
    if (retry) [gpu prepareCssForeground];
    auto update = PeachCssForegroundRequest::Unavailable;
    const bool attach = !effect;
    if (effect && retry) {
      __weak PeachCssFilterLayer* target = effect;
      const SkIRect pixels = source.pixels;
      update = [gpu queueCssForeground:source complete:^(sk_sp<SkImage> image) {
        PeachCssFilterLayer* live = target;
        if (!live.superlayer) return;
        if (!showCssForeground(live, image, pixels, scale)) {
          live->current = NO;
          retry();
        }
      }];
    }
    if (update == PeachCssForegroundRequest::Busy) {
      retry();
      return YES;
    }
    if (attach) effect = [PeachCssFilterLayer layer];
    // the first mount needs complete pixels in the same UIKit transaction.
    if (update == PeachCssForegroundRequest::Queued || showCssForeground(effect,
        attach ? rasterFirstCssForeground(source) : source.raster(), source.pixels, scale)) {
      effect->sourceRevision = revision;
      effect->sourceSize = size;
      effect->sourceScale = scale;
      effect->current = YES;
      if (attach) {
        [layer addSublayer:effect];
        objc_setAssociatedObject(layer, &cssForegroundKey, effect, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      }
      return YES;
    }
  }
  if (effect) {
    [effect removeFromSuperlayer];
    objc_setAssociatedObject(layer, &cssForegroundKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  return NO;
}

@interface PeachCssFilterCover : CALayer
@property(nonatomic) CALayer* previousMask;
@end
@implementation PeachCssFilterCover
@end

void PeachCoverCssFilteredLayer(CALayer* layer, BOOL covered) {
  PeachCssFilterCover* cover = [layer.mask isKindOfClass:PeachCssFilterCover.class]
    ? static_cast<PeachCssFilterCover*>(layer.mask) : nil;
  if (covered && !cover) {
    cover = [PeachCssFilterCover layer];
    cover.previousMask = layer.mask;
    layer.mask = cover;
  } else if (!covered && cover) {
    layer.mask = cover.previousMask;
  }
}

@interface PeachLayerPaint : NSObject {
@public
  std::vector<double> values;
  std::array<double, 8> radii;
  std::optional<peach_paint::css_corner::Curvatures> curves;
  bool cssRadii;
  std::array<double, 4> scrollBorder;
  CGSize size;
  BOOL clips;
  BOOL continuous;
  CGFloat scale;
  UIBezierPath* shape;
  UIBezierPath* backgroundText;
  std::vector<NSUInteger> decorationEnds;
  BOOL groupsBackdrop;
  int rasterSlot;
  peach_paint::CssMaskRaster rasterMask;
  UIBezierPath* ancestorClip;
  NSMutableArray<CALayer*>* decorations;
}
@end
@implementation PeachLayerPaint
@end

static char paintKey;

bool PeachUpdateLayerFill(CALayer* layer, const std::vector<double>& paint, CGFloat scale) {
  PeachLayerPaint* state = objc_getAssociatedObject(layer, &paintKey);
  if (!state || state->groupsBackdrop || state->scale != scale ||
      !CGSizeEqualToSize(state->size, layer.bounds.size) || state->values.size() != paint.size()) return false;

  auto& previous = state->values;
  auto values = std::span(paint);
  if (values.size() >= 2 && values[0] == kPaintCornerRadiiItem) {
    if ((values[1] != 8 && values[1] != 12) || values[1] + 2 > values.size()) return false;
    const size_t cornerSize = 2 + size_t(values[1]);
    if (!std::equal(values.begin(), values.begin() + cornerSize, previous.begin())) return false;
    values = values.subspan(cornerSize);
  }
  if (values.size() != 6 || values[0] != kPaintFillItem || values[1] != 4 ||
      !std::equal(values.begin(), values.begin() + 2, previous.end() - 6)) return false;
  const auto rgba = values.subspan(2);
  if (std::ranges::equal(rgba, std::span(previous).last(4))) return true;
  UIColor* color = [UIColor colorWithRed:rgba[0] green:rgba[1] blue:rgba[2] alpha:rgba[3]];
  if (CAShapeLayer* fill = static_cast<CAShapeLayer*>(state->decorations.firstObject))
    fill.fillColor = color.CGColor;
  else layer.backgroundColor = color.CGColor;
  std::ranges::copy(rgba, previous.end() - 4);
  return true;
}

static void intersectLayerMask(CALayer* layer, CALayer* mask) {
  CALayer* previous = layer.mask;
  layer.mask = nil;
  CALayer* last = mask;
  while (last.mask) last = last.mask;
  last.mask = previous;
  layer.mask = mask;
}

static bool sameCssMasks(const std::vector<double>& a, const std::vector<double>& b) {
  const auto next = [](const std::vector<double>& words, size_t at) {
    for (; at < words.size(); at += 2 + size_t(words[at + 1])) {
      const int kind = int(words[at]);
      if (kind == kPaintClipPathItem || kind == kPaintGradientMaskItem ||
          kind == kPaintImageMaskItem || kind == kPaintRasterMaskItem) break;
    }
    return at;
  };
  for (size_t i = next(a, 0), j = next(b, 0);;) {
    if (i == a.size() || j == b.size()) return i == a.size() && j == b.size();
    if (a[i] != b[j] || a[i + 1] != b[j + 1]) return false;
    const size_t length = 2 + size_t(a[i + 1]);
    const size_t end = a[i] == double(kPaintRasterMaskItem) ? 3 : length;
    if (!std::equal(a.data() + i + 2, a.data() + i + end, b.data() + j + 2)) return false;
    i = next(a, i + length);
    j = next(b, j + length);
  }
}

void PeachResetLayerStyle(CALayer* layer) {
  PeachApplyCssForeground(layer, nullptr, -1, 0, nil, nullptr);
  if (PeachLayerPaint* state = objc_getAssociatedObject(layer, &paintKey)) {
    for (CALayer* decoration in state->decorations) [decoration removeFromSuperlayer];
    objc_setAssociatedObject(layer, &paintKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  if (layer.mask) layer.mask = nil;
  if (layer.masksToBounds) layer.masksToBounds = NO;
  if (!layer.doubleSided) layer.doubleSided = YES;
  if (layer.cornerRadius != 0) layer.cornerRadius = 0;
  if (layer.cornerCurve != kCACornerCurveCircular) layer.cornerCurve = kCACornerCurveCircular;
  if (layer.backgroundColor) layer.backgroundColor = nil;
  if (layer.borderWidth != 0) layer.borderWidth = 0;
  if (layer.borderColor) layer.borderColor = nil;
  if (layer.shadowColor) layer.shadowColor = nil;
  if (!CGSizeEqualToSize(layer.shadowOffset, CGSizeMake(0, -3))) layer.shadowOffset = CGSizeMake(0, -3);
  if (layer.shadowRadius != 3) layer.shadowRadius = 3;
  if (layer.shadowOpacity != 0) layer.shadowOpacity = 0;
  if (layer.shadowPath) layer.shadowPath = nil;
}

static UIBezierPath* cornerPath(CGRect rect, const std::array<CGSize, 4>& authored) {
  auto radii = authored;
  CGFloat factor = 1;
  const CGFloat widths[] = {radii[0].width + radii[1].width, radii[3].width + radii[2].width};
  const CGFloat heights[] = {radii[0].height + radii[3].height, radii[1].height + radii[2].height};
  for (CGFloat width : widths) if (width > rect.size.width && width > 0) factor = MIN(factor, rect.size.width / width);
  for (CGFloat height : heights) if (height > rect.size.height && height > 0) factor = MIN(factor, rect.size.height / height);
  for (auto& radius : radii) { radius.width *= factor; radius.height *= factor; }
  const CGFloat left = CGRectGetMinX(rect), top = CGRectGetMinY(rect), right = CGRectGetMaxX(rect), bottom = CGRectGetMaxY(rect);
  const CGPoint centers[] = {{left + radii[0].width, top + radii[0].height}, {right - radii[1].width, top + radii[1].height},
    {right - radii[2].width, bottom - radii[2].height}, {left + radii[3].width, bottom - radii[3].height}};
  CGMutablePathRef path = CGPathCreateMutable();
  CGPathMoveToPoint(path, nullptr, left + radii[0].width, top);
  for (int step = 1; step <= 4; ++step) {
    const int corner = step % 4;
    const auto radius = radii[corner];
    const CGPoint center = centers[corner];
    if (radius.width > 0 && radius.height > 0) {
      const CGAffineTransform transform = CGAffineTransformMake(radius.width, 0, 0, radius.height, center.x, center.y);
      CGPathAddArc(path, &transform, 0, 0, 1, (step - 2) * M_PI_2, (step - 1) * M_PI_2, false);
    } else {
      const CGPoint point = {corner == 0 || corner == 3 ? left : right, corner < 2 ? top : bottom};
      CGPathAddLineToPoint(path, nullptr, point.x, point.y);
    }
  }
  CGPathCloseSubpath(path);
  UIBezierPath* result = [UIBezierPath bezierPathWithCGPath:path];
  CGPathRelease(path);
  return result;
}

namespace {
struct RoundedMaskKey {
  double values[8];

  static double canonical(double x) { return x == 0.0 ? 0.0 : x; }

  static RoundedMaskKey make(CGSize pixels, CGFloat scale, CGFloat radius, CGRect shape) {
    return {{
      canonical(pixels.width), canonical(pixels.height), canonical(scale), canonical(radius),
      canonical(shape.origin.x), canonical(shape.origin.y), canonical(shape.size.width), canonical(shape.size.height),
    }};
  }

  bool operator==(const RoundedMaskKey& other) const {
    return std::memcmp(values, other.values, sizeof(values)) == 0;
  }
};

struct RoundedMaskKeyHash {
  size_t operator()(const RoundedMaskKey& key) const noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (double value : key.values) {
      uint64_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      h ^= bits;
      h *= 1099511628211ULL;
    }
    return size_t(h ^ (h >> 33));
  }
};

struct RoundedMaskCache {
  static constexpr size_t kLimit = 4 * 1024 * 1024;
  struct Entry {
    RoundedMaskKey key;
    UIImage* image;
    size_t cost;
  };
  std::list<Entry> lru;
  std::unordered_map<RoundedMaskKey, std::list<Entry>::iterator, RoundedMaskKeyHash> map;
  size_t totalCost = 0;

  UIImage* get(const RoundedMaskKey& key) {
    const auto it = map.find(key);
    if (it == map.end()) return nil;
    if (it->second != lru.begin()) lru.splice(lru.begin(), lru, it->second);
    return it->second->image;
  }

  void put(const RoundedMaskKey& key, UIImage* image, size_t cost) {
    if (!image || cost > kLimit) return;
    if (const auto it = map.find(key); it != map.end()) {
      totalCost -= it->second->cost;
      lru.erase(it->second);
      map.erase(it);
    }
    while (!lru.empty() && totalCost + cost > kLimit) {
      totalCost -= lru.back().cost;
      map.erase(lru.back().key);
      lru.pop_back();
    }
    lru.push_front(Entry{key, image, cost});
    map.emplace(key, lru.begin());
    totalCost += cost;
  }

  void clear() {
    map.clear();
    lru.clear();
    totalCost = 0;
  }
};

RoundedMaskCache& roundedMaskCache() {
  static RoundedMaskCache* cache = [] {
    auto* instance = new RoundedMaskCache();
    [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidReceiveMemoryWarningNotification
                                                    object:nil
                                                     queue:NSOperationQueue.mainQueue
                                                usingBlock:^(NSNotification*) { instance->clear(); }];
    return instance;
  }();
  return *cache;
}
}  // namespace

@interface PeachViewportMask : CALayer {
@public
  BOOL _hasRoundedKey;
  RoundedMaskKey _roundedKey;
}
@property(nonatomic, strong) UIBezierPath* contour;
@end

@implementation PeachViewportMask
@end

// where the box that owns a clip starts in the clip's own coordinates.
static CGPoint viewportOrigin(CALayer* viewport) {
  const CGPoint origin = viewport.bounds.origin, frame = viewport.frame.origin;
  return {origin.x - frame.x, origin.y - frame.y};
}

// keep one stretchable texel between the corners, including the fractional far-edge coverage.
static PeachViewportMask* roundedViewportMask(CALayer* viewport, CGPoint origin, CGRect bounds, CGRect padding,
                                              CGFloat radius, CGFloat scale) {
  const CGFloat left = ceil((CGRectGetMinX(padding) + radius) * scale) + 1;
  const CGFloat top = ceil((CGRectGetMinY(padding) + radius) * scale) + 1;
  const CGFloat right = ceil((bounds.size.width - CGRectGetMaxX(padding) + radius) * scale) + 1;
  const CGFloat bottom = ceil((bounds.size.height - CGRectGetMaxY(padding) + radius) * scale) + 1;
  const CGFloat width = bounds.size.width * scale, height = bounds.size.height * scale;
  const CGFloat stretchX = MAX(0, floor(width) - left - right - 1);
  const CGFloat stretchY = MAX(0, floor(height) - top - bottom - 1);
  const CGSize pixels = {ceil(width) - stretchX, ceil(height) - stretchY};
  CGRect shape = padding;
  shape.size.width -= stretchX / scale;
  shape.size.height -= stretchY / scale;

  if (pixels.width * pixels.height > RoundedMaskCache::kLimit / 4) return nil;
  const RoundedMaskKey key = RoundedMaskKey::make(pixels, scale, radius, shape);
  PeachViewportMask* mask = [viewport.mask isKindOfClass:PeachViewportMask.class]
      ? (PeachViewportMask*)viewport.mask : [PeachViewportMask layer];
  const CGRect frame = {origin, {ceil(width) / scale, ceil(height) / scale}};
  const CGRect contentsCenter = CGRectMake(
      stretchX ? left / pixels.width : 0, stretchY ? top / pixels.height : 0,
      stretchX ? 1 / pixels.width : 1, stretchY ? 1 / pixels.height : 1);
  if (!mask->_hasRoundedKey || !(mask->_roundedKey == key) || !mask.contents) {
    auto& cache = roundedMaskCache();
    UIImage* image = cache.get(key);
    if (!image) {
      UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat defaultFormat];
      format.opaque = NO;
      format.scale = scale;
      const CGSize size = {pixels.width / scale, pixels.height / scale};
      UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
      image = [renderer imageWithActions:^(UIGraphicsImageRendererContext* r) {
        CGPathRef path = CGPathCreateWithRoundedRect(shape, radius, radius, nullptr);
        CGContextAddPath(r.CGContext, path);
        CGPathRelease(path);
        CGContextFillPath(r.CGContext);
      }];
      cache.put(key, image, CGImageGetBytesPerRow(image.CGImage) * CGImageGetHeight(image.CGImage));
    }
    mask.contents = (__bridge id)image.CGImage;
    mask->_hasRoundedKey = YES;
    mask->_roundedKey = key;
  }
  if (!CGRectEqualToRect(mask.frame, frame)) mask.frame = frame;
  if (mask.contentsScale != scale) mask.contentsScale = scale;
  if (!CGRectEqualToRect(mask.contentsCenter, contentsCenter)) mask.contentsCenter = contentsCenter;
  return mask;
}

// a projected contour or a shadow cutout can extend beyond its owner's frame.
static PeachViewportMask* pathCoverage(CALayer* existing, CGPathRef path, CGRect box, CGPoint origin,
                                       CGFloat scale, BOOL evenOdd) {
  const CGFloat x = floor(CGRectGetMinX(box) * scale), y = floor(CGRectGetMinY(box) * scale);
  const CGFloat width = ceil(CGRectGetMaxX(box) * scale) - x, height = ceil(CGRectGetMaxY(box) * scale) - y;
  if (CGRectIsEmpty(box) || width <= 0 || height <= 0 || width * height > 256 * 256 || MAX(width, height) > 8192) return nil;
  PeachViewportMask* mask = [existing isKindOfClass:PeachViewportMask.class]
      ? (PeachViewportMask*)existing : [PeachViewportMask layer];
  const CGSize size = {width / scale, height / scale};
  if (mask->_hasRoundedKey || !CGSizeEqualToSize(mask.bounds.size, size) || mask.contentsScale != scale || !mask.contour ||
      mask.contour.usesEvenOddFillRule != evenOdd || !CGPathEqualToPath(mask.contour.CGPath, path)) {
    UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat defaultFormat];
    format.scale = scale;
    format.opaque = NO;
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
    UIImage* image = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
      CGContextRef cg = context.CGContext;
      CGContextTranslateCTM(cg, -x / scale, -y / scale);
      CGContextAddPath(cg, path);
      CGContextDrawPath(cg, evenOdd ? kCGPathEOFill : kCGPathFill);
    }];
    mask->_hasRoundedKey = NO;
    mask.contents = (__bridge id)image.CGImage;
    mask.contentsScale = scale;
    mask.contour = [UIBezierPath bezierPathWithCGPath:path];
    mask.contour.usesEvenOddFillRule = evenOdd;
  }
  const CGRect frame = {{origin.x + x / scale, origin.y + y / scale}, size};
  if (!CGRectEqualToRect(mask.frame, frame)) mask.frame = frame;
  return mask;
}

void PeachSetIosProjectedPath(CALayer* host, CGPathRef path) {
  const CGRect box = {CGPointZero, host.bounds.size};
  CALayer* mask = pathCoverage(host.mask, path, box, host.bounds.origin, host.contentsScale, NO);
  if (!mask) PeachSetProjectedPath(host, path);
  else if (host.mask != mask) host.mask = mask;
}

BOOL PeachCSSViewportContainsPoint(UIView* viewport, CGPoint point) {
  CALayer* mask = viewport.layer.mask;
  if (!mask) {
    const CGFloat radius = viewport.layer.cornerRadius;
    if (radius <= 0) return YES;
    const CGRect box = viewport.bounds;
    const bool left = point.x < CGRectGetMidX(box), top = point.y < CGRectGetMidY(box);
    const CACornerMask corner = top ? (left ? kCALayerMinXMinYCorner : kCALayerMaxXMinYCorner)
                                    : (left ? kCALayerMinXMaxYCorner : kCALayerMaxXMaxYCorner);
    if (!(viewport.layer.maskedCorners & corner)) return YES;
    const CGFloat x = left ? CGRectGetMinX(box) + radius - point.x : point.x - CGRectGetMaxX(box) + radius;
    const CGFloat y = top ? CGRectGetMinY(box) + radius - point.y : point.y - CGRectGetMaxY(box) + radius;
    return x <= 0 || y <= 0 || hypot(x, y) <= radius;
  }
  CGPathRef path = [mask isKindOfClass:PeachViewportMask.class]
      ? ((PeachViewportMask*)mask).contour.CGPath : ((CAShapeLayer*)mask).path;
  const CGPoint origin = viewportOrigin(viewport.layer);
  return path && CGPathContainsPoint(path, nullptr, CGPointMake(point.x - origin.x, point.y - origin.y), false);
}

// the color of every painted side when they are solid and share one.
static const double* solidBorderColor(const double* v) {
  const double* color = nullptr;
  for (int side = 0; side < 4 && v[20] == 0; ++side) {
    if (v[side] <= 0) continue;
    const double* own = v + 4 + side * 4;
    if (color && !std::equal(own, own + 4, color)) return nullptr;
    color = own;
  }
  return color;
}

// opaque sides around square corners, on whole pixels: plain rectangles paint them exactly.
static bool straightBorder(const double* v, CGRect bounds, const std::array<CGSize, 4>& corners, CGFloat scale) {
  const auto whole = [](double pixels) { return std::fabs(pixels - std::round(pixels)) < 1e-3; };
  const double* color = solidBorderColor(v);
  return color && color[3] == 1 && whole(bounds.size.width * scale) && whole(bounds.size.height * scale) &&
      std::all_of(v, v + 4, whole) &&
      v[0] + v[2] <= bounds.size.height * scale && v[1] + v[3] <= bounds.size.width * scale &&
      std::none_of(corners.begin(), corners.end(), [](CGSize corner) { return corner.width > 0 && corner.height > 0; });
}

// a border face occupies only a strip. keep its fractional coverage on the original pixel grid.
static CALayer* paintedBorderFace(UIBezierPath* edge, UIBezierPath* ring, CGColorRef color, CGFloat scale) {
  const CGRect box = CGPathGetPathBoundingBox(edge.CGPath);
  const CGFloat x = floor(CGRectGetMinX(box) * scale), y = floor(CGRectGetMinY(box) * scale);
  const CGFloat width = ceil(CGRectGetMaxX(box) * scale) - x;
  const CGFloat height = ceil(CGRectGetMaxY(box) * scale) - y;
  if (width <= 0 || height <= 0 || width * height > 1024 * 1024 || MAX(width, height) > 8192) return nil;
  UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat defaultFormat];
  format.opaque = NO;
  format.scale = scale;
  const CGSize size = {width / scale, height / scale};
  UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
  UIImage* image = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
    CGContextRef cg = context.CGContext;
    CGContextTranslateCTM(cg, -x / scale, -y / scale);
    CGContextAddPath(cg, ring.CGPath);
    CGContextEOClip(cg);
    CGContextSetFillColorWithColor(cg, color);
    CGContextAddPath(cg, edge.CGPath);
    CGContextFillPath(cg);
  }];
  CALayer* face = [CALayer layer];
  face.frame = CGRectMake(x / scale, y / scale, CGImageGetWidth(image.CGImage) / scale,
      CGImageGetHeight(image.CGImage) / scale);
  face.contentsScale = scale;
  face.contents = (__bridge id)image.CGImage;
  return face;
}

static UIBezierPath* paintClipPath(const double* v, int count, CGFloat scale) {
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
  UIBezierPath* result = [UIBezierPath bezierPathWithCGPath:path];
  result.usesEvenOddFillRule = v[0] != 0;
  CGPathRelease(path);
  return result;
}

void PeachApplyLayerStyle(CALayer* layer, const LayerModel& model, CGFloat scale, PeachImage* images,
                          UIBezierPath* ancestorClip, BOOL groupsBackdrop, CALayer* scrollClip,
                          const double* scrollBorder) {
  PeachLayerPaint* state = objc_getAssociatedObject(layer, &paintKey);
  const auto& paint = *model.paint;
  const auto* fields = model.fields;
  if (!state && model.kind == kBackingLayer && !ancestorClip && !scrollClip && !groupsBackdrop &&
      (paint.empty() || (paint.size() == 4 && paint.front() == kPaintTextItem)) &&
      fields[kRadius] <= 0 && fields[kCornerRadii] <= 0 && fields[kCornerRadii + 1] <= 0 &&
      fields[kCornerRadii + 2] <= 0 && !fields[kContinuous] &&
      !layer.mask && !layer.masksToBounds && !layer.cornerRadius && !layer.backgroundColor &&
      !layer.borderWidth && !layer.shadowOpacity && !layer.shadowPath) return;
  const auto [cssRadii, curves] = PeachLayerCssCorners(model, scale);
  std::array<double, 8> radii;
  if (cssRadii) radii = *cssRadii;
  else for (size_t i = 0; i < 4; ++i) {
    const double radius = model.fields[i == 0 ? kRadius : kCornerRadii + i - 1];
    radii[2 * i] = radii[2 * i + 1] = std::max(0.0, radius / scale);
  }
  const BOOL clips = model.kind == kGroupLayer && !scrollClip;
  const BOOL clipsScroll = model.kind == kGroupLayer && scrollClip;
  std::array<double, 4> scrollWidths{};
  if (clipsScroll) std::copy_n(scrollBorder, 4, scrollWidths.begin());
  const BOOL scrollHasShape = clipsScroll && !CGRectIsEmpty(layer.bounds);
  std::optional<PeachLayerRounding> scrollRounding;
  if (scrollHasShape && !curves) {
    const CGSize padding = PeachPaddingBox((CGRect){CGPointZero, layer.bounds.size}, scrollWidths.data()).size;
    std::array<CGSize, 4> inner;
    for (int corner = 0; corner < 4; ++corner)
      inner[corner] = CGSizeMake(std::max(0.0, radii[2 * corner] - scrollWidths[corner == 0 || corner == 3 ? 3 : 1]),
                                 std::max(0.0, radii[2 * corner + 1] - scrollWidths[corner < 2 ? 0 : 2]));
    if (CGSizeEqualToSize(padding, scrollClip.bounds.size)) scrollRounding = PeachCircularRounding(padding, inner);
  }
  const BOOL scrollClipsToBounds = scrollRounding.has_value();
  const BOOL scrollNeedsMask = scrollHasShape && !scrollClipsToBounds;
  const BOOL continuous = model.fields[kContinuous] != 0;
  const BOOL sameGeometry = state && state->radii == radii && state->curves == curves &&
      state->cssRadii == bool(cssRadii) && state->scale == scale &&
      CGSizeEqualToSize(state->size, layer.bounds.size);
  const BOOL sameGrouping = state && state->groupsBackdrop == groupsBackdrop;
  const BOOL sameClip = state && state->clips == clips && state->continuous == continuous &&
      (state->ancestorClip == ancestorClip ||
       (state->ancestorClip && ancestorClip && CGPathEqualToPath(state->ancestorClip.CGPath, ancestorClip.CGPath)));
  const BOOL sameScroll = !scrollClip || (state && state->scrollBorder == scrollWidths &&
      scrollClip.masksToBounds == scrollClipsToBounds && bool(scrollClip.mask) == scrollNeedsMask &&
      state->continuous == continuous);
  const BOOL samePaint = state && state->values == *model.paint;
  int rasterSlot = samePaint ? state->rasterSlot : -1;
  if (!samePaint)
    for (size_t at = 0; at < model.paint->size(); at += 2 + size_t((*model.paint)[at + 1]))
      if ((*model.paint)[at] == double(kPaintRasterMaskItem)) {
        rasterSlot = int((*model.paint)[at + 2]);
        break;
      }
  if (!state) {
    state = [PeachLayerPaint new];
    objc_setAssociatedObject(layer, &paintKey, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  state->rasterSlot = rasterSlot;
  BOOL rasterChanged = NO;
  if (rasterSlot >= 0 && [images preparePaintRasterImages:rasterSlot background:NO])
    rasterChanged = peach_paint::rasterCssMask(rasterSlot, scale, state->rasterMask);
  else if (state->rasterMask.scale) {
    state->rasterMask = {};
    rasterChanged = YES;
  }
  if (sameGeometry && sameClip && sameGrouping && sameScroll && samePaint && !rasterChanged) return;
  state->ancestorClip = ancestorClip;
  state->radii = radii; state->size = layer.bounds.size; state->scale = scale;
  state->curves = curves;
  state->cssRadii = bool(cssRadii);
  state->clips = clips; state->continuous = continuous;
  state->scrollBorder = scrollWidths;
  NSArray<CALayer*>* priorLayers = state->decorations;
  NSMutableArray<CALayer*>* decorations = [NSMutableArray arrayWithCapacity:priorLayers.count];
  std::vector<NSUInteger> ends;
  state->groupsBackdrop = groupsBackdrop;
  const BOOL uniform = !curves &&
      std::all_of(radii.begin() + 1, radii.end(), [&](double radius) { return radius == radii[0]; });
  std::array<CGSize, 4> corners;
  for (int corner = 0; corner < 4; ++corner) corners[corner] = CGSizeMake(radii[2 * corner], radii[2 * corner + 1]);
  const CGRect bounds = CGRectMake(0, 0, layer.bounds.size.width, layer.bounds.size.height);
  const auto contour = [&](CGRect rect, const std::array<CGSize, 4>& radii) {
    if (!curves) return cornerPath(rect, radii);
    CGPathRef path = PeachCssCornerPath(PeachCssBox(rect, radii, *curves));
    UIBezierPath* bezier = [UIBezierPath bezierPathWithCGPath:path];
    CGPathRelease(path);
    return bezier;
  };
  if (!sameGeometry) state->shape = nil;
  const auto shape = [&]() -> UIBezierPath* {
    if (!state->shape) state->shape = contour(bounds, corners);
    return state->shape;
  };
  const auto backgroundPath = [&](CGRect rect, const std::array<CGSize, 4>& radii) {
    return curves ? PeachInsetCssCornerPath(bounds, rect, corners, *curves)
                  : CGPathCreateCopy(cornerPath(rect, radii).CGPath);
  };
  if (scrollClip && (!sameGeometry || !sameScroll)) {
    // a mask layer redraws everything under it offscreen on each frame the content scrolls.
    scrollClip.masksToBounds = scrollClipsToBounds;
    PeachSetLayerRounding(scrollClip, scrollRounding.value_or(PeachLayerRounding{}),
        continuous && uniform ? kCACornerCurveContinuous : kCACornerCurveCircular);
    if (scrollNeedsMask) {
      const CGPoint scrollOrigin = viewportOrigin(scrollClip);
      const double insets[] = {scrollWidths[0] / bounds.size.height, scrollWidths[1] / bounds.size.width,
        scrollWidths[2] / bounds.size.height, scrollWidths[3] / bounds.size.width};
      CGPathRef path = PeachBackgroundPath(bounds, corners, insets, backgroundPath);
      PeachViewportMask* coverage = nil;
      const CGFloat border = scrollWidths[0];
      if (uniform && radii[0] > border && !CGRectIsEmpty(CGRectInset(bounds, border, border)) &&
          std::all_of(scrollWidths.begin() + 1, scrollWidths.end(), [border](double w) { return w == border; })) {
        const CGRect padding = CGRectInset(bounds, border, border);
        const CGFloat radius = std::min(CGFloat(radii[0] - border),
            std::min(padding.size.width, padding.size.height) / 2);
        coverage = roundedViewportMask(scrollClip, scrollOrigin, bounds, padding, radius, scale);
      }
      if (coverage) {
        coverage.contour = [UIBezierPath bezierPathWithCGPath:path];
        if (scrollClip.mask != coverage) scrollClip.mask = coverage;
      } else {
        CAShapeLayer* mask = [scrollClip.mask isKindOfClass:CAShapeLayer.class]
            ? (CAShapeLayer*)scrollClip.mask : [CAShapeLayer layer];
        mask.frame = {scrollOrigin, bounds.size};
        mask.path = path;
        if (scrollClip.mask != mask) scrollClip.mask = mask;
      }
      CGPathRelease(path);
    } else if (scrollClip.mask) {
      scrollClip.mask = nil;
    }
  }
  const BOOL rebuildMask = !sameGeometry || !sameClip || rasterChanged ||
      (!samePaint && !sameCssMasks(state->values, *model.paint));
  if (!sameGeometry || !sameClip) {
    layer.masksToBounds = clips;
    layer.cornerRadius = uniform ? std::min(radii[0], std::min(bounds.size.width, bounds.size.height) / 2) : 0;
    layer.cornerCurve = continuous ? kCACornerCurveContinuous : kCACornerCurveCircular;
  }
  if (rebuildMask) {
    layer.mask = nil;
    if (!uniform && clips) { CAShapeLayer* mask = [CAShapeLayer layer]; mask.path = shape().CGPath; layer.mask = mask; }
    if (ancestorClip) {
      CAShapeLayer* mask = [CAShapeLayer layer];
      mask.path = ancestorClip.CGPath;
      mask.mask = layer.mask;
      layer.mask = mask;
    }
  }
  const auto gradientCoverage = [scale](CALayer* host, CGRect box, CGFloat radius) {
    return roundedViewportMask(host, host.bounds.origin, box, box, radius, scale);
  };
  CALayer* gradientMask = nil;
  BOOL nativeFill = NO, nativeBorder = NO, nativeShadow = NO;
  size_t priorAt = 0, record = 0;
  NSUInteger first = 0;
  std::array<CGFloat, 4> shadowWidths{};
  BOOL resolvedShadowWidths = NO, sameShadowBounds = YES;
  UIBezierPath* backgroundText = nil;
  int borderAreaSlot = -1;
  std::array<sk_sp<SkImage>, 2> borderAreaRasters;
  for (size_t at = 0; at < model.paint->size();) {
    const auto* v = model.paint->data() + at + 2;
    const int rawKind = int((*model.paint)[at]), count = int((*model.paint)[at + 1]);
    const int kind = rawKind & kPaintKindMask;
    const BOOL area = (rawKind & kPaintBorderAreaClipped) != 0;
    const auto layerPath = [&](CGRect rect, const std::array<CGSize, 4>& radii) {
      return area ? CGPathCreateWithRect(rect, nullptr) : backgroundPath(rect, radii);
    };
    const BOOL glyphs = (rawKind & kPaintGlyphClipped) != 0;
    const auto& prior = state->values;
    const double* old = nullptr;
    const NSUInteger last = record < state->decorationEnds.size() ? state->decorationEnds[record] : first;
    if (priorAt < prior.size()) {
      const int priorCount = int(prior[priorAt + 1]);
      if (prior[priorAt] == rawKind && priorCount == count) old = prior.data() + priorAt + 2;
      priorAt += 2 + priorCount;
    }
    const auto retained = [&](NSUInteger offset) -> CALayer* {
      CALayer* decoration = first + offset < last ? priorLayers[first + offset] : nil;
      return glyphs || area ? decoration.sublayers.firstObject : decoration;
    };
    const BOOL sameValue = old && std::equal(v, v + count, old);
    if (kind == kPaintBoxShadowItem && v[8] && !resolvedShadowWidths) {
      shadowWidths = PeachBoxShadowBorderWidths(*model.paint, kPaintBorderItem, scale);
      sameShadowBounds = shadowWidths == PeachBoxShadowBorderWidths(prior, kPaintBorderItem, scale);
      resolvedShadowWidths = YES;
    }
    const BOOL insetShadowChanged = kind == kPaintBoxShadowItem && v[8] && !sameShadowBounds;
    const BOOL reuse = sameGeometry && sameValue && (kind != kPaintFillItem || sameGrouping) &&
        !insetShadowChanged && last > first;
    if (reuse) {
      for (NSUInteger previous = first; previous < last; ++previous) [decorations addObject:priorLayers[previous]];
    } else if (kind == kPaintBackgroundTextClipItem) {
      backgroundText = sameValue && sameGeometry ? state->backgroundText : paintClipPath(v, count, scale);
    } else if (kind == kPaintBorderAreaMaskItem) {
      borderAreaSlot = int(v[0]);
    } else if (kind == kPaintFillItem) {
      UIColor* color = [UIColor colorWithRed:v[0] green:v[1] blue:v[2] alpha:v[3]];
      if (uniform && count == 4 && !groupsBackdrop && !glyphs && !area) {
        nativeFill = YES;
        if (!sameValue || !sameGeometry || !sameGrouping) layer.backgroundColor = color.CGColor;
      } else {
        CAShapeLayer* fill = old ? (CAShapeLayer*)retained(0) : nil;
        if (!fill || !sameGeometry || !std::equal(v + 4, v + count, old + 4)) {
          if (!fill) fill = [CAShapeLayer layer];
          CGPathRef path = area ? CGPathCreateWithRect(bounds, nullptr)
              : PeachBackgroundPath(bounds, corners, count == 8 ? v + 4 : nullptr, backgroundPath);
          fill.path = path;
          CGPathRelease(path);
        }
        fill.fillColor = color.CGColor;
        [decorations addObject:fill];
      }
    } else if (rebuildMask && kind == kPaintClipPathItem) {
      UIBezierPath* path = paintClipPath(v, count, scale);
      CAShapeLayer* mask = [CAShapeLayer layer];
      mask.frame = bounds;
      mask.path = path.CGPath;
      mask.fillRule = path.usesEvenOddFillRule ? kCAFillRuleEvenOdd : kCAFillRuleNonZero;
      intersectLayerMask(layer, mask);
    } else if (rebuildMask && (kind == kPaintGradientMaskItem || kind == kPaintImageMaskItem)) {
      CALayer* mask;
      if (count == 1) {
        mask = [CALayer layer];
        mask.frame = bounds;
      } else {
        const CGRect rect = CGRectMake(v[1] / scale, v[2] / scale, v[3] / scale, v[4] / scale);
        const auto path = [rect](CGRect, const std::array<CGSize, 4>&) { return CGPathCreateWithRect(rect, nullptr); };
        if (kind == kPaintImageMaskItem) {
          CALayer* image = [CALayer layer];
          mask = PeachPlaceBackgroundLayer(image, bounds, v + 7, nullptr, corners, path);
          [images showPaintImage:image resource:peach_resource(v[6]) luminance:v[5] != 0 crop:CGRectNull];
        } else mask = PeachGradient(v + 5, count - 5, bounds, {}, CGRectEqualToRect(rect, bounds), path, gradientCoverage);
      }
      if (gradientMask && v[0] == 2) intersectLayerMask(mask, gradientMask);
      else if (gradientMask) {
        CALayer* united = [CALayer layer];
        united.frame = bounds;
        [united addSublayer:gradientMask];
        [united addSublayer:mask];
        mask = united;
      }
      gradientMask = mask;
    } else if (kind == kPaintBlendedBackgroundItem) {
      const int slot = int(v[0]);
      [images preparePaintRasterImages:slot background:YES];
      [decorations addObject:PeachRasterBackgroundLayer(bounds, slot, scale, v[2] != 0)];
    } else if (kind == kPaintGradientItem) {
      CALayer* gradient = PeachGradient(v, count, bounds,
          area ? std::array<CGSize, 4>{} : corners, area || !curves, layerPath, gradientCoverage);
      [decorations addObject:gradient];
    } else if (kind == kPaintBackgroundImageItem) {
      CALayer* image = [CALayer layer];
      if (rawKind & kPaintNearest) PeachApplyImageSampling(image, true);
      CALayer* decoration = PeachPlaceBackgroundLayer(image, bounds, v + 1, count == 13 ? v + 9 : nullptr,
          area ? std::array<CGSize, 4>{} : corners, layerPath);
      [images showPaintImage:image resource:peach_resource(v[0]) luminance:NO crop:CGRectNull];
      [decorations addObject:decoration];
    } else if (kind == kPaintCssBorderImageItem || kind == kPaintGeneratedBorderImageItem) {
      const bool generated = kind == kPaintGeneratedBorderImageItem;
      CGImageRef contents = generated ? PeachBorderImageCGImage(int(v[4])) : nullptr;
      for (size_t offset = kBorderImageHeader; offset < size_t(count); offset += kBorderImagePiece) {
        const auto* p = v + offset;
        CALayer* image = [CALayer layer];
        const CGRect crop = CGRectMake(p[0], p[1], p[2], p[3]);
        if (rawKind & kPaintNearest) PeachApplyImageSampling(image, true);
        if (generated) {
          image.contents = (__bridge id)contents;
          image.contentsRect = crop;
        } else [images showPaintImage:image resource:peach_resource(v[4]) luminance:NO crop:crop];
        [decorations addObject:PeachPlaceBorderImagePiece(image, p, scale)];
      }
      if (contents) CGImageRelease(contents);
    } else if (kind == kPaintBorderItem) {
      const BOOL equalWidths = v[0] == v[1] && v[0] == v[2] && v[0] == v[3];
      const BOOL equalColors = std::equal(v + 4, v + 8, v + 8) && std::equal(v + 4, v + 8, v + 12) && std::equal(v + 4, v + 8, v + 16);
      if (v[20] == peach_paint::kCssDashedBorderStroke || v[20] == peach_paint::kCssDottedBorderStroke) {
        CGPathRef fill = PeachCssBorderPattern(bounds, v[0] / scale, v[20] == peach_paint::kCssDottedBorderStroke);
        CAShapeLayer* border = [CAShapeLayer layer];
        border.path = fill;
        border.fillColor = [UIColor colorWithRed:v[4] green:v[5] blue:v[6] alpha:v[7]].CGColor;
        CGPathRelease(fill);
        [decorations addObject:border];
      } else if (uniform && equalWidths && equalColors && v[20] == 0) {
        nativeBorder = YES;
        if (layer.borderWidth != v[0] / scale) layer.borderWidth = v[0] / scale;
        if (!sameValue || !sameGeometry) layer.borderColor = [UIColor colorWithRed:v[4] green:v[5] blue:v[6] alpha:v[7]].CGColor;
      } else if (equalWidths && equalColors && (v[20] == 1 || v[20] == 2) && v[0] > 0) {
        const CGFloat width = v[0] / scale;
        auto middle = corners;
        for (auto& radius : middle) { radius.width = MAX(0, radius.width - width * 0.5); radius.height = MAX(0, radius.height - width * 0.5); }
        CAShapeLayer* border = old && [retained(0) isKindOfClass:CAShapeLayer.class] && !retained(0).mask ? (CAShapeLayer*)retained(0) : [CAShapeLayer layer];
        border.path = contour(CGRectInset(bounds, width * 0.5, width * 0.5), middle).CGPath;
        border.fillColor = nil;
        border.strokeColor = [UIColor colorWithRed:v[4] green:v[5] blue:v[6] alpha:v[7]].CGColor;
        border.lineWidth = width;
        border.lineDashPattern = v[20] == 1 ? @[@(width * 3), @(width * 3)] : @[@0, @(width * 2)];
        border.lineCap = v[20] == 2 ? kCALineCapRound : kCALineCapButt;
        [decorations addObject:border];
      } else if (v[20] != 0 && sameGeometry && old && retained(0).mask && v[20] == old[20] && std::equal(v, v + 4, old)) {
        NSUInteger offset = 0;
        for (int side = 0; side < 4; ++side) {
          if (v[side] <= 0) continue;
          const double* color = v + 4 + side * 4;
          CAShapeLayer* border = (CAShapeLayer*)retained(offset++);
          if (!std::equal(color, color + 4, old + 4 + side * 4))
            border.fillColor = [UIColor colorWithRed:color[0] green:color[1] blue:color[2] alpha:color[3]].CGColor;
          [decorations addObject:border];
        }
      } else if (straightBorder(v, bounds, corners, scale)) {
        const CGFloat top = v[0] / scale, right = v[1] / scale, bottom = v[2] / scale, left = v[3] / scale;
        const CGFloat width = bounds.size.width, height = bounds.size.height;
        const CGRect sides[] = {{0, 0, width, top}, {width - right, top, right, height - top - bottom},
          {0, height - bottom, width, bottom}, {0, top, left, height - top - bottom}};
        for (int side = 0; side < 4; ++side) {
          if (v[side] <= 0) continue;
          CALayer* face = [CALayer layer];
          face.frame = sides[side];
          face.backgroundColor = [UIColor colorWithRed:v[4 + side * 4] green:v[5 + side * 4] blue:v[6 + side * 4] alpha:1].CGColor;
          [decorations addObject:face];
        }
      } else {
        const double widths[] = {v[0] / scale, v[1] / scale, v[2] / scale, v[3] / scale};
        const CGRect inner = UIEdgeInsetsInsetRect(bounds, UIEdgeInsetsMake(widths[0], widths[3], widths[2], widths[1]));
        auto innerCorners = corners;
        for (int corner = 0; corner < 4; ++corner) {
          innerCorners[corner].width = MAX(0, corners[corner].width - widths[corner == 0 || corner == 3 ? 3 : 1]);
          innerCorners[corner].height = MAX(0, corners[corner].height - widths[corner < 2 ? 0 : 2]);
        }
        UIBezierPath* ring = [shape() copy];
        if (v[20] == 3 && bounds.size.width > 0 && bounds.size.height > 0) {
          const double scales[] = {bounds.size.height, bounds.size.width, bounds.size.height, bounds.size.width};
          for (const bool innerStripe : {false, true}) {
            double insets[4];
            for (int side = 0; side < 4; ++side) {
              const double stripe = peach_box::doubleStripeWidth(widths[side]);
              const double inset = innerStripe ? widths[side] - (widths[side] < 3 ? 0 : stripe) : stripe;
              insets[side] = inset / scales[side];
            }
            CGPathRef stripe = PeachBackgroundPath(bounds, corners, insets, backgroundPath);
            [ring appendPath:[UIBezierPath bezierPathWithCGPath:stripe]];
            CGPathRelease(stripe);
          }
        }
        if (inner.size.width > 0 && inner.size.height > 0) {
          if (curves) {
            CGPathRef hole = PeachInsetCssCornerPath(bounds, inner, corners, *curves);
            [ring appendPath:[UIBezierPath bezierPathWithCGPath:hole]];
            CGPathRelease(hole);
          } else [ring appendPath:cornerPath(inner, innerCorners)];
        }
        // where both sides of a rounded corner are bare the ring's two curves coincide, and filling them leaves specks.
        bool bareCurve = false;
        for (int corner = 0; corner < 4; ++corner)
          bareCurve |= corners[corner].width > 0 && corners[corner].height > 0 &&
              widths[corner == 0 || corner == 3 ? 3 : 1] <= 0 && widths[corner < 2 ? 0 : 2] <= 0;
        const double* color = bareCurve ? nullptr : solidBorderColor(v);
        if (color) {
          CAShapeLayer* border = [CAShapeLayer layer];
          border.path = ring.CGPath;
          border.fillRule = kCAFillRuleEvenOdd;
          border.fillColor = [UIColor colorWithRed:color[0] green:color[1] blue:color[2] alpha:color[3]].CGColor;
          [decorations addObject:border];
        } else {
          const CGPoint outside[] = {{0,0}, {bounds.size.width,0}, {bounds.size.width,bounds.size.height}, {0,bounds.size.height}};
          // two sides meet on the line from the outer corner through the inner one, up to where it leaves the curve's box.
          // a side with a bare neighbor paints the whole corner.
          CGPoint inside[4];
          for (int corner = 0; corner < 4; ++corner) {
            const double x = widths[corner == 0 || corner == 3 ? 3 : 1], y = widths[corner < 2 ? 0 : 2];
            const CGSize radius = corners[corner];
            const double reach = x > 0 && y > 0 ? std::max(1.0, std::min(radius.width / x, radius.height / y)) : 0;
            const double dx = reach ? x * reach : x > 0 ? std::max<double>(x, radius.width) : 0;
            const double dy = reach ? y * reach : y > 0 ? std::max<double>(y, radius.height) : 0;
            inside[corner] = CGPointMake(corner == 0 || corner == 3 ? dx : bounds.size.width - dx,
                corner < 2 ? dy : bounds.size.height - dy);
          }
          NSUInteger offset = 0;
          for (int side = 0; side < 4; ++side) {
            if (widths[side] <= 0) continue;
            CALayer* previous = old ? retained(offset++) : nil;
            UIColor* sideColor = [UIColor colorWithRed:v[4 + side * 4] green:v[5 + side * 4] blue:v[6 + side * 4] alpha:v[7 + side * 4]];
            UIBezierPath* edge = [UIBezierPath bezierPath];
            [edge moveToPoint:outside[side]]; [edge addLineToPoint:outside[(side + 1) % 4]];
            [edge addLineToPoint:inside[(side + 1) % 4]]; [edge addLineToPoint:inside[side]]; [edge closePath];
            if (v[20] == 0) {
              CALayer* face = paintedBorderFace(edge, ring, sideColor.CGColor, scale);
              if (face) {
                [decorations addObject:face];
                continue;
              }
            }
            CAShapeLayer* border = previous.mask ? (CAShapeLayer*)previous : [CAShapeLayer layer];
            border.fillColor = sideColor.CGColor;
            border.path = edge.CGPath;
            CAShapeLayer* mask = (CAShapeLayer*)border.mask;
            if (!mask) { mask = [CAShapeLayer layer]; mask.fillRule = kCAFillRuleEvenOdd; border.mask = mask; }
            mask.path = ring.CGPath;
            [decorations addObject:border];
          }
        }
      }
    } else if (kind == kPaintOutlineItem) {
      CAShapeLayer* outline = PeachOutline(v, scale, bounds, corners, [&](CGRect rect, const std::array<CGSize, 4>& radii) {
        return CGPathCreateCopy(contour(rect, radii).CGPath);
      }, old ? (CAShapeLayer*)retained(0) : nil);
      if (outline) [decorations addObject:outline];
    } else if (kind == kPaintShadowItem) {
      nativeShadow = YES;
      if (!sameValue || !sameGeometry) {
        layer.shadowOffset = CGSizeMake(v[0] / scale, v[1] / scale); layer.shadowRadius = v[2] / scale;
        layer.shadowColor = [UIColor colorWithRed:v[4] green:v[5] blue:v[6] alpha:1].CGColor; layer.shadowOpacity = v[7];
      }
      if (!sameGeometry || (v[7] > 0) != (layer.shadowPath != nullptr))
        layer.shadowPath = v[7] > 0 ? shape().CGPath : nil;
    } else if (kind == kPaintBoxShadowItem) {
      CALayer* shadow = PeachBoxShadow(v, scale, bounds, corners, [&](CGRect rect, const std::array<CGSize, 4>& radii, bool reverse) {
        UIBezierPath* path = contour(rect, radii);
        return CGPathCreateCopy(reverse ? [path bezierPathByReversingPath].CGPath : path.CGPath);
      }, shadowWidths, old ? retained(0) : nil, bool(cssRadii), bool(curves),
        [](CALayer* current, CGPathRef path, CGFloat scale, BOOL evenOdd) -> CALayer* {
          return pathCoverage(current, path, CGPathGetPathBoundingBox(path), CGPointZero, scale, evenOdd);
        });
      if (shadow) [decorations addObject:shadow];
    } else if (kind == kPaintPolylineItem) {
      CGMutablePathRef path = CGPathCreateMutable();
      CGPathMoveToPoint(path, nullptr, v[11] / scale, v[12] / scale);
      for (size_t point = 1; point < size_t(v[10]); ++point)
        CGPathAddLineToPoint(path, nullptr, v[11 + point * 2] / scale, v[12 + point * 2] / scale);
      CAShapeLayer* stroke = old ? (CAShapeLayer*)retained(0) : nil;
      if (!stroke) stroke = [CAShapeLayer layer];
      stroke.path = path;
      CGPathRelease(path);
      stroke.fillColor = nil;
      stroke.strokeColor = [UIColor colorWithRed:v[0] green:v[1] blue:v[2] alpha:v[3]].CGColor;
      stroke.lineWidth = v[4] / scale;
      stroke.lineCap = v[5] == 1 ? kCALineCapRound : v[5] == 2 ? kCALineCapSquare : kCALineCapButt;
      stroke.lineJoin = v[6] == 1 ? kCALineJoinRound : v[6] == 2 ? kCALineJoinBevel : kCALineJoinMiter;
      stroke.miterLimit = v[7]; stroke.strokeStart = v[8]; stroke.strokeEnd = v[9];
      [decorations addObject:stroke];
    }
    if (glyphs || area) {
      CALayer* decoration = decorations.lastObject;
      CALayer* wrapper = decoration;
      if (!reuse) {
        wrapper = [CALayer layer];
        wrapper.frame = bounds;
        [wrapper addSublayer:decoration];
        if (!area) wrapper.mask = [CAShapeLayer layer];
        decorations[decorations.count - 1] = wrapper;
      }
      if (area) {
        PeachApplyBorderAreaMask(wrapper, bounds.size, borderAreaSlot, scale, glyphs, borderAreaRasters[glyphs]);
      } else if (!reuse || backgroundText != state->backgroundText) {
        CAShapeLayer* mask = (CAShapeLayer*)wrapper.mask;
        mask.frame = bounds;
        mask.path = backgroundText.CGPath;
      }
    }
    ends.push_back(decorations.count);
    first = last;
    ++record;
    at += count + 2;
  }
  if (rebuildMask && rasterSlot >= 0) {
    gradientMask = [CALayer layer];
    gradientMask.frame = bounds;
    if (CGImageRef image = PeachRasterCGImage(state->rasterMask.image)) {
      const auto& pixels = state->rasterMask.pixels;
      CALayer* draw = [CALayer layer];
      draw.frame = CGRectMake(pixels.x() / scale, pixels.y() / scale,
                              pixels.width() / scale, pixels.height() / scale);
      draw.contentsScale = scale;
      draw.contents = (__bridge id)image;
      CGImageRelease(image);
      [gradientMask addSublayer:draw];
    }
  }
  if (gradientMask) intersectLayerMask(layer, gradientMask);
  if (![priorLayers isEqualToArray:decorations]) {
    for (CALayer* decoration in priorLayers)
      if (![decorations containsObject:decoration]) [decoration removeFromSuperlayer];
    for (NSUInteger index = 0; index < decorations.count; ++index) {
      NSArray<CALayer*>* sublayers = layer.sublayers;
      if (index >= sublayers.count || sublayers[index] != decorations[index])
        [layer insertSublayer:decorations[index] atIndex:unsigned(index)];
    }
  }
  state->decorations = decorations;
  state->decorationEnds = std::move(ends);
  state->values = *model.paint;
  state->backgroundText = backgroundText;
  if (!nativeFill && layer.backgroundColor) layer.backgroundColor = nil;
  if (!nativeBorder && layer.borderWidth) layer.borderWidth = 0;
  if (!nativeShadow && layer.shadowOpacity) layer.shadowOpacity = 0;
  if (!nativeShadow && layer.shadowPath) layer.shadowPath = nil;
}
