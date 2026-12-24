#include <cstdint>
#include "presentation_state.h"
#include "../scene_table.h"

using namespace peach_scene;

extern "C" int peach_scene_dirty(int slot, int kind, int geometry);

namespace {
// slots whose authored style holds a value only its client resolves: an
// Animated value, a live accessor or a hook-mutated style. the client rewrites
// their style lanes once per frame before the walk, so the walk presents them
// from lanes as it does a natively driven slot.
std::vector<int> liveTags;
std::vector<double> styleWrites, refreshedAt;

double inputStamp(int slot) {
    return slot >= 0 && slot < static_cast<int>(styleWrites.size()) ? styleWrites[slot] : 0;
}

bool current(int slot) {
    return slot >= 0 && slot < static_cast<int>(liveTags.size()) && scene_integers &&
        liveTags[slot] >= 0 && liveTags[slot] == scene_integers[slot * kI32Stride + kTag];
}
}  // namespace

namespace peach_animation {
void setLiveStyle(int slot, bool live, bool restyled) {
    if (slot < 0 || !scene_integers) return;
    if (live && restyled && current(slot)) peach_scene_dirty(slot, 1, 0);
    if (slot >= static_cast<int>(liveTags.size())) {
        if (!live) return;
        liveTags.resize(slot + 1, -1);
    }
    liveTags[slot] = live ? scene_integers[slot * kI32Stride + kTag] : -1;
}

bool liveStyle(int slot) { return current(slot); }

void styleWritten(int slot) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(styleWrites.size())) styleWrites.resize(slot + 1, 0);
    ++styleWrites[slot];
}

bool liveRefreshCurrent(int slot) {
    return slot >= 0 && slot < static_cast<int>(refreshedAt.size()) && refreshedAt[slot] == inputStamp(slot);
}

void liveRefreshed(int slot) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(refreshedAt.size())) refreshedAt.resize(slot + 1, -1);
    refreshedAt[slot] = inputStamp(slot);
}

}  // namespace peach_animation
