#pragma once

#import <IOSurface/IOSurfaceRef.h>
#import <QuartzCore/CAMetalLayer.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include "../../native/composite/shader_pass.h"
#if !TARGET_OS_OSX
#include "LayerCopy.h"
#include "LayerFrame.h"
#endif

namespace peach::apple {

inline constexpr wgpu::FeatureName layerShaderFeatures[] = {
    wgpu::FeatureName::SharedTextureMemoryIOSurface, wgpu::FeatureName::SharedFenceMTLSharedEvent};

struct LayerBackdropCapture {
  CALayer* tree;
  CGSize size;
  CGFloat scale;
};

struct ShaderBackdrop {
  // dawn drops a device's queue with the last handle to the device, and an open read ends on that queue.
  wgpu::Device device;
  std::unique_ptr<std::remove_pointer_t<IOSurfaceRef>, decltype(&CFRelease)> pixels{nullptr, CFRelease};
  std::unique_ptr<std::remove_pointer_t<CGContextRef>, decltype(&CGContextRelease)> context{nullptr, CGContextRelease};
  wgpu::SharedTextureMemory memory;
  wgpu::Texture texture;
  wgpu::TextureView view;
  wgpu::Future complete{};
  id copiedImage = nil;
  bool reading = false;
#if !TARGET_OS_OSX
  id<MTLTexture> drawn = nil;
  LayerCopy* copier = nullptr;
  uint64_t drawnAt = 0;
#endif

  ~ShaderBackdrop() {
    if (reading) endRead();
  }

  bool beginRead(const wgpu::Device& device) {
    wgpu::SharedTextureMemoryBeginAccessDescriptor access{};
    access.initialized = true;
#if !TARGET_OS_OSX
    // the gpu waits for core animation's copy; the cpu never does.
    wgpu::SharedFence fence;
    if (drawnAt) {
      fence = copier->fence(device);
      access.fenceCount = 1;
      access.fences = &fence;
      access.signaledValueCount = 1;
      access.signaledValues = &drawnAt;
    }
#endif
    reading = memory.BeginAccess(texture, &access) == wgpu::Status::Success;
    this->device = device;
#if !TARGET_OS_OSX
    drawnAt = 0;
#endif
    return reading;
  }

  bool endRead() {
    reading = false;
    wgpu::SharedTextureMemoryEndAccessState release{};
    return memory.EndAccess(texture, &release) == wgpu::Status::Success;
  }

