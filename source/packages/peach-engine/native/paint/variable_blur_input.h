#ifndef PEACH_PAINT_VARIABLE_BLUR_INPUT_H_
#define PEACH_PAINT_VARIABLE_BLUR_INPUT_H_

#include "paint_values.h"

#include <algorithm>
#include <cmath>

namespace peach_paint {

inline bool resolveCAFilterVariableBlur(PaintValue& blur) {
  const auto& input = blur.get("inputRadius");
  if (!input.defined()) return true;
  const auto& scale = blur.get("backdropScale");
  if (input.kind != kNumber || scale.kind != kNumber || scale.number <= 0 ||
      !std::isfinite(scale.number)) return false;
  const double radius = input.number * 1.25;
  const double factor = std::max(1.0, 1.0 / scale.number);
  if (!std::isfinite(radius) || !std::isfinite(factor)) return false;
  blur.members.erase(paintField("inputRadius"));
  blur.members.erase(paintField("backdropScale"));
  blur.set("radius", PaintValue::numeric(radius));
  blur.set("captureFactor", PaintValue::numeric(factor));
  return true;
}

}  // namespace peach_paint

#endif
