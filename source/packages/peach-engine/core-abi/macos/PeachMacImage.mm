#import "PeachMacImage.h"
#include "../paint/svg_images.h"
#import <ImageIO/ImageIO.h>
#include <cmath>
#include <dlfcn.h>

@interface PeachMacDecodedImage ()
@property(nonatomic, readonly) NSUInteger byteCount;
@end

@implementation PeachMacDecodedImage
- (instancetype)initWithPixels:(CGImageRef)pixels {
  if ((self = [super init])) {
    _pixelSize = CGSizeMake(CGImageGetWidth(pixels), CGImageGetHeight(pixels));
    _image = [[NSImage alloc] initWithCGImage:pixels size:_pixelSize];
    if (!_image) return nil;
    _byteCount = CGImageGetBytesPerRow(pixels) * CGImageGetHeight(pixels);
  }
  return self;
}
@end

namespace {
// core animation otherwise converts high-depth images (opaque or alpha) during the first frame that presents them
CGImageRef prepareDisplayImage(CGImageRef pixels) {
  CGColorSpaceRef space = CGImageGetColorSpace(pixels);
  if (!space || CGImageGetBitsPerComponent(pixels) != 16 ||
      (CGImageGetBitmapInfo(pixels) & kCGBitmapFloatComponents) ||
      CGColorSpaceGetModel(space) != kCGColorSpaceModelRGB || CGColorSpaceIsHDR(space) ||
      CGColorSpaceUsesExtendedRange(space)) return nullptr;
  if (CGImageGetAlphaInfo(pixels) == kCGImageAlphaOnly) return nullptr;

  const size_t width = CGImageGetWidth(pixels), height = CGImageGetHeight(pixels);
  CVPixelBufferRef buffer = nullptr;
  NSDictionary* attributes = @{(id)kCVPixelBufferIOSurfacePropertiesKey: @{}};
  if (CVPixelBufferCreate(nullptr, width, height, kCVPixelFormatType_64RGBALE,
      (__bridge CFDictionaryRef)attributes, &buffer) != kCVReturnSuccess) return nullptr;
  CGImageRef prepared = nullptr;
  if (CVPixelBufferLockBaseAddress(buffer, 0) == kCVReturnSuccess) {
    CGContextRef context = CGBitmapContextCreate(CVPixelBufferGetBaseAddress(buffer), width, height, 16,
      CVPixelBufferGetBytesPerRow(buffer), space, uint32_t(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder16Little);
    if (context) {
      CGContextSetBlendMode(context, kCGBlendModeCopy);
      CGContextDrawImage(context, CGRectMake(0, 0, width, height), pixels);
      CGContextRelease(context);
    }
    CVPixelBufferUnlockBaseAddress(buffer, 0);
    if (context) {
      CVBufferSetAttachment(buffer, kCVImageBufferCGColorSpaceKey, space, kCVAttachmentMode_ShouldPropagate);
      using CreateImage = OSStatus (*)(CVPixelBufferRef, CFDictionaryRef, CGImageRef*);
      static auto createImage = []() -> CreateImage {
        void* vt = dlopen("/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox", RTLD_LAZY);
        return vt ? reinterpret_cast<CreateImage>(dlsym(vt, "VTCreateCGImageFromCVPixelBuffer")) : nullptr;
      }();
      if (createImage) createImage(buffer, nullptr, &prepared);
    }
  }
  CVPixelBufferRelease(buffer);
  return prepared;
}

CGImageRef decodeStraightAlpha(CGImageSourceRef source) {
  NSDictionary* metadata = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr));
  if (![metadata[(id)kCGImagePropertyHasAlpha] boolValue] ||
      [metadata[(id)kCGImagePropertyOrientation] integerValue] > 1) return nullptr;
  CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
  if (!image) return nullptr;
  const auto alpha = CGImageGetAlphaInfo(image);
  CGImageRef decoded = nullptr;
  if (alpha == kCGImageAlphaFirst || alpha == kCGImageAlphaLast) {
    // a full-size thumbnail rounds straight alpha to premultiplied bytes. keep the source samples.
    CFDataRef samples = CGDataProviderCopyData(CGImageGetDataProvider(image));
    CGDataProviderRef provider = samples ? CGDataProviderCreateWithCFData(samples) : nullptr;
    if (provider) {
      decoded = CGImageCreate(CGImageGetWidth(image), CGImageGetHeight(image), CGImageGetBitsPerComponent(image),
          CGImageGetBitsPerPixel(image), CGImageGetBytesPerRow(image), CGImageGetColorSpace(image),
          CGImageGetBitmapInfo(image), provider, CGImageGetDecode(image), CGImageGetShouldInterpolate(image),
          CGImageGetRenderingIntent(image));
      CGDataProviderRelease(provider);
    }
    if (samples) CFRelease(samples);
  }
  CGImageRelease(image);
  return decoded;
}

