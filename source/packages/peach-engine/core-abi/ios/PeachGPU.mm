#import "PeachGPU.h"
#import "PeachAccessibility.h"
#import "PeachDiagnostics.h"
#import "PeachViewPool.h"
#include "PeachShapeBatch.h"
#include "PeachImageAtlas.h"
#import "PeachWorldPlayer.h"
#include "../apple/CanvasSurface.h"
#include "../apple/CssRenderer.h"
#include "../apple/LayerFrame.h"
#include "../apple/ShaderAnimation.h"
#import <QuartzCore/CAMetalLayer.h>
#include "../peach_core_css.h"
#include "../peach_core_gpu.h"
#include "../gpu/dawn_init.h"
#include "../gpu/gpu_surface.h"
#include "../gpu/proof.h"
#include "../world/jsc.h"
#include "../gpu/webgpu_jsc.h"
#include "../../native/paint/css_backdrop.h"
#include "../../native/core/peach_core_accessibility.h"
#include "../peach_core_value.h"
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <webgpu/webgpu_cpp.h>

// a uniform the engine reads from a One value each frame, so no script runs per frame.
struct ShaderBinding {
  uint32_t offset, components;
  peach_value value;
};

struct CachedShaderPipeline {
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroupLayout layout;
};

using ShaderPipelineCache = std::unordered_map<std::string, CachedShaderPipeline>;

struct ShaderPipelineStore {
  // declare device before cache/pending so pipelines release before the device tears down.
  std::mutex deviceMutex;
  wgpu::Device device;
  uint32_t maxTex = 8192;
  std::mutex cacheMutex;
  ShaderPipelineCache cache;
  std::unordered_map<std::string,
      std::vector<void (^)(wgpu::Device, uint32_t, CachedShaderPipeline)>> pending;
};

struct PendingShader {
  explicit PendingShader(size_t size) : size(size) {}
  const size_t size;
  std::vector<float> uniforms;
};

using peach::apple::OffMainShaderDraw;

@class PeachGPU;
@interface PeachGPUView : UIView {
@public
  peach::apple::CanvasSurface canvas;
  BOOL clientDraws, opaque, htmlCanvas, hasFrame, backdropPending, backdropDirty, liveBackdrop, countedAsBackdrop;
  BOOL diagnosticAnimated;
  BOOL diagnosticTargetResolved;
  peach_core* diagnosticCore;
  char diagnosticTarget[64];
  __weak PeachGPU* owner;
  wgpu::Texture acquired;
  std::shared_ptr<peach::apple::LayerShader> shader;
  std::shared_ptr<PendingShader> pendingShader;
  std::shared_ptr<OffMainShaderDraw> shaderDrawState;
  peach::apple::ShaderAnimation shaderClock;
  BOOL shaderUniformsDirty;
  uint32_t shaderDrawWidth, shaderDrawHeight;
  // the last uniforms the script wrote, with bound values and time patched in natively
  std::vector<float> uniforms;
  std::vector<ShaderBinding> bindings;
  double animationStart;
  // an effect with children: the content it draws, hidden while the effect shows it
  peach_node effectNode;
  __weak UIView* effectContent;
  __weak PeachLayerFrameSource* effectSource;
  std::weak_ptr<PeachLayerFrame::element_type> effectLastFrame;
  BOOL effectPrepare, effectActive, effectAutomatic, effectVeiled, effectFramePending, effectListening,
      effectCaptureQueued, effectHasOverlay;
  // the content revision the queued copy shows
  double effectRevision;
  peach_value effectActiveValue;
  PeachWorldPlayer* world;
  PeachWorldAccessibility* worldAccessibility;
}
@end

@interface PeachGPU ()
- (void)returnCssForeground:(const std::shared_ptr<peach_core_gpu::CssEffectRenderer>&)renderer;
- (void)drawBackdropView:(PeachGPUView*)view dirty:(BOOL)dirty;
- (BOOL)queueShaderDraw:(PeachGPUView*)view backdropDirty:(BOOL)backdropDirty;
- (BOOL)admitInitialBackdrop;
- (void)syncShaderClock:(PeachGPUView*)view;
- (void)requestShaderFrameForView:(PeachGPUView*)view;
- (void)requestWorldFrame;
- (void)syncBackdropShaderCountForView:(PeachGPUView*)view;
@end

@implementation PeachGPUView
+ (Class)layerClass { return CAMetalLayer.class; }
- (void)dealloc {
  if (diagnosticAnimated) PeachDiagnosticAnimation(false);
  shaderClock.stop();
  if (shader) {
    shader->disposed.store(true, std::memory_order_release);
    shader->content = nil;
    shader->frameLayer = nil;
  }
  auto droppedShader = std::move(shader);
  auto droppedState = std::move(shaderDrawState);
  auto droppedCanvas = (canvas.surface || canvas.device || canvas.held)
      ? std::make_shared<peach::apple::CanvasSurface>(std::move(canvas)) : nullptr;
  auto droppedAcquired = acquired ? std::make_shared<wgpu::Texture>(std::move(acquired)) : nullptr;
  if (droppedShader || droppedState || droppedCanvas || droppedAcquired) {
    CALayer* layer = self.layer;
    __block auto shaderKeep = std::move(droppedShader);
    __block auto stateKeep = std::move(droppedState);
    __block auto canvasKeep = std::move(droppedCanvas);
    __block auto acquiredKeep = std::move(droppedAcquired);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      shaderKeep.reset();
      stateKeep.reset();
      canvasKeep.reset();
      acquiredKeep.reset();
      dispatch_async(dispatch_get_main_queue(), ^{ (void)layer; });
    });
  }
}
- (NSArray*)accessibilityElements { return worldAccessibility ? [worldAccessibility elements] : super.accessibilityElements; }
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (owner) [owner syncBackdropShaderCountForView:self];
  if (!self.window) {
    shaderClock.stop();
    return;
  }
  if (shader && owner) [owner requestShaderFrameForView:self];
  if (world && owner) [owner requestWorldFrame];
}
- (void)layoutSubviews {
  [super layoutSubviews];
  if (backdropPending && owner) {
    const BOOL dirty = backdropDirty;
    backdropPending = NO;
    backdropDirty = NO;
    [owner drawBackdropView:self dirty:dirty];
    return;
  }
  if (shader && owner && self.window && !CGRectIsEmpty(self.bounds)) {
    [owner requestShaderFrameForView:self];
  }
}
@end

static bool shaderUsesClock(PeachGPUView* view) {
  return view->diagnosticAnimated && view->shader && !view->shader->samplesBackdrop && view->bindings.empty();
}

dawn::platform::Platform* PeachDawnPlatform();

static wgpu::Instance makeInstance() {
  dawn::native::DawnInstanceDescriptor dawnDesc{};
  dawnDesc.platform = PeachDawnPlatform();
  return peach::gpu::createTimedWaitInstance(&dawnDesc);
}

@implementation PeachGPU {
  wgpu::Instance _instance;
  wgpu::Device _device;
  wgpu::Device _shaderDrawDevice;
  uint32_t _shaderMaxTextureDimension;
  dispatch_queue_t _shaderDrawQueue;
  std::shared_ptr<ShaderPipelineStore> _shaderStore;
  void (^_requestFrame)(void);
  wgpu::RenderPipeline _triangle;
  BOOL _attached;
  NSMutableDictionary<NSNumber*, PeachGPUView*>* _views;
  NSMutableSet<PeachGPUView*>* _clockShaders;
  NSMutableSet<PeachWorldPlayer*>* _worldPlayers;
  JSGlobalContextRef _clientContext;
  BOOL _clientFramePending;
  JSObjectRef _clientDevice;
  peach_core_gpu::CssEffectRendererPtr _cssViewportRenderer;
  CAMetalLayer* _cssViewportLayer;
  wgpu::Surface _cssViewportSurface;
  SkISize _cssViewportSize;
  std::array<double, 2> _cssViewportRevision;
  BOOL _cssViewportBatched;
  PeachImageAtlas _cssImageAtlas;
  std::shared_ptr<peach_core_gpu::CssEffectRenderer> _cssForeground;
  dispatch_queue_t _cssQueue;
  void (^_cssForegroundReady)(void);
  BOOL _cssForegroundUnavailable;
  PeachGPUView* _skinRippleView;
  UIView* _skinRippleHold;
  std::optional<peach::apple::LayerBackdropCapture> _skinRippleCapture;
  double _skinRippleStart, _skinRippleDuration;
  BOOL _skinRippleFrameQueued;
  NSUInteger _backdropShaderCount;
  std::shared_ptr<peach::apple::LayerCopy> _liveBackdropCopy;
  bool _startedInitialBackdrop;
}

+ (void)prewarmLayerCopy {
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
    peach::apple::LayerCopy::prewarm();
  });
}

- (instancetype)initWithCssForegroundReady:(void (^)(void))ready requestFrame:(void (^)(void))requestFrame {
  self = [super init];
  if (!self) return nil;
  _views = [NSMutableDictionary dictionary];
  _clockShaders = [NSMutableSet set];
  NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
  for (NSNotificationName name in @[UISceneDidActivateNotification, UISceneDidEnterBackgroundNotification,
      UIApplicationDidBecomeActiveNotification, UIApplicationDidEnterBackgroundNotification]) {
    [center addObserver:self selector:@selector(shaderSceneChanged:) name:name object:nil];
  }
  [center addObserver:self selector:@selector(shaderThermalChanged:)
                 name:NSProcessInfoThermalStateDidChangeNotification object:nil];
  // initialize Metal layer support before the first shader view needs it on main.
  static dispatch_once_t warmMetalLayer;
  dispatch_once(&warmMetalLayer, ^{
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      (void)[CAMetalLayer layer];
    });
  });
  _cssForegroundReady = [ready copy];
  _requestFrame = [requestFrame copy];
  return self;
}

