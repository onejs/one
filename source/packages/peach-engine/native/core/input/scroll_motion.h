#pragma once

#include <algorithm>
#include <cmath>

namespace peach::input {

struct ScrollTuning {
  double tracking = 1, momentum = 1, deceleration = 1;
  bool operator==(const ScrollTuning&) const = default;
};

struct ScrollSample {
  // Negative elapsed time denotes finger tracking.
  double elapsed = -1, fraction = 1;

  double gain(ScrollTuning tuning) const {
    if (tuning == ScrollTuning{}) return 1;
    if (elapsed < 0) return tuning.tracking;
    // Adjust the native decay envelope without extending the gesture's lifetime.
    const double decay = std::min(4., std::exp((1 - tuning.deceleration) * 4 * elapsed));
    return fraction * tuning.momentum * decay;
  }
};

// Timestamps are monotonic seconds. Measure the drag cadence so a normal
// handoff at 120 Hz gets the same weight as one at 60 Hz.
struct ScrollMotion {
  double lastDrag = -1, release = -1, interval = 1. / 60;

  ScrollSample sample(double time, bool momentum) {
    if (!momentum) {
      if (release < 0 && lastDrag >= 0 && time > lastDrag)
        interval = std::clamp(time - lastDrag, 1. / 240, 1. / 60);
      lastDrag = time;
      release = -1;
      return {};
    }
    double fraction = 1;
    if (release < 0) {
      release = time;
      if (lastDrag >= 0) fraction = std::clamp((time - lastDrag) / interval, 0., 1.);
    }
    return {std::max(0., time - release), fraction};
  }
};

// WinUI wheel messages have no release phase. Treat a sustained falling
// sequence as inertia, restarting on a pause, reversal or renewed acceleration.
struct WheelMotion {
  ScrollMotion motion;
  double previous = 0, timestamp = -1;
  int falling = 0;

  ScrollSample sample(double time, double delta) {
    if (time - timestamp > .08 || time < timestamp || delta * previous <= 0 ||
        std::abs(delta) > std::abs(previous)) {
      falling = 0;
    } else if (std::abs(delta) < std::abs(previous) && falling < 2) {
      ++falling;
    }
    previous = delta;
    timestamp = time;
    return motion.sample(time, falling >= 2);
  }
};

}  // namespace peach::input
