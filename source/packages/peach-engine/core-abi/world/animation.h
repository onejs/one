#pragma once

#include "frame_core.h"
#include "../peach_core_world.h"

#include <span>
#include <vector>

namespace peach::world {

struct SkinPalette {
  uint32_t entity, offset, count, hash;
  bool operator==(const SkinPalette&) const = default;
};

struct AnimationFrame {
  uint64_t revision = 0;
  std::vector<SkinPalette> palettes;
  std::vector<core::Mat4> joints;
};

class Animator {
 public:
  peach_status asset(uint32_t id, std::span<const uint32_t> words);
  peach_status tick(float dt, std::span<uint32_t> words);
  const AnimationFrame& frame() const { return frame_; }

 private:
  struct Asset {
    uint32_t id;
    float duration;
    std::vector<uint32_t> words;
  };

  struct PoseSample {
    const Asset* from;
    const Asset* to;
    float fromTime, toTime, weight, blend;
  };

  const Asset* find(uint32_t id, uint32_t kind) const;
  void palette(const Asset&, const PoseSample&, std::span<core::Mat4>);

  std::vector<Asset> assets_;
  std::vector<PoseSample> samples_;
  std::vector<core::Pose> from_, to_;
  std::vector<core::Mat4> world_;
  AnimationFrame frame_, scratch_;
};

}
