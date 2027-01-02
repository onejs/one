#include "batches.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace peach::world {
namespace {
struct Frame {
  Frustum planes;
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

Frustum frustum(const Matrix& vp) {
  return {plane(vp, 0, 1), plane(vp, 0, -1), plane(vp, 1, 1), plane(vp, 1, -1),
      plane(vp, 2, 1, true), plane(vp, 2, -1)};
}

void read3(const Column* col, uint32_t row, float out[3]) {
  out[0] = out[1] = out[2] = 0.f;
  if (!col) return;
  const size_t offset = size_t(row) * col->layout.stride;
  if (offset + 12 <= col->bytes.size()) std::memcpy(out, col->bytes.data() + offset, 12);
}

void mix3(const Column* a, const Column* b, uint32_t row, float t, float out[3]) {
  read3(a, row, out);
  if (t == 1.f) return;
  float bv[3];
  read3(b, row, bv);
  const float invT = 1.f - t;
  for (int k = 0; k < 3; ++k) out[k] = bv[k] * invT + out[k] * t;
}
}

[[gnu::noinline]] wgpu::Buffer makeBuffer(const wgpu::Device& device, uint64_t size, wgpu::BufferUsage usage) {
  const wgpu::BufferDescriptor descriptor{.usage = usage, .size = size};
  return device.CreateBuffer(&descriptor);
}

[[gnu::noinline]] wgpu::BindGroup makeBindGroup(const wgpu::Device& device, const wgpu::BindGroupLayout& layout,
    std::span<const wgpu::BindGroupEntry> entries) {
  const wgpu::BindGroupDescriptor desc{.layout = layout, .entryCount = entries.size(), .entries = entries.data()};
  return device.CreateBindGroup(&desc);
}

ShadowReceivers::ShadowReceivers(const Matrix& projection, float margin)
    : planes(frustum(projection)), margin(margin) {}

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

void Culler::resize(uint32_t capacity, uint32_t batches, const wgpu::Buffer& slot0,
    const wgpu::Buffer& slot1, uint32_t slots) {
  capacity_ = capacity;
  slots = slots_ = std::max({slots, slots_, capacity});
  const auto storage = wgpu::BufferUsage::Storage;
  const auto upload = wgpu::BufferUsage::CopyDst;
  candidates_ = makeBuffer(device_, uint64_t(slots) * sizeof(Candidate), storage | upload);
  order_ = makeBuffer(device_, uint64_t(slots) * sizeof(uint32_t) + sizeof(measure_), storage | upload);
  transforms_ = makeBuffer(device_, uint64_t(capacity) * 12 * sizeof(float), storage | wgpu::BufferUsage::CopySrc);
  const auto layout = pipeline_.GetBindGroupLayout(0);
  for (auto& view : views_) {
    view.frame = makeBuffer(device_, sizeof(Frame), wgpu::BufferUsage::Uniform | upload);
    view.instances = makeBuffer(device_, uint64_t(slots) * sizeof(uint32_t), storage | upload);
    view.draws = makeBuffer(device_, uint64_t(batches) * sizeof(IndirectDraw),
        storage | upload | wgpu::BufferUsage::Indirect);
    const wgpu::Buffer buffers[] = {view.frame, candidates_, slot0, slot1,
        transforms_, view.instances, view.draws, order_};
    std::array<wgpu::BindGroupEntry, std::size(buffers)> entries;
    for (size_t i = 0; i < entries.size(); ++i) {
      entries[i].binding = uint32_t(i);
      entries[i].buffer = buffers[i];
    }
    view.groups[0] = makeBindGroup(device_, layout, entries);
    entries[2].buffer = slot1;
    entries[3].buffer = slot0;
    view.groups[1] = makeBindGroup(device_, layout, entries);
  }
}

void Culler::upload(std::span<const Candidate> candidates) {
  direct_.clear();
  count_ = uint32_t(candidates.size());
  if (count_) device_.GetQueue().WriteBuffer(candidates_, 0, candidates.data(), candidates.size_bytes());
}

void Culler::patchCandidates(std::span<const Candidate> candidates, uint32_t first, uint32_t end) {
  if (first >= end || end > count_) return;
  device_.GetQueue().WriteBuffer(candidates_, size_t(first) * sizeof(Candidate),
      candidates.data() + first, size_t(end - first) * sizeof(Candidate));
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
    float pos[3], sc[3];
    mix3(p, p0, row, t, pos);
    mix3(s, s0, row, t, sc);
    const float scale = std::max({std::abs(sc[0]), std::abs(sc[1]), std::abs(sc[2])});
    direct_.push_back({item, pos[0], pos[1], pos[2], item.radius * scale});
  }
}

