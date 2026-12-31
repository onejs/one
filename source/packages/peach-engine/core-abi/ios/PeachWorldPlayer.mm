#import "PeachWorldPlayer.h"
#include "../world/object-jsc.h"
#include "../world/player-records.h"
#include "../gpu/webgpu_host_jsc.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <mutex>
#import <GameController/GameController.h>

using namespace peach::world;

namespace {
NSThread* compositor() {
  static NSThread* thread;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    dispatch_semaphore_t ready = dispatch_semaphore_create(0);
    thread = [[NSThread alloc] initWithBlock:^{
      @autoreleasepool {
        auto loop = NSRunLoop.currentRunLoop;
        [loop addPort:[NSMachPort port] forMode:NSDefaultRunLoopMode];
        dispatch_semaphore_signal(ready);
        while ([loop runMode:NSDefaultRunLoopMode beforeDate:NSDate.distantFuture]) {}
      }
    }];
    thread.name = @"world compositor";
    thread.qualityOfService = NSQualityOfServiceUserInteractive;
    [thread start];
    dispatch_semaphore_wait(ready, DISPATCH_TIME_FOREVER);
  });
  return thread;
}

using jsc::Object;

constexpr size_t kStats = 256;
}

@implementation PeachWorldPan
@end

@implementation PeachWorldLayer {
  id<CAMetalDrawable> _ready;
}

- (void)awaitDrawable {
  if (!_ready) _ready = [super nextDrawable];
}

- (void)dropDrawable { _ready = nil; }

- (id<CAMetalDrawable>)nextDrawable {
  return _ready ? std::exchange(_ready, {}) : [super nextDrawable];
}

- (void)setDrawableSize:(CGSize)size {
  if (!CGSizeEqualToSize(size, self.drawableSize)) _ready = nil;
  [super setDrawableSize:size];
}
@end

@implementation PeachWorldPlayer {
  peach_core* _core;
  peach_node _node;
  peach_world* _world;
  wgpu::Surface _surface;
  wgpu::Device _device;
  wgpu::TextureFormat _format;
  std::unique_ptr<Renderer> _renderer;
  std::shared_ptr<Interaction> _interaction;
  PeachWorldPan* _pan;
  PeachWorldLayer* _layer;
  std::mutex _resourceLock;
  RenderTargets _targets;
  void (^_requestFrame)(void);
  void (^_invoke)(JSObjectRef);
  JSContextRef _context;
  JSObjectRef _inputWake;
  BOOL _displaying;
  BOOL _onDemand;
  CFTimeInterval _queuedAt;
  std::atomic<bool> _paused;
  std::atomic<bool> _dirty, _settling;
  std::atomic<bool> _wakeOnStats;
  std::atomic<uint64_t> _lastRenderedTick;
  std::atomic<double> _pendingFrameTime;
  uint32_t _width, _height, _configuredWidth, _configuredHeight;
  std::mutex _publication;
  std::optional<SceneSettings> _settings;
  std::vector<uint32_t> _assetRequests;
  std::vector<PassTiming> _profile;
  std::array<std::array<double, 9>, kStats> _stats;
  size_t _first, _end;
  double _last;
  BOOL _gamepads;
}

- (instancetype)initWithCore:(peach_core*)core node:(peach_node)node world:(peach_world*)world
    view:(UIView*)view surface:(wgpu::Surface)surface interaction:(std::shared_ptr<Interaction>)interaction
    device:(wgpu::Device)device format:(wgpu::TextureFormat)format renderer:(std::unique_ptr<Renderer>)renderer
    context:(JSContextRef)context requestFrame:(void (^)(void))requestFrame invoke:(void (^)(JSObjectRef))invoke {
  self = [super init];
  if (!self) return nil;
  if (!peach::hit::setWorldTarget(core, node, interaction)) return nil;
  _core = core;
  _node = node;
  _interaction = std::move(interaction);
  peach_world_retain(world);
  _world = world;
  _surface = std::move(surface);
  _device = std::move(device);
  _format = format;
  _renderer = std::move(renderer);
  _requestFrame = [requestFrame copy];
  _invoke = [invoke copy];
  _context = context;
  _paused.store(false, std::memory_order_relaxed);
  _dirty.store(true, std::memory_order_relaxed);
  _lastRenderedTick.store(UINT64_MAX, std::memory_order_relaxed);
  _pendingFrameTime.store(0, std::memory_order_relaxed);
  __weak PeachWorldPlayer* weakSelf = self;
  _interaction->setOnInput([weakSelf]() {
    PeachWorldPlayer* strong = weakSelf;
    if (!strong) return;
    dispatch_async(dispatch_get_main_queue(), ^{
      if (strong->_displaying && strong->_requestFrame) strong->_requestFrame();
      [strong wakeSimulation];
    });
  });
  _pan = [PeachWorldPan new];
  _pan.cancelsTouchesInView = NO;
  _layer = static_cast<PeachWorldLayer*>(view.layer);
  view.userInteractionEnabled = YES;
  [view addGestureRecognizer:_pan];
  compositor();
  return self;
}

