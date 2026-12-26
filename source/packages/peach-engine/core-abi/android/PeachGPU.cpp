#include "PeachGPU.h"
#include "PeachShaderMailbox.h"
#include "../gpu/dawn_disk_cache.h"
#include "../gpu/dawn_init.h"
#include "../gpu/frame_thread.h"
#include "../gpu/gpu_surface.h"
#include "../gpu/pipeline_key_cache.h"
#include "../peach_core_css.h"
#include "../peach_core_gpu.h"
#include "../peach_core_layers.h"
#include "../peach_core_value.h"
#include <algorithm>
#include <android/log.h>
#include <cstring>
#include <mutex>
#include <pthread.h>
#include <sys/resource.h>
#include <thread>
#include <tuple>
#include <unordered_set>
#include <vulkan/vulkan.h>

namespace peach::android {
namespace {
// every android vulkan swapchain offers RGBA8, so frames render straight into it
constexpr auto format = wgpu::TextureFormat::RGBA8Unorm;
constexpr wgpu::FeatureName frameFeatures[]{
    wgpu::FeatureName::SharedTextureMemoryAHardwareBuffer, wgpu::FeatureName::SharedFenceSyncFD,
    wgpu::FeatureName::StaticSamplers, wgpu::FeatureName::YCbCrVulkanSamplers};

auto conversionKey(const wgpu::YCbCrVkDescriptor& d) {
  return std::tie(d.vkFormat, d.vkYCbCrModel, d.vkYCbCrRange, d.vkComponentSwizzleRed,
      d.vkComponentSwizzleGreen, d.vkComponentSwizzleBlue, d.vkComponentSwizzleAlpha,
      d.vkXChromaOffset, d.vkYChromaOffset, d.vkChromaFilter, d.forceExplicitReconstruction, d.externalFormat);
}

bool sceneRect(peach_core* core, peach_node node, peach_rect& frame) {
  peach_mount_node layer{};
  frame = {};
  if (peach_layers_node(core, peach_layers_id(node), &layer) != PEACH_OK || layer.node != node) return false;
  frame.width = layer.frame.width;
  frame.height = layer.frame.height;
  for (;;) {
    frame.x += layer.frame.x;
    frame.y += layer.frame.y;
    if (!layer.parent) return true;
    node = layer.parent;
    if (peach_layers_node(core, peach_layers_id(node), &layer) != PEACH_OK || layer.node != node) return false;
  }
}

wgpu::Device createShaderDevice(const wgpu::Instance& instance, gpu::DawnDiskCache* diskCache) {
  if (!instance) return nullptr;
  // this private device uses dawn's experimental android camera sampler features
  const char* enabled[] = {"allow_unsafe_apis"};
  wgpu::DawnTogglesDescriptor toggles;
  toggles.enabledToggleCount = std::size(enabled);
  toggles.enabledToggles = enabled;
  wgpu::RequestAdapterOptions options;
  options.nextInChain = &toggles;
  options.backendType = wgpu::BackendType::Vulkan;
  auto adapter = gpu::requestAdapterSync(instance, options);
  if (!adapter) return nullptr;
  wgpu::DeviceDescriptor device;
  // the shader worker and the host thread's drawn surfaces submit on this one device
  std::vector<wgpu::FeatureName> features{wgpu::FeatureName::ImplicitDeviceSynchronization};
  wgpu::DawnTogglesDescriptor importToggles;
  const char* importSizeToggle[] = {"ignore_imported_ahardwarebuffer_vulkan_image_size"};
  if (std::all_of(std::begin(frameFeatures), std::end(frameFeatures),
                  [&](auto feature) { return adapter.HasFeature(feature); })) {
    features.insert(features.end(), std::begin(frameFeatures), std::end(frameFeatures));
    wgpu::AdapterInfo info;
    if (adapter.GetInfo(&info) == wgpu::Status::Success &&
        std::string_view(info.device.data, info.device.length).starts_with("Goldfish GFXStream")) {
      // gfxstream reports a padded image size even after binding the camera allocation
      importToggles.enabledToggleCount = std::size(importSizeToggle);
      importToggles.enabledToggles = importSizeToggle;
      device.nextInChain = &importToggles;
    }
  }
  wgpu::DawnCacheDeviceDescriptor cache;
  if (diskCache) {
    diskCache->connect(cache);
    cache.nextInChain = device.nextInChain;
    device.nextInChain = &cache;
  }
  device.requiredFeatureCount = features.size();
  device.requiredFeatures = features.data();
  device.SetUncapturedErrorCallback([](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message) {
    __android_log_print(ANDROID_LOG_ERROR, "One", "WebGPU: %.*s", int(message.length), message.data);
  });
  return gpu::requestDeviceSync(instance, adapter, device);
}

struct ImportedFrame {
  wgpu::SharedTextureMemory memory;
  wgpu::Texture texture;
  wgpu::TextureView view;
  wgpu::YCbCrVkDescriptor conversion;

