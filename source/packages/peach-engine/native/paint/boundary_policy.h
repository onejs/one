#ifndef PEACH_PAINT_BOUNDARY_POLICY_H_
#define PEACH_PAINT_BOUNDARY_POLICY_H_

#include "paint_facts.h"
#include "glass_resolve.h"
#include "../core/node_record_columns.h"
#include "../core/scene_slots.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "../scene_table.h"
#include "../core/style/backdrop_style.h"
#include "../core/style/effect_style.h"
#include "../core/style/layout_style.h"
#include "../core/style/visual_style.h"
#include "../core/style/style_store.h"

bool peach_glass_program_has_adaptive_ink(int slot, double tag);
int peach_glass_program_uikit_material(int slot, double tag);
bool peach_glass_any_recorded();
bool peach_glass_recorded(int slot);

namespace peach_paint {

struct PaintPolicyContext {
    bool retainContent = false, rowRaster = false, transitionActive = false;
    bool android = false, dark = false, reduceTransparency = false, increaseContrast = false;
    bool flattensGroups = false, elevationShadow = false;
    bool imageFade = false, swiftUIImagePixelSnap = false, rootRtl = false;
    bool unpinnedDark = false;
    int pinnedOverride = 0;
    double deviceScale = 1.0;
    double frameTime = 0;
    bool noBackdrop = false;
    bool negctlEnabled = false;
    uint32_t personality = 0;
    std::string negctlTarget;
    double glassTintAmount = 0.5;

    bool usesLegacyShadows() const { return !android; }
};
inline PaintPolicyContext policyContext;
constexpr int kGlassAppearanceTint = 1 << 0;
constexpr int kGlassAppearanceMaterial = 1 << 1;
constexpr int kGlassAppearanceContrast = 1 << 2;
int setGlassAppearance(double tint, bool reduceTransparency, bool increaseContrast);
void glassSlotsInRoot(int rootSlot, std::vector<int>& out);
void tenantGlassSlotsInRoot(int rootSlot, std::vector<int>& out);
void glassDamageOutsets(int slot, double w, double h, double out[4]);
int walkPinnedColorScheme();
bool effectiveDark();
void syncPaintContext();
double currentPaintEpoch();
void syncClassificationContext(double surfaceHandle, bool inPaintContext);
void setPinnedColorSchemeOverride(int scheme);
void setUnpinnedDark(bool dark);

struct ScopedPaintDevice {
    bool active = false;
    bool prevPaintsAndroid = false;
    int prevPersonality = 0;
    bool prevPolicyAndroid = false;
    double prevDeviceScale = 1.0;
    double prevDeviceWidth = 0;
    double prevDeviceHeight = 0;
    double prevPaintDeviceScale = 1.0;

