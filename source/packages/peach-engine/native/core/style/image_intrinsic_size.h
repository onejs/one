#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace peach_style_store {

struct ImageIntrinsicSize {
  std::optional<double> width, height;
  double ratio = 0;

  // the size it takes as an image, with css's defaults for what the svg leaves out
  std::array<double, 2> imageSize() const {
    const double w = width.value_or(ratio > 0 && height ? *height * ratio
        : ratio > 0 ? std::min(300.0, 150 * ratio) : 300);
    const double h = height.value_or(ratio > 0 ? w / ratio : 150);
    return {std::clamp(std::ceil(w), 1.0, 4096.0), std::clamp(std::ceil(h), 1.0, 4096.0)};
  }
};

}  // namespace peach_style_store