PeachMacDecodedImage* decodeMacImage(NSData* data, double maxPixels, bool originalPixels) {
  if (!data.length) return nil;
  CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr);
  if (!source) return nil;
  NSMutableDictionary* options = [@{
    (id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
    (id)kCGImageSourceCreateThumbnailWithTransform: @YES,
    (id)kCGImageSourceShouldCacheImmediately: @YES,
  } mutableCopy];
  if (maxPixels > 0 && std::isfinite(maxPixels))
    options[(id)kCGImageSourceThumbnailMaxPixelSize] = @(std::ceil(maxPixels));
  CGImageRef cgImage = originalPixels ? decodeStraightAlpha(source) : nullptr;
  if (!cgImage) cgImage = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
  CFRelease(source);
  if (!cgImage) return nil;
  CGImageRef prepared = prepareDisplayImage(cgImage);
  PeachMacDecodedImage* decoded = [[PeachMacDecodedImage alloc] initWithPixels:prepared ?: cgImage];
  if (prepared) CGImageRelease(prepared);
  CGImageRelease(cgImage);
  return decoded;
}

NSString* decodeCacheKey(NSString* address, double maxPixels) {
  return [NSString stringWithFormat:@"%.0f:%@", maxPixels > 0 && std::isfinite(maxPixels) ? std::ceil(maxPixels) : 0.0, address];
}
}

// a download can serve several decode sizes, each shared by several views.
@interface PeachMacImageLoad : NSObject
@property(nonatomic, copy) dispatch_block_t cancel;
@end

@implementation PeachMacImageLoad {
  __weak NSMutableDictionary* _pending;
  id<NSCopying> _key;
  NSMutableArray* _callbacks;
}
- (instancetype)initWithKey:(id<NSCopying>)key pending:(NSMutableDictionary*)pending {
  if ((self = [super init])) {
    _pending = pending;
    _key = key;
    _callbacks = [NSMutableArray array];
    pending[key] = self;
  }
  return self;
}
- (NSArray*)finish {
  if (!_pending) return nil;
  [_pending removeObjectForKey:_key];
  _pending = nil;
  _cancel = nil;
  return _callbacks;
}
- (dispatch_block_t)subscribe:(id)callback {
  id waiter = [callback copy];
  [_callbacks addObject:waiter];
  return ^{
    if (!self->_pending) return;
    [self->_callbacks removeObjectIdenticalTo:waiter];
    if (self->_callbacks.count) return;
    dispatch_block_t cancel = self.cancel;
    [self finish];
    if (cancel) cancel();
  };
}
@end

