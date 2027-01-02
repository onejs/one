#pragma once

#include "../peach_core_gpu.h"
#include "../../native/composite/shader_pass.h"

#include <future>

#include <gtk/gtk.h>
#include <webgpu/webgpu_cpp.h>

struct wl_surface;
struct wl_subsurface;
struct wl_subcompositor;
struct wp_viewport;
struct wp_viewporter;

namespace peach::linux_host {

class WaylandGlobals {
 public:
  WaylandGlobals() = default;
  ~WaylandGlobals();
  WaylandGlobals(const WaylandGlobals&) = delete;
  WaylandGlobals& operator=(const WaylandGlobals&) = delete;

  bool open(GdkDisplay* display);
  void close();
  bool decorations() const { return decorations_; }

 private:
  friend class WaylandTarget;
  wl_subcompositor* subcompositor_ = nullptr;
  wp_viewporter* viewporter_ = nullptr;
  std::shared_future<wgpu::Instance> gpu_;
  bool decorations_ = false;
};

class WaylandTarget {
 public:
  WaylandTarget() = default;
  ~WaylandTarget();
  WaylandTarget(const WaylandTarget&) = delete;
  WaylandTarget& operator=(const WaylandTarget&) = delete;

  bool open(GtkWidget* canvas, const WaylandGlobals& globals, const WaylandTarget* shared = nullptr);
  bool attach(peach_core* core, peach_surface surface) const;
  // `margin` is the room the surface has on each side of the canvas
  bool resize(GtkWidget* canvas, int width, int height, double scale, int margin = 0);
  peach_status present(peach_core* core, peach_surface surface, double time, uint32_t content = 0,
                       bool reducedMotion = false);
  void skinRipple(peach_core* core, peach_surface surface, const char* source, double duration);
  bool rippling() const { return rippleFrame_ != nullptr; }
  bool hasPresented() const { return shown_; }
  void close();
  void unmap();
  bool opened() const { return surface_ != nullptr; }
  const wgpu::Device& device() const { return device_; }
  wgpu::TextureFormat format() const { return format_; }

 private:
  void drawRipple(const wgpu::Texture& target, double elapsed);
  wl_surface* child_ = nullptr;
  wl_subsurface* subsurface_ = nullptr;
  wp_viewport* viewport_ = nullptr;
  wgpu::Instance instance_;
  wgpu::Surface surface_;
  wgpu::Device device_;
  wgpu::TextureFormat format_ = wgpu::TextureFormat::Undefined;
  wgpu::CompositeAlphaMode alpha_ = wgpu::CompositeAlphaMode::Auto;
  wgpu::CompositeAlphaMode popupAlpha_ = wgpu::CompositeAlphaMode::Auto;
  wgpu::TextureUsage usage_ = wgpu::TextureUsage::None;
  uint32_t width_ = 0, height_ = 0;
  // the configured swapchain holds a composed frame
  bool shown_ = false;
  double composedAt_ = 0, rippleStart_ = 0, rippleDuration_ = 0;
  wgpu::Texture rippleFrame_;
  gpu::ShaderPass ripplePass_;
};

}  // namespace peach::linux_host
