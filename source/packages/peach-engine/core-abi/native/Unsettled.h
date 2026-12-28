#pragma once

#include "PeachHostLoop.h"
#include "../mount/stream.h"

#include <string>

namespace peach::host {

inline void addUnsettled(std::string& left, const char* name) {
  if (!left.empty()) left += ", ";
  left += name;
}

// what a test waits for in one window: the core's motion and images, then the app's own work
inline std::string unsettled(peach_core* core, peach_surface surface, Loop* loop, bool images = true) {
  if (!core || !surface || !loop) return "the first screen";
  auto left = peach_core_impl::unsettled(core, surface, images);
  if (loopHasFrameCallbacks(loop)) addUnsettled(left, "requestAnimationFrame");
  if (peach_core_pending_events(core) || loopNextRuntimeDelay(loop) <= 0) addUnsettled(left, "JavaScript work");
  return left;
}

}  // namespace peach::host
