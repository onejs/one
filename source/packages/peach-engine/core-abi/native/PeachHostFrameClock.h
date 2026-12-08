#pragma once

#include "../../native/animation/animation_clock.h"
#include "../../native/core/host_now.h"

namespace peach::host {

struct FrameClock {
  decltype(&peach_frame_set_mode) setMode;
  decltype(&peach_frame_begin_tick) begin;
  decltype(&peach_frame_answer) answer;
  decltype(&peach_frame_end_present) end;
  decltype(&peach::clearFrameClock) clear;
};

}  // namespace peach::host