@implementation PeachMacImageStore {
  NSCache<NSURLRequest*, NSData*>* _encoded;
  NSCache<NSString*, PeachMacDecodedImage*>* _decoded;
  NSMutableDictionary<NSURLRequest*, PeachMacImageLoad*>* _fetching;
  NSMutableDictionary<NSString*, PeachMacImageLoad*>* _decoding;
  dispatch_queue_t _decodeQueue;
  dispatch_queue_t _prefetchQueue;
}
+ (instancetype)shared {
  static PeachMacImageStore* store;
  static dispatch_once_t once;
  dispatch_once(&once, ^{ store = [PeachMacImageStore new]; });
  return store;
}
- (instancetype)init {
  if ((self = [super init])) {
    _encoded = [NSCache new];
    _encoded.totalCostLimit = 32u << 20;
    _decoded = [NSCache new];
    _decoded.totalCostLimit = 96u << 20;
    _fetching = [NSMutableDictionary dictionary];
    _decoding = [NSMutableDictionary dictionary];
    _decodeQueue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    _prefetchQueue = dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
  }
  return self;
}
- (NSMutableURLRequest*)request:(NSString*)address headers:(NSDictionary*)headers {
  // foundation treats a data url's fragment as part of the encoded bytes.
  if ([address rangeOfString:@"data:" options:NSAnchoredSearch | NSCaseInsensitiveSearch].location == 0) {
    const NSRange fragment = [address rangeOfString:@"#"];
    if (fragment.location != NSNotFound) address = [address substringToIndex:fragment.location];
  }
  NSURL* url = [address hasPrefix:@"/"] ? [NSURL fileURLWithPath:address] : [NSURL URLWithString:address relativeToURL:NSBundle.mainBundle.resourceURL];
  if (!url) return nil;
  NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
  request.allHTTPHeaderFields = headers;
  return request;
}
- (BOOL)holds:(NSString*)address {
  NSURLRequest* request = [self request:address headers:nil];
  return (request && [_encoded objectForKey:request] != nil) ||
         [_decoded objectForKey:decodeCacheKey(address, 0)] != nil;
}
+ (CGSize)size:(NSData*)data {
  if (auto svg = peach_core_impl::decodeSvg(static_cast<const uint8_t*>(data.bytes), data.length, {})) {
    const auto size = svg->size();
    return CGSizeMake(size.width(), size.height());
  }
  CGImageSourceRef source = data ? CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr) : nullptr;
  if (!source) return CGSizeZero;
  NSDictionary* properties = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr));
  CFRelease(source);
  const double width = [properties[(id)kCGImagePropertyPixelWidth] doubleValue];
  const double height = [properties[(id)kCGImagePropertyPixelHeight] doubleValue];
  const NSInteger orientation = [properties[(id)kCGImagePropertyOrientation] integerValue];
  return orientation >= 5 && orientation <= 8 ? CGSizeMake(height, width) : CGSizeMake(width, height);
}
- (dispatch_block_t)fetch:(NSString*)address headers:(NSDictionary*)headers done:(void (^)(NSData*, NSError*))done {
  NSURLRequest* request = [self request:address headers:headers];
  if (!request) {
    done(nil, [NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorBadURL userInfo:@{NSLocalizedDescriptionKey: @"invalid image URL"}]);
    return nil;
  }
  NSData* cached = [_encoded objectForKey:request];
  if (cached) { done(cached, nil); return nil; }
  if (PeachMacImageLoad* pending = _fetching[request]) return [pending subscribe:done];
  auto* load = [[PeachMacImageLoad alloc] initWithKey:request pending:_fetching];
  void (^finish)(NSData*, NSError*) = ^(NSData* bytes, NSError* error) {
    dispatch_async(dispatch_get_main_queue(), ^{
      NSArray* callbacks = [load finish];
      if (!callbacks) return;
      if (bytes && !error) {
        NSUInteger length = request.URL.absoluteString.length;
        NSDictionary<NSString*, NSString*>* fields = request.allHTTPHeaderFields;
        for (NSString* field in fields) length += field.length + fields[field].length;
        const NSUInteger cost = 128 + bytes.length + length * sizeof(unichar);
        if (cost <= self->_encoded.totalCostLimit) [self->_encoded setObject:bytes forKey:request cost:cost];
      }
      for (void (^callback)(NSData*, NSError*) in callbacks) callback(error ? nil : bytes, error);
    });
  };
  if (request.URL.isFileURL) {
    dispatch_async(_prefetchQueue, ^{
      NSError* error;
      NSData* data = [NSData dataWithContentsOfURL:request.URL options:NSDataReadingMappedIfSafe error:&error];
      finish(data, error);
    });
  } else {
    NSURLSessionDataTask* task = [NSURLSession.sharedSession dataTaskWithRequest:request completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
      if (!error && [response isKindOfClass:NSHTTPURLResponse.class] && static_cast<NSHTTPURLResponse*>(response).statusCode >= 400)
        error = [NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorBadServerResponse userInfo:@{NSLocalizedDescriptionKey: @"image request failed"}];
      finish(data, error);
    }];
    load.cancel = ^{ [task cancel]; };
    [task resume];
  }
  return [load subscribe:done];
}
- (dispatch_block_t)decode:(NSString*)address data:(NSData*)data maxPixels:(double)maxPixels
                     queue:(dispatch_queue_t)queue done:(void (^)(NSData*, PeachMacDecodedImage*))done {
  NSString* key = decodeCacheKey(address, maxPixels);
  if (PeachMacDecodedImage* decoded = [_decoded objectForKey:key]) {
    NSURLRequest* request = [self request:address headers:nil];
    done(data ?: (request ? [_encoded objectForKey:request] : nil), decoded);
    return nil;
  }
  if (PeachMacImageLoad* pending = _decoding[key]) return [pending subscribe:done];
  auto* load = [[PeachMacImageLoad alloc] initWithKey:key pending:_decoding];
  dispatch_block_t cancel = [load subscribe:done];
  auto finish = ^(NSData* bytes, PeachMacDecodedImage* decoded) {
    NSArray* callbacks = [load finish];
    if (!callbacks) return;
    const NSUInteger cost = 128 + decoded.byteCount + key.length * sizeof(unichar);
    if (decoded && cost <= self->_decoded.totalCostLimit) [self->_decoded setObject:decoded forKey:key cost:cost];
    for (void (^callback)(NSData*, PeachMacDecodedImage*) in callbacks) callback(bytes, decoded);
  };
  auto decode = ^(NSData* bytes, NSError*) {
    if (!bytes.length) return finish(bytes, nil);
    dispatch_block_t work = dispatch_block_create(dispatch_block_flags_t{}, ^{
      PeachMacDecodedImage* decoded = decodeMacImage(bytes, maxPixels, data != nil);
      dispatch_async(dispatch_get_main_queue(), ^{ finish(bytes, decoded); });
    });
    load.cancel = ^{ dispatch_block_cancel(work); };
    dispatch_async(queue, work);
  };
  if (data) decode(data, nil);
  else if (dispatch_block_t fetch = [self fetch:address headers:nil done:decode]) load.cancel = fetch;
  if (!load.cancel) return nil;
  return cancel;
}
- (dispatch_block_t)load:(NSString*)address data:(NSData*)data done:(void (^)(NSData*, PeachMacDecodedImage*))done {
  return [self decode:address data:data maxPixels:0 queue:_decodeQueue done:done];
}
- (void)sizeForAddress:(NSString*)address headers:(NSDictionary*)headers done:(void (^)(CGSize, NSError*))done {
  [self fetch:address headers:headers done:^(NSData* bytes, NSError* error) {
    if (error || !bytes.length) {
      done(CGSizeZero, error);
      return;
    }
    dispatch_async(self->_decodeQueue, ^{
      const CGSize dimensions = [PeachMacImageStore size:bytes];
      dispatch_async(dispatch_get_main_queue(), ^{ done(dimensions, nil); });
    });
  }];
}
- (void)prefetch:(NSString*)address maxPixels:(double)maxPixels done:(void (^)(BOOL))done {
  if (!address.length) {
    if (done) done(NO);
    return;
  }
  [self decode:address data:nil maxPixels:maxPixels queue:_prefetchQueue
          done:^(NSData* bytes, PeachMacDecodedImage* decoded) {
    if (done) done(decoded != nil || bytes.length > 0);
  }];
}
@end

