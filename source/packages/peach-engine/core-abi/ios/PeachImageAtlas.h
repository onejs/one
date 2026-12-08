#pragma once

#include <CoreGraphics/CoreGraphics.h>
#include "include/core/SkRect.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>
#if PEACH_NATIVE_WEBGPU
#include <webgpu/webgpu_cpp.h>
#endif

struct PeachImageBatch {
  static constexpr uint32_t maxSprites = 16384;

  struct Sprite {
    CGImageRef pixels;
    std::array<float, 4> basis;
    float x, y, opacity;
  };
  std::vector<Sprite> sprites;
  SkIRect pixels;
  SkRect clip;
};

#if PEACH_NATIVE_WEBGPU
class PeachImageAtlas {
  static constexpr uint32_t side = 2048;
  using Vec4 = std::array<float, 4>;
  struct Draw {
    Vec4 basis, place, uv;
  };
  struct Tile {
    uint32_t x, y, width, height;
  };
  wgpu::Texture atlas;
  wgpu::Buffer instances, viewport;
  wgpu::RenderPipeline pipeline;
  std::shared_ptr<wgpu::RenderPipeline> pendingPipeline;
  wgpu::BindGroup bindings;
  std::unordered_map<CGImageRef, Tile> tiles;
  std::vector<Draw> draws;
  std::vector<CGImageRef> pending;
  std::vector<uint8_t> upload;
  uint32_t left = 0, top = 0, rowHeight = 0;

