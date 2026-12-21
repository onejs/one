#ifndef PEACH_PAINT_WALK_POLICY_H_
#define PEACH_PAINT_WALK_POLICY_H_

#include "walk_inputs.h"

extern "C" void peach_transform_resolve(int slot, double x, double y, double width, double height);
extern "C" const double* peach_scene_absolute_position(int slot, int self, int ignorePresentation);
extern "C" int peach_image_queued_count_for_root(int root);
extern "C" double* peach_driver_record(int handle);

extern "C" int peach_image_node_policy(int kind, int slot);
void peach_paint_sync_root_glass(int slot, bool refresh, double now, double imageVersion);

namespace peach_paint {

inline int walkFlags(uint32_t input) {
    const bool search = prewarmSearch(input);
    return ((input & kInputPortal) ? kWalkPortal : 0) |
        (((input & kInputAppMotion) && !(input & kInputCapture)) ? kWalkImageHistoryPartial : 0) |
        ((input & kInputPrewarm) ? kWalkPrewarmContext : 0) |
        ((input & kInputPrewarm) ? kWalkHostPrewarm : 0) |
        ((input & kInputFlatBake) ? kWalkFlatBakeContext : 0) |
        (search ? kWalkPrewarm | kWalkNoViewportCull | kWalkNoReplay | kWalkNoGlassReplay : 0) |
        (((input & (kInputPortal | kInputRecording | kInputFlatBake)) ||
            ((input & kInputCapture) && !(input & kInputLayerRaster))) ? kWalkNoViewportCull : 0) |
        (((input & kInputCapture) && !(input & kInputLayerRaster)) ||
            (input & (kInputSuppressText | kInputFlatAncestor | kInputFlatBake | kInputRecording |
                kInputImageAudit | kInputForceBoundary | kInputPaintBoundaries)) ? kWalkNoReplay : 0) |
        ((input & kInputSuppressText) ? kWalkJsText : 0) |
        ((input & kInputImageAudit) ? kWalkJsImage : 0) |
        ((input & kInputForceBoundary) ? kWalkForceHostRecord : 0) |
        ((input & kInputFlatAncestor) ? kWalkHostFlatAncestor : 0) |
        ((input & kInputGpu) ? kWalkGpuBacked : 0) |
        ((input & (kInputCapture | kInputSuppressGlass | kInputNoBackdrop | kInputFlatBake |
            kInputRecording)) ? kWalkNoGlassReplay : 0) |
        ((input & kInputDamage) ? kWalkDebugDamage : 0) |
        ((input & kInputRecording) ? kWalkRecording : 0) |
        (((input & kInputAppMotion) && !(input & (kInputCapture | kInputFlatBake))) ? kWalkAppMotion : 0) |
        ((input & kInputMotionEnded) ? kWalkMotionEnded : 0) |
        ((input & kInputNoBackdrop) ? kWalkNoBackdrop : 0) |
        ((input & kInputCull) ? kWalkCullCounts : 0) |
        ((input & kInputBackdropMask) ? kWalkBackdropMask : 0) |
        (((input & kInputCapture) && !(input & kInputImageAudit)) ||
            (input & kInputSuppressText)
            ? kWalkLiveHosts : 0) |
        ((input & kInputCapture) || ((input & kInputFlatBake) && !(input & kInputFlattened))
            ? kWalkBakedPass : 0);
}

inline bool rootImageReady(int slot, double ck, double dpr, bool write) {
    auto& state = paintRootFacts[slot];
    const bool ready = state.imageCk == ck && state.imageDpr == dpr;
    if (write) { state.imageCk = ck; state.imageDpr = dpr; }
    return ready;
}

inline bool rootGlassReady(int slot, double time, double layout, double revision, bool write) {
    auto& state = paintRootFacts[slot];
    const bool ready = time > 0 && state.glassTime == time &&
        state.glassLayout == layout && state.glassRevision == revision;
    if (write) { state.glassTime = time; state.glassLayout = layout; state.glassRevision = revision; }
    return ready;
}

inline bool cullChild(int slot, double childX, double childY, double tx, double ty,
                      const Clip* clip, double layoutVersion, double floor) {
    using namespace peach_scene;
    if (!clip) return false;
    extentPaintFloor = floor;
    subtreePaintExtent(slot, layoutVersion, policyContext.android);
    if (doubles(slot)[kBounded] != 1) return false;
    const double* d = doubles(slot);
    const double x = childX + d[kX] + tx, y = childY + d[kY] + ty;
    const double width = d[kWidth], height = d[kHeight];
    if (!(ints(slot)[kFlags] & kTransformStyle)) return outsideClip(x,y,width,height,*clip);
    double matrix[9];
    if (ints(slot)[kFlags] & kPresentedBox) {
        publishBoxInputs(slot);
        peach_transform_resolve(slot,x,y,width,height);
        const double* out = peach_style_store::outputBuffer();
        if (!out[peach_style_store::kTResValid]) return false;
        std::copy_n(out + peach_style_store::kTResMatrix,9,matrix);
    } else {
        if (!(ints(slot)[kFlags] & kTransform)) return false;
        paintMatrix(slot,x,y,matrix);
    }
    Rect bounds;
    return projectedBounds(matrix,x,y,width,height,bounds) &&
        outsideClip(bounds.x,bounds.y,bounds.w,bounds.h,*clip);
}

// a surface root with no draw of its own: its frame walks its children
inline bool rootPlain(int slot) {
#ifndef PEACH_GUEST
    if (kClientPaintWalk) samplePaintNodeInputs(slot);
#endif
    const auto& opacity = policyStyle(slot,"opacity");
    return policyKind(slot,"root") && !(nodeFacts(slot).flags & (kNodeHidden | kNodePromoted)) &&
        !((opacity.kind == kNumber || opacity.kind == kBoundScalar) && opacity.numericValue() == 0) &&
        policyStyle(slot,"userInterfaceStyle").kind == kUndefined;
}

inline int frameEligibility(int slot, uint32_t input, double ck, double dpr) {
    if (!(input & 1)) return 1;
    if (!(input & 2)) return 2;
    if (input & 8) return 4;
    if (input & 0x1f0) return 5;
    if (!rootPlain(slot)) return 6;
    if (input & 0x7fe00) return 7;
    if (input & (1u << 19)) return 8;
    if (input & (1u << 20)) return 9;
    if (!rootImageReady(slot,ck,dpr,false) || peach_image_queued_count_for_root(slot)) return 10;
    if (peach_driver_record(0)[2]) return 11;
    if (input & (1u << 24)) return 12;
    return 0;
}

} // namespace peach_paint