#import <objc/message.h>

NSColor* PeachMacColor(id value) {
  if (!value || value == NSNull.null) return NSColor.labelColor;
  if ([value isKindOfClass:NSNumber.class]) {
    const uint32_t argb = [value unsignedIntValue];
    return [NSColor colorWithSRGBRed:((argb >> 16) & 255) / 255.0 green:((argb >> 8) & 255) / 255.0 blue:(argb & 255) / 255.0 alpha:(argb >> 24) / 255.0];
  }
  for (NSString* name in value[@"semantic"]) {
    if (!name.length || [name containsString:@":"]) continue;
    NSColor* named = [NSColor colorNamed:name];
    if (named) return named;
    SEL selector = NSSelectorFromString([name hasSuffix:@"Color"] ? name : [name stringByAppendingString:@"Color"]);
    if ([NSColor respondsToSelector:selector]) {
      id color = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(NSColor.class, selector);
      if ([color isKindOfClass:NSColor.class]) return color;
    }
  }
  NSDictionary* dynamic = value[@"dynamic"];
  if (dynamic) return [NSColor colorWithName:nil dynamicProvider:^NSColor*(NSAppearance* appearance) {
    NSString* match = [appearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua, NSAppearanceNameAccessibilityHighContrastAqua, NSAppearanceNameAccessibilityHighContrastDarkAqua]];
    const BOOL dark = [match isEqualToString:NSAppearanceNameDarkAqua] || [match isEqualToString:NSAppearanceNameAccessibilityHighContrastDarkAqua];
    const BOOL contrast = [match isEqualToString:NSAppearanceNameAccessibilityHighContrastAqua] || [match isEqualToString:NSAppearanceNameAccessibilityHighContrastDarkAqua];
    return PeachMacColor((contrast ? dynamic[dark ? @"highContrastDark" : @"highContrastLight"] : nil) ?: dynamic[dark ? @"dark" : @"light"]);
  }];
  [NSException raise:NSInvalidArgumentException format:@"unsupported AppKit color %@", value];
  return nil;
}