  void requestPipeline(const wgpu::Device& device) {
    wgpu::ShaderSourceWGSL wgsl;
    wgsl.code = R"(
      struct Instance { basis: vec4f, place: vec4f, uv: vec4f }
      struct Vertex {
        @builtin(position) position: vec4f,
        @location(0) uv: vec2f,
        @location(1) @interpolate(flat) opacity: f32,
      }
      @group(0) @binding(0) var atlas: texture_2d<f32>;
      @group(0) @binding(1) var linear: sampler;
      @group(0) @binding(2) var<storage, read> instances: array<Instance>;
      @group(0) @binding(3) var<uniform> viewport: vec4f;
      @vertex fn vs(@builtin(vertex_index) index: u32, @builtin(instance_index) instance: u32) -> Vertex {
        let corners = array<vec2f, 6>(vec2f(0, 0), vec2f(1, 0), vec2f(1, 1),
                                     vec2f(0, 0), vec2f(1, 1), vec2f(0, 1));
        let corner = corners[index];
        let draw = instances[instance];
        let xy = draw.place.xy + draw.basis.xy * corner.x + draw.basis.zw * corner.y;
        let ndc = xy / viewport.xy * vec2f(2, -2) + vec2f(-1, 1);
        return Vertex(vec4f(ndc, 0, 1), mix(draw.uv.xy, draw.uv.zw, corner), draw.place.z);
      }
      @fragment fn fs(in: Vertex) -> @location(0) vec4f {
        return textureSample(atlas, linear, in.uv) * in.opacity;
      }
    )";
    wgpu::ShaderModuleDescriptor shader;
    shader.nextInChain = &wgsl;
    auto module = device.CreateShaderModule(&shader);
    wgpu::BlendState blend;
    blend.color = blend.alpha = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One,
                                  wgpu::BlendFactor::OneMinusSrcAlpha};
    wgpu::ColorTargetState color;
    color.format = wgpu::TextureFormat::BGRA8Unorm;
    color.blend = &blend;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fs";
    fragment.targetCount = 1;
    fragment.targets = &color;
    wgpu::RenderPipelineDescriptor render;
    render.vertex.module = module;
    render.vertex.entryPoint = "vs";
    render.fragment = &fragment;
    pendingPipeline = std::make_shared<wgpu::RenderPipeline>();
    device.CreateRenderPipelineAsync(&render, wgpu::CallbackMode::AllowProcessEvents,
        [pending = pendingPipeline](wgpu::CreatePipelineAsyncStatus status, wgpu::RenderPipeline result,
                                    wgpu::StringView) {
      if (status == wgpu::CreatePipelineAsyncStatus::Success) *pending = std::move(result);
    });
  }

  void initializeBindings(const wgpu::Device& device) {
    wgpu::TextureDescriptor texture;
    texture.format = wgpu::TextureFormat::RGBA8Unorm;
    texture.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
    texture.size = {side, side, 1};
    atlas = device.CreateTexture(&texture);
    wgpu::BufferDescriptor buffer;
    buffer.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
    buffer.size = PeachImageBatch::maxSprites * sizeof(Draw);
    instances = device.CreateBuffer(&buffer);
    buffer.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    buffer.size = sizeof(Vec4);
    viewport = device.CreateBuffer(&buffer);
    wgpu::SamplerDescriptor sampling;
    sampling.minFilter = sampling.magFilter = wgpu::FilterMode::Linear;
    wgpu::BindGroupEntry entries[4];
    entries[0].binding = 0;
    entries[0].textureView = atlas.CreateView();
    entries[1].binding = 1;
    entries[1].sampler = device.CreateSampler(&sampling);
    entries[2].binding = 2;
    entries[2].buffer = instances;
    entries[2].size = PeachImageBatch::maxSprites * sizeof(Draw);
    entries[3].binding = 3;
    entries[3].buffer = viewport;
    entries[3].size = sizeof(Vec4);
    wgpu::BindGroupDescriptor group;
    group.layout = pipeline.GetBindGroupLayout(0);
    group.entryCount = 4;
    group.entries = entries;
    bindings = device.CreateBindGroup(&group);
  }

  const Tile* tile(CGImageRef image) {
    if (const auto existing = tiles.find(image); existing != tiles.end()) return &existing->second;
    const uint32_t width = CGImageGetWidth(image), height = CGImageGetHeight(image);
    if (!width || !height || width + 2 > side || height + 2 > side) return nullptr;
    if (left + width + 2 > side) {
      left = 0;
      top += rowHeight;
      rowHeight = 0;
    }
    if (top + height + 2 > side) return nullptr;
    const Tile value{left, top, width, height};
    CFRetain(image);
    pending.push_back(image);
    left += width + 2;
    rowHeight = std::max(rowHeight, height + 2);
    return &tiles.emplace(image, value).first->second;
  }

  bool uploadTile(const wgpu::Queue& queue, CGImageRef image, const Tile& tile) {
    const auto [x, y, width, height] = tile;
    const auto stride = 4 * (width + 2);
    upload.resize(stride * (height + 2));
    auto* data = upload.data() + stride + 4;
    CGColorSpaceRef color = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    const CGBitmapInfo format = kCGImageAlphaPremultipliedLast | CGBitmapInfo(kCGBitmapByteOrder32Big);
    CGContextRef context = CGBitmapContextCreate(data, width, height, 8, stride, color, format);
    CGColorSpaceRelease(color);
    if (!context) return false;
    CGContextSetBlendMode(context, kCGBlendModeCopy);
    CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
    CGContextRelease(context);
    for (uint32_t y = 0; y < height; ++y) {
      auto* row = upload.data() + (y + 1) * stride;
      std::memcpy(row, row + 4, 4);
      std::memcpy(row + stride - 4, row + stride - 8, 4);
    }
    std::memcpy(upload.data(), upload.data() + stride, stride);
    std::memcpy(upload.data() + (height + 1) * stride, upload.data() + height * stride, stride);
    wgpu::TexelCopyTextureInfo target;
    target.texture = atlas;
    target.origin = {x, y, 0};
    wgpu::TexelCopyBufferLayout layout;
    layout.bytesPerRow = stride;
    layout.rowsPerImage = height + 2;
    const wgpu::Extent3D extent{width + 2, height + 2, 1};
    queue.WriteTexture(&target, upload.data(), upload.size(), &layout, &extent);
    return true;
  }

  void clearTiles() {
    for (const auto& [image, _] : tiles) CFRelease(image);
    tiles.clear();
    left = top = rowHeight = 0;
  }

  bool prepare(const PeachImageBatch& batch) {
    draws.clear();
    draws.reserve(batch.sprites.size());
    pending.clear();
    for (const auto& sprite : batch.sprites) {
      const auto* entry = tile(sprite.pixels);
      if (!entry) return false;
      const auto [x, y, width, height] = *entry;
      draws.push_back({sprite.basis, {sprite.x, sprite.y, sprite.opacity, 0},
          {float(x + 1) / side, float(y + 1) / side,
           float(x + width + 1) / side, float(y + height + 1) / side}});
    }
    return true;
  }

 public:
  ~PeachImageAtlas() { clearTiles(); }
  bool ready(const wgpu::Instance& instance, const wgpu::Device& device) {
    if (!pipeline) {
      if (!pendingPipeline) requestPipeline(device);
      instance.ProcessEvents();
      if (!*pendingPipeline) return false;
      pipeline = std::move(*pendingPipeline);
      pendingPipeline.reset();
      initializeBindings(device);
    }
    return atlas && instances && viewport && bindings;
  }

  bool draw(const wgpu::Device& device, const wgpu::Texture& target, const PeachImageBatch& batch) {
    if (batch.sprites.empty() || batch.sprites.size() > PeachImageBatch::maxSprites) return false;
    if (!prepare(batch)) {
      clearTiles();
      if (!prepare(batch)) {
        clearTiles();
        return false;
      }
    }
    const auto queue = device.GetQueue();
    for (auto image : pending) {
      if (!uploadTile(queue, image, tiles.at(image))) {
        clearTiles();
        return false;
      }
    }
    const Vec4 size{float(batch.pixels.width()), float(batch.pixels.height()), 0, 0};
    queue.WriteBuffer(viewport, 0, size.data(), sizeof size);
    queue.WriteBuffer(instances, 0, draws.data(), draws.size() * sizeof(Draw));
    const auto encoder = device.CreateCommandEncoder();
    wgpu::RenderPassColorAttachment color;
    color.view = target.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {0, 0, 0, 0};
    wgpu::RenderPassDescriptor descriptor;
    descriptor.colorAttachmentCount = 1;
    descriptor.colorAttachments = &color;
    auto pass = encoder.BeginRenderPass(&descriptor);
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, bindings);
    const auto clip = batch.clip.roundOut();
    pass.SetScissorRect(clip.x(), clip.y(), clip.width(), clip.height());
    pass.Draw(6, draws.size());
    pass.End();
    const auto commands = encoder.Finish();
    queue.Submit(1, &commands);
    return true;
  }
};
#endif
