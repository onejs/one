#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace peach_inline {

enum class VerticalAlign : uint8_t {
  baseline, sub, super, middle, textTop, textBottom, top, bottom, length, percent
};

bool parseVerticalAlign(std::string_view text, VerticalAlign& align, double& value);

struct AlignmentExtent {
  double above = 0;
  double below = 0;
};

struct AlignmentBox {
  int32_t parent = 0;
  VerticalAlign align = VerticalAlign::baseline;
  double value = 0;
  double fontSize = 0;
  double ascent = 0;
  double descent = 0;
  double xHeight = 0;
  double lineHeight = 0;
  AlignmentExtent extent;
};

struct LineAlignment {
  AlignmentExtent extent;
  std::vector<double> shifts;
};

LineAlignment alignLine(std::span<const AlignmentBox> boxes,
                        std::span<const uint8_t> active, bool positions = true);

}
