// the pictures that layers alike share, held against each other and against those drawn anew.
#include "core-abi/ios/PeachLayerImages.h"
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
struct Box {
  std::string name;
  CGSize size;
  CGFloat radius;
  // the side at the bottom, whose neighbors are bare
  CGFloat width;
  double color[4];
  CGFloat scale;
};

[[noreturn]] void fail(const Box& box, const char* what) {
  std::printf("failed: %s: %s\n", box.name.c_str(), what);
  std::exit(1);
}

CALayer* faceOf(const Box& box) {
  const CGFloat right = box.size.width, bottom = box.size.height;
  UIBezierPath* ring = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(0, 0, right, bottom) cornerRadius:box.radius];
  [ring appendPath:[UIBezierPath bezierPathWithRoundedRect:CGRectMake(0, 0, right, bottom - box.width) cornerRadius:box.radius]];
  UIBezierPath* edge = [UIBezierPath bezierPath];
  [edge moveToPoint:CGPointMake(right, bottom)];
  [edge addLineToPoint:CGPointMake(0, bottom)];
  [edge addLineToPoint:CGPointMake(0, bottom - box.radius)];
  [edge addLineToPoint:CGPointMake(right, bottom - box.radius)];
  [edge closePath];
  CALayer* face = PeachBorderFace(edge, ring, box.color, box.scale);
  if (!face.contents) fail(box, "its side has no picture");
  return face;
}

NSData* pixelsOf(CALayer* face) {
  return CFBridgingRelease(CGDataProviderCopyData(CGImageGetDataProvider((__bridge CGImageRef)face.contents)));
}

void checkSharing(const Box& box, const std::vector<Box>& others) {
  CALayer* face = faceOf(box);
  CALayer* alike = faceOf(box);
  if (alike == face) fail(box, "two boxes share a layer");
  if (alike.contents != face.contents) fail(box, "two boxes alike draw a picture each");
  for (const Box& other : others)
    if (faceOf(other).contents == face.contents) fail(other, "it shows the picture of another box");

  NSData* kept = pixelsOf(face);
  PeachLayerImages().clear();
  CALayer* anew = faceOf(box);
  if (anew.contents == face.contents) fail(box, "a cleared picture is still shared");
  if (![pixelsOf(anew) isEqualToData:kept]) fail(box, "its picture drawn again holds other pixels");
}

void checkLimit(const Box& box) {
  auto& images = PeachLayerImages();
  images.clear();
  const Box forgotten{"a row out of use", {301, 60}, 12, 2, {0, 0, 0, 1}, 3};
  const id first = faceOf(box).contents, second = faceOf(forgotten).contents;
  CGFloat width = forgotten.size.width;
  for (size_t kept = 0; images.map.size() > kept;) {
    kept = images.map.size();
    faceOf(box);
    faceOf({"one of many", {++width, 60}, 12, 2, {0, 0, 0, 1}, 3});
    if (images.totalCost > PeachLayerImageCache::kLimit) fail(box, "the pictures kept outgrow their limit");
  }
  if (faceOf(box).contents != first) fail(box, "a picture in use leaves before one that is not");
  if (faceOf(forgotten).contents == second) fail(forgotten, "its picture stays though it was shown longest ago");
}
}  // namespace

int main() {
  @autoreleasepool {
    const Box box{"a row", {300, 60}, 12, 2, {0, 0, 0, 1}, 3};
    checkSharing(box, {
      {"a wider row", {301, 60}, 12, 2, {0, 0, 0, 1}, 3},
      {"a higher row", {300, 61}, 12, 2, {0, 0, 0, 1}, 3},
      {"a rounder row", {300, 60}, 16, 2, {0, 0, 0, 1}, 3},
      {"a thicker side", {300, 60}, 12, 3, {0, 0, 0, 1}, 3},
      {"a red side", {300, 60}, 12, 2, {1, 0, 0, 1}, 3},
      {"a side seen through", {300, 60}, 12, 2, {0, 0, 0, 0.5}, 3},
      {"a coarser screen", {300, 60}, 12, 2, {0, 0, 0, 1}, 2},
    });
    checkLimit(box);
  }
  std::puts("layer-images passes");
}
