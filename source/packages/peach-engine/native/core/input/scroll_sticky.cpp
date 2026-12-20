#include "scroll_sticky.h"
#include <cmath>
namespace peach::scroll {
namespace {
double minimum(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  return a == b ? std::signbit(a) ? a : b : a < b ? a : b;
}
double maximum(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  return a == b ? std::signbit(a) ? b : a : a > b ? a : b;
}
}
double ChromeState::advanceHidden(double previous, double scroll, double y, double height) {
  if (!hidden_started) {
    hidden_started = true;
    hidden = hidden_input = -maximum(previous - y, 0);
  }
  const double input = -maximum(scroll - y, 0);
  hidden = minimum(maximum(hidden + input - hidden_input, -height), 0);
  hidden_input = input;
  return hidden;
}
double sticky_translation(bool inverted, double scroll, double y, double height,
                          double viewport, bool has_next, double next_y, double hidden) {
  if (!std::isfinite(scroll)) return 0;
  if (inverted) {
    const double start = y + height - viewport;
    if (start <= 0 || scroll <= start) return hidden;
    const double travel = scroll - start;
    // ScrollViewStickyHeader only adds a stop beyond the bottom-edge stick point.
    const double collision = next_y - height - viewport;
    return (has_next && collision > start ? minimum(travel, collision - start) : travel) + hidden;
  }
  const double travel = scroll - y;
  if (travel <= 0) return hidden;
  if (!has_next) return travel + hidden;
  const double collision = next_y - height - y;
  return (collision > 0 ? minimum(travel, collision) : 0) + hidden;
}
}
