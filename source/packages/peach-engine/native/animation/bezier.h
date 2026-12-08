#ifndef PEACH_ANIMATION_BEZIER_H_
#define PEACH_ANIMATION_BEZIER_H_

#pragma STDC FP_CONTRACT OFF

namespace peach_motion {

// animation-graph.ts CUBIC_BEZIER_IDENTITY_X1 and _X2
constexpr double kIdentityX1 = 1.0 / 3.0;
constexpr double kIdentityX2 = 2.0 / 3.0;

inline double cubicBezierAxisAt(double t, double p1, double p2) {
  const double u = 1.0 - t;
  return 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t;
}

// the solver Easing.bezier steps locally: 20 bisections on x, then the y
// polynomial. identity-x points skip the solve.
inline double sampleCubicBezierEasing(double x, double x1, double y1, double x2, double y2) {
  if (x <= 0.0) return 0.0;
  if (x >= 1.0) return 1.0;
  if (x1 == y1 && x2 == y2) return x;
  if (x1 == kIdentityX1 && x2 == kIdentityX2) return cubicBezierAxisAt(x, y1, y2);
  double lo = 0.0;
  double hi = 1.0;
  for (int i = 0; i < 20; i++) {
    const double mid = (lo + hi) / 2.0;
    if (cubicBezierAxisAt(mid, x1, x2) < x) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  return cubicBezierAxisAt((lo + hi) / 2.0, y1, y2);
}
}

#endif