    ScopedPaintDevice(bool enabled, bool android, double width, double height, double deviceScale);
    ~ScopedPaintDevice();
};
inline const PaintValue& policyStyle(int slot, uint32_t field) {
    static const PaintValue empty;
    const auto* key = styleFacts(slot).key(field);
    return key ? key->value : empty;
}
PEACH_PAINT_FIELD_INLINE const PaintValue& policyStyle(int slot, const char* name) {
    return policyStyle(slot, paintField(name));
}
inline int policyInteger(int slot, int field) {
    return peach_scene::scene_integers[slot * peach_scene::kI32Stride + field];
}
inline double policyNumber(int slot, int field) {
    return peach_scene::scene_doubles[slot * peach_scene::kF64Stride + field];
}
inline bool policyKind(int slot, uint32_t field) { return nodeFacts(slot).kind == field; }
PEACH_PAINT_FIELD_INLINE bool policyKind(int slot, const char* kind) {
    return policyKind(slot, paintField(kind));
}
inline bool policyTrue(const PaintValue& value) { return value.kind == kBoolean && value.number == 1; }
PEACH_PAINT_FIELD_INLINE bool policyLayoutFlag(int slot, const char* name) {
    return peach_style_store::layoutStyleFlag(slot, paintField(name));
}
inline bool policyText(const PaintValue& value, const char* text) { return value.kind == kString && value.text == text; }
inline bool policyChild(int slot) { return policyInteger(slot, peach_scene::kFirstChild) >= 0; }
inline int policyParent(int slot) { return policyInteger(slot, peach_scene::kParent); }
inline bool policyRawText(int slot) { return policyInteger(slot, peach_scene::kTextRole) == peach_scene::kTextFragment; }
inline bool policyKeyFlag(int slot, uint32_t field, uint32_t flag) {
    const auto* key = styleFacts(slot).key(field);
    return key && (key->flags & flag);
}
PEACH_PAINT_FIELD_INLINE bool policyKeyFlag(int slot, const char* name, uint32_t flag) {
    return policyKeyFlag(slot, paintField(name), flag);
}

inline int inheritedInterfaceStyle(int slot) {
    for (int current = slot; current >= 0; current = policyParent(current)) {
        const int style = peach_style_store::visualInterfaceStyle(current);
        if (style) return style;
    }
    return 0;
}

inline bool policyGlassDark(int slot) {
    const int style = inheritedInterfaceStyle(slot);
    return style ? style == 2 : effectiveDark();
}

inline bool policyGlassMaterial(int slot) {
    const auto& glass = policyStyle(slot, "_liquidGlass");
    const auto& material = glass.get("material");
    const auto& tint = glass.get("glassTint");
    return material.truthy() && (!tint.truthy() ||
           (tint.kind == kArray && tint.elements.size() > 3 &&
            tint.elements[3].kind == kNumber && tint.elements[3].number == 0)) &&
           !policyContext.reduceTransparency && !policyContext.increaseContrast &&
           (!policyText(material, "regular") || policyContext.glassTintAmount == 0.5);
}

inline int policyAdaptiveGlassStep(int slot, int parentGlass, bool throughPreserved = false) {
    const uint32_t pbits = styleFacts(slot).policyBits;
    if ((pbits & kPolicyPreserveGlassFg) && !throughPreserved) return -1;
    const auto native = peach_core_scene::controllerGlass(slot);
    if (!native.empty() && !std::isnan(native[peach_glass_resolve::fieldOffset(
            peach_glass_resolve::Field::AdaptiveForeground)]))
        return slot;
    if (pbits & kPolicyLiquidGlass) {
        const auto& glass = policyStyle(slot, "_liquidGlass");
        if (glass.get("adaptiveForeground").truthy())
            return throughPreserved || !policyGlassMaterial(slot) ? slot : -1;
    } else if (peach_core_scene::sceneReplayed(slot) &&
        peach_glass_program_has_adaptive_ink(slot, policyInteger(slot, peach_scene::kTag)))
        return slot;
    return parentGlass;
}

inline int policyAdaptiveGlass(int slot, bool throughPreserved = false) {
    if (liveGlassStyleCount == 0 && !peach_glass_any_recorded()) return -1;
    for (int current = slot; current >= 0; current = policyParent(current)) {
        const int step = policyAdaptiveGlassStep(current, -2, throughPreserved);
        if (step != -2) return step;
    }
    return -1;
}

inline uint32_t policyGlassLabel(int slot) {
    if (liveGlassStyleCount == 0) return 0;
    for (int current = slot; current >= 0; current = policyParent(current)) {
        const uint32_t pbits = styleFacts(current).policyBits;
        if (pbits & kPolicyPreserveGlassFg) return 0;
        if (!(pbits & kPolicyLiquidGlass)) continue;
        const auto& glass = policyStyle(current, "_liquidGlass");
        if (!glass.get("adaptiveForeground").truthy()) continue;
        if (!policyGlassMaterial(current)) return 0;
        const auto& scheme = glass.get("colorScheme");
        const bool dark = policyText(scheme, "dark") || (policyText(scheme, "auto") && policyGlassDark(current));
        return dark ? 0xffffffff : 0xff000000;
    }
    return 0;
}

// an image draws its own colors unless it has a tint, and a lottie always does
inline bool policyTakesInk(int slot) {
    return policyKind(slot, "image") ? policyTrue(nodeProps(slot).get("__hasTint")) : !policyKind(slot, "lottie");
}

inline void policyGlassInk(int slot, int& glassOut, uint32_t& labelOut) {
    glassOut = -1;
    labelOut = 0;
    if (liveGlassStyleCount == 0 && !peach_glass_any_recorded()) return;
    for (int current = slot; current >= 0; current = policyParent(current)) {
        const uint32_t pbits = styleFacts(current).policyBits;
        if (pbits & kPolicyPreserveGlassFg) return;
        const auto native = peach_core_scene::controllerGlass(current);
        if (!native.empty() && !std::isnan(native[peach_glass_resolve::fieldOffset(
                peach_glass_resolve::Field::AdaptiveForeground)])) {
            glassOut = current;
            return;
        }
        if (pbits & kPolicyLiquidGlass) {
            const auto& glass = policyStyle(current, "_liquidGlass");
            if (glass.get("adaptiveForeground").truthy()) {
                if (!policyGlassMaterial(current)) {
                    glassOut = current;
                } else {
                    const auto& scheme = glass.get("colorScheme");
                    const bool dark = policyText(scheme, "dark") ||
                        (policyText(scheme, "auto") && policyGlassDark(current));
                    labelOut = dark ? 0xffffffff : 0xff000000;
                }
                return;
            }
        } else if (peach_core_scene::sceneReplayed(current) &&
            peach_glass_program_has_adaptive_ink(current, policyInteger(current, peach_scene::kTag))) {
            glassOut = current;
            return;
        }
    }
}

inline bool policyReadsBackdrop(int slot, bool includeRecordedGlass = true) {
    return peach_style_store::backdropStyleReads(slot,slot,
        ((styleFacts(slot).policyBits & kPolicyGlassMaterialTint) ? 1 : 0) |
        (nodeFacts(slot).flags & kNodeLiveCapture ? 2 : 0)) ||
        (includeRecordedGlass && peach_glass_recorded(slot));
}

// a color matrix that also says what it leaves where nothing is under it: a group can hold it, and
// cast its shadow, without a copy of what is behind the group
inline bool policyInkStandsAlone(int slot) {
    const auto& backdrop = peach_style_store::backdropRecord(slot);
    const auto& effect = peach_style_store::effectRecord(slot);
    return backdrop.matrix && backdrop.matrixCoverage[3] > 1.5 && !backdrop.legacy && !backdrop.plus &&
           !backdrop.warpReadsBackdrop() && peach_style_store::backdropSigma(slot) <= 0 &&
           !effect.glass && !effect.tenantBlur;
}

inline bool policySourceLive(const PaintValue& source) {
    const auto& uri = source.kind == kString ? source :
        source.get("uri").kind != kUndefined && source.get("uri").kind != kNull ? source.get("uri") : source.get("default");
    return uri.kind == kString && uri.text.rfind("live:", 0) == 0;
}

inline bool policyLiveImage(int slot) {
    if (nodeFacts(slot).kind != paintField("image")) return false;
    const auto& props = nodeProps(slot);
    const auto& source = props.get("source");
    return policySourceLive(source.kind != kUndefined && source.kind != kNull ? source : props.get("src"));
}

inline bool policySamplesItself(int slot, bool capturedContent, bool includeRecordedGlass = true,
                               bool includeLiveImages = true) {
    const auto& props = nodeProps(slot);
    return (props.get("__peachNativeSurfaceId").kind == kString &&
            !(capturedContent && policyTrue(props.get("__peachNativeSurfaceCapture")))) ||
           policyReadsBackdrop(slot, includeRecordedGlass) ||
           (includeLiveImages && policyLiveImage(slot));
}

int policyMirrorSource(int slot);

inline bool policyContainsBackdrop(int slot, bool capturedContent,
                                   bool includeLiveImages, std::vector<uint32_t>& stamps, uint32_t stamp,
                                   bool* sawMirror = nullptr, bool standingInk = true) {
    using namespace peach_scene;
    if (slot < 0) return false;
    if (size_t(slot) >= stamps.size()) stamps.resize(size_t(slot) + 1, 0);
    if (stamps[size_t(slot)] == stamp) return false;
    stamps[size_t(slot)] = stamp;
    if (capturedContent && policyNumber(slot, kOpacity) == 0) return false;
    if ((standingInk || !policyInkStandsAlone(slot)) &&
        policySamplesItself(slot, capturedContent, true, includeLiveImages)) return true;
    for (int child = policyInteger(slot, kFirstChild); child >= 0; child = policyInteger(child, kNextSibling))
        if (!policyRawText(child) &&
            policyContainsBackdrop(child, capturedContent, includeLiveImages, stamps, stamp, sawMirror, standingInk)) return true;
    const int source = policyMirrorSource(slot);
    if (source < 0) return false;
    if (sawMirror) *sawMirror = true;
    for (int at = policyParent(slot); at >= 0; at = policyParent(at)) if (at == source) return false;
    return policyContainsBackdrop(source, capturedContent, includeLiveImages, stamps, stamp, sawMirror, standingInk);
}

inline bool policySamplesBackdrop(int slot, bool capturedContent = false, bool* sawMirror = nullptr,
                                  bool includeLiveImages = true, bool standingInk = true) {
    static std::vector<uint32_t> stamps;
    static uint32_t stamp = 0;
    if (++stamp == 0) {
        std::fill(stamps.begin(), stamps.end(), 0);
        stamp = 1;
    }
    return policyAdaptiveGlass(slot) >= 0 ||
           policyContainsBackdrop(slot, capturedContent, includeLiveImages, stamps, stamp, sawMirror, standingInk);
}

// whether what a caster holds keeps its shadow from following the shapes in it
inline bool policyShadowNeedsBox(int slot, bool capturedContent) {
    return policySamplesBackdrop(slot, capturedContent, nullptr, true, false);
}

inline bool policyTextInputSubtree(int slot) {
    if (textInputSlots.empty()) return false;
    for (const int ti : textInputSlots) {
        // a SwiftUI or UIKit field carries the fact, not the prop
        if (!(nodeFacts(ti).flags & kNodeTextInput) && !policyTrue(nodeProps(ti).get("_isTextInput"))) continue;
        if (ti == slot) return true;
        if (policyRawText(ti)) continue;
        for (int at = policyParent(ti); at >= 0; at = policyParent(at)) {
            if (at == slot) return true;
            if (policyRawText(at)) break;
        }
    }
    return false;
}

constexpr uint32_t kKindViewField = paintField("view");
constexpr uint32_t kKindTextField = paintField("text");
constexpr uint32_t kKindImageField = paintField("image");
constexpr uint32_t kKindScrollViewField = paintField("scrollview");

inline bool policyScrollContent(int slot) {
    const int parent = policyParent(slot);
    return nodeFacts(slot).kind == kKindViewField && parent >= 0 &&
           nodeFacts(parent).kind == kKindScrollViewField && policyChild(slot);
}

constexpr double kMaxRetainedLayoutArea = 400000;
inline bool policyWithinRetainedArea(int slot) {
    const double width = policyNumber(slot, peach_scene::kWidth), height = policyNumber(slot, peach_scene::kHeight);
    return !width || !height || width * height <= kMaxRetainedLayoutArea;
}

inline bool policyAutoRetainedBase(int slot, bool ancestor = true) {
    const auto& node = nodeFacts(slot);
    if (node.kind != kKindViewField || (node.flags & kNodeLiveCapture) || !policyChild(slot)) return false;
    const auto& style = styleFacts(slot);
    constexpr uint32_t kDisqualify = kPolicyLayoutOnly | kPolicyOverflowScroll |
        kPolicyBackdropFilter | kPolicyLiquidGlass | kPolicyTenantBlur;
    if ((style.policyBits & kDisqualify) || (ancestor && (style.policyBits & kPolicyRepaintFalse)))
        return false;
    if (!policyContext.rowRaster &&
        ((style.flags & kAnimatedStyle) ||
         (style.policyBits & (kPolicyHasAnimatedValue | kPolicyOpacityNonOne)) ||
         peach_style_store::transformActive(slot)))
        return false;
    if (peach_style_store::visualDisplay(slot) == 1) return false;
    const int parent = policyParent(slot);
    return (parent < 0 || nodeFacts(parent).kind != kKindScrollViewField) && policyWithinRetainedArea(slot);
}

struct FlushScrollMemo {
    std::vector<uint32_t> stamp;
    std::vector<uint8_t> value;  // 0 = false, 1 = true
    uint32_t epoch = 0;
    bool active = false;
    void begin() {
        active = true;
        if (++epoch == 0) {
            std::fill(stamp.begin(), stamp.end(), 0);
            epoch = 1;
        }
    }
    void end() { active = false; }
    // past retained scroll content only a promotion or the scroll field decides, as the walk does
    static bool scrollFieldAbove(int slot, int depth) {
        for (; slot >= 0 && depth < 64; slot = policyParent(slot), ++depth) {
            if (nodeFacts(slot).flags & kNodePromoted) return false;
            if (nodeFacts(slot).kind == kKindScrollViewField) return true;
        }
        return false;
    }
    bool compute(int slot, int depth = 0) {
        if (slot < 0 || depth >= 64) return false;
        if (static_cast<size_t>(slot) < stamp.size() && stamp[slot] == epoch)
            return value[slot] != 0;
        bool result = false;
        if (nodeFacts(slot).flags & kNodePromoted) {
            result = false;
        } else if (nodeFacts(slot).kind == kKindScrollViewField) {
            result = true;
        } else if (policyContext.retainContent && policyScrollContent(slot)) {
            result = policyContext.rowRaster && scrollFieldAbove(policyParent(slot), depth + 1);
        } else if (policyAutoRetainedBase(slot)) {
            result = false;
        } else {
            result = compute(policyParent(slot), depth + 1);
        }
        if (static_cast<size_t>(slot) >= stamp.size()) {
            const size_t next = std::max<size_t>(static_cast<size_t>(slot) + 1, paintNodeFacts.size());
            stamp.resize(next, 0);
            value.resize(next, 0);
        }
        stamp[slot] = epoch;
        value[slot] = result ? 1 : 0;
        return result;
    }
};
inline FlushScrollMemo flushScrollMemo;

inline bool policyUnretainedScrollAncestor(int slot) {
    if (flushScrollMemo.active) return flushScrollMemo.compute(policyParent(slot));
    bool checkRetained = true;
    for (int current = policyParent(slot), depth = 0; current >= 0 && depth < 64;
         current = policyParent(current), ++depth) {
        if (nodeFacts(current).flags & kNodePromoted) return false;
        if (nodeFacts(current).kind == kKindScrollViewField) return true;
        if (checkRetained) {
            if (policyContext.retainContent && policyScrollContent(current)) {
                if (!policyContext.rowRaster) return false;
                checkRetained = false;
            } else if (policyAutoRetainedBase(current)) return false;
        }
    }
    return false;
}

inline bool policyAutoRetained(int slot) {
    return policyAutoRetainedBase(slot, false) && policyUnretainedScrollAncestor(slot) && !policyTextInputSubtree(slot);
}

inline bool policyHasDirectViewInk(const PaintNodeFacts& facts, uint32_t policyBits) {
    if ((facts.flags & (kNodeTextInput | kNodeTextContent | kNodePlaceholder |
                        kNodeFileImage | kNodeSymbolNamed)) ||
        facts.pictureContents || facts.imageContents ||
        facts.webViewCapture || facts.canvasOutline)
        return true;
    return (policyBits & kDecorationInk) != 0;
}

inline bool policyNoInkChild(int slot) {
    using namespace peach_scene;
    const auto& f = nodeFacts(slot);
    const auto& s = styleFacts(slot);
    if ((f.flags & (kNodeMaskSlot | kNodeLayoutAnimation | kNodeExternalPaint)) ||
        s.laneIdentity || (s.flags & kLiveStyle))
        return false;
    if (policyNumber(slot, kOpacity) <= 0 || (f.flags & (kNodeHidden | kNodeDetached)) ||
        policyText(policyStyle(slot, "display"), "none"))
        return true;
    constexpr int kOwnInk = kPaintBorder | kPaintShadow | kPaintOutline | kPaintGlass | kPaintMaterial;
    return (policyNumber(slot, kWidth) <= 0 || policyNumber(slot, kHeight) <= 0) &&
           policyInteger(slot, kFirstChild) < 0 &&
           !(policyInteger(slot, kFlags) & kDamageOutsets) &&
           !(policyInteger(slot, kPaintBits) & kOwnInk);
}

inline int policyLayerHostReason(int slot) {
    using namespace peach_scene;
    const auto& node = nodeFacts(slot);
    const uint32_t kind = node.kind;
    if (kind == kKindTextField) return 0;
    if (policyContext.elevationShadow && peach_style_store::shadowReach(slot).elevation > 0) return 9;
    const auto* sf = findStyleFacts(slot);
    const bool hasChild = policyChild(slot);
    if (!sf && !hasChild)
        return node.noteScale == CanvasNoteScale::anchor ? 1 : 0;
    const uint32_t bits = sf ? sf->policyBits : 0;
    if (bits & kPolicyCoreAnimationWarp) return 0;
    // an anchor's matrix follows the camera, so a parent picture must never hold its paint
    if ((bits & (kPolicySchemePinned | kPolicyRepaintTrue)) ||
        node.noteScale == CanvasNoteScale::anchor)
        return 1;
    if (bits & (kPolicyRepaintFalse | kPolicySdfDisplacement | kPolicyLiquidGlassSdf)) return 0;
    if (hasChild && kind == kKindViewField) {
        if (policyContext.retainContent &&
            ((policyInteger(slot, kFlags) & kJsBoundary) || !policyContext.transitionActive) && policyScrollContent(slot)) return 2;
        // pinned headers move against the rows beside them
        if ((policyInteger(slot, kFlags) & (kStickyHeader | kStickySection)) == kStickySection) return 2;
        if (policyAutoRetained(slot)) return 3;
    }
    if ((bits & kPolicyPresentationLayerTransform) && peach_style_store::transformActive(slot)) return 4;
    if (sf && (sf->flags & kAnimatedStyle)) {
        if (bits & kPolicyTransformDriven) return 5;
        if (bits & kPolicyOpacityDriven) return 6;
        if (kind == kKindViewField && (bits & kPolicyDrivenFrame)) return 7;
        if (bits & kPolicyTransformOrOpacityAnim) return 8;
    }
    return 0;
}

}  // namespace peach_paint
#endif
