#import "PeachDrawing.h"
#if !TARGET_OS_OSX
#import "../ios/PeachDiagnostics.h"
#endif
#import <QuartzCore/CAMetalLayer.h>
#include "../drawing/DrawingAPI.h"
#include "../apple/CssRenderer.h"
#include "../gpu/dawn_init.h"
#include "../gpu/proof.h"
#include <cmath>
#include <memory>
#include <mutex>

// a picture replays on the gpu straight into the layer's drawable, on one serial queue so the main
// thread only hands over the newest picture. a canvas redraws its whole picture each time it moves,
// so the raster images it draws stay uploaded, the buffers each frame fills are reused, and its paths
// tessellate rather than rasterize again at every new scale.
constexpr size_t kDrawingImageBytes = 256 << 20;
constexpr peach_core_gpu::CssRendererOptions kDrawingRenderer{
    kDrawingImageBytes, kDrawingImageBytes + (64 << 20), true};

namespace {
struct DrawingGPU {
  wgpu::Instance instance = peach::gpu::createTimedWaitInstance();
  wgpu::Device device = peach_gpu_proof::makeDevice(instance, nullptr, {}, peach::gpu::kGraphiteFeatures);
  peach_core_gpu::CssEffectRendererPtr renderer =
      device ? peach::apple::makeCachedCssRenderer(device.Get(), kDrawingRenderer) : nullptr;
};

dispatch_queue_t drawingQueue() {
  static dispatch_queue_t const queue = dispatch_queue_create("peach.drawing",
      dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
  return queue;
}

// only touched on the drawing queue
DrawingGPU& drawingGPU() {
  static auto* const gpu = new DrawingGPU;
  return *gpu;
}

struct Frame {
  sk_sp<SkPicture> picture;
  uint32_t width = 0, height = 0;
  CGFloat scale = 0;
};

// one view's drawable. the main thread posts frames; the queue presents the newest one.
struct DrawingTarget {
  CAMetalLayer* layer;
  std::mutex mutex;
  Frame next;
  bool scheduled = false;
  wgpu::Surface surface;
  uint32_t width = 0, height = 0;

  void present(Frame& frame) {
    auto& gpu = drawingGPU();
    if (!gpu.renderer) return;
    if (!surface) {
      wgpu::SurfaceSourceMetalLayer metal;
      metal.layer = (__bridge void*)layer;
      wgpu::SurfaceDescriptor descriptor;
      descriptor.nextInChain = &metal;
      surface = gpu.instance.CreateSurface(&descriptor);
    }
    if (frame.width != width || frame.height != height) {
      wgpu::SurfaceConfiguration configuration;
      configuration.device = gpu.device;
      configuration.format = wgpu::TextureFormat::BGRA8Unorm;
      configuration.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                            wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
      configuration.width = width = frame.width;
      configuration.height = height = frame.height;
      configuration.presentMode = wgpu::PresentMode::Fifo;
      configuration.alphaMode = wgpu::CompositeAlphaMode::Premultiplied;
      surface.Configure(&configuration);
    }
    wgpu::SurfaceTexture drawable;
    surface.GetCurrentTexture(&drawable);
    if (drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
        drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal)
      return;
    if (peach_core_gpu::drawCssTarget(*gpu.renderer, drawable.texture.Get(), &frame,
            [](void* user, SkSurface* target) {
              const auto& frame = *static_cast<const Frame*>(user);
              auto* canvas = target->getCanvas();
              canvas->clear(SK_ColorTRANSPARENT);
              canvas->scale(frame.scale, frame.scale);
              canvas->drawPicture(frame.picture);
            }))
      surface.Present();
  }
};
}

#if TARGET_OS_OSX
@interface PeachDrawingView : NSView {
#else
@interface PeachDrawingView : UIView {
#endif
@public
  sk_sp<SkPicture> picture;
  BOOL stale;
  uint32_t width, height;
  std::shared_ptr<DrawingTarget> target;
}
@end

// posts the picture when it or the view's pixel size changed since the last post
static void presentPicture(PeachDrawingView* view, CGFloat scale) {
  const CGSize size = view.bounds.size;
  const uint32_t width = std::ceil(size.width * scale), height = std::ceil(size.height * scale);
  if (!view->stale && width == view->width && height == view->height) return;
  view->stale = NO;
  view->width = width;
  view->height = height;
  if (!view->picture || !width || !height || double(width) * height > peach::drawing::maxPixels) return;
#if !TARGET_OS_OSX
  const PeachStallPhaseScope stallScope(PeachStallPhase::Drawing);
#endif
  auto* layer = static_cast<CAMetalLayer*>(view.layer);
  layer.contentsScale = scale;
  auto target = view->target;
  {
    std::lock_guard<std::mutex> lock(target->mutex);
    target->next = {view->picture, width, height, scale};
    if (target->scheduled) return;
    target->scheduled = true;
  }
  dispatch_async(drawingQueue(), ^{
    Frame frame;
    {
      std::lock_guard<std::mutex> lock(target->mutex);
      frame = std::move(target->next);
      target->scheduled = false;
    }
    target->present(frame);
  });
}

@implementation PeachDrawingView
- (void)dealloc {
  auto target = std::move(self->target);
  dispatch_async(drawingQueue(), ^{
    if (target->surface) target->surface.Unconfigure();
  });
}
#if TARGET_OS_OSX
- (BOOL)isFlipped { return YES; }
- (CALayer*)makeBackingLayer { return [CAMetalLayer layer]; }
- (NSView*)hitTest:(NSPoint)point { return nil; }
- (void)viewDidChangeBackingProperties {
  [super viewDidChangeBackingProperties];
  self.needsLayout = YES;
}
// an occluded window's layer keeps its drawables, so a present waits until the window shows again
- (void)viewWillMoveToWindow:(NSWindow*)window {
  [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowDidChangeOcclusionStateNotification object:nil];
  if (window)
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(occlusionChanged:)
      name:NSWindowDidChangeOcclusionStateNotification object:window];
}
- (void)occlusionChanged:(NSNotification*)notification {
  self.needsLayout = YES;
}
- (void)layout {
  [super layout];
  if (self.window.occlusionState & NSWindowOcclusionStateVisible)
    presentPicture(self, self.window.backingScaleFactor);
}
#else
+ (Class)layerClass { return CAMetalLayer.class; }
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) [self setNeedsLayout];
}
- (void)layoutSubviews {
  [super layoutSubviews];
  if (self.window) presentPicture(self, self.traitCollection.displayScale);
}
#endif
@end

namespace peach {
DrawingView* drawingView() {
  PeachDrawingView* view = [[PeachDrawingView alloc] initWithFrame:CGRectZero];
#if TARGET_OS_OSX
  view.wantsLayer = YES;
  view.clipsToBounds = YES;
#else
  view.userInteractionEnabled = NO;
  view.opaque = NO;
#endif
  auto* layer = static_cast<CAMetalLayer*>(view.layer);
  view->target = std::make_shared<DrawingTarget>();
  view->target->layer = layer;
  layer.opaque = NO;
  CGColorSpaceRef colors = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  layer.colorspace = colors;
  CGColorSpaceRelease(colors);
  return view;
}

void drawingPicture(DrawingView* view, facebook::jsi::Runtime& runtime, const facebook::jsi::Value& value) {
  if (![view isKindOfClass:PeachDrawingView.class])
    throw facebook::jsi::JSError(runtime, "drawing picture requires a mounted drawing view");
  PeachDrawingView* drawing = (PeachDrawingView*)view;
  drawing->picture = RNSkia::JsiSkPicture::fromValue(runtime, value);
  drawing->stale = YES;
#if TARGET_OS_OSX
  drawing.needsLayout = YES;
#else
  [drawing setNeedsLayout];
#endif
}
}
