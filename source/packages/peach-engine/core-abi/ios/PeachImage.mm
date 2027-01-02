#import "PeachImage.h"
#import "PeachContainer.h"
#import "PeachDiagnostics.h"
#import "PeachDrawnRow.h"
#import "PeachImageEncoding.h"
#import "../apple/PeachURLAddress.h"
#import "PeachViewPool.h"
#include "../paint/mask_images.h"
#include "../peach_core_layers.h"
#include "../mount/PeachRasterImage.h"
#include "../core/core.h"
#include "../../native/core/resources.h"
#include "../../native/paint/mask_luminance.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#import <ImageIO/ImageIO.h>
#include <deque>
#include <mutex>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#if !PEACH_PLAIN_IOS
#import <React/RCTAnimatedImage.h>
#import <React/RCTBridgeModule.h>
#import <React/RCTUIImageViewAnimated.h>
#import <React/RCTUtils.h>
#endif
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>
#include <string>
#include <sys/mman.h>
#include <unordered_map>
#include <unistd.h>
#include <utility>
#include <vector>
#include "include/core/SkBitmap.h"
#include "include/encode/SkWebpEncoder.h"
#include "include/utils/mac/SkCGUtils.h"

NSData* PeachEncodeWebP(CGImageRef image, double quality) {
  SkBitmap pixels;
  if (!SkCreateBitmapFromCGImage(&pixels, image)) return nil;
  SkWebpEncoder::Options options;
  options.fQuality = static_cast<float>(100 * quality);
  auto encoded = SkWebpEncoder::Encode(pixels.pixmap(), options);
  if (!encoded) return nil;
  return [NSData dataWithBytes:encoded->data() length:encoded->size()];
}

struct PeachImageInfo {
  CGSize size;
  bool animated;
};

@interface PeachImageSource : NSObject
@property(nonatomic, readonly) NSData* data;
@property(nonatomic, readonly) UIImage* asset;
@property(nonatomic, readonly) CGFloat density;
@property(nonatomic, readonly) PeachImageInfo imageInfo;
@property(nonatomic, readonly) std::shared_ptr<peach_paint::SvgImage> svg;
- (instancetype)initWithData:(NSData*)data asset:(UIImage*)asset density:(CGFloat)density url:(NSString*)url;
@end

@implementation PeachImageSource
- (instancetype)initWithData:(NSData*)data asset:(UIImage*)asset density:(CGFloat)density url:(NSString*)url {
  if ((self = [super init])) {
    _data = data;
    _asset = asset;
    _density = density;
    if (asset) {
      _imageInfo = {CGSizeMake(asset.size.width * asset.scale, asset.size.height * asset.scale),
                    asset.images.count > 1};
    } else if (CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr)) {
      _imageInfo.animated = CGImageSourceGetCount(source) > 1;
      NSDictionary* properties = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr));
      CFRelease(source);
      const double width = [properties[(id)kCGImagePropertyPixelWidth] doubleValue];
      const double height = [properties[(id)kCGImagePropertyPixelHeight] doubleValue];
      const int orientation = [properties[(id)kCGImagePropertyOrientation] intValue];
      _imageInfo.size = orientation >= 5 && orientation <= 8 ? CGSizeMake(height, width) : CGSizeMake(width, height);
    }
    if (!asset && data.length && (_imageInfo.size.width <= 0 || _imageInfo.size.height <= 0) && url.length) {
      _svg = peach_core_impl::decodeSvg(static_cast<const uint8_t*>(data.bytes), data.length, url.UTF8String);
    }
  }
  return self;
}
@end

@interface PeachAnimatedImage : UIImage
#if PEACH_PLAIN_IOS
@property(nonatomic, readonly) dispatch_queue_t frameQueue;
@property(nonatomic, readonly) NSUInteger animatedImageFrameCount;
@property(nonatomic, readonly) NSUInteger animatedImageLoopCount;
- (NSTimeInterval)animatedImageDurationAtIndex:(NSUInteger)index;
- (UIImage*)animatedImageFrameAtIndex:(NSUInteger)index;
#else
<RCTAnimatedImage>
#endif
- (instancetype)initWithSource:(CGImageSourceRef)source
                    thumbnails:(NSDictionary*)thumbnails
                         scale:(CGFloat)scale;
@end

static CGImageRef createAnimatedFrame(CGImageSourceRef source, NSUInteger index, NSDictionary* thumbnails) {
  if (thumbnails) return CGImageSourceCreateThumbnailAtIndex(source, index, (__bridge CFDictionaryRef)thumbnails);
  return CGImageSourceCreateImageAtIndex(source, index,
    (__bridge CFDictionaryRef)@{(id)kCGImageSourceShouldCacheImmediately: @YES});
}

@implementation PeachAnimatedImage {
  CGImageSourceRef _source;
  NSDictionary* _thumbnails;
  NSArray<NSNumber*>* _durations;
  NSUInteger _loops;
}

- (instancetype)initWithSource:(CGImageSourceRef)source
                    thumbnails:(NSDictionary*)thumbnails
                         scale:(CGFloat)scale {
  CGImageRef first = createAnimatedFrame(source, 0, thumbnails);
  if (!first) return nil;
  self = [super initWithCGImage:first scale:scale orientation:UIImageOrientationUp];
  CGImageRelease(first);
  if (self) {
    _source = (CGImageSourceRef)CFRetain(source);
    _thumbnails = [thumbnails copy];
#if PEACH_PLAIN_IOS
    _frameQueue = dispatch_queue_create("peach.image.frames", DISPATCH_QUEUE_SERIAL);
    CGImageSourceRemoveCacheAtIndex(source, 0);
#endif
    CFStringRef formatKey = thumbnails ? kCGImagePropertyWebPDictionary : kCGImagePropertyGIFDictionary;
    CFStringRef loopKey = thumbnails ? kCGImagePropertyWebPLoopCount : kCGImagePropertyGIFLoopCount;
    CFStringRef delayKey = thumbnails ? kCGImagePropertyWebPDelayTime : kCGImagePropertyGIFDelayTime;
    CFStringRef unclampedKey = thumbnails ? kCGImagePropertyWebPUnclampedDelayTime : kCGImagePropertyGIFUnclampedDelayTime;
    NSDictionary* properties = CFBridgingRelease(CGImageSourceCopyProperties(source, nullptr));
    NSNumber* loops = properties[(__bridge NSString*)formatKey][(__bridge NSString*)loopKey];
    _loops = loops ? loops.unsignedIntegerValue : 1;
    const size_t count = CGImageSourceGetCount(source);
    NSMutableArray<NSNumber*>* durations = [NSMutableArray arrayWithCapacity:count];
    for (size_t index = 0; index < count; index++) {
      NSDictionary* frame = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, index, nullptr));
      NSDictionary* timing = frame[(__bridge NSString*)formatKey];
      double delay = [timing[(__bridge NSString*)unclampedKey] doubleValue];
      if (delay <= 0) delay = [timing[(__bridge NSString*)delayKey] doubleValue];
      [durations addObject:@(delay > 0 ? delay : 0.1)];
    }
    _durations = [durations copy];
  }
  return self;
}

- (NSUInteger)animatedImageFrameCount { return _durations.count; }
- (NSUInteger)animatedImageLoopCount { return _loops; }
- (NSTimeInterval)animatedImageDurationAtIndex:(NSUInteger)index { return _durations[index].doubleValue; }

- (UIImage*)animatedImageFrameAtIndex:(NSUInteger)index {
  if (index == 0) return self;
  CGImageRef frame = createAnimatedFrame(_source, index, _thumbnails);
  if (!frame) return nil;
  UIImage* image = [UIImage imageWithCGImage:frame scale:self.scale orientation:UIImageOrientationUp];
  CGImageRelease(frame);
#if PEACH_PLAIN_IOS
  CGImageSourceRemoveCacheAtIndex(_source, index);
#endif
  return image;
}

- (void)dealloc {
  if (_source) CFRelease(_source);
}
@end

#if PEACH_PLAIN_IOS
@interface PeachImagePlayback : NSObject
@property(nonatomic, readonly) CALayer* layer;
@property(nonatomic) UIImage* image;
@end

@implementation PeachImagePlayback {
  PeachAnimatedImage* _image;
  NSTimer* _timer;
  NSUInteger _generation;
  NSUInteger _index;
  NSUInteger _loops;
}

- (instancetype)init {
  self = [super init];
  if (self) _layer = [CALayer layer];
  return self;
}

- (UIImage*)image { return _image; }

- (void)setImage:(UIImage*)image {
  if (_image == image) return;
  [_timer invalidate];
  _timer = nil;
  ++_generation;
  _image = (PeachAnimatedImage*)image;
  _index = 0;
  _loops = 0;
  _layer.contents = (__bridge id)image.CGImage;
  if (image) [self prepareNextFrame];
}

- (void)prepareNextFrame {
  PeachAnimatedImage* image = _image;
  const NSUInteger next = (_index + 1) % image.animatedImageFrameCount;
  if (next == 0 && ++_loops == image.animatedImageLoopCount) return;
  const NSUInteger generation = _generation;
  const CFTimeInterval deadline = CACurrentMediaTime() + [image animatedImageDurationAtIndex:_index];
  __weak PeachImagePlayback* target = self;
  dispatch_async(image.frameQueue, ^{
    UIImage* frame = [image animatedImageFrameAtIndex:next];
    if (!frame) return;
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachImagePlayback* player = target;
      if (!player || player->_generation != generation) return;
      player->_timer = [NSTimer timerWithTimeInterval:std::max(0.0, deadline - CACurrentMediaTime())
        repeats:NO block:^(NSTimer*) {
          PeachImagePlayback* player = target;
          if (!player) return;
          player->_timer = nil;
          player->_index = next;
          {
            PeachDisableActionsScope noActions;
            player->_layer.contents = (__bridge id)frame.CGImage;
          }
          [player prepareNextFrame];
        }];
      [NSRunLoop.mainRunLoop addTimer:player->_timer forMode:NSRunLoopCommonModes];
    });
  });
}