  bool import(const wgpu::Device& device, AHardwareBuffer* buffer) {
    wgpu::SharedTextureMemoryAHardwareBufferDescriptor android;
    android.handle = buffer;
    wgpu::SharedTextureMemoryDescriptor descriptor;
    descriptor.nextInChain = &android;
    memory = device.ImportSharedTextureMemory(&descriptor);
    wgpu::SharedTextureMemoryAHardwareBufferProperties hardware;
    wgpu::SharedTextureMemoryProperties props;
    props.nextInChain = &hardware;
    if (memory.GetProperties(&props) != wgpu::Status::Success ||
        props.format != wgpu::TextureFormat::OpaqueYCbCrAndroid) return false;
    conversion = hardware.yCbCrInfo;
    wgpu::TextureDescriptor image;
    image.size = props.size;
    image.format = props.format;
    image.usage = wgpu::TextureUsage::TextureBinding;
    texture = memory.CreateTexture(&image);
    wgpu::TextureViewDescriptor sampling;
    sampling.nextInChain = &conversion;
    view = texture.CreateView(&sampling);
    return true;
  }

  bool begin() {
    wgpu::SharedTextureMemoryVkImageLayoutBeginState layout;
    layout.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    layout.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    wgpu::SharedTextureMemoryBeginAccessDescriptor access{};
    access.nextInChain = &layout;
    access.initialized = true;
    return memory.BeginAccess(texture, &access) == wgpu::Status::Success;
  }

  void end() {
    wgpu::SharedTextureMemoryVkImageLayoutEndState layout;
    wgpu::SharedTextureMemoryEndAccessState access{};
    access.nextInChain = &layout;
    memory.EndAccess(texture, &access);
  }
};

}

class GPU::LayerRenderer {
 public:
  explicit LayerRenderer(gpu::DawnDiskCache* diskCache)
      : thread_([this, diskCache] {
          pthread_setname_np(pthread_self(), "OneShader");
          Worker worker(diskCache);
          while (mailbox_.turn(worker)) {}
        }) {}

  ~LayerRenderer() {
    mailbox_.stop();
    thread_.join();
  }

  void submit(peach_node node, std::shared_ptr<ANativeWindow> window, const ShaderInput& input,
              std::function<void()> wake) {
    mailbox_.submit(node, Frame{std::move(window), input.program, input.uniforms,
        input.needsRedraw, input.presented, input.queued, input.cameraFrame, std::move(wake),
        input.width, input.height});
  }

  bool hasSubmitted() const { return mailbox_.hasSubmitted(); }
  void start(double spent, double refresh) { mailbox_.start(spent, refresh); }
  void present() { mailbox_.present(); }
  void remove(peach_node node) { mailbox_.remove(node); }
  void prepare(std::function<void(wgpu::Device)> ready) { mailbox_.prepare(std::move(ready)); }
  void retire(std::function<void()> release) { mailbox_.retire(std::move(release)); }

 private:
  struct Frame {
    std::shared_ptr<ANativeWindow> window;
    std::shared_ptr<const ShaderProgram> program;
    std::vector<uint8_t> uniforms;
    std::shared_ptr<std::atomic_bool> needsRedraw;
    std::shared_ptr<std::atomic_bool> presented;
    std::shared_ptr<std::atomic_bool> queued;
    std::shared_ptr<CameraFrame> camera;
    std::function<void()> wake;
    uint32_t width = 0, height = 0;
  };

  // lives on the shader thread, and only the mailbox calls it
  class Worker {
   public:
    explicit Worker(gpu::DawnDiskCache* diskCache) : diskCache_(diskCache) {}

    const wgpu::Device& device() {
      if (!instance_) instance_ = gpu::createTimedWaitInstance();
      if (!device_) device_ = createShaderDevice(instance_, diskCache_);
      return device_;
    }

