#ifndef PEACH_CONTROLLERS_JS_MATH_H_
#define PEACH_CONTROLLERS_JS_MATH_H_

#include <cmath>

// the controllers replace typescript that rounded and compared with
// javascript's Math, which propagates NaN, orders -0 below +0 and rounds
// halves up
namespace peach_js {

inline double min(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}

inline double max(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}

inline double round(double value) {
  const double floor = std::floor(value);
  const double rounded = value - floor >= 0.5 ? floor + 1 : floor;
  return rounded == 0 && std::signbit(value) ? -0.0 : rounded;
}

// v8's Math.hypot (MathHypot) scales by the largest magnitude before summing
// squares; its kahan compensation is exactly zero for two values. jsc defers to
// libm and differs in the last place
inline double hypot(double a, double b) {
  if (std::isinf(a) || std::isinf(b)) return INFINITY;
  if (std::isnan(a) || std::isnan(b)) return NAN;
  const double max = std::fabs(a) > std::fabs(b) ? std::fabs(a) : std::fabs(b);
  if (max == 0) return 0;
  const double x = std::fabs(a) / max, y = std::fabs(b) / max;
  return std::sqrt(x * x + y * y) * max;
}

inline double sign(double value) {
  if (std::isnan(value) || value == 0) return value;
  return value > 0 ? 1 : -1;
}

}  // namespace peach_js

#endif