- (void)dealloc { [_timer invalidate]; }
@end
#endif

namespace {
constexpr NSUInteger kSmallDecodedBytes = 4u << 20;
constexpr NSUInteger kSmallDecodeCost = 256u << 10;
constexpr NSUInteger kSourceBytes = 4u << 20;
constexpr NSUInteger kMappedSourceDiscount = 8;
// a decode briefly holds its raster more than once (thumbnail and converted copy); cap
// background prefetches tightly while allowing visible images to use parallel cores.
constexpr NSUInteger kPrefetchDecodeLanes = 2;
constexpr NSUInteger kSteadyDecodeLanes = 2;
constexpr NSUInteger kSyncLocalBytesLimit = 256u << 10;
constexpr NSUInteger kSyncDecodesPerPass = 2;
constexpr NSUInteger kStartupSyncDecodeLimit = 6;
constexpr NSUInteger kLaunchPrewarmLimit = 16;
constexpr CFTimeInterval kLaunchImageWindowSeconds = 1.5;
constexpr CFTimeInterval kScrollActivityWindowSeconds = 0.15;

// fabric's decoder covers the requested bounds before the view applies resizeMode
static double PeachDecodePixels(const peach_image_draw& draw, CGSize bounds, CGFloat scale, bool pixelated) {
  const double factor = std::max(bounds.width / draw.image_width, bounds.height / draw.image_height);
  const double intrinsic = std::max(draw.image_width, draw.image_height);
  const double pixels = std::ceil(intrinsic * factor * scale);
  return pixelated || draw.repeat || pixels >= intrinsic ? 0 : pixels;
}

uint64_t sScrollSeq = 0;
CFTimeInterval sLastScrollActivity = 0;

BOOL isImageScrollActive() {
  return sLastScrollActivity > 0 && (CACurrentMediaTime() - sLastScrollActivity) < kScrollActivityWindowSeconds;
}

NSUInteger onScreenDecodeLanes() {
  static const NSUInteger lanes = std::clamp<NSUInteger>(
    NSProcessInfo.processInfo.activeProcessorCount, 2, 6);
  return lanes;
}

NSData* mapEncodedSource(NSData* data) {
  const NSUInteger size = data.length;
  if (!size || size > kSourceBytes * kMappedSourceDiscount) return nil;
  std::string path([NSTemporaryDirectory() stringByAppendingPathComponent:@"peach-image.XXXXXX"].fileSystemRepresentation);
  const int file = mkstemp(path.data());
  if (file < 0) return nil;
  if (unlink(path.data()) != 0) {
    close(file);
    return nil;
  }
  __block bool written = true;
  [data enumerateByteRangesUsingBlock:^(const void* bytes, NSRange range, BOOL* stop) {
    auto* cursor = static_cast<const uint8_t*>(bytes);
    for (NSUInteger count = 0; count < range.length;) {
      const ssize_t step = pwrite(file, cursor + count, range.length - count, range.location + count);
      if (step < 0 && errno == EINTR) continue;
      if (step <= 0) {
        *stop = YES;
        written = false;
        break;
      }
      count += static_cast<NSUInteger>(step);
    }
  }];
  void* mapping = written ? mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0) : MAP_FAILED;
  close(file);
  if (mapping == MAP_FAILED) return nil;
  return [[NSData alloc] initWithBytesNoCopy:mapping length:size deallocator:^(void* address, NSUInteger length) {
    munmap(address, length);
  }];
}

// keep recently displayed rasters for return scrolls within the active screen.
NSUInteger decodedBudget() {
  const CGSize screen = UIScreen.mainScreen.nativeBounds.size;
  const double bytes = screen.width * screen.height * 4 * 16;
  return static_cast<NSUInteger>(std::clamp(bytes, double(32u << 20), double(192u << 20)));
}

template <typename Image>
class ImageCache {
  struct Entry {
    NSString* key;
    Image image;
    NSUInteger bytes;
  };
  struct Hash { size_t operator()(NSString* key) const { return key.hash; } };
  struct Equal {
    bool operator()(NSString* a, NSString* b) const { return [a isEqualToString:b]; }
  };

 public:
  Image get(NSString* key) {
    auto found = index_.find(key);
    if (found == index_.end()) return nil;
    entries_.splice(entries_.begin(), entries_, found->second);
    return entries_.front().image;
  }

  void setLimit(NSUInteger limit) { limit_ = limit; }

  void trim(NSUInteger limit) {
    while (bytes_ > limit) {
      const auto& entry = entries_.back();
      bytes_ -= entry.bytes;
      index_.erase(entry.key);
      entries_.pop_back();
    }
  }

  void put(NSString* key, Image image, NSUInteger bytes) {
    bytes += 128 + key.length * sizeof(unichar);
    if (bytes > limit_) return;
    if (auto found = index_.find(key); found != index_.end()) {
      bytes_ -= found->second->bytes;
      entries_.erase(found->second);
      index_.erase(found);
    }
    trim(limit_ - bytes);
    entries_.push_front({key, image, bytes});
    index_.emplace(key, entries_.begin());
    bytes_ += bytes;
  }

  void clear() {
    decltype(index_){}.swap(index_);
    entries_.clear();
    bytes_ = 0;
  }

 private:
  NSUInteger limit_ = 0;
  NSUInteger bytes_ = 0;
  std::list<Entry> entries_;
  std::unordered_map<NSString*, typename std::list<Entry>::iterator, Hash, Equal> index_;
};

// whether a profile maps every 8-bit color exactly as srgb does, like the compact srgb
// profiles image cdns embed; such images need a tag, not a converted copy.
bool matchesSRGB(CGColorSpaceRef space, CGColorSpaceRef srgb) {
  NSData* icc = CFBridgingRelease(CGColorSpaceCopyICCData(space));
  if (!icc) return false;
  static std::mutex lock;
  static NSMutableDictionary<NSData*, NSNumber*>* known = [NSMutableDictionary dictionary];
  {
    std::lock_guard<std::mutex> guard(lock);
    if (NSNumber* match = known[icc]) return match.boolValue;
  }
  static constexpr CGFloat samples[][3] = {{0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1},
    {0.02, 0.02, 0.02}, {0.2, 0.4, 0.8}, {0.5, 0.5, 0.5}, {0.9, 0.6, 0.1}, {0.7, 0.1, 0.5}};
  bool match = true;
  for (const auto& sample : samples) {
    const CGFloat components[] = {sample[0], sample[1], sample[2], 1};
    CGColorRef color = CGColorCreate(space, components);
    CGColorRef matched = color ? CGColorCreateCopyByMatchingToColorSpace(srgb, kCGRenderingIntentDefault, color, nullptr) : nullptr;
    const CGFloat* result = matched ? CGColorGetComponents(matched) : nullptr;
    for (int channel = 0; channel < 3; ++channel)
      if (!result || std::fabs(result[channel] - sample[channel]) > 0.5 / 255) match = false;
    if (matched) CGColorRelease(matched);
    if (color) CGColorRelease(color);
    if (!match) break;
  }
  std::lock_guard<std::mutex> guard(lock);
  known[icc] = @(match);
  return match;
}

// decoded 8-bit srgb pixels core animation uploads as they are; imageio's own backing stays
// shareable with the render server instead of being copied by display preparation.
bool displayReady(CGImageRef image) {
  static const CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGColorSpaceRef space = CGImageGetColorSpace(image);
  const CGImageAlphaInfo alpha = CGImageGetAlphaInfo(image);
  return space && CFEqual(space, srgb) && CGImageGetBitsPerComponent(image) == 8 &&
    CGImageGetBitsPerPixel(image) == 32 && !(CGImageGetBitmapInfo(image) & kCGBitmapFloatComponents) &&
    (alpha == kCGImageAlphaNoneSkipFirst || alpha == kCGImageAlphaNoneSkipLast ||
     alpha == kCGImageAlphaPremultipliedFirst || alpha == kCGImageAlphaPremultipliedLast);
}