    bool draw(peach_node node, const Frame& frame) {
      device();
      auto& layer = layers_[node];
      auto& view = layer.target;
      if (view.window != frame.window) {
        discardSurface(view);
        view.window = frame.window;
      }
      ImportedFrame camera;
      if (frame.camera) {
        if (!device_.HasFeature(wgpu::FeatureName::YCbCrVulkanSamplers) ||
            layer.busy->load(std::memory_order_relaxed) >= 2 ||
            !camera.import(device_, frame.camera->buffer)) return false;
        if (!layer.sampler || conversionKey(camera.conversion) != conversionKey(layer.conversion)) {
          layer.conversion = camera.conversion;
          wgpu::SamplerDescriptor sampler;
          sampler.nextInChain = &layer.conversion;
          layer.sampler = device_.CreateSampler(&sampler);
          layer.program.reset();
        }
      }
      if (layer.program != frame.program) {
        wgpu::StaticSamplerBindingLayout staticSampler;
        if (layer.sampler) {
          staticSampler.sampler = layer.sampler;
          staticSampler.sampledTextureBinding = 1;
        }
        view.shader.configure(device_, frame.program->code.c_str(), bool(frame.camera),
                              frame.program->uniformSize, format, false, instance_, false,
                              layer.sampler ? &staticSampler : nullptr);
        layer.program = frame.program;
      }
      if (!view.shader.pipeline) return false;
      view.shader.write(device_, frame.uniforms.data(), frame.uniforms.size());
      auto target = drawable(instance_, view, device_, frame.width, frame.height, false);
      if (!target && view.width == 0)
        target = drawable(instance_, view, device_, frame.width, frame.height, false);
      if (!target || (frame.camera && !camera.begin())) {
        frame.needsRedraw->store(true, std::memory_order_relaxed);
        return false;
      }
      view.shader.render(device_, target, camera.view);
      if (frame.camera) {
        camera.end();
        layer.busy->fetch_add(1, std::memory_order_relaxed);
        device_.GetQueue().OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous,
            [owner = frame.camera, busy = layer.busy](wgpu::QueueWorkDoneStatus, wgpu::StringView) {
              busy->fetch_sub(1, std::memory_order_relaxed);
            });
      }
      return true;
    }

    void queue(peach_node node, const Frame& frame) {
      const bool presented = layers_.at(node).target.surface.Present() == wgpu::Status::Success;
      frame.needsRedraw->store(!presented, std::memory_order_relaxed);
      if (!presented) return;
      frame.presented->store(true, std::memory_order_release);
      frame.queued->store(true, std::memory_order_release);
      frame.wake();
    }

    void remove(peach_node node) { layers_.erase(node); }
    void discard() { layers_.clear(); }

   private:
    struct Layer {
      ShaderView target;
      std::shared_ptr<const ShaderProgram> program;
      wgpu::Sampler sampler;
      wgpu::YCbCrVkDescriptor conversion;
      std::shared_ptr<std::atomic_uint32_t> busy = std::make_shared<std::atomic_uint32_t>(0);
    };

    gpu::DawnDiskCache* const diskCache_;
    wgpu::Instance instance_;
    wgpu::Device device_;
    std::unordered_map<peach_node, Layer> layers_;
  };

  ShaderMailbox<peach_node, Frame, wgpu::Device> mailbox_;
  std::thread thread_;
};

GPU::GPU(std::function<void(peach_node)> queued) : queued_(std::move(queued)) {}
GPU::~GPU() = default;

void GPU::setCacheDirectory(const char* directory) {
  static auto* const cache = new gpu::DawnDiskCache(std::string(directory) + "/one-dawn");
  diskCache_ = cache;
  cacheDirectory_ = directory;
}

const wgpu::Instance& GPU::instance() {
  if (instance_) return instance_;
  instance_ = peach::gpu::createTimedWaitInstance();
  return instance_;
}

void GPU::prepareShaders(std::function<void(bool)> ready) {
  prepareDrawn([ready = std::move(ready)](wgpu::Device device) { ready(bool(device)); });
}

void GPU::prepareDrawn(std::function<void(wgpu::Device)> ready) {
  if (!layerRenderer_) layerRenderer_ = std::make_unique<LayerRenderer>(diskCache_);
  layerRenderer_->prepare(std::move(ready));
}

