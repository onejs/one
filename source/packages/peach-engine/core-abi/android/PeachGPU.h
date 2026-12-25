#pragma once

#include "../../native/composite/shader_pass.h"
#include "../gpu/TexturePass.h"
#include "../../native/core/peach_core.h"
#include <android/hardware_buffer.h>
#include <android/native_window.h>
#include <atomic>
#include <functional>
#include <jni.h>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace peach::gpu { class DawnDiskCache; }

namespace peach_core_gpu { class FrameThread; }

namespace peach::android {

class GPU {
 public:
  struct CameraFrame {
    AHardwareBuffer* buffer;
    int rotation;
    bool mirrored;
    std::function<void()> release;
    ~CameraFrame() { release(); }
  };
  // queued runs on the host thread before the window draw that is to take a view's new frame
  explicit GPU(std::function<void(peach_node)> queued);
  ~GPU();
  void setCacheDirectory(const char* directory);
  const wgpu::Instance& instance();
  void prepareShaders(std::function<void(bool)> ready);
  void prepareDrawn(std::function<void(wgpu::Device)> ready);
  bool attachDrawn(peach_core* core, peach_surface surface, wgpu::Device device, JavaVM* vm);
  void setDrawnWindow(peach_node node, ANativeWindow* window, uint32_t width, uint32_t height,
                      std::function<void()> wake);
  void bindDrawn(peach_core* core, peach_surface surface, peach_node node, bool mounted);
  bool canPresentDrawn() const;
  void presentDrawn(peach_core* core, peach_surface surface);
  // returns once the frames presentDrawn handed over have reached their windows
  void finishDrawn();
  void configure(peach_node node, std::string code, size_t size, bool content);
  void canvas(peach_node node);
  void present(peach_node node, const wgpu::Device&, const wgpu::Texture&, bool opaque);
  void clear(peach_node node);
  void setWindow(peach_node node, ANativeWindow* window);
  bool retireWindow(peach_node node, std::function<void()> release);
  void releaseDevice(WGPUDevice device);
  void write(peach_node node, const void* bytes, size_t size);
  void animate(peach_node node, bool active);
  bool bind(peach_node node, uint32_t offset, uint64_t value, uint32_t components);
  bool effect(peach_node node, peach_node content, bool active, uint64_t value);
  void cameraSource(peach_node node, bool mounted);
  void clearCameraFrame(peach_node node, uint32_t generation);
  bool wantsCameraFrame(peach_node node);
  bool publishCameraFrame(peach_node node, uint32_t generation, std::shared_ptr<CameraFrame>);
  bool draw(peach_core* core, double time, const std::function<bool(peach_node)>& shaderVisible,
            const std::function<bool(peach_node, peach_node)>& descendant,
            const std::function<void(peach_node, peach_node, bool)>& showEffect,
            const std::function<void()>& wake);
  bool hasShaderFrames() const;
  // before the window draws, ms after its vsync: lets the shader worker draw what draw() left, where the
  // next window draw may not leave it the time after this one
  void startShaders(double spent, double refresh);
  // once the window has drawn: lets it show them
  void presentShaders();
  bool skinRipple(const char* source, const void* pixels, uint32_t width, uint32_t height, uint32_t stride);
  void rippleWindow(ANativeWindow* window);
  bool drawRipple(float elapsed);
  void clearRipple();
  void releaseWindows();
  void forEachCanvas(const auto& visit) const {
    for (const auto& entry : views_) visit(entry.first);
  }

 private:
  struct View {
    std::shared_ptr<ANativeWindow> window;
    wgpu::Surface surface;
    gpu::TexturePass blit;
    wgpu::Device surfaceDevice;
    wgpu::Texture pending;
    bool opaque = false;
    bool clear = false;
    uint32_t width = 0, height = 0;
  };
  struct ShaderView : View {
    gpu::ShaderPass shader;
  };
  struct ShaderProgram {
    std::string code;
    size_t uniformSize;
    bool content;
  };
  struct ShaderInput {
    struct Binding {
      uint32_t offset, components;
      uint64_t value;
    };
    std::shared_ptr<const ShaderProgram> program;
    std::vector<uint8_t> uniforms;
    std::vector<Binding> bindings;
    std::shared_ptr<std::atomic_bool> needsRedraw = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> presented = std::make_shared<std::atomic_bool>(false);
    // the worker was given a frame, or queued one, since the view was last told
    std::shared_ptr<std::atomic_bool> queued = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<CameraFrame> cameraFrame;
    peach_node content = PEACH_NODE_NONE, source = PEACH_NODE_NONE, veiled = PEACH_NODE_NONE;
    uint64_t activeValue = 0;
    bool active = false;
    uint32_t width = 0, height = 0;
    bool dirty = true;
    bool animated = false;
    double started = NAN;
  };
  struct Canvas : View {
    std::optional<ShaderInput> shader;
  };
  struct DrawnView : View {
    std::shared_ptr<View> preparation;
    uint64_t generation = 0;
    wgpu::Texture frame;
    // the frame thread's until finishDrawn: the generation above reached the window
    bool presented = false;
    uint32_t targetWidth = 0, targetHeight = 0;

    bool hasTarget() const { return window && targetWidth && targetHeight; }
  };
  class LayerRenderer;

  static void discardSurface(View&);
  static bool configureDrawable(const wgpu::Instance&, View&, const wgpu::Device&,
                                uint32_t width, uint32_t height, bool opaque);
  static wgpu::Texture drawable(const wgpu::Instance&, View&, const wgpu::Device&,
                                uint32_t width, uint32_t height, bool opaque);
  const std::function<void(peach_node)> queued_;
  gpu::DawnDiskCache* diskCache_ = nullptr;
  std::string cacheDirectory_;
  wgpu::Instance instance_;
  wgpu::Device shaderDevice_;
  std::unordered_map<peach_node, Canvas> views_;
  struct FrameSource {
    std::shared_ptr<CameraFrame> latest;
    uint32_t generation = 0;
    bool requested = false;
  };
  std::mutex frameMutex_;
  std::unordered_map<peach_node, FrameSource> frames_;
  std::unordered_map<peach_node, DrawnView> drawnViews_;
  wgpu::Device drawnDevice_;
  wgpu::Instance drawnInstance_;
  peach_core_gpu::FrameThread* drawnFrames_ = nullptr;
  ShaderView ripple_;
  wgpu::Texture rippleImage_;
  std::atomic_uint32_t preparingDrawn_{0};
  std::unique_ptr<LayerRenderer> layerRenderer_;
};
}
