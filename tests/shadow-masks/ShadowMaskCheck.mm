// what core animation draws of a shadow under its mask, held against the shadow alone and the box it leaves bare.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "core-abi/mount/PeachBoxShadow.h"
#include <cstdio>
#include <cstdlib>

namespace {
constexpr int kSide = 360;
// where the box's corner stands in the picture.
constexpr int kOrigin = 100;
// what a pass offscreen may round, in steps of 255.
constexpr int kRounding = 3;

using Corners = std::array<CGSize, 4>;
using Alpha = std::vector<uint8_t>;

struct Box {
  const char* name;
  CGSize size;
  Corners corners;
  std::array<CGFloat, 4> widths;
  // x, y, blur and spread, a color, and whether it is inset, as the core hands a shadow over.
  double shadow[9];
  bool plain;
};

CGPathRef contour(CGRect rect, const Corners& corners, bool) {
  const CGFloat left = CGRectGetMinX(rect), top = CGRectGetMinY(rect), right = CGRectGetMaxX(rect), bottom = CGRectGetMaxY(rect);
  const CGPoint centers[] = {{left + corners[0].width, top + corners[0].height}, {right - corners[1].width, top + corners[1].height},
    {right - corners[2].width, bottom - corners[2].height}, {left + corners[3].width, bottom - corners[3].height}};
  CGMutablePathRef path = CGPathCreateMutable();
  for (int corner = 0; corner < 4; ++corner) {
    const CGAffineTransform place = CGAffineTransformMake(
        corners[corner].width, 0, 0, corners[corner].height, centers[corner].x, centers[corner].y);
    if (corners[corner].width > 0) CGPathAddArc(path, &place, 0, 0, 1, (corner - 2) * M_PI_2, (corner - 1) * M_PI_2, false);
    else if (corner) CGPathAddLineToPoint(path, nullptr, centers[corner].x, centers[corner].y);
    else CGPathMoveToPoint(path, nullptr, centers[corner].x, centers[corner].y);
  }
  CGPathCloseSubpath(path);
  return path;
}

Alpha filled(CGRect rect, const Corners& corners) {
  Alpha pixels(kSide * kSide);
  CGContextRef context = CGBitmapContextCreate(pixels.data(), kSide, kSide, 8, kSide, nullptr, kCGImageAlphaOnly);
  CGContextConcatCTM(context, CGAffineTransformMake(1, 0, 0, -1, kOrigin, kSide - kOrigin));
  CGPathRef path = contour(rect, corners, false);
  CGContextAddPath(context, path);
  CGContextFillPath(context);
  CGPathRelease(path);
  CGContextRelease(context);
  return pixels;
}

// a layer changed within its life goes to its new values at once.
struct Unanimated {
  Unanimated() {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
  }
  ~Unanimated() { [CATransaction commit]; }
};

struct Canvas {
  id<MTLCommandQueue> queue;
  id<MTLTexture> texture;
  CARenderer* renderer;
  CALayer* root = [CALayer layer];

  Canvas() {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    MTLTextureDescriptor* asked = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                    width:kSide height:kSide mipmapped:NO];
    asked.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    asked.storageMode = MTLStorageModeShared;
    queue = [device newCommandQueue];
    texture = [device newTextureWithDescriptor:asked];
    renderer = [CARenderer rendererWithMTLTexture:texture options:@{kCARendererMetalCommandQueue: queue}];
    root.frame = CGRectMake(0, 0, kSide, kSide);
    // the box's corner stands at the root's origin.
    root.sublayerTransform = CATransform3DMakeTranslation(kOrigin, kOrigin, 0);
    renderer.layer = root;
    renderer.bounds = root.bounds;
  }

  Alpha draw(CALayer* layer) {
    {
      const Unanimated change;
      root.sublayers = @[layer];
    }
    [CATransaction flush];
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    id<MTLCommandBuffer> clear = [queue commandBuffer];
    [[clear renderCommandEncoderWithDescriptor:pass] endEncoding];
    [clear commit];
    [renderer beginFrameAtTime:0 timeStamp:nullptr];
    [renderer addUpdateRect:renderer.bounds];
    [renderer render];
    [renderer endFrame];
    id<MTLCommandBuffer> drawn = [queue commandBuffer];
    [drawn commit];
    [drawn waitUntilCompleted];
    std::vector<uint8_t> pixels(kSide * kSide * 4);
    [texture getBytes:pixels.data() bytesPerRow:kSide * 4 fromRegion:MTLRegionMake2D(0, 0, kSide, kSide) mipmapLevel:0];
    Alpha alpha(kSide * kSide);
    for (size_t at = 0; at < alpha.size(); ++at) alpha[at] = pixels[at * 4 + 3];
    return alpha;
  }
};

[[noreturn]] void fail(const Box& box, const char* what) {
  std::printf("failed: %s: %s\n", box.name, what);
  std::exit(1);
}

