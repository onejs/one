#import "PeachMacGPU.h"
#import <QuartzCore/QuartzCore.h>
#include "../apple/CanvasSurface.h"
#include "../apple/ShaderAnimation.h"
#include "../gpu/dawn_init.h"
#include "../gpu/proof.h"
#include "../peach_core_css.h"
#include "../gpu/webgpu_jsc.h"
#include <cstring>
#include <dlfcn.h>
#include <optional>
#include <string>
#include <unordered_map>

namespace {
struct CachedMacShaderPipeline {
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroupLayout layout;
};
}  // namespace

@interface PeachMacGPUView : NSView {
@public
  std::shared_ptr<peach::apple::LayerShader> shader;
  std::shared_ptr<peach::apple::OffMainShaderDraw> shaderDrawState;
  peach::apple::ShaderAnimation shaderClock;
  peach::apple::ShaderGeometry shaderGeometry;
  std::vector<float> uniforms;
  CFTimeInterval animationStart;
  BOOL animated, uniformsDirty;
  peach::apple::CanvasSurface canvas;
  BOOL htmlCanvas, hasFrame, hasUniforms;
}
@end

@implementation PeachMacGPUView
- (BOOL)isFlipped { return YES; }
- (BOOL)wantsUpdateLayer { return YES; }
- (CALayer*)makeBackingLayer { return [CAMetalLayer layer]; }
- (NSView*)hitTest:(NSPoint)point { return nil; }
- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  if (!self.window) shaderClock.stop();
}
- (void)dealloc {
  shaderClock.stop();
  if (shader) shader->disposed.store(true, std::memory_order_release);
  auto droppedShader = std::move(shader);
  auto droppedState = std::move(shaderDrawState);
  auto droppedCanvas = (canvas.surface || canvas.device || canvas.held)
      ? std::make_shared<peach::apple::CanvasSurface>(std::move(canvas)) : nullptr;
  if (droppedShader || droppedState || droppedCanvas) {
    CALayer* layer = self.layer;
    __block auto shaderKeep = std::move(droppedShader);
    __block auto stateKeep = std::move(droppedState);
    __block auto canvasKeep = std::move(droppedCanvas);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      shaderKeep.reset();
      stateKeep.reset();
      canvasKeep.reset();
      dispatch_async(dispatch_get_main_queue(), ^{ (void)layer; });
    });
  }
}
@end

// whether the window server will composite the canvas layer, read from the layer tree: the view's own
// hidden flag only tracks whether it has a frame yet, and a hidden view reports an empty visible rect.
static bool canvasComposited(PeachMacGPUView* view) {
  NSWindow* window = view.window;
  if (!window || !(window.occlusionState & NSWindowOcclusionStateVisible)) return false;
  CALayer* layer = view.layer;
  CALayer* root = layer;
  CGRect visible = layer.bounds;
  for (CALayer* ancestor = layer.superlayer; ancestor; ancestor = ancestor.superlayer) {
    if (ancestor.hidden || ancestor.opacity <= 0) return false;
    if (ancestor.masksToBounds) visible = CGRectIntersection(visible, [layer convertRect:ancestor.bounds fromLayer:ancestor]);
    root = ancestor;
  }
  if (CGRectIsEmpty(visible)) return false;
  return CGRectIntersectsRect([root convertRect:visible fromLayer:layer], root.bounds);
}

static bool shaderLayerVisible(PeachMacGPUView* view) {
  if (!view.window) return false;
  CALayer* root = view.layer;
  while (root.superlayer) root = root.superlayer;
  return peach::apple::layerComposited(view.layer, root);
}

static bool shaderComposited(PeachMacGPUView* view) {
  NSWindow* window = view.window;
  if (!window || !(window.occlusionState & NSWindowOcclusionStateVisible)) return false;
  return shaderLayerVisible(view);
}

@interface PeachMacHeldView : NSView
@end

@implementation PeachMacHeldView
- (CALayer*)makeBackingLayer { return [CAMetalLayer layer]; }
@end

dawn::platform::Platform* PeachDawnPlatform();

