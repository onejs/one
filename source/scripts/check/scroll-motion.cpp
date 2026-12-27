// c++ -std=c++20 source/scripts/check/scroll-motion.cpp -o /tmp/scroll-motion && /tmp/scroll-motion
#include "../../packages/peach-engine/native/core/input/scroll_motion.h"

#include <cassert>

using namespace peach::input;

int main() {
  const ScrollTuning feed{1.1, 1.5, 1.2};
  const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
  for (double frame : {1. / 60, 1. / 120}) {
    ScrollMotion motion;
    assert(motion.sample(0, false).gain(feed) == feed.tracking);
    motion.sample(frame, false);
    const auto first = motion.sample(frame * 1.25, true);
    assert(first.gain({}) == 1);
    assert(near(first.gain(feed), feed.momentum * .25));
    const auto coast = motion.sample(frame * 1.25 + .5, true);
    assert(near(coast.gain(feed), feed.momentum * std::exp(-.4)));
    assert(coast.gain({2, 1, 1}) == 1);
    assert(coast.gain({1, 1, .8}) > 1);
    assert(motion.sample(1, false).gain(feed) == feed.tracking);
    assert(near(motion.sample(1 + frame, true).gain(feed), feed.momentum));
    motion.sample(2, false);
    assert(motion.sample(2, true).gain(feed) == 0);
  }

  WheelMotion wheel;
  assert(wheel.sample(0, 30).gain(feed) == feed.tracking);
  assert(wheel.sample(.01, 25).gain(feed) == feed.tracking);
  assert(near(wheel.sample(.02, 20).gain(feed), feed.momentum));
  assert(wheel.sample(.03, 30).gain(feed) == feed.tracking);
  wheel.sample(.04, 25);
  wheel.sample(.05, 20);
  assert(wheel.sample(.06, -10).gain(feed) == feed.tracking);
  wheel.sample(.07, -8);
  assert(wheel.sample(.2, -6).gain(feed) == feed.tracking);
}