extern "C" int peach_paint_walk_flags(uint32_t input) {
    return peach_paint::walkFlags(input);
}

namespace {
enum ClientWalk { kClientWalk, kClientIsolated, kClientFilterInput, kClientContent, kClientOwn };
}

extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_paint_isolated_begin(
        SkCanvas* canvas, int slot, int mode) {
    static double origin[2];
    origin[0] = origin[1] = 0;
    const double* layout = doubles(slot);
    if (mode == kClientWalk) {
        origin[0] = -layout[kScrollX];
        origin[1] = -layout[kScrollY];
        // the mask has its own backing.
        for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            if (peach_paint::nodeFacts(child).flags & peach_paint::kNodeMaskSlot)
                excludedInput.push_back(ints(child)[kTag]);
        }
        canvas->save();
        return origin;
    }
    if (mode == kClientContent) {
        canvas->save();
        return origin;
    }
    const double* position = peach_scene_absolute_position(slot, 0, 0);
    origin[0] = position[0] - layout[kX];
    origin[1] = position[1] - layout[kY];
    canvas->save();
    if (mode == kClientFilterInput) canvas->translate(-position[0], -position[1]);
    return origin;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_client_walk(
        SkCanvas* canvas, int slot, int self, double childX, double childY, uint32_t input,
        double txOffX, double txOffY, int hasClip, double clipLeft, double clipTop,
        double clipRight, double clipBottom, double dpr, double surfaceHandle,
        double layoutVersion, double floor, double paintEpoch, double fontGeneration,
        int hasDamage, double damageLeft, double damageTop, double damageRight,
        double damageBottom, int damageId, double frameMs, double swiftUIOpacity,
        double deviceScale, double fonts, int mode) {
    if (mode == kClientIsolated && (ints(slot)[kFlags] & kPortalView))
        input |= peach_paint::kInputPortal;
    int flags = peach_paint::walkFlags(input);
    const bool isolated = mode == kClientContent || mode == kClientFilterInput;
    if (mode == kClientOwn) flags |= kWalkOwnBackground;
    auto* surface = peach::lanePointer<SkSurface>(surfaceHandle);
    std::optional<peach_glass::GlassPrograms::LocalCapture> backingCapture;
    if ((input & peach_paint::kInputLayerRaster) && surface != glassPrograms.surface() &&
        !glassPrograms.capturing())
        backingCapture.emplace(glassPrograms, surface, dpr, frameMs);
    return peach_paint_walk(canvas, surface, slot, self, childX, childY, flags, txOffX, txOffY, hasClip,
                            clipLeft, clipTop, clipRight, clipBottom, dpr, surface->width(),
                            surface->height(), layoutVersion, floor, paintEpoch, fontGeneration,
                            hasDamage, damageLeft, damageTop, damageRight, damageBottom, damageId,
                            frameMs, swiftUIOpacity, deviceScale, fonts, {}, isolated);
}
extern "C" int peach_paint_host_flags(int slot, double opacity) {
    using namespace peach_paint;
    return ((policyStyle(slot,"__animated").truthy() || policyStyle(slot,"__hasAnimatedValue").truthy()) ? 4 : 0) |
        (paintTransformLength(slot) ? 8 : 0) |
        ((styleFacts(slot).policyBits & kPolicyPresentationLayerTransform) ? 16 : 0) |
        (opacity == 1 ? 0 : 32);
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_root_image(int slot, double ck, double dpr) {
    if (!peach_paint::rootImageReady(slot,ck,dpr,true)) peach_image_node_policy(3, slot);
}
extern "C" const double* peach_backdrop_policy(int op, int slot, double query, int kit, double dpr, double w, double h);
extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_root_glass(int slot, double time, double layout, double revision, int refresh) {
    if (!refresh || !peach_paint::rootGlassReady(slot,time,layout,revision,false)) {
        peach_paint_sync_root_glass(slot, refresh, peach_glass_author::frameInput.epoch, peach_paint::paintRootFacts[slot].imageCk);
        peach_backdrop_policy(6, slot, 0, 0, 0, 0, 0);
        peach_paint::rootGlassReady(slot,time,layout,revision,true);
    }
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_frame_eligibility(int slot, uint32_t input, double ck, double dpr) {
    return peach_paint::frameEligibility(slot,input,ck,dpr);
}
// a level's children in paint order, then the portals it hosts, as
// [count, slot, hosted, slot, hosted, ...]
extern "C" EMSCRIPTEN_KEEPALIVE int* peach_paint_level_children(int parent) {
    static std::vector<int> out;
    out.assign(1,0);
    const size_t base = order.size();
    orderChildren(parent);
    for (size_t index = base; index < order.size(); ++index) out.insert(out.end(),{order[index],0});
    order.resize(base);
    if (ints(parent)[peach_scene::kFlags] & peach_scene::kPortalHost) {
        const auto found = hostedPortals.find(parent);
        if (found != hostedPortals.end())
            for (const int portal : found->second) out.insert(out.end(),{portal,1});
    }
    out[0] = static_cast<int>(out.size() / 2);
    return out.data();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_classification_context(int flags, double paintStamp,
    double fontGeneration, double ckVersion, double scale) {
    peach_paint::classificationContext = {flags,paintStamp,0,fontGeneration,ckVersion,scale};
}
extern "C" void peach_paint_classify_current(int slot) { peach_paint_classify(slot); }
extern "C" int peach_paint_pins_style(int slot) { return peach_paint::paintPinsStyle(slot); }
extern "C" int peach_paint_scope(int field, int slot, int write) {
    using namespace peach_paint;
    if (field == 4) {
        if (write) paintScopeLayers = slot != 0;
        return paintScopeLayers;
    }
    auto& value = paintScopeSlots[field];
    if (write) value = {slot,slot < 0 ? -1 : ints(slot)[peach_scene::kTag]};
    return value.slot >= 0 && ints(value.slot)[peach_scene::kTag] == value.tag ? value.slot : -1;
}
#endif