static const wgpu::Instance& macGPUInstance() {
  static const wgpu::Instance instance = [] {
    dawn::native::DawnInstanceDescriptor dawnDesc{};
    dawnDesc.platform = PeachDawnPlatform();
    return peach::gpu::createTimedWaitInstance(&dawnDesc);
  }();
  return instance;
}

static wgpu::Surface macGPUSurface(CALayer* layer) {
  wgpu::SurfaceSourceMetalLayer metal;
  metal.layer = (__bridge void*)layer;
  wgpu::SurfaceDescriptor descriptor;
  descriptor.nextInChain = &metal;
  return macGPUInstance().CreateSurface(&descriptor);
}

@implementation PeachMacGPU {
  NSView* _root;
  wgpu::Device _device, _shaderDrawDevice;
  std::unordered_map<std::string, CachedMacShaderPipeline> _backdropPipelines;
  std::unordered_map<std::string, CachedMacShaderPipeline> _plainPipelines;
  dispatch_queue_t _shaderDrawQueue;
  uint32_t _shaderMaxTextureDimension;
  NSMutableSet<PeachMacGPUView*>* _clockShaders;
  BOOL _shaderDrawFailed;
  NSMutableDictionary<NSNumber*, PeachMacGPUView*>* _views;
  // the window as it looked before an appearance change, in a child window over all of it,
  // titlebar included. a backdrop shader mounted during the change samples it and draws there.
  NSWindow* _held;
  id _heldImage;
  NSView* _heldFrame;
  NSView* _heldDrawn;
  wgpu::Surface _heldSurface, _ownSurface;
  NSNumber* _heldOwner;
  int _heldTicks;
  BOOL _drewHeld;
  std::optional<peach::apple::LayerShader> _skinRipple;
  double _skinRippleStart, _skinRippleDuration;
}

- (instancetype)initWithRoot:(NSView*)root {
  if ((self = [super init])) {
    _root = root;
    _views = [NSMutableDictionary dictionary];
    _clockShaders = [NSMutableSet set];
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    for (NSNotificationName name in @[NSApplicationDidBecomeActiveNotification, NSApplicationDidResignActiveNotification,
        NSWindowDidChangeOcclusionStateNotification, NSWindowDidChangeScreenNotification, NSViewBoundsDidChangeNotification]) {
      [center addObserver:self selector:@selector(shaderVisibilityChanged:) name:name object:nil];
    }
  }
  return self;
}

- (NSView*)view:(peach_node)node { return _views[@(node)]; }

