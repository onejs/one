#ifndef PEACH_PAINT_FACTS_H_
#define PEACH_PAINT_FACTS_H_

#include <array>
#include <cstdint>
#include <cstddef>
#include <map>
#include <memory>
#include <tuple>
#include <unordered_map>
#include <vector>
#include "../animation/style_schema.h"
#include "../scene_table.h"
#include "paint_values.h"

class SkPaint;

namespace peach_paint {

bool setViewBlend(SkPaint&, unsigned mode);

enum StyleFact : uint32_t {
    kLiveStyle = 1, kUnownedLiveStyle = 2,
    kOpacityLane = 8, kTransformLane = 16, kFillLane = 32, kFilterLane = 64,
    kAnimatedStyle = 128, kMirrorChildren = 256, kTextColorUnowned = 512,
    kLiveGeometry = 1024,
};

enum KeyFact : uint32_t {
    kKeyPresent = 1, kKeyAccessor = 2, kKeyPlainNumber = 4, kKeyPlainColor = 8,
    kKeyPlainFilter = 16, kKeyLive = 64,
    kKeyLane = 128, kKeyDriven = 256, kKeyFrame = 512,
    kKeyContentPreserving = 1024, kKeyChildContentPreserving = 2048,
    kKeyNullish = 4096,
    kKeyTruthy = 8192,
    kKeyAnimatedChannel = 16384, kKeyPlainSvgDash = 32768,
    kKeyStaticShadow = 65536, kKeySnapshot = 131072, kKeyAdmissionTransform = 262144,
    kKeyLiveReader = 524288, kKeyObject = 1048576,
    kKeyEnumerable = 2097152, kKeyLaneEqual = 4194304, kKeyLanePresent = 8388608,
    kKeyAuthoredLane = 16777216, kKeyBoundLane = 33554432,
};

inline uint32_t boundaryStyleFlags(uint32_t field) {
    if (peach_animation_style::recordPreserving(field))
        return kKeyContentPreserving | kKeyChildContentPreserving;
    if (peach_animation_style::frame(field))
        return kKeyFrame | kKeyChildContentPreserving;
    return 0;
}

enum NodeFact : uint32_t {
    kNodeHidden = 1, kNodeDetached = 2, kNodePromoted = 4, kNodeLayoutAnimation = 8,
    // the node paint input read a style value
    kNodeStyleInputs = 16,
    kNodeTextInput = 32, kNodeViewMask = 64, kNodeMaskSlot = 128,
    kNodeRefreshHolding = 256, kNodeRefreshPull = 512, kNodeEdgeEffect = 1024,
    kNodeSelection = 2048, kNodeTextContent = 4096,
    kNodeOnRefresh = 8192, kNodeRefreshDisabled = 16384,
    kNodeLiveCapture = 32768, kNodeRtl = 65536, kNodeExternalPaint = 131072,
    kNodeSelectionHidden = 262144, kNodePlaceholder = 524288, kNodeCssAboveInFlow = 1048576,
    kNodeSymbolPending = 2097152, kNodeFileImage = 4194304, kNodeNamed = 8388608, kNodeSymbolNamed = 16777216,
    kNodeLayoutListener = 33554432, kNodeTextLayoutListener = 67108864,
    kNodeHasHostLayout = 134217728, kNodeNativeMeasure = 268435456,
    kNodeSingularTransform = 536870912,
};

enum class CanvasNoteScale : uint8_t { none, camera, anchor };

inline bool webViewCaptureProp(const PaintValue& props) {
    const auto& capture = props.get("__peachNativeSurfaceCapture");
    return capture.kind == kBoolean && capture.truthy() &&
           props.get("__peachNativeSurfaceId").kind == kString;
}

struct PaintNodeFacts {
    uint32_t kind = 0, flags = 0, surface = 0;
    double generation = 0;
    int tag = -1;
    uint32_t typedPaintRevision = 0;
    double refreshPull = 0, stretchX = 0, stretchY = 0, selectionStart = 0, selectionEnd = 0;
    double contentWidth = NAN, contentHeight = NAN;
    bool uikitScroll = false, displaced = false, gradientMask = false, cssClip = false;
    bool cssBlendIsolation = false, pictureContents = false;
    peach_scene::OverflowClipMode clipMode = peach_scene::DerivedClip;
    CanvasNoteScale noteScale = CanvasNoteScale::none;
    double leafPaintStamp = -1;
    double wireSubtreeRevision = 0;
    int censusReason = 0;
    bool clientInputs = false, backface = false;
    bool pixelSnapped : 1 = false;
    bool coreAnimationLayer : 1 = false;
    bool swiftLayout : 1 = false;
    bool canvasOutline : 1 = false;
    bool webViewCapture : 1 = false;
    bool imageContents : 1 = false;
    bool classifiedDark : 1 = false;
    // 1 for a group core animation flattens once its transform leaves the
    // plane, 2 when its image rasterizes at the screen scale
    uint8_t flatten = 0;
    double styleEpoch = 0, contentEpoch = 0, subtreeStyleRevision = 0;
    double scrollX = 0, scrollY = 0, zoomScale = 1;
};

struct PaintRootFacts {
    double imageCk = -1, imageDpr = -1;
    double glassTime = -1, glassLayout = -1, glassRevision = -1;
};
extern std::unordered_map<int, PaintRootFacts> paintRootFacts;

struct PaintClassificationContext {
    int flags = 0;
    // paintStamp keys leaf records by appearance; minGeneration raises an
    // imported kind stamp to the generations its classification read
    double paintStamp = 0, minGeneration = 0, fontGeneration = 0, ckVersion = 0, scale = 1;
};
inline PaintClassificationContext classificationContext;
struct PaintScopeSlot { int slot = -1, tag = -1; };
inline std::array<PaintScopeSlot,4> paintScopeSlots;
inline bool paintScopeLayers = false;

struct CssTransformQuery {
    void* context;
    bool (*hidden)(void*, int);
    bool (*preservesDepth)(void*, int);
    bool (*depthMatrix)(void*, int, double*);
};
inline const CssTransformQuery* cssTransformQuery = nullptr;
struct CssTransformQueryScope {
    const CssTransformQuery* previous = cssTransformQuery;
    explicit CssTransformQueryScope(const CssTransformQuery& query) { cssTransformQuery = &query; }
    ~CssTransformQueryScope() { cssTransformQuery = previous; }
};

struct PaintKey {
    uint32_t field = 0, flags = 0;
    uint64_t authoredIdentity = 0, laneIdentity = 0;
    PaintValue value;
    bool staticShadowInput() const {
        return (flags & kKeyStaticShadow) || (!(flags & kKeyObject) && value.kind < kObject);
    }
    bool owned() const {
        constexpr uint32_t bound = kKeyPresent | kKeyLane | kKeyBoundLane;
        return (flags & (bound | kKeyAccessor)) == bound &&
               laneIdentity != 0 && authoredIdentity == laneIdentity;
    }
};

inline const PaintValue* plainPaintColorVariants(const PaintKey& key) {
    constexpr uint32_t flags = kKeySnapshot | kKeyPlainColor;
    if ((key.flags & flags) != flags) return nullptr;
    const auto& variants = key.value.get("dynamic");
    return variants.kind == kObject ? &variants : nullptr;
}

struct PaintLease {
    uint32_t family = 0, id = 0;
    double generation = 0, version = 0;
    bool retirement = false, closed = false;
    std::vector<uint32_t> fields;
    std::vector<uint32_t> names;
    bool has(uint32_t field) const {
        for (const auto key : fields) if (key == field) return true;
        return false;
    }
    bool retires(const PaintLease& lease, uint32_t field) const {
        return retirement && family == lease.family && id == lease.id &&
               generation == lease.generation && version >= lease.version && has(field);
    }
};

// `_portalSourceHidden`: 1 hides the node, this hides it while the scroll view before it rests at its top,
// clear of the status bar
constexpr double kHiddenAtScrollTop = 2;
enum PolicyBit : uint32_t {
    kPolicyRepaintTrue = 1u << 0,
    kPolicyRepaintFalse = 1u << 1,
    kPolicyLayoutOnly = 1u << 2,
    kPolicyHasAnimatedValue = 1u << 3,
    kPolicyOpacityNonOne = 1u << 4,
    kPolicyOverflowScroll = 1u << 5,
    kPolicyBackdropFilter = 1u << 6,
    kPolicyLiquidGlass = 1u << 7,
    kPolicyTenantBlur = 1u << 8,
    kPolicyCoreAnimationWarp = 1u << 9,
    kPolicySdfDisplacement = 1u << 10,
    kPolicyLiquidGlassSdf = 1u << 11,
    kPolicySchemePinned = 1u << 12,
    kPolicyPresentationLayerTransform = 1u << 13,
    kPolicyTransformDriven = 1u << 14,
    kPolicyOpacityDriven = 1u << 15,
    kPolicyDrivenFrame = 1u << 16,
    kPolicyTransformOrOpacityAnim = 1u << 17,
    kPolicyTransformNonEmpty = 1u << 18,
    kPolicyPortalSourceHidden = 1u << 19,
    kPolicyBackdropGroupCapture = 1u << 20,
    kPolicyOverflowHidden = 1u << 21,
    kPolicyOverflowVisible = 1u << 22,
    kPolicyGlassContainer = 1u << 23,
    kPolicyBackfaceHidden = 1u << 24,
    kPolicyPixelSnapped = 1u << 25,
    kPolicySkipFillEffect = 1u << 26,
    kPolicyHasTransform = 1u << 27,
    kPolicyActivityIndicator = 1u << 28,
    kPolicyGlassEffectId = 1u << 29,
    kPolicyGlassMaterialTint = 1u << 30,
    kPolicyPreserveGlassFg = 1u << 31,
};
constexpr uint32_t kDecorationInk =
    kPolicySkipFillEffect | kPolicyActivityIndicator | kPolicyGlassMaterialTint;

struct PaintStyleFacts {
    struct PackedCache {
        uint64_t revision = 0;
        uint64_t hash = 0;
        bool remote = false;
        std::vector<uint8_t> bytes;
        PackedCache() = default;
        PackedCache(const PackedCache&) {}
        PackedCache& operator=(const PackedCache&) { revision = 0; return *this; }
        PackedCache(PackedCache&&) noexcept = default;
        PackedCache& operator=(PackedCache&&) noexcept = default;
    };
    uint32_t flags = 0;
    uint32_t policyBits = 0;
    uint64_t laneIdentity = 0;
    uint64_t revision = 0;
    std::vector<uint32_t> keyFields;
    std::vector<PaintKey> keys;
    std::vector<PaintLease> leases;
    mutable PackedCache packed;
    void rebuildIndex(uint64_t rev) {
        revision = rev;
        packed.revision = 0;
        policyBits = 0;
        keyFields.resize(keys.size());
        constexpr uint32_t kFRepaint = paintField("_repaintBoundary");
        constexpr uint32_t kFLayoutOnly = paintField("_layoutOnly");
        constexpr uint32_t kFHasAnim = paintField("__hasAnimatedValue");
        constexpr uint32_t kFOpacity = paintField("opacity");
        constexpr uint32_t kFOverflow = paintField("overflow");
        constexpr uint32_t kFBackdrop = paintField("backdropFilter");
        constexpr uint32_t kFGlass = paintField("_liquidGlass");
        constexpr uint32_t kFTenantBlur = paintField("_tenantBlur");
        constexpr uint32_t kFWarp = paintField("_coreAnimationWarp");
        constexpr uint32_t kFSdfDisp = paintField("_sdfDisplacement");
        constexpr uint32_t kFGlassSdf = paintField("_liquidGlassSdf");
        constexpr uint32_t kFScheme = paintField("userInterfaceStyle");
        constexpr uint32_t kFPresTransform = paintField("_presentationLayerTransform");
        constexpr uint32_t kFTransform = paintField("transform");
        constexpr uint32_t kFPortalHidden = paintField("_portalSourceHidden");
        constexpr uint32_t kFBackdropGroupCapture = paintField("_backdropGroupCapture");
        constexpr uint32_t kFGlassContainer = paintField("_glassContainer");
        constexpr uint32_t kFBackface = paintField("backfaceVisibility");
        constexpr uint32_t kFPixelSnapped = paintField("_pixelSnapped");
        constexpr uint32_t kFGlassEdge = paintField("_liquidGlassEdge");
        constexpr uint32_t kFAndroidRipple = paintField("_androidRipple");
        constexpr uint32_t kFAndroidSwitch = paintField("_androidSwitch");
        constexpr uint32_t kFActivityIndicator = paintField("_peachActivityIndicator");
        constexpr uint32_t kFGlassEffectId = paintField("_glassEffectId");
        constexpr uint32_t kFGlassMaterialTint = paintField("_liquidGlassMaterialTint");
        constexpr uint32_t kFPreserveGlassFg = paintField("_preserveLiquidGlassForeground");
        for (size_t i = 0; i < keys.size(); ++i) {
            const auto& k = keys[i];
            keyFields[i] = k.field;
            if ((k.flags & (kKeyDriven | kKeyFrame)) == (kKeyDriven | kKeyFrame))
                policyBits |= kPolicyDrivenFrame;
            switch (k.field) {
                case kFRepaint:
                    if (k.value.kind == kBoolean && k.value.number == 1) policyBits |= kPolicyRepaintTrue;
                    else if (k.value.kind == kBoolean && k.value.number == 0) policyBits |= kPolicyRepaintFalse;
                    break;
                case kFLayoutOnly:
                    if (k.value.kind == kBoolean && k.value.number == 1) policyBits |= kPolicyLayoutOnly;
                    break;
                case kFHasAnim:
                    if (k.value.truthy()) policyBits |= kPolicyHasAnimatedValue;
                    break;
                case kFOpacity:
                    if (k.value.kind != kUndefined && !(k.value.kind == kNumber && k.value.number == 1))
                        policyBits |= kPolicyOpacityNonOne;
                    if (k.flags & kKeyDriven) policyBits |= kPolicyOpacityDriven;
                    if (k.flags & kKeyAnimatedChannel) policyBits |= kPolicyTransformOrOpacityAnim;
                    break;
                case kFOverflow:
                    if (k.value.kind == kString) {
                        if (k.value.text == "scroll") policyBits |= kPolicyOverflowScroll;
                        else if (k.value.text == "hidden") policyBits |= kPolicyOverflowHidden;
                        else if (k.value.text == "visible") policyBits |= kPolicyOverflowVisible;
                    }
                    break;
                case kFBackdrop:
                    if (k.value.truthy()) policyBits |= kPolicyBackdropFilter;
                    break;
                case kFGlass:
                    if (k.value.truthy()) policyBits |= kPolicyLiquidGlass;
                    break;
                case kFTenantBlur:
                    if (k.value.truthy()) policyBits |= kPolicyTenantBlur;
                    break;
                case kFWarp:
                    if (k.value.truthy()) policyBits |= kPolicyCoreAnimationWarp;
                    break;
                case kFSdfDisp:
                    if (k.value.truthy()) policyBits |= kPolicySdfDisplacement;
                    break;
                case kFGlassSdf:
                    if (k.value.truthy()) policyBits |= kPolicyLiquidGlassSdf;
                    break;
                case kFScheme:
                    if (k.value.kind == kString && (k.value.text == "light" || k.value.text == "dark"))
                        policyBits |= kPolicySchemePinned;
                    break;
                case kFPresTransform:
                    if (k.value.kind == kBoolean && k.value.number == 1)
                        policyBits |= kPolicyPresentationLayerTransform;
                    break;
                case kFTransform:
                    if (k.flags & kKeyDriven) policyBits |= kPolicyTransformDriven;
                    if (k.flags & kKeyAnimatedChannel) policyBits |= kPolicyTransformOrOpacityAnim;
                    if (k.value.kind != kUndefined && k.value.kind != kNull)
                        policyBits |= kPolicyHasTransform;
                    if ((k.value.kind == kString && !k.value.text.empty()) ||
                        (k.value.kind == kArray && !k.value.elements.empty()) ||
                        (k.value.kind == kOpaqueArray && k.value.number != 0))
                        policyBits |= kPolicyTransformNonEmpty;
                    break;
                case kFPortalHidden:
                    policyBits |= kPolicyPortalSourceHidden;
                    break;
                case kFBackdropGroupCapture:
                    if (k.value.truthy()) policyBits |= kPolicyBackdropGroupCapture;
                    break;
                case kFGlassContainer:
                    if (k.value.truthy()) policyBits |= kPolicyGlassContainer;
                    break;
                case kFBackface:
                    if (k.value.kind == kString && k.value.text == "hidden")
                        policyBits |= kPolicyBackfaceHidden;
                    break;
                case kFPixelSnapped:
                    if (k.value.truthy()) policyBits |= kPolicyPixelSnapped;
                    break;
                case kFGlassEdge:
                case kFAndroidRipple:
                case kFAndroidSwitch:
                    if (k.value.truthy()) policyBits |= kPolicySkipFillEffect;
                    break;
                case kFActivityIndicator:
                    if (k.value.defined()) policyBits |= kPolicyActivityIndicator;
                    break;
                case kFGlassEffectId:
                    if (k.value.truthy()) policyBits |= kPolicyGlassEffectId;
                    break;
                case kFGlassMaterialTint:
                    if (k.value.truthy()) policyBits |= kPolicyGlassMaterialTint;
                    break;
                case kFPreserveGlassFg:
                    if (k.value.truthy()) policyBits |= kPolicyPreserveGlassFg;
                    break;
                default:
                    break;
            }
        }
    }
    const PaintKey* key(uint32_t field) const {
        if (keyFields.size() == keys.size()) {
            const uint32_t* data = keyFields.data();
            const size_t n = keyFields.size();
            for (size_t i = 0; i < n; ++i)
                if (data[i] == field) return &keys[i];
            return nullptr;
        }
        for (const auto& key : keys) if (key.field == field) return &key;
        return nullptr;
    }
};

// a slot's style facts from its realm's style publisher or an imported record
void commitStyleFacts(int slot, PaintStyleFacts next);
void commitSharedStyleFacts(int slot, const std::shared_ptr<PaintStyleFacts>& shared,
                            bool skipNotify = false);
uint64_t nextStyleFactsRevision();
bool authorCapturedNodePaint(uint64_t node);

struct GlassMemberFacts {
    int slot = -1, tag = -1;
    uint32_t key = 0;
    std::array<double, 5> geometry = {};
    bool captured = false, layers = false;
    double revision = 0, capturedRevision = 0, width = 0, height = 0;
    double capturedWidth = 0, capturedHeight = 0, capturedVersion = 0;
};

struct GlassStateFacts {
    bool jsPaint = false;
    std::vector<GlassMemberFacts> members;
};

struct GlassContainerFacts {
    double frame = -1, version = 0;
    bool morph = false, emptyDraw = false, merged = false, mixed = false, initialized = false;
    GlassStateFacts state, previous;
};

extern std::unordered_map<int, GlassContainerFacts> glassContainerFacts;
extern std::vector<std::shared_ptr<PaintStyleFacts>> paintStyleFacts;
static_assert(sizeof(PaintNodeFacts) == 168 && offsetof(PaintNodeFacts, censusReason) == 112);
extern std::vector<PaintNodeFacts> paintNodeFacts;
constexpr uint32_t kPortalViewField = paintField("portal-view");
constexpr uint32_t kPortalHostField = paintField("portal-host");
inline bool isPortalNodeKind(uint32_t kind) {
    return kind == kPortalViewField || kind == kPortalHostField;
}
extern uint32_t livePortalSlotCount;
extern uint32_t liveGlassStyleCount;
extern uint32_t liveMirrorStyleCount;
inline uint64_t promotedLayerGeneration = 1;
// the last box the frame sampled for each active refresh control, in scroll view coordinates
inline std::unordered_map<int, std::array<double, 4>> refreshPaintBoxes;
inline void trackRefreshPaint(int slot, const PaintNodeFacts& facts) {
    if ((facts.flags & kNodeRefreshHolding) || facts.refreshPull > 0)
        refreshPaintBoxes.try_emplace(slot, std::array<double, 4>{});
}
inline void ensurePaintCapacity(size_t capacity) {
    if (capacity > paintNodeFacts.size()) paintNodeFacts.resize(capacity);
}
using PaintNodeOwner = std::tuple<uint32_t, double, int>;
extern std::map<PaintNodeOwner, int> paintNodeSlots;
inline PaintNodeOwner nodeOwner(const PaintNodeFacts& facts) {
    return {facts.surface, facts.generation, facts.tag};
}
struct CanvasNodeProps {
    float minZoom = 0, captionLift = 0, rimShadowZoom = 0;
    float outlineWidth = 0, outlineRadius = 0, outlineMaxRadius = -1;
    float labelWidth = -1, labelClearance = INFINITY;