// core animation can upload canonical sRGB backing without converting it in a commit.
CGImageRef copySDRImageInSRGB(CGImageRef image) {
  CGColorSpaceRef input = CGImageGetColorSpace(image);
  if (!input || CGColorSpaceGetModel(input) != kCGColorSpaceModelRGB ||
      CGImageGetBitsPerComponent(image) != 8 || CGColorSpaceIsWideGamutRGB(input) ||
      CGColorSpaceUsesExtendedRange(input)) return nullptr;
  if (@available(iOS 18.0, *)) {
    if (CGImageGetContentHeadroom(image) > 1) return nullptr;
  }
  static const CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  if (CFEqual(input, srgb)) return nullptr;
  if (matchesSRGB(input, srgb)) return CGImageCreateCopyWithColorSpace(image, srgb);
  const size_t width = CGImageGetWidth(image), height = CGImageGetHeight(image);
  CGContextRef context = CGBitmapContextCreate(nullptr, width, height, 8, 0, srgb,
      kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
  if (!context) return nullptr;
  CGContextSetBlendMode(context, kCGBlendModeCopy);
  CGContextSetRenderingIntent(context, CGImageGetRenderingIntent(image));
  CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
  CGImageRef converted = CGBitmapContextCreateImage(context);
  CGContextRelease(context);
  return converted;
}

// at most `pixels` on the longer side (0 for its own size), upright
UIImage* decode(PeachImageSource* imageSource, double pixels, CGFloat scale) {
  if (UIImage* asset = imageSource.asset) {
    if (asset.CGImage && asset.imageOrientation == UIImageOrientationUp) return asset;
    UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat defaultFormat];
    format.scale = asset.scale;
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:asset.size format:format];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext*) {
      [asset drawAtPoint:CGPointZero];
    }];
  }
  CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)imageSource.data, nullptr);
  if (!source) return nil;
  const bool animated = CGImageSourceGetCount(source) > 1;
  NSString* type = (__bridge NSString*)CGImageSourceGetType(source);
  const bool gif = animated && [type isEqualToString:UTTypeGIF.identifier];
  if (gif) {
#if PEACH_PLAIN_IOS
    UIImage* image = [[PeachAnimatedImage alloc] initWithSource:source thumbnails:nil scale:std::max(scale, CGFloat(1))];
    CFRelease(source);
    return image;
#else
    CFRelease(source);
    return [[RCTAnimatedImage alloc] initWithData:imageSource.data scale:scale];
#endif
  }
  NSMutableDictionary* options = [@{(id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
    (id)kCGImageSourceCreateThumbnailWithTransform: @YES,
    (id)kCGImageSourceShouldCacheImmediately: @YES} mutableCopy];
  if (pixels > 0) options[(id)kCGImageSourceThumbnailMaxPixelSize] = @(pixels);
  if (animated && [type isEqualToString:UTTypeWebP.identifier]) {
    UIImage* image = [[PeachAnimatedImage alloc] initWithSource:source thumbnails:options scale:scale];
    CFRelease(source);
    return image;
  }
  CGImageRef decoded = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
  CFRelease(source);
  if (!decoded) return nil;
  if (!animated) {
    if (CGImageRef converted = copySDRImageInSRGB(decoded)) {
      CGImageRelease(decoded);
      decoded = converted;
    }
  }
  const bool uploadable = !animated && displayReady(decoded);
  UIImage* image = [UIImage imageWithCGImage:decoded scale:scale orientation:UIImageOrientationUp];
  CGImageRelease(decoded);
  // pre-decompress for CoreAnimation backing upload while still off the main thread
  if (@available(iOS 15.0, *)) {
    if (!uploadable)
      if (UIImage* prepared = [image imageByPreparingForDisplay]) image = prepared;
  }
  return image;
}

UIImage* luminanceMask(UIImage* image) {
  CGImageRef source = image.CGImage;
  if (!source) return nil;
  const size_t width = CGImageGetWidth(source), height = CGImageGetHeight(source);
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef context = CGBitmapContextCreate(nullptr, width, height, 8, 0, space,
      kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(space);
  if (!context) return nil;
  CGContextSetBlendMode(context, kCGBlendModeCopy);
  CGContextDrawImage(context, CGRectMake(0, 0, width, height), source);
  auto* data = static_cast<uint8_t*>(CGBitmapContextGetData(context));
  const size_t stride = CGBitmapContextGetBytesPerRow(context);
  for (size_t row = 0; row < height; ++row) {
    auto* pixel = data + row * stride;
    for (size_t x = 0; x < width; ++x, pixel += 4) {
      pixel[3] = std::lround(peach_paint::maskLuminance(pixel[0], pixel[1], pixel[2]));
      pixel[0] = pixel[1] = pixel[2] = 0;
    }
  }
  CGImageRef mask = CGBitmapContextCreateImage(context);
  CGContextRelease(context);
  if (!mask) return nil;
  UIImage* result = [UIImage imageWithCGImage:mask scale:image.scale orientation:UIImageOrientationUp];
  CGImageRelease(mask);
  return result;
}

NSURL* resolve(NSString* url) {
  if ([url hasPrefix:@"/"]) return [NSURL fileURLWithPath:url];
  NSURL* value = [NSURL URLWithString:PeachURLAddress(url)];
  if (value.scheme) return value;
  return [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:url];
}

#if PEACH_PLAIN_IOS
// standardizing drops /private only from a path that exists, and an image in the asset
// catalog has no file, so on a phone its path would never match the bundle's
static NSString* devicePath(NSString* path) {
  path = path.stringByStandardizingPath;
  return [path hasPrefix:@"/private/var/"] ? [path substringFromIndex:@"/private".length] : path;
}
#endif

UIImage* imageAsset(NSURL* location) {
#if PEACH_PLAIN_IOS
  NSBundle* bundle = NSBundle.mainBundle;
  NSString* root = [devicePath(bundle.resourcePath) stringByAppendingString:@"/"];
  NSString* path = devicePath(location.path);
  if (![path hasPrefix:root]) return nil;
  NSString* name = [path substringFromIndex:root.length];
  NSString* first = name.pathComponents.firstObject;
  if ([first.pathExtension isEqualToString:@"bundle"] && first.length < name.length) {
    bundle = [NSBundle bundleWithURL:[bundle.resourceURL URLByAppendingPathComponent:first]];
    if (!bundle) return nil;
    name = [name substringFromIndex:first.length + 1];
  }
  return [UIImage imageNamed:name inBundle:bundle compatibleWithTraitCollection:nil];
#else
  return RCTBundlePathForURL(location) ? RCTImageFromLocalAssetURL(location) : nil;
#endif
}

CGFloat sourceDensity(UIImage* asset, NSURL* file) {
  if (asset) return asset.scale;
  if (!file.isFileURL) return 0;
  NSString* name = file.lastPathComponent.stringByDeletingPathExtension;
  const NSRange suffix = [name rangeOfString:@"@" options:NSBackwardsSearch];
  if (suffix.location == NSNotFound) return 1;
  NSScanner* scanner = [NSScanner scannerWithString:[name substringFromIndex:NSMaxRange(suffix)]];
  scanner.charactersToBeSkipped = nil;
  double density = 0;
  return [scanner scanDouble:&density] && std::isfinite(density) && density > 0 &&
    [scanner scanString:@"x" intoString:nil] && scanner.isAtEnd ? density : 1;
}
}  // namespace

// one decode several views may wait for; cancelled when none still does
@interface PeachDecode : NSObject {
 @public
  std::atomic<bool> cancelled;
}
@property(nonatomic) NSMutableDictionary<NSString*, void (^)(UIImage*)>* waiting;
@property(nonatomic, copy) dispatch_block_t cancelFetch;
@end
@implementation PeachDecode
@end

using PeachImageSourceCallback = void (^)(PeachImageSource*);

@interface PeachFetch : NSObject
@property(nonatomic) NSMutableDictionary<NSNumber*, PeachImageSourceCallback>* waiting;
@property(nonatomic) BOOL network;
@property(nonatomic) NSURLSessionDataTask* task;
@end
@implementation PeachFetch
@end

// the process's image sources and decoded bitmaps, shared by every context and
// React Native's ImageLoader module. main thread only; decoding runs off it.
@interface PeachImageStore : NSObject
+ (instancetype)shared;
- (void)trimDecoded;
- (dispatch_block_t)fetch:(NSString*)url headers:(NSDictionary<NSString*, NSString*>*)headers
                     done:(PeachImageSourceCallback)done;
- (PeachImageSource*)cachedSource:(NSString*)url;
- (PeachImageSource*)loadLocalSource:(NSString*)url;
- (UIImage*)decodeSyncIfLocalSmall:(NSString*)url pixels:(double)pixels scale:(CGFloat)scale key:(NSString*)key;
- (BOOL)holds:(NSString*)url;
- (BOOL)isDecoding:(NSString*)key;
- (UIImage*)cached:(NSString*)key;
- (void)decode:(NSString*)url pixels:(double)pixels scale:(CGFloat)scale luminance:(BOOL)luminance key:(NSString*)key
        waiter:(NSString*)waiter done:(void (^)(UIImage*))done;
- (void)rasterSvg:(std::shared_ptr<peach_paint::SvgImage>)svg viewport:(CGSize)viewport scale:(CGFloat)scale
              key:(NSString*)key waiter:(NSString*)waiter done:(void (^)(UIImage*))done;
- (void)prefetch:(NSString*)url pixels:(double)pixels scale:(CGFloat)scale luminance:(BOOL)luminance
            done:(void (^)(BOOL))done;
- (void)cancel:(NSString*)key waiter:(NSString*)waiter;
@end

static PeachImageStore* sharedImageStore;
static void (^blobReader)(NSString*, void (^)(NSData*));

void PeachSetImageBlobReader(void (^reader)(NSString*, void (^)(NSData*))) { blobReader = [reader copy]; }

@implementation PeachImageStore {
  ImageCache<PeachImageSource*> _sources;
  ImageCache<UIImage*> _decoded;
  ImageCache<UIImage*> _smallDecoded;
  NSMutableDictionary<id<NSCopying>, PeachFetch*>* _fetching;
  NSMutableDictionary<NSString*, PeachDecode*>* _decoding;
  NSURLSession* _session;
  dispatch_queue_t _queue;
  dispatch_queue_t _requestQueue;
  dispatch_queue_t _prefetchQueue;
  uint64_t _nextFetchWaiter;
  uint64_t _cacheGeneration;
  uint64_t _decodeGeneration;
  // waiting decodes, on-screen before prefetch; main thread only
  std::deque<std::pair<PeachDecode*, dispatch_block_t>> _pendingDecodes;
  std::deque<std::pair<PeachDecode*, dispatch_block_t>> _pendingPrefetches;
  NSUInteger _runningDecodes;
}