- (BOOL)shader:(peach_node)node source:(NSString*)source backdrop:(BOOL)backdrop size:(NSUInteger)size {
  if (!peach::gpu::shaderUniformSize(size)) return NO;
  PeachMacGPUView* view = _views[@(node)];
  if (!view) {
    view = [PeachMacGPUView new];
    view.wantsLayer = YES;
    view.layer.opaque = NO;
  }
  const auto surface = macGPUSurface(view.layer);
  if (backdrop && !_device) {
    _device = peach_gpu_proof::makeDevice(macGPUInstance(), surface, peach::apple::layerShaderFeatures);
    if (!_device) return NO;
  }
  if (!backdrop && !_shaderDrawDevice) {
    const wgpu::FeatureName features[] = {wgpu::FeatureName::ImplicitDeviceSynchronization};
    _shaderDrawDevice = peach_gpu_proof::makeDevice(macGPUInstance(), surface, features);
    if (!_shaderDrawDevice) return NO;
    wgpu::Limits limits;
    _shaderDrawDevice.GetLimits(&limits);
    _shaderMaxTextureDimension = limits.maxTextureDimension2D ?: 8192u;
    _shaderDrawQueue = dispatch_queue_create("dev.peach.shader-draw",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
  }
  auto configurePass = [&](peach::gpu::ShaderPass& pass, const wgpu::Device& device,
                           std::unordered_map<std::string, CachedMacShaderPipeline>& cache,
                           const char* code, bool isBackdrop, size_t uniformSize) {
    std::string key;
    key.reserve(strlen(code) + 24);
    key.push_back(isBackdrop ? 'B' : 'S');
    key.push_back(':');
    key.append(std::to_string(uniformSize));
    key.push_back(':');
    key.append(code);
    const auto found = cache.find(key);
    if (found != cache.end()) {
      pass.configureWithPipeline(device, found->second.pipeline, found->second.layout,
          uniformSize, isBackdrop);
      return;
    }
    pass.configure(device, code, isBackdrop, uniformSize, wgpu::TextureFormat::BGRA8Unorm);
    if (pass.pipeline && pass.layout) {
      if (cache.size() >= 64) cache.clear();
      cache.emplace(std::move(key), CachedMacShaderPipeline{pass.pipeline, pass.layout});
    }
  };
  if (backdrop && view->shader && view->shader->samplesBackdrop) {
    view->hasUniforms = NO;
    configurePass(view->shader->pass, _device, _backdropPipelines, source.UTF8String, true, size);
    return YES;
  }
  if ([_heldOwner isEqual:@(node)]) [self releaseHold];
  [self shaderAnimation:node active:NO];
  if (const auto old = view->shader) {
    old->disposed.store(true, std::memory_order_release);
    if (!old->samplesBackdrop) {
      auto unconfigure = ^{ if (old->width && old->height) old->surface.Unconfigure(); };
      if (backdrop) dispatch_sync(_shaderDrawQueue, unconfigure);
      else dispatch_async(_shaderDrawQueue, unconfigure);
    } else if (old->width && old->height) {
      old->surface.Unconfigure();
    }
  }
  view->shader = std::make_shared<peach::apple::LayerShader>();
  view->shader->surface = surface;
  view->shader->samplesBackdrop = backdrop;
  view->shaderDrawState = backdrop ? nullptr : std::make_shared<peach::apple::OffMainShaderDraw>();
  view->hasUniforms = NO;
  view->uniforms.clear();
  view->uniformsDirty = NO;
  view->shaderGeometry = {};
  configurePass(view->shader->pass, backdrop ? _device : _shaderDrawDevice,
      backdrop ? _backdropPipelines : _plainPipelines, source.UTF8String, backdrop, size);
  _views[@(node)] = view;
  if (backdrop && _held && !_heldOwner && !_skinRipple) {
    _heldOwner = @(node);
    _ownSurface = surface;
    view->shader->surface = _heldSurface;
    _heldTicks = 30;
  }
  return YES;
}

- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post {
  return PeachWebGPUInstallHost(context, macGPUInstance().Get(), PeachWebGPUBlockPost(post));
}

- (JSObjectRef)canvas:(JSGlobalContextRef)context core:(peach_core*)core
                node:(peach_node)node requestFrame:(void (^)(void))requestFrame {
  uint32_t width, height;
  if (peach_node_canvas_size(core, node, &width, &height) != PEACH_OK || _views[@(node)])
    return nullptr;
  PeachMacGPUView* view = [PeachMacGPUView new];
  view.wantsLayer = YES;
  view.hidden = YES;
  view->htmlCanvas = YES;
  view->canvas.surface = macGPUSurface(view.layer);
  _views[@(node)] = view;
  __weak PeachMacGPUView* target = view;
  return PeachWebGPUMakeHTMLCanvasContext(context, ^bool(uint32_t* width, uint32_t* height) {
    return target && peach_node_canvas_size(core, node, width, height) == PEACH_OK;
  }, requestFrame, ^(WGPUDevice rawDevice, WGPUTexture rawTexture, bool opaque) {
    PeachMacGPUView* live = target;
    if (!live.window) return;
    if (!canvasComposited(live)) return live->canvas.hold(wgpu::Device(rawDevice), wgpu::Texture(rawTexture), opaque);
    CAMetalLayer* layer = static_cast<CAMetalLayer*>(live.layer);
    layer.contentsScale = live.window.backingScaleFactor;
    live->hasFrame = live->canvas.present(layer, wgpu::Device(rawDevice), wgpu::Texture(rawTexture), opaque);
    live.hidden = !live->hasFrame;
  }, ^{
    PeachMacGPUView* live = target;
    if (live) {
      live->hasFrame = NO;
      live.hidden = YES;
    }
  });
}

- (void)shaderUniforms:(peach_node)node data:(NSData*)data {
  PeachMacGPUView* view = _views[@(node)];
  if (!view || !view->shader || !view->shader->pass.pipeline ||
      data.length != view->shader->pass.uniforms.GetSize()) return;
  view->hasUniforms = YES;
  if (view->shader->samplesBackdrop) {
    view->shader->pass.write(_device, data.bytes, data.length);
  } else if (view->uniforms.size() * sizeof(float) != data.length ||
      std::memcmp(view->uniforms.data(), data.bytes, data.length) != 0) {
    view->uniforms.resize(data.length / sizeof(float));
    std::memcpy(view->uniforms.data(), data.bytes, data.length);
    view->uniformsDirty = YES;
  }
}

- (void)shaderAnimation:(peach_node)node active:(BOOL)active {
  PeachMacGPUView* view = _views[@(node)];
  if (!view || !view->shader || view->shader->samplesBackdrop || view->animated == active) return;
  view->animated = active;
  if (active) {
    view->animationStart = CACurrentMediaTime();
    [_clockShaders addObject:view];
  } else {
    view->shaderClock.stop();
    [_clockShaders removeObject:view];
  }
}

- (void)shaderVisibilityChanged:(NSNotification*)notification {
  id source = notification.object;
  for (PeachMacGPUView* view in _views.allValues) {
    if (view->htmlCanvas || !view->shader || view->shader->samplesBackdrop) continue;
    if (source == NSApp || source == view.window ||
        ([source isKindOfClass:NSClipView.class] && [view isDescendantOf:source])) {
      if ([notification.name isEqualToString:NSWindowDidChangeScreenNotification]) view->shaderClock.stop();
      [self drawPlainShader:view];
    }
  }
}

- (void)drawPlainShader:(PeachMacGPUView*)view {
  const bool visible = shaderComposited(view);
  if (!view->hasUniforms || (!visible && (view->shaderGeometry.width || !shaderLayerVisible(view)))) {
    view->shaderClock.stop();
    return;
  }
  const auto geometry = peach::apple::shaderGeometry(static_cast<CAMetalLayer*>(view.layer),
      view.window.backingScaleFactor, _shaderMaxTextureDimension);
  if (!geometry.width || !geometry.height) {
    view->shaderClock.stop();
    return;
  }
  if (view.layer.contentsScale != geometry.scale) view.layer.contentsScale = geometry.scale;
  __weak PeachMacGPU* owner = self;
  void (^failed)(void) = ^{ if (PeachMacGPU* gpu = owner) gpu->_shaderDrawFailed = YES; };
  if (view->animated && visible && NSApp.active) {
    if (view->shaderClock.running()) {
      view->shaderClock.update(geometry, view->uniforms, view->uniformsDirty);
    } else {
      const auto state = view->shaderDrawState;
      {
        std::lock_guard lock(state->mutex);
        state->pending.reset();
      }
      NSScreen* screen = view.window.screen;
      view->shaderClock.start(geometry, view->uniforms, view->animationStart, ^CADisplayLink*(id target, SEL tick) {
        return [screen displayLinkWithTarget:target selector:tick];
      }, screen.maximumFramesPerSecond, _shaderDrawQueue, view->shader, macGPUInstance(), _shaderDrawDevice, failed);
    }
  } else {
    view->shaderClock.stop();
    if (view->uniformsDirty || geometry != view->shaderGeometry) {
      const auto state = view->shaderDrawState;
      bool schedule;
      {
        std::lock_guard lock(state->mutex);
        state->pending = peach::apple::OffMainShaderDraw::Frame{geometry.width, geometry.height,
            geometry.resolutionX, geometry.resolutionY, view->uniforms, std::nullopt};
        schedule = !std::exchange(state->queued, true);
      }
      if (schedule) peach::apple::scheduleShaderDraw(_shaderDrawQueue, state, view->shader,
          macGPUInstance(), _shaderDrawDevice, failed);
    }
  }
  view->shaderGeometry = geometry;
  view->uniformsDirty = NO;
}

- (void)remove:(peach_node)node {
  if ([_heldOwner isEqual:@(node)]) [self releaseHold];
  PeachMacGPUView* view = _views[@(node)];
  [self shaderAnimation:node active:NO];
  auto shader = view ? std::move(view->shader) : nullptr;
  if (view) view->shaderDrawState.reset();
  if (shader && !shader->samplesBackdrop) {
    shader->disposed.store(true, std::memory_order_release);
    // dawn holds the metal layer unretained, so it outlives the draws already queued.
    CALayer* layer = view.layer;
    __block auto shaderKeep = std::move(shader);
    dispatch_async(_shaderDrawQueue, ^{
      if (shaderKeep->width && shaderKeep->height) shaderKeep->surface.Unconfigure();
      shaderKeep.reset();
      dispatch_async(dispatch_get_main_queue(), ^{ (void)layer; });
    });
  } else if (shader) {
    shader->disposed.store(true, std::memory_order_release);
    CALayer* layer = view.layer;
    __block auto shaderKeep = std::move(shader);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      shaderKeep.reset();
      dispatch_async(dispatch_get_main_queue(), ^{ (void)layer; });
    });
  }
  [view removeFromSuperview];
  [_views removeObjectForKey:@(node)];
}

