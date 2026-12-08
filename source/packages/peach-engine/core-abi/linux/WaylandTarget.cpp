#include "WaylandTarget.h"
#include "viewporter-client-protocol.h"
#include "../gpu/dawn_disk_cache.h"
#include "../gpu/dawn_init.h"
#include "../gpu/gpu_surface.h"

#include <gdk/wayland/gdkwayland.h>
#include <wayland-client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>

namespace peach::linux_host {
namespace {

void report(wgpu::StringView message) {
  std::fprintf(stderr, "Vulkan: %.*s\n", int(message.length), message.data);
}

}  // namespace

WaylandGlobals::~WaylandGlobals() { close(); }

void WaylandGlobals::close() {
  if (viewporter_) wp_viewporter_destroy(viewporter_);
  if (subcompositor_) wl_subcompositor_destroy(subcompositor_);
  viewporter_ = nullptr;
  subcompositor_ = nullptr;
  decorations_ = false;
  gpu_ = {};
}

bool WaylandGlobals::open(GdkDisplay* gdkDisplay) {
  if (!GDK_IS_WAYLAND_DISPLAY(gdkDisplay)) return false;
  auto* display = gdk_wayland_display_get_wl_display(gdkDisplay);
  auto* queue = wl_display_create_queue(display);
  if (!queue) return false;
  auto* registry = wl_display_get_registry(display);
  wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(registry), queue);
  static const wl_registry_listener listener = {
      [](void* self, wl_registry* registry, uint32_t name, const char* interface, uint32_t) {
        auto& globals = *static_cast<WaylandGlobals*>(self);
        if (!std::strcmp(interface, wl_subcompositor_interface.name))
          globals.subcompositor_ = static_cast<wl_subcompositor*>(
              wl_registry_bind(registry, name, &wl_subcompositor_interface, 1));
        if (!std::strcmp(interface, wp_viewporter_interface.name))
          globals.viewporter_ = static_cast<wp_viewporter*>(
              wl_registry_bind(registry, name, &wp_viewporter_interface, 1));
        if (!std::strcmp(interface, "zxdg_decoration_manager_v1")) globals.decorations_ = true;
      },
      [](void*, wl_registry*, uint32_t) {},
  };
  wl_registry_add_listener(registry, &listener, this);
  // gdk can have a prepared read while the bun event loop is running.
  const bool ok = wl_display_roundtrip_queue(display, queue) >= 0;
  wl_registry_destroy(registry);
  if (viewporter_) wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(viewporter_), nullptr);
  if (subcompositor_) wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(subcompositor_), nullptr);
  wl_event_queue_destroy(queue);
  if (!ok || !subcompositor_ || !viewporter_) return false;
  // discover vulkan while gtk maps the window. the target picks a presentable adapter.
  gpu_ = std::async(std::launch::async, [] {
    auto instance = peach::gpu::createTimedWaitInstance();
    if (instance) {
      wgpu::RequestAdapterOptions options;
      options.backendType = wgpu::BackendType::Vulkan;
      peach::gpu::requestAdapterSync(instance, options);
    }
    return instance;
  });
  return true;
}

WaylandTarget::~WaylandTarget() { close(); }