- (BOOL)hasPendingWork {
  if (_interaction->hasPendingInput()) return YES;
  const std::lock_guard lock(_publication);
  return !_assetRequests.empty() || (_wakeOnStats.load(std::memory_order_relaxed) && _first != _end);
}

- (void)wakeSimulation {
  if (!_inputWake || ![self hasPendingWork]) return;
  const auto wake = std::exchange(_inputWake, nullptr);
  _wakeOnStats.store(false, std::memory_order_relaxed);
  _invoke(wake);
  JSValueUnprotect(_context, wake);
}

// GameController loads only once a world reads gamepads; its classes resolve at runtime, so other apps never link it
// records of eight floats: [index, lx, ly, rx, ry, lt, rt, buttons]
- (std::vector<float>)takeGamepads {
  std::vector<float> out;
  if (!_gamepads &&
      !(_gamepads = dlopen("/System/Library/Frameworks/GameController.framework/GameController", RTLD_LAZY) != nullptr))
    return out;
  NSArray<GCController*>* controllers = [NSClassFromString(@"GCController") controllers];
  for (NSUInteger i = 0; i < controllers.count; i++) {
    GCExtendedGamepad* pad = controllers[i].extendedGamepad;
    if (!pad) continue;
    // w3c standard gamepad order, y axes pointing down
    GCControllerButtonInput* buttons[] = {pad.buttonA, pad.buttonB, pad.buttonX, pad.buttonY, pad.leftShoulder,
        pad.rightShoulder, pad.leftTrigger, pad.rightTrigger, pad.buttonOptions, pad.buttonMenu,
        pad.leftThumbstickButton, pad.rightThumbstickButton, pad.dpad.up, pad.dpad.down, pad.dpad.left,
        pad.dpad.right, pad.buttonHome};
    uint32_t bits = 0;
    for (uint32_t b = 0; b < std::size(buttons); b++) if (buttons[b].isPressed) bits |= 1u << b;
    const auto index = controllers[i].playerIndex >= 0 ? float(controllers[i].playerIndex) : float(i);
    out.insert(out.end(), {index, pad.leftThumbstick.xAxis.value, -pad.leftThumbstick.yAxis.value,
        pad.rightThumbstick.xAxis.value, -pad.rightThumbstick.yAxis.value, pad.leftTrigger.value,
        pad.rightTrigger.value, float(bits)});
  }
  return out;
}

- (BOOL)queueFrameAt:(CFTimeInterval)time {
  if (!_displaying || !_pan.view.window) return NO;
  // the post-mount pass also picks up worlds that just joined the window.
  if (_queuedAt == time) return YES;
  if (_onDemand || _paused.load(std::memory_order_relaxed)) {
    const auto ticks = readTicks(_world);
    const bool newTick = ticks.current && ticks.current->number != _lastRenderedTick.load(std::memory_order_relaxed);
    const bool cameraMoving = _interaction && _interaction->hasCameraMotion();
    if (!newTick && !cameraMoving && !_dirty.load(std::memory_order_relaxed) &&
        !_settling.load(std::memory_order_relaxed)) return NO;
  }
  _queuedAt = time;
  if (_pendingFrameTime.exchange(time, std::memory_order_relaxed) == 0)
    [self performSelector:@selector(renderPendingFrame) onThread:compositor() withObject:nil waitUntilDone:NO];
  return YES;
}

- (void)stopDisplay {
  [_layer dropDrawable];
  if (_configuredWidth) _surface.Unconfigure();
  _configuredWidth = 0;
  _configuredHeight = 0;
}

- (void)stop {
  _displaying = NO;
  UIView* view = _pan.view;
  [view removeGestureRecognizer:_pan];
  view.userInteractionEnabled = NO;
  _pan = nil;
  if (_inputWake) JSValueUnprotect(_context, std::exchange(_inputWake, nullptr));
  if (_core) peach::hit::setWorldTarget(std::exchange(_core, nullptr), _node, nullptr);
  {
    const std::lock_guard lock(_resourceLock);
    _width = 0;
    _renderer.reset();
    _targets = {};
  }
  {
    const std::lock_guard lock(_publication);
    _profile.clear();
  }
  [self performSelector:@selector(stopDisplay) onThread:compositor() withObject:nil waitUntilDone:YES];
  // the page's handle keeps this object until a collection. the layer's drawables must not wait for it.
  _surface = nullptr;
  _layer = nil;
}