bool GPU::attachDrawn(peach_core* core, peach_surface surface, wgpu::Device device, JavaVM* vm) {
  if (!device) return false;
  static auto* const keys = new peach_core_gpu::PipelineKeyCache(
      cacheDirectory_ + "/PeachPipelines.keys", 512, 4096);
  static auto* const frames = new peach_core_gpu::FrameThread([vm] {
    // a texture tells java of each frame it is given, and attaches and detaches a thread java does not know
    JNIEnv* env = nullptr;
    JavaVMAttachArgs args{JNI_VERSION_1_6, "OneFrame", nullptr};
    vm->AttachCurrentThreadAsDaemon(&env, &args);
    // android's own render thread priority: the window's draw waits for this one
    setpriority(PRIO_PROCESS, 0, -10);
  });
  if (peach_core_gpu::attach(core, surface, device.Get(), static_cast<WGPUTextureFormat>(format), keys, true, false, frames) != PEACH_OK)
    return false;
  drawnFrames_ = frames;
  drawnInstance_ = device.GetAdapter().GetInstance();
  drawnDevice_ = std::move(device);
  return true;
}

void GPU::bindDrawn(peach_core* core, peach_surface surface, peach_node node, bool mounted) {
  const uint32_t id = peach_layers_id(node);
  if (mounted) {
    if (peach_gpu_content(core, surface, id, node, 0) == PEACH_OK) drawnViews_.try_emplace(node);
  } else if (drawnViews_.contains(node)) {
    finishDrawn();
    drawnViews_.erase(node);
    peach_gpu_content(core, surface, id, 0, 0);
  }
}

void GPU::setDrawnWindow(peach_node node, ANativeWindow* window, uint32_t width, uint32_t height,
                         std::function<void()> wake) {
  const auto found = drawnViews_.find(node);
  if (found == drawnViews_.end()) {
    if (window) ANativeWindow_release(window);
    return;
  }
  finishDrawn();
  auto& view = found->second;
  if (view.window.get() != window) {
    discardSurface(view);
    view.preparation.reset();
    if (window) {
      view.window.reset(window, ANativeWindow_release);
      const auto preparation = view.preparation = std::make_shared<View>();
      preparation->window = view.window;
      preparingDrawn_.fetch_add(1, std::memory_order_relaxed);
      layerRenderer_->prepare([this, pending = std::weak_ptr(preparation), width, height,
                               wake = std::move(wake)](wgpu::Device device) {
        if (const auto target = pending.lock(); target && device)
          configureDrawable(device.GetAdapter().GetInstance(), *target, device, width, height, false);
        preparingDrawn_.fetch_sub(1, std::memory_order_release);
        wake();
      });
    } else view.window.reset();
  } else if (window) ANativeWindow_release(window);
  view.targetWidth = width;
  view.targetHeight = height;
  view.generation = 0;
}

bool GPU::canPresentDrawn() const {
  // dawn's surface configuration holds the device lock.
  if (preparingDrawn_.load(std::memory_order_acquire) != 0) return false;
  return std::any_of(drawnViews_.begin(), drawnViews_.end(), [](const auto& entry) {
    return entry.second.hasTarget();
  });
}

void GPU::finishDrawn() {
  if (drawnFrames_) drawnFrames_->finish();
}

void GPU::presentDrawn(peach_core* core, peach_surface surface) {
  if (!drawnDevice_) return;
  bool handed = false;
  for (auto& [node, view] : drawnViews_) {
    if (!view.hasTarget()) continue;
    if (view.preparation) {
      static_cast<View&>(view) = std::move(*view.preparation);
      view.preparation.reset();
    }
    const uint32_t id = peach_layers_id(node);
    uint64_t generation = 0;
    if (peach_gpu_content_generation(core, surface, id, &generation) != PEACH_OK ||
        !generation || (view.presented && view.generation == generation)) continue;
    // one view's rows are composed at a time
    if (handed) finishDrawn();
    view.presented = false;
    if (!peach_core_gpu::presentContent(core, surface, id, [this, &view] {
      view.frame = drawable(drawnInstance_, view, drawnDevice_, view.targetWidth, view.targetHeight, false);
      return view.frame.Get();
    }, [&view] {
      view.surface.Present();
      view.frame = nullptr;
      view.presented = true;
    })) continue;
    handed = true;
    queued_(node);
    view.generation = generation;
  }
}