- (void)dealloc {
  [NSNotificationCenter.defaultCenter removeObserver:self];
  [_worldPlayers removeAllObjects];
  [_clockShaders removeAllObjects];
  [_views removeAllObjects];
  struct DroppedGPU {
    // reverse-order destruction: tear down dependents before devices, and devices before instance.
    wgpu::Instance instance;
    wgpu::Device device;
    wgpu::Device shaderDrawDevice;
    std::shared_ptr<ShaderPipelineStore> shaderStore;
    std::shared_ptr<peach::apple::LayerCopy> liveBackdropCopy;
    wgpu::RenderPipeline triangle;
    PeachImageAtlas cssImageAtlas;
    wgpu::Surface cssViewportSurface;
    SkISize cssViewportSize;
    peach_core_gpu::CssEffectRendererPtr cssViewportRenderer;
  };
  if (_cssViewportRenderer || _cssViewportSurface || _triangle || _shaderStore ||
      _liveBackdropCopy || _shaderDrawDevice || _device || _instance) {
    // dawn's instance destructor joins worker threads; drop gpu state off main.
    auto dropped = std::make_shared<DroppedGPU>(DroppedGPU{
      std::move(_instance),
      std::move(_device),
      std::move(_shaderDrawDevice),
      std::move(_shaderStore),
      std::move(_liveBackdropCopy),
      std::move(_triangle),
      std::move(_cssImageAtlas),
      std::move(_cssViewportSurface),
      _cssViewportSize,
      std::move(_cssViewportRenderer),
    });
    CALayer* viewportLayer = _cssViewportLayer;
    _cssViewportLayer = nil;
    _cssViewportSize = {};
    dispatch_queue_t teardownQueue = _shaderDrawQueue ?: dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
    __block auto keep = std::move(dropped);
    dispatch_async(teardownQueue, ^{
      if (keep->cssViewportSurface && !keep->cssViewportSize.isEmpty())
        keep->cssViewportSurface.Unconfigure();
      keep.reset();
      if (viewportLayer) dispatch_async(dispatch_get_main_queue(), ^{ (void)viewportLayer; });
    });
  }
}

