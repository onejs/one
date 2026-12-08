#include "host_now.h"

#include <cmath>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
double peach::wallClockNow() { return emscripten_get_now(); }
#elif defined(__APPLE__)
#include <mach/mach_time.h>
// the clock CACurrentMediaTime and display links read, which Apple hosts pass as the frame
// time; steady_clock also counts sleep, so a deadline set between frames would drift from it
double peach::wallClockNow() {
  static const double msPerTick = [] {
    mach_timebase_info_data_t timebase{};
    mach_timebase_info(&timebase);
    return double(timebase.numer) / double(timebase.denom) / 1e6;
  }();
  return double(mach_absolute_time()) * msPerTick;
}
#else
#include <chrono>
double peach::wallClockNow() {
  return std::chrono::duration<double, std::milli>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}
#endif

namespace {
thread_local uint64_t g_frame_number = 0;
thread_local double g_frame_time_ms = NAN;
thread_local double g_refresh_interval_ms = 0;
}  // namespace

void peach::setFrameClock(uint64_t frame_number, double display_time_ms, double refresh_interval_ms) {
  g_frame_number = frame_number;
  g_frame_time_ms = display_time_ms;
  g_refresh_interval_ms = refresh_interval_ms;
}

void peach::clearFrameClock() {
  g_frame_number = 0;
  g_frame_time_ms = NAN;
}

bool peach::hasActiveFrameClock() {
  return g_frame_number > 0 && std::isfinite(g_frame_time_ms);
}

uint64_t peach::currentFrameNumber() { return g_frame_number; }

double peach::currentFrameTimeMs() { return g_frame_time_ms; }

double peach::currentFrameRefreshIntervalMs() { return g_refresh_interval_ms; }

double peach::hostNow() {
  if (g_frame_number > 0 && std::isfinite(g_frame_time_ms)) return g_frame_time_ms;
  return wallClockNow();
}