void GPU::configure(peach_node node, std::string code, size_t size, bool content) {
  auto& prior = views_[node].shader;
  const auto veiled = prior ? prior->veiled : PEACH_NODE_NONE;
  auto& shader = prior.emplace();
  shader.program = std::make_shared<ShaderProgram>(ShaderProgram{std::move(code), size, content});
  shader.veiled = veiled;
}

void GPU::canvas(peach_node node) { views_.try_emplace(node); }

void GPU::discardSurface(View& view) {
  view.surface = nullptr;
  view.surfaceDevice = nullptr;
  view.width = view.height = 0;
}

void GPU::setWindow(peach_node node, ANativeWindow* window) {
  auto found = views_.find(node);
  if (found == views_.end()) {
    if (window) ANativeWindow_release(window);
    return;
  }
  auto& view = found->second;
  discardSurface(view);
  if (window) view.window.reset(window, ANativeWindow_release);
  else view.window.reset();
  if (view.shader) {
    view.shader->dirty = true;
    if (!window) {
      if (view.shader->cameraFrame) {
        view.shader->cameraFrame.reset();
        view.shader->presented.reset();
      }
      layerRenderer_->remove(node);
    }
  }
}

bool GPU::retireWindow(peach_node node, std::function<void()> release) {
  if (node) setWindow(node, nullptr);
  if (!layerRenderer_) return false;
  layerRenderer_->retire(std::move(release));
  return true;
}

void GPU::releaseDevice(WGPUDevice device) {
  for (auto& [node, view] : views_) {
    // dawn retains the old swapchain even after unconfigure, until the surface is released.
    if (view.surfaceDevice.Get() == device) discardSurface(view);
    if (view.blit.device.Get() == device) {
      view.pending = nullptr;
      view.blit = {};
    }
  }
}

void GPU::write(peach_node node, const void* bytes, size_t size) {
  const auto view = views_.find(node);
  if (view == views_.end() || !view->second.shader) return;
  auto& shader = *view->second.shader;
  if (size != shader.program->uniformSize) return;
  const auto* data = static_cast<const uint8_t*>(bytes);
  shader.uniforms.assign(data, data + size);
  shader.dirty = true;
}

bool GPU::configureDrawable(const wgpu::Instance& instance, View& view, const wgpu::Device& device,
                            uint32_t width, uint32_t height, bool opaque) {
  if (!view.window || !width || !height) return false;
  if (!view.surface) {
    wgpu::SurfaceSourceAndroidNativeWindow native;
    native.window = view.window.get();
    wgpu::SurfaceDescriptor descriptor;
    descriptor.nextInChain = &native;
    view.surface = instance.CreateSurface(&descriptor);
    if (!view.surface) return false;
  }
  if (view.width != width || view.height != height || view.surfaceDevice.Get() != device.Get() || view.opaque != opaque) {
    wgpu::SurfaceCapabilities caps;
    if (view.surface.GetCapabilities(device.GetAdapter(), &caps) != wgpu::Status::Success) return false;
    wgpu::SurfaceConfiguration configuration;
    configuration.device = device;
    configuration.format = format;
    configuration.usage = wgpu::TextureUsage::RenderAttachment |
                          (caps.usages & wgpu::TextureUsage::CopyDst);
    configuration.width = width;
    configuration.height = height;
    configuration.presentMode = wgpu::PresentMode::Fifo;
    for (size_t i = 0; i < caps.presentModeCount; ++i) {
      if (caps.presentModes[i] == wgpu::PresentMode::Mailbox) {
        configuration.presentMode = wgpu::PresentMode::Mailbox;
        break;
      }
    }
    configuration.alphaMode = wgpu::CompositeAlphaMode::Auto;
    const auto alpha = opaque ? wgpu::CompositeAlphaMode::Opaque : wgpu::CompositeAlphaMode::Premultiplied;
    for (size_t i = 0; i < caps.alphaModeCount; ++i) {
      if (caps.alphaModes[i] == alpha) configuration.alphaMode = alpha;
    }
    view.surface.Configure(&configuration);
    view.surfaceDevice = device;
    view.width = width;
    view.height = height;
    view.opaque = opaque;
  }
  return true;
}