bool WaylandTarget::open(GtkWidget* canvas, const WaylandGlobals& globals, const WaylandTarget* shared) {
  auto* native = gtk_widget_get_native(canvas);
  auto* parent = native ? gtk_native_get_surface(native) : nullptr;
  if (!parent || !GDK_IS_WAYLAND_SURFACE(parent)) return false;
  auto* gdkDisplay = gdk_surface_get_display(parent);
  auto* display = gdk_wayland_display_get_wl_display(gdkDisplay);
  auto* compositor = gdk_wayland_display_get_wl_compositor(gdkDisplay);

  child_ = wl_compositor_create_surface(compositor);
  auto* parentSurface = gdk_wayland_surface_get_wl_surface(parent);
  subsurface_ = wl_subcompositor_get_subsurface(globals.subcompositor_, child_, parentSurface);
  if (shared) wl_subsurface_place_above(subsurface_, parentSurface);
  else wl_subsurface_place_below(subsurface_, parentSurface);
  viewport_ = wp_viewporter_get_viewport(globals.viewporter_, child_);
  auto* input = wl_compositor_create_region(compositor);
  wl_surface_set_input_region(child_, input);
  wl_region_destroy(input);
  wl_subsurface_set_desync(subsurface_);

  if (shared) {
    instance_ = shared->instance_;
  } else if (!instance_) {
    instance_ = globals.gpu_.get();
  }
  if (!instance_) return false;

  wgpu::SurfaceSourceWaylandSurface source;
  source.display = display;
  source.surface = child_;
  wgpu::SurfaceDescriptor descriptor;
  descriptor.nextInChain = &source;
  surface_ = instance_.CreateSurface(&descriptor);
  if (!surface_) return false;

  if (shared) {
    device_ = shared->device_;
    format_ = shared->format_;
    alpha_ = shared->popupAlpha_;
    usage_ = shared->usage_;
    return true;
  }

  if (device_) return true;

  wgpu::RequestAdapterOptions options;
  options.backendType = wgpu::BackendType::Vulkan;
  options.compatibleSurface = surface_;
  std::string adapterError;
  wgpu::Adapter adapter = peach::gpu::requestAdapterSync(instance_, options, &adapterError);
  if (!adapter) {
    if (!adapterError.empty()) report({adapterError.data(), adapterError.size()});
    return false;
  }

  wgpu::SurfaceCapabilities capabilities;
  if (surface_.GetCapabilities(adapter, &capabilities) != wgpu::Status::Success) return false;
  const std::span formats(capabilities.formats, capabilities.formatCount);
  for (auto format : {wgpu::TextureFormat::BGRA8Unorm, wgpu::TextureFormat::RGBA8Unorm}) {
    if (std::ranges::find(formats, format) == formats.end()) continue;
    format_ = format;
    break;
  }
  if (format_ == wgpu::TextureFormat::Undefined) return false;
  const std::span alphaModes(capabilities.alphaModes, capabilities.alphaModeCount);
  alpha_ = std::ranges::find(alphaModes, wgpu::CompositeAlphaMode::Opaque) == alphaModes.end()
      ? alphaModes.front() : wgpu::CompositeAlphaMode::Opaque;
  popupAlpha_ = std::ranges::find(alphaModes, wgpu::CompositeAlphaMode::Premultiplied) == alphaModes.end()
      ? alpha_ : wgpu::CompositeAlphaMode::Premultiplied;
  usage_ = capabilities.usages & (wgpu::TextureUsage::RenderAttachment |
      wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc);

  wgpu::DeviceDescriptor deviceDescriptor;
  wgpu::DawnCacheDeviceDescriptor cache;
  static auto* const diskCache = [] {
    const auto* base = g_get_user_cache_dir();
    g_mkdir_with_parents(base, 0700);
    return new gpu::DawnDiskCache(std::string(base) + "/one-dawn");
  }();
  diskCache->connect(cache);
  deviceDescriptor.nextInChain = &cache;
  deviceDescriptor.SetUncapturedErrorCallback(
      [](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message) { report(message); });
  std::string deviceError;
  device_ = peach::gpu::requestDeviceSync(instance_, adapter, deviceDescriptor, &deviceError);
  if (!device_ && !deviceError.empty()) report({deviceError.data(), deviceError.size()});
  return device_ != nullptr;
}

bool WaylandTarget::attach(peach_core* core, peach_surface surface) const {
  return peach_core_gpu::attach(core, surface, device_.Get(), WGPUTextureFormat(format_),
      nullptr, false, true) == PEACH_OK;
}