+ (instancetype)shared {
  static dispatch_once_t once;
  dispatch_once(&once, ^{ sharedImageStore = [PeachImageStore new]; });
  return sharedImageStore;
}

- (instancetype)init {
  self = [super init];
  if (self) {
    _sources.setLimit(kSourceBytes);
    _decoded.setLimit(decodedBudget() - kSmallDecodedBytes);
    _smallDecoded.setLimit(kSmallDecodedBytes);
    _fetching = [NSMutableDictionary dictionary];
    _decoding = [NSMutableDictionary dictionary];
    _queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    _requestQueue = dispatch_queue_create_with_target("peach.image.requests", DISPATCH_QUEUE_SERIAL, _queue);
    _prefetchQueue = dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(clearCaches)
      name:UIApplicationDidReceiveMemoryWarningNotification object:nil];
  }
  return self;
}

- (void)clearCaches {
  ++_cacheGeneration;
  _sources.clear();
  ++_decodeGeneration;
  _decoded.clear();
  _smallDecoded.clear();
}

- (void)trimDecoded {
  // mounted layers still own their images and can participate in the return transition.
  ++_decodeGeneration;
  _decoded.clear();
  _smallDecoded.trim(kSmallDecodedBytes / 4);
}

- (PeachImageSource*)cachedSource:(NSString*)url {
  return _sources.get(url);
}

- (PeachImageSource*)loadLocalSource:(NSString*)url {
  if (PeachImageSource* cached = _sources.get(url)) return cached;
  NSURL* location = resolve(url);
  if (!location.isFileURL) return nil;
  NSData* data = [NSData dataWithContentsOfURL:location options:NSDataReadingMappedIfSafe error:nil];
  UIImage* asset = data ? nil : imageAsset(location);
  if (!data && !asset) return nil;
  PeachImageSource* source = [[PeachImageSource alloc] initWithData:data asset:asset
                                                            density:sourceDensity(asset, location) url:url];
  if (source) {
    const CGSize size = asset ? source.imageInfo.size : CGSizeZero;
    _sources.put(url, source, data.length + size.width * size.height * 4);
  }
  return source;
}

- (UIImage*)decodeSyncIfLocalSmall:(NSString*)url pixels:(double)pixels scale:(CGFloat)scale key:(NSString*)key {
  if (_decoding[key]) return nil;
  NSURL* location = resolve(url);
  if (!location.isFileURL) return nil;
  PeachImageSource* source = [self loadLocalSource:url];
  if (!source || source.imageInfo.animated) return nil;
  if (!source.asset && source.data.length > kSyncLocalBytesLimit) return nil;
  UIImage* image = decode(source, pixels, scale);
  if (image) [self cacheDecoded:image forKey:key sourceBytes:source.data.length];
  return image;
}

- (BOOL)holds:(NSString*)url { return _sources.get(url) != nil; }
- (BOOL)isDecoding:(NSString*)key { return _decoding[key] != nil; }
- (UIImage*)cached:(NSString*)key {
  return _smallDecoded.get(key) ?: _decoded.get(key);
}
- (void)cacheDecoded:(UIImage*)image forKey:(NSString*)key sourceBytes:(NSUInteger)sourceBytes {
  CGImageRef pixelsRef = image.CGImage;
  if (!pixelsRef) return;
#if PEACH_PLAIN_IOS
  const BOOL animated = [image isKindOfClass:PeachAnimatedImage.class];
#else
  const BOOL animated = [image conformsToProtocol:@protocol(RCTAnimatedImage)];
#endif
  // core animation shares a display-ready raster with the render server and keeps its own
  // converted backing for any other.
  const NSUInteger raster = (displayReady(pixelsRef) ? 1 : 2) * CGImageGetBytesPerRow(pixelsRef) * CGImageGetHeight(pixelsRef);
  const NSUInteger cost = raster + (animated ? sourceBytes : 0);
  // keep small, frequently reused rasters separate from large image churn.
  if (cost <= kSmallDecodeCost) _smallDecoded.put(key, image, cost);
  else _decoded.put(key, image, cost);
}

// header-bearing requests use the http cache and never share the image byte cache
- (dispatch_block_t)fetch:(NSString*)url headers:(NSDictionary<NSString*, NSString*>*)headers
                     done:(PeachImageSourceCallback)done {
  const BOOL usesImageCache = headers.count == 0;
  PeachImageSource* cached = usesImageCache ? _sources.get(url) : nil;
  if (cached) {
    done(cached);
    return nil;
  }
  NSDictionary<NSString*, NSString*>* requestHeaders = [headers copy];
  id<NSCopying> requestKey = usesImageCache ? (id<NSCopying>)url : @[url, requestHeaders];
  PeachFetch* job = _fetching[requestKey];
  const BOOL begin = job == nil;
  if (begin) {
    job = [PeachFetch new];
    job.waiting = [NSMutableDictionary dictionary];
    _fetching[requestKey] = job;
  }
  NSNumber* token = @(++_nextFetchWaiter);
  job.waiting[token] = [done copy];
  if (begin) [self start:job url:url headers:requestHeaders requestKey:requestKey];
  return ^{
    [job.waiting removeObjectForKey:token];
    if (job.waiting.count || self->_fetching[requestKey] != job) return;
    dispatch_block_t cancelIfUnobserved = ^{
      if (job.waiting.count || self->_fetching[requestKey] != job) return;
      [self->_fetching removeObjectForKey:requestKey];
      if (job.network) dispatch_async(self->_requestQueue, ^{
        [job.task cancel];
        job.task = nil;
      });
    };
    if (job.network) {
      // a replacement view can acquire the same download in the next mount pass.
      dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 60),
        dispatch_get_main_queue(), cancelIfUnobserved);
    } else {
      cancelIfUnobserved();
    }
  };
}

- (void)start:(PeachFetch*)job url:(NSString*)url headers:(NSDictionary<NSString*, NSString*>*)headers
   requestKey:(id<NSCopying>)requestKey {
  const BOOL usesImageCache = headers.count == 0;
  const auto cacheGeneration = _cacheGeneration;
  NSURL* location = resolve(url);
  void (^finish)(NSData*, UIImage*, NSUInteger) = ^(NSData* data, UIImage* asset, NSUInteger bytes) {
    PeachImageSource* source = data || asset
      ? [[PeachImageSource alloc] initWithData:data asset:asset density:sourceDensity(asset, location) url:url] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
      if (self->_fetching[requestKey] != job) return;
      if (source && usesImageCache && self->_cacheGeneration == cacheGeneration) {
        const CGSize size = asset ? source.imageInfo.size : CGSizeZero;
        self->_sources.put(url, source, bytes + size.width * size.height * 4);
      }
      NSArray<PeachImageSourceCallback>* callbacks = job.waiting.allValues;
      [job.waiting removeAllObjects];
      [self->_fetching removeObjectForKey:requestKey];
      for (PeachImageSourceCallback callback in callbacks) callback(source);
    });
  };
  if (location.isFileURL) {
    dispatch_async(_queue, ^{
      NSData* data = [NSData dataWithContentsOfURL:location options:NSDataReadingMappedIfSafe error:nil];
      UIImage* asset = data ? nil : imageAsset(location);
      finish(data, asset, data.length);
    });
    return;
  }
  if (blobReader && [location.scheme isEqualToString:@"blob"]) {
    blobReader(url, ^(NSData* data) {
      dispatch_async(self->_queue, ^{ finish(data, nil, data.length); });
    });
    return;
  }
  job.network = YES;
  dispatch_async(_requestQueue, ^{
    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:location];
    for (NSString* name in headers) [request setValue:headers[name] forHTTPHeaderField:name];
    if (!self->_session) {
      NSURLSessionConfiguration* config = NSURLSessionConfiguration.defaultSessionConfiguration;
      // encoded responses are already retained in clean file-backed pages by PeachImageStore;
      // keep HTTP disk caching without duplicating encoded bytes in dirty URLCache RAM.
      config.URLCache = [[NSURLCache alloc] initWithMemoryCapacity:0
                                                      diskCapacity:50 * 1024 * 1024
                                                      directoryURL:nil];
      self->_session = [NSURLSession sessionWithConfiguration:config];
    }
    job.task = [self->_session dataTaskWithRequest:request completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
      dispatch_async(self->_requestQueue, ^{ job.task = nil; });
      const NSInteger status = [response isKindOfClass:NSHTTPURLResponse.class]
        ? static_cast<NSHTTPURLResponse*>(response).statusCode : 200;
      if (error || status >= 400) {
        finish(nil, nil, 0);
        return;
      }
      // url session still owns http caching; the retained source can use clean file pages.
      NSData* mapped = usesImageCache ? mapEncodedSource(data) : nil;
      const NSUInteger cost = mapped
        ? std::max<NSUInteger>(mapped.length, getpagesize()) / kMappedSourceDiscount
        : data.length;
      finish(mapped ?: data, nil, cost);
    }];
    [job.task resume];
  });
}

- (void)decode:(NSString*)url pixels:(double)pixels scale:(CGFloat)scale luminance:(BOOL)luminance key:(NSString*)key
        waiter:(NSString*)waiter done:(void (^)(UIImage*))done {
  [self decode:url pixels:pixels scale:scale luminance:luminance key:key waiter:waiter queue:_queue done:done];
}