wgpu::Texture GPU::drawable(const wgpu::Instance& instance, View& view, const wgpu::Device& device,
                            uint32_t width, uint32_t height, bool opaque) {
  if (!configureDrawable(instance, view, device, width, height, opaque)) return nullptr;
  wgpu::SurfaceTexture frame;
  view.surface.GetCurrentTexture(&frame);
  if (frame.status == wgpu::SurfaceGetCurrentTextureStatus::Outdated) view.width = 0;
  if (frame.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
      frame.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) return nullptr;
  return frame.texture;
}

void GPU::present(peach_node node, const wgpu::Device& device, const wgpu::Texture& source, bool opaque) {
  const auto found = views_.find(node);
  if (found == views_.end()) return;
  auto& view = found->second;
  auto target = drawable(instance_, view, device, source.GetWidth(), source.GetHeight(), opaque);
  const bool available = bool(target);
  if (!available) {
    wgpu::TextureDescriptor texture;
    texture.size = {source.GetWidth(), source.GetHeight(), 1};
    texture.format = source.GetFormat();
    texture.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    target = device.CreateTexture(&texture);
  }
  const auto encoder = device.CreateCommandEncoder();
  view.blit.encode(device, source, target, encoder);
  const auto commands = encoder.Finish();
  device.GetQueue().Submit(1, &commands);
  view.clear = false;
  if (available) {
    view.pending = nullptr;
    view.surface.Present();
    queued_(node);
  } else {
    view.opaque = opaque;
    view.pending = target;
  }
}

void GPU::clear(peach_node node) {
  const auto found = views_.find(node);
  if (found != views_.end()) {
    found->second.pending = nullptr;
    found->second.clear = true;
  }
}

void GPU::animate(peach_node node, bool active) {
  const auto found = views_.find(node);
  if (found == views_.end() || !found->second.shader) return;
  auto& shader = *found->second.shader;
  if (shader.animated == active) return;
  shader.animated = active;
  shader.started = NAN;
  shader.dirty = true;
}

bool GPU::bind(peach_node node, uint32_t offset, uint64_t value, uint32_t components) {
  const auto found = views_.find(node);
  if (found == views_.end() || !found->second.shader || components < 1 || components > 4)
    return false;
  auto& shader = *found->second.shader;
  if (uint64_t(offset) + components > shader.program->uniformSize / sizeof(float)) return false;
  std::erase_if(shader.bindings, [&](const auto& binding) { return binding.offset == offset; });
  if (value) shader.bindings.push_back({offset, components, value});
  return true;
}

bool GPU::effect(peach_node node, peach_node content, bool active, uint64_t value) {
  const auto found = views_.find(node);
  if (found == views_.end() || !found->second.shader || !found->second.shader->program->content) return false;
  auto& shader = *found->second.shader;
  shader.content = content;
  shader.active = active;
  shader.activeValue = value;
  return true;
}

void GPU::cameraSource(peach_node node, bool mounted) {
  std::shared_ptr<CameraFrame> frame;
  std::lock_guard lock(frameMutex_);
  if (mounted) frames_.try_emplace(node);
  else if (auto found = frames_.find(node); found != frames_.end()) {
    frame = std::move(found->second.latest);
    frames_.erase(found);
  }
}

void GPU::clearCameraFrame(peach_node node, uint32_t generation) {
  std::shared_ptr<CameraFrame> frame;
  std::lock_guard lock(frameMutex_);
  if (auto found = frames_.find(node); found != frames_.end()) {
    found->second.generation = generation;
    frame = std::move(found->second.latest);
  }
}

bool GPU::wantsCameraFrame(peach_node node) {
  std::lock_guard lock(frameMutex_);
  const auto found = frames_.find(node);
  return found != frames_.end() && found->second.requested;
}

bool GPU::publishCameraFrame(peach_node node, uint32_t generation, std::shared_ptr<CameraFrame> next) {
  std::lock_guard lock(frameMutex_);
  const auto found = frames_.find(node);
  if (found == frames_.end() || found->second.generation != generation || !found->second.requested)
    return false;
  std::swap(found->second.latest, next);
  return true;
}

bool GPU::skinRipple(const char* source, const void* pixels, uint32_t width, uint32_t height, uint32_t stride) {
  if (!shaderDevice_) shaderDevice_ = createShaderDevice(instance(), diskCache_);
  if (!shaderDevice_) return false;
  wgpu::TextureDescriptor texture;
  texture.size = {width, height, 1};
  texture.format = wgpu::TextureFormat::RGBA8Unorm;
  texture.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
  rippleImage_ = shaderDevice_.CreateTexture(&texture);
  wgpu::TexelCopyTextureInfo destination;
  destination.texture = rippleImage_;
  wgpu::TexelCopyBufferLayout layout;
  layout.bytesPerRow = stride;
  shaderDevice_.GetQueue().WriteTexture(&destination, pixels, size_t(stride) * height, &layout, &texture.size);
  ripple_.shader.configure(shaderDevice_, source, true, 32, format);
  return true;
}

