#pragma once
#include <cmath>
#include <algorithm>

#pragma STDC FP_CONTRACT OFF

namespace peach::android {
constexpr unsigned history_size = 20;
struct Sample {
  double x, y, now;
};
struct AndroidVelocityTracker {
  Sample samples[history_size];
  unsigned start = 0;
  unsigned count = 0;
  double velocity[2] = {0, 0};
};

inline double solve(const AndroidVelocityTracker& tracker, unsigned axis, double newest) {
  double s1 = 0, s2 = 0, s3 = 0, s4 = 0, p0 = 0, p1 = 0, p2 = 0;
  unsigned recent = 0;
  for (unsigned i = 0; i < tracker.count; ++i) {
    const Sample& sample = tracker.samples[(tracker.start + i) % history_size];
    const double time = sample.now - newest;
    if (!(newest - sample.now <= 100)) continue;
    const double time2 = time * time;
    const double position = axis == 0 ? sample.x : sample.y;
    ++recent;
    s1 += time;
    s2 += time2;
    s3 += time2 * time;
    s4 += time2 * time2;
    p0 += position;
    p1 += position * time;
    p2 += position * time2;
  }
  if (recent < 2) return 0;
  const double linearDet = recent * s2 - s1 * s1;
  const double linear = std::abs(linearDet) < 1e-10 ? 0 : (recent * p1 - s1 * p0) / linearDet;
  if (recent < 3) return linear;
  const double det = recent * (s2 * s4 - s3 * s3) - s1 * (s1 * s4 - s3 * s2) +
      s2 * (s1 * s3 - s2 * s2);
  if (std::abs(det) < 1e-10) return linear;
  const double detB = recent * (p1 * s4 - s3 * p2) - p0 * (s1 * s4 - s3 * s2) +
      s2 * (s1 * p2 - p1 * s2);
  const double result = detB / det;
  return std::isfinite(result) ? result : linear;
}


inline void reset(AndroidVelocityTracker& tracker) {
  tracker.start = tracker.count = 0;
  tracker.velocity[0] = tracker.velocity[1] = 0;
}
inline void sample(AndroidVelocityTracker& tracker, double x, double y, double now) {
  const unsigned index = (tracker.start + tracker.count) % history_size;
  if (tracker.count == history_size) tracker.start = (tracker.start + 1) % history_size;
  else ++tracker.count;
  tracker.samples[index] = {x, y, now};
  tracker.velocity[0] = solve(tracker, 0, now);
  tracker.velocity[1] = solve(tracker, 1, now);
}
}
