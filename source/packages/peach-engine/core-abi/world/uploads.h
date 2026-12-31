#pragma once

#include "batches.h"
#include <optional>

namespace peach::world {

class SceneUploads {
 public:
  bool resize(const wgpu::Device& device, uint32_t capacity);
  void write(const wgpu::Queue& queue, const Ticks& ticks, const RenderSchema& schema);
  uint32_t capacity() const { return capacity_; }
  const wgpu::Buffer& slot(uint32_t index) const { return slots_[index & 1u].buffer; }
  uint32_t parity() const { return currentIdx_; }
  const wgpu::Buffer& current() const { return slots_[currentIdx_].buffer; }
  const wgpu::Buffer& previous() const { return slots_[1u - currentIdx_].buffer; }
  const wgpu::Buffer& tint() const { return tint_.buffer; }

 private:
  struct Buffer {
    wgpu::Buffer buffer;
    uint64_t uploaded = UINT64_MAX;
    void write(const wgpu::Queue& queue, const Tick& tick,
        uint32_t component, std::span<const uint64_t> offsets);
  };
  Buffer slots_[2], tint_;
  std::array<Range, 3> lastDirty_{};
  uint32_t currentIdx_ = 0;
  uint32_t transformComp_ = UINT32_MAX;
  uint32_t capacity_ = 0;
};

}