- (void)dealloc { peach_world_destroy(_world); }

- (void)renderPendingFrame {
  @autoreleasepool {
    std::unique_lock resources(_resourceLock);
    if (!_renderer || !_width || !_height) {
      _pendingFrameTime.store(0, std::memory_order_relaxed);
      return;
    }
    if (_configuredWidth != _width || _configuredHeight != _height) {
      wgpu::SurfaceConfiguration configuration;
      configuration.device = _device;
      configuration.format = _format;
      configuration.usage = wgpu::TextureUsage::RenderAttachment;
      configuration.width = _width;
      configuration.height = _height;
      configuration.presentMode = wgpu::PresentMode::Fifo;
      configuration.alphaMode = wgpu::CompositeAlphaMode::Premultiplied;
      _surface.Configure(&configuration);
      _configuredWidth = _width;
      _configuredHeight = _height;
    }
    resources.unlock();
    [_layer awaitDrawable];
    resources.lock();
    // taken after the wait, so the display ticks that passed in it join this frame.
    const double displayTime = _pendingFrameTime.exchange(0, std::memory_order_relaxed);
    // stopped or resized meanwhile. a resize has already asked for its own frame.
    if (!displayTime || !_renderer || _configuredWidth != _width || _configuredHeight != _height) return;
    const auto ticks = readTicks(_world);
    if (!ticks.current) return;
    std::optional<SceneSettings> maybeSettings;
    {
      const std::lock_guard lock(_publication);
      maybeSettings = _settings;
    }
    if (!maybeSettings) return;
    const auto& settings = *maybeSettings;
    const bool newTick = ticks.current->number != _lastRenderedTick.exchange(ticks.current->number, std::memory_order_relaxed);
    if (_dirty.exchange(false, std::memory_order_relaxed) || newTick || _interaction->hasCameraMotion())
      _renderer->wake();
    const auto sample = std::chrono::steady_clock::now() +
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(displayTime - CACurrentMediaTime()));
    wgpu::SurfaceTexture frame;
    _surface.GetCurrentTexture(&frame);
    if (frame.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
        frame.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) return;
    const auto started = std::chrono::steady_clock::now();
    const auto stats = _renderer->draw(ticks, settings, _targets, frame.texture, sample, *_interaction);
    _settling.store(_renderer->settling(), std::memory_order_relaxed);
    if (!stats || _surface.Present() != wgpu::Status::Success) return;
    _interaction->publish(ticks, *stats);
    const auto encode = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    const double interval = _last ? (displayTime - _last) * 1000 : 0;
    _last = displayTime;
    const auto presented = std::chrono::duration<double, std::milli>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto requests = _renderer->takeAssetRequests();
    const auto passes = _renderer->profile();
    const std::lock_guard lock(_publication);
    const bool wake = !requests.empty() || _wakeOnStats.load(std::memory_order_relaxed);
    if (!requests.empty())
      _assetRequests = std::move(requests);
    _profile.assign(passes.begin(), passes.end());
    _stats[_end++ % kStats] = {interval, encode, double(stats->draws), double(stats->instances),
        presented, std::atan2(-stats->camera.forward[0], -stats->camera.forward[2]),
        double(stats->tilesUsed), double(stats->lightsDropped), double(stats->cachedSkips)};
    if (_end - _first > kStats) _first = _end - kStats;
    if (wake)
      dispatch_async(dispatch_get_main_queue(), ^{ [self wakeSimulation]; });
  }
}

