#pragma once

#include "../peach_core_closure.h"
#include "../style/cascade/computed_style.h"

namespace peach_core_impl {

using TransformRecords = std::span<const peach_style_entry>;
inline constexpr std::array<std::string_view, 4> kTransformProperties{"translate", "rotate", "scale", "transform"};

inline TransformRecords transformEntries(const std::shared_ptr<const peach::css::Records>& records) {
  return records ? TransformRecords{*records} : TransformRecords{};
}

bool sameTransforms(const std::shared_ptr<const peach::css::Records>&,
                    const std::shared_ptr<const peach::css::Records>&);

std::optional<std::vector<peach::css::Records>> matchTransformChannels(std::span<const TransformRecords>);

struct LayerTransform {
  std::optional<peach_motion_property> append(uint32_t unit);
  uint16_t channels = 0;
  int rank = 0;
};

struct TransformInterpolation {
  peach::css::Records from, to;
  size_t direct;

  bool interpolates(double width, double height) const;
  void sample(peach::css::Records&, double progress, double width, double height) const;
};

TransformInterpolation interpolateTransforms(TransformRecords from, TransformRecords to);

}  // namespace peach_core_impl
