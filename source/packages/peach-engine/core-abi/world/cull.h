#pragma once

#include <webgpu/webgpu_cpp.h>
#include <algorithm>
#include <array>
#include <span>
#include <vector>

namespace peach::world {

enum class RenderPass : uint32_t {
  Main, Reflection, NearShadow, MiddleShadow, FarShadow, Cascade3Shadow, Atlas, Count,
};

inline constexpr uint32_t kFresh = 0x40000000;
// a candidate that hiding behind others may take out of the main pass
inline constexpr uint32_t kMayHide = 1 << 7;

struct Ticks;
struct RenderSchema;

// a candidate that is one level of a mesh draws between two sizes, held above its passes
constexpr uint32_t kSizeShift = 8, kAnySize = 4095;
inline uint32_t sizeStep(float share) { return uint32_t(std::clamp(share, 0.f, 1.f) * kAnySize); }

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
using Frustum = std::array<std::array<float, 4>, 6>;

struct ShadowReceivers {
  ShadowReceivers(const Matrix& projection, float margin);
  Frustum planes;
  float margin;
};

wgpu::Buffer makeBuffer(const wgpu::Device& device, uint64_t size, wgpu::BufferUsage usage);
wgpu::BindGroup makeBindGroup(const wgpu::Device& device, const wgpu::BindGroupLayout& layout,
    std::span<const wgpu::BindGroupEntry> entries);

class Culler {
 public:
  explicit Culler(const wgpu::Device& device, wgpu::StringView shader);
  void resize(uint32_t capacity, uint32_t batches, const wgpu::Buffer& slot0,
      const wgpu::Buffer& slot1, uint32_t slots = 0);
  uint32_t slots() const { return slots_; }
  // where levels are measured from: the share of the view a radius of 1 covers at a distance of 1,
  // or at any distance when negative
  const std::array<float, 4>& measured() const { return measure_; }
  void measure(const std::array<float, 3>& eye, float share) { measure_ = {eye[0], eye[1], eye[2], share}; }
  void upload(std::span<const Candidate> candidates);
  void patchCandidates(std::span<const Candidate> candidates, uint32_t first, uint32_t end);
  void order(std::span<const uint32_t> indices);
  void beginFrame(RenderPass pass, const Matrix& viewProjection,
      std::span<const IndirectDraw> draws, float alpha, float mirrorHeight,
      uint32_t layers, const ShadowReceivers* receivers = nullptr);
  void prepareDirect(const Ticks&, const RenderSchema&, std::span<const Candidate>, float alpha);
  uint32_t count(RenderPass pass, uint32_t index) const { return views_[size_t(pass)].counts[index]; }
  void encode(const wgpu::CommandEncoder& encoder, uint32_t parity,
      const wgpu::PassTimestampWrites* timestamps = nullptr);
  const wgpu::Buffer& candidates() const { return candidates_; }
  uint32_t candidateCount() const { return count_; }
  const wgpu::Buffer& transforms() const { return transforms_; }
  const wgpu::Buffer& instances(RenderPass pass) const { return views_[size_t(pass)].instances; }
  const wgpu::Buffer& draws(RenderPass pass) const { return views_[size_t(pass)].draws; }

 private:
  struct View {
    wgpu::Buffer frame;
    wgpu::Buffer instances;
    wgpu::Buffer draws;
    std::array<wgpu::BindGroup, 2> groups;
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
  std::array<float, 4> measure_{};
  uint32_t capacity_ = 0, slots_ = 0;
  uint32_t count_ = 0;
};

}