void GPU::rippleWindow(ANativeWindow* window) {
  discardSurface(ripple_);
  if (window) ripple_.window.reset(window, ANativeWindow_release);
  else ripple_.window.reset();
}

bool GPU::drawRipple(float elapsed) {
  if (!rippleImage_) return false;
  const auto target = drawable(instance_, ripple_, shaderDevice_, rippleImage_.GetWidth(), rippleImage_.GetHeight(), false);
  if (!target) return false;
  const float data[8] = {float(target.GetWidth()), float(target.GetHeight()), 0, 0, elapsed};
  ripple_.shader.write(shaderDevice_, data, sizeof data);
  ripple_.shader.render(shaderDevice_, target, rippleImage_.CreateView());
  return ripple_.surface.Present() == wgpu::Status::Success;
}

void GPU::clearRipple() {
  ripple_ = {};
  rippleImage_ = nullptr;
}

bool GPU::draw(peach_core* core, double time, const std::function<bool(peach_node)>& shaderVisible,
    const std::function<bool(peach_node, peach_node)>& descendant,
    const std::function<void(peach_node, peach_node, bool)>& showEffect,
    const std::function<void()>& wake) {
  bool animate = false;
  std::unordered_set<peach_node> requested;
  for (auto it = views_.begin(); it != views_.end();) {
    auto& [node, view] = *it;
    uint32_t width, height;
    const auto canvas = peach_node_canvas_size(core, node, &width, &height);
    if (canvas != PEACH_OK || !view.window || !width || !height) {
      if (view.shader && view.shader->veiled)
        showEffect(node, std::exchange(view.shader->veiled, PEACH_NODE_NONE), false);
    }
    if (canvas == PEACH_E_STALE_HANDLE) {
      setWindow(node, nullptr);
      it = views_.erase(it);
      continue;
    }
    ++it;
    if (canvas != PEACH_OK || !view.window || !width || !height) continue;
    if (view.pending) {
      const auto source = view.pending;
      if (source.GetWidth() == width && source.GetHeight() == height)
        present(node, view.blit.device, source, view.opaque);
      else view.pending = nullptr;
    }
    if (view.clear && view.surfaceDevice) {
      const auto target = drawable(instance_, view, view.surfaceDevice, width, height, false);
      if (!target) continue;
      const auto encoder = view.surfaceDevice.CreateCommandEncoder();
      wgpu::RenderPassColorAttachment color;
      color.view = target.CreateView();
      color.loadOp = wgpu::LoadOp::Clear;
      color.storeOp = wgpu::StoreOp::Store;
      wgpu::RenderPassDescriptor descriptor;
      descriptor.colorAttachmentCount = 1;
      descriptor.colorAttachments = &color;
      encoder.BeginRenderPass(&descriptor).End();
      const auto commands = encoder.Finish();
      view.surfaceDevice.GetQueue().Submit(1, &commands);
      view.surface.Present();
      queued_(node);
      view.clear = false;
    }
    if (!view.shader || view.shader->uniforms.empty()) continue;
    auto& shader = *view.shader;
    if (shader.queued->exchange(false, std::memory_order_acquire)) queued_(node);
    if (!shader.program->content && shader.veiled)
      showEffect(node, std::exchange(shader.veiled, PEACH_NODE_NONE), false);
    auto set = [&](uint32_t offset, float next) {
      auto* bytes = shader.uniforms.data() + offset * sizeof(float);
      if (std::memcmp(bytes, &next, sizeof(float)) == 0) return;
      std::memcpy(bytes, &next, sizeof(float));
      shader.dirty = true;
    };
    if (shader.program->content) {
      std::shared_ptr<CameraFrame> presented;
      peach_node source = PEACH_NODE_NONE;
      peach_value_data value{};
      const bool active = shader.activeValue
          ? peach_value_get(core, shader.activeValue, &value) == PEACH_OK && value.number[0] != 0
          : shader.active;
      if (active && shader.content && shaderVisible(node)) {
        std::lock_guard lock(frameMutex_);
        for (const auto& [candidate, frames] : frames_) {
          if (!descendant(candidate, shader.content)) continue;
          source = candidate;
          presented = frames.latest;
          requested.insert(candidate);
          break;
        }
      }
      if (!shader.presented || source != shader.source || (!presented && shader.cameraFrame)) {
        shader.source = source;
        shader.presented = std::make_shared<std::atomic_bool>(false);
        if (shader.veiled) showEffect(node, std::exchange(shader.veiled, PEACH_NODE_NONE), false);
      }
      shader.dirty |= shader.cameraFrame != presented;
      shader.cameraFrame = std::move(presented);
      if (!shader.cameraFrame) continue;
      if (!shader.veiled && shader.presented->load(std::memory_order_acquire)) {
        shader.veiled = source;
        showEffect(node, source, true);
      }
      peach_rect target{}, content{}, camera{};
      if (!sceneRect(core, node, target) || !sceneRect(core, shader.content, content) ||
          !sceneRect(core, source, camera) ||
          target.width <= 0 || target.height <= 0 || camera.width <= 0 || camera.height <= 0) continue;
      set(8, float((content.x - target.x) / target.width));
      set(9, float((content.y - target.y) / target.height));
      set(10, float(content.width / target.width));
      set(11, float(content.height / target.height));
      uint32_t offset = uint32_t(shader.uniforms.size() / sizeof(float) - 12);
      set(offset++, float((camera.x - target.x) / target.width));
      set(offset++, float((camera.y - target.y) / target.height));
      set(offset++, float(camera.width / target.width));
      set(offset++, float(camera.height / target.height));
      AHardwareBuffer_Desc pixels{};
      AHardwareBuffer_describe(shader.cameraFrame->buffer, &pixels);
      const bool quarterTurn = shader.cameraFrame->rotation % 180 != 0;
      const double fw = quarterTurn ? pixels.height : pixels.width;
      const double fh = quarterTurn ? pixels.width : pixels.height;
      const double scale = std::max(camera.width / fw, camera.height / fh);
      const float x = float(camera.width / (fw * scale)), y = float(camera.height / (fh * scale));
      set(offset++, (1 - x) / 2);
      set(offset++, (1 - y) / 2);
      set(offset++, x);
      set(offset++, y);
      set(offset++, float(shader.cameraFrame->rotation));
      set(offset, float(shader.cameraFrame->mirrored));
    }
    for (const auto& binding : shader.bindings) {
      peach_value_data value{};
      if (peach_value_get(core, binding.value, &value) != PEACH_OK || value.kind != PEACH_VALUE_NUMBER) continue;
      for (uint32_t component = 0; component < binding.components; ++component)
        set(binding.offset + component, float(value.number[component]));
    }
    if (shader.animated) {
      if (std::isnan(shader.started)) shader.started = time;
      set(4, float((time - shader.started) / 1000));
    }
    const bool unchanged = !shader.dirty && shader.width == width && shader.height == height;
    const bool needsRedraw = shader.needsRedraw->load(std::memory_order_relaxed);
    if ((!shader.animated && unchanged && !needsRedraw) || !shaderVisible(node)) continue;
    animate |= shader.animated;
    if (unchanged && !needsRedraw) continue;
    shader.width = width;
    shader.height = height;
    shader.dirty = false;
    shader.needsRedraw->store(false, std::memory_order_relaxed);
    layerRenderer_->submit(node, view.window, shader, wake);
    shader.queued->store(true, std::memory_order_relaxed);
  }
  std::vector<std::shared_ptr<CameraFrame>> dropped;
  {
    std::lock_guard lock(frameMutex_);
    for (auto& [node, source] : frames_) {
      source.requested = requested.contains(node);
      if (!source.requested && source.latest) dropped.push_back(std::move(source.latest));
    }
  }
  return animate;
}

bool GPU::hasShaderFrames() const { return layerRenderer_ && layerRenderer_->hasSubmitted(); }

void GPU::startShaders(double spent, double refresh) { layerRenderer_->start(spent, refresh); }

void GPU::presentShaders() { layerRenderer_->present(); }

void GPU::releaseWindows() {
  clearRipple();
  for (const auto& [node, view] : views_) setWindow(node, nullptr);
  for (const auto& [node, view] : drawnViews_) setDrawnWindow(node, nullptr, 0, 0, {});
}
}
