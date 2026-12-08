#ifndef PEACH_PAINT_REPLAY_OBSERVATION_H_
#define PEACH_PAINT_REPLAY_OBSERVATION_H_

#include "../pointer_lane.h"
#include "recorded_program.h"
#include "include/core/SkImage.h"
#include "include/core/SkPicture.h"
#include "../scene_table.h"
#include "src/core/SkCanvasPriv.h"
#include "src/core/SkDevice.h"
#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <vector>

namespace peach_replay {
// copied scalar evidence, plus the content each observed draw replayed, kept
// by identity while observation is armed so a debug pass can redraw the frame.
struct Row {
    int slot, tag;
    double frame;
    uintptr_t target, device;
    const char* kind;
    uint32_t identity;
    SkM44 ctm, deviceCtm;
    SkIRect clip;
    bool rectangular, antialiased;
    SkRect ink;
    double recordDpr, walkDpr;
};
extern std::vector<Row> rows;
inline int rowLimit = 0, frameLimit = 0, frames = 0, tagFilter = -1;
inline uintptr_t targetFilter = 0;
inline double lastFrame = NAN;
inline int dropped = 0;
extern std::unordered_map<uint32_t, sk_sp<SkPicture>> pictures;
extern std::unordered_map<uint32_t, sk_sp<SkImage>> images;
inline void clear() {
    rows.clear();
    pictures.clear();
    images.clear();
}
struct Context { double frame; int slot; bool presentation; };
inline Context context = {0, -1, false};
struct Scope {
    Context previous;
    bool active;
    Scope(double frame, int slot, bool presentation) : previous(context), active(rowLimit != 0) {
        if (active)
            context = {frame, slot, presentation && (previous.slot < 0 || previous.presentation)};
    }
    ~Scope() { if (active) context = previous; }
};
inline void configure(int limit, int frameCount, int tag, double target) {
    clear();
    rowLimit = std::clamp(limit, 0, 1024);
    frameLimit = std::clamp(frameCount, 0, 120);
    if (!frameLimit) rowLimit = 0;
    frames = dropped = 0;
    lastFrame = NAN;
    tagFilter = tag;
#if UINTPTR_MAX == UINT32_MAX
    targetFilter = std::isfinite(target) && target > 0 && target < std::ldexp(1.0, 32) ? static_cast<uintptr_t>(target) : 0;
#else
    targetFilter = reinterpret_cast<uintptr_t>(peach::lanePointer<void>(target));
#endif
}
inline void forget(int slot) {
    if (rows.empty()) return;
    rows.erase(std::remove_if(rows.begin(), rows.end(), [slot](const Row& row) {
        return row.slot == slot;
    }), rows.end());
}
inline bool accepts(SkCanvas* canvas, int slot) {
    if (!rowLimit || !context.presentation) return false;
    if (slot < 0) slot = context.slot;
    if (slot < 0 || !peach_scene::scene_integers) return false;
    const int tag = peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kTag];
    if (tag < 0 || (tagFilter >= 0 && tagFilter != tag)) return false;
    SkCanvas* target = peach_recorded::ProgramCanvas::target(canvas);
    if (!target->getSurface()) return false;
    const uintptr_t targetId = reinterpret_cast<uintptr_t>(target);
    if (targetFilter && targetFilter != targetId) return false;
    if (context.frame != lastFrame && frames >= frameLimit) return false;
    return true;
}
inline bool observe(SkCanvas* canvas, int slot, const char* kind, uint32_t identity,
                    const SkRect& ink, double recordDpr = NAN, double walkDpr = NAN) {
    if (!accepts(canvas, slot)) return false;
    if (slot < 0) slot = context.slot;
    const int tag = peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kTag];
    SkCanvas* target = peach_recorded::ProgramCanvas::target(canvas);
    const uintptr_t targetId = reinterpret_cast<uintptr_t>(target);
    if (context.frame != lastFrame) {
        if (frames >= frameLimit) return false;
        lastFrame = context.frame;
        frames++;
    }
    if (static_cast<int>(rows.size()) >= rowLimit) { dropped++; return false; }
    SkDevice* device = SkCanvasPriv::TopDevice(target);
    if (!device) return false;
    rows.push_back({slot, tag, context.frame, targetId, reinterpret_cast<uintptr_t>(device),
        kind, identity, canvas->getLocalToDevice(), device->localToDevice44(),
        device->devClipBounds(), device->isClipRect(), device->isClipAntiAliased(), ink, recordDpr, walkDpr});
    return true;
}
inline void observe(SkCanvas* canvas, int slot, const char* kind, const sk_sp<SkPicture>& picture) {
    if (observe(canvas, slot, kind, picture->uniqueID(), picture->cullRect()))
        pictures.try_emplace(picture->uniqueID(), picture);
}
// ink is the rectangle the whole image is drawn into
inline void observe(SkCanvas* canvas, int slot, const char* kind, const sk_sp<SkImage>& image,
                    const SkRect& ink, double recordDpr = NAN, double walkDpr = NAN) {
    if (observe(canvas, slot, kind, image->uniqueID(), ink, recordDpr, walkDpr)) images.try_emplace(image->uniqueID(), image);
}
}
#endif