- (void)prepareCssForeground {
  if (_cssQueue) return;
  _cssQueue = dispatch_queue_create("dev.peach.css-effects",
      dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
  const auto queue = _cssQueue;
  __weak PeachGPU* owner = self;
  dispatch_async(queue, ^{
    const auto instance = makeInstance();
    const auto device = peach_gpu_proof::makeDevice(instance, nullptr);
    auto effects = peach::apple::makeCachedCssRenderer(device.Get());
    if (effects) peach_core_gpu::warmCssForeground(*effects);
    std::shared_ptr<peach_core_gpu::CssEffectRenderer> foreground(effects.release(), [queue](auto* renderer) {
      if (renderer) dispatch_async(queue, ^{ peach_core_gpu::CssEffectRendererDelete{}(renderer); });
    });
    dispatch_async(dispatch_get_main_queue(), ^{ [owner returnCssForeground:foreground]; });
  });
}
- (UIView*)viewForNode:(peach_node)node { return _views[@(node)]; }
- (BOOL)holdsNode:(peach_node)node {
  PeachGPUView* view = _views[@(node)];
  if (view && view->shader) return YES;
  for (PeachGPUView* other in _views.objectEnumerator) {
    if (other->effectNode == node) return YES;
  }
  return NO;
}
- (BOOL)hasBackdropShaders { return _backdropShaderCount > 0; }
- (BOOL)hasShaderForNode:(peach_node)node {
  PeachGPUView* view = _views[@(node)];
  return view && view->shader != nullptr;
}
// the walks run for every changed layer, so they skip ARC retains on layers the tree already owns
static BOOL PeachLayerMayAppearBehind(CALayer* dirty, CALayer* shader) {
  if (!dirty || !shader || dirty == shader) return NO;
  __unsafe_unretained CALayer* chain[64];
  int depth = 0;
  for (__unsafe_unretained CALayer* cur = shader; cur && depth < 64; cur = cur.superlayer) {
    if (cur == dirty) return YES;
    chain[depth++] = cur;
  }
  __unsafe_unretained CALayer* dirtyChild = nil;
  for (__unsafe_unretained CALayer* cur = dirty; cur; cur = cur.superlayer) {
    if (cur == shader) return NO;
    for (int i = 0; i < depth; ++i) {
      if (chain[i] == cur) {
        if (i == 0 || !dirtyChild) return NO;
        __unsafe_unretained CALayer* shaderChild = chain[i - 1];
        const CGFloat dz = dirtyChild.zPosition;
        const CGFloat sz = shaderChild.zPosition;
        if (dz != sz) return dz < sz;
        NSArray<CALayer*>* subs = cur.sublayers;
        const NSUInteger di = [subs indexOfObjectIdenticalTo:dirtyChild];
        const NSUInteger si = [subs indexOfObjectIdenticalTo:shaderChild];
        return di != NSNotFound && si != NSNotFound && di < si;
      }
    }
    dirtyChild = cur;
  }
  return NO;
}

static CGRect PeachVisibleShaderRect(UIView* view, UIWindow* window) {
  if (!window) return CGRectNull;
  for (UIView* ancestor = view; ancestor; ancestor = ancestor.superview)
    if (ancestor.hidden || ancestor.alpha <= 0.001) return CGRectNull;
  const CGRect rect = [window convertRect:view.bounds fromView:view];
  return CGRectIsEmpty(CGRectIntersection(window.bounds, rect)) ? CGRectNull : rect;
}

static bool isScreenBackdropShader(PeachGPUView* view) {
  return view && view->shader && view->shader->samplesBackdrop && !view->effectNode;
}

- (void)syncBackdropShaderCountForView:(PeachGPUView*)view {
  const BOOL active = view && view.window && isScreenBackdropShader(view);
  if (active == view->countedAsBackdrop) return;
  view->countedAsBackdrop = active;
  if (active) ++_backdropShaderCount;
  else if (_backdropShaderCount) --_backdropShaderCount;
}

- (BOOL)layerMayAppearBehindAnyBackdrop:(CALayer*)layer {
  for (PeachGPUView* view in _views.objectEnumerator) {
    if (!isScreenBackdropShader(view) || !view.window) continue;
    if (PeachLayerMayAppearBehind(layer, view.layer)) return YES;
  }
  return NO;
}
- (BOOL)layerMayAppearBehindBackdrop:(CALayer*)layer order:(PeachBackdropOrder*)order {
  if (!_backdropShaderCount || !layer) return NO;
  if (!order) return [self layerMayAppearBehindAnyBackdrop:layer];
  if (!order->ready) {
    order->ready = true;
    for (PeachGPUView* view in _views.objectEnumerator) {
      if (!isScreenBackdropShader(view) || !view.window) continue;
      int depth = 0;
      for (CALayer* cur = view.layer; cur && depth < 64; cur = cur.superlayer, ++depth)
        order->shaderAncestry.insert((__bridge const void*)cur);
    }
  }
  // below the layer where its ancestry meets a shader's, every layer orders like its superlayer
  __unsafe_unretained CALayer* path[256];
  int count = 0;
  __unsafe_unretained CALayer* cur = layer;
  bool answer;
  for (;;) {
    const auto known = order->behind.find((__bridge const void*)cur);
    if (known != order->behind.end()) {
      answer = known->second;
      break;
    }
    if (count < 256) path[count++] = cur;
    __unsafe_unretained CALayer* parent = cur.superlayer;
    if (!parent || order->shaderAncestry.contains((__bridge const void*)cur) ||
        order->shaderAncestry.contains((__bridge const void*)parent)) {
      answer = [self layerMayAppearBehindAnyBackdrop:cur];
      break;
    }
    cur = parent;
  }
  for (int i = 0; i < count; ++i) order->behind[(__bridge const void*)path[i]] = answer;
  return answer;
}

- (void)invalidateBackdropShadersIntersectingRect:(CGRect)rect fromLayer:(CALayer*)sourceLayer {
  if (!_backdropShaderCount || CGRectIsNull(rect) || CGRectIsEmpty(rect)) return;
  for (PeachGPUView* view in _views.objectEnumerator) {
    if (!isScreenBackdropShader(view)) continue;
    if (sourceLayer && !PeachLayerMayAppearBehind(sourceLayer, view.layer)) continue;
    const CGRect inWindow = PeachVisibleShaderRect(view, view.window);
    if (!CGRectIntersectsRect(rect, inWindow)) continue;
    if (view->shaderDrawState && (!view->shaderDrawWidth || !view->shaderDrawHeight)) {
      _requestFrame();
      continue;
    }
    view->backdropPending = YES;
    view->backdropDirty = YES;
    [view setNeedsLayout];
  }
}
- (void)drawBackdropView:(PeachGPUView*)view dirty:(BOOL)dirty {
  if (!view->shader || view->effectNode) return;
  UIWindow* window = view.window;
  if (CGRectIsNull(PeachVisibleShaderRect(view, window))) return;
  if (view->shaderDrawState) {
    if (![self queueShaderDraw:view backdropDirty:dirty] && view->shaderDrawState) {
      view->shaderDrawState->failed.store(true, std::memory_order_release);
      _requestFrame();
    }
  }
}
- (BOOL)needsFrames {
  if (_skinRippleView) return YES;
  for (PeachGPUView* view in _views.objectEnumerator) {
    if (view->world) continue; // advanceWorldsAt: schedules its own frames
    if (!view->clientDraws) return YES;
    if (!view->shader || !view->diagnosticAnimated || shaderUsesClock(view)) continue;
    if (view->effectNode && ![self effectShowing:view]) continue;
    if (view->shader->pass.pipeline && !view->uniforms.empty() &&
        !CGRectIsNull(PeachVisibleShaderRect(view, view.window)))
      return YES;
  }
  return NO;
}
- (void)beginFrame {
  _startedInitialBackdrop = false;
}
- (BOOL)admitInitialBackdrop {
  if (std::exchange(_startedInitialBackdrop, true)) {
    _requestFrame();
    return NO;
  }
  return YES;
}
- (BOOL)bindingsChanged:(PeachGPUView*)view {
  const auto& data = view->uniforms;
  for (const auto& binding : view->bindings) {
    if (binding.offset + binding.components > data.size()) continue;
    peach_value_data value{};
    if (peach_value_get(view->diagnosticCore, binding.value, &value) != PEACH_OK) continue;
    for (uint32_t i = 0; i < binding.components; ++i)
      if (data[binding.offset + i] != float(value.number[i])) return YES;
  }
  return NO;
}
- (BOOL)hasPendingDraw {
  if ((_skinRippleView && !_skinRippleView->pendingShader) || _clientFramePending) return YES;
  for (PeachGPUView* view in _views.objectEnumerator) {
    if (!view->shader) continue;
    if (view->effectNode) {
      if (!view.window) {
        if (view->effectContent) return YES;
        continue;
      }
      UIView* content = self.viewForNode(view->effectNode);
      if (view->effectContent != content) return YES;
      if (!content.window) continue;
      const BOOL showing = [self effectShowing:view];
      if (const auto state = view->shaderDrawState) {
        if (state->failed.load(std::memory_order_acquire)) return YES;
        if (!view->shader->pass.pipeline || view->uniforms.empty()) continue;
        const BOOL listening = view->effectSource && view->effectContent.window && [self effectEnabled:view];
        const BOOL ready = state->hasSnapshot.load(std::memory_order_acquire);
        if (view->effectFramePending || listening != view->effectListening) return YES;
        if (showing != view->effectVeiled && (!showing || ready || !view->effectCaptureQueued)) return YES;
        if (!showing && view->effectPrepare && !view->effectCaptureQueued) return YES;
        if (view->effectCaptureQueued && (showing || view->effectPrepare) &&
            self.contentRevision(view->effectNode) != view->effectRevision) return YES;
        if (showing && (view->shaderUniformsDirty || view->diagnosticAnimated || [self bindingsChanged:view]))
          return YES;
        continue;
      }
      continue;
    }
    if (view->shaderDrawState) {
      if (view->shaderDrawState->failed.load(std::memory_order_acquire)) return YES;
      const bool usesClock = shaderUsesClock(view);
      const bool wantsDraw = view->shaderUniformsDirty || (!usesClock &&
          (view->diagnosticAnimated || [self bindingsChanged:view] || !view->shaderDrawWidth || !view->shaderDrawHeight));
      if (wantsDraw && view->shader->pass.pipeline && !view->uniforms.empty() &&
          !CGRectIsNull(PeachVisibleShaderRect(view, view.window))) return YES;
      continue;
    }
    if (!view->shader->pass.ready) continue;
    if (!CGRectIsNull(PeachVisibleShaderRect(view, view.window)) &&
        (view->diagnosticAnimated || [self bindingsChanged:view] ||
         view->shader->pass.dirty || !view->shader->hasCapturedBackdrop)) return YES;
  }
  return NO;
}

- (void)ensureInstance {
  if (!_instance) _instance = makeInstance();
}

- (peach_core_gpu::CssEffectRenderer*)cssViewportRenderer {
  if (!_cssViewportRenderer) {
    [self ensureInstance];
    if (!_device) _device = peach_gpu_proof::makeDevice(_instance, nullptr);
    _cssViewportRenderer = peach::apple::makeCachedCssRenderer(_device.Get());
  }
  return _cssViewportRenderer.get();
}

- (BOOL)cssForegroundIdle { return bool(_cssForeground) || _cssForegroundUnavailable; }

- (void)returnCssForeground:(const std::shared_ptr<peach_core_gpu::CssEffectRenderer>&)renderer {
  _cssForeground = renderer;
  _cssForegroundUnavailable = !renderer;
  _cssForegroundReady();
}

- (PeachCssForegroundRequest)queueCssForeground:(peach_paint::CssForegroundSource&)source
                                      complete:(void (^)(sk_sp<SkImage>))complete {
  using Request = PeachCssForegroundRequest;
  if (!_cssForeground) return _cssForegroundUnavailable ? Request::Unavailable : Request::Busy;
  if (peach_core_gpu::queueCssForeground(*_cssForeground, source.info(), &source, source.draw, complete))
    return Request::Queued;
  return peach_core_gpu::hasCssForegrounds(*_cssForeground) ? Request::Busy : Request::Unavailable;
}

- (void)flushCssForeground {
  if (!_cssForeground || !peach_core_gpu::hasCssForegrounds(*_cssForeground)) return;
  // the mount records from the live core. the worker owns the renderer until its readbacks complete.
  const auto renderer = std::move(_cssForeground);
  __weak PeachGPU* owner = self;
  dispatch_async(_cssQueue, ^{
    const bool success = peach_core_gpu::renderCssForegrounds(*renderer);
    dispatch_async(dispatch_get_main_queue(), ^{
      {
        PeachDisableActionsScope noActions;
        peach_core_gpu::finishCssForegrounds(*renderer);
      }
      [owner returnCssForeground:success ? renderer : nullptr];
    });
  });
}

- (void)clearCssViewport {
  if (!_cssViewportLayer) return;
  if (_cssViewportSurface && !_cssViewportSize.isEmpty()) _cssViewportSurface.Unconfigure();
  _cssViewportSurface = nullptr;
  [_cssViewportLayer removeFromSuperlayer];
  _cssViewportLayer = nil;
  _cssViewportSize = {};
}

- (void)orderCssViewportAbove:(CALayer*)anchor {
  CALayer* parent = anchor.superlayer;
  if (_cssViewportLayer && anchor && parent == _cssViewportLayer.superlayer)
    [parent insertSublayer:_cssViewportLayer above:anchor];
}

- (BOOL)isBatchedCssViewport:(CALayer*)layer {
  return layer && _cssViewportBatched && layer == _cssViewportLayer;
}

- (BOOL)drawCssViewport:(peach_core*)core slot:(int)slot inLayer:(CALayer*)parent scale:(CGFloat)scale
                shapes:(PeachShapeBatch*)shapes images:(PeachImageBatch*)images {
  if (slot < 0) {
    [self clearCssViewport];
    return NO;
  }
  const bool batched = shapes || images;
  const auto revision = batched ? std::array<double, 2>{} : peach_paint::cssForegroundRevision(core, slot);
  if (!batched && !_cssViewportBatched && _cssViewportLayer &&
      _cssViewportRevision == revision && _cssViewportLayer.contentsScale == scale)
    return YES;
  peach_paint::CssForegroundSource source;
  if ((!batched && !peach_paint::cssForegroundSource(core, slot, source)) ||
      (shapes && shapes->roundedFills.empty() && !PeachShapeBatch::effect())) {
    [self clearCssViewport];
    return NO;
  }
  auto* renderer = images ? nullptr : [self cssViewportRenderer];
  if (images && !_device) {
    [self ensureInstance];
    _device = peach_gpu_proof::makeDevice(_instance, nullptr);
  }
  if (!_device || (!images && !renderer)) return NO;
  if (images && !_cssImageAtlas.ready(_instance, _device)) return NO;
  if (!_cssViewportLayer) {
    _cssViewportLayer = [CAMetalLayer layer];
    auto colorSpace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    _cssViewportLayer.colorspace = colorSpace;
    CGColorSpaceRelease(colorSpace);
    _cssViewportLayer.opaque = NO;
    [parent addSublayer:_cssViewportLayer];
    wgpu::SurfaceSourceMetalLayer metal;
    metal.layer = (__bridge void*)_cssViewportLayer;
    wgpu::SurfaceDescriptor descriptor;
    descriptor.nextInChain = &metal;
    _cssViewportSurface = _instance.CreateSurface(&descriptor);
    if (!_cssViewportSurface) {
      [self clearCssViewport];
      return NO;
    }
  }
  const auto pixels = images ? images->pixels : shapes ? shapes->pixels : source.pixels;
  if (_cssViewportSize != pixels.size() || _cssViewportLayer.contentsScale != scale) {
    _cssViewportLayer.contentsScale = scale;
    _cssViewportLayer.frame = CGRectMake(pixels.x() / scale, pixels.y() / scale,
                                        pixels.width() / scale, pixels.height() / scale);
    wgpu::SurfaceConfiguration configuration;
    configuration.device = _device;
    configuration.format = wgpu::TextureFormat::BGRA8Unorm;
    configuration.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                          wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
    configuration.width = pixels.width();
    configuration.height = pixels.height();
    configuration.presentMode = wgpu::PresentMode::Fifo;
    configuration.alphaMode = wgpu::CompositeAlphaMode::Premultiplied;
    _cssViewportSurface.Configure(&configuration);
    _cssViewportSize = pixels.size();
  }
  wgpu::SurfaceTexture drawable;
  _cssViewportSurface.GetCurrentTexture(&drawable);
  const bool acquired = drawable.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal ||
                        drawable.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal;
  void* data = shapes ? static_cast<void*>(shapes) : &source;
  const auto draw = shapes ? PeachShapeBatch::draw : source.draw;
  if (acquired && (images ? _cssImageAtlas.draw(_device, drawable.texture, *images) :
      peach_core_gpu::drawCssTarget(*renderer, drawable.texture.Get(), data, draw)) &&
      _cssViewportSurface.Present() == wgpu::Status::Success) {
    _cssViewportRevision = revision;
    _cssViewportBatched = batched;
    return YES;
  }
  [self clearCssViewport];
  return NO;
}

- (wgpu::RenderPipeline)pipeline:(NSString*)name device:(const wgpu::Device&)device {
  NSString* code = [NSString stringWithContentsOfFile:[NSBundle.mainBundle pathForResource:name ofType:@"wgsl"]
                                             encoding:NSUTF8StringEncoding error:nil];
  wgpu::ShaderSourceWGSL wgsl;
  wgsl.code = code.UTF8String;
  wgpu::ShaderModuleDescriptor shaderDescriptor;
  shaderDescriptor.nextInChain = &wgsl;
  const auto shader = device.CreateShaderModule(&shaderDescriptor);
  wgpu::ColorTargetState target;
  target.format = wgpu::TextureFormat::BGRA8Unorm;
  wgpu::FragmentState fragment;
  fragment.module = shader;
  fragment.entryPoint = "fs";
  fragment.targetCount = 1;
  fragment.targets = &target;
  wgpu::RenderPipelineDescriptor descriptor;
  descriptor.vertex.module = shader;
  descriptor.vertex.entryPoint = "vs";
  descriptor.fragment = &fragment;
  return device.CreateRenderPipeline(&descriptor);
}

- (PeachGPUView*)createCanvasViewAtScale:(double)scale {
  PeachGPUView* view = [PeachGPUView new];
  view.userInteractionEnabled = NO;
  CAMetalLayer* layer = static_cast<CAMetalLayer*>(view.layer);
  layer.contentsScale = scale;
  [self ensureInstance];
  wgpu::SurfaceSourceMetalLayer source;
  source.layer = (__bridge void*)layer;
  wgpu::SurfaceDescriptor descriptor;
  descriptor.nextInChain = &source;
  view->canvas.surface = _instance.CreateSurface(&descriptor);
  return view;
}

- (BOOL)attach:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node
         scale:(double)scale clientDraws:(BOOL)clientDraws {
  if (_views[@(node)]) return YES;
  PeachGPUView* view = [self createCanvasViewAtScale:scale];
  view->clientDraws = clientDraws;
  uint32_t width, height;
  view->htmlCanvas = clientDraws && peach_node_canvas_size(core, node, &width, &height) == PEACH_OK;
  if (!view->htmlCanvas && !_attached) {
    if (!_device) _device = peach_gpu_proof::makeDevice(_instance, view->canvas.surface);
    if (!_device || peach_gpu_attach(core, surface, _device.Get(), WGPUTextureFormat_BGRA8Unorm) != PEACH_OK)
      return NO;
    _attached = YES;
  }
  _views[@(node)] = view;
  return YES;
}

- (BOOL)attach:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node scale:(double)scale {
  if (![self attach:core surface:surface node:node scale:scale clientDraws:NO]) return NO;
  if (!_triangle) _triangle = [self pipeline:@"triangle" device:_device];
  return YES;
}

- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post {
  [self ensureInstance];
  return PeachWebGPUInstallHost(context, _instance.Get(), PeachWebGPUBlockPost(post));
}

- (JSValueRef)worldRenderer:(JSContextRef)context core:(peach_core*)core node:(peach_node)node
    scale:(double)scale world:(peach_world*)world
    shader:(JSValueRef)shader schema:(JSValueRef)schema resources:(JSValueRef)resources
    exception:(JSValueRef*)exception invoke:(void (^)(JSObjectRef))invoke {
  PeachGPUView* view = _views[@(node)];
  uint32_t width, height;
  if (peach_node_canvas_size(core, node, &width, &height) != PEACH_OK ||
      (view && (!view->htmlCanvas || view->clientDraws)))
    return peach::world::jsc::failure(context, exception, PEACH_E_STATE);
  if (!view) {
    view = [self createCanvasViewAtScale:scale];
    view->htmlCanvas = YES;
  }
  if (view->world) {
    [view->world stop];
    [_worldPlayers removeObject:view->world];
  }
  PeachWorldPlayer* player = nil;
  const auto result = PeachMakeWorldPlayer(context, core, node, world, view, view->canvas.surface, shader, schema, resources,
      exception, _requestFrame, invoke, &player);
  view->world = player;
  view->worldAccessibility = player ? [[PeachWorldAccessibility alloc] initWithView:view core:core node:node] : nil;
  if (player) {
    view->owner = self;
    _views[@(node)] = view;
    if (!_worldPlayers) _worldPlayers = [NSMutableSet set];
    [_worldPlayers addObject:player];
    view.hidden = NO;
  }
  return result;
}

- (void)requestWorldFrame {
  if (_requestFrame) _requestFrame();
}

- (BOOL)advanceWorldsAt:(CFTimeInterval)time {
  BOOL active = NO;
  for (PeachWorldPlayer* player in _worldPlayers) active |= [player queueFrameAt:time];
  return active;
}

- (void)stopWorlds {
  [_worldPlayers removeAllObjects];
  for (PeachGPUView* view in _views.objectEnumerator) {
    [view->world stop];
    view->world = nil;
    view->worldAccessibility = nil;
  }
}

- (std::shared_ptr<ShaderPipelineStore>)ensureShaderStore {
  if (!_shaderStore) {
    _shaderDrawQueue = dispatch_queue_create("dev.peach.shader-draw",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    _shaderStore = std::make_shared<ShaderPipelineStore>();
  }
  return _shaderStore;
}

static std::string shaderPipelineKey(NSString* source, size_t size, bool backdrop, bool liveContent) {
  std::string key;
  key.reserve(source.length + 24);
  key.push_back(liveContent ? 'C' : backdrop ? 'L' : 'S');
  key.push_back(':');
  key.append(std::to_string(size));
  key.push_back(':');
  key.append(source.UTF8String ?: "");
  return key;
}

- (void)compileShaderSource:(NSString*)source size:(size_t)size backdrop:(BOOL)backdrop
                liveContent:(BOOL)liveContent
                 completion:(void (^)(wgpu::Device, uint32_t, CachedShaderPipeline))completion {
  [self ensureInstance];
  const auto store = [self ensureShaderStore];
  std::string cacheKey = shaderPipelineKey(source, size, backdrop, liveContent);
  wgpu::Device cachedDevice;
  uint32_t cachedMaxTex = 8192;
  CachedShaderPipeline cachedPipeline{};
  {
    std::lock_guard lock(store->cacheMutex);
    if (store->device) {
      const auto found = store->cache.find(cacheKey);
      if (found != store->cache.end()) {
        cachedDevice = store->device;
        cachedMaxTex = store->maxTex;
        cachedPipeline = found->second;
      }
    }
    if (!cachedPipeline.pipeline) {
      const auto inFlight = store->pending.find(cacheKey);
      if (inFlight != store->pending.end()) {
        if (completion) inFlight->second.push_back([completion copy]);
        return;
      }
      auto& waiters = store->pending[cacheKey];
      if (completion) waiters.push_back([completion copy]);
    }
  }
  if (cachedPipeline.pipeline) {
    if (completion) completion(cachedDevice, cachedMaxTex, cachedPipeline);
    return;
  }
  const auto instance = _instance;
  NSString* code = [source copy];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    wgpu::Device device;
    uint32_t maxTex = 8192;
    {
      std::lock_guard deviceLock(store->deviceMutex);
      if (!store->device) {
        const wgpu::FeatureName features[] = {peach::apple::layerShaderFeatures[0],
            peach::apple::layerShaderFeatures[1], wgpu::FeatureName::ImplicitDeviceSynchronization,
            wgpu::FeatureName::DawnMultiPlanarFormats, wgpu::FeatureName::MultiPlanarFormatP010};
        auto created = peach_gpu_proof::makeDevice(instance, nullptr, features);
        uint32_t createdMaxTex = 8192;
        if (created) {
          wgpu::Limits limits;
          created.GetLimits(&limits);
          if (limits.maxTextureDimension2D > 0) createdMaxTex = limits.maxTextureDimension2D;
        }
        std::lock_guard cacheLock(store->cacheMutex);
        store->device = created;
        store->maxTex = createdMaxTex;
      }
      device = store->device;
      maxTex = store->maxTex;
    }
    CachedShaderPipeline compiled{};
    if (device) {
      peach::gpu::ShaderPass pass;
      pass.configure(device, code.UTF8String, backdrop, size,
          wgpu::TextureFormat::BGRA8Unorm, false, instance, liveContent);
      if (pass.pipeline && pass.layout) {
        compiled.pipeline = std::move(pass.pipeline);
        compiled.layout = std::move(pass.layout);
      }
    }
    std::vector<void (^)(wgpu::Device, uint32_t, CachedShaderPipeline)> waiters;
    {
      std::lock_guard lock(store->cacheMutex);
      if (compiled.pipeline && compiled.layout) {
        if (store->cache.size() >= 128) store->cache.clear();
        store->cache.emplace(cacheKey, compiled);
      }
      if (const auto it = store->pending.find(cacheKey); it != store->pending.end()) {
        waiters = std::move(it->second);
        store->pending.erase(it);
      }
    }
    if (waiters.empty()) return;
    __block auto deliver = std::move(waiters);
    dispatch_async(dispatch_get_main_queue(), ^{
      for (const auto& cb : deliver) cb(device, maxTex, compiled);
    });
  });
}

