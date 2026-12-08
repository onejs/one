#pragma once

#include <webgpu/webgpu_cpp.h>

namespace peach::gpu {

struct TexturePass {
  wgpu::Device device;
  wgpu::RenderPipeline pipeline;
  wgpu::TextureFormat format = wgpu::TextureFormat::Undefined;

  void encode(const wgpu::Device& source, const wgpu::Texture& texture,
              const wgpu::Texture& target, const wgpu::CommandEncoder& encoder) {
    if (device.Get() != source.Get() || format != target.GetFormat()) {
      device = source;
      format = target.GetFormat();
      wgpu::ShaderSourceWGSL wgsl;
      wgsl.code = R"(
@group(0) @binding(0) var source: texture_2d<f32>;
@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
  return vec4f(p[i], 0, 1);
}
@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f {
  return textureLoad(source, vec2i(p.xy), 0);
}
)";
      wgpu::ShaderModuleDescriptor shader;
      shader.nextInChain = &wgsl;
      const auto module = device.CreateShaderModule(&shader);
      wgpu::ColorTargetState output;
      output.format = format;
      wgpu::FragmentState fragment;
      fragment.module = module;
      fragment.entryPoint = "fs";
      fragment.targetCount = 1;
      fragment.targets = &output;
      wgpu::RenderPipelineDescriptor descriptor;
      descriptor.vertex.module = module;
      descriptor.vertex.entryPoint = "vs";
      descriptor.fragment = &fragment;
      pipeline = device.CreateRenderPipeline(&descriptor);
    }
    wgpu::BindGroupEntry entry;
    entry.binding = 0;
    entry.textureView = texture.CreateView();
    wgpu::BindGroupDescriptor bindings;
    bindings.layout = pipeline.GetBindGroupLayout(0);
    bindings.entryCount = 1;
    bindings.entries = &entry;
    wgpu::RenderPassColorAttachment color;
    color.view = target.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    wgpu::RenderPassDescriptor descriptor;
    descriptor.colorAttachmentCount = 1;
    descriptor.colorAttachments = &color;
    auto pass = encoder.BeginRenderPass(&descriptor);
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, device.CreateBindGroup(&bindings));
    pass.Draw(3);
    pass.End();
  }
};
}  // namespace peach::gpu