- (BOOL)holdWindow:(NSWindow*)window {
  if (!(window.occlusionState & NSWindowOcclusionStateVisible)) return NO;
  using Capture = CGImageRef (*)(CGRect, CGWindowListOption, CGWindowID, CGWindowImageOption);
  using CaptureList = CGImageRef (*)(CGRect, CFArrayRef, CGWindowImageOption);
  // obsoleted in the macos 15 sdk for screen capture; an app may still image its own windows
  static const auto capture = reinterpret_cast<Capture>(dlsym(RTLD_DEFAULT, "CGWindowListCreateImage"));
  static const auto captureList = reinterpret_cast<CaptureList>(dlsym(RTLD_DEFAULT, "CGWindowListCreateImageFromArray"));
  const auto options = kCGWindowImageBoundsIgnoreFraming | kCGWindowImageBestResolution;
  CGImageRef image = nullptr;
  if (_skinRipple && _held.visible && captureList) {
    NSArray* windows = @[@(_held.windowNumber), @(window.windowNumber)];
    image = captureList(CGRectNull, (__bridge CFArrayRef)windows, options);
  } else if (capture) {
    image = capture(CGRectNull, kCGWindowListOptionIncludingWindow, CGWindowID(window.windowNumber), options);
  }
  if (!image) return NO;
  _heldImage = CFBridgingRelease(image);
  if (!_held) {
    _held = [[NSWindow alloc] initWithContentRect:window.frame styleMask:NSWindowStyleMaskBorderless
                                          backing:NSBackingStoreBuffered defer:NO];
    _held.releasedWhenClosed = NO;
    _held.opaque = NO;
    _held.backgroundColor = NSColor.clearColor;
    _held.hasShadow = NO;
    _held.ignoresMouseEvents = YES;
    _held.animationBehavior = NSWindowAnimationBehaviorNone;
    NSView* content = _held.contentView;
    _heldFrame = [[NSView alloc] initWithFrame:content.bounds];
    _heldFrame.layer = [CALayer layer];
    _heldFrame.wantsLayer = YES;
    _heldFrame.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _heldDrawn = [[PeachMacHeldView alloc] initWithFrame:content.bounds];
    _heldDrawn.wantsLayer = YES;
    _heldDrawn.layer.opaque = NO;
    _heldDrawn.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [content addSubview:_heldFrame];
    [content addSubview:_heldDrawn];
    _heldSurface = macGPUSurface(_heldDrawn.layer);
    [window addChildWindow:_held ordered:NSWindowAbove];
  }
  [_held setFrame:window.frame display:NO];
  _heldFrame.layer.contents = _heldImage;
  _heldFrame.hidden = NO;
  _heldTicks = _heldOwner ? 30 : 8;
  return YES;
}

