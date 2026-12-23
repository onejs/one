#ifndef PEACH_ANIMATION_MOTION_CLOCK_H_
#define PEACH_ANIMATION_MOTION_CLOCK_H_

#include <algorithm>
#include <cmath>

namespace peach::animation {

// where motion stands on the display's clock. a display that changes its rate shows its pictures nearer together or
// further apart than their vsyncs, and motion moves by the time between the pictures. that takes it off the vsync, so
// it goes up to a quarter faster or slower until it is back
class MotionClock {
 public:
  // shown is when the display is to show the frame's picture
  void frame(double vsync, double shown) {
    // android does not say before 13, and says anything in a frame it runs because no vsync came
    const double lead = shown > vsync && shown < vsync + 250 ? shown - vsync : NAN;
    last_ = next(vsync, std::isnan(lead - lead_) ? 0 : lead - lead_);
    offset_ = last_ - vsync;
    vsync_ = vsync;
    lead_ = lead;
    least_ = std::fmin(least_, lead);
  }
  // nothing moves until the next frame, so the wait for it is no step
  void rest() {
    offset_ = 0;
    lead_ = NAN;
  }
  // at the last frame's time, or at a later one something begins at. what begins past its first frame waits, so it
  // begins where that frame would stand if it came now, with its picture as soon after it as any yet
  double at(double time) const {
    if (time <= vsync_) return last_ + (time - vsync_);
    return next(time, std::isnan(lead_) ? 0 : least_ - lead_);
  }

 private:
  // where a frame at this vsync stands whose picture takes that much longer to be shown than the last one's
  double next(double vsync, double longer) const {
    const double offset = offset_ + longer, back = std::max(0.0, vsync - vsync_ + longer) / 4;
    return std::max(last_, vsync + (offset - std::clamp(offset, -back, back)));
  }

  double vsync_ = -INFINITY, last_ = -INFINITY;
  // from a vsync to its picture, NaN where it is not known, and the least of all
  double lead_ = NAN, least_ = INFINITY;
  // from the vsync to where motion stands
  double offset_ = 0;
};

}  // namespace peach::animation

#endif
