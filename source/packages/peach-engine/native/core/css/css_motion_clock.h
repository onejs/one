#pragma once

#include "../host_now.h"

#include <algorithm>
#include <utility>

namespace peach_core_impl {

// an effect is timed from the first picture that shows it, as in a browser. the frame that draws that picture often
// lays out and mounts what the effect moves, and the effect would come to the second one half done
class CssMotionClock {
public:
  CssMotionClock() = default;
  explicit CssMotionClock(double set) : set_(set), last_(set) {}

  // when the effect was set, which tells it from the one that takes its place
  double set() const { return set_; }

  // how much later than it counted on the effect starts. each frame that draws it asks once, before it does
  double late(double frame) {
    if (settled()) return 0;
    ++frames_;
    const double passed = frame - std::exchange(last_, frame);
    const double interval = peach::currentFrameRefreshIntervalMs();
    if (passed < 0) return passed;
    return interval > 0 ? std::max(0.0, passed - interval) : 0;
  }

  // the first picture was on the screen before the second frame came
  bool settled() const { return frames_ == 2; }

private:
  double set_ = 0, last_ = 0;
  int frames_ = 0;
};

}  // namespace peach_core_impl