- (JSValueRef)call:(JSContextRef)context count:(size_t)count arguments:(const JSValueRef*)args
    exception:(JSValueRef*)exception {
  double op;
  if (count && jsc::integer(context, args[0], 17, op)) {
    switch (uint32_t(op)) {
      case 0: {
        double width, height;
        RenderTargets next;
        std::vector<RenderOutput> outputs;
        if (count != 4 || !jsc::integer(context, args[1], UINT32_MAX, width) ||
            !jsc::integer(context, args[2], UINT32_MAX, height) || !width || !height ||
            !targets(Object{context, args[3], exception}, next) ||
            !outputAssets(Object{context, args[3], exception}, outputs)) break;
        {
          const std::lock_guard lock(_resourceLock);
          if (!_renderer) break;
          _width = uint32_t(width);
          _height = uint32_t(height);
          _targets = std::move(next);
          _renderer->updateOutputs(std::move(outputs));
        }
        _dirty.store(true, std::memory_order_relaxed);
        if (!_displaying && _core) {
          _displaying = YES;
          _requestFrame();
        } else if (_displaying && _requestFrame) {
          _requestFrame();
        }
        return JSValueMakeUndefined(context);
      }
      case 1: {
        std::array<float, 6> words;
        std::array<uint32_t, kFrameSlots> cameras;
        if (count != 4 || !Object{context, args[1], exception}.typed(kJSTypedArrayTypeFloat32Array, words) ||
            !Object{context, args[2], exception}.typed(kJSTypedArrayTypeUint32Array, cameras)) break;
        const auto next = sceneSettings(words, cameras);
        if (!next) break;
        const bool acknowledged = JSValueToBoolean(context, args[3]);
        {
          const std::lock_guard lock(_publication);
          if (acknowledged && _settings) _interaction->acknowledge(_settings->speed);
          _settings = next;
        }
        _paused.store(next->speed == 0.f, std::memory_order_relaxed);
        _dirty.store(true, std::memory_order_relaxed);
        if (_displaying && _requestFrame) _requestFrame();
        return JSValueMakeUndefined(context);
      }
      case 2: {
        decltype(_stats) values;
        size_t length = 0;
        {
          const std::lock_guard lock(_publication);
          while (_first < _end) values[length++] = _stats[_first++ % kStats];
        }
        const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeFloat64Array,
            length * values[0].size(), exception);
        if (length && array) std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception), values.data(),
            length * sizeof(values[0]));
        return array;
      }
      case 3:
        [self stop];
        return JSValueMakeUndefined(context);
      case 4: {
        _displaying = NO;
        const std::lock_guard lock(_resourceLock);
        _width = 0;
        return JSValueMakeUndefined(context);
      }
      case 5: {
        if (count != 2 || !jsc::readLabels(context, args[1], *_interaction, exception)) break;
        return JSValueMakeUndefined(context);
      }
      case 6: {
        RenderAssets next;
        if (count != 2 || !assets(Object{context, args[1], exception}, next)) break;
        const std::lock_guard lock(_resourceLock);
        if (!_renderer) break;
        _renderer->updateResources(std::move(next));
        _dirty.store(true, std::memory_order_relaxed);
        if (_displaying && _requestFrame) _requestFrame();
        return JSValueMakeUndefined(context);
      }
      case 7:
        if (count == 1) return jsc::drainPointers(context, *_interaction, exception);
        break;
      case 8:
        if (count == 1) { _interaction->cancel(); return JSValueMakeUndefined(context); }
        break;
      case 9: {
        if (count != 1) break;
        const auto camera = _interaction->presented();
        const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeFloat32Array, camera ? 12 : 0, exception);
        if (camera && array) {
          const std::array<float, 12> values{camera->position[0], camera->position[1], camera->position[2],
              camera->rotation[0], camera->rotation[1], camera->rotation[2], camera->rotation[3],
              camera->fov, camera->near, camera->far, camera->viewOffset[0], camera->viewOffset[1]};
          std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception), values.data(), sizeof(values));
        }
        return array;
      }
      case 10: {
        if (count != 2) break;
        _onDemand = JSValueToBoolean(context, args[1]) ? YES : NO;
        _dirty.store(true, std::memory_order_relaxed);
        if (_displaying && _requestFrame) _requestFrame();
        return JSValueMakeUndefined(context);
      }
      case 11: {
        if (count == 1) {
          _wakeOnStats.store(false, std::memory_order_relaxed);
          if (_inputWake) JSValueUnprotect(_context, std::exchange(_inputWake, nullptr));
          return JSValueMakeUndefined(context);
        }
        if (count != 3 || !_core || !JSValueIsObject(context, args[1])) break;
        const auto wake = JSValueToObject(context, args[1], nullptr);
        if (!JSObjectIsFunction(context, wake) || _inputWake) break;
        _wakeOnStats.store(JSValueToBoolean(context, args[2]), std::memory_order_relaxed);
        if ([self hasPendingWork]) {
          _wakeOnStats.store(false, std::memory_order_relaxed);
          return JSValueMakeBoolean(context, false);
        }
        JSValueProtect(_context, wake);
        _inputWake = wake;
        return JSValueMakeBoolean(context, true);
      }
      case 12: {
        double entity;
        if (count != 2 || !jsc::integer(context, args[1], UINT32_MAX, entity)) break;
        const auto snapshot = _interaction->snapshot(uint32_t(entity));
        const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeFloat32Array,
            snapshot ? snapshot->size() : 0, exception);
        if (snapshot && array) std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception),
            snapshot->data(), sizeof(*snapshot));
        return array;
      }
      case 13: {
        if (count != 1) break;
        std::vector<uint32_t> ids;
        {
          const std::lock_guard lock(_publication);
          ids.swap(_assetRequests);
        }
        if (ids.empty()) return JSValueMakeUndefined(context);
        const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeUint32Array, ids.size(), exception);
        if (array) std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception),
            ids.data(), ids.size() * sizeof(uint32_t));
        return array;
      }
      case 14: {
        if (count != 1) break;
        const auto values = [self takeGamepads];
        const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeFloat32Array, values.size(), exception);
        if (array && !values.empty()) std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception),
            values.data(), values.size() * sizeof(float));
        return array;
      }
      case 16: {
        if (count != 2) break;
        const bool enabled = JSValueToBoolean(context, args[1]);
        {
          const std::lock_guard lock(_resourceLock);
          if (!_renderer) break;
          _renderer->setProfiling(enabled);
        }
        if (!enabled) {
          const std::lock_guard lock(_publication);
          _profile.clear();
        }
        _dirty.store(true, std::memory_order_relaxed);
        if (_displaying && _requestFrame) _requestFrame();
        return JSValueMakeUndefined(context);
      }
      case 17: {
        if (count != 1) break;
        std::vector<PassTiming> passes;
        {
          const std::lock_guard lock(_publication);
          passes = _profile;
        }
        const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeFloat32Array,
            passes.size() * 4, exception);
        if (array && !passes.empty())
          std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception),
              passes.data(), passes.size() * sizeof(PassTiming));
        return array;
      }
    }
  }
  return *exception ? JSValueMakeUndefined(context) : jsc::failure(context, exception, PEACH_E_INVALID);
}
@end

