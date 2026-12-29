#ifndef PEACH_PAINT_BOX_POLICY_H_
#define PEACH_PAINT_BOX_POLICY_H_

#include "classify_policy.h"

namespace peach_paint {

struct BoxPlan {
    bool clips = false, ownClip = false, material = false, gradient = false;
    bool legacyShadow = false, contentShadow = false, clippedShadow = false;
    std::vector<int> silhouette;
};

bool paintClips(int slot);
bool paintOwnClip(int slot, bool clips);
bool paintLegacyShadow(int slot, bool ownClip);
bool preparePaintMaterial(int slot);
bool paintShadowSilhouette(int slot, std::vector<int>& links);
bool paintHasRadius(int slot);
int paintGradientCount(int slot);

// a caster whose content shadow holds only while every backdrop sampler under
// it is invisible or a captured native surface: drawNodeImpl chooses between it
// and the box's shadow every frame, so the walk classifies it again once one
// turns visible, and never retains it
inline std::vector<uint8_t> shadowBackdropWatches;
inline void shadowBackdropWatch(int slot, bool watch) {
    if (slot >= static_cast<int>(shadowBackdropWatches.size())) {
        if (!watch) return;
        shadowBackdropWatches.resize(slot + 1);
    }
    shadowBackdropWatches[slot] = watch;
}
inline bool shadowBackdropWatched(int slot) {
    return slot < static_cast<int>(shadowBackdropWatches.size()) && shadowBackdropWatches[slot];
}

inline BoxPlan planBoxPaint(int slot) {
    using namespace peach_scene;
    namespace store = peach_style_store;
    BoxPlan plan;
    plan.clips = paintClips(slot);
    plan.ownClip = paintOwnClip(slot,plan.clips);
    const auto& style = styleFacts(slot);
    const uint32_t pbits = style.policyBits;
    const bool glass = (pbits & kPolicyLiquidGlass) != 0;
    plan.material = preparePaintMaterial(slot);
    plan.gradient = paintGradientCount(slot) > 0;
    const bool boxShadow = store::boxShadowCount(slot) > 0;
    plan.legacyShadow = !boxShadow && paintLegacyShadow(slot,plan.ownClip);
    plan.clippedShadow = plan.legacyShadow && plan.ownClip && store::borderHasShadowPath(slot);
    if ((boxShadow || plan.legacyShadow) && !glass && !(pbits & kPolicyTenantBlur)) {
        const bool shadowPath = store::shadowCastsFromPath(slot,policyContext.dark);
        if (!policyStyle(slot,"_squircle").truthy() &&
            ((boxShadow && !plan.gradient && !store::borderFillVisible(slot) &&
              !paintHasRadius(slot) && (policyChild(slot) || policyKind(slot,"image"))) ||
             (plan.legacyShadow && !shadowPath))) {
            if (policyShadowNeedsBox(slot,true)) {
                if (plan.ownClip) plan.legacyShadow = false;
                else if (plan.legacyShadow) paintShadowSilhouette(slot,plan.silhouette);
            } else if (!policyShadowNeedsBox(slot,false)) {
                plan.contentShadow = true;
                plan.clippedShadow = plan.ownClip;
            } else if (plan.ownClip) plan.legacyShadow = false;
            else {
                if (plan.legacyShadow) paintShadowSilhouette(slot,plan.silhouette);
                // the sampler is invisible or a captured native surface: the
                // content shadow drawNodeImpl casts until one turns visible
                if (plan.silhouette.empty()) {
                    plan.contentShadow = true;
                    shadowBackdropWatch(slot,1);
                }
            }
        }
    }
    return plan;
}

}
#endif
