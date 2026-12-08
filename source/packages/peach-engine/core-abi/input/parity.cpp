// replays surface-parity.ts's drags through the core's ScrollGesture: one
// command per input line, one answer line each, numbers as javascript prints
// them
#include <cmath>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

#include "../../native/core/input/scroll_gesture.h"

using namespace peach::scroll;

namespace {

std::istringstream* in = nullptr;

double num() {
  std::string token;
  *in >> token;
  return std::strtod(token.c_str(), nullptr);
}
bool flag() { return num() != 0; }
int integer() { return static_cast<int>(num()); }

void put(double value) {
  if (std::isnan(value)) std::fputs(" NaN", stdout);
  else if (std::isinf(value)) std::fputs(value > 0 ? " Infinity" : " -Infinity", stdout);
  else std::printf(" %.17g", value);
}

peach_personality personality() { return integer() == 2 ? PEACH_PERSONALITY_ANDROID : PEACH_PERSONALITY_IOS; }

DecelerationRateProp rateProp() {
  DecelerationRateProp prop;
  prop.kind = static_cast<DecelerationRateProp::Kind>(integer());
  prop.value = num();
  return prop;
}

}  // namespace

int main() {
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream stream(line);
    in = &stream;
    std::string command;
    stream >> command;
    if (command == "G") {
      ScrollGesture gesture{ScrollPersonality(personality())};
      ScrollGeometry geometry;
      geometry.pixel_scale = num();
      ScrollProps props;
      props.horizontal = flag();
      props.bounces = flag();
      const int always = integer();
      if (always >= 0) props.always_bounce = always == 1;
      props.paging_enabled = flag();
      props.directional_lock_enabled = flag();
      props.deceleration_rate = rateProp();
      const double interval = num();
      if (!std::isnan(interval)) props.snap_to_interval = interval;
      geometry.viewport_width = num();
      geometry.viewport_height = num();
      geometry.content_size = num();
      geometry.min = num();
      geometry.max = num();
      gesture.configure(props, geometry);
      const int events = integer();
      for (int i = 0; i < events; i++) {
        const int type = integer();
        const double x = num(), y = num(), t = num();
        if (type == 0) {
          gesture.touch_down(t);
          gesture.begin(x, y, t);
        } else if (type == 1) {
          gesture.move(x, y, t, t);
        } else if (type == 2) {
          gesture.end(t, t);
        } else if (type == 3) {
          gesture.cancel(t);
        } else {
          gesture.frame(t);
        }
        put(gesture.offset());
      }
    }
    std::fputc('\n', stdout);
  }
  return 0;
}