- (void)rasterSvg:(std::shared_ptr<peach_paint::SvgImage>)svg viewport:(CGSize)viewport scale:(CGFloat)scale
              key:(NSString*)key waiter:(NSString*)waiter done:(void (^)(UIImage*))done {
  if (!svg) return;
  PeachDecode* running = _decoding[key];
  if (running) {
    running.waiting[waiter] = [done copy];
    return;
  }
  PeachDecode* job = [PeachDecode new];
  job.waiting = [NSMutableDictionary dictionaryWithObject:[done copy] forKey:waiter];
  _decoding[key] = job;
  const auto decodeGeneration = _decodeGeneration;
  _pendingDecodes.emplace_back(job, ^{
    dispatch_async(self->_queue, ^{
      UIImage* image = nil;
      if (!job->cancelled) {
        const SkSize size = viewport.width > 0 && viewport.height > 0
            ? SkSize::Make(viewport.width, viewport.height) : svg->size();
        if (CGImageRef pixels = PeachRasterCGImage(svg->raster(size, scale))) {
          image = [UIImage imageWithCGImage:pixels scale:scale orientation:UIImageOrientationUp];
          CGImageRelease(pixels);
        }
      }
      dispatch_async(dispatch_get_main_queue(), ^{
        --self->_runningDecodes;
        [self startDecodes];
        if (job->cancelled) return;
        [self->_decoding removeObjectForKey:key];
        if (image && self->_decodeGeneration == decodeGeneration)
          [self cacheDecoded:image forKey:key sourceBytes:0];
        for (void (^callback)(UIImage*) in job.waiting.allValues) callback(image);
      });
    });
  });
  [self startDecodes];
}

- (void)decode:(NSString*)url pixels:(double)pixels scale:(CGFloat)scale luminance:(BOOL)luminance key:(NSString*)key
        waiter:(NSString*)waiter queue:(dispatch_queue_t)queue done:(void (^)(UIImage*))done {
  PeachDecode* running = _decoding[key];
  if (running) {
    running.waiting[waiter] = [done copy];
    return;
  }
  PeachDecode* job = [PeachDecode new];
  job.waiting = [NSMutableDictionary dictionaryWithObject:[done copy] forKey:waiter];
  _decoding[key] = job;
  const auto decodeGeneration = _decodeGeneration;
  job.cancelFetch = [self fetch:url headers:nil done:^(PeachImageSource* source) {
    job.cancelFetch = nil;
    if (job->cancelled) return;
    auto& pending = queue == self->_prefetchQueue ? self->_pendingPrefetches : self->_pendingDecodes;
    pending.emplace_back(job, ^{
      dispatch_async(queue, ^{
        UIImage* image = !job->cancelled && source ? decode(source, pixels, scale) : nil;
        if (luminance) image = luminanceMask(image);
        const NSUInteger sourceBytes = source.data.length;
        dispatch_async(dispatch_get_main_queue(), ^{
          --self->_runningDecodes;
          [self startDecodes];
          if (job->cancelled) return;
          [self->_decoding removeObjectForKey:key];
          if (image && self->_decodeGeneration == decodeGeneration)
            [self cacheDecoded:image forKey:key sourceBytes:sourceBytes];
          for (void (^callback)(UIImage*) in job.waiting.allValues) callback(image);
        });
      });
    });
    [self startDecodes];
  }];
}

- (void)startDecodes {
  const NSUInteger visibleLanes = isImageScrollActive() ? kSteadyDecodeLanes : onScreenDecodeLanes();
  while (_runningDecodes < visibleLanes) {
    if (!_pendingDecodes.empty()) {
      auto [job, start] = _pendingDecodes.front();
      _pendingDecodes.pop_front();
      if (job->cancelled) continue;
      ++_runningDecodes;
      start();
      continue;
    }
    if (_runningDecodes >= kPrefetchDecodeLanes || _pendingPrefetches.empty()) return;
    auto [job, start] = _pendingPrefetches.front();
    _pendingPrefetches.pop_front();
    if (job->cancelled) continue;
    ++_runningDecodes;
    start();
  }
}

- (void)prefetch:(NSString*)url pixels:(double)pixels scale:(CGFloat)scale luminance:(BOOL)luminance
            done:(void (^)(BOOL))done {
  if (!url.length) {
    if (done) done(NO);
    return;
  }
  NSString* key = luminance ? [NSString stringWithFormat:@"%.0f@luminance:%@", pixels, url]
                            : [NSString stringWithFormat:@"%.0f@%g:%@", pixels, scale, url];
  if ([self cached:key]) {
    if (done) done(YES);
    return;
  }
  if (_decoding[key]) {
    if (done) {
      NSString* waiter = [@"prefetch:" stringByAppendingString:NSUUID.UUID.UUIDString];
      _decoding[key].waiting[waiter] = ^(UIImage* image) { done(image != nil); };
    }
    return;
  }
  NSString* waiter = [@"prefetch:" stringByAppendingString:NSUUID.UUID.UUIDString];
  [self decode:url pixels:pixels scale:scale luminance:luminance key:key waiter:waiter queue:_prefetchQueue
          done:^(UIImage* image) {
    if (done) done(image != nil);
  }];
}

- (void)cancel:(NSString*)key waiter:(NSString*)waiter {
  PeachDecode* job = key ? _decoding[key] : nil;
  if (!job) return;
  [job.waiting removeObjectForKey:waiter];
  if (job.waiting.count) return;
  job->cancelled = true;
  if (job.cancelFetch) job.cancelFetch();
  job.cancelFetch = nil;
  [_decoding removeObjectForKey:key];
}
@end

void PeachTrimDecodedImageCache() {
  [sharedImageStore trimDecoded];
}

bool PeachImageIsScrolling() { return isImageScrollActive(); }

void PeachImageNoteScrollActivity() {
  ++sScrollSeq;
  sLastScrollActivity = CACurrentMediaTime();
}

UIImage* PeachBarItemImage(NSString* asset, NSString* url, CGFloat imageScale, NSString* renderingMode,
                           id waiter, void (^loaded)(UIImage*)) {
  UIImageRenderingMode mode = [renderingMode isEqualToString:@"template"]
    ? UIImageRenderingModeAlwaysTemplate : [renderingMode isEqualToString:@"original"]
      ? UIImageRenderingModeAlwaysOriginal : UIImageRenderingModeAutomatic;
  if (asset) return [[UIImage imageNamed:asset] imageWithRenderingMode:mode];
  if (!url.length) return nil;
  const CGFloat scale = imageScale ?: 1;
  NSString* key = [NSString stringWithFormat:@"0@%.3f:%@", scale, url];
  PeachImageStore* store = PeachImageStore.shared;
  if (UIImage* image = [store cached:key]) return [image imageWithRenderingMode:mode];
  if (loaded) {
    NSString* identity = [NSString stringWithFormat:@"bar:%p", waiter];
    [store decode:url pixels:0 scale:scale luminance:NO key:key waiter:identity done:^(UIImage* image) {
      loaded([image imageWithRenderingMode:mode]);
    }];
  }
  return nil;
}

