#pragma once

#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/CALayer.h>
#import <objc/runtime.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <webgpu/webgpu_cpp.h>

using PeachLayerFrame = std::shared_ptr<std::remove_pointer_t<CVPixelBufferRef>>;

// capture can replace the latest frame without ever waiting for the render queue.
@interface PeachLayerFrameSource : NSObject {
 @private
  std::mutex mutex;
  PeachLayerFrame latest;
  NSMapTable<id, void (^)(void)>* listeners;
  bool wakePending;
  bool watched;
}
- (void)publish:(CVPixelBufferRef)buffer;
- (PeachLayerFrame)frame;
- (void)listen:(id)listener wake:(void (^)(void))wake;
@end

namespace peach::apple {

inline char layerFrameKey;

inline NSHashTable<CALayer*>* frameLayers() {
  static NSHashTable<CALayer*>* const layers = NSHashTable.weakObjectsHashTable;
  return layers;
}

inline void setLayerFrameSource(CALayer* layer, PeachLayerFrameSource* source) {
  objc_setAssociatedObject(layer, &layerFrameKey, source, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  [frameLayers() addObject:layer];
}

inline PeachLayerFrameSource* layerFrameSource(CALayer* layer) {
  return objc_getAssociatedObject(layer, &layerFrameKey);
}

inline CALayer* findFrameLayer(CALayer* root) {
  if (!root) return nil;
  for (CALayer* producer in frameLayers()) {
    for (CALayer* layer = producer; layer; layer = layer.superlayer) {
      if (layer == root) return producer;
      if (layer.hidden || layer.opacity <= 0) break;
    }
  }
  return nil;
}

struct LayerFrameSiblings {
  std::unordered_set<void*> above, below, ancestors;
  bool hasOverlay = false;

  LayerFrameSiblings(CALayer* producer, CALayer* root) {
    above.insert((__bridge void*)producer);
    below.insert((__bridge void*)producer);
    for (CALayer* layer = producer; layer != root; layer = layer.superlayer) {
      CALayer* parent = layer.superlayer;
      ancestors.insert((__bridge void*)parent);
      hasOverlay |= parent.borderWidth > 0;
      bool after = false;
      for (CALayer* sibling in parent.sublayers) {
        if (sibling == layer) { after = true; continue; }
        const bool front = sibling.zPosition == layer.zPosition ? after : sibling.zPosition > layer.zPosition;
        (front ? above : below).insert((__bridge void*)sibling);
        hasOverlay |= front && !sibling.hidden && sibling.opacity > 0;
      }
    }
  }
};

struct ImportedLayerFrame {
  PeachLayerFrame frame;
  wgpu::SharedTextureMemory memory;
  wgpu::Texture texture;
  wgpu::TextureView luma, chroma;
  std::shared_ptr<std::atomic<bool>> complete;
  wgpu::Future waitFuture{};
  uint64_t order = 0;

  bool ready() const {
    return !complete || complete->load(std::memory_order_acquire);
  }

  wgpu::WaitStatus waitReady(const wgpu::Instance& instance, uint64_t timeoutNs) {
    if (ready()) {
      waitFuture = {};
      return wgpu::WaitStatus::Success;
    }
    if (!waitFuture.id) return wgpu::WaitStatus::TimedOut;
    const auto status = instance.WaitAny(waitFuture, timeoutNs);
    if (status == wgpu::WaitStatus::Success) {
      waitFuture = {};
      if (complete) complete->store(true, std::memory_order_release);
    }
    return status;
  }

  bool import(const wgpu::Device& device, PeachLayerFrame next) {
    if (frame == next) return true;
    IOSurfaceRef surface = CVPixelBufferGetIOSurface(next.get());
    if (!surface) return false;
    wgpu::SharedTextureMemoryIOSurfaceDescriptor io;
    io.ioSurface = surface;
    io.allowStorageBinding = false;
    wgpu::SharedTextureMemoryDescriptor descriptor;
    descriptor.nextInChain = &io;
    memory = device.ImportSharedTextureMemory(&descriptor);
    wgpu::SharedTextureMemoryProperties props;
    if (memory.GetProperties(&props) != wgpu::Status::Success) return false;
    wgpu::TextureDescriptor image;
    image.size = props.size;
    image.format = props.format;
    image.usage = wgpu::TextureUsage::TextureBinding;
    texture = memory.CreateTexture(&image);
    wgpu::TextureViewDescriptor plane;
    plane.aspect = wgpu::TextureAspect::Plane0Only;
    luma = texture.CreateView(&plane);
    plane.aspect = wgpu::TextureAspect::Plane1Only;
    chroma = texture.CreateView(&plane);
    frame = std::move(next);
    return true;
  }

  bool begin() {
    // AVFoundation invokes the delegate with a finished pixel buffer.
    wgpu::SharedTextureMemoryBeginAccessDescriptor access{};
    access.initialized = true;
    return memory.BeginAccess(texture, &access) == wgpu::Status::Success;
  }

  bool end(const wgpu::Queue& queue, uint64_t submittedOrder = 0) {
    wgpu::SharedTextureMemoryEndAccessState release{};
    const auto status = memory.EndAccess(texture, &release);
    // the capture pool can recycle this buffer only after Dawn's Metal reads finish.
    order = submittedOrder;
    complete = std::make_shared<std::atomic<bool>>(false);
    queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous,
        [keep = frame, done = complete](wgpu::QueueWorkDoneStatus, wgpu::StringView) {
          done->store(true, std::memory_order_release);
        });
    waitFuture = queue.OnSubmittedWorkDone(wgpu::CallbackMode::WaitAnyOnly,
        [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
    return status == wgpu::Status::Success;
  }
};

inline std::array<float, 20> layerFrameUniforms(
    CVPixelBufferRef frame, CALayer* producer, CALayer* root, CALayer* target, bool overlay) {
  const CGRect rect = [target convertRect:producer.bounds fromLayer:producer];
  const CGSize bounds = target.bounds.size;
  const float fw = float(CVPixelBufferGetWidth(frame));
  const float fh = float(CVPixelBufferGetHeight(frame));
  const float scale = std::max(float(rect.size.width) / fw, float(rect.size.height) / fh);
  const float x = float(rect.size.width) / (fw * scale);
  const float y = float(rect.size.height) / (fh * scale);
  const CFTypeRef matrix = CVBufferGetAttachment(frame, kCVImageBufferYCbCrMatrixKey, nullptr);
  std::array<float, 4> color{1.5748f, 0.187324f, 0.468124f, 1.8556f};
  if (matrix && CFEqual(matrix, kCVImageBufferYCbCrMatrix_ITU_R_601_4))
    color = {1.402f, 0.344136f, 0.714136f, 1.772f};
  if (matrix && CFEqual(matrix, kCVImageBufferYCbCrMatrix_ITU_R_2020))
    color = {1.4746f, 0.164553f, 0.571353f, 1.8814f};
  float opacity = 1;
  for (CALayer* layer = producer; layer; layer = layer.superlayer) {
    opacity *= layer.opacity;
    if (layer == root) break;
  }
  const auto format = CVPixelBufferGetPixelFormatType(frame);
  const bool tenBit = format == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange;
  const std::array<float, 4> range = tenBit
      ? std::array<float, 4>{4096.0f / 65535, 65535.0f / 56064, 32768.0f / 65535, 65535.0f / 57344}
      : std::array<float, 4>{16.0f / 255, 255.0f / 219, 128.0f / 255, 255.0f / 224};
  return {float(rect.origin.x / bounds.width), float(rect.origin.y / bounds.height),
      float(rect.size.width / bounds.width), float(rect.size.height / bounds.height),
      (1 - x) / 2, (1 - y) / 2, x, y,
      range[0], range[1], range[2], range[3], color[0], color[1], color[2], color[3],
      opacity, float(overlay), 0.0f, 0.0f};
}

}  // namespace peach::apple