- (void)prewarmShader:(NSString*)source backdrop:(BOOL)backdrop content:(BOOL)content size:(double)size {
  if (!peach::gpu::shaderUniformSize(size) || (content && size < 128)) return;
  [self compileShaderSource:source size:size_t(size) backdrop:backdrop liveContent:content completion:nil];
}

- (void)compileShaderForView:(PeachGPUView*)view source:(NSString*)source size:(size_t)size {
  const bool backdrop = view->shader->samplesBackdrop;
  const bool liveContent = view->shader->liveContent;
  view->shaderDrawState = std::make_shared<OffMainShaderDraw>();
  view->shaderUniformsDirty = NO;
  view->shaderDrawWidth = 0;
  view->shaderDrawHeight = 0;
  view->pendingShader = std::make_shared<PendingShader>(size);
  const std::weak_ptr<PendingShader> pending = view->pendingShader;
  __weak PeachGPU* owner = self;
  __weak PeachGPUView* target = view;
  [self compileShaderSource:source size:size backdrop:backdrop liveContent:liveContent
                 completion:^(wgpu::Device device, uint32_t maxTex, CachedShaderPipeline compiled) {
    PeachGPU* gpu = owner;
    PeachGPUView* live = target;
    const auto job = pending.lock();
    if (!gpu || !live || !job || live->pendingShader != job) return;
    live->pendingShader.reset();
    if (!device || !compiled.pipeline) {
      if (live == gpu->_skinRippleView) [gpu clearSkinRipple];
      return;
    }
    gpu->_shaderDrawDevice = device;
    gpu->_shaderMaxTextureDimension = maxTex;
    live->shader->pass.configureWithPipeline(device, std::move(compiled.pipeline),
        std::move(compiled.layout), job->size, backdrop, false, liveContent);
    if (!job->uniforms.empty()) {
      live->uniforms = std::move(job->uniforms);
      [gpu patchUniforms:live force:YES];
    }
    gpu->_requestFrame();
  }];
}

