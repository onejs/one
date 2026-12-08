#ifndef PEACH_LAYOUT_PRESENTATION_H_
#define PEACH_LAYOUT_PRESENTATION_H_

#include <array>
#include <optional>
#include <span>
#include "../paint/paint_facts.h"
#include "../core/style/mutation_flags.h"
#include <cmath>
#include <cstdint>

namespace peach_layout_presentation {
inline bool terminal(double offsetX, double offsetY, double width, double height,
                     double targetWidth, double targetHeight) {
  return std::abs(offsetX) < 0.001 && std::abs(offsetY) < 0.001 &&
      std::abs(width - targetWidth) < 0.001 && std::abs(height - targetHeight) < 0.001;
}

inline unsigned changedInsetField(uint32_t field) {
  using peach_paint::paintField;
  switch (field) {
    case paintField("left"): return 1;
    case paintField("right"): return 2;
    case paintField("top"): return 4;
    case paintField("bottom"): return 8;
    default:
      return peach_style_mutation::flags(field) & peach_style_mutation::kLayoutProp ? 16 : 0;
  }
}

inline unsigned changedInsetFields(std::span<const double> fields) {
  unsigned bits = 0;
  for (const auto field : fields) bits |= changedInsetField(uint32_t(field));
  return bits;
}

inline std::optional<std::array<double, 2>> shiftInsets(
    unsigned changed, bool positioned, unsigned facts, const double* words) {
  const unsigned numeric = facts & 15, present = facts >> 4;
  if (!positioned || (changed & ~numeric)) return {};
  std::array<double, 2> shift{0.0, 0.0};
  for (int at = 0; at < 4; ++at) {
    if (!(changed & (1 << at))) continue;
    if (present & (1 << (at ^ 1))) return {};
    const double delta = words[at + 4] - words[at];
    shift[at / 2] += at & 1 ? -delta : delta;
  }
  return shift;
}

}

#endif