- (void)skinRipple:(NSWindow*)window source:(NSString*)source duration:(double)duration {
  if (NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) return;
  if (_heldOwner) [self releaseHold];
  if (![self holdWindow:window]) return;
  if (!_device) {
    _device = peach_gpu_proof::makeDevice(macGPUInstance(), _heldSurface, peach::apple::layerShaderFeatures);
    if (!_device) { [self releaseHold]; return; }
  }
  _skinRipple.emplace();
  _skinRipple->surface = _heldSurface;
  _skinRipple->samplesBackdrop = true;
  _skinRipple->pass.configure(_device, source.UTF8String, true, 32, wgpu::TextureFormat::BGRA8Unorm);
  _skinRippleStart = 0;
  _skinRippleDuration = duration / 1000;
  _heldTicks = 30;
}

- (void)releaseHold {
  _skinRipple.reset();
  if (PeachMacGPUView* owner = _heldOwner ? _views[_heldOwner] : nil) {
    owner->shader->surface = _ownSurface;
    owner->shader->width = 0;
  }
  [_held.parentWindow removeChildWindow:_held];
  [_held orderOut:nil];
  _held = nil; _heldImage = nil; _heldFrame = nil; _heldDrawn = nil; _heldOwner = nil;
  _heldSurface = nullptr; _ownSurface = nullptr;
}

