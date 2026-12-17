#pragma once

#include <webgpu/webgpu_cpp.h>
#include <array>
#include <span>
#include <vector>

namespace peach::world {

enum class RenderPass : uint32_t {
  Main, Reflection, NearShadow, MiddleShadow, FarShadow, Cascade3Shadow, Atlas, Count,
};

inline constexpr uint32_t kFresh = 0x40000000;

struct Ticks;
struct RenderSchema;

struct Candidate {
  uint32_t instance;
  uint32_t batch;
  uint32_t offset;
  uint32_t order;
  uint32_t passes;
  float radius;
  uint32_t layers;
};

struct IndirectDraw {
  uint32_t indices;
  uint32_t instances;
  uint32_t firstIndex = 0;
  int32_t baseVertex = 0;
  uint32_t firstInstance = 0;
};

using Matrix = std::array<float, 16>;

class Culler {
 public:
  explicit Culler(const wgpu::Device& device, wgpu::StringView shader);
  void resize(uint32_t capacity, uint32_t batches, const wgpu::Buffer& current,
      const wgpu::Buffer& previous);
  void upload(std::span<const Candidate> candidates);
  void order(std::span<const uint32_t> indices);
  void beginFrame(RenderPass pass, const Matrix& viewProjection,
      std::span<const IndirectDraw> draws, float alpha, float mirrorHeight, uint32_t layers);
  void prepareDirect(const Ticks&, const RenderSchema&, std::span<const Candidate>, float alpha);
  uint32_t count(RenderPass pass, uint32_t index) const { return views_[size_t(pass)].counts[index]; }
  void encode(const wgpu::CommandEncoder& encoder);
  const wgpu::Buffer& transforms() const { return transforms_; }
  const wgpu::Buffer& instances(RenderPass pass) const { return views_[size_t(pass)].instances; }
  const wgpu::Buffer& draws(RenderPass pass) const { return views_[size_t(pass)].draws; }

 private:
  struct View {
    wgpu::Buffer frame;
    wgpu::Buffer instances;
    wgpu::Buffer draws;
    wgpu::BindGroup group;
    std::vector<uint32_t> counts;
    bool active = false;
  };
  std::array<View, size_t(RenderPass::Count)> views_;
  wgpu::Device device_;
  wgpu::ComputePipeline pipeline_;
  wgpu::Buffer candidates_, transforms_, order_;
  struct Bound {
    Candidate item;
    float x, y, z, radius;
  };
  std::vector<Bound> direct_;
  std::vector<uint32_t> entries_;
  uint32_t capacity_ = 0;
  uint32_t count_ = 0;
};

}
