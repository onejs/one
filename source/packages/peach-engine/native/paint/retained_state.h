#ifndef PEACH_PAINT_RETAINED_STATE_H_
#define PEACH_PAINT_RETAINED_STATE_H_

#include <cstdint>

#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace peach_paint {

// a non-striped offscreen backing holds its box whole while the paint walk clips
// to the viewport; past this many screens, direct replay beats offscreen memory.
constexpr double kMaxSingleBackingScreens = 2.0;

// destination pixels keep their backdrop key in the retained record. they
// cannot share the local-space picture store's transform-independent identity.
struct DestinationPixels {
    sk_sp<SkImage> image;
    double bytes = 0;
};

// authored mutations and changes of presentation ownership invalidate the
// retained program. native samples only update its live scene inputs.
void retainedChanged(int slot);
// a layout commit moved or resized the node: its program records again, and
// the intrinsic ink parameters, which key their own size and whose layout
// matrix the commit resolves, stay
void retainedGeometryChanged(int slot);
void retainedOrderChanged(int slot);
uint64_t retainedSubtreeRevision(int slot);
// moves when paint at or under the slot may reach differently, not when a box only moves
double subtreeExtentRevision(int slot);
bool setForegroundWhiteMix(int slot, float amount);
float foregroundWhiteMix(int slot);
bool hasAnyForegroundWhiteMix();
}

#endif
