#pragma once

#include "DisplayClock.h"
#include "LayerShader.h"
#include <mutex>

@interface PeachShaderDisplayTarget : NSObject
@property(nonatomic, copy) void (^tick)(CADisplayLink*);
@end

@implementation PeachShaderDisplayTarget
- (void)frame:(CADisplayLink*)link { self.tick(link); }
@end

namespace peach::apple {

struct ShaderGeometry {
  uint32_t width, height;
  float resolutionX, resolutionY;
  CGFloat scale;
  bool operator==(const ShaderGeometry&) const = default;
};

inline ShaderGeometry shaderGeometry(CAMetalLayer* layer, CGFloat scale, uint32_t maxTextureSize) {
  const auto size = layer.bounds.size;
  const float x = float(size.width * scale), y = float(size.height * scale);
  const double longest = std::max(size.width, size.height) * scale;
  if (longest > maxTextureSize) scale *= maxTextureSize / longest;
  return {uint32_t(std::lround(size.width * scale)), uint32_t(std::lround(size.height * scale)), x, y, scale};
}

inline bool layerComposited(CALayer* layer, CALayer* root) {
  CGRect visible = layer.bounds;
  for (CALayer* ancestor = layer; ancestor; ancestor = ancestor.superlayer) {
    if (ancestor.hidden || ancestor.opacity <= 0.001f) return false;
    if (ancestor.masksToBounds || ancestor == root) {
      visible = CGRectIntersection(visible, [layer convertRect:ancestor.bounds fromLayer:ancestor]);
      if (CGRectIsEmpty(visible)) return false;
    }
    if (ancestor == root) return true;
  }
  return false;
}

struct OffMainShaderDraw {
  struct Frame {
    uint32_t width, height;
    float resolutionX, resolutionY;
    std::vector<float> uniforms;
    std::optional<LayerBackdropCapture> backdrop;
#if !TARGET_OS_OSX
    std::optional<LayerBackdropCapture> overlay;
    PeachLayerFrame liveFrame;
    bool wantsLive = false;
#endif
  };
  std::mutex mutex;
  std::optional<Frame> pending;
  bool queued = false;
  bool releaseSnapshot = false;
  uint64_t generation = 0;
  std::atomic<bool> failed{false};
  std::atomic<bool> hasSnapshot{false};
};

inline void scheduleShaderDraw(dispatch_queue_t queue, std::shared_ptr<OffMainShaderDraw> state,
    std::shared_ptr<LayerShader> shader, wgpu::Instance instance,
    wgpu::Device device, void (^wake)(void)) {
  dispatch_async(queue, ^{
    std::optional<OffMainShaderDraw::Frame> frame;
    bool release = false;
    uint64_t generation = 0;
    {
      std::lock_guard lock(state->mutex);
      frame = std::exchange(state->pending, std::nullopt);
      release = std::exchange(state->releaseSnapshot, false);
      generation = state->generation;
      if ((!frame && !release) || shader->disposed.load(std::memory_order_acquire)) {
        state->queued = false;
        return;
      }
    }
    bool drawn = true;
    bool retry = false;
    bool snapshotReady = false;
    if (release) {
      if (!frame || !frame->backdrop) {
        drawn = shader->release(device);
        state->hasSnapshot.store(false, std::memory_order_release);
      } else {
        shader->resetLiveFrames();
      }
    }
    if (drawn && frame) {
      const auto& data = frame->uniforms;
      drawn = shader->drawOffMain(instance, device, frame->width, frame->height,
          frame->resolutionX, frame->resolutionY, data.data(), data.size() * sizeof(float),
          frame->backdrop ? &*frame->backdrop : nullptr, std::nullopt
#if !TARGET_OS_OSX
          , frame->overlay ? &*frame->overlay : nullptr, frame->liveFrame, &retry
#endif
      );
    }
    bool again;
    {
      std::lock_guard lock(state->mutex);
      if (drawn && retry && frame && !state->pending && !state->releaseSnapshot &&
          state->generation == generation) {
        state->pending = std::move(frame);
      }
      const bool ready = !retry && frame && (
#if !TARGET_OS_OSX
          frame->wantsLive ? shader->renderedLive :
#endif
          (shader->snapshot != nullptr));
      if (drawn && ready && state->generation == generation) {
        snapshotReady = !state->hasSnapshot.exchange(true, std::memory_order_acq_rel);
      }
      state->failed.store(!drawn, std::memory_order_release);
      again = drawn && (state->pending.has_value() || state->releaseSnapshot);
      state->queued = again;
    }
    if (again) scheduleShaderDraw(queue, state, shader, instance, device, wake);
    if ((!drawn || snapshotReady) && wake) dispatch_async(dispatch_get_main_queue(), wake);
  });
}

inline CAFrameRateRange shaderFrameRateRange(float screenRate) {
  const float maxRate = screenRate > 0 ? screenRate : 60.0f;
  if (NSProcessInfo.processInfo.thermalState >= NSProcessInfoThermalStateSerious) {
    const float capped = std::min(maxRate, 60.0f);
    return CAFrameRateRangeMake(std::min(capped, 30.0f), capped, capped);
  }
  return CAFrameRateRangeMake(std::min(maxRate, 60.0f), maxRate, maxRate);
}

class ShaderAnimation {
  struct Frame {
    ShaderGeometry geometry;
    std::vector<float> uniforms;
  };
  struct State {
    std::mutex mutex;
    std::shared_ptr<const Frame> frame;
    std::atomic<bool> stopped{false};
    std::atomic<bool> queued{false};
  };
  CADisplayLink* link_ = nil;
  std::shared_ptr<State> state_;
  ShaderGeometry geometry_{};

public:
  ~ShaderAnimation() { stop(); }