void Culler::beginFrame(RenderPass pass, const Matrix& vp, std::span<const IndirectDraw> draws,
    float alpha, float mirrorHeight, uint32_t layers, const ShadowReceivers* receivers) {
  auto& view = views_[size_t(pass)];
  if (!count_ || draws.empty()) return;
  Frame frame{frustum(vp), alpha, mirrorHeight, count_, capacity_, uint32_t(pass), layers};
  const auto queue = device_.GetQueue();
  if (!direct_.empty()) {
    view.counts.assign(draws.size(), 0);
    // perf: a directional shadow can only reach the screen from inside the camera
    // planes that face the light. add them to the cascade to skip offscreen draws.
    // six cascade planes, k camera planes facing the light and at most k * (6 - k) edges.
    std::array<std::array<float, 4>, 18> planes;
    auto last = std::copy(frame.planes.begin(), frame.planes.end(), planes.begin());
    if (receivers) {
      const auto& toLight = frame.planes[5];
      const float margin = 2.f * receivers->margin / std::hypot(vp[0], vp[4], vp[8]);
      const auto facing = [&](const auto& p) {
        return p[0] * toLight[0] + p[1] * toLight[1] + p[2] * toLight[2];
      };
      for (auto p : receivers->planes) {
        const float a = facing(p);
        if (!(a > .0001f)) continue;
        // perf: project each silhouette edge along the light. a positive combination
        // of its two planes still contains the frustum. lean it out for rounding.
        for (const auto& q : receivers->planes) {
          const float b = facing(q);
          if (!(b < 0)) continue;
          std::array<float, 4> edge;
          for (int i = 0; i < 4; ++i) edge[i] = a * q[i] + (.0001f - b) * p[i];
          const float length = std::hypot(edge[0], edge[1], edge[2]);
          if (!(length > .001f) || !(facing(edge) > 0)) continue;
          for (float& v : edge) v /= length;
          edge[3] += margin;
          *last++ = edge;
        }
        p[3] += margin;
        *last++ = p;
      }
    }
    const uint32_t passMask = 1u << frame.pass;
    uint32_t maxWritten = 0;
    for (const auto& bound : direct_) {
      const auto& item = bound.item;
      if (!(item.passes & passMask) || !(item.layers & layers)) continue;
      const float y = pass == RenderPass::Reflection ? 2 * mirrorHeight - bound.y : bound.y;
      if (const uint32_t sizes = item.passes >> kSizeShift) {
        uint32_t size = 0;
        if (pass < RenderPass::MiddleShadow) {
          const float dx = bound.x - measure_[0], dy = bound.y - measure_[1], dz = bound.z - measure_[2];
          const float reach = measure_[3] < 0 ? -1.f : std::sqrt(dx * dx + dy * dy + dz * dz);
          size = sizeStep(std::abs(bound.radius) * measure_[3] / reach);
        }
        const uint32_t upper = sizes >> 12;
        if (size < (sizes & kAnySize) || (upper != kAnySize && size >= upper)) continue;
      }
      if (!(pass == RenderPass::Main && item.order != UINT32_MAX) && bound.radius >= 0) {
        bool culled = false;
        const auto end = (item.passes & kMayHide) ? last : planes.begin() + frame.planes.size();
        for (const auto& p : std::span(planes.begin(), end)) {
          if (p[0] * bound.x + p[1] * y + p[2] * bound.z + p[3] < -bound.radius) { culled = true; break; }
        }
        if (culled) continue;
      }
      const uint32_t slot = item.offset + view.counts[item.batch]++;
      entries_[slot] = item.instance & ~kFresh;
      if (slot >= maxWritten) maxWritten = slot + 1;
    }
    if (maxWritten) queue.WriteBuffer(view.instances, 0, entries_.data(), size_t(maxWritten) * sizeof(uint32_t));
    // keep interpolation on the gpu, with no second writer to the compacted list.
    if (pass != RenderPass::Main) return;
    frame.layers = 0;
  } else {
    queue.WriteBuffer(view.draws, 0, draws.data(), draws.size_bytes());
  }
  queue.WriteBuffer(view.frame, 0, &frame, sizeof(frame));
  view.active = true;
}

void Culler::encode(const wgpu::CommandEncoder& encoder, uint32_t parity,
    const wgpu::PassTimestampWrites* timestamps) {
  if (!count_) return;
  device_.GetQueue().WriteBuffer(order_, uint64_t(slots_) * sizeof(uint32_t), measure_.data(), sizeof(measure_));
  wgpu::ComputePassDescriptor desc{};
  desc.label = "world.cull";
  desc.timestampWrites = timestamps;
  const auto compute = encoder.BeginComputePass(&desc);
  compute.SetPipeline(pipeline_);
  for (auto& view : views_) {
    if (!view.active) continue;
    compute.SetBindGroup(0, view.groups[parity & 1u]);
    compute.DispatchWorkgroups((count_ + 63) / 64);
    view.active = false;
  }
  compute.End();
}

}