namespace {
std::mutex& symbolCacheMutex() {
  static std::mutex* mutex = new std::mutex();
  return *mutex;
}
NSMutableDictionary<NSString*, id>* gSymbolCache = nil;

UIImage* applySymbolRenderingMode(UIImage* symbol, NSString* mode) {
  if (!symbol) return nil;
  if ([mode isEqualToString:@"monochrome"] || [mode isEqualToString:@"template"])
    return [symbol imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
  if ([mode isEqualToString:@"original"])
    return [symbol imageWithRenderingMode:UIImageRenderingModeAlwaysOriginal];
  return symbol;
}

bool lookupCachedSymbolLocked(NSString* name, UIImage* __autoreleasing* out) {
  id cached = gSymbolCache[name];
  if (!cached) return false;
  *out = cached == NSNull.null ? nil : static_cast<UIImage*>(cached);
  return true;
}

void storeCachedSymbolLocked(NSString* name, UIImage* symbol) {
  if (!gSymbolCache) gSymbolCache = [NSMutableDictionary dictionaryWithCapacity:64];
  if (gSymbolCache.count >= 512) [gSymbolCache removeAllObjects];
  gSymbolCache[name] = symbol ?: static_cast<id>(NSNull.null);
}
}  // namespace

UIImage* PeachCachedSystemSymbol(NSString* name) {
  if (!name.length) return nil;
  {
    std::lock_guard<std::mutex> lock(symbolCacheMutex());
    UIImage* cached = nil;
    if (lookupCachedSymbolLocked(name, &cached)) return cached;
  }
  UIImage* symbol = [UIImage systemImageNamed:name];
  {
    std::lock_guard<std::mutex> lock(symbolCacheMutex());
    storeCachedSymbolLocked(name, symbol);
  }
  return symbol;
}

UIImage* PeachRecordBarImage(const peach_container::BarImage& image, id waiter, void (^loaded)(UIImage*)) {
  using Type = peach_container::BarImage::Type;
  NSString* name = PeachRecordString(image.name);
  NSString* mode = PeachRecordString(image.renderingMode);
  if (image.type != Type::symbol)
    return PeachBarItemImage(image.type == Type::xcasset ? name : nil, image.type == Type::image ? name : nil,
                             image.scale, mode, waiter, loaded);
  // bar and tab items need symbol images synchronously at configure time so UIKit's
  // Liquid Glass tab pill and bar layouts never cache a nil selectedImage.
  return applySymbolRenderingMode(PeachCachedSystemSymbol(name), mode);
}

void PeachGetImageSize(NSString* uri, NSDictionary<NSString*, NSString*>* headers, void (^done)(CGSize)) {
  if (!uri.length) {
    done(CGSizeZero);
    return;
  }
  [PeachImageStore.shared fetch:uri headers:headers done:^(PeachImageSource* source) {
    const CGSize size = source ? source.imageInfo.size : CGSizeZero;
    dispatch_async(dispatch_get_main_queue(), ^{ done(size); });
  }];
}

#if !PEACH_PLAIN_IOS
// React Native's ImageLoader (RCTImageLoader's exported methods): sizes are
// in pixels, and a prefetch keeps the bytes for the views that show them next
@interface PeachImageLoader : NSObject <RCTBridgeModule>
@end
@implementation PeachImageLoader
RCT_EXPORT_MODULE(ImageLoader)
+ (BOOL)requiresMainQueueSetup { return YES; }
- (dispatch_queue_t)methodQueue { return dispatch_get_main_queue(); }
- (void)size:(NSString*)uri headers:(NSDictionary*)headers done:(void (^)(CGSize))done reject:(RCTPromiseRejectBlock)reject {
  PeachGetImageSize(uri, headers, ^(CGSize size) {
    if (size.width > 0 && size.height > 0) done(size);
    else reject(@"E_GET_SIZE_FAILURE", [NSString stringWithFormat:@"failed to load %@", uri], nil);
  });
}
RCT_EXPORT_METHOD(getSize:(NSString*)uri resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  [self size:uri headers:nil done:^(CGSize size) { resolve(@[@(size.width), @(size.height)]); } reject:reject];
}
RCT_EXPORT_METHOD(getSizeWithHeaders:(NSString*)uri headers:(NSDictionary*)headers
                  resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  [self size:uri headers:headers done:^(CGSize size) {
    resolve(@{@"width": @(size.width), @"height": @(size.height)});
  } reject:reject];
}
RCT_EXPORT_METHOD(prefetchImage:(NSString*)uri resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  [PeachImageStore.shared prefetch:uri pixels:0 scale:1 luminance:NO done:^(BOOL ok) {
    if (ok) resolve(@YES);
    else reject(@"E_PREFETCH_FAILURE", [NSString stringWithFormat:@"failed to prefetch %@", uri], nil);
  }];
}
RCT_EXPORT_METHOD(prefetchImageWithMetadata:(NSString*)uri queryRootName:(NSString*)queryRootName
                  rootTag:(double)rootTag resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  [self prefetchImage:uri resolve:resolve reject:reject];
}
RCT_EXPORT_METHOD(queryCache:(NSArray<NSString*>*)uris resolve:(RCTPromiseResolveBlock)resolve
                  reject:(RCTPromiseRejectBlock)reject) {
  NSMutableDictionary* result = [NSMutableDictionary dictionary];
  for (NSString* uri in uris) if ([PeachImageStore.shared holds:uri]) result[uri] = @"memory";
  resolve(result);
}
@end
#endif

// what a mounted image node shows and the layer it draws into
@interface PeachImageNode : NSObject
@property(nonatomic) CALayer* layer;
@property(nonatomic, weak) CALayer* host;
@property(nonatomic) CALayer* viewport;
@property(nonatomic) UIImage* image;
#if PEACH_PLAIN_IOS
@property(nonatomic) PeachImagePlayback* animation;
#else
@property(nonatomic) RCTUIImageViewAnimated* animation;
#endif
@property(nonatomic, copy) NSString* key;
@property(nonatomic, copy) NSString* waiter;
@property(nonatomic) double decodePixels;
@property(nonatomic) BOOL drawn;
@property(nonatomic) BOOL pixelated;
@property(nonatomic) peach_node node;
@property(nonatomic) CGImageRef atlasPixels;
@property(nonatomic) peach_image_draw draw;
@end
@implementation PeachImageNode
@end

@implementation PeachImage {
  CGFloat _scale;
  NSMutableDictionary<NSNumber*, PeachImageNode*>* _nodes;
  std::vector<std::pair<peach_node, CGImageRef>> _atlasPixels;
  NSMutableDictionary<NSNumber*, dispatch_block_t>* _loads;
  NSMutableDictionary<NSNumber*, NSArray<NSString*>*>* _paintDecodes;
  std::vector<std::pair<peach_resource, PeachImageSource*>> _pendingLocalLoads;
  BOOL _localFlushScheduled;
  uint64_t _launchScrollSeq;
  CFTimeInterval _launchStarted;
  NSUInteger _syncDecodesThisPass;
  NSUInteger _startupSyncDecodes;
  NSUInteger _launchPrewarms;
}

@synthesize core = _core;

- (instancetype)initWithScale:(CGFloat)scale {
  self = [super init];
  if (self) {
    _scale = scale;
    _launchScrollSeq = sScrollSeq;
    _launchStarted = CACurrentMediaTime();
    _nodes = [NSMutableDictionary dictionary];
    _loads = [NSMutableDictionary dictionary];
    _paintDecodes = [NSMutableDictionary dictionary];
  }
  return self;
}

- (void)fillServices:(peach_host_services*)services {
  services->user = (__bridge void*)self;
  services->load_resource = [](void* user, peach_resource resource, const char* url, size_t len) {
    [(__bridge PeachImage*)user load:resource url:[[NSString alloc] initWithBytes:url length:len
                                                                          encoding:NSUTF8StringEncoding]];
  };
}

- (void)setCore:(peach_core*)core {
  if (_core) peach_core_resource_canceller(_core, nullptr, nullptr);
  _core = core;
  if (_core) peach_core_resource_canceller(_core, [](void* user, peach_resource resource) {
    [(__bridge PeachImage*)user cancelLoad:resource];
  }, (__bridge void*)self);
}

- (void)cancelLoad:(peach_resource)resource {
  dispatch_block_t cancel = _loads[@(resource)];
  [_loads removeObjectForKey:@(resource)];
  if (cancel) cancel();
}

- (void)close {
  self.core = nullptr;
  _pendingLocalLoads.clear();
  _localFlushScheduled = NO;
  for (NSArray<NSString*>* request in _paintDecodes.allValues)
    [PeachImageStore.shared cancel:request[0] waiter:request[1]];
  [_paintDecodes removeAllObjects];
  for (dispatch_block_t cancel in _loads.allValues) cancel();
  [_loads removeAllObjects];
  for (NSNumber* node in _nodes.allKeys) [self forget:node.unsignedLongLongValue];
  _atlasPixels.clear();
}

- (void)reportLoaded:(peach_resource)resource source:(PeachImageSource*)source {
  auto* image = _core ? peach_core_impl::resourceOf(_core, resource) : nullptr;
  if (!image) return;
  const PeachImageInfo info = source ? source.imageInfo : PeachImageInfo{};
  image->animated = info.animated;
  if (source.svg && !image->svg) image->svg = source.svg;
  NSData* bytes = source.data;
  if (bytes.length && peach_core_resource_ready(_core, resource,
      static_cast<const uint8_t*>(bytes.bytes), bytes.length) == PEACH_OK) return;
  peach_core_resource_size(_core, resource, info.size.width, info.size.height, source.density);
}

- (void)flushLocalLoads {
  _syncDecodesThisPass = 0;
  _localFlushScheduled = NO;
  if (_pendingLocalLoads.empty() || !_core) {
    _pendingLocalLoads.clear();
    return;
  }
  auto pending = std::move(_pendingLocalLoads);
  _pendingLocalLoads.clear();
  for (const auto& [resource, source] : pending) [self reportLoaded:resource source:source];
}

- (BOOL)inLaunchImageWindow {
  return sScrollSeq == _launchScrollSeq && (CACurrentMediaTime() - _launchStarted) < kLaunchImageWindowSeconds;
}

- (void)prewarmNode:(peach_node)node pixelSize:(CGSize)pixelSize {
  if (!_core || _launchPrewarms >= kLaunchPrewarmLimit || ![self inLaunchImageWindow]) return;
  peach_image_draw draw{};
  if (peach_image_read(_core, node, &draw) != PEACH_OK) return;
  if (const auto* resource = peach_core_impl::resourceOf(_core, draw.resource); !resource || resource->svg) return;
  if (draw.image_width <= 0 || draw.image_height <= 0 || pixelSize.width <= 0 || pixelSize.height <= 0) return;
  const bool pixelated = peach_core_impl::imagePixelated(_core, node);
  const double pixels =
      PeachDecodePixels(draw, CGSizeMake(pixelSize.width / _scale, pixelSize.height / _scale), _scale, pixelated);
  NSString* url = [[NSString alloc] initWithBytes:draw.url length:draw.url_len encoding:NSUTF8StringEncoding];
  NSString* decodeKey = [NSString stringWithFormat:@"%.0f@%g:%@", pixels, draw.image_scale, url];
  PeachImageStore* store = PeachImageStore.shared;
  if ([store cached:decodeKey] || [store isDecoding:decodeKey] || ![store cachedSource:url]) return;
  ++_launchPrewarms;
  [store decode:url pixels:pixels scale:draw.image_scale luminance:NO key:decodeKey
         waiter:@"launch-prewarm" done:^(UIImage*) {}];
}

- (void)load:(peach_resource)resource url:(NSString*)url {
  PeachImageSource* local = [self inLaunchImageWindow]
    ? [PeachImageStore.shared loadLocalSource:url]
    : [PeachImageStore.shared cachedSource:url];
  if (local) {
    _pendingLocalLoads.emplace_back(resource, local);
    if (!_localFlushScheduled) {
      _localFlushScheduled = YES;
      __weak PeachImage* weakSelf = self;
      dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf flushLocalLoads]; });
    }
    return;
  }
  __weak PeachImage* weakSelf = self;
  dispatch_block_t cancel = [PeachImageStore.shared fetch:url headers:nil done:^(PeachImageSource* source) {
    PeachImage* owner = weakSelf;
    if (!owner) return;
    [owner->_loads removeObjectForKey:@(resource)];
    dispatch_async(dispatch_get_main_queue(), ^{
      [weakSelf reportLoaded:resource source:source];
    });
  }];
  if (cancel) _loads[@(resource)] = cancel;
}