  bool running() const { return link_ != nil; }

  void stop() {
    if (!link_) return;
    state_->stopped.store(true, std::memory_order_release);
    [link_ invalidate];
    link_ = nil;
    state_.reset();
  }

  void setFrameRate(float rate) {
    if (!link_) return;
    link_.preferredFrameRateRange = shaderFrameRateRange(rate);
  }

  void update(ShaderGeometry geometry, const std::vector<float>& uniforms, bool dirty) {
    if (!dirty && geometry == geometry_) return;
    geometry_ = geometry;
    auto frame = std::make_shared<const Frame>(Frame{geometry, uniforms});
    std::lock_guard lock(state_->mutex);
    state_->frame = std::move(frame);
  }

  void start(
      ShaderGeometry geometry, const std::vector<float>& uniforms, double startTime,
      CADisplayLink* (^makeLink)(id, SEL), float rate, dispatch_queue_t queue,
      const std::shared_ptr<LayerShader>& shader, wgpu::Instance instance, wgpu::Device device,
      void (^failed)(void)) {
    auto state = std::make_shared<State>();
    PeachShaderDisplayTarget* target = [PeachShaderDisplayTarget new];
    target.tick = ^(CADisplayLink* link) {
      // drawable acquisition may block; keep at most one draw outstanding per display tick.
      if (state->stopped.load(std::memory_order_acquire) || state->queued.exchange(true)) return;
      const double time = link.targetTimestamp;
      dispatch_async(queue, ^{
        if (!state->stopped.load(std::memory_order_acquire)) {
          std::shared_ptr<const Frame> frame;
          {
            std::lock_guard lock(state->mutex);
            frame = state->frame;
          }
          const auto& size = frame->geometry;
          const bool drawn = shader->drawOffMain(instance, device, size.width, size.height,
              size.resolutionX, size.resolutionY, frame->uniforms.data(),
              frame->uniforms.size() * sizeof(float), nullptr, float(std::max(0.0, time - startTime)));
          if (!drawn && !state->stopped.exchange(true)) {
            [link invalidate];
            dispatch_async(dispatch_get_main_queue(), failed);
          }
        }
        state->queued.store(false, std::memory_order_release);
      });
    };
    link_ = makeLink(target, @selector(frame:));
    if (!link_) return;
    state_ = std::move(state);
    update(geometry, uniforms, true);
    link_.preferredFrameRateRange = shaderFrameRateRange(rate);
    scheduleDisplayLink(link_);
  }
};

}  // namespace peach::apple