- (BOOL)settleHold {
  if (!_held || _heldFrame.hidden) return _skinRipple.has_value();
  // a drawable presents apart from the layer transaction, so the image goes a frame after it
  if (_drewHeld) _heldTicks = MIN(_heldTicks, 2);
  if (--_heldTicks > 0) return YES;
  if (_heldOwner || _skinRipple) _heldFrame.hidden = YES;
  else [self releaseHold];
  return _skinRipple.has_value();
}

- (peach_status)draw:(peach_core*)core {
  if (std::exchange(_shaderDrawFailed, NO)) return PEACH_E_HOST;
  _drewHeld = NO;
  if (_skinRipple) {
    const double now = CACurrentMediaTime();
    if (!_skinRippleStart) _skinRippleStart = now;
    const double elapsed = now - _skinRippleStart;
    if (elapsed >= _skinRippleDuration || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion ||
        !NSEqualRects(_held.frame, _root.window.frame)) {
      [self releaseHold];
    } else {
      float data[8] = {0, 0, 0, 0, float(elapsed)};
      _skinRipple->pass.write(_device, data, sizeof data);
      if (_skinRipple->draw(macGPUInstance(), _device, static_cast<CAMetalLayer*>(_heldDrawn.layer),
                            _root.layer, _held.backingScaleFactor, (__bridge CGImageRef)_heldImage))
        _drewHeld = YES;
      else [self releaseHold];
    }
  }
  for (NSNumber* key in _views) {
    PeachMacGPUView* view = _views[key];
    if (view->htmlCanvas) {
      if (view->canvas.held && canvasComposited(view)) {
        CAMetalLayer* layer = static_cast<CAMetalLayer*>(view.layer);
        layer.contentsScale = view.window.backingScaleFactor;
        view->hasFrame = view->canvas.presentHeld(layer);
      }
      uint32_t width, height;
      view.hidden = !view->hasFrame || peach_node_canvas_size(core, key.unsignedLongLongValue, &width, &height) != PEACH_OK ||
          width != view->canvas.width || height != view->canvas.height;
      continue;
    }
    if (!view->hasUniforms) continue;
    if (!view->shader->samplesBackdrop) {
      [self drawPlainShader:view];
      continue;
    }
    if ([key isEqual:_heldOwner]) {
      if (!view->shader->draw(macGPUInstance(), _device, static_cast<CAMetalLayer*>(_heldDrawn.layer),
                             _root.layer, _held.backingScaleFactor, (__bridge CGImageRef)_heldImage)) return PEACH_E_HOST;
      _drewHeld = YES;
      continue;
    }
    if (!view.window || view.hiddenOrHasHiddenAncestor) continue;
    if (!view->shader->draw(macGPUInstance(), _device, static_cast<CAMetalLayer*>(view.layer),
                           _root.layer, view.window.backingScaleFactor)) return PEACH_E_HOST;
  }
  return PEACH_OK;
}
@end