CALayer* shadowOf(const Box& box, CALayer* retained) {
  return PeachBoxShadow(box.shadow, 1, {CGPointZero, box.size}, box.corners, contour, box.widths, retained, true);
}

// a shadow that changes keeps its layer, whatever its mask was.
void check(Canvas& canvas, const Box& box, const Box* from = nullptr) {
  const auto& widths = box.widths;
  const bool inset = box.shadow[8] != 0;
  CALayer* shadow;
  {
    const Unanimated change;
    shadow = shadowOf(box, from ? shadowOf(*from, nil) : nil);
  }
  CALayer* mask = shadow.mask;
  const Alpha masked = canvas.draw(shadow);
  {
    const Unanimated change;
    shadow.mask = nil;
  }
  const Alpha whole = canvas.draw(shadow);

  Corners corners = box.corners;
  for (int corner = 0; corner < 4; ++corner) {
    corners[corner].width = std::max(CGFloat(0), corners[corner].width - widths[corner == 0 || corner == 3 ? 3 : 1]);
    corners[corner].height = std::max(CGFloat(0), corners[corner].height - widths[corner < 2 ? 0 : 2]);
  }
  const Alpha inside = filled(CGRectMake(widths[3], widths[0], box.size.width - widths[1] - widths[3],
                                         box.size.height - widths[0] - widths[2]), corners);
  int drawn = 0;
  for (int y = 1; y < kSide - 1; ++y)
    for (int x = 1; x < kSide - 1; ++x) {
      const int at = y * kSide + x;
      bool crossed = inside[at] != 0 && inside[at] != 255;
      for (int row = -1; row <= 1; ++row)
        for (int column = -1; column <= 1; ++column) crossed |= inside[at + row * kSide + column] != inside[at];
      if (crossed) continue;
      const int expected = (inside[at] == 255) == inset ? whole[at] : 0;
      drawn += expected > 0;
      if (std::abs(masked[at] - expected) <= kRounding) continue;
      std::printf("at %d, %d it draws %d of 255 and not %d\n", x - kOrigin, y - kOrigin, masked[at], expected);
      fail(box, inset ? "the shadow is cut to another shape than the padding box" : "the shadow covers its box or is cut around it");
    }
  if (!drawn) fail(box, "nothing of the shadow is drawn");
  const bool plain = mask.class == CALayer.class && !mask.contents && !mask.sublayers.count;
  if (plain != box.plain) fail(box, box.plain ? "its mask is a picture or a path" : "a layer's corners stand for corners it cannot draw");
}
}  // namespace

int main() {
  @autoreleasepool {
    Canvas canvas;
    const auto even = [](CGFloat radius) { return Corners{{{radius, radius}, {radius, radius}, {radius, radius}, {radius, radius}}}; };
    const std::vector<Box> boxes = {
      {"round corners", {144, 88}, even(28), {}, {0, 2, 6, 0, 0, 0, 0, 1, 0}, true},
      {"square corners", {144, 88}, even(0), {}, {0, 0, 0, 6, 0, 0, 0, 1, 0}, true},
      {"a wide ring around small corners", {144, 88}, even(6), {}, {0, 0, 0, 28, 0, 0, 0, 1, 0}, true},
      {"a circle", {88, 88}, even(44), {}, {0, 2, 3, 0, 0, 0, 0, 1, 0}, true},
      {"a shadow far aside", {144, 88}, even(20), {}, {40, 24, 4, 0, 0, 0, 0, 1, 0}, true},
      {"a shadow smaller than its box", {144, 88}, even(20), {}, {0, 18, 0, -12, 0, 0, 0, 1, 0}, true},
      {"round corners at the top", {144, 88}, {{{32, 32}, {32, 32}, {0, 0}, {0, 0}}}, {}, {0, 4, 8, 0, 0, 0, 0, 1, 0}, true},
      {"an inset shadow", {144, 88}, even(28), {}, {0, 6, 6, 0, 0, 0, 0, 1, 1}, true},
      {"an inset shadow in a border", {144, 88}, even(28), {8, 8, 8, 8}, {0, 6, 6, 0, 0, 0, 0, 1, 1}, true},
      {"corners of many sizes", {144, 88}, {{{8, 8}, {24, 24}, {40, 40}, {16, 16}}}, {}, {0, 4, 8, 0, 0, 0, 0, 1, 0}, false},
      {"elliptical corners", {144, 88}, {{{60, 24}, {60, 24}, {60, 24}, {60, 24}}}, {}, {0, 4, 8, 0, 0, 0, 0, 1, 0}, false},
    };
    for (const Box& box : boxes) check(canvas, box);
    for (const Box& from : boxes)
      for (const Box& to : boxes) check(canvas, to, &from);
  }
  std::puts("shadow-masks passes");
}