#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace {
struct CachedMacSymbol {
  CGImageRef image = nullptr;
  CGSize intrinsic = CGSizeZero;
};

struct PersistedMacSymbol {
  std::string key;
  double intrinsicW = 0;
  double intrinsicH = 0;
  uint32_t pxW = 0;
  uint32_t pxH = 0;
  const uint8_t* borrowedPixels = nullptr;
  std::vector<uint8_t> ownedPixels;
};

constexpr char kSymbolCacheMagic[4] = {'P', 'M', 'S', 'Y'};
constexpr uint32_t kSymbolCacheVersion = 2;
constexpr size_t kSymbolCacheMaxEntries = 256;
constexpr size_t kSymbolCacheMaxBytes = 4u << 20;
constexpr uint32_t kSymbolCacheMaxDim = 512;

CGColorSpaceRef macSymbolColorSpace() {
  static CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
  return cs;
}

NSString* macSymbolCacheDirectory() {
  NSURL* caches = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
  NSString* bundleId = NSBundle.mainBundle.bundleIdentifier;
  if (!caches || !bundleId.length) return nil;
  return [caches URLByAppendingPathComponent:bundleId isDirectory:YES].path;
}

NSString* macSymbolCacheFilePath() {
  NSString* dir = macSymbolCacheDirectory();
  return dir ? [dir stringByAppendingPathComponent:@"peach-mac-symbols-v1.bin"] : nil;
}

std::string macSymbolOSVersion() {
  NSString* ver = NSProcessInfo.processInfo.operatingSystemVersionString;
  return ver.UTF8String ? std::string(ver.UTF8String) : std::string();
}

struct MacSymbolStore {
  std::unordered_map<std::string, CachedMacSymbol> map;
  std::vector<PersistedMacSymbol> persisted;
  size_t persistedBytes = 0;
  NSData* backingData = nil;
  bool flushScheduled = false;
};

