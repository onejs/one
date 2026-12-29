#include "batches.h"

#include <algorithm>
#include <bit>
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
// published engines and bundles both have this size
static_assert(sizeof(Frame) == 128);
static_assert(size_t(RenderPass::Count) <= std::countr_zero(kMayHide));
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
    const wgpu::Buffer& previous, uint32_t slots) {
  capacity_ = capacity;
  slots = slots_ = std::max({slots, slots_, capacity});
  const auto storage = wgpu::BufferUsage::Storage;
  const auto upload = wgpu::BufferUsage::CopyDst;
  candidates_ = makeBuffer(device_, storage | upload, uint64_t(slots) * sizeof(Candidate));
  order_ = makeBuffer(device_, storage | upload, uint64_t(slots) * sizeof(uint32_t) + sizeof(measure_));
  transforms_ = makeBuffer(device_, storage | wgpu::BufferUsage::CopySrc, uint64_t(capacity) * 12 * sizeof(float));
  for (auto& view : views_) {
    view.frame = makeBuffer(device_, wgpu::BufferUsage::Uniform | upload, sizeof(Frame));
    view.instances = makeBuffer(device_, storage | upload, uint64_t(slots) * sizeof(uint32_t));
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
  direct_.clear();
  count_ = uint32_t(candidates.size());
  if (count_) device_.GetQueue().WriteBuffer(candidates_, 0, candidates.data(), candidates.size_bytes());
}

void Culler::order(std::span<const uint32_t> indices) {
  if (!indices.empty()) device_.GetQueue().WriteBuffer(order_, 0, indices.data(), indices.size_bytes());
}

void Culler::prepareDirect(const Ticks& ticks, const RenderSchema& schema,
    std::span<const Candidate> candidates, float alpha) {
  const auto component = column(*ticks.current, schema.globalTransform, 0)
      ? schema.globalTransform : schema.transform;
  const auto p = column(*ticks.current, component, 0), p0 = column(*ticks.previous, component, 0);
  const auto s = column(*ticks.current, component, 2), s0 = column(*ticks.previous, component, 2);
  direct_.clear();
  entries_.resize(candidates.size());
  for (const auto& item : candidates) {
    if (!item.passes) continue;
    const uint32_t row = item.instance & 0xfffff;
    const float t = item.instance & kFresh ? 1.f : alpha;
    const auto mix = [&](const Column* a, const Column* b, uint32_t axis) {
      return scalar(a, row, axis) * (1.f - t) + scalar(b, row, axis) * t;
    };
    const float scale = std::max({std::abs(mix(s0, s, 0)), std::abs(mix(s0, s, 1)), std::abs(mix(s0, s, 2))});
    direct_.push_back({item, mix(p0, p, 0), mix(p0, p, 1), mix(p0, p, 2),
        item.radius * scale});
  }
}

void Culler::beginFrame(RenderPass pass, const Matrix& vp, std::span<const IndirectDraw> draws,
    float alpha, float mirrorHeight, uint32_t layers) {
  auto& view = views_[size_t(pass)];
  if (!count_ || draws.empty()) return;
  Frame frame{{plane(vp, 0, 1), plane(vp, 0, -1), plane(vp, 1, 1), plane(vp, 1, -1),
      plane(vp, 2, 1, true), plane(vp, 2, -1)}, alpha, mirrorHeight, count_, capacity_, uint32_t(pass), layers};
  const auto queue = device_.GetQueue();
  if (!direct_.empty()) {
    view.counts.assign(draws.size(), 0);
    for (const auto& bound : direct_) {
      const auto& item = bound.item;
      if (!(item.passes & (1u << frame.pass)) || !(item.layers & layers)) continue;
      const float y = pass == RenderPass::Reflection ? 2 * mirrorHeight - bound.y : bound.y;
      if (const uint32_t sizes = item.passes >> kSizeShift) {
        const float reach = measure_[3] < 0 ? -1.f
            : std::hypot(bound.x - measure_[0], bound.y - measure_[1], bound.z - measure_[2]);
        const uint32_t size = sizeStep(std::abs(bound.radius) * measure_[3] / reach), upper = sizes >> 12;
        if (size < (sizes & kAnySize) || (upper != kAnySize && size >= upper)) continue;
      }
      const bool ordered = pass == RenderPass::Main && item.order != UINT32_MAX;
      if (!ordered && bound.radius >= 0 && std::ranges::any_of(frame.planes, [&](const auto& p) {
            return p[0] * bound.x + p[1] * y + p[2] * bound.z + p[3] < -bound.radius;
          })) continue;
      entries_[item.offset + view.counts[item.batch]++] = item.instance & ~kFresh;
    }
    queue.WriteBuffer(view.instances, 0, entries_.data(), entries_.size() * sizeof(uint32_t));
    // keep interpolation on the gpu, with no second writer to the compacted list.
    if (pass != RenderPass::Main) return;
    frame.layers = 0;
  } else {
    queue.WriteBuffer(view.draws, 0, draws.data(), draws.size_bytes());
  }
  queue.WriteBuffer(view.frame, 0, &frame, sizeof(frame));
  view.active = true;
}

void Culler::encode(const wgpu::CommandEncoder& encoder) {
  if (!count_) return;
  device_.GetQueue().WriteBuffer(order_, uint64_t(slots_) * sizeof(uint32_t), measure_.data(), sizeof(measure_));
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
