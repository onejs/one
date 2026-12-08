#include "android_velocity_tracker.h"
#include "../handle_table.h"
#include <emscripten/emscripten.h>
using peach::android::AndroidVelocityTracker;
namespace {
peach::HandleTable<AndroidVelocityTracker> trackers;
}  // namespace
extern "C" {
EMSCRIPTEN_KEEPALIVE int peach_android_velocity_tracker_create() {
  return trackers.create();
}
EMSCRIPTEN_KEEPALIVE void peach_android_velocity_tracker_reset(int handle) {
  AndroidVelocityTracker* tracker = &trackers[handle];
  peach::android::reset(*tracker);
}
EMSCRIPTEN_KEEPALIVE const double* peach_android_velocity_tracker_sample(
    int handle, double x, double y, double now) {
  AndroidVelocityTracker* tracker = &trackers[handle];
  peach::android::sample(*tracker, x, y, now);
  return tracker->velocity;
}
EMSCRIPTEN_KEEPALIVE void peach_android_velocity_tracker_release(int handle) {
  trackers.release(handle);
}
}
