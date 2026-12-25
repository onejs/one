#pragma once
#import <UIKit/UIKit.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <list>
#include <unordered_map>
#include <vector>

// all that a layer's picture is drawn from, so that layers alike share it
using PeachImageKey = std::vector<double>;
enum class PeachLayerImage { RoundedMask, PathMask, BorderFace };

inline PeachImageKey PeachLayerImageKey(PeachLayerImage kind, std::initializer_list<double> values) {
  PeachImageKey key{double(kind)};
  key.insert(key.end(), values);
  return key;
}

inline void PeachAppendPath(PeachImageKey& key, CGPathRef path) {
  CGPathApply(path, &key, [](void* user, const CGPathElement* element) {
    static constexpr int pointCounts[] = {1, 1, 2, 3, 0};
    auto& values = *static_cast<PeachImageKey*>(user);
    values.push_back(element->type);
    for (int i = 0; i < pointCounts[element->type]; ++i)
      values.insert(values.end(), {element->points[i].x, element->points[i].y});
  });
}

struct PeachImageKeyHash {
  size_t operator()(const PeachImageKey& key) const noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (double value : key) {
      // zero equals negative zero, whose bits differ
      const double canonical = value == 0.0 ? 0.0 : value;
      uint64_t bits = 0;
      std::memcpy(&bits, &canonical, sizeof(bits));
      h ^= bits;
      h *= 1099511628211ULL;
    }
    return size_t(h ^ (h >> 33));
  }
};

struct PeachLayerImageCache {
  static constexpr size_t kLimit = 4 * 1024 * 1024;
  struct Entry {
    PeachImageKey key;
    UIImage* image;
    size_t cost;
  };
  std::list<Entry> lru;
  std::unordered_map<PeachImageKey, std::list<Entry>::iterator, PeachImageKeyHash> map;
  size_t totalCost = 0;

  UIImage* get(const PeachImageKey& key) {
    const auto it = map.find(key);
    if (it == map.end()) return nil;
    if (it->second != lru.begin()) lru.splice(lru.begin(), lru, it->second);
    return it->second->image;
  }

  void put(const PeachImageKey& key, UIImage* image, size_t cost) {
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

inline PeachLayerImageCache& PeachLayerImages() {
  static PeachLayerImageCache* cache = [] {
    auto* instance = new PeachLayerImageCache();
    [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidReceiveMemoryWarningNotification
                                                    object:nil
                                                     queue:NSOperationQueue.mainQueue
                                                usingBlock:^(NSNotification*) { instance->clear(); }];
    return instance;
  }();
  return *cache;
}

inline UIImage* PeachSharedLayerImage(const PeachImageKey& key, CGSize size, CGFloat scale, void (^draw)(CGContextRef context)) {
  auto& cache = PeachLayerImages();
  if (UIImage* shared = cache.get(key)) return shared;
  UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat defaultFormat];
  format.opaque = NO;
  format.scale = scale;
  UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
  UIImage* image = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) { draw(context.CGContext); }];
  cache.put(key, image, CGImageGetBytesPerRow(image.CGImage) * CGImageGetHeight(image.CGImage));
  return image;
}

// a border face occupies only a strip. keep its fractional coverage on the original pixel grid.
inline CALayer* PeachBorderFace(UIBezierPath* edge, UIBezierPath* ring, const double* color, CGFloat scale) {
  const CGRect box = CGPathGetPathBoundingBox(edge.CGPath);
  const CGFloat x = floor(CGRectGetMinX(box) * scale), y = floor(CGRectGetMinY(box) * scale);
  const CGFloat width = ceil(CGRectGetMaxX(box) * scale) - x;
  const CGFloat height = ceil(CGRectGetMaxY(box) * scale) - y;
  if (width <= 0 || height <= 0 || width * height > 1024 * 1024 || MAX(width, height) > 8192) return nil;
  PeachImageKey key = PeachLayerImageKey(PeachLayerImage::BorderFace, {scale, color[0], color[1], color[2], color[3]});
  PeachAppendPath(key, edge.CGPath);
  PeachAppendPath(key, ring.CGPath);
  UIImage* image = PeachSharedLayerImage(key, {width / scale, height / scale}, scale, ^(CGContextRef context) {
    CGContextTranslateCTM(context, -x / scale, -y / scale);
    CGContextAddPath(context, ring.CGPath);
    CGContextEOClip(context);
    CGContextSetFillColorWithColor(context, [UIColor colorWithRed:color[0] green:color[1] blue:color[2] alpha:color[3]].CGColor);
    CGContextAddPath(context, edge.CGPath);
    CGContextFillPath(context);
  });
  CALayer* face = [CALayer layer];
  face.frame = CGRectMake(x / scale, y / scale, CGImageGetWidth(image.CGImage) / scale,
      CGImageGetHeight(image.CGImage) / scale);
  face.contentsScale = scale;
  face.contents = (__bridge id)image.CGImage;
  return face;
}