MacSymbolStore& macSymbolStore() {
  static auto* store = [] {
    auto* s = new MacSymbolStore();
    NSString* path = macSymbolCacheFilePath();
    NSData* data = path ? [NSData dataWithContentsOfFile:path] : nil;
    if (!data || data.length < 16 || data.length > kSymbolCacheMaxBytes) return s;
    const auto* bytes = static_cast<const uint8_t*>(data.bytes);
    const size_t total = data.length;
    size_t offset = 0;
    auto readExact = [&](void* dst, size_t n) -> bool {
      if (offset + n > total) return false;
      std::memcpy(dst, bytes + offset, n);
      offset += n;
      return true;
    };
    char magic[4]{};
    uint32_t version = 0, osLen = 0, count = 0;
    if (!readExact(magic, 4) || std::memcmp(magic, kSymbolCacheMagic, 4) != 0) return s;
    if (!readExact(&version, 4) || version != kSymbolCacheVersion) return s;
    if (!readExact(&osLen, 4) || osLen > 256 || offset + osLen > total) return s;
    const std::string expectedOS = macSymbolOSVersion();
    if (osLen != expectedOS.size() || std::memcmp(bytes + offset, expectedOS.data(), osLen) != 0) return s;
    offset += osLen;
    if (!readExact(&count, 4) || count > kSymbolCacheMaxEntries) return s;
    // keep the file buffer alive for the process lifetime so CGImages reference it zero-copy
    s->backingData = data;
    s->map.reserve(count);
    s->persisted.reserve(count);
    CGColorSpaceRef cs = macSymbolColorSpace();
    for (uint32_t i = 0; i < count; ++i) {
      uint16_t keyLen = 0;
      double intrinsicW = 0, intrinsicH = 0;
      uint32_t pxW = 0, pxH = 0;
      if (!readExact(&keyLen, 2) || keyLen == 0 || offset + keyLen > total) break;
      std::string key(reinterpret_cast<const char*>(bytes + offset), keyLen);
      offset += keyLen;
      if (!readExact(&intrinsicW, 8) || !readExact(&intrinsicH, 8) ||
          !readExact(&pxW, 4) || !readExact(&pxH, 4)) break;
      if (pxW == 0 || pxH == 0 || pxW > kSymbolCacheMaxDim || pxH > kSymbolCacheMaxDim) break;
      const size_t pixelBytes = size_t(pxW) * size_t(pxH) * 4;
      if (offset + pixelBytes > total) break;
      const uint8_t* pixelPtr = bytes + offset;
      offset += pixelBytes;
      CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, pixelPtr, pixelBytes, nullptr);
      CGImageRef image = provider
        ? CGImageCreate(pxW, pxH, 8, 32, size_t(pxW) * 4, cs,
            kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host,
            provider, nullptr, false, kCGRenderingIntentDefault)
        : nullptr;
      if (provider) CGDataProviderRelease(provider);
      if (!image) continue;
      s->map.emplace(key, CachedMacSymbol{image, CGSizeMake(intrinsicW, intrinsicH)});
      PersistedMacSymbol rec;
      rec.key = std::move(key);
      rec.intrinsicW = intrinsicW;
      rec.intrinsicH = intrinsicH;
      rec.pxW = pxW;
      rec.pxH = pxH;
      rec.borrowedPixels = pixelPtr;
      s->persistedBytes += pixelBytes;
      s->persisted.push_back(std::move(rec));
    }
    return s;
  }();
  return *store;
}

void scheduleMacSymbolDiskFlush(MacSymbolStore& store) {
  if (store.flushScheduled) return;
  store.flushScheduled = true;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(0.25 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
    MacSymbolStore& s = macSymbolStore();
    s.flushScheduled = false;
    NSString* dir = macSymbolCacheDirectory();
    NSString* path = macSymbolCacheFilePath();
    if (!dir || !path || s.persisted.empty()) return;
    const std::string osVer = macSymbolOSVersion();
    const uint32_t osLen = uint32_t(osVer.size());
    const uint32_t count = uint32_t(s.persisted.size());
    NSMutableData* out = [NSMutableData dataWithCapacity:s.persistedBytes + count * 64 + 64];
    [out appendBytes:kSymbolCacheMagic length:4];
    [out appendBytes:&kSymbolCacheVersion length:4];
    [out appendBytes:&osLen length:4];
    [out appendBytes:osVer.data() length:osLen];
    [out appendBytes:&count length:4];
    for (const auto& rec : s.persisted) {
      const uint16_t keyLen = uint16_t(rec.key.size());
      const size_t pixelBytes = size_t(rec.pxW) * size_t(rec.pxH) * 4;
      const uint8_t* ptr = rec.borrowedPixels ?: rec.ownedPixels.data();
      if (!ptr) continue;
      [out appendBytes:&keyLen length:2];
      [out appendBytes:rec.key.data() length:keyLen];
      [out appendBytes:&rec.intrinsicW length:8];
      [out appendBytes:&rec.intrinsicH length:8];
      [out appendBytes:&rec.pxW length:4];
      [out appendBytes:&rec.pxH length:4];
      [out appendBytes:ptr length:pixelBytes];
    }
    NSData* snapshot = [out copy];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
      NSString* tmp = [path stringByAppendingFormat:@".tmp.%d", int(getpid())];
      if ([snapshot writeToFile:tmp atomically:NO]) {
        if (rename(tmp.fileSystemRepresentation, path.fileSystemRepresentation) != 0)
          unlink(tmp.fileSystemRepresentation);
      }
    });
  });
}

