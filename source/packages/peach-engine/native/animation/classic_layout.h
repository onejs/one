#ifndef PEACH_ANIMATION_CLASSIC_LAYOUT_H_
#define PEACH_ANIMATION_CLASSIC_LAYOUT_H_

#include <cmath>
#include <limits>
#include <vector>

#include "../scene_transform.h"
#include "../scene_table.h"
#include "../paint/retained_state.h"

namespace peach_classic_layout {
using namespace peach_scene;

struct Entry {
    bool live = false;
    int tag = -1;
    int activeIndex = -1;
    double from[4] = {};
    double target[4] = {};
    double start = 0;
    double duration = 0;
    int easing = 0;
    double lastTimestamp = std::numeric_limits<double>::quiet_NaN();
    double last[4] = {};
};

inline std::vector<Entry> entries;
inline std::vector<int> activeSlots;
inline double lastTimestamp = std::numeric_limits<double>::quiet_NaN();
// a separate exact integer range from the compositor's presentation driver.
inline double boundsGeneration = -4503599627370496.0;
// an entry eased kEasingPresentation follows this progress, which its driver
// publishes each frame, rather than its own clock
constexpr int kEasingPresentation = 5;
inline double presentationProgress = 0;

inline bool active(int slot) {
    return slot >= 0 && static_cast<size_t>(slot) < entries.size() &&
        entries[slot].live && scene_integers &&
        scene_integers[slot * kI32Stride + kTag] == entries[slot].tag;
}

inline double ease(double t, int type) {
    switch (type) {
        case 1: return t;
        case 2: return t * t;
        case 3: return t * (2 - t);
        case 4:
            if (t >= 1) return 1;
            return 1 - std::exp(-6 * t) * std::cos(t * 3.141592653589793 * 2);
        default: return t < 0.5 ? 2 * t * t : -1 + (4 - 2 * t) * t;
    }
}

inline void changed(int slot) {
    const double generation = --boundsGeneration;
    for (int current = slot; current >= 0;
         current = scene_integers[current * kI32Stride + kParent])
        const_cast<double*>(scene_doubles)[current * kF64Stride + kBoundsGen] = generation;
}

inline bool sample(int slot, double timestamp, double* out) {
    if (!active(slot)) return false;
    Entry& entry = entries[slot];
    const bool presentation = entry.easing == kEasingPresentation;
    double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
    int32_t* ints = const_cast<int32_t*>(scene_integers) + slot * kI32Stride;
    if (presentation) {
        timestamp = presentationProgress;
        bool targetMoved = false;
        for (int index = 0; index < 4; index++) {
            if (entry.target[index] != d[kX + index]) {
                entry.target[index] = d[kX + index];
                targetMoved = true;
            }
        }
        if (targetMoved) {
            if (ints[kFlags] & kTextNode) {
                entry.from[2] = entry.target[2];
                entry.from[3] = entry.target[3];
            }
            entry.lastTimestamp = std::numeric_limits<double>::quiet_NaN();
        }
    }
    if (timestamp == entry.lastTimestamp) {
        for (int index = 0; index < 4; index++) out[index] = entry.last[index];
        return true;
    }
    entry.lastTimestamp = timestamp;
    const double elapsed = timestamp - entry.start;
    const bool terminal = presentation ? presentationProgress >= 1 : elapsed >= entry.duration;
    const double eased = terminal ? 1 : presentation ? presentationProgress : ease(elapsed / entry.duration, entry.easing);
    bool differs = ((ints[kFlags] & kPresentedBox) != 0) == terminal;
    for (int index = 0; index < 4; index++) {
        const double value = terminal ? entry.target[index] :
            entry.from[index] + (entry.target[index] - entry.from[index]) * eased;
        out[index] = value;
        entry.last[index] = value;
        differs = differs || d[kPresentedX + index] != value;
        d[kPresentedX + index] = value;
    }
    if (terminal) ints[kFlags] &= ~kPresentedBox;
    else ints[kFlags] |= kPresentedBox;
    refreshResolvedMatrices(slot, out[2], out[3]);
    if (differs) changed(slot);
    return true;
}

inline void setPresentationProgress(double progress) {
    presentationProgress = progress;
    lastTimestamp = std::numeric_limits<double>::quiet_NaN();
}

inline void sampleAll(double timestamp) {
    if (timestamp == lastTimestamp) return;
    lastTimestamp = timestamp;
    double out[4];
    for (int slot : activeSlots) sample(slot, timestamp, out);
}

inline void clear(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= entries.size()) return;
    const bool owned = active(slot);
    const int index = entries[slot].activeIndex;
    if (index >= 0) {
        const int last = activeSlots.back();
        activeSlots[index] = last;
        entries[last].activeIndex = index;
        activeSlots.pop_back();
    }
    entries[slot] = Entry();
    lastTimestamp = std::numeric_limits<double>::quiet_NaN();
    if (!owned) return;
    int32_t* ints = const_cast<int32_t*>(scene_integers) + slot * kI32Stride;
    double* d = const_cast<double*>(scene_doubles) + slot * kF64Stride;
    ints[kFlags] &= ~kPresentedBox;
    refreshResolvedMatrices(slot, d[kWidth], d[kHeight]);
    changed(slot);
    peach_paint::retainedChanged(slot);
}
inline void set(
    int slot, double start, double duration, int easing,
    double fromX, double fromY, double fromWidth, double fromHeight,
    double targetX, double targetY, double targetWidth, double targetHeight) {
    if (slot < 0 || !scene_integers) return;
    if (static_cast<size_t>(slot) >= entries.size()) entries.resize(slot + 1);
    Entry& entry = entries[slot];
    if (!entry.live) {
        entry.activeIndex = static_cast<int>(activeSlots.size());
        activeSlots.push_back(slot);
    }
    entry.live = true;
    entry.tag = scene_integers[slot * kI32Stride + kTag];
    entry.start = start;
    entry.duration = duration;
    entry.easing = easing;
    entry.lastTimestamp = std::numeric_limits<double>::quiet_NaN();
    entry.from[0] = fromX; entry.from[1] = fromY;
    entry.from[2] = fromWidth; entry.from[3] = fromHeight;
    entry.target[0] = targetX; entry.target[1] = targetY;
    entry.target[2] = targetWidth; entry.target[3] = targetHeight;
    lastTimestamp = std::numeric_limits<double>::quiet_NaN();
    peach_paint::retainedChanged(slot);
}

}  // namespace peach_classic_layout

#endif