- (BOOL)shader:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node
         scale:(double)scale source:(NSString*)source backdrop:(BOOL)backdrop live:(BOOL)live
          content:(BOOL)content size:(double)size {
  (void)surface;
  if (!peach::gpu::shaderUniformSize(size) || (content && size < 128)) return NO;
  PeachGPUView* view = _views[@(node)];
  if (!view) {
    view = [self createCanvasViewAtScale:scale];
    view->clientDraws = YES;
    _views[@(node)] = view;
  }
  view->owner = self;
  view->diagnosticCore = core;
  view->diagnosticTargetResolved = NO;
  view->diagnosticTarget[0] = '\0';
  if (view->shader) {
    view->shaderClock.stop();
    [self endEffect:view];
    view->shader->disposed.store(true, std::memory_order_release);
  }
  view->shader = std::make_shared<peach::apple::LayerShader>();
  view->shader->surface = view->canvas.surface;
  view.layer.opaque = NO;
  view->shader->samplesBackdrop = backdrop;
  view->shader->liveContent = content;
  view->liveBackdrop = live;
  view->backdropPending = NO;
  view->backdropDirty = NO;
  if (backdrop) {
    if (!_liveBackdropCopy) _liveBackdropCopy = std::make_shared<peach::apple::LayerCopy>();
    view->shader->copier = _liveBackdropCopy;
  }
  view->uniforms.clear();
  view->bindings.clear();
  [self syncBackdropShaderCountForView:view];
  if (shaderUsesClock(view)) [_clockShaders addObject:view];
  else [_clockShaders removeObject:view];
  [self compileShaderForView:view source:source size:size_t(size)];
  return YES;
}

- (BOOL)shaderUniforms:(peach_node)node bytes:(const void*)bytes size:(size_t)size target:(const char**)target {
  PeachGPUView* view = _views[@(node)];
  if (!view || !view->shader) return NO;
  if (target && !view->diagnosticTargetResolved) {
    view->diagnosticTargetResolved = YES;
    size_t length = 0;
    const auto source = peach_interaction_target(view->diagnosticCore, node,
      view->diagnosticTarget, sizeof(view->diagnosticTarget) - 1, &length);
    if (source != PEACH_INTERACTION_SOURCE_NONE && source != PEACH_INTERACTION_SOURCE_IGNORED &&
        length < sizeof(view->diagnosticTarget)) view->diagnosticTarget[length] = '\0';
    else view->diagnosticTarget[0] = '\0';
  }
  if (target) *target = view->diagnosticTarget[0] ? view->diagnosticTarget : nullptr;
  if (auto& pending = view->pendingShader) {
    if (size == pending->size) {
      pending->uniforms.resize(size / sizeof(float));
      std::memcpy(pending->uniforms.data(), bytes, size);
    }
    return NO;
  }
  if (!view->shader->pass.pipeline || size != view->shader->pass.uniforms.GetSize()) return NO;
  const auto count = size / sizeof(float);
  const bool changed = view->uniforms.size() != count ||
      std::memcmp(view->uniforms.data(), bytes, size) != 0;
  if (changed) {
    view->uniforms.resize(count);
    std::memcpy(view->uniforms.data(), bytes, size);
  }
  return [self patchUniforms:view force:changed];
}

- (BOOL)shaderBind:(peach_node)node offset:(uint32_t)offset value:(peach_value)value components:(uint32_t)components {
  PeachGPUView* view = _views[@(node)];
  if (!view || !view->shader || components < 1 || components > 4) return NO;
  const auto& uniforms = view->shader->pass.uniforms;
  const auto size = view->pendingShader ? view->pendingShader->size
      : uniforms ? uniforms.GetSize() : 0;
  if (uint64_t(offset) + components > size / sizeof(float)) return NO;
  std::erase_if(view->bindings, [&](const ShaderBinding& binding) { return binding.offset == offset; });
  if (value) view->bindings.push_back({offset, components, value});
  view->shaderClock.stop();
  if (shaderUsesClock(view)) [_clockShaders addObject:view];
  else [_clockShaders removeObject:view];
  return YES;
}

// writes bound values and the clock into the uniforms; true when anything changed.
- (BOOL)patchUniforms:(PeachGPUView*)view force:(BOOL)force {
  auto& data = view->uniforms;
  if (data.size() < 8 || !view->shader->pass.pipeline) return NO;
  bool changed = force;
  for (const auto& binding : view->bindings) {
    if (binding.offset + binding.components > data.size()) continue;
    peach_value_data value{};
    if (peach_value_get(view->diagnosticCore, binding.value, &value) != PEACH_OK) continue;
    for (uint32_t i = 0; i < binding.components; ++i) {
      const float next = float(value.number[i]);
      if (data[binding.offset + i] == next) continue;
      data[binding.offset + i] = next;
      changed = true;
    }
  }
  if (view->diagnosticAnimated && !shaderUsesClock(view)) {
    data[4] = float(CACurrentMediaTime() - view->animationStart);
    changed = true;
  }
  if (changed && view->shaderDrawState) view->shaderUniformsDirty = YES;
  return changed;
}

- (BOOL)shaderEffect:(peach_node)node content:(peach_node)content prepare:(BOOL)prepare active:(BOOL)active
         activeValue:(peach_value)activeValue automatic:(BOOL)automatic {
  PeachGPUView* view = _views[@(node)];
  if (!view || !view->shader || !view->shader->samplesBackdrop || view->liveBackdrop || !content) return NO;
  if (view->effectNode != content) [self endEffect:view];
  view->effectNode = content;
  [self syncBackdropShaderCountForView:view];
  view->effectPrepare = prepare;
  view->effectActive = active;
  view->effectAutomatic = automatic;
  view->effectActiveValue = activeValue;
  return YES;
}

- (BOOL)effectShowing:(PeachGPUView*)view {
  return [self effectEnabled:view] && (!view->effectSource || [view->effectSource frame]);
}

- (BOOL)effectEnabled:(PeachGPUView*)view {
  if (!view->effectActiveValue)
    return view->effectActive || (view->effectAutomatic && view->effectSource);
  peach_value_data value{};
  return peach_value_get(view->diagnosticCore, view->effectActiveValue, &value) == PEACH_OK && value.number[0] != 0;
}

- (void)releaseOffMainSnapshot:(PeachGPUView*)view {
  view->effectCaptureQueued = NO;
  view->effectHasOverlay = NO;
  view->effectLastFrame.reset();
  const auto state = view->shaderDrawState;
  const auto shader = view->shader;
  if (!state || !shader || !_shaderDrawQueue || !_shaderDrawDevice) return;
  bool schedule;
  {
    std::lock_guard lock(state->mutex);
    state->pending.reset();
    state->releaseSnapshot = true;
    ++state->generation;
    state->hasSnapshot.store(false, std::memory_order_release);
    schedule = !std::exchange(state->queued, true);
  }
  if (schedule) {
    __weak PeachGPU* owner = self;
    peach::apple::scheduleShaderDraw(_shaderDrawQueue, state, shader, _instance, _shaderDrawDevice, ^{
      PeachGPU* gpu = owner;
      if (gpu) gpu->_requestFrame();
    });
  }
}

- (void)endEffect:(PeachGPUView*)view {
  [view->effectSource listen:view wake:nil];
  view->effectSource = nil;
  view->effectListening = NO;
  view->effectFramePending = NO;
  if (view->effectVeiled) view->effectContent.layer.hidden = NO;
  view->effectVeiled = NO;
  view->effectNode = 0;
  view->effectContent = nil;
  [self releaseOffMainSnapshot:view];
}

