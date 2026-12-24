#ifndef PEACH_COMPOSITE_WEBGPU_PROCS_H_
#define PEACH_COMPOSITE_WEBGPU_PROCS_H_

#include <webgpu/webgpu.h>

namespace peach_composite {

// frame_program.h's entry points over webgpu.h, so any implementation of the
// header serves (emdawnwebgpu in the browser, dawn natively)
struct WebGpuProcs {
#define PEACH_PROC(name, entry) static constexpr auto name = &entry;
  PEACH_PROC(bindGroupLayoutRelease, wgpuBindGroupLayoutRelease)
  PEACH_PROC(bindGroupRelease, wgpuBindGroupRelease)
  PEACH_PROC(bufferRelease, wgpuBufferRelease)
  PEACH_PROC(commandEncoderBeginRenderPass, wgpuCommandEncoderBeginRenderPass)
  PEACH_PROC(commandEncoderCopyTextureToTexture, wgpuCommandEncoderCopyTextureToTexture)
  PEACH_PROC(textureGetWidth, wgpuTextureGetWidth)
  PEACH_PROC(textureGetHeight, wgpuTextureGetHeight)
  PEACH_PROC(textureGetFormat, wgpuTextureGetFormat)
  PEACH_PROC(textureGetUsage, wgpuTextureGetUsage)
  PEACH_PROC(textureGetSampleCount, wgpuTextureGetSampleCount)
  PEACH_PROC(textureGetDepthOrArrayLayers, wgpuTextureGetDepthOrArrayLayers)
  PEACH_PROC(deviceAddRef, wgpuDeviceAddRef)
  PEACH_PROC(deviceCreateBindGroup, wgpuDeviceCreateBindGroup)
  PEACH_PROC(deviceCreateBindGroupLayout, wgpuDeviceCreateBindGroupLayout)
  PEACH_PROC(deviceCreateBuffer, wgpuDeviceCreateBuffer)
  PEACH_PROC(deviceCreatePipelineLayout, wgpuDeviceCreatePipelineLayout)
  PEACH_PROC(deviceCreateRenderPipeline, wgpuDeviceCreateRenderPipeline)
  PEACH_PROC(deviceCreateRenderPipelineAsync, wgpuDeviceCreateRenderPipelineAsync)
  PEACH_PROC(deviceCreateSampler, wgpuDeviceCreateSampler)
  PEACH_PROC(deviceCreateShaderModule, wgpuDeviceCreateShaderModule)
  PEACH_PROC(deviceCreateTexture, wgpuDeviceCreateTexture)
  PEACH_PROC(deviceGetQueue, wgpuDeviceGetQueue)
  PEACH_PROC(deviceRelease, wgpuDeviceRelease)
  PEACH_PROC(pipelineLayoutRelease, wgpuPipelineLayoutRelease)
  PEACH_PROC(queueRelease, wgpuQueueRelease)
  PEACH_PROC(queueWriteBuffer, wgpuQueueWriteBuffer)
  PEACH_PROC(queueWriteTexture, wgpuQueueWriteTexture)
  PEACH_PROC(renderPassEncoderDraw, wgpuRenderPassEncoderDraw)
  PEACH_PROC(renderPassEncoderEnd, wgpuRenderPassEncoderEnd)
  PEACH_PROC(renderPassEncoderRelease, wgpuRenderPassEncoderRelease)
  PEACH_PROC(renderPassEncoderSetBindGroup, wgpuRenderPassEncoderSetBindGroup)
  PEACH_PROC(renderPassEncoderSetPipeline, wgpuRenderPassEncoderSetPipeline)
  PEACH_PROC(renderPassEncoderSetScissorRect, wgpuRenderPassEncoderSetScissorRect)
  PEACH_PROC(renderPipelineRelease, wgpuRenderPipelineRelease)
  PEACH_PROC(samplerRelease, wgpuSamplerRelease)
  PEACH_PROC(shaderModuleRelease, wgpuShaderModuleRelease)
  PEACH_PROC(textureCreateView, wgpuTextureCreateView)
  PEACH_PROC(textureDestroy, wgpuTextureDestroy)
  PEACH_PROC(textureRelease, wgpuTextureRelease)
  PEACH_PROC(textureViewRelease, wgpuTextureViewRelease)
#undef PEACH_PROC
};

}  // namespace peach_composite

#endif  // PEACH_COMPOSITE_WEBGPU_PROCS_H_