bool WaylandTarget::resize(GtkWidget* canvas, int width, int height, double scale) {
  if (width <= 0 || height <= 0) return false;
  auto* native = gtk_widget_get_native(canvas);
  const graphene_point_t origin{0, 0};
  graphene_point_t offset;
  if (!gtk_widget_compute_point(canvas, GTK_WIDGET(native), &origin, &offset)) return false;
  double x, y;
  // gtk adds this translation to the widget snapshot when rendering the parent surface.
  gtk_native_get_surface_transform(native, &x, &y);
  wl_subsurface_set_position(subsurface_, std::lround(offset.x + x), std::lround(offset.y + y));
  wp_viewport_set_destination(viewport_, width, height);

  const auto pixelsWide = uint32_t(std::lround(width * scale));
  const auto pixelsHigh = uint32_t(std::lround(height * scale));
  if (pixelsWide != width_ || pixelsHigh != height_) {
    rippleFrame_ = nullptr;
    wgpu::SurfaceConfiguration config;
    config.device = device_;
    config.usage = usage_;
    config.format = format_;
    config.alphaMode = alpha_;
    config.presentMode = wgpu::PresentMode::Fifo;
    config.width = width_ = pixelsWide;
    config.height = height_ = pixelsHigh;
    surface_.Configure(&config);
    shown_ = false;
  }
  return true;
}

void WaylandTarget::skinRipple(peach_core* core, peach_surface surface, const char* source, double duration) {
  if (!shown_ || (rippleFrame_ && !rippleStart_)) return;
  wgpu::TextureDescriptor texture;
  texture.size = {width_, height_, 1};
  texture.format = format_;
  texture.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
      wgpu::TextureUsage::CopySrc;
  auto outgoing = device_.CreateTexture(&texture);
  if (peach_gpu_compose(core, surface, outgoing.Get(), composedAt_) != PEACH_OK) return;
  if (rippleFrame_) drawRipple(outgoing, composedAt_ - rippleStart_);
  rippleFrame_ = std::move(outgoing);
  ripplePass_.configure(device_, source, true, 32, format_, true);
  rippleDuration_ = duration;
  rippleStart_ = 0;
}

void WaylandTarget::drawRipple(const wgpu::Texture& target, double elapsed) {
  const float data[8] = {float(target.GetWidth()), float(target.GetHeight()), 0, 0, float(elapsed / 1000)};
  ripplePass_.write(device_, data, sizeof data);
  ripplePass_.render(device_, target, rippleFrame_.CreateView());
}

peach_status WaylandTarget::present(peach_core* core, peach_surface surface, double time, uint32_t content,
                                   bool reducedMotion) {
  if (!content && shown_ && !rippleFrame_) {
    uint32_t due = 0;
    if (const auto status = peach_gpu_compose_due(core, surface, &due); status != PEACH_OK) return status;
    if (!due) return PEACH_OK;
  }
  wgpu::SurfaceTexture frame;
  surface_.GetCurrentTexture(&frame);
  switch (frame.status) {
    case wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal:
    case wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal: {
      const auto status = content
          ? peach_gpu_content_compose(core, surface, content, frame.texture.Get())
          : peach_gpu_compose(core, surface, frame.texture.Get(), time);
      if (status != PEACH_OK) return status;
      if (!content && rippleFrame_) {
        if (!rippleStart_) rippleStart_ = time;
        const double elapsed = time - rippleStart_;
        if (elapsed < rippleDuration_ && !reducedMotion) drawRipple(frame.texture, elapsed);
        else rippleFrame_ = nullptr;
      }
      surface_.Present();
      if (!content) {
        shown_ = true;
        composedAt_ = time;
      }
      return PEACH_OK;
    }
    case wgpu::SurfaceGetCurrentTextureStatus::Outdated:
      width_ = height_ = 0;
      rippleFrame_ = nullptr;
      return PEACH_OK;
    case wgpu::SurfaceGetCurrentTextureStatus::Timeout:
      return PEACH_OK;
    default:
      return PEACH_E_HOST;
  }
}

void WaylandTarget::close() {
  unmap();
  device_ = nullptr;
  instance_ = nullptr;
}

void WaylandTarget::unmap() {
  rippleFrame_ = nullptr;
  ripplePass_ = {};
  if (surface_ && width_) surface_.Unconfigure();
  surface_ = nullptr;
  if (viewport_) wp_viewport_destroy(viewport_);
  if (subsurface_) wl_subsurface_destroy(subsurface_);
  if (child_) wl_surface_destroy(child_);
  viewport_ = nullptr;
  subsurface_ = nullptr;
  child_ = nullptr;
  width_ = height_ = 0;
  shown_ = false;
}

}  // namespace peach::linux_host