CachedMacSymbol renderCachedMacSymbol(NSString* name, CGFloat size, NSColor* color, CGFloat scale, NSAppearance* appearance) {
  if (!name.length) return {};
  __block CGFloat r = 0, g = 0, b = 0, a = 1;
  NSColor* effective = color ?: NSColor.labelColor;
  // avoid performAsCurrentDrawingAppearance when the color is already resolved sRGB
  if (effective.type == NSColorTypeComponentBased && effective.colorSpace == NSColorSpace.sRGBColorSpace) {
    [effective getRed:&r green:&g blue:&b alpha:&a];
  } else {
    NSAppearance* resolvedAppearance = appearance ?: NSAppearance.currentDrawingAppearance;
    auto resolveColor = ^{
      NSColor* srgb = [effective colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
      if (srgb) [srgb getRed:&r green:&g blue:&b alpha:&a];
    };
    if (resolvedAppearance) [resolvedAppearance performAsCurrentDrawingAppearance:resolveColor];
    else resolveColor();
  }

  const int r8 = int(std::lround(r * 255.0));
  const int g8 = int(std::lround(g * 255.0));
  const int b8 = int(std::lround(b * 255.0));
  const int a8 = int(std::lround(a * 255.0));
  const int sz10 = int(std::lround(size * 10.0));
  const int sc10 = int(std::lround(std::max<CGFloat>(1.0, scale) * 10.0));
  char keyBuf[256];
  const int len = snprintf(keyBuf, sizeof(keyBuf), "%s|%d|%d,%d,%d,%d|%d",
    name.UTF8String ?: "", sz10, r8, g8, b8, a8, sc10);
  const std::string key(keyBuf, len > 0 ? std::min<size_t>(len, sizeof(keyBuf) - 1) : 0);
  auto& store = macSymbolStore();
  if (auto found = store.map.find(key); found != store.map.end()) return found->second;

  static NSMutableDictionary<NSString*, NSImage*>* baseSymbols = [NSMutableDictionary dictionary];
  NSImage* base = baseSymbols[name];
  if (!base) {
    base = [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
    if (!base) return {};
    baseSymbols[name] = base;
  }
  // appkit applies a palette color's alpha twice, so the symbol tints opaque and draws at the alpha once
  NSColor* tint = [NSColor colorWithSRGBRed:r green:g blue:b alpha:1];
  NSImageSymbolConfiguration* sizeCfg = [NSImageSymbolConfiguration configurationWithPointSize:size weight:NSFontWeightRegular];
  NSImageSymbolConfiguration* tintCfg = [NSImageSymbolConfiguration configurationWithPaletteColors:@[tint]];
  NSImage* configured = [base imageWithSymbolConfiguration:[sizeCfg configurationByApplyingConfiguration:tintCfg]]
    ?: [base imageWithSymbolConfiguration:sizeCfg] ?: base;
  const CGSize intrinsic = configured.size;
  const int pxW = std::max(1, int(std::ceil(intrinsic.width * std::max<CGFloat>(1.0, scale))));
  const int pxH = std::max(1, int(std::ceil(intrinsic.height * std::max<CGFloat>(1.0, scale))));
  const size_t rowBytes = size_t(pxW) * 4;
  CGContextRef ctx = CGBitmapContextCreate(nullptr, pxW, pxH, 8, rowBytes, macSymbolColorSpace(),
    kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
  CGImageRef raster = nullptr;
  if (ctx) {
    const CGFloat s = std::max<CGFloat>(1.0, scale);
    CGContextScaleCTM(ctx, s, s);
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:ctx flipped:NO];
    [configured drawInRect:NSMakeRect(0, 0, intrinsic.width, intrinsic.height)
                  fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:a];
    [NSGraphicsContext restoreGraphicsState];
    raster = CGBitmapContextCreateImage(ctx);
    const uint8_t* raw = static_cast<const uint8_t*>(CGBitmapContextGetData(ctx));
    const size_t pixelBytes = rowBytes * size_t(pxH);
    if (raster && raw && pxW <= int(kSymbolCacheMaxDim) && pxH <= int(kSymbolCacheMaxDim) &&
        store.persisted.size() < kSymbolCacheMaxEntries &&
        store.persistedBytes + pixelBytes <= kSymbolCacheMaxBytes) {
      PersistedMacSymbol rec;
      rec.key = key;
      rec.intrinsicW = intrinsic.width;
      rec.intrinsicH = intrinsic.height;
      rec.pxW = uint32_t(pxW);
      rec.pxH = uint32_t(pxH);
      rec.ownedPixels.assign(raw, raw + pixelBytes);
      store.persistedBytes += pixelBytes;
      store.persisted.push_back(std::move(rec));
      scheduleMacSymbolDiskFlush(store);
    }
    CGContextRelease(ctx);
  }
  CachedMacSymbol entry{raster, intrinsic};
  store.map.emplace(key, entry);
  return entry;
}
}  // namespace

@implementation PeachMacSymbol {
  NSString* _systemName;
  CGFloat _size;
  BOOL _fit;
  NSColor* _tintColor;
  NSColor* _resolvedTintColor;
}
- (CGSize)fittingSize { return CGSizeMake(_size, _size); }
- (void)configure:(NSDictionary*)props {
  _systemName = [props[@"systemName"] isKindOfClass:NSString.class] ? [props[@"systemName"] copy] : nil;
  _size = props[@"size"] ? [props[@"size"] doubleValue] : 16;
  _fit = [props[@"fitToBounds"] boolValue];
  id tintColor = props[@"tintColor"];
  _cssTintColor = [tintColor isKindOfClass:NSString.class] ? [tintColor copy] : nil;
  _tintColor = _cssTintColor ? nil : PeachMacColor(tintColor);
}
- (void)setResolvedTintColor:(NSColor*)color {
  _resolvedTintColor = color;
}
- (void)renderIntoLayer:(CALayer*)layer bounds:(CGRect)bounds scale:(CGFloat)scale appearance:(NSAppearance*)appearance {
  NSColor* color = _cssTintColor ? (_resolvedTintColor ?: NSColor.labelColor) : (_tintColor ?: NSColor.labelColor);
  const CachedMacSymbol entry = renderCachedMacSymbol(_systemName, _size, color, scale, appearance);
  if (!entry.image) {
    layer.contents = nil;
    return;
  }
  if ((__bridge CGImageRef)layer.contents != entry.image) layer.contents = (__bridge id)entry.image;
  const CGFloat s = std::max<CGFloat>(1.0, scale);
  if (layer.contentsScale != s) layer.contentsScale = s;
  NSString* gravity = _fit ? kCAGravityResizeAspect : kCAGravityResize;
  if (![layer.contentsGravity isEqualToString:gravity]) layer.contentsGravity = gravity;
  const CGRect target = _fit
    ? bounds
    : CGRectMake((bounds.size.width - entry.intrinsic.width) * 0.5,
                 (bounds.size.height - entry.intrinsic.height) * 0.5,
                 entry.intrinsic.width, entry.intrinsic.height);
  if (!CGRectEqualToRect(layer.frame, target)) layer.frame = target;
}
@end
