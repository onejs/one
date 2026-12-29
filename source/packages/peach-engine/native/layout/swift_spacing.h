#pragma once

#include <cmath>

namespace peach_swift {

struct Padding {
  double top = NAN, leading = NAN, bottom = NAN, trailing = NAN;
};

struct TextSpacing {
  double top = NAN, bottom = NAN, leading = NAN;
};

}  // namespace peach_swift