    double anchorScale(double camera) const {
        // a caption holds its screen size down to minZoom, then shrinks with the board
        return labelWidth < 0 ? std::max(camera, double(minZoom))
                              : std::clamp(camera, double(minZoom), 1.0);
    }
    double anchorLift(double scale) const {
        return std::min(double(captionLift), labelClearance * scale - 2);
    }
    double anchorOpacity(double camera) const {
        if (!(camera > 0)) return 1;
        // and fades out between three quarters and half of its size
        if (labelWidth < 0)
            return camera >= minZoom ? 1 : std::clamp((camera / minZoom - 0.5) * 4, 0.0, 1.0);
        const double zoom = std::min(1.0, camera);
        const double text = zoom == 1 ? 1 : std::min((labelWidth * zoom - 48) / 32,
                                                      (labelClearance * zoom - 22) / 8);
        return std::clamp(std::min(text, minZoom > 0 ? (zoom - minZoom) * 10 : 1.0), 0.0, 1.0);
    }
};
extern std::vector<CanvasNodeProps> canvasNodeProps;
inline bool hasAnyCanvasProps() { return !canvasNodeProps.empty(); }
inline const CanvasNodeProps& canvasProps(int slot) {
    static const CanvasNodeProps empty{};
    return slot >= 0 && static_cast<size_t>(slot) < canvasNodeProps.size()
        ? canvasNodeProps[slot] : empty;
}
inline bool hasCanvasProps(const CanvasNodeProps& props) {
    return props.minZoom > 0 || (std::isfinite(props.captionLift) && props.captionLift != 0) ||
           props.rimShadowZoom > 0 || props.outlineWidth > 0 || props.outlineRadius > 0 ||
           props.outlineMaxRadius >= 0 || props.labelWidth >= 0 ||
           std::isfinite(props.labelClearance);
}
inline void setCanvasProps(int slot, const CanvasNodeProps& next) {
    if (slot < 0) return;
    if (!hasCanvasProps(next)) {
        if (static_cast<size_t>(slot) < canvasNodeProps.size()) canvasNodeProps[slot] = {};
        return;
    }
    if (static_cast<size_t>(slot) >= canvasNodeProps.size())
        canvasNodeProps.resize(static_cast<size_t>(slot) + 1);
    canvasNodeProps[slot] = next;
}
inline void forgetPaintNode(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= paintNodeFacts.size()) return;
    if (!refreshPaintBoxes.empty() &&
        ((paintNodeFacts[slot].flags & kNodeRefreshHolding) || paintNodeFacts[slot].refreshPull > 0))
        refreshPaintBoxes.erase(slot);
    if (static_cast<size_t>(slot) < canvasNodeProps.size()) canvasNodeProps[slot] = {};
    if (paintNodeFacts[slot].surface && !paintNodeSlots.empty()) {
        const auto owner = paintNodeSlots.find(nodeOwner(paintNodeFacts[slot]));
        if (owner != paintNodeSlots.end() && owner->second == slot) paintNodeSlots.erase(owner);
    }
}
inline void setPaintNode(int slot, PaintNodeFacts facts) {
    ensurePaintCapacity(static_cast<size_t>(slot) + 1);
    if (nodeOwner(paintNodeFacts[slot]) != nodeOwner(facts)) {
        forgetPaintNode(slot);
        if (facts.surface) paintNodeSlots[nodeOwner(facts)] = slot;
    } else {
        facts.typedPaintRevision = paintNodeFacts[slot].typedPaintRevision;
    }
    const bool wasPortal = isPortalNodeKind(paintNodeFacts[slot].kind);
    const bool isPortal = isPortalNodeKind(facts.kind);
    if (wasPortal != isPortal) livePortalSlotCount += isPortal ? 1u : static_cast<uint32_t>(-1);
    if ((paintNodeFacts[slot].flags ^ facts.flags) & kNodePromoted) ++promotedLayerGeneration;
    paintNodeFacts[slot] = facts;
    trackRefreshPaint(slot, facts);
    if ((facts.flags & kNodeTextInput) || !textInputSlots.empty())
        trackTextInputSlot(slot, (facts.flags & kNodeTextInput) || nodeProps(slot).get("_isTextInput").truthy());
}
struct SvgPathExtent {
    std::string data;
    bool present = false;
    double bounds[4] = {};
};
struct MirrorSource { int slot = -1; uint64_t node = 0; };
struct ExternalPaint { int tag = -1; double generation = -1; bool live = false; };
extern std::unordered_map<int, ExternalPaint> externalPaintSubtrees;
extern std::unordered_map<int, SvgPathExtent> svgPathExtents;
extern std::unordered_map<int, MirrorSource> paintMirrorSources;
inline const PaintStyleFacts* findStyleFacts(int slot) {
    return slot >= 0 && static_cast<size_t>(slot) < paintStyleFacts.size()
               ? paintStyleFacts[slot].get()
               : nullptr;
}
inline void commitSharedStyleFactsFast(int slot, const std::shared_ptr<PaintStyleFacts>& shared) {
    if (__builtin_expect(!shared || slot < 0, 0)) {
        if (findStyleFacts(slot)) commitSharedStyleFacts(slot, shared, true);
        return;
    }
    const size_t idx = static_cast<size_t>(slot);
    if (__builtin_expect((idx < paintStyleFacts.size() && paintStyleFacts[idx] != nullptr) ||
                         (shared->policyBits & kPolicyBackdropFilter), 0)) {
        commitSharedStyleFacts(slot, shared, true);
        return;
    }
    if (shared->policyBits & kPolicyLiquidGlass) ++liveGlassStyleCount;
    if (shared->flags & kMirrorChildren) ++liveMirrorStyleCount;
    if (__builtin_expect(idx >= paintStyleFacts.size(), 0))
        paintStyleFacts.resize(idx + 1);
    paintStyleFacts[idx] = shared;
    if (__builtin_expect(!externalPaintSubtrees.empty(), 0)) externalPaintSubtrees.clear();
}
inline PaintStyleFacts& ensureStyleFacts(int slot) {
    if (static_cast<size_t>(slot) >= paintStyleFacts.size())
        paintStyleFacts.resize(static_cast<size_t>(slot) + 1);
    if (!paintStyleFacts[slot]) paintStyleFacts[slot] = std::make_shared<PaintStyleFacts>();
    else if (paintStyleFacts[slot].use_count() > 1)
        paintStyleFacts[slot] = std::make_shared<PaintStyleFacts>(*paintStyleFacts[slot]);
    paintStyleFacts[slot]->packed.revision = 0;
    return *paintStyleFacts[slot];
}
inline const PaintStyleFacts& styleFacts(int slot) {
    static const PaintStyleFacts empty;
    const auto* found = findStyleFacts(slot);
    return found ? *found : empty;
}
inline const PaintNodeFacts& nodeFacts(int slot) {
    static const PaintNodeFacts empty;
    return slot >= 0 && static_cast<size_t>(slot) < paintNodeFacts.size() ? paintNodeFacts[slot] : empty;
}
int effectFlags(int slot);
void retirePaintAdmission(int slot);
void retirePaintAdmissionBatch(bool begin);
bool hasAnyPaintAdmission();
enum RetirePaintFactsBit : uint32_t {
    kRetirePaintFactsAdmission = 1u << 0,
    kRetirePaintFactsGlassContainer = 1u << 1,
    kRetirePaintFactsRefresh = 1u << 2,
    kRetirePaintFactsCanvas = 1u << 3,
    kRetirePaintFactsRoot = 1u << 4,
    kRetirePaintFactsRootCovers = 1u << 5,
    kRetirePaintFactsGlassCover = 1u << 6,
    kRetirePaintFactsTextInput = 1u << 7,
    kRetirePaintFactsSvgExtents = 1u << 8,
    kRetirePaintFactsMirrorSources = 1u << 9,
    kRetirePaintFactsExternalSubtrees = 1u << 10,
};
inline uint32_t retirePaintFactsMask(bool checkAdmission = true) {
    uint32_t m = checkAdmission ? kRetirePaintFactsAdmission : 0u;
    if (!glassContainerFacts.empty()) m |= kRetirePaintFactsGlassContainer;
    if (!refreshPaintBoxes.empty()) m |= kRetirePaintFactsRefresh;
    if (!canvasNodeProps.empty()) m |= kRetirePaintFactsCanvas;
    if (!paintRootFacts.empty()) m |= kRetirePaintFactsRoot;
    if (!rootGlassCovers.empty()) m |= kRetirePaintFactsRootCovers;
    if (!glassCoverSlots.empty()) m |= kRetirePaintFactsGlassCover;
    if (!textInputSlots.empty()) m |= kRetirePaintFactsTextInput;
    if (!svgPathExtents.empty()) m |= kRetirePaintFactsSvgExtents;
    if (!paintMirrorSources.empty()) m |= kRetirePaintFactsMirrorSources;
    if (!externalPaintSubtrees.empty()) m |= kRetirePaintFactsExternalSubtrees;
    return m;
}
inline void retirePaintFactsFast(int slot, uint32_t activeMask) {
    if (slot < 0) return;
    const size_t idx = static_cast<size_t>(slot);
    if (idx < paintStyleFacts.size() && paintStyleFacts[idx]) {
        if (paintStyleFacts[idx]->policyBits & kPolicyLiquidGlass) --liveGlassStyleCount;
        if (paintStyleFacts[idx]->flags & kMirrorChildren) --liveMirrorStyleCount;
        paintStyleFacts[idx].reset();
    }
    if (idx < paintNodeFacts.size()) {
        auto& f = paintNodeFacts[idx];
        if (f.surface != 0 ||
            ((activeMask & (kRetirePaintFactsRefresh | kRetirePaintFactsCanvas)) &&
             ((activeMask & kRetirePaintFactsRefresh) ||
              (idx < canvasNodeProps.size() && hasCanvasProps(canvasNodeProps[idx])))))
            forgetPaintNode(slot);
        if (isPortalNodeKind(f.kind)) --livePortalSlotCount;
        if (f.flags & kNodePromoted) ++promotedLayerGeneration;
        static const PaintNodeFacts kDefaultFacts{};
        f = kDefaultFacts;
    }
    if (idx < paintProps.size() && paintProps[idx]) paintProps[idx].reset();
    if (__builtin_expect(activeMask != 0, 0)) {
        if (activeMask & kRetirePaintFactsAdmission) retirePaintAdmission(slot);
        if (activeMask & kRetirePaintFactsGlassContainer) glassContainerFacts.erase(slot);
        if (activeMask & kRetirePaintFactsRoot) paintRootFacts.erase(slot);
        if (activeMask & kRetirePaintFactsRootCovers) rootGlassCovers.erase(slot);
        if (activeMask & kRetirePaintFactsGlassCover) untrackGlassCoverSlot(slot);
        if (activeMask & kRetirePaintFactsTextInput) untrackTextInputSlot(slot);
        if (activeMask & kRetirePaintFactsSvgExtents) svgPathExtents.erase(slot);
        if (activeMask & kRetirePaintFactsMirrorSources) paintMirrorSources.erase(slot);
        if (activeMask & kRetirePaintFactsExternalSubtrees) externalPaintSubtrees.erase(slot);
    }
}
inline void retirePaintFacts(int slot, bool checkAdmission = true) {
    retirePaintFactsFast(slot, retirePaintFactsMask(checkAdmission));
}

}  // namespace peach_paint

#endif