- (peach_status)drawEffect:(PeachGPUView*)view {
  UIView* content = view.window ? self.viewForNode(view->effectNode) : nil;
  const auto state = view->shaderDrawState;
  const auto shader = view->shader;
  if (!state) return PEACH_OK;
  if (state->failed.exchange(false, std::memory_order_acq_rel)) return PEACH_E_HOST;
  if (content != view->effectContent) {
    if (view->effectVeiled) view->effectContent.layer.hidden = NO;
    view->effectVeiled = NO;
    view->effectContent = content;
    [self releaseOffMainSnapshot:view];
  }
  UIWindow* window = content.window;
  CALayer* producer = shader->liveContent ? peach::apple::findFrameLayer(content.layer) : nil;
  PeachLayerFrameSource* source = peach::apple::layerFrameSource(producer);
  if (source != view->effectSource) {
    [view->effectSource listen:view wake:nil];
    view->effectSource = source;
    view->effectListening = NO;
    [self releaseOffMainSnapshot:view];
  }
  const BOOL listening = source && window && [self effectEnabled:view];
  if (listening != view->effectListening) {
    view->effectListening = listening;
    if (listening) {
      __weak PeachGPU* owner = self;
      __weak PeachGPUView* target = view;
      [source listen:view wake:^{
        PeachGPU* gpu = owner;
        PeachGPUView* live = target;
        if (!gpu || !live) return;
        live->effectFramePending = YES;
        gpu->_requestFrame();
      }];
    } else {
      [source listen:view wake:nil];
      view->effectLastFrame.reset();
    }
  }
  const BOOL framePending = std::exchange(view->effectFramePending, NO);
  const BOOL showing = [self effectShowing:view];
  if (!showing) {
    if (view->effectVeiled) {
      PeachDisableActionsScope noActions;
      content.layer.hidden = NO;
      view.hidden = YES;
      view->effectVeiled = NO;
    }
    view.hidden = YES;
    if (!view->effectPrepare) {
      if (view->effectCaptureQueued || state->hasSnapshot.load(std::memory_order_acquire))
        [self releaseOffMainSnapshot:view];
      return PEACH_OK;
    }
    if (!window || (view->effectCaptureQueued &&
        self.contentRevision(view->effectNode) == view->effectRevision)) return PEACH_OK;
  }
  if (!window || !shader->pass.pipeline || view->uniforms.empty()) return PEACH_OK;
  if (!showing && ![self admitInitialBackdrop]) return PEACH_OK;
  [self patchUniforms:view force:NO];
  CAMetalLayer* layer = static_cast<CAMetalLayer*>(view.layer);
  if (content && view->uniforms.size() >= 12) {
    const CGRect inTarget = [layer convertRect:content.layer.bounds fromLayer:content.layer];
    const CGSize size = layer.bounds.size;
    if (size.width > 0 && size.height > 0) {
      const float rect[4] = {float(inTarget.origin.x / size.width), float(inTarget.origin.y / size.height),
          float(inTarget.size.width / size.width), float(inTarget.size.height / size.height)};
      if (std::memcmp(view->uniforms.data() + 8, rect, sizeof rect) != 0) {
        std::memcpy(view->uniforms.data() + 8, rect, sizeof rect);
        view->shaderUniformsDirty = YES;
      }
    }
  }
  const auto [w, h, resX, resY, scale] = peach::apple::shaderGeometry(layer,
      view.traitCollection.displayScale, _shaderMaxTextureDimension ?: 8192u);
  if (!w || !h) return PEACH_OK;
  const bool geometryChanged = view->shaderDrawWidth != w || view->shaderDrawHeight != h ||
      layer.contentsScale != scale;
  std::optional<peach::apple::LayerBackdropCapture> capture;
  std::optional<peach::apple::LayerBackdropCapture> overlayCapture;
  // a copy shares the layers' contents, so it waits for images to decode and follows later changes
  const double revision = self.contentRevision(view->effectNode);
  if (revision < 0 && !view->effectCaptureQueued) return PEACH_OK;
  if (revision >= 0 && (!view->effectCaptureQueued || geometryChanged || revision != view->effectRevision)) {
    if (!shader->copier) return PEACH_OK;
    const CGRect rect = [content.layer convertRect:layer.bounds fromLayer:layer];
    if (producer && content) {
      const peach::apple::LayerFrameSiblings layers(producer, content.layer);
      CALayer* copied = shader->copier->copy(content.layer, rect, layers.above, content.layer);
      if (!copied) return PEACH_OK;
      capture = peach::apple::LayerBackdropCapture{copied, rect.size, scale};
      if (layers.hasOverlay) {
        CALayer* copiedOverlay = shader->copier->copy(content.layer, rect, layers.below, content.layer, layers.ancestors);
        if (copiedOverlay) overlayCapture = peach::apple::LayerBackdropCapture{copiedOverlay, rect.size, scale};
      }
      view->effectHasOverlay = overlayCapture.has_value();
    } else {
      CALayer* copied = shader->copier->copy(content.layer, rect, {}, content.layer);
      if (!copied) return PEACH_OK;
      capture = peach::apple::LayerBackdropCapture{copied, rect.size, scale};
      view->effectHasOverlay = NO;
    }
    view->effectCaptureQueued = YES;
    view->effectRevision = revision;
  }
  PeachLayerFrame latest = source ? [source frame] : PeachLayerFrame{};
  if (shader->pass.liveContent && view->uniforms.size() >= 20) {
    std::array<float, 20> liveUniforms{};
    if (latest && producer) {
      liveUniforms = peach::apple::layerFrameUniforms(latest.get(), producer, content.layer, layer, view->effectHasOverlay);
    } else {
      liveUniforms[17] = float(view->effectHasOverlay);
    }
    float* tail = view->uniforms.data() + (view->uniforms.size() - 20);
    if (std::memcmp(tail, liveUniforms.data(), sizeof liveUniforms) != 0) {
      std::memcpy(tail, liveUniforms.data(), sizeof liveUniforms);
      view->shaderUniformsDirty = YES;
    }
  }
  const bool liveFrameChanged = latest != view->effectLastFrame.lock();
  if (view->shaderUniformsDirty || geometryChanged || capture || framePending || liveFrameChanged) {
    if (layer.contentsScale != scale) layer.contentsScale = scale;
    view->shaderDrawWidth = w;
    view->shaderDrawHeight = h;
    view->shaderUniformsDirty = NO;
    view->effectLastFrame = latest;
    bool schedule;
    {
      std::lock_guard lock(state->mutex);
      if (!capture && state->pending) {
        capture = std::move(state->pending->backdrop);
        overlayCapture = std::move(state->pending->overlay);
      }
      state->pending = OffMainShaderDraw::Frame{w, h, resX, resY, view->uniforms, std::move(capture),
          std::move(overlayCapture), std::move(latest), source != nil};
      schedule = !std::exchange(state->queued, true);
    }
    if (schedule) {
      __weak PeachGPU* owner = self;
      peach::apple::scheduleShaderDraw(_shaderDrawQueue, state, shader, _instance, _shaderDrawDevice, ^{
        PeachGPU* gpu = owner;
        if (gpu) gpu->_requestFrame();
      });
    }
  }
  if (showing && !view->effectVeiled && state->hasSnapshot.load(std::memory_order_acquire)) {
    PeachDisableActionsScope noActions;
    content.layer.hidden = YES;
    view.hidden = NO;
    view->effectVeiled = YES;
  }
  return PEACH_OK;
}

- (void)shaderAnimation:(peach_node)node active:(BOOL)active {
  PeachGPUView* view = _views[@(node)];
  if (!view || !view->shader || view->diagnosticAnimated == active) return;
  view->diagnosticAnimated = active;
  if (active) view->animationStart = CACurrentMediaTime();
  if (shaderUsesClock(view)) [_clockShaders addObject:view];
  else {
    view->shaderClock.stop();
    [_clockShaders removeObject:view];
  }
  PeachDiagnosticAnimation(active);
}

- (void)clearSkinRipple {
  UIView* hold = _skinRippleHold;
  _skinRippleHold = nil;
  _skinRippleFrameQueued = NO;
  [hold removeFromSuperview];
  PeachGPUView* view = _skinRippleView;
  _skinRippleView = nil;
  _skinRippleCapture.reset();
  if (!view) return;
  view->pendingShader.reset();
  auto shader = std::move(view->shader);
  view->shaderDrawState.reset();
  if (shader) {
    shader->disposed.store(true, std::memory_order_release);
    CALayer* layer = view.layer;
    __block auto shaderKeep = std::move(shader);
    dispatch_queue_t q = _shaderDrawQueue ?: dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
    dispatch_async(q, ^{
      if (shaderKeep->width && shaderKeep->height) shaderKeep->surface.Unconfigure();
      shaderKeep.reset();
      dispatch_async(dispatch_get_main_queue(), ^{ (void)layer; });
    });
  }
  [view removeFromSuperview];
}

- (JSValueRef)captureLayer:(CALayer*)target
                 localRect:(CGRect)localRect
                    window:(UIWindow*)window
              maxDimension:(double)maxDimension
                   context:(JSContextRef)context {
  if (!target || !window || CGRectIsEmpty(localRect)) return JSValueMakeNull(context);
  CALayer* presented = target.presentationLayer ?: target;
  CALayer* winPresented = presented == target ? window.layer : (window.layer.presentationLayer ?: window.layer);
  const CGRect boundsInWindow = [winPresented convertRect:localRect fromLayer:presented];
  if (CGRectIsEmpty(boundsInWindow) ||
      !std::isfinite(boundsInWindow.origin.x) || !std::isfinite(boundsInWindow.origin.y) ||
      !std::isfinite(boundsInWindow.size.width) || !std::isfinite(boundsInWindow.size.height))
    return JSValueMakeNull(context);
  CGFloat scale = window.screen.scale ?: UIScreen.mainScreen.scale;
  if (scale <= 0) scale = 1;
  const CGFloat longest = std::max(boundsInWindow.size.width, boundsInWindow.size.height);
  const double maxLimit = double(_shaderMaxTextureDimension ?: 8192u);
  const double cap = (maxDimension > 0 && std::isfinite(maxDimension))
      ? std::min(maxDimension, maxLimit) : maxLimit;
  if (longest * scale > cap) scale = CGFloat(cap / longest);
  const uint32_t pixelW = std::max<uint32_t>(1, uint32_t(std::lround(boundsInWindow.size.width * scale)));
  const uint32_t pixelH = std::max<uint32_t>(1, uint32_t(std::lround(boundsInWindow.size.height * scale)));
  if (!_liveBackdropCopy) _liveBackdropCopy = std::make_shared<peach::apple::LayerCopy>();
  CALayer* copied = _liveBackdropCopy->copy(target, localRect, {}, target);
  if (!copied) return JSValueMakeNull(context);
  IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{
    (__bridge NSString*)kIOSurfaceWidth: @(pixelW),
    (__bridge NSString*)kIOSurfaceHeight: @(pixelH),
    (__bridge NSString*)kIOSurfaceBytesPerElement: @4,
    (__bridge NSString*)kIOSurfacePixelFormat: @(static_cast<uint32_t>('BGRA')),
  });
  if (!surface) return JSValueMakeNull(context);
  MTLTextureDescriptor* desc = [MTLTextureDescriptor
      texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:pixelW height:pixelH mipmapped:NO];
  desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
  id<MTLTexture> destination = [_liveBackdropCopy->device() newTextureWithDescriptor:desc iosurface:surface plane:0];
  if (!destination) {
    CFRelease(surface);
    return JSValueMakeNull(context);
  }
  id<MTLSharedEvent> event = nil;
  const uint64_t signaled = _liveBackdropCopy->drawNow(copied, localRect.size, scale, destination, &event);
  JSObjectRef image = PeachWebGPUMakeSurfaceBitmap(context, surface, (__bridge void*)event, signaled, true);
  CFRelease(surface);
  JSObjectRef bounds = JSObjectMake(context, nullptr, nullptr);
  auto setNum = [&](JSObjectRef obj, const char* name, double v) {
    JSStringRef k = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(context, obj, k, JSValueMakeNumber(context, v), kJSPropertyAttributeNone, nullptr);
    JSStringRelease(k);
  };
  setNum(bounds, "x", boundsInWindow.origin.x);
  setNum(bounds, "y", boundsInWindow.origin.y);
  setNum(bounds, "width", boundsInWindow.size.width);
  setNum(bounds, "height", boundsInWindow.size.height);
  JSObjectRef out = JSObjectMake(context, nullptr, nullptr);
  JSStringRef imageKey = JSStringCreateWithUTF8CString("image");
  JSObjectSetProperty(context, out, imageKey, image, kJSPropertyAttributeNone, nullptr);
  JSStringRelease(imageKey);
  JSStringRef boundsKey = JSStringCreateWithUTF8CString("bounds");
  JSObjectSetProperty(context, out, boundsKey, bounds, kJSPropertyAttributeNone, nullptr);
  JSStringRelease(boundsKey);
  return out;
}

