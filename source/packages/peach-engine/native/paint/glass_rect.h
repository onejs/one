#ifndef PEACH_PAINT_GLASS_RECT_H_
#define PEACH_PAINT_GLASS_RECT_H_
#include "../core/js_math.h"
#include <cstddef>

namespace peach_paint {
struct GlassRectExtent { double left, top, right, bottom; };
inline GlassRectExtent glassRectExtent(const double* rect, const double* members, size_t count, double spacing) {
  GlassRectExtent bounds{rect[0], rect[1], rect[0] + rect[2], rect[1] + rect[3]};
  const double bridge = spacing / 4;
  for (size_t i = 0; i < count; ++i) {
    const auto* member = members + i * 4;
    bounds.left = peach_js::min(bounds.left, member[0] - bridge);
    bounds.top = peach_js::min(bounds.top, member[1] - bridge);
    bounds.right = peach_js::max(bounds.right, member[0] + member[2] + bridge);
    bounds.bottom = peach_js::max(bounds.bottom, member[1] + member[3] + bridge);
  }
  return bounds;
}
}
#endif
