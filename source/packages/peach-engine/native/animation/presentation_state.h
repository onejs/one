#ifndef PEACH_ANIMATION_PRESENTATION_STATE_H_
#define PEACH_ANIMATION_PRESENTATION_STATE_H_

#include <vector>

namespace peach_animation {
constexpr int kExternal = -1;
constexpr int kScrollLink = -2;
constexpr int kDriveValue = -3;
constexpr int kDriveColor = -4;
constexpr int kProgramValue = -5;
constexpr int kCompositorOwned = -1;

// presentation ownership lasts until handback, including held and settled
// samples. slot tags prevent a released node from driving a reused slot.
bool drivesSlot(int slot);
// the bounds generation of the last presentation write to the slot, 0 before
// any: it moves only when the presented values do
double slotWritten(int slot);
// a slot whose client rewrites its style lanes each frame (live_style.cpp)
// `restyled`: a value its leaf record baked changed, so a slot that stays live
// republishes it
void setLiveStyle(int slot, bool live, bool restyled);
bool liveStyle(int slot);
// whether the slot's style was written since its last live refresh
void styleWritten(int slot);
bool liveRefreshCurrent(int slot);
void liveRefreshed(int slot);
}

#endif