JSValueRef PeachMakeWorldPlayer(JSContextRef context, peach_core* core, peach_node node, peach_world* world,
    UIView* view, const wgpu::Surface& surface, JSValueRef code, JSValueRef layout, JSValueRef resourceInput,
    JSValueRef* exception, void (^requestFrame)(void), void (^invoke)(JSObjectRef), PeachWorldPlayer** player) {
  std::array<uint32_t, RenderSchema::words> ids;
  RenderResources resource;
  if (!world || !surface || !JSValueIsString(context, code) ||
      !Object{context, layout, exception}.words(ids, RenderSchema::published) ||
      !std::all_of(ids.begin(), ids.end(), [](uint32_t value) { return value < 256; }) ||
      !resources(Object{context, resourceInput, exception}, resource))
    return *exception ? JSValueMakeUndefined(context) : jsc::failure(context, exception, PEACH_E_INVALID);
  auto string = JSValueToStringCopy(context, code, exception);
  if (!string || *exception) return JSValueMakeUndefined(context);
  std::string shader(JSStringGetMaximumUTF8CStringSize(string), '\0');
  shader.resize(JSStringGetUTF8CString(string, shader.data(), shader.size()) - 1);
  JSStringRelease(string);
  const auto device = resource.device;
  const auto schema = RenderSchema::fromIds(ids);
  auto renderer = std::make_unique<Renderer>(std::move(resource), schema,
      wgpu::StringView(shader.data(), shader.size()));
  auto interaction = std::make_shared<Interaction>(schema.transform, schema.pickable, schema.hidden,
      schema.pointerTarget, schema.pointerBackground, schema.orbitController);
  *player = [[PeachWorldPlayer alloc] initWithCore:core node:node world:world view:view surface:surface
      interaction:std::move(interaction) device:device
      format:wgpu::TextureFormat::BGRA8Unorm renderer:std::move(renderer) context:context
      requestFrame:requestFrame invoke:invoke];
  if (!*player) return jsc::failure(context, exception, PEACH_E_STATE);
  static auto klass = [] {
    auto definition = kJSClassDefinitionEmpty;
    definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
        const JSValueRef args[], JSValueRef* exception) {
      PeachWorldPlayer* player = (__bridge PeachWorldPlayer*)JSObjectGetPrivate(function);
      return [player call:context count:count arguments:args exception:exception];
    };
    definition.finalize = [](JSObjectRef function) { CFRelease(JSObjectGetPrivate(function)); };
    return JSClassCreate(&definition);
  }();
  return JSObjectMake(context, klass, (void*)CFBridgingRetain(*player));
}
