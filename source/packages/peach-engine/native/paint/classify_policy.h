#ifndef PEACH_PAINT_CLASSIFY_POLICY_H_
#define PEACH_PAINT_CLASSIFY_POLICY_H_

#include "boundary_policy.h"
#include "glass_facts.h"
#include "masked_view.h"
#include "../core/style/transform_style.h"

namespace peach_paint {

struct PaintClassification {
    int kind = peach_scene::kKindBox, bits = 0;
    int actions = 0;
    int8_t layerHost = -1;
    int8_t clips = -1;
};

// a childless node holding its own string, or a field showing its placeholder
// in place of its children's empty text, draws it as a text does
// (drawNodeImpl), with its box beneath; the kinds that draw something of
// their own besides keep javascript's draw
inline bool paintStringKind(int slot) {
    return !policyKind(slot, "text") && !policyKind(slot, "image") && !policyKind(slot, "svg-root") &&
        !policyKind(slot, "lottie") && !policyKind(slot, "scrollview") &&
        !policyKind(slot, "masked-view") && !policyKind(slot, "portal-view") &&
        !policyKind(slot, "portal-host");
}
inline bool paintHoldsString(int slot) {
    return (nodeFacts(slot).flags & kNodeTextContent) &&
        (!policyChild(slot) || (nodeFacts(slot).flags & kNodePlaceholder));
}

inline bool plainPaintKey(int slot, const char* name, uint32_t flag) {
    const auto* key = styleFacts(slot).key(paintField(name));
    return !key || (key->flags & flag);
}

inline bool authoredPaintKey(int slot, const char* name) {
    const auto* key = styleFacts(slot).key(paintField(name));
    return key && !(key->flags & kKeyNullish);
}

inline bool paintTransformLength(int slot) {
    return (styleFacts(slot).policyBits & kPolicyTransformNonEmpty) != 0;
}

inline bool paintOtherChildren(int slot) {
    return (styleFacts(slot).flags & kMirrorChildren) != 0;
}

inline bool paintPinsStyle(int slot) {
    return (styleFacts(slot).policyBits & kPolicySchemePinned) != 0;
}

inline bool paintSwiftFrame(int slot) {
    const auto* sf = findStyleFacts(slot);
    return sf && !sf->keys.empty() && policyKind(slot, "view") &&
        policyTrue(policyStyle(slot, "_swiftUILayout")) && !policyChild(slot);
}

inline bool paintOpacityDynamic(int slot, const PaintStyleFacts& style) {
    return (style.flags & kOpacityLane) ||
        (style.policyBits & kPolicyOpacityDriven) ||
        (policyInteger(slot, peach_scene::kFlags) & peach_scene::kPresentationStyle);
}

inline bool paintClassificationSizeFree(int slot, int kind) {
    using namespace peach_scene;
    if (kind == kKindSkip) return true;
    if (kind != kKindBox && kind != kKindHost && kind != kKindMaskedView) return false;
    return (policyKind(slot, "view") || policyKind(slot, "masked-view")) &&
        policyNumber(slot, kWidth) > 0 && policyNumber(slot, kHeight) > 0 &&
        !paintTransformLength(slot) && policyNumber(slot, kOpacity) == 1 &&
        !paintOpacityDynamic(slot, styleFacts(slot));
}

bool paintVisibleAnimation(int slot);
int paintNodeSkips(int slot, int display = -1);
bool sourceHidden(int slot);
bool paintNegctlMoves(int slot);
bool paintPotentialColor(const PaintValue& value);

template <typename BuildBox>
inline PaintClassification classifyPaintWith(int slot, BuildBox&& buildBox) {
    using namespace peach_scene;
    PaintClassification out;
    const auto& facts = nodeFacts(slot);
    const auto& style = styleFacts(slot);
    const uint32_t kind = facts.kind;
    constexpr uint32_t kKindSvgField = paintField("svg-root");
    constexpr uint32_t kKindLottieField = paintField("lottie");
    constexpr uint32_t kKindMaskedField = paintField("masked-view");
    constexpr uint32_t kKindRootField = paintField("root");
    const bool view = kind == kKindViewField, text = kind == kKindTextField,
        image = kind == kKindImageField, svg = kind == kKindSvgField,
        lottie = kind == kKindLottieField,
        masked = kind == kKindMaskedField;
    // a glass container replays its id-carrying members' content, so neither hosts a layer
    bool glassMember = (style.policyBits & kPolicyGlassContainer) != 0;
    if (!glassMember && (style.policyBits & (kPolicyLiquidGlass | kPolicyGlassEffectId)) ==
                            (kPolicyLiquidGlass | kPolicyGlassEffectId))
        for (int parent = policyParent(slot); parent >= 0 && !glassMember; parent = policyParent(parent))
            glassMember = (styleFacts(parent).policyBits & kPolicyGlassContainer) != 0;
    int display = -1;
    const int skip = (facts.flags & (kNodeHidden | kNodeDetached))
        ? 1
        : paintNodeSkips(slot, (display = peach_style_store::visualDisplay(slot)));
    if (skip == 1) out.kind = kKindSkip;
    else {
        // a contents box and the reconciler's root draw only their children,
        // from their own origin less their scroll (drawNodeImpl)
        const bool textual = text || (paintHoldsString(slot) && paintStringKind(slot));
        if (display == 2 || kind == kKindRootField ||
            (view && policyNumber(slot,kOpacity) <= 0 &&
             !paintOpacityDynamic(slot, style) && !paintVisibleAnimation(slot))) out.kind = skip ? kKindSkip : kKindBox;
        else {
            const int boxBits = buildBox();
            if (boxBits < 0) out.actions |= 1;
            else {
                // promoted nodes still keep their box paint bits so promotion policy reads real fill/border/shadow state
                out.bits = boxBits;
                out.clips = (boxBits & kPaintClip) != 0 ? 1 : 0;
                if (skip) {
                    out.kind = kKindSkip;
                } else if (masked) {
                    out.kind = kKindMaskedView;
                } else if (svg || lottie || facts.pictureContents) {
                    out.kind = kKindPicture;
                } else if (textual) {
                    out.kind = kKindText;
                } else if (image || facts.imageContents) {
                    out.kind = kKindImage;
                } else if (!glassMember && policyChild(slot)) {
                    const bool host = policyLayerHostReason(slot) != 0;
                    out.layerHost = host ? 1 : 0;
                    out.kind = host ? kKindHost : kKindBox;
                } else {
                    out.kind = kKindBox;
                }
                if (!skip && masked) out.bits |= maskedViewBits(slot);
            }
        }
    }
    if (paintClassificationSizeFree(slot, skip == 2 ? kKindBox : out.kind)) out.bits |= kPaintSizeFree;
    if (out.kind == kKindBox && paintSwiftFrame(slot)) out.bits |= kPaintSwiftUIFrame;
    return out;
}

inline PaintClassification classifyPaint(int slot, int boxBits) {
    return classifyPaintWith(slot, [boxBits] { return boxBits; });
}

}
#endif
