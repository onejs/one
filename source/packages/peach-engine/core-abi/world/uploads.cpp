#include "uploads.h"

#include <algorithm>

namespace peach::world {
namespace {
void writeSlice(const wgpu::Queue& queue, const wgpu::Buffer& buffer, uint64_t offset,
    const Column& source, uint32_t first, uint32_t end) {
  if (first >= end) return;
  const auto stride = source.layout.stride;
  const size_t firstByte = size_t(first) * stride;
  queue.WriteBuffer(buffer, offset + firstByte, source.bytes.data() + firstByte,
      size_t(end - first) * stride);
}
}

bool SceneUploads::resize(const wgpu::Device& device, uint32_t capacity) {
  if (capacity_ == capacity) return false;
  capacity_ = capacity;
  const uint64_t laneBytes = uint64_t(capacity) * sizeof(float);
  const auto usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
  for (auto& slot : slots_) slot = {makeBuffer(device, laneBytes * 10, usage)};
  currentIdx_ = 0;
  transformComp_ = UINT32_MAX;
  tint_ = {makeBuffer(device, laneBytes * 9, usage)};
  return true;
}

void SceneUploads::Buffer::write(const wgpu::Queue& queue, const Tick& tick,
    uint32_t component, std::span<const uint64_t> offsets) {
  if (uploaded == tick.number) return;
  const bool adjacent = uploaded != UINT64_MAX && tick.number == uploaded + 1;
  for (uint32_t field = 0; field < offsets.size(); ++field) {
    if (offsets[field] == UINT64_MAX) continue;
    const auto* source = column(tick, component, field);
    if (!source) continue;
    const Range dirty = adjacent ? source->dirty : Range{0, tick.extent};
    writeSlice(queue, buffer, offsets[field], *source, dirty.first, std::min(dirty.end, tick.extent));
  }
  uploaded = tick.number;
}

void SceneUploads::write(const wgpu::Queue& queue, const Ticks& ticks, const RenderSchema& schema) {
  const auto& cur = *ticks.current;
  const auto& prev = *ticks.previous;
  const uint64_t laneBytes = uint64_t(capacity_) * sizeof(float);
  const uint64_t transforms[] = {0, laneBytes * 3, laneBytes * 7};
  const uint64_t material[] = {UINT64_MAX, UINT64_MAX, 0, laneBytes * 4, laneBytes * 5};
  const uint32_t comp = column(cur, schema.globalTransform, 0)
      ? schema.globalTransform : schema.transform;
  if (comp != transformComp_) {
    slots_[0].uploaded = slots_[1].uploaded = UINT64_MAX;
    transformComp_ = comp;
  }
  auto& curSlot = slots_[currentIdx_];
  auto& prevSlot = slots_[1u - currentIdx_];
  if (curSlot.uploaded != cur.number || prevSlot.uploaded != prev.number) {
    if (curSlot.uploaded == prev.number && cur.number == prev.number + 1) {
      // keep the last uploaded tick in place as previous, and only patch the other slot up to current
      const bool inc = prevSlot.uploaded != UINT64_MAX &&
          prev.number >= prevSlot.uploaded && prev.number - prevSlot.uploaded <= 1;
      for (uint32_t f = 0; f < 3; ++f) {
        const auto* source = column(cur, comp, f);
        if (!source) {
          lastDirty_[f] = {};
          continue;
        }
        Range dirty = inc ? source->dirty : Range{0, cur.extent};
        if (inc) dirty.merge(lastDirty_[f]);
        writeSlice(queue, prevSlot.buffer, transforms[f], *source, dirty.first, std::min(dirty.end, cur.extent));
        lastDirty_[f] = source->dirty;
      }
      prevSlot.uploaded = cur.number;
      currentIdx_ ^= 1u;
    } else {
      const bool same = cur.number == prev.number;
      const bool step = cur.number == prev.number + 1;
      for (uint32_t f = 0; f < 3; ++f) {
        const auto* cs = column(cur, comp, f);
        const auto* ps = column(prev, comp, f);
        if (cs) writeSlice(queue, curSlot.buffer, transforms[f], *cs, 0, cur.extent);
        if (ps) writeSlice(queue, prevSlot.buffer, transforms[f], *ps, 0, prev.extent);
        lastDirty_[f] = !cs || same ? Range{} : (step ? cs->dirty : Range{0, cur.extent});
      }
      curSlot.uploaded = cur.number;
      prevSlot.uploaded = column(prev, comp, 0) ? prev.number : UINT64_MAX;
    }
  }
  tint_.write(queue, cur, schema.model, material);
}

}
