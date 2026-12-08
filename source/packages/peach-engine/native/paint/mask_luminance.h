#pragma once

namespace peach_paint {
inline double maskLuminance(double red, double green, double blue) {
  return 0.2126 * red + 0.7152 * green + 0.0722 * blue;
}
}
