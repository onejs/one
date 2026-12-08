#pragma once

#include <cmath>
#include <cstdio>
#include <utility>
#include <webgpu/webgpu_cpp.h>

namespace peach::gpu {

inline bool shaderUniformSize(double size) {
  return size >= 32 && size <= 65536 && std::fmod(size, 16) == 0;
}

struct ShaderPass {
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroupLayout layout;
  wgpu::Buffer uniforms;
  wgpu::BindGroup uniformBindGroup;
  bool ready = false;
  bool dirty = false;
  bool composites = false;
  bool liveContent = false;

  void configureWithPipeline(const wgpu::Device& device, wgpu::RenderPipeline compiledPipeline,
                             wgpu::BindGroupLayout compiledLayout, size_t size, bool backdrop,
                             bool composite = false, bool live = false) {
    ready = dirty = false;
    composites = composite;
    liveContent = live;
    pipeline = std::move(compiledPipeline);
    layout = std::move(compiledLayout);
    uniformBindGroup = nullptr;
    if (!pipeline) return;
    wgpu::BufferDescriptor buffer;
    buffer.size = size;
    buffer.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    uniforms = device.CreateBuffer(&buffer);
    if (!backdrop && layout && uniforms) {
      wgpu::BindGroupEntry entry;
      entry.binding = 0;
      entry.buffer = uniforms;
      wgpu::BindGroupDescriptor bindings;
      bindings.layout = layout;
      bindings.entryCount = 1;
      bindings.entries = &entry;
      uniformBindGroup = device.CreateBindGroup(&bindings);
    }
  }

  void configure(const wgpu::Device& device, const char* code, bool backdrop, size_t size,
                 wgpu::TextureFormat format, bool composite = false,
                 const wgpu::Instance& compilerInstance = nullptr, bool live = false,
                 const wgpu::ChainedStruct* externalSamplerBinding = nullptr) {
    ready = dirty = false;
    composites = composite;
    uniformBindGroup = nullptr;
    wgpu::ShaderSourceWGSL wgsl;
    wgsl.code = code;
    wgpu::ShaderModuleDescriptor shader;
    shader.nextInChain = &wgsl;
    const auto module = device.CreateShaderModule(&shader);
    wgpu::BindGroupLayoutEntry entries[5];
    entries[0].binding = 0;
    entries[0].visibility = wgpu::ShaderStage::Fragment;
    entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    entries[0].buffer.minBindingSize = size;
    entries[1].binding = 1;
    entries[1].visibility = wgpu::ShaderStage::Fragment;
    entries[1].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
    entries[1].texture.viewDimension = wgpu::TextureViewDimension::e2D;
    for (uint32_t binding = 2; binding < 5; ++binding) {
      entries[binding] = entries[1];
      entries[binding].binding = binding;
    }
    if (externalSamplerBinding) {
      entries[2] = {};
      entries[2].binding = 2;
      entries[2].visibility = wgpu::ShaderStage::Fragment;
      entries[2].nextInChain = externalSamplerBinding;
    }
    wgpu::BindGroupLayoutDescriptor bindingLayout;
    bindingLayout.entryCount = externalSamplerBinding ? 3 : live ? 5 : backdrop ? 2 : 1;
    bindingLayout.entries = entries;
    layout = device.CreateBindGroupLayout(&bindingLayout);
    wgpu::PipelineLayoutDescriptor pipelineLayout;
    pipelineLayout.bindGroupLayoutCount = 1;
    pipelineLayout.bindGroupLayouts = &layout;
    wgpu::ColorTargetState color;
    color.format = format;
    wgpu::BlendState blend;
    blend.color.srcFactor = blend.alpha.srcFactor = wgpu::BlendFactor::One;
    blend.color.dstFactor = blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
    if (composites) color.blend = &blend;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "oneFragment";
    fragment.targetCount = 1;
    fragment.targets = &color;
    wgpu::RenderPipelineDescriptor descriptor;
    descriptor.layout = device.CreatePipelineLayout(&pipelineLayout);
    descriptor.vertex.module = module;
    descriptor.vertex.entryPoint = "oneVertex";
    descriptor.fragment = &fragment;
#ifndef __EMSCRIPTEN__
    if (compilerInstance) {
      pipeline = nullptr;
      compilerInstance.WaitAny(device.CreateRenderPipelineAsync(&descriptor, wgpu::CallbackMode::WaitAnyOnly,
          [&](wgpu::CreatePipelineAsyncStatus status, wgpu::RenderPipeline compiled, wgpu::StringView message) {
            if (status == wgpu::CreatePipelineAsyncStatus::Success) pipeline = std::move(compiled);
            else std::fprintf(stderr, "shader pipeline: %.*s\n", int(message.length), message.data);
          }), UINT64_MAX);
      if (!pipeline) return;
    } else
#endif
    {
      pipeline = device.CreateRenderPipeline(&descriptor);
    }
    configureWithPipeline(device, std::move(pipeline), std::move(layout), size, backdrop, composite, live);
  }

  void write(const wgpu::Device& device, const void* data, size_t size) {
    if (size != uniforms.GetSize()) return;
    device.GetQueue().WriteBuffer(uniforms, 0, data, size);
    ready = dirty = true;
  }

  void render(const wgpu::Device& device, const wgpu::Texture& target,
              const wgpu::TextureView& backdrop = nullptr, const wgpu::TextureView& luma = nullptr,
              const wgpu::TextureView& chroma = nullptr, const wgpu::TextureView& overlay = nullptr) {
    wgpu::BindGroup group = !backdrop && uniformBindGroup ? uniformBindGroup : nullptr;
    if (!group) {
      wgpu::BindGroupEntry entries[5];
      entries[0].binding = 0;
      entries[0].buffer = uniforms;
      if (backdrop) {
        entries[1].binding = 1;
        entries[1].textureView = backdrop;
      }
      if (liveContent) {
        entries[2].binding = 2;
        entries[2].textureView = luma ? luma : backdrop;
        entries[3].binding = 3;
        entries[3].textureView = chroma ? chroma : backdrop;
        entries[4].binding = 4;
        entries[4].textureView = overlay ? overlay : backdrop;
      }
      wgpu::BindGroupDescriptor bindings;
      bindings.layout = layout;
      bindings.entryCount = liveContent ? 5 : backdrop ? 2 : 1;
      bindings.entries = entries;
      group = device.CreateBindGroup(&bindings);
    }
    const auto encoder = device.CreateCommandEncoder();
    wgpu::RenderPassColorAttachment color;
    color.view = target.CreateView();
    color.loadOp = composites ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    wgpu::RenderPassDescriptor descriptor;
    descriptor.colorAttachmentCount = 1;
    descriptor.colorAttachments = &color;
    auto pass = encoder.BeginRenderPass(&descriptor);
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, group);
    pass.Draw(3);
    pass.End();
    const auto commands = encoder.Finish();
    device.GetQueue().Submit(1, &commands);
    dirty = false;
  }
};
}  // namespace peach::gpu
