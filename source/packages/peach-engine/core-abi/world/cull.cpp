#include "cull.h"

#include <cmath>

namespace peach::world {
namespace {
struct Frame {
  std::array<std::array<float, 4>, 6> planes;
  float alpha;
  float mirrorHeight;
  uint32_t count;
  uint32_t capacity;
  uint32_t pass;
  uint32_t layers;
  uint32_t padding[2]{};
};
static_assert(sizeof(Frame) == 128);
static_assert(sizeof(Candidate) == 28);
static_assert(sizeof(IndirectDraw) == 20);

std::array<float, 4> plane(const Matrix& vp, int axis, float side, bool clipDepth = false) {
  std::array<float, 4> out;
  for (size_t i = 0; i < 4; ++i) {
    const auto row = i * 4;
    out[i] = (clipDepth ? 0 : vp[row + 3]) + side * vp[row + axis];
  }
  const float len = std::hypot(out[0], out[1], out[2]);
  if (len > 0) for (auto& value : out) value /= len;
  return out;
}

wgpu::Buffer makeBuffer(const wgpu::Device& device, wgpu::BufferUsage usage, uint64_t size) {
  wgpu::BufferDescriptor descriptor;
  descriptor.usage = usage;
  descriptor.size = size;
  return device.CreateBuffer(&descriptor);
}
}

Culler::Culler(const wgpu::Device& device, wgpu::StringView shader) : device_(device) {
  wgpu::ShaderSourceWGSL source;
  source.code = shader;
  wgpu::ShaderModuleDescriptor module;
  module.nextInChain = &source;
  wgpu::ComputePipelineDescriptor pipeline;
  pipeline.label = "world instance interpolation and visibility";
  pipeline.compute.module = device_.CreateShaderModule(&module);
  pipeline.compute.entryPoint = "cull";
  pipeline_ = device_.CreateComputePipeline(&pipeline);
}

void Culler::resize(uint32_t capacity, uint32_t batches, const wgpu::Buffer& current,
    const wgpu::Buffer& previous) {
  capacity_ = capacity;
  const auto storage = wgpu::BufferUsage::Storage;
  const auto upload = wgpu::BufferUsage::CopyDst;
  candidates_ = makeBuffer(device_, storage | upload, uint64_t(capacity) * sizeof(Candidate));
  order_ = makeBuffer(device_, storage | upload, uint64_t(capacity) * sizeof(uint32_t));
  transforms_ = makeBuffer(device_, storage | wgpu::BufferUsage::CopySrc, uint64_t(capacity) * 12 * sizeof(float));
  for (auto& view : views_) {
    view.frame = makeBuffer(device_, wgpu::BufferUsage::Uniform | upload, sizeof(Frame));
    view.instances = makeBuffer(device_, storage, uint64_t(capacity) * sizeof(uint32_t));
    view.draws = makeBuffer(device_, storage | upload | wgpu::BufferUsage::Indirect,
        uint64_t(batches) * sizeof(IndirectDraw));
    const wgpu::Buffer buffers[] = {view.frame, candidates_, current, previous,
        transforms_, view.instances, view.draws, order_};
    std::array<wgpu::BindGroupEntry, std::size(buffers)> entries;
    for (size_t i = 0; i < entries.size(); ++i) {
      entries[i].binding = uint32_t(i);
      entries[i].buffer = buffers[i];
    }
    wgpu::BindGroupDescriptor group;
    group.layout = pipeline_.GetBindGroupLayout(0);
    group.entryCount = entries.size();
    group.entries = entries.data();
    view.group = device_.CreateBindGroup(&group);
  }
}

void Culler::upload(std::span<const Candidate> candidates) {
  count_ = uint32_t(candidates.size());
  if (count_) device_.GetQueue().WriteBuffer(candidates_, 0, candidates.data(), candidates.size_bytes());
}

void Culler::order(std::span<const uint32_t> indices) {
  if (!indices.empty()) device_.GetQueue().WriteBuffer(order_, 0, indices.data(), indices.size_bytes());
}

void Culler::beginFrame(RenderPass pass, const Matrix& vp, std::span<const IndirectDraw> draws,
    float alpha, float mirrorHeight, uint32_t layers) {
  auto& view = views_[size_t(pass)];
  if (!count_ || draws.empty()) return;
  const Frame frame{{plane(vp, 0, 1), plane(vp, 0, -1), plane(vp, 1, 1), plane(vp, 1, -1),
      plane(vp, 2, 1, true), plane(vp, 2, -1)}, alpha, mirrorHeight, count_, capacity_, uint32_t(pass), layers};
  const auto queue = device_.GetQueue();
  queue.WriteBuffer(view.frame, 0, &frame, sizeof(frame));
  queue.WriteBuffer(view.draws, 0, draws.data(), draws.size_bytes());
  view.active = true;
}

void Culler::encode(const wgpu::CommandEncoder& encoder) {
  if (!count_) return;
  const auto compute = encoder.BeginComputePass();
  compute.SetPipeline(pipeline_);
  for (auto& view : views_) {
    if (!view.active) continue;
    compute.SetBindGroup(0, view.group);
    compute.DispatchWorkgroups((count_ + 63) / 64);
    view.active = false;
  }
  compute.End();
}

}
