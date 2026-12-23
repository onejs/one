#ifndef PEACH_PAINT_MASKED_VIEW_H_
#define PEACH_PAINT_MASKED_VIEW_H_

#include "boundary_policy.h"
#include "../core/style/effect_style.h"

namespace peach_paint {

inline bool containsGlass(int slot) {
    using namespace peach_scene;
    if (peach_style_store::effectRecord(slot).glass) return true;
    for (int child = policyInteger(slot, kFirstChild); child >= 0; child = policyInteger(child, kNextSibling))
        if (!policyRawText(child) && containsGlass(child)) return true;
    return false;
}

// the paint bits a masked view's content layer reads: a view mask, content
// that samples the backdrop, and content whose blur or glass starts from beneath
inline int maskedViewBits(int slot) {
    using namespace peach_scene;
    int bits = (nodeFacts(slot).flags & kNodeViewMask) ? kPaintViewMask : 0;
    for (int child = policyInteger(slot, kFirstChild); child >= 0; child = policyInteger(child, kNextSibling)) {
        if (policyRawText(child) || (nodeFacts(child).flags & kNodeMaskSlot) || !policySamplesBackdrop(child)) continue;
        bits |= kPaintMaskSamplesBackdrop;
        if (peach_style_store::backdropSubtreeReads(child) ||
            (!(bits & kPaintViewMask) && containsGlass(child)))
            return bits | kPaintMaskSeedsBackdrop;
    }
    return bits;
}

}  // namespace peach_paint
#endif
