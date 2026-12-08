#pragma once

#include <optional>

namespace peach_style_store {

struct ImageIntrinsicSize {
  std::optional<double> width, height;
  double ratio = 0;
};

}  // namespace peach_style_store
