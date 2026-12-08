#pragma once

#import <QuartzCore/CAMetalLayer.h>
#include "../gpu/TexturePass.h"

namespace peach::apple {

struct CanvasSurface {
  wgpu::Surface surface;
  wgpu::Device device;
  gpu::TexturePass blit;
  uint32_t width = 0, height = 0;

  bool encode(CAMetalLayer* layer, const wgpu::Device& source, const wgpu::Texture& texture,
              bool opaque, const wgpu::CommandEncoder& encoder) {
    if (device.Get() != source.Get()) {
      device = source;
      width = 0;
    }
    const auto w = texture.GetWidth(), h = texture.GetHeight();
    if (width != w || height != h || layer.opaque != opaque) {
      wgpu::SurfaceConfiguration configuration;
      configuration.device = device;
      configuration.format = wgpu::TextureFormat::BGRA8Unorm;
      configuration.usage = wgpu::TextureUsage::RenderAttachment;
      configuration.width = w;
      configuration.height = h;
      configuration.presentMode = wgpu::PresentMode::Fifo;
      configuration.alphaMode = opaque
          ? wgpu::CompositeAlphaMode::Opaque : wgpu::CompositeAlphaMode::Premultiplied;
      layer.opaque = opaque;
      surface.Configure(&configuration);
      width = w;
      height = h;
    }
    wgpu::SurfaceTexture drawable;
    surface.GetCurrentTexture(&drawable);
    if (drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
        drawable.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) return false;
    blit.encode(source, texture, drawable.texture, encoder);
    return true;
  }

  bool present(CAMetalLayer* layer, const wgpu::Device& source, const wgpu::Texture& texture, bool opaque) {
    held = nullptr;
    const auto encoder = source.CreateCommandEncoder();
    if (!encode(layer, source, texture, opaque, encoder)) return false;
    const auto commands = encoder.Finish();
    source.GetQueue().Submit(1, &commands);
    return surface.Present() == wgpu::Status::Success;
  }

  // a layer the window server does not composite never returns its drawables, so asking it for one
  // stalls the frame; the frame is kept here instead and presented once the layer can be seen.
  void hold(const wgpu::Device& source, const wgpu::Texture& texture, bool opaque) {
    const auto w = texture.GetWidth(), h = texture.GetHeight();
    if (!retained || retainedDevice.Get() != source.Get() || retained.GetWidth() != w || retained.GetHeight() != h) {
      wgpu::TextureDescriptor descriptor;
      descriptor.size = {w, h, 1};
      descriptor.format = wgpu::TextureFormat::BGRA8Unorm;
      descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
      retained = source.CreateTexture(&descriptor);
      retainedDevice = source;
    }
    const auto encoder = source.CreateCommandEncoder();
    blit.encode(source, texture, retained, encoder);
    const auto commands = encoder.Finish();
    source.GetQueue().Submit(1, &commands);
    held = retained;
    heldOpaque = opaque;
  }

  bool presentHeld(CAMetalLayer* layer) {
    const auto texture = held;
    return present(layer, retainedDevice, texture, heldOpaque);
  }

  wgpu::Texture held;

 private:
  wgpu::Texture retained;
  wgpu::Device retainedDevice;
  bool heldOpaque = false;
};
}  // namespace peach::apple
