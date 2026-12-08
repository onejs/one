#pragma once

#include "batches.h"
#include <optional>

namespace peach::world {

class SceneUploads {
 public:
  bool resize(const wgpu::Device& device, uint32_t capacity);
  void write(const wgpu::Queue& queue, const Ticks& ticks, const RenderSchema& schema);
  uint32_t capacity() const { return capacity_; }
  const wgpu::Buffer& current() const { return current_.buffer; }
  const wgpu::Buffer& previous() const { return previous_.buffer; }
  const wgpu::Buffer& tint() const { return tint_.buffer; }

 private:
  struct Buffer {
    wgpu::Buffer buffer;
    std::optional<uint64_t> uploaded;
    void write(const wgpu::Queue& queue, const Tick& tick,
        uint32_t component, std::span<const uint64_t> offsets);
  };
  Buffer current_, previous_, tint_;
  uint32_t capacity_ = 0;
};

}