  bool finishRead(const wgpu::Queue& queue) {
    complete = queue.OnSubmittedWorkDone(wgpu::CallbackMode::WaitAnyOnly,
        [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
    return endRead();
  }

  bool resize(const wgpu::Device& device, uint32_t width, uint32_t height) {
    if (context && IOSurfaceGetWidth(pixels.get()) == width && IOSurfaceGetHeight(pixels.get()) == height)
      return true;
    context.reset();
    copiedImage = nil;
#if !TARGET_OS_OSX
    drawn = nil;
#endif
    pixels.reset(IOSurfaceCreate((__bridge CFDictionaryRef)@{
      (__bridge NSString*)kIOSurfaceWidth: @(width),
      (__bridge NSString*)kIOSurfaceHeight: @(height),
      (__bridge NSString*)kIOSurfaceBytesPerElement: @4,
      (__bridge NSString*)kIOSurfacePixelFormat: @(static_cast<uint32_t>('BGRA')),
    }));
    if (!pixels || IOSurfaceLock(pixels.get(), 0, nullptr) != KERN_SUCCESS) return false;
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    context.reset(CGBitmapContextCreate(IOSurfaceGetBaseAddress(pixels.get()), width, height, 8,
        IOSurfaceGetBytesPerRow(pixels.get()), space,
        CGBitmapInfo(kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Little));
    CGColorSpaceRelease(space);
    if (IOSurfaceUnlock(pixels.get(), 0, nullptr) != KERN_SUCCESS || !context) {
      context.reset();
      return false;
    }
    wgpu::SharedTextureMemoryIOSurfaceDescriptor source;
    source.ioSurface = pixels.get();
    source.allowStorageBinding = false;
    wgpu::SharedTextureMemoryDescriptor shared;
    shared.nextInChain = &source;
    memory = device.ImportSharedTextureMemory(&shared);
    wgpu::TextureDescriptor descriptor;
    descriptor.size = {width, height, 1};
    descriptor.format = wgpu::TextureFormat::BGRA8Unorm;
    descriptor.usage = wgpu::TextureUsage::TextureBinding;
    texture = memory.CreateTexture(&descriptor);
    view = texture.CreateView();
    return true;
  }

  bool copy(CGImageRef image, uint32_t width, uint32_t height) {
    if (copiedImage == (__bridge id)image) return true;
    if (IOSurfaceLock(pixels.get(), 0, nullptr) != KERN_SUCCESS) return false;
    CGContextClearRect(context.get(), CGRectMake(0, 0, width, height));
    CGContextDrawImage(context.get(), CGRectMake(0, 0, width, height), image);
    CGContextFlush(context.get());
    if (IOSurfaceUnlock(pixels.get(), 0, nullptr) != KERN_SUCCESS) return false;
    copiedImage = (__bridge id)image;
    return true;
  }

#if !TARGET_OS_OSX
  static std::optional<LayerBackdropCapture> captureLayers(
      LayerCopy& copier, CALayer* root, CALayer* target, CGFloat scale,
      bool includeTarget = false, const CGRect* targetRect = nullptr) {
    const CGRect localRect = targetRect ? *targetRect : target.bounds;
    // start from the nearest untransformed opaque covering ancestor (or target itself when
    // capturing the element) so the copy skips unrelated window subtrees.
    CALayer* captureRoot = root;
    bool blockedByFilter = false;
    if (includeTarget && !target.hidden && target.opacity >= 0.999f && !target.filters.count &&
        !target.backgroundFilters.count && target.backgroundColor &&
        CGColorGetAlpha(target.backgroundColor) >= 0.999 && CGRectContainsRect(target.bounds, localRect)) {
      captureRoot = target;
    } else {
      for (CALayer* ancestor = target.superlayer; ancestor && ancestor != root; ancestor = ancestor.superlayer) {
        if (ancestor.filters.count || ancestor.backgroundFilters.count) blockedByFilter = true;
        if (blockedByFilter || ancestor.hidden || ancestor.opacity < 0.999f ||
            !CATransform3DIsIdentity(ancestor.transform)) continue;
        const bool opaqueFill = ancestor.backgroundColor && CGColorGetAlpha(ancestor.backgroundColor) >= 0.999;
        if (!opaqueFill) continue;
        const CGRect inAncestor = [ancestor convertRect:localRect fromLayer:target];
        if (CGRectContainsRect(ancestor.bounds, inAncestor)) {
          captureRoot = ancestor;
          break;
        }
      }
    }
    // exclude siblings strictly above target (and target itself when capturing a backdrop behind it).
    std::unordered_set<void*> above;
    for (CALayer* boundary = target; boundary != captureRoot; boundary = boundary.superlayer) {
      CALayer* parent = boundary.superlayer;
      if (!parent) return std::nullopt;
      bool past = false;
      for (CALayer* sibling in parent.sublayers) {
        if (sibling == boundary) {
          past = true;
          if (boundary != target || includeTarget) continue;
          above.insert((__bridge void*)sibling);
          continue;
        }
        const bool front = sibling.zPosition == boundary.zPosition ? past : sibling.zPosition > boundary.zPosition;
        if (front) above.insert((__bridge void*)sibling);
      }
    }
    CALayer* presented = target.presentationLayer ?: target;
    CALayer* rootPresented = presented == target ? captureRoot : (captureRoot.presentationLayer ?: captureRoot);
    const CGRect rect = [rootPresented convertRect:localRect fromLayer:presented];
    if (CGRectIsEmpty(rect) || !std::isfinite(rect.origin.x) || !std::isfinite(rect.origin.y) ||
        !std::isfinite(rect.size.width) || !std::isfinite(rect.size.height))
      return std::nullopt;
    CALayer* copied = copier.copy(captureRoot, rect, above);
    if (!copied) return std::nullopt;
    return LayerBackdropCapture{copied, rect.size, scale};
  }

  bool capturePrepared(const LayerBackdropCapture& capture, uint32_t width, uint32_t height) {
    copiedImage = nil;
    if (!makeDrawn(width, height)) return false;
    drawnAt = copier->draw(capture.tree, capture.size, capture.scale, drawn);
    return true;
  }

  bool capture(CALayer* root, CALayer* target, CGFloat scale, uint32_t width, uint32_t height) {
    const auto layers = captureLayers(*copier, root, target, scale);
    return layers && capturePrepared(*layers, width, height);
  }

  // the effect's own content, in its local space: ancestors' transforms and opacity stay out,
  // since core animation applies them to the effect's output.
  bool captureContent(CALayer* content, CALayer* target, CGFloat scale, uint32_t width, uint32_t height,
                      const std::unordered_set<void*>& exclude = {}, const std::unordered_set<void*>& omitFills = {}) {
    if (!makeDrawn(width, height)) return false;
    const CGRect rect = [content convertRect:target.bounds fromLayer:target];
    drawnAt = copier->draw(copier->copy(content, rect, exclude, content, omitFills), rect.size, scale, drawn);
    copiedImage = content;
    return true;
  }

  bool makeDrawn(uint32_t width, uint32_t height) {
    if (drawn) return true;
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:width height:height mipmapped:NO];
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    drawn = [copier->device() newTextureWithDescriptor:descriptor iosurface:pixels.get() plane:0];
    return drawn != nil;
  }
#else
  bool capture(CALayer* root, CALayer* target, CGFloat scale, uint32_t width, uint32_t height) {
    copiedImage = nil;
    CALayer* captureRoot = root;
    NSMutableArray<CALayer*>* hidden = [NSMutableArray array];
    for (CALayer* boundary = target; boundary != captureRoot; boundary = boundary.superlayer) {
      CALayer* parent = boundary.superlayer;
      if (!parent) return false;
      bool above = false;
      for (CALayer* sibling in parent.sublayers) {
        if (sibling == boundary) {
          above = true;
          if (boundary != target) continue;
        }
        if (above && !sibling.hidden) [hidden addObject:sibling];
      }
    }
    if (IOSurfaceLock(pixels.get(), 0, nullptr) != KERN_SUCCESS) return false;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (CALayer* layer in hidden) layer.hidden = YES;
    const CGRect rect = [captureRoot convertRect:target.bounds fromLayer:target];
    auto cull = [&](auto&& visit, CALayer* layer, CGRect area) -> bool {
      if (!std::isfinite(area.origin.x) || !std::isfinite(area.origin.y) ||
          !std::isfinite(area.size.width) || !std::isfinite(area.size.height)) return true;
      if (layer.masksToBounds) {
        area = CGRectIntersection(area, layer.bounds);
        if (CGRectIsNull(area)) return false;
      }
      if (layer.filters.count || layer.backgroundFilters.count) return true;
      CGRect reach = layer.bounds;
      if (layer.shadowOpacity > 0) {
        const CGRect shadow = CGRectOffset(CGRectInset(reach, -layer.shadowRadius * 3,
            -layer.shadowRadius * 3), layer.shadowOffset.width, layer.shadowOffset.height);
        reach = CGRectUnion(reach, shadow);
      }
      if ([layer isKindOfClass:CAShapeLayer.class]) {
        CAShapeLayer* shape = (id)layer;
        if (shape.path) {
          const CGFloat inset = -shape.lineWidth * shape.miterLimit;
          reach = CGRectUnion(reach, CGRectInset(CGPathGetBoundingBox(shape.path), inset, inset));
        }
      }
      const bool own = CGRectIntersectsRect(reach, area);
      bool displayed = false;
      if (own && layer.needsDisplay) {
        [layer displayIfNeeded];
        displayed = true;
      }
      bool childDraws = false;
      const NSUInteger first = hidden.count;
      NSArray<CALayer*>* sublayers = displayed ? [layer.sublayers copy] : layer.sublayers;
      for (CALayer* child in sublayers) {
        if (child.hidden) continue;
        if (visit(visit, child, [layer convertRect:area toLayer:child])) childDraws = true;
        else { child.hidden = YES; [hidden addObject:child]; }
      }
      if (own || childDraws) return true;
      for (NSUInteger i = first; i < hidden.count; ++i) hidden[i].hidden = NO;
      [hidden removeObjectsInRange:NSMakeRange(first, hidden.count - first)];
      return false;
    };
    cull(cull, captureRoot, rect);
    CGContextRef bitmap = context.get();
    CGContextClearRect(bitmap, CGRectMake(0, 0, width, height));
    // renderInContext draws the backing stores of appkit's flipped views upside down
    NSView* view = (NSView*)captureRoot.delegate;
    NSBitmapImageRep* image = [view bitmapImageRepForCachingDisplayInRect:rect];
    [view cacheDisplayInRect:rect toBitmapImageRep:image];
    CGContextDrawImage(bitmap, CGRectMake(0, 0, width, height), image.CGImage);
    CGContextFlush(bitmap);
    for (CALayer* layer in hidden) layer.hidden = NO;
    [CATransaction commit];
    return IOSurfaceUnlock(pixels.get(), 0, nullptr) == KERN_SUCCESS;
  }
#endif
};

struct LayerShader {
  wgpu::Surface surface;
  gpu::ShaderPass pass;
  std::array<ShaderBackdrop, 3> backdrops;
  ShaderBackdrop* snapshot = nullptr;
  unsigned nextBackdrop = 0;
  uint32_t width = 0, height = 0;
  CGPoint lastOrigin{NAN, NAN};
  bool samplesBackdrop = false;
  bool hasCapturedBackdrop = false;
#if !TARGET_OS_OSX
  std::shared_ptr<LayerCopy> copier;
  // set when the shader draws its own content (an effect with children) instead of the
  // layers behind it. the content is copied once and held until the effect ends.
  __weak CALayer* content = nil;
  bool liveContent = false;
  std::array<ImportedLayerFrame, 2> liveFrames;
  std::array<ShaderBackdrop, 3> contentOverlays;
  ShaderBackdrop* snapshotOverlay = nullptr;
  __weak CALayer* frameLayer = nil;
  std::weak_ptr<PeachLayerFrame::element_type> lastFrame;
  uint64_t nextLiveFrameOrder = 0;
  bool renderedLive = false;
#endif

  void resetLiveFrames() {
#if !TARGET_OS_OSX
    liveFrames = {};
    renderedLive = false;
#endif
  }

  // ends a held content copy so the next draw copies the content again.
  bool release(const wgpu::Device& device) {
#if !TARGET_OS_OSX
    resetLiveFrames();
    if (snapshotOverlay && !std::exchange(snapshotOverlay, nullptr)->finishRead(device.GetQueue()))
      return false;
#endif
    if (!snapshot) return true;
    pass.dirty = true;
    return std::exchange(snapshot, nullptr)->finishRead(device.GetQueue());
  }

  std::atomic<bool> disposed{false};

  bool drawOffMain(const wgpu::Instance& instance, const wgpu::Device& device,
                   uint32_t w, uint32_t h, float resX, float resY,
                   const void* uniformBytes, size_t uniformSize, const LayerBackdropCapture* capture,
                   std::optional<float> time = std::nullopt
#if !TARGET_OS_OSX
                   , const LayerBackdropCapture* overlayCapture = nullptr,
                   PeachLayerFrame liveFrame = {}, bool* retry = nullptr
#endif
  ) {
    if (disposed.load(std::memory_order_acquire) || !pass.pipeline || !w || !h) return true;
    const auto queue = device.GetQueue();
    if (width != w || height != h) {
      wgpu::SurfaceConfiguration configuration;
      configuration.device = device;
      configuration.format = wgpu::TextureFormat::BGRA8Unorm;
      configuration.width = w;
      configuration.height = h;
      configuration.usage = wgpu::TextureUsage::RenderAttachment;
      configuration.presentMode = wgpu::PresentMode::Fifo;
      configuration.alphaMode = wgpu::CompositeAlphaMode::Premultiplied;
      surface.Configure(&configuration);
      width = w;
      height = h;
    }
#if TARGET_OS_OSX
    (void)instance;
    (void)capture;
#else
    if (samplesBackdrop && !snapshot && !capture) return false;
    ImportedLayerFrame* frame = nullptr;
    for (auto& entry : liveFrames) {
      if (!entry.ready()) continue;
      if (liveFrame && (entry.frame == liveFrame || !frame)) frame = &entry;
      if (entry.frame != liveFrame && &entry != frame) entry = {};
    }
    if (liveFrame && !frame) {
      ImportedLayerFrame* oldest = &liveFrames[0];
      if (liveFrames[1].order < oldest->order) oldest = &liveFrames[1];
      const auto waited = oldest->waitReady(instance, 16'000'000ULL);
      if (waited == wgpu::WaitStatus::Success) {
        frame = oldest;
      } else if (waited == wgpu::WaitStatus::TimedOut) {
        if (retry) *retry = true;
        return true;
      } else {
        return false;
      }
    }
    if (frame && !frame->import(device, liveFrame)) return false;
    if (capture) {
      auto& backdrop = backdrops[nextBackdrop];
      auto available = [&](ShaderBackdrop& slot) {
        return slot.complete.id ? instance.WaitAny(slot.complete, 0) : wgpu::WaitStatus::Success;
      };
      const auto wait = available(backdrop);
      const auto overlayWait = overlayCapture ? available(contentOverlays[nextBackdrop]) : wgpu::WaitStatus::Success;
      if (wait == wgpu::WaitStatus::TimedOut || overlayWait == wgpu::WaitStatus::TimedOut) {
        if (!snapshot) return true;
        capture = nullptr;
        overlayCapture = nullptr;
      } else if (wait != wgpu::WaitStatus::Success || overlayWait != wgpu::WaitStatus::Success) {
        return false;
      } else {
        backdrop.complete = {};
        if (overlayCapture) contentOverlays[nextBackdrop].complete = {};
      }
      if (capture) {
        backdrop.copier = copier.get();
        if (!backdrop.resize(device, w, h) || !backdrop.capturePrepared(*capture, w, h) ||
            !backdrop.beginRead(device))
          return false;
        ShaderBackdrop* nextOverlay = nullptr;
        if (overlayCapture) {
          auto& overlay = contentOverlays[nextBackdrop];
          overlay.copier = copier.get();
          if (!overlay.resize(device, w, h) || !overlay.capturePrepared(*overlayCapture, w, h) ||
              !overlay.beginRead(device))
            return false;
          nextOverlay = &overlay;
        }
        if (snapshot && !snapshot->finishRead(queue)) return false;
        if (snapshotOverlay && !snapshotOverlay->finishRead(queue)) return false;
        snapshot = &backdrop;
        snapshotOverlay = nextOverlay;
        nextBackdrop = (nextBackdrop + 1) % backdrops.size();
      }
    }
#endif
    wgpu::SurfaceTexture drawable;
    surface.GetCurrentTexture(&drawable);
    if (drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
        drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) return true;
    if (uniformBytes && uniformSize == pass.uniforms.GetSize()) {
      queue.WriteBuffer(pass.uniforms, 0, uniformBytes, uniformSize);
    }
    if (time) queue.WriteBuffer(pass.uniforms, 4 * sizeof(float), &*time, sizeof(float));
    const float resolution[2] = {resX, resY};
    queue.WriteBuffer(pass.uniforms, 0, resolution, sizeof resolution);
#if !TARGET_OS_OSX
    if (frame && !frame->begin()) return false;
    pass.render(device, drawable.texture, snapshot ? snapshot->view : nullptr,
        frame ? frame->luma : nullptr, frame ? frame->chroma : nullptr,
        snapshotOverlay ? snapshotOverlay->view : nullptr);
    if (frame && !frame->end(queue, ++nextLiveFrameOrder)) return false;
    renderedLive = frame != nullptr;
#else
    pass.render(device, drawable.texture, snapshot ? snapshot->view : nullptr);
#endif
    return surface.Present() == wgpu::Status::Success;
  }

  bool draw(const wgpu::Instance& instance, const wgpu::Device& device, CAMetalLayer* target,
            CALayer* root, CGFloat scale, CGImageRef image = nullptr, bool backdropDirty = true) {
    if (!pass.ready) return true;
    wgpu::Limits limits;
    device.GetLimits(&limits);
    // the shader's resolution is the layer's own size, so a resize draws its first frame at the
    // new size before the script's uniforms for it arrive
    const float resolution[2] = {float(target.bounds.size.width * scale), float(target.bounds.size.height * scale)};
    // a layer longer than the largest texture draws at a lower scale for core animation to stretch
    const auto longest = std::max(target.bounds.size.width, target.bounds.size.height) * scale;
    if (longest > limits.maxTextureDimension2D) scale *= limits.maxTextureDimension2D / longest;
    const auto w = uint32_t(std::lround(target.bounds.size.width * scale));
    const auto h = uint32_t(std::lround(target.bounds.size.height * scale));
    if (!w || !h) return true;
    const auto queue = device.GetQueue();
    if (width != w || height != h || target.contentsScale != scale) {
      target.contentsScale = scale;
      wgpu::SurfaceConfiguration configuration;
      configuration.device = device;
      configuration.format = wgpu::TextureFormat::BGRA8Unorm;
      configuration.width = w;
      configuration.height = h;
      configuration.usage = wgpu::TextureUsage::RenderAttachment;
      configuration.presentMode = wgpu::PresentMode::Fifo;
      configuration.alphaMode = wgpu::CompositeAlphaMode::Premultiplied;
      surface.Configure(&configuration);
      width = w;
      height = h;
      pass.dirty = true;
      hasCapturedBackdrop = false;
    }
#if TARGET_OS_OSX
    const id held = (__bridge id)image;
#else
    const id held = image ? (__bridge id)image : content;
    CALayer* producer = frameLayer;
    PeachLayerFrameSource* source = layerFrameSource(producer);
    auto latest = source ? [source frame] : PeachLayerFrame{};
    pass.dirty |= latest != lastFrame.lock() || (renderedLive && !latest);
    ImportedLayerFrame* frame = nullptr;
#endif
    CGPoint origin{NAN, NAN};
    if (samplesBackdrop && !held) {
      origin = [root convertRect:target.bounds fromLayer:target].origin;
      if (!std::isfinite(lastOrigin.x) || std::abs(origin.x - lastOrigin.x) > 0.01 ||
          std::abs(origin.y - lastOrigin.y) > 0.01) {
        backdropDirty = true;
      }
    }
    const bool frozen = samplesBackdrop && held;
    if (snapshot && (!frozen || snapshot->copiedImage != held ||
        snapshot->texture.GetWidth() != w || snapshot->texture.GetHeight() != h)) {
      if (!release(device)) return false;
    }
    if (!pass.dirty && !(frozen && !snapshot) &&
        (!samplesBackdrop || (hasCapturedBackdrop && !backdropDirty))) return true;
#if !TARGET_OS_OSX
    for (auto& entry : liveFrames) {
      if (!entry.ready()) continue;
      if (latest && (entry.frame == latest || !frame)) frame = &entry;
      if (entry.frame != latest && &entry != frame) entry = {};
    }
    // a busy GPU never blocks capture or queues an unbounded number of frames.
    if (latest && !frame) return true;
    if (frame && !frame->import(device, latest)) return false;
#endif
    ShaderBackdrop* backdrop = snapshot;
#if !TARGET_OS_OSX
    ShaderBackdrop* overlay = snapshotOverlay;
#endif
    if (samplesBackdrop && !backdrop) {
      backdrop = &backdrops[nextBackdrop];
      auto available = [&](ShaderBackdrop& slot) {
        return slot.complete.id ? instance.WaitAny(slot.complete, 0) : wgpu::WaitStatus::Success;
      };
      // a slot is only overwritten after the shader finishes reading it.
      const auto status = available(*backdrop);
      if (status == wgpu::WaitStatus::TimedOut) {
        pass.dirty = true;
        return true;
      }
      if (status != wgpu::WaitStatus::Success) return false;
      backdrop->complete = {};
#if !TARGET_OS_OSX
      backdrop->copier = copier.get();
      if (frozen && producer && content) {
        const LayerFrameSiblings layers(producer, content);
        if (layers.hasOverlay) {
          overlay = &contentOverlays[nextBackdrop];
          const auto status = available(*overlay);
          if (status == wgpu::WaitStatus::TimedOut) {
            pass.dirty = true;
            return true;
          }
          if (status != wgpu::WaitStatus::Success) return false;
          overlay->complete = {};
          overlay->copier = copier.get();
          if (!overlay->resize(device, w, h) ||
              !overlay->captureContent(content, target, scale, w, h, layers.below, layers.ancestors))
            return false;
        }
        if (!backdrop->resize(device, w, h) ||
            !backdrop->captureContent(content, target, scale, w, h, layers.above)) return false;
      } else
#endif
      if (!backdrop->resize(device, width, height) ||
          !(image ? backdrop->copy(image, width, height)
#if !TARGET_OS_OSX
            : frozen ? backdrop->captureContent(content, target, scale, width, height)
#endif
            : backdrop->capture(root, target, scale, width, height)))
        return false;
      if (!frozen) lastOrigin = origin;
    }
    wgpu::SurfaceTexture drawable;
    surface.GetCurrentTexture(&drawable);
    if (drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
        drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) return true;
    if (backdrop && !snapshot) {
      if (!backdrop->beginRead(device)) return false;
#if !TARGET_OS_OSX
      if (overlay && !overlay->beginRead(device)) return false;
      snapshotOverlay = overlay;
#endif
      // the frozen image has no writer after its first copy, so keep read access across frames.
      if (frozen) snapshot = backdrop;
      nextBackdrop = (nextBackdrop + 1) % backdrops.size();
    }
    queue.WriteBuffer(pass.uniforms, 0, resolution, sizeof resolution);
#if !TARGET_OS_OSX
    if (CALayer* held = content) {
      // uniforms.content: the content's rect inside the effect, in uv.
      const CGRect inTarget = [target convertRect:held.bounds fromLayer:held];
      const CGSize size = target.bounds.size;
      const float rect[4] = {float(inTarget.origin.x / size.width), float(inTarget.origin.y / size.height),
          float(inTarget.size.width / size.width), float(inTarget.size.height / size.height)};
      queue.WriteBuffer(pass.uniforms, 32, rect, sizeof rect);
    }
    if (pass.liveContent) {
      std::array<float, 20> uniforms{};
      if (frame) {
        if (!frame->begin()) return false;
        uniforms = layerFrameUniforms(latest.get(), producer, content, target, overlay != nullptr);
      } else {
        uniforms[17] = float(overlay != nullptr);
      }
      queue.WriteBuffer(pass.uniforms, pass.uniforms.GetSize() - sizeof uniforms, uniforms.data(), sizeof uniforms);
    }
    pass.render(device, drawable.texture, backdrop ? backdrop->view : nullptr,
        frame ? frame->luma : nullptr, frame ? frame->chroma : nullptr, overlay ? overlay->view : nullptr);
    if (frame && !frame->end(queue, ++nextLiveFrameOrder)) return false;
    lastFrame = latest;
    renderedLive = frame != nullptr;
#else
    pass.render(device, drawable.texture, backdrop ? backdrop->view : nullptr);
#endif
    if (backdrop && !snapshot && !backdrop->finishRead(queue)) return false;
    if (surface.Present() != wgpu::Status::Success) return false;
    if (samplesBackdrop) hasCapturedBackdrop = true;
    return true;
  }
};
}  // namespace peach::apple