- (void)prefetch:(NSArray<NSString*>*)urls width:(double)width height:(double)height {
  if (!urls.count) return;
  const double maxSide = std::max(width, height);
  const double pixels = maxSide > 0 && std::isfinite(maxSide) ? std::ceil(maxSide * _scale) : 0;
  PeachImageStore* store = PeachImageStore.shared;
  for (id item in urls) {
    if (![item isKindOfClass:NSString.class]) continue;
    NSString* url = item;
    if (!url.length) continue;
    [store prefetch:url pixels:pixels scale:1 luminance:NO done:nil];
  }
}

- (CGRect)frame:(const peach_image_draw&)draw host:(CALayer*)host {
  return draw.repeat ? host.bounds : CGRectMake(draw.place.x, draw.place.y, draw.place.width, draw.place.height);
}

static void setPaintImage(CALayer* layer, CGImageRef image, CGRect crop) {
  if (!image || CGRectIsNull(crop)) {
    layer.contents = (__bridge id)image;
    PeachDrawnRowContentsChanged(layer);
    return;
  }
  const size_t width = CGImageGetWidth(image), height = CGImageGetHeight(image);
  const CGRect pixels = CGRectMake(crop.origin.x * width, crop.origin.y * height,
      crop.size.width * width, crop.size.height * height);
  CGImageRef part = CGImageCreateWithImageInRect(image, pixels);
  layer.contents = (__bridge id)part;
  if (part) CGImageRelease(part);
  PeachDrawnRowContentsChanged(layer);
}

- (void)showPaintImage:(CALayer*)layer resource:(peach_resource)resource luminance:(BOOL)luminance
                  crop:(CGRect)crop {
  const auto* image = _core ? peach_core_impl::resourceOf(_core, resource) : nullptr;
  if (!image || image->state != peach_core_impl::Resource::loaded) return;
  if (image->svg && !luminance) {
    const CGSize viewport = CGRectIsNull(crop) && layer.bounds.size.width > 0 && layer.bounds.size.height > 0
        ? layer.bounds.size : CGSizeMake(image->width, image->height);
    NSString* url = [[NSString alloc] initWithBytes:image->url.data() length:image->url.size()
                                           encoding:NSUTF8StringEncoding];
    NSString* svgKey = [NSString stringWithFormat:@"svg:%.0fx%.0f@%g:%@",
        std::ceil(viewport.width * _scale), std::ceil(viewport.height * _scale), _scale, url];
    PeachImageStore* store = PeachImageStore.shared;
    if (UIImage* cached = [store cached:svgKey]) {
      setPaintImage(layer, cached.CGImage, crop);
      return;
    }
    __weak CALayer* target = layer;
    [store rasterSvg:image->svg viewport:viewport scale:_scale key:svgKey
              waiter:NSUUID.UUID.UUIDString done:^(UIImage* decoded) {
      PeachDisableActionsScope noActions;
      setPaintImage(target, decoded.CGImage, crop);
    }];
    return;
  }
  NSString* url = [[NSString alloc] initWithBytes:image->url.data() length:image->url.size()
                                         encoding:NSUTF8StringEncoding];
  const double intrinsic = std::max(image->width, image->height);
  const CGSize tile = layer.bounds.size;
  const double fit = std::max(tile.width / image->width, tile.height / image->height);
  const double wanted = std::ceil(intrinsic * fit * _scale);
  const double pixels = !CGRectIsNull(crop) || wanted >= intrinsic ? 0 : wanted;
  NSString* key = [NSString stringWithFormat:luminance ? @"%.0f@luminance:%@" : @"%.0f@1:%@", pixels, url];
  PeachImageStore* store = PeachImageStore.shared;
  if (UIImage* cached = [store cached:key]) {
    setPaintImage(layer, cached.CGImage, crop);
    return;
  }
  __weak CALayer* target = layer;
  [store decode:url pixels:pixels scale:1 luminance:luminance key:key waiter:NSUUID.UUID.UUIDString done:^(UIImage* decoded) {
    PeachDisableActionsScope noActions;
    setPaintImage(target, decoded.CGImage, crop);
  }];
}

- (void)decodePaintImage:(const peach_core_impl::Resource&)source {
  NSNumber* resource = @(source.id);
  if (_paintDecodes[resource]) return;
  PeachImageStore* store = PeachImageStore.shared;
  NSString* url = [[NSString alloc] initWithBytes:source.url.data() length:source.url.size()
                                         encoding:NSUTF8StringEncoding];
  NSString* key = [@"0@1:" stringByAppendingString:url];
  NSString* waiter = NSUUID.UUID.UUIDString;
  _paintDecodes[resource] = @[key, waiter];
  __weak PeachImage* target = self;
  void (^decoded)(UIImage*) = ^(UIImage* image) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      auto pixels = PeachSkRasterImage(image.CGImage);
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachImage* owner = target;
        if (!owner || !owner.core || owner->_paintDecodes[resource][1] != waiter) return;
        [owner->_paintDecodes removeObjectForKey:resource];
        peach_core_impl::painterInstallPaintImage(owner.core, resource.unsignedLongLongValue, pixels);
      });
    });
  };
  if (UIImage* cached = [store cached:key]) decoded(cached);
  else [store decode:url pixels:0 scale:1 luminance:NO key:key waiter:waiter done:decoded];
}

- (void)setAtlasPixels:(CGImageRef)pixels forNode:(peach_node)node {
  const uint32_t layer = peach_layers_id(node);
  if (layer <= 1 || (layer & 1u)) return;
  const size_t index = (layer - 2) / 2;
  if (pixels) {
    if (index >= _atlasPixels.size()) _atlasPixels.resize(index + 1, {0, nullptr});
    _atlasPixels[index] = {node, pixels};
  } else if (index < _atlasPixels.size() && _atlasPixels[index].first == node) {
    _atlasPixels[index] = {0, nullptr};
  }
}

- (void)refreshAtlasPixels:(PeachImageNode*)shown {
  CALayer* image = shown.layer;
  const auto& draw = shown.draw;
  const bool fillsHost = shown.drawn && !shown.pixelated && !shown.animation && !draw.repeat && draw.tint[3] < 0 &&
    image.superlayer == shown.host && CGRectEqualToRect(image.frame, shown.host.bounds);
  CGImageRef pixels = fillsHost ? (__bridge CGImageRef)image.contents : nullptr;
  shown.atlasPixels = pixels;
  [self setAtlasPixels:pixels forNode:shown.node];
}

- (CGImageRef)cssAtlasImage:(peach_node)node {
  const uint32_t layer = peach_layers_id(node);
  if (layer <= 1 || (layer & 1u)) return nullptr;
  const size_t index = (layer - 2) / 2;
  return index < _atlasPixels.size() && _atlasPixels[index].first == node ? _atlasPixels[index].second : nullptr;
}

- (BOOL)prepareCssPaintImage:(peach_node)node {
  using namespace peach_core_impl;
  const int slot = slotOf(_core, node);
  const auto* source = resourceOf(_core, imageShown(_core, slot));
  if (!source || source->state == Resource::failed || source->svg) return YES;
  if (source->state != Resource::loaded || source->animated) return NO;
  const auto ready = painterPaintImageReady(_core, source->id);
  if (ready.has_value()) return *ready;
  [self decodePaintImage:*source];
  return NO;
}

- (BOOL)preparePaintRasterImages:(int)slot background:(BOOL)background {
  using namespace peach_core_impl;
  if (!_core || !live(_core, slot)) return NO;
  for (const auto id : painterMissingPaintImages(_core, slot, background))
    [self decodePaintImage:*resourceOf(_core, id)];
  return YES;
}

