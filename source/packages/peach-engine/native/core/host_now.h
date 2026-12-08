#ifndef PEACH_CORE_HOST_NOW_H_
#define PEACH_CORE_HOST_NOW_H_

#include <cstdint>

namespace peach {
// wall clock in milliseconds — legal only in boot, services, and profiling.
double wallClockNow();

// frame-path monotonic time: returns the active frame record's display time T
// once a frame tick has started, avoiding wall-clock reads on the frame path.
double hostNow();

// installed by the One Frame Loop on tick/producer entry (animation_clock.cpp).
void setFrameClock(uint64_t frame_number, double display_time_ms, double refresh_interval_ms = 0);
void clearFrameClock();
bool hasActiveFrameClock();
uint64_t currentFrameNumber();
double currentFrameTimeMs();
// display cadence remains available to input delivered between frames
double currentFrameRefreshIntervalMs();
}  // namespace peach
#endif