- (void)skinRipple:(UIView*)root source:(NSString*)source duration:(double)duration {
  if (UIAccessibilityIsReduceMotionEnabled() || !root.window || CGRectIsEmpty(root.bounds)) return;
  if (!_liveBackdropCopy) _liveBackdropCopy = std::make_shared<peach::apple::LayerCopy>();
  CALayer* snapshotTree = _liveBackdropCopy->copy(root.layer, root.bounds, {});
  if (!snapshotTree) return;
  // cover the incoming skin synchronously until the off-main ripple shader presents frame 0.
  UIView* hold = [root snapshotViewAfterScreenUpdates:NO];
  [self clearSkinRipple];
  if (hold) {
    hold.frame = root.bounds;
    hold.userInteractionEnabled = NO;
    hold.layer.zPosition = CGFLOAT_MAX - 1;
    _skinRippleHold = hold;
    [root addSubview:hold];
  }
  PeachGPUView* view = [PeachGPUView new];
  view.frame = root.bounds;
  view.userInteractionEnabled = NO;
  view.opaque = NO;
  auto* layer = static_cast<CAMetalLayer*>(view.layer);
  layer.zPosition = CGFLOAT_MAX;
  [self ensureInstance];
  wgpu::SurfaceSourceMetalLayer sourceLayer;
  sourceLayer.layer = (__bridge void*)layer;
  wgpu::SurfaceDescriptor descriptor;
  descriptor.nextInChain = &sourceLayer;
  const auto surface = _instance.CreateSurface(&descriptor);
  view->shader = std::make_shared<peach::apple::LayerShader>();
  view->shader->surface = surface;
  view->shader->samplesBackdrop = true;
  view->shader->copier = _liveBackdropCopy;
  view->liveBackdrop = YES;
  [self compileShaderForView:view source:source size:32];
  _skinRippleView = view;
  _skinRippleCapture = peach::apple::LayerBackdropCapture{
      snapshotTree, root.bounds.size, root.traitCollection.displayScale};
  _skinRippleStart = 0;
  _skinRippleDuration = duration / 1000;
  _skinRippleFrameQueued = NO;
  [root addSubview:view];
}

- (void)drawSkinRipple {
  PeachGPUView* view = _skinRippleView;
  if (!view) return;
  if (!view.window || !CGRectEqualToRect(view.frame, view.superview.bounds) ||
      UIAccessibilityIsReduceMotionEnabled()) {
    [self clearSkinRipple];
    return;
  }
  if (view->pendingShader || !view->shader || !view->shaderDrawState) return;
  const auto state = view->shaderDrawState;
  if (state->failed.exchange(false, std::memory_order_acq_rel)) {
    [self clearSkinRipple];
    return;
  }
  const BOOL ready = state->hasSnapshot.load(std::memory_order_acquire);
  double elapsed = 0;
  if (ready) {
    if (_skinRippleHold) {
      PeachDisableActionsScope noActions;
      [_skinRippleHold removeFromSuperview];
      _skinRippleHold = nil;
    }
    const double now = CACurrentMediaTime();
    if (!_skinRippleStart) _skinRippleStart = now;
    elapsed = now - _skinRippleStart;
    if (elapsed >= _skinRippleDuration) {
      [self clearSkinRipple];
      return;
    }
  } else if (_skinRippleFrameQueued) {
    return;
  }
  CAMetalLayer* layer = static_cast<CAMetalLayer*>(view.layer);
  const auto [w, h, resX, resY, scale] = peach::apple::shaderGeometry(layer,
      view.traitCollection.displayScale, _shaderMaxTextureDimension ?: 8192u);
  if (!w || !h) return;
  if (layer.contentsScale != scale) layer.contentsScale = scale;
  std::optional<peach::apple::LayerBackdropCapture> backdrop = std::exchange(_skinRippleCapture, std::nullopt);
  std::vector<float> data{0, 0, 0, 0, float(elapsed), 0, 0, 0};
  bool schedule;
  {
    std::lock_guard lock(state->mutex);
    if (!backdrop && state->pending) backdrop = std::move(state->pending->backdrop);
    state->pending = OffMainShaderDraw::Frame{w, h, resX, resY, std::move(data), std::move(backdrop)};
    schedule = !std::exchange(state->queued, true);
  }
  if (!ready) _skinRippleFrameQueued = YES;
  if (schedule) {
    __weak PeachGPU* owner = self;
    peach::apple::scheduleShaderDraw(_shaderDrawQueue, state, view->shader, _instance, _shaderDrawDevice, ^{
      PeachGPU* gpu = owner;
      if (gpu) gpu->_requestFrame();
    });
  }
}

- (JSObjectRef)canvas:(JSGlobalContextRef)context core:(peach_core*)core surface:(peach_surface)surface
                node:(peach_node)node scale:(double)scale post:(void (^)(void (^task)(void)))post
        requestFrame:(void (^)(void))requestFrame {
  if (![self attach:core surface:surface node:node scale:scale clientDraws:YES]) return nullptr;
  PeachGPUView* view = _views[@(node)];
  if (!view->clientDraws) return nullptr;
  _clientContext = context;
  __weak PeachGPU* owner = self;
  __weak PeachGPUView* target = view;
  if (view->htmlCanvas) {
    return PeachWebGPUMakeHTMLCanvasContext(context, ^bool(uint32_t* width, uint32_t* height) {
      return target && peach_node_canvas_size(core, node, width, height) == PEACH_OK;
    }, ^{
      if (PeachGPU* gpu = owner) gpu->_clientFramePending = YES;
      requestFrame();
    }, ^(WGPUDevice rawDevice, WGPUTexture rawTexture, bool opaque) {
      PeachGPU* gpu = owner;
      PeachGPUView* live = target;
      if (!gpu || !live.window) return;
      live->opaque = opaque;
      live->hasFrame = [gpu present:live texture:wgpu::Texture(rawTexture) device:wgpu::Device(rawDevice)];
      live.hidden = !live->hasFrame;
    }, ^{
      PeachGPUView* live = target;
      if (live) {
        live->hasFrame = NO;
        live.hidden = YES;
      }
    });
  }
  if (!_clientDevice) _clientDevice = PeachWebGPUWrapHostDevice(context, _device.Get(), PeachWebGPUBlockPost(post));
  return PeachWebGPUMakeLayerContext(context, _clientDevice, ^WGPUTexture(bool opaque) {
    PeachGPUView* live = target;
    if (!live) return nullptr;
    WGPUTexture raw = nullptr;
    if (peach_gpu_layer_acquire(core, node, opaque ? PEACH_GPU_LAYER_OPAQUE : 0, &raw) != PEACH_OK)
      return nullptr;
    live->acquired = wgpu::Texture(raw);
    live->opaque = opaque;
    return raw;
  }, ^bool {
    PeachGPU* gpu = owner;
    PeachGPUView* live = target;
    if (!gpu || !live || !live->acquired) return false;
    wgpu::Texture texture = std::move(live->acquired);
    if (peach_gpu_layer_present(core, node) != PEACH_OK) return false;
    if (!live.window) return true;
    return [gpu present:live texture:texture device:gpu->_device];
  }, nil, nil);
}

- (BOOL)present:(PeachGPUView*)view texture:(const wgpu::Texture&)texture device:(const wgpu::Device&)device {
  return view->canvas.present(static_cast<CAMetalLayer*>(view.layer), device, texture, view->opaque);
}

- (peach_status)draw:(peach_core*)core {
  return [self draw:core backdropDirtyRect:CGRectInfinite];
}

- (void)shaderSceneChanged:(NSNotification*)notification {
  for (PeachGPUView* view in _clockShaders) {
    if (notification.object == view.window.windowScene || notification.object == UIApplication.sharedApplication)
      [self syncShaderClock:view];
  }
}

- (void)shaderThermalChanged:(NSNotification*)notification {
  __weak PeachGPU* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachGPU* owner = weakSelf;
    if (!owner) return;
    for (PeachGPUView* view in owner->_clockShaders) [owner syncShaderClock:view];
  });
}

- (void)refreshShaderVisibilityInView:(UIView*)ancestor {
  for (PeachGPUView* view in _clockShaders)
    if (!ancestor || [view isDescendantOfView:ancestor]) [self syncShaderClock:view];
  for (PeachGPUView* view in _views.objectEnumerator) {
    if (!view->shader || !view->shaderDrawState || shaderUsesClock(view)) continue;
    if (ancestor && ![view isDescendantOfView:ancestor]) continue;
    if (!CGRectIsNull(PeachVisibleShaderRect(view, view.window)))
      [self requestShaderFrameForView:view];
  }
}

- (void)requestShaderFrameForView:(PeachGPUView*)view {
  if (!view->shader || !view->shader->pass.pipeline || view->uniforms.empty()) return;
  if (shaderUsesClock(view)) {
    [self syncShaderClock:view];
    return;
  }
  const auto [w, h, resX, resY, scale] = peach::apple::shaderGeometry(
      static_cast<CAMetalLayer*>(view.layer), view.traitCollection.displayScale,
      _shaderMaxTextureDimension ?: 8192u);
  if (view->shaderUniformsDirty || !view->shaderDrawWidth || !view->shaderDrawHeight ||
      (w && h && (view->shaderDrawWidth != w || view->shaderDrawHeight != h))) {
    _requestFrame();
  }
}