- (void)show:(CALayer*)host node:(peach_node)node {
  const PeachStallPhaseScope stallScope(PeachStallPhase::Image);
  peach_image_draw draw{};
  if (!_core || peach_image_read(_core, node, &draw) != PEACH_OK) return [self forget:node];
  NSNumber* key = @(node);
  PeachImageNode* shown = _nodes[key];
  if (!shown) {
    shown = [PeachImageNode new];
    shown.node = node;
    shown.layer = [CALayer layer];
    shown.waiter = [NSString stringWithFormat:@"%p:%llu", self, node];
    _nodes[key] = shown;
  }
  shown.host = host;
  const bool pixelated = peach_core_impl::imagePixelated(_core, node);
  const bool samplingChanged = pixelated != shown.pixelated;
  shown.pixelated = pixelated;
  CALayer* parent = host;
  // an image clips to its corners whatever its overflow, as the mac mount clips every image node
  if (!parent.masksToBounds &&
      (host.cornerRadius > 0 || !CGRectContainsRect(host.bounds, [self frame:draw host:host]))) {
    if (!shown.viewport) {
      shown.viewport = [CALayer layer];
      shown.viewport.masksToBounds = YES;
    }
    shown.viewport.frame = host.bounds;
    shown.viewport.cornerRadius = host.cornerRadius;
    shown.viewport.cornerCurve = host.cornerCurve;
    if (shown.viewport.superlayer != parent) [parent addSublayer:shown.viewport];
    parent = shown.viewport;
  } else {
    [shown.viewport removeFromSuperlayer];
  }
  if (shown.layer.superlayer != parent) [parent addSublayer:shown.layer];
  if (const auto* resource = peach_core_impl::resourceOf(_core, draw.resource); resource && resource->svg) {
    const CGSize viewport = draw.repeat || draw.place.width <= 0 || draw.place.height <= 0
        ? CGSizeMake(resource->width, resource->height)
        : CGSizeMake(draw.place.width, draw.place.height);
    NSString* url = [[NSString alloc] initWithBytes:draw.url length:draw.url_len encoding:NSUTF8StringEncoding];
    NSString* svgKey = [NSString stringWithFormat:@"svg:%.0fx%.0f@%g:%@",
        std::ceil(viewport.width * _scale), std::ceil(viewport.height * _scale), _scale, url];
    const bool resourceChanged = shown.draw.resource != draw.resource;
    const bool recycled = peach_core_impl::takeImageReset(_core, node);
    const bool tintChanged = memcmp(shown.draw.tint, draw.tint, sizeof draw.tint) != 0;
    shown.draw = draw;
    if (![svgKey isEqualToString:shown.key]) {
      PeachImageStore* store = PeachImageStore.shared;
      [store cancel:shown.key waiter:shown.waiter];
      shown.key = svgKey;
      shown.drawn = NO;
      UIImage* cached = [store cached:svgKey];
      if (!cached && resourceChanged && recycled) [self apply:nil to:shown host:host];
      __weak PeachImage* weakSelf = self;
      void (^present)(UIImage*) = ^(UIImage* image) {
        PeachImage* owner = weakSelf;
        CALayer* target = shown.host;
        if (!owner || !target || owner->_nodes[key] != shown || ![shown.key isEqualToString:svgKey]) return;
        PeachDisableActionsScope noActions;
        [owner apply:image to:shown host:target];
      };
      if (cached) present(cached);
      else [store rasterSvg:resource->svg viewport:viewport scale:_scale key:svgKey waiter:shown.waiter done:present];
    } else if (shown.drawn && (samplingChanged || tintChanged ||
        !CGRectEqualToRect(shown.layer.frame, [self frame:draw host:host]))) {
      [self apply:shown.image to:shown host:host];
    }
    [self refreshAtlasPixels:shown];
    return;
  }
  const double pixels = PeachDecodePixels(draw, host.bounds.size, _scale, pixelated);
  NSString* url = nil;
  NSString* decodeKey = shown.key;
  if (!decodeKey || shown.draw.resource != draw.resource || shown.decodePixels != pixels ||
      shown.draw.image_scale != draw.image_scale) {
    url = [[NSString alloc] initWithBytes:draw.url length:draw.url_len encoding:NSUTF8StringEncoding];
    decodeKey = [NSString stringWithFormat:@"%.0f@%g:%@", pixels, draw.image_scale, url];
    shown.decodePixels = pixels;
  }
  const bool resourceChanged = shown.draw.resource != draw.resource;
  const bool recycled = peach_core_impl::takeImageReset(_core, node);
  const bool tintChanged = memcmp(shown.draw.tint, draw.tint, sizeof draw.tint) != 0;
  shown.draw = draw;
  if (![decodeKey isEqualToString:shown.key]) {
    PeachImageStore* store = PeachImageStore.shared;
    [store cancel:shown.key waiter:shown.waiter];
    shown.key = decodeKey;
    shown.drawn = NO;
    UIImage* cached = [store cached:decodeKey];
    if (!cached && pixels > 0 && std::max(draw.image_width, draw.image_height) <= 1024.0 * _scale) {
      NSString* fullKey = [NSString stringWithFormat:@"0@%g:%@", draw.image_scale, url];
      if ((cached = [store cached:fullKey])) {
        decodeKey = fullKey;
        shown.key = fullKey;
      }
    }
    if (!cached && resourceChanged && recycled) [self apply:nil to:shown host:host];
    __weak PeachImage* weakSelf = self;
    void (^present)(UIImage*) = ^(UIImage* image) {
      PeachImage* owner = weakSelf;
      CALayer* target = shown.host;
      if (!owner || !target || owner->_nodes[key] != shown || ![shown.key isEqualToString:decodeKey]) return;
      {
        PeachDisableActionsScope noActions;
        [owner apply:image to:shown host:target];
      }
      const CGSize decoded = CGSizeMake(image.size.width * image.scale, image.size.height * image.scale);
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachImage* current = weakSelf;
        if (current && current->_nodes[key] == shown && [shown.key isEqualToString:decodeKey] && current.onDecoded)
          current.onDecoded(node, url, decoded);
      });
    };
    if (!cached && [self inLaunchImageWindow] &&
        _startupSyncDecodes < kStartupSyncDecodeLimit && _syncDecodesThisPass < kSyncDecodesPerPass) {
      if ((cached = [store decodeSyncIfLocalSmall:url pixels:pixels scale:draw.image_scale key:decodeKey])) {
        ++_syncDecodesThisPass;
        ++_startupSyncDecodes;
      }
    }
    if (cached) present(cached);
    else [store decode:url pixels:pixels scale:draw.image_scale luminance:NO key:decodeKey waiter:shown.waiter done:present];
  } else if (shown.drawn && (samplingChanged || tintChanged ||
      !CGRectEqualToRect(shown.layer.frame, [self frame:draw host:host]))) {
    [self apply:shown.image to:shown host:host];
  }
  [self refreshAtlasPixels:shown];
}

// a tint is SrcIn: the tint color through the image's alpha. a repeat tiles
// the image at its own pixels from the box origin.
- (void)apply:(UIImage*)image to:(PeachImageNode*)shown host:(CALayer*)host {
  shown.image = image;
  shown.atlasPixels = nullptr;
  [self setAtlasPixels:nullptr forNode:shown.node];
  const auto& draw = shown.draw;
  CALayer* layer = shown.layer;
  layer.frame = [self frame:draw host:host];
  if (!image) {
    shown.animation.image = nil;
    [shown.animation.layer removeFromSuperlayer];
    shown.animation = nil;
    layer.mask = nil;
    layer.contents = nil;
    layer.backgroundColor = nil;
    return;
  }
  UIColor* tint = draw.tint[3] < 0 ? nil : [UIColor colorWithRed:draw.tint[0] green:draw.tint[1]
    blue:draw.tint[2] alpha:draw.tint[3]];
#if PEACH_PLAIN_IOS
  const BOOL animated = [image isKindOfClass:PeachAnimatedImage.class];
#else
  const BOOL animated = [image conformsToProtocol:@protocol(RCTAnimatedImage)];
#endif
  if (!draw.repeat && animated) {
#if PEACH_PLAIN_IOS
    if (!shown.animation) shown.animation = [PeachImagePlayback new];
    shown.animation.layer.frame = layer.bounds;
#else
    if (!shown.animation) shown.animation = [RCTUIImageViewAnimated new];
    shown.animation.frame = layer.bounds;
#endif
    CALayer* frames = shown.animation.layer;
    PeachApplyImageSampling(frames, shown.pixelated);
    layer.contents = nil;
    layer.backgroundColor = tint.CGColor;
    if (tint) {
      [frames removeFromSuperlayer];
      layer.mask = frames;
    } else {
      layer.mask = nil;
      if (frames.superlayer != layer) [layer addSublayer:frames];
    }
    shown.animation.image = image;
    shown.drawn = YES;
    return;
  }
  if (shown.animation) {
    CALayer* frames = shown.animation.layer;
    if (layer.mask == frames) layer.mask = nil;
    [frames removeFromSuperlayer];
    shown.animation.image = nil;
    shown.animation = nil;
  }
  CALayer* source = layer;
  if (tint) {
    if (!layer.mask) layer.mask = [CALayer layer];
    source = layer.mask;
    source.frame = layer.bounds;
    layer.contents = nil;
    layer.backgroundColor = tint.CGColor;
  } else {
    layer.mask = nil;
    layer.backgroundColor = nil;
  }
  if (draw.repeat) {
    source.contents = nil;
    source.backgroundColor = [UIColor colorWithPatternImage:image].CGColor;
  } else {
    source.backgroundColor = nil;
    source.contents = (__bridge id)image.CGImage;
    PeachApplyImageSampling(source, shown.pixelated);
  }
  shown.drawn = YES;
  PeachDrawnRowContentsChanged(source);
  [self refreshAtlasPixels:shown];
}

- (BOOL)decodingUnder:(CALayer*)layer {
  for (PeachImageNode* shown in _nodes.objectEnumerator) {
    if (shown.drawn) continue;
    for (CALayer* at = shown.host; at; at = at.superlayer)
      if (at == layer) return YES;
  }
  return NO;
}

- (void)forget:(peach_node)node {
  PeachImageNode* shown = _nodes[@(node)];
  if (!shown) return;
  [self setAtlasPixels:nullptr forNode:node];
  [PeachImageStore.shared cancel:shown.key waiter:shown.waiter];
  shown.animation.image = nil;
  [shown.layer removeFromSuperlayer];
  [shown.viewport removeFromSuperlayer];
  shown.image = nil;
  shown.layer.contents = nil;
  shown.layer.mask = nil;
  shown.layer.backgroundColor = nil;
  [_nodes removeObjectForKey:@(node)];
}
@end
