#include "uploads.h"

#include <algorithm>

namespace peach::world {
namespace {
wgpu::Buffer makeBuffer(const wgpu::Device& device, uint64_t bytes) {
  wgpu::BufferDescriptor descriptor;
  descriptor.size = bytes;
  descriptor.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
  return device.CreateBuffer(&descriptor);
}
}

bool SceneUploads::resize(const wgpu::Device& device, uint32_t capacity) {
  if (capacity_ == capacity) return false;
  capacity_ = capacity;
  const uint64_t laneBytes = uint64_t(capacity) * sizeof(float);
  current_ = {makeBuffer(device, laneBytes * 10), {}};
  previous_ = {makeBuffer(device, laneBytes * 10), {}};
  tint_ = {makeBuffer(device, laneBytes * 9), {}};
  return true;
}

void SceneUploads::Buffer::write(const wgpu::Queue& queue, const Tick& tick,
    uint32_t component, std::span<const uint64_t> offsets) {
  if (uploaded == tick.number) return;
  const bool adjacent = uploaded && tick.number - *uploaded == 1;
  for (uint32_t field = 0; field < offsets.size(); ++field) {
    if (offsets[field] == UINT64_MAX) continue;
    const auto* source = column(tick, component, field);
    if (!source) continue;
    const Range dirty = adjacent ? source->dirty : Range{0, tick.extent};
    const uint32_t end = std::min(dirty.end, tick.extent);
    if (dirty.first >= end) continue;
    const auto stride = source->layout.stride;
    const size_t firstByte = size_t(dirty.first) * stride;
    queue.WriteBuffer(buffer, offsets[field] + firstByte, source->bytes.data() + firstByte,
        size_t(end - dirty.first) * stride);
  }
  uploaded = tick.number;
}

void SceneUploads::write(const wgpu::Queue& queue, const Ticks& ticks, const RenderSchema& schema) {
  const uint64_t laneBytes = uint64_t(capacity_) * sizeof(float);
  const uint64_t transforms[] = {0, laneBytes * 3, laneBytes * 7};
  const uint64_t material[] = {UINT64_MAX, UINT64_MAX, 0, laneBytes * 4, laneBytes * 5};
  const uint32_t transformComp = column(*ticks.current, schema.globalTransform, 0)
      ? schema.globalTransform : schema.transform;
  current_.write(queue, *ticks.current, transformComp, transforms);
  previous_.write(queue, *ticks.previous, transformComp, transforms);
  tint_.write(queue, *ticks.current, schema.model, material);
}

}