- (void)syncShaderClock:(PeachGPUView*)view {
  UIWindow* window = view.window;
  UIWindowScene* scene = window.windowScene;
  if (!view->shader->pass.pipeline || view->uniforms.size() < 8 || !window ||
      scene.activationState == UISceneActivationStateBackground ||
      UIApplication.sharedApplication.applicationState == UIApplicationStateBackground ||
      !peach::apple::layerComposited(view.layer, window.layer)) {
    view->shaderClock.stop();
    return;
  }
  CAMetalLayer* layer = static_cast<CAMetalLayer*>(view.layer);
  const auto geometry = peach::apple::shaderGeometry(layer, view.traitCollection.displayScale,
      _shaderMaxTextureDimension ?: 8192u);
  if (!geometry.width || !geometry.height) {
    view->shaderClock.stop();
    return;
  }
  if (layer.contentsScale != geometry.scale) layer.contentsScale = geometry.scale;
  if (view->shaderClock.running()) {
    UIScreen* screen = scene.screen ?: UIScreen.mainScreen;
    view->shaderClock.setFrameRate(screen.maximumFramesPerSecond);
    view->shaderClock.update(geometry, view->uniforms, view->shaderUniformsDirty);
  } else {
    const auto state = view->shaderDrawState;
    {
      std::lock_guard lock(state->mutex);
      state->pending.reset();
    }
    __weak PeachGPU* owner = self;
    __weak PeachGPUView* target = view;
    UIScreen* screen = scene.screen ?: UIScreen.mainScreen;
    view->shaderClock.start(geometry, view->uniforms, view->animationStart, ^CADisplayLink*(id receiver, SEL tick) {
      if (@available(iOS 27.0, *)) {
        if (scene) return [scene displayLinkWithTarget:receiver selector:tick];
      }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      return [screen displayLinkWithTarget:receiver selector:tick];
#pragma clang diagnostic pop
    }, screen.maximumFramesPerSecond, _shaderDrawQueue, view->shader, _instance, _shaderDrawDevice, ^{
      PeachGPU* gpu = owner;
      PeachGPUView* live = target;
      if (!gpu || !live || live->shaderDrawState != state) return;
      state->failed.store(true, std::memory_order_release);
      gpu->_requestFrame();
    });
  }
  view->shaderUniformsDirty = NO;
}

- (BOOL)queueShaderDraw:(PeachGPUView*)view backdropDirty:(BOOL)backdropDirty {
  const auto state = view->shaderDrawState;
  const auto shader = view->shader;
  if (!state || !shader->pass.pipeline || view->uniforms.empty()) return YES;
  UIWindow* window = view.window;
  CAMetalLayer* layer = static_cast<CAMetalLayer*>(view.layer);
  const auto [w, h, resX, resY, scale] = peach::apple::shaderGeometry(layer,
      view.traitCollection.displayScale, _shaderMaxTextureDimension ?: 8192u);
  if (!w || !h) return YES;
  const bool geometryChanged = view->shaderDrawWidth != w || view->shaderDrawHeight != h ||
      layer.contentsScale != scale;
  std::optional<peach::apple::LayerBackdropCapture> backdrop;
  if (shader->samplesBackdrop && (backdropDirty || geometryChanged || !view->shaderDrawWidth)) {
    if (!view->shaderDrawWidth && ![self admitInitialBackdrop]) return YES;
    if (!shader->copier) return YES;
    backdrop = peach::apple::ShaderBackdrop::captureLayers(*shader->copier, window.layer, layer, scale);
    if (!backdrop) return NO;
    shader->lastOrigin = [window convertRect:view.bounds fromView:view].origin;
  }
  if (!view->shaderUniformsDirty && !geometryChanged && !backdrop) return YES;
  if (layer.contentsScale != scale) layer.contentsScale = scale;
  view->shaderDrawWidth = w;
  view->shaderDrawHeight = h;
  view->shaderUniformsDirty = NO;
  bool schedule;
  {
    std::lock_guard lock(state->mutex);
    if (!backdrop && state->pending) backdrop = std::move(state->pending->backdrop);
    state->pending = OffMainShaderDraw::Frame{w, h, resX, resY, view->uniforms, std::move(backdrop)};
    schedule = !std::exchange(state->queued, true);
  }
  if (schedule) {
    __weak PeachGPU* owner = self;
    peach::apple::scheduleShaderDraw(_shaderDrawQueue, state, shader, _instance, _shaderDrawDevice, ^{
      PeachGPU* gpu = owner;
      if (gpu) gpu->_requestFrame();
    });
  }
  return YES;
}

- (peach_status)draw:(peach_core*)core backdropDirtyRect:(CGRect)dirtyRect {
  [self drawSkinRipple];
  if (_clientContext) {
    _clientFramePending = NO;
    PeachWebGPUPresentLayerFrames(_clientContext);
  }
  for (NSNumber* key in _views.allKeys) {
    PeachGPUView* view = _views[key];
    if (view->world) continue;
    if (view->shader) {
      if (view->effectNode) {
        const auto status = [self drawEffect:view];
        if (status != PEACH_OK) return status;
        continue;
      }
      UIWindow* window = view.window;
      if (const auto state = view->shaderDrawState) {
        if (state->failed.exchange(false, std::memory_order_acq_rel)) return PEACH_E_HOST;
        if (shaderUsesClock(view)) {
          [self syncShaderClock:view];
          continue;
        }
        const CGRect inWindow = PeachVisibleShaderRect(view, window);
        if (!view->shader->pass.pipeline || view->uniforms.empty() || CGRectIsNull(inWindow)) continue;
        [self patchUniforms:view force:NO];
        if (view->shader->samplesBackdrop && view->shaderDrawWidth && view->shaderDrawHeight) {
          const CGPoint origin = view->shader->lastOrigin;
          const bool moved = std::abs(inWindow.origin.x - origin.x) > 0.01 ||
              std::abs(inWindow.origin.y - origin.y) > 0.01;
          view->backdropDirty |= moved || CGRectIntersectsRect(dirtyRect, inWindow);
          if (view->backdropDirty || view->shaderUniformsDirty) {
            view->backdropPending = YES;
            [view setNeedsLayout];
            continue;
          }
        }
        if (![self queueShaderDraw:view backdropDirty:NO]) return PEACH_E_HOST;
        continue;
      }
      continue;
    }
    const auto node = key.unsignedLongLongValue;
    if (view->htmlCanvas) {
      uint32_t width, height;
      view.hidden = !view->hasFrame || peach_node_canvas_size(core, node, &width, &height) != PEACH_OK ||
          !width || !height || width != view->canvas.width || height != view->canvas.height;
    }
    if (view->clientDraws || !view.window || CGRectIsEmpty(view.bounds)) continue;
    WGPUTexture raw;
    const auto acquired = peach_gpu_layer_acquire(core, node, PEACH_GPU_LAYER_OPAQUE, &raw);
    if (acquired != PEACH_OK) return acquired;
    const wgpu::Texture texture(raw);
    const auto encoder = _device.CreateCommandEncoder();
    wgpu::RenderPassColorAttachment color;
    color.view = texture.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {0, 0, 0.2, 1};
    wgpu::RenderPassDescriptor passDescriptor;
    passDescriptor.colorAttachmentCount = 1;
    passDescriptor.colorAttachments = &color;
    auto pass = encoder.BeginRenderPass(&passDescriptor);
    pass.SetPipeline(_triangle);
    pass.Draw(3);
    pass.End();

    if (!view->canvas.encode(static_cast<CAMetalLayer*>(view.layer), _device, texture, true, encoder)) return PEACH_E_HOST;
    const auto commands = encoder.Finish();
    _device.GetQueue().Submit(1, &commands);
    const auto presented = peach_gpu_layer_present(core, node);
    if (presented != PEACH_OK) return presented;
    view->canvas.surface.Present();
  }
  return PEACH_OK;
}

- (void)flushShaderDraws {
  if (_shaderDrawQueue) dispatch_sync(_shaderDrawQueue, ^{});
}

- (void)unmountNode:(peach_node)node {
  PeachGPUView* view = _views[@(node)];
  if (!view) return;
  if (!view->shader) {
    [self removeNode:node];
    return;
  }
  view->shaderClock.stop();
  view->backdropPending = NO;
  view->backdropDirty = NO;
  view->shaderDrawWidth = 0;
  view->shaderDrawHeight = 0;
  if (view->effectNode) {
    [view->effectSource listen:view wake:nil];
    view->effectSource = nil;
    view->effectListening = NO;
    view->effectFramePending = NO;
    if (view->effectVeiled) view->effectContent.layer.hidden = NO;
    view->effectVeiled = NO;
    view->effectContent = nil;
    view.hidden = YES;
    [self releaseOffMainSnapshot:view];
  }
  [view removeFromSuperview];
}

- (void)removeNode:(peach_node)node {
  PeachGPUView* view = _views[@(node)];
  if (!view) return;
  [self shaderAnimation:node active:NO];
  [self endEffect:view];
  view->pendingShader.reset();
  auto shader = std::move(view->shader);
  view->shaderDrawState.reset();
  [self syncBackdropShaderCountForView:view];
  if (shader) {
    shader->disposed.store(true, std::memory_order_release);
    shader->content = nil;
    shader->frameLayer = nil;
  }
  if (view->world) {
    [view->world stop];
    [_worldPlayers removeObject:view->world];
  }
  if (shader && _shaderDrawQueue) {
    // dawn holds the metal layer unretained, so it outlives the draws already queued.
    CALayer* layer = view.layer;
    __block auto shaderKeep = std::move(shader);
    dispatch_async(_shaderDrawQueue, ^{
      if (shaderKeep->width && shaderKeep->height) shaderKeep->surface.Unconfigure();
      shaderKeep.reset();
      dispatch_async(dispatch_get_main_queue(), ^{ (void)layer; });
    });
  } else if (shader) {
    CALayer* layer = view.layer;
    __block auto shaderKeep = std::move(shader);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      if (shaderKeep->width && shaderKeep->height) shaderKeep->surface.Unconfigure();
      shaderKeep.reset();
      dispatch_async(dispatch_get_main_queue(), ^{ (void)layer; });
    });
  } else if (view->canvas.width && view->canvas.height) {
    view->canvas.surface.Unconfigure();
  }
  [view removeFromSuperview];
  [_views removeObjectForKey:@(node)];
}
@end
