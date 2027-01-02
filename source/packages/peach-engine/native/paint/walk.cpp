#include "walk_internal.h"
#include "../image/image_cache.h"
#include "include/core/SkRegion.h"
#include "src/core/SkResourceCache.h"

#include <tuple>

#if defined(__APPLE__)
thread_local peach_paint::CssBackdropCapture* peach_paint::cssBackdropCapture = nullptr;
thread_local int peach_paint::cssForegroundCapture = -1;
#endif

extern "C" void peach_classic_layout_set(
    int slot, double start, double duration, int easing,
    double fromX, double fromY, double fromWidth, double fromHeight,
    double targetX, double targetY, double targetWidth, double targetHeight) {
    peach_classic_layout::set(slot, start, duration, easing,
        fromX, fromY, fromWidth, fromHeight,
        targetX, targetY, targetWidth, targetHeight);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_classic_layout_progress(double progress) {
    peach_classic_layout::setPresentationProgress(progress);
}

extern "C" void peach_classic_layout_clear(int slot) {
    peach_classic_layout::clear(slot);
}

#if defined(__EMSCRIPTEN__)
// the stack shares wasm linear memory with the module's statics
extern "C" char __stack_low;

// the stack the walk leaves for what runs under its deepest visit: a leaf's
// skia draw, a glass program, a javascript callback's native calls
constexpr uintptr_t kWalkStackReserve = 128 * 1024;

// the walk recurses once per view. a tree nested past the stack stops here
// with its cause, before its frames overwrite the allocator and the scene's
// own state and trap far from the walk
[[noreturn]] void peach_walk_stack_exhausted(int slot) {
    const std::string what = "paint walk ran out of native stack at slot " + std::to_string(slot) +
        ": the view tree nests too deeply";
    peach_fatal(what.c_str());
}
#endif

int peach_host_client_flags = 0;
extern "C" EMSCRIPTEN_KEEPALIVE void peach_walk_profile_flags(int flags) {
    peach_host_client_flags = flags;
}

namespace peach_walk {

using namespace peach_scene;
using namespace peach_layer;
using peach_glass::concat;

double pinnedPaintEpoch = 0;
int walkPinnedScheme = 0;
std::vector<double> walkDamageTraces;

double paintEpochStamp(double epoch, int dark) {
    const auto& wire = peach_wireframe::state();
    const bool coverage = wire.structural && wire.scope[0] != 0;
    return (epoch * 1000000 + wire.epoch) * 4 + coverage * 2 + dark;
}

WalkTrace* walkTrace = nullptr;
skia::textlayout::FontCollection* walkFonts = nullptr;
skia::textlayout::FontCollection* callerFonts = nullptr;
SkCanvas* clientLeafCanvas = nullptr;

bool prewarmStopped = false;
double prewarmPass = 0;
int prewarmUnfinished = 0;
bool prewarmRealize = false;
PrewarmSlice prewarmSlice;

void leavePrewarmUnfinished(bool stop) {
    prewarmUnfinished++;
    if (stop) {
        prewarmStopped = true;
        prewarmSlice.counts[5] = 1;
    }
}
bool prewarmOutOfBudget(bool host) {
    const bool progressed = prewarmSlice.counts[0] > 0 || !prewarmSlice.requireProgress ||
        (prewarmSlice.resumable &&
         (prewarmSlice.counts[1] > 0 || prewarmSlice.completedNodes > 0));
    if (!prewarmStopped && !(peach::wallClockNow() >= prewarmSlice.deadline &&
        ((host || prewarmSlice.resumable) ? progressed : !prewarmSlice.requireProgress))) return false;
    leavePrewarmUnfinished(true);
    return true;
}
// by scene slot, the search that finished the node's subtree, which its next
// slices skip as drawNode skips the nodes it completed

std::vector<PrewarmDone> prewarmDone;
std::vector<PrewarmSearch> prewarmSearches;
double nextPrewarmPass = 0;
int cullCounts[2] = {0, 0};
bool cameraMotion = false;
ScrollRaster* scrollRaster = nullptr;
// the stack on `canvas` at `matrix`, without its layers
void applyClipLevels(SkCanvas* canvas, const std::vector<ClipLevel>& levels,
                     const SkMatrix& matrix) {
    for (size_t at = 0; at < levels.size(); at++) {
        if (at) {
            canvas->setMatrix(levels[at].saved);
            canvas->save();
        }
        for (const ClipLevel::Op& clip : levels[at].clips) {
            canvas->setMatrix(clip.matrix);
            if (clip.kind == 0) canvas->clipRect(clip.rect, clip.op, clip.aa);
            else if (clip.kind == 1) canvas->clipRRect(clip.rrect, clip.op, clip.aa);
            else canvas->clipPath(clip.path, clip.op, clip.aa);
        }
    }
    canvas->setMatrix(matrix);
}
TableRaster* tableRaster = nullptr;
SkCanvas* maskRecordingCanvas = nullptr;

SkCanvas* maskOuterCanvas = nullptr;
int maskOuterDamageId = 0;

// the recording a flattened group draws into, at its rasterization scale,
// and the group's node
SkCanvas* flattenCanvas = nullptr;
double flattenDensity = 1;
int flattenRoot = -1;

// the canvas of a native recording, borrowed for one javascript visit
SkCanvas* scrollStripCanvas() {
    return maskRecordingCanvas ? maskRecordingCanvas :
           scrollRaster ? scrollRaster->canvas : tableRaster ? tableRaster->canvas : flattenCanvas;
}

// scopes restore this pointer across nested paint walks from a cache miss.
Walk* retainedWalk = nullptr;

// counts a scroll strip event in the census, when one is collected
void scrollCensus(int stat) {
    if (retainedWalk && retainedWalk->retainedStats)
        retainedWalk->retainedStats[kScrollStats + stat]++;
}

// true when a strip raster is in progress, which then stops
bool scrollAbort(StripAbort reason, bool whole) {
    if (!scrollRaster) return false;
    scrollCensus(kScrollAbortReasons + reason);
    scrollRaster->aborted = true;
    scrollRaster->whole |= whole;
    return true;
}

struct SourceProjection {
    Walk walk;
    int slot;
    double childX, childY, txOffX, txOffY, pathGen, opacity;
    SkMatrix matrix;
    Clip damage;
};
std::vector<SourceProjection> sourceProjections;
SkCanvas* sourceProjectionCanvas = nullptr;
bool drawingSourceProjections = false;


LayerTree layers;
// the replayed host moves every walk has settled, for the parity probes
int hostMoves = 0;
// every render context's damage accumulator (damage.h). buckets and reads
// mirror src/engine/render-damage.ts
peach_damage::DamageTable damages;
// the flat dependency of the last walk, which a boundary recording reads
int lastFlatDep = 0;
peach_glass::GlassTable glasses;
peach_glass::GlassBackdropCache glassBackdropCache;
peach_glass::GlassBlurSurfaces glassBlurSurfaces;
peach_uikit_glass::GlassMaterial glassMaterial;
peach_glass::GlassPrograms glassPrograms(glasses, glassBackdropCache, glassBlurSurfaces,
                                        glassMaterial);

// every layer host's chunks, tiers and residency
peach_host::HostTable hosts;

// resident images, resident bytes, creates and releases at the owning lifetime.
double textBackingLedger[4] = {};

double textVisitLedger[6] = {};
std::vector<std::unique_ptr<TextRecord>> texts;
std::vector<std::unique_ptr<ImageRecord>> images;
std::vector<PictureRecord> pictures;
#if PEACH_LOCAL_PICTURE_CONTENTS
std::vector<LocalPictureContent> localPictureContents;
#endif
std::vector<LeafInk> inks;
std::vector<std::vector<ShadowOp>> shadows;
std::vector<std::vector<SilhouetteLink>> silhouettes;
int silhouetteInput[kSilhouetteCapacity * 3];
std::vector<std::vector<std::array<double, 4>>> inlineFragments;
std::vector<GlassEdgeRecord> glassEdges;
std::vector<AndroidRippleRecord> androidRipples;
void paintAndroidRipple(SkCanvas* canvas, const AndroidRippleRecord& ripple, double x, double y,
                        double w, double h) {
    peach_box_android_ripple(canvas, x + w / 2 - ripple.width / 2, y + h / 2 - ripple.height / 2,
                             ripple.width, ripple.height, ripple.touchX, ripple.touchY, w / 2,
                             ripple.progress, ripple.phase, ripple.density, ripple.color[0],
                             ripple.color[1], ripple.color[2], ripple.color[3]);
}
std::vector<AndroidSwitchRecord> androidSwitches;
void paintAndroidSwitch(SkCanvas* canvas, const AndroidSwitchRecord& sw, double x, double y,
                        double w, double h) {
    peach_box_android_switch(canvas, x, y, w, h, sw.position, sw.density, sw.checked ? 1 : 0,
                             sw.rtl ? 1 : 0, sw.track[0], sw.track[1], sw.track[2], sw.track[3],
                             sw.thumb[0], sw.thumb[1], sw.thumb[2], sw.thumb[3]);
}
std::vector<FilterRecord> filters;

double filterSigma(const FilterOp& op, int slot) {
    const double sigma = op.in[1] < 0 ? laneSigma(slot) : op.in[1];
    return std::isfinite(sigma) && sigma > 0 ? sigma : 0;
}

// each blur scaled per axis; null when every op draws nothing
sk_sp<SkImageFilter> buildFilterChain(const FilterRecord& record, int slot, float sx, float sy,
                                     const double* metal, bool backdrop) {
    using namespace peach_filter_ops;
    sk_sp<SkImageFilter> chain;
    const double sigma = laneSigma(slot);
    const auto applyForegroundMix = [&](sk_sp<SkImageFilter> input) {
        if (backdrop || record.foregroundWhiteMix == 0) return input;
        auto lift = SkColorFilters::Blend(SkColor4f{1, 1, 1, record.foregroundWhiteMix}, nullptr,
                                          SkBlendMode::kSrcATop);
        return SkImageFilters::ColorFilter(std::move(lift), std::move(input));
    };
    if (record.css) {
        for (const auto& op : record.ops) {
            if (backdrop && op.code == kDropShadow) continue;
            chain = filter(op.in, std::move(chain), sx, sy, sigma, backdrop);
        }
        return applyForegroundMix(std::move(chain));
    }
    const auto& ops = peach_style_store::effectRecord(slot).filterOps;
    // consecutive shape style shadows all cast from the shape, each beneath the ones before it.
    sk_sp<SkImageFilter> shape;
    bool castShape = false;
    for (const auto& op : ops) {
        const int code = static_cast<int>(op[0]);
        if (backdrop && code == kDropShadow) continue;
        const double* in = op.data();
        double resolved[peach_filter_ops::kStyleStride] = {};
        if (code == kMetal) {
            if (!metal || op[1] == 0) continue;
            resolved[0] = kMetal;
            resolved[1] = 1;
            std::copy_n(metal, 6, resolved + 2);
            in = resolved;
        } else if (code == kBlur && record.lane && &op == &ops.front()) {
            resolved[0] = kBlur;
            resolved[1] = -1;
            in = resolved;
        } else if (record.dark && (code == kMultiply || code == kDropShadow)) {
            const int color = code == kMultiply ? 1 : 4;
            std::copy_n(op.data(), color, resolved);
            std::copy_n(op.data() + kStride, 4, resolved + color);
            resolved[kDropShadowInset] = op[kDropShadowInset];
            resolved[kDropShadowKnockout] = op[kDropShadowKnockout];
            resolved[kDropShadowOptions] = op[kDropShadowOptions];
            in = resolved;
        }
        const bool casts = code == kDropShadow && in[kDropShadowKnockout] != 0 &&
                std::all_of(in + 1, in + 8, [](double value) { return std::isfinite(value); });
        if (casts && !castShape) shape = chain;
        chain = casts && castShape
                ? SkImageFilters::Blend(SkBlendMode::kSrcOver, shapeStyleShadow(in, shape), std::move(chain))
                : filter(in, std::move(chain), sx, sy, sigma, backdrop);
        castShape = casts;
    }
    return applyForegroundMix(std::move(chain));
}

double singleBlurSigma(const FilterRecord& record, int slot) {
    if (record.opaque || record.metal || record.foregroundWhiteMix != 0) return 0;
    if (record.css) {
        if (record.ops.size() != 1 || record.ops[0].code != peach_filter_ops::kBlur) return 0;
        return filterSigma(record.ops[0], slot);
    }
    const auto& ops = peach_style_store::effectRecord(slot).filterOps;
    if (ops.size() != 1 || static_cast<int>(ops[0][0]) != peach_filter_ops::kBlur) return 0;
    const double sigma = (record.lane || ops[0][1] < 0) ? laneSigma(slot) : ops[0][1];
    return std::isfinite(sigma) && sigma > 0 ? sigma : 0;
}

sk_sp<SkImageFilter> filterChain(FilterRecord& record, int slot) {
    const double sigma = record.dynamicSigma ? laneSigma(slot) : 0;
    if (record.built && (record.metal || sigma == record.builtSigma)) return record.chain;
    record.built = true;
    record.builtSigma = sigma;
    record.chain = buildFilterChain(record, slot, 1, 1);
    return record.chain;
}

// expandFilterOutsets: the farthest one blur reaches, three sigmas
double filterReach(const FilterRecord& record, int slot, bool backdrop) {
    double reach = 0, shadows = 0;
    if (record.css) {
        for (const auto& op : record.ops) {
            if (op.code == peach_filter_ops::kBlur) {
                if (const double sigma = filterSigma(op, slot); sigma > 0)
                    reach = backdrop ? reach + std::ceil(3 * sigma) : std::max(reach, 3 * sigma);
            } else if (!backdrop && op.code == peach_filter_ops::kDropShadow && op.in[7] > 0) {
                shadows += std::max(std::abs(op.in[1]), std::abs(op.in[2])) + 1.5 * op.in[3];
            }
        }
        return reach + shadows;
    }
    const auto& ops = peach_style_store::effectRecord(slot).filterOps;
    for (const auto& op : ops) {
        if (static_cast<int>(op[0]) != peach_filter_ops::kBlur) continue;
        const double sigma = (record.lane && &op == &ops.front()) || op[1] < 0
            ? laneSigma(slot) : op[1];
        if (std::isfinite(sigma) && sigma > 0)
            reach = backdrop ? reach + std::ceil(3 * sigma) : std::max(reach, 3 * sigma);
    }
    return reach;
}

const int32_t* ints(int slot);
const double* doubles(int slot);

bool paintsAndroid = false;
int paintPersonality = 0;
int paintInterfaceOrientation = 1;
int paintMode = 0;
PaintDevice paintDevice;
void elevationReach(int slot, double elevation, double scale, double lightX, double lightZ,
                    double radius, double& horizontal, double& vertical) {
    double originX, originY;
    absolutePosition(slot, true, originX, originY);
    const double ratio = jsMax(0, jsMin(0.95, elevation / (lightZ - elevation)));
    const double ambient = jsMin((elevation * scale) / 2, 150) / scale;
    const double layoutW = doubles(slot)[kWidth], layoutH = doubles(slot)[kHeight];
    const double farX =
            jsMax(std::abs(originX - lightX), std::abs(originX + layoutW - lightX));
    const double farY = jsMax(std::abs(originY), std::abs(originY + layoutH));
    horizontal = std::ceil((jsMax(ambient, ratio * (radius + farX)) + 1) * scale) / scale;
    vertical = std::ceil((jsMax(ambient, ratio * (radius + farY)) + 1) * scale) / scale;
}
std::unordered_map<int, std::vector<int32_t>> hostedPortals;
uint64_t hostedPortalsVersion = 0;

std::unordered_map<int, EmbeddedPicture> embeddedPictures;
std::unordered_map<uint32_t, int> embeddedReaders;
std::vector<EmbeddedRaster> embeddedRasters;
std::vector<int32_t> paintedImages;
std::vector<double> paintDamageOutput;
double retainedCensusTotals[kCensusStats] = {};
std::vector<int32_t> order;


// a node's effects' reach past its w x h box: its legacy shadow and shadow
// path, an android elevation when `elevation` asks, its filter, backdrop blur,
// liquid glass capture and rect, box shadows, text shadow, numeric text roll
// and outline, with the parameters a presented animation moves. `clips` is
// its overflow clip, which a legacy shadow on the node's own layer stays
// inside
void effectOutsets(int slot, double w, double h, bool clips, bool elevation, double out[4],
                   bool includeFilter) {
    using namespace peach_style_store;
    const int tag = ints(slot)[kTag];
    const auto& moved = peach_animated_reach::table();
    DamageOutsets reach;
    if (backdropRecord(slot).warp == 1) {
        const auto& warp = paintStyleValue(slot, "_coreAnimationWarp");
        if (warp.get("kind").text == "pageCurl") {
            const auto p = warp.get("progress").number;
            const auto pad = peach_core_animation_warp::Curl(p, w, h).outsets(w, h);
            reach.expand(pad[0], pad[1], pad[2], pad[3]);
        } else if (warp.get("kind").text == "backgroundExtension") {
            const auto& dev = peach_core_scene::sceneDevice();
            reach.expand(std::max(dev.safe_left, warp.get("left").number),
                         std::max(dev.safe_top, warp.get("top").number),
                         std::max(dev.safe_right, warp.get("right").number),
                         std::max(dev.safe_bottom, warp.get("bottom").number));
        }
    }
    if (ints(slot)[kPaintBits] & kPaintBorder) {
        const auto image = peach_paint::cssBorderImagePosition(slot);
        if (image != peach_paint::cssBorderImages.end() && image->slot == slot) {
            const auto* widths = doubles(slot) + kBorderWidths;
            reach.expand(image->outset(3, widths), image->outset(0, widths),
                         image->outset(1, widths), image->outset(2, widths));
        }
    }
    const ShadowReach shadow = shadowReach(slot);
    if (!paintsAndroid && shadow.legacy &&
        !(clips && visualOutlineWidth(slot) <= 0 && !shadow.boxShadow)) {
        const double sigma =
                moved.value(slot, tag, peach_animated_reach::kShadowRadius, shadow.sigma);
        reach.blur(shadow.offsetX, shadow.offsetY, std::max(0.0, sigma) * 3);
        double path[5];
        if (borderShadowPath(slot, path) == 2) {
            for (int i = 0; i < 4; i++)
                path[i] = moved.value(slot, tag, peach_animated_reach::kShadowPathX + i, path[i]);
            reach.left += std::max(0.0, -path[0]);
            reach.top += std::max(0.0, -path[1]);
            reach.right += std::max(0.0, path[0] + path[2] - w);
            reach.bottom += std::max(0.0, path[1] + path[3] - h);
        }
    }
    if (elevation && paintsAndroid && shadow.elevation > 0) {
        double horizontal, vertical;
        elevationReach(slot, shadow.elevation, paintDevice.scale, paintDevice.width / 2,
                       (500 * (std::min(paintDevice.width, paintDevice.height) / 450 + 2)) / 3,
                       800, horizontal, vertical);
        reach.expand(horizontal, vertical, horizontal, vertical);
    }
    const EffectRecord& effect = effectRecord(slot);
    if (includeFilter) {
        reach.expand(effect.filter[0], effect.filter[1], effect.filter[2], effect.filter[3]);
        if (const FilterRecord* filter = filterRecord(slot)) {
            const double blur = filterReach(*filter, slot);
            reach.expand(blur, blur, blur, blur);
        }
    }
    const double backdrop =
            moved.value(slot, tag, peach_animated_reach::kBackdropFilter, backdropSigma(slot));
    if (backdrop > 0) {
        const double outset = std::max(1.0, std::ceil(backdrop * 3));
        reach.expand(outset, outset, outset, outset);
    }
    const auto controllerGlass = peach_core_scene::controllerGlass(slot);
    if (effect.glass || !controllerGlass.empty()) {
        using peach_glass_resolve::Field;
        using peach_glass_resolve::fieldOffset;
        const auto materialField = [&](Field field, double authored) {
            if (controllerGlass.empty()) return authored;
            const double value = controllerGlass[fieldOffset(field)];
            return std::isfinite(value) ? value : authored;
        };
        const auto* glass = peach_animated_glass::at(slot, tag);
        auto glassValue = [&](int parameter, double fallback) {
            return glass && (glass->mask & (1 << parameter)) ? glass->values[parameter] : fallback;
        };
        double rect[4];
        for (int i = 0; i < 4; i++)
            rect[i] = glassValue(peach_animated_glass::kRectX + i, effect.rect[i]);
        const double reference = materialField(Field::MaterialReferenceSize, 0);
        const double width = reference > 0 ? reference : effect.glassRect ? rect[2] : w;
        const double height = reference > 0 ? reference : effect.glassRect ? rect[3] : h;
        const double intensity =
                glassValue(peach_animated_glass::kInteractionIntensity,
                           materialField(Field::InteractionIntensity, effect.glassIntensity));
        const int material = materialField(Field::Material, effect.glassMaterial);
        const double padding = materialField(Field::CapturePadding, effect.glassPadding);
        const double capture =
                (material < 0 ? padding
                              : std::max(padding, peach_glass::materialExtent(material, intensity,
                                                                            width, height))) +
                glassContainerSpacing(slot) / 4;
        // liquid-glass-rect.ts liquidGlassRectExtent: the rect and its merge
        // members, each grown by the bridge's spacing/4
        const bool painted = effect.glassRect && rect[2] > 0 && rect[3] > 0;
        const auto rectBounds = peach_paint::glassRectExtent(rect, effect.members.data(), painted ? effect.members.size() / 4 : 0, effect.mergeSpacing);
        const double left = rectBounds.left, top = rectBounds.top, right = rectBounds.right, bottom = rectBounds.bottom;
        if (capture > 0 || painted) {
            reach.expand(capture + (painted ? std::max(0.0, -left) : 0),
                         capture + (painted ? std::max(0.0, -top) : 0),
                         capture + (painted ? std::max(0.0, right - w) : 0),
                         capture + (painted ? std::max(0.0, bottom - h) : 0));
        }
    } else if (glassPrograms.has(slot)) {
        const double capture = glassPrograms.visualPadding(slot, tag, w, h) + glassContainerSpacing(slot) / 4;
        if (capture > 0) reach.expand(capture, capture, capture, capture);
    }
    shadowDamageOutsets(slot, reach);
    textDamageOutsets(slot, effect.numericText, reach);
    visualDamageOutsets(slot, reach);
    out[0] = reach.left;
    out[1] = reach.top;
    out[2] = reach.right;
    out[3] = reach.bottom;
}

// a box's blender, by scene slot, written at classification: its backdrop
// color matrix, soft light or legacy vibrancy
std::vector<sk_sp<SkBlender>> slotBlenders;
std::vector<bool> slotBackdropMatrix;

// a backdrop color matrix drawn into a captured offscreen blends what lies
// behind the capture, never the offscreen's own empty pixels
sk_sp<SkShader> backdropMatrixShader(SkCanvas* canvas, SkBlender* blender, const SkRect& local) {
    auto backdrop = glassPrograms.captureBackdrop(canvas, local);
    if (!backdrop) return nullptr;
    return SkShaders::Blend(sk_ref_sp(blender), std::move(backdrop),
                            SkShaders::Color(SK_ColorWHITE));
}

// a backdrop color matrix layer in a captured offscreen opens plain, and its
// content's coverage takes the matrix ink of the captured backdrop as it restores
struct BackdropInkLayer {
    sk_sp<SkShader> ink;
    SkM44 matrix;
};

// iOS stripe captures put the 4pt grabber's sampling strip at 14pt high.
// choose one polarity, then average the clamped inks with a roughly half-width
// gaussian. the coprime stride distributes the taps vertically too.
sk_sp<SkShader> adaptivePlusInk(SkCanvas* canvas, const SkRect& box,
                               const peach_style_store::BackdropRecord& style) {
    auto backdrop = glassPrograms.captureBackdrop(canvas, box.makeOutset(0, 1.25f * box.height()));
    if (!backdrop || box.isEmpty()) return nullptr;
    static const auto effect = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"(
uniform shader backdrop;
uniform float3 darker;
uniform float3 lighter;
uniform float split;
uniform float4 strip;
half4 main(float2 p) {
    float3 total = float3(0), low = float3(0), high = float3(0);
    float weight = 0;
    for (int i = 0; i < 30; ++i) {
        float t = (float(i) + 0.5) / 30.0;
        float2 q = strip.xy + (float2(t, fract(t * 11.0)) - 0.5) * strip.zw;
        float3 d = float3(backdrop.eval(q).rgb);
        total += d;
        float dx = (p.x - q.x) / strip.z;
        float w = exp(-2.2 * dx * dx);
        low += w * max(float3(0), d + darker - 1);
        high += w * min(float3(1), d + lighter);
        weight += w;
    }
    float luma = dot(total, float3(0.2126, 0.7152, 0.0722));
    return half4(half3((luma > split * 30 ? low : high) / weight), 1);
})"));
        if (!made) peach_fatal(error.c_str());
        return made;
    }();
    const auto colors = style.plusUniforms(peach_paint::policyContext.dark);
    float u[11];
    std::copy(colors.begin(), colors.end(), u);
    u[7] = box.centerX();
    u[8] = box.centerY();
    u[9] = box.width();
    u[10] = box.height() * 3.5f;
    SkRuntimeEffect::ChildPtr child[] = {std::move(backdrop)};
    return effect->makeShader(SkData::MakeWithCopy(u, sizeof(u)), child);
}

bool openBackdropInkLayer(SkCanvas* canvas, SkBlender* blender, const SkRect* bounds,
                          const peach_style_store::BackdropRecord& style, const SkRect& box,
                          BackdropInkLayer& layer) {
    if (style.plusColors == peach_style_store::kAdaptivePlusVibrancy)
        layer.ink = adaptivePlusInk(canvas, box, style);
    else if (glassPrograms.capturing())
        layer.ink = backdropMatrixShader(canvas, blender,
                                         bounds ? *bounds : canvas->getLocalClipBounds());
    if (!layer.ink) return false;
    layer.matrix = canvas->getLocalToDevice();
    canvas->saveLayer(bounds, nullptr);
    return true;
}
void restoreBackdropInkLayer(SkCanvas* canvas, const BackdropInkLayer& layer) {
    canvas->setMatrix(layer.matrix);
    SkPaint paint;
    paint.setShader(layer.ink);
    paint.setBlendMode(SkBlendMode::kSrcIn);
    canvas->drawPaint(paint);
    canvas->restore();
}

// legacy uikit vibrancy preserves source rgb: burn or dodge first, then the
// source tinted by the resulting luminance to the fourth power. measured flat
// backdrops pin both color multipliers to white, with the tint applied last.
sk_sp<SkRuntimeEffect> legacyVibrancyEffect(bool dark) {
    static const auto make = [](bool darkMode) {
        SkString source(darkMode ? "const bool dark = true;\n" : "const bool dark = false;\n");
        source.append(R"(
half4 main(half4 src, half4 dst) {
  float sa = float(src.a), da = float(dst.a);
  float3 s = float3(src.rgb), d = float3(dst.rgb);
  float alpha = sa + da - sa * da;
  float3 remainder = d * (1 - sa) + s * (1 - da);
  float3 overlap;
  if (dark) {
    float3 denominator = sa - s;
    overlap = mix(float3(sa * da), d * sa * sa / max(denominator, float3(0.000001)),
                  step(float3(0.000001), denominator));
  } else {
    overlap = (sa * da - sa * sa * (da - d) / max(s, float3(0.000001))) *
              step(float3(0.000001), s);
  }
  float3 blended = clamp(remainder + overlap, float3(0), float3(alpha));
  float luminance = dot(blended, float3(0.2125, 0.7154, 0.0721));
  float weight = clamp(dark ? 1 - luminance : luminance, 0, 1);
  weight *= weight;
  weight *= weight;
  return half4(blended * (1 - sa * weight) + s * weight,
               alpha * (1 - sa * weight) + sa * weight);
}
)");
        auto [effect, error] = SkRuntimeEffect::MakeForBlender(source);
        if (!effect) peach_fatal("the legacy vibrancy blend effect did not compile");
        return effect;
    };
    static const sk_sp<SkRuntimeEffect> lightEffect = make(false);
    static const sk_sp<SkRuntimeEffect> darkEffect = make(true);
    return dark ? darkEffect : lightEffect;
}

sk_sp<SkRuntimeEffect> blendEffect(int kind) {
    static const char* sources[] = {
        R"(uniform float3x3 matrix;
uniform float3 bias;
uniform float4 coverage;
half4 main(half4 src, half4 dst) {
half3 d = dst.a > 0 ? dst.rgb / dst.a : half3(0);
half3 v = clamp(half3(matrix * float3(d) + bias), half3(0), half3(1));
half weight = half(clamp(dot(coverage, float4(float3(d), 1)), 0, 1));
half4 result = half4(mix(dst.rgb, v * dst.a, weight * src.a), dst.a);
if (coverage.w > 1.5) {
  float3 rows = matrix * float3(1);
  float share = dot(rows, float3(1)) / 3;
  float3 ink = bias;
  if (coverage.w > 2.5) {
    ink += rows;
    share = min(share, min(ink.r, min(ink.g, ink.b)));
    ink -= share;
  }
  result += half4(float4(ink, 1 - share)) * src.a * (1 - dst.a);
}
return result;
})",
        R"(half4 main(half4 src, half4 dst) {
half3 lit = dst.a > 0 ? (src.a - 2 * src.rgb) * dst.rgb * dst.rgb / dst.a + 2 * src.rgb * dst.rgb : half3(0);
return half4(src.rgb * (1 - dst.a) + dst.rgb * (1 - src.a) + lit, src.a + dst.a - src.a * dst.a);
})",
        R"(half4 main(half4 src, half4 dst) {
half overflow = max(half(0), src.a + dst.a - 1);
return half4(max(half3(0), src.rgb + dst.rgb - overflow), min(half(1), src.a + dst.a));
})",
        R"(uniform half3 darker;
uniform half3 lighter;
uniform half split;
half4 main(half4 src, half4 dst) {
half3 d = dst.a > 0 ? dst.rgb / dst.a : half3(0);
half3 v = dot(d, half3(0.2126, 0.7152, 0.0722)) > split ? max(half3(0), d + darker - 1) : min(half3(1), d + lighter);
return half4(mix(dst.rgb, v * dst.a, src.a), dst.a);
})",
        R"(uniform float3 multiplier;
half4 main(half4 src, half4 dst) {
half3 s = half3(multiplier) * src.a;
half a = src.a + dst.a - src.a * dst.a;
half3 rgb = s * (1 - dst.a) + dst.rgb * (1 - src.a) + s * dst.rgb;
return half4(clamp(rgb, half3(0), half3(a)), a);
})",
    };
    static sk_sp<SkRuntimeEffect> effects[5];
    if (kind < 0 || kind >= 5) peach_fatal("invalid native blend effect");
    if (!effects[kind]) {
        auto [effect, error] = SkRuntimeEffect::MakeForBlender(SkString(sources[kind]));
        if (!effect) peach_fatal("the native blend effect did not compile");
        effects[kind] = std::move(effect);
    }
    return effects[kind];
}


// whether a blurred group holds vibrant ink and no filter of its own beneath
bool passesBlurToInk(int root) {
    bool vibrant = false;
    const auto scan = [&](const auto& self, int slot) -> bool {
        for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            if (filterRecord(child)) return false;
            const auto& backdrop = peach_style_store::backdropRecord(child);
            vibrant |= backdrop.matrix || backdrop.plus || backdrop.legacy;
            if (!self(self, child)) return false;
        }
        return true;
    };
    return scan(scan, root) && vibrant;
}

bool sourceLinearBlendMode(int mode) {
    return mode == 3 || mode == 4 || mode == 6 || mode == 7 || mode == 12 || mode == 13 ||
           mode == PEACH_ENUM_mixBlendMode_destination_out || mode == peach_style_store::kUIKitBlendSourceAtop;
}

constexpr SkBlendMode viewBlendModes[] = {
    SkBlendMode::kSrcOver, SkBlendMode::kPlus, SkBlendMode::kSrcOver,
    SkBlendMode::kMultiply, SkBlendMode::kScreen, SkBlendMode::kOverlay,
    SkBlendMode::kDarken, SkBlendMode::kLighten, SkBlendMode::kColorDodge,
    SkBlendMode::kColorBurn, SkBlendMode::kHardLight, SkBlendMode::kSoftLight,
    SkBlendMode::kDifference, SkBlendMode::kExclusion, SkBlendMode::kHue,
    SkBlendMode::kSaturation, SkBlendMode::kColor, SkBlendMode::kLuminosity,
    SkBlendMode::kDstOut, SkBlendMode::kSrcATop, SkBlendMode::kClear,
    SkBlendMode::kSrc, SkBlendMode::kSrcIn, SkBlendMode::kSrcOut, SkBlendMode::kDstOver,
    SkBlendMode::kDstIn, SkBlendMode::kDstATop, SkBlendMode::kXor};
static_assert(std::size(viewBlendModes) == peach_style_store::kUIKitBlendCount);

int viewBlendEffect(unsigned mode) {
    return mode == 2 ? 2 : mode == 11 && !paintsAndroid ? 1 : -1;
}

std::vector<std::unique_ptr<MaterialRecord>> materials;
std::unordered_map<int, VariableBlurRecord> variableBlurs;
peach_uikit_glass::VariableBlur variableBlur;
std::unordered_map<SkSurface*, std::unordered_map<std::string, BackdropGroupCapture>> backdropGroups;
uint64_t backdropGroupVersion = 0;
std::unordered_map<int, std::array<double, 13>> backdropGroupInputs;
std::vector<int> frameWalkedRoots;
std::unordered_map<int, uint32_t> frameMaterialImages;
std::unordered_map<int, uint32_t> frameVariableBlurImages;
std::unordered_map<int, ImportedGlassContent> importedGlassContent;
std::vector<ScrollIndicatorRecord> scrollIndicators;
std::vector<int32_t> liveIndicators;
std::vector<FadingEdgeRecord> fadingEdges;

// a subtree's ink from its last walk that drew every node in it here and culled
// none: the device bounds of its draws mapped back under the node's own
// matrix, relative to its painted origin. it holds while the node, its paint
// generations and the table's floor, its bounds generation, and the density,

std::vector<InkRecord> inkRecords;
std::vector<uint64_t> retainedRevisions;
std::vector<uint64_t> retainedProgramRevisions;
uint64_t retainedRevision = 0;
std::vector<uint64_t> retainedOrderRevisions;
uint64_t retainedOrderRevision = 0;
std::vector<RetainedSite> retainedSites;
extern bool walkInStaticSubtree;


void retainedSite(int slot, bool live) {
    if (slot >= static_cast<int>(retainedSites.size())) retainedSites.resize(slot + 1);
    RetainedSite& site = retainedSites[slot];
    const int32_t tag = ints(slot)[kTag];
    if (site.tag != tag) site = {tag, live, false, !live};
    else {
        site.live = live;
        if (!live) site.everStatic = true;
    }
}

// -1 invalidates every intrinsic record for a new floor or parameter owner.
double extentParameterFloor = 0;
double extentPaintFloor = 0;
double extentParameterSerial = 0;
bool paintInvalidationActive = false;
uint64_t walkEpoch = 0;
int retainedBatchDepth = 0;
double batchExtentSerial = 0;
uint64_t batchRetainedRevision = 0;
double batchOutputVersion = 0;
// the newest publication at each slot, and at it or anywhere under it
std::vector<double> extentOwnGenerations;
std::vector<double> extentParameterGenerations;
void invalidateExtentParameters(int slot) {
    if (!paintInvalidationActive) return;
    const bool batched = retainedBatchDepth > 0;
    const double serial = batched ? batchExtentSerial : ++extentParameterSerial;
    if (slot < 0 || !scene_integers) {
        extentParameterFloor = batched ? ++extentParameterSerial : serial;
        if (batched) batchExtentSerial = extentParameterFloor;
        return;
    }
    if (extentOwnGenerations.size() <= static_cast<size_t>(slot))
        extentOwnGenerations.resize(slot + 1);
    extentOwnGenerations[slot] = serial;
    for (int at = slot; at >= 0; at = ints(at)[kParent]) {
        if (extentParameterGenerations.size() <= static_cast<size_t>(at))
            extentParameterGenerations.resize(at + 1);
        if (batched && extentParameterGenerations[at] == serial) break;
        extentParameterGenerations[at] = serial;
    }
}

struct AncestorGenEntry {
    uint64_t epoch = 0;
    double clock = -1;
    double value = 0;
};
static std::vector<AncestorGenEntry> ancestorGenCache;
static std::vector<int> ancestorGenPath;

double ancestorGeneration(int slot) {
    const int parent = ints(slot)[kParent];
    if (parent < 0) return 0;
    if (!retainedWalk) {
        double ancestors = 0;
        for (int at = parent; at >= 0; at = ints(at)[kParent])
            ancestors = std::max(ancestors, doubles(at)[kSelfGen]);
        return ancestors;
    }
    const double* clock = peach_scene_bookkeeping_clock();
    const double clock0 = clock ? clock[0] : -1;
    // the paint walk may already be deep on a WebKit worker stack.
    double value = 0;
    for (int at = slot; ints(at)[kParent] >= 0; at = ints(at)[kParent]) {
        if (static_cast<size_t>(at) >= ancestorGenCache.size()) {
            ancestorGenCache.resize(static_cast<size_t>(at) + 1);
        } else {
            const auto& cached = ancestorGenCache[at];
            if (cached.epoch == walkEpoch && cached.clock == clock0) {
                value = cached.value;
                break;
            }
        }
        ancestorGenPath.push_back(at);
    }
    while (!ancestorGenPath.empty()) {
        const int at = ancestorGenPath.back();
        ancestorGenPath.pop_back();
        value = std::max(value, doubles(ints(at)[kParent])[kSelfGen]);
        ancestorGenCache[at] = {walkEpoch, clock0, value};
    }
    return value;
}

bool extentTransformed(int slot) {
    return (ints(slot)[kFlags] & kTransformStyle) && peach_style_store::transformActive(slot);
}

// a caller walking down a subtree passes ancestorGeneration as it carries it
ExtentParameterKey extentParameterKey(int slot, double w, double h,
                                     const ExtentParameterKey& previous,
                                     int reads,
                                     double ancestorGen) {
    const double* d = doubles(slot);
    const int kind = ints(slot)[kPaintKind];
    // a size-free box under a native animation alone follows its size in
    // intrinsicPaintExtent, so it keys as a still node does
    const bool liveBox = (peach_classic_layout::active(slot) ||
                          (peach_animation::drivesSlot(slot) && !(reads & kPaintExtentSizeFree))) &&
                         (kind == kKindBox || kind == kKindHost || kind == kKindMaskedView);
    // unbounded transforms and live boxes depend on the layout bounds.
    const int flags = ints(slot)[kFlags];
    const bool positioned = liveBox || ((flags & (kTransformStyle | kExtentTransform)) &&
                                        (!(flags & kTransformStyle) || (flags & kTransformUnbounded)));
    const double ancestors = !(reads & kPaintExtentAncestors) ? 0
                             : std::isnan(ancestorGen) ? ancestorGeneration(slot)
                                                       : ancestorGen;
    const std::vector<double>& generations = reads & kPaintExtentDescendants
                                                     ? extentParameterGenerations
                                                     : extentOwnGenerations;
    const double parameters =
            static_cast<size_t>(slot) < generations.size() ? generations[slot] : 0;
    // the publisher reads no position beside that matrix, which a layout commit
    // otherwise resolves, and its own size is in the key. a live box keys no
    // size, so its geometry and subtree generations refresh it at each layout
    // commit; any other node's subtree content reaches it through its
    // parameter generation when its publisher read that subtree
    return {ints(slot)[kTag], d[kSelfGen], liveBox ? d[kSubGen] : 0, ancestors,
            positioned ? (d[kBoundsGen] >= 0 ? d[kBoundsGen] : previous.bounds) : 0,
            extentParameterFloor, extentPaintFloor, parameters,
            liveBox ? 0 : w, liveBox ? 0 : h,
            liveBox ? 0 : d[kWidth], liveBox ? 0 : d[kHeight], extentTransformed(slot)};
}

int layerBounds(const Walk& walk, int slot, double x, double y, double w, double h,
                int parent, double* out);

// the device bounds, in points, of the approximate motion draws since the
// last peach_walk_motion_take
peach_damage::Rect motionBounds;

// a motion draw over local box (x, y, w, h) on `canvas`, whose device bounds
// repaint exactly once app motion ends. a walk without a damage accumulator
// may draw off the surface, so its draws repaint the whole surface. a strip or
// table raster draws into an image whose own draw notes its bounds
void noteMotion(SkCanvas* canvas, int damageId, double dpr, double x, double y, double w,
                double h) {
    if (scrollRaster || tableRaster) return;
    SkMatrix total = canvas->getTotalMatrix();
    SkCanvas* onto = canvas;
    if (canvas == maskRecordingCanvas && maskOuterCanvas) {
        total.postConcat(maskOuterCanvas->getTotalMatrix());
        onto = maskOuterCanvas;
        damageId = maskOuterDamageId;
    }
    double device[9];
    for (int i = 0; i < 9; i++) device[i] = total.get(i);
    Rect projected;
    if (!damageId || !projectedBounds(device, x, y, w, h, projected)) {
        motionDrawn = true;
        peach_damage::unite(motionBounds, peach_damage::fullRect());
        return;
    }
    const SkIRect clip = onto->getDeviceClipBounds();
    if (!dpr) dpr = 1;
    const double left = jsMax(static_cast<double>(clip.left()), std::floor(projected.x) - 1);
    const double top = jsMax(static_cast<double>(clip.top()), std::floor(projected.y) - 1);
    const double right =
            jsMin(static_cast<double>(clip.right()), std::ceil(projected.x + projected.w) + 1);
    const double bottom =
            jsMin(static_cast<double>(clip.bottom()), std::ceil(projected.y + projected.h) + 1);
    if (!(right > left) || !(bottom > top)) return;
    motionDrawn = true;
    peach_damage::unite(motionBounds,
                        peach_damage::box(left / dpr, top / dpr, right / dpr, bottom / dpr));
}

// the canvas's total matrix as canvas.getTotalMatrix reads it, times the
// local matrix as CanvasKit.Matrix.multiply sums it
void deviceMatrix(SkCanvas* canvas, const double* local, double out[9]) {
    const SkMatrix total = canvas->getTotalMatrix();
    double t[9];
    for (int i = 0; i < 9; i++) t[i] = total.get(i);
    if (!local) {
        std::copy(t, t + 9, out);
        return;
    }
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            double acc = 0;
            for (int k = 0; k < 3; k++) acc += t[3 * r + k] * local[3 * k + c];
            out[r * 3 + c] = acc;
        }
    }
}


// the device scale a draw must fold into its own antialiasing: a boundary
// recording and a retained program both record at point scale and replay
// into the device canvas, so the canvas matrix alone reads one
double recordingScale(const Walk& walk) {
    return (walk.flags & kWalkRecording) || walk.retaining ? walk.dpr : 1;
}

// outer chunk recordings declare their pending device scale while their
// canvas is borrowed. immutable operations use no scene or walk after finish.
double recordingPendingScale(SkCanvas* canvas) {
    const auto outer = peach_recorded::canvases.find(canvas);
    if (outer != peach_recorded::canvases.end()) return outer->second.dpr;
    return retainedWalk && retainedWalk->canvas == canvas ? recordingScale(*retainedWalk) : 1;
}

// layout settles on the phone's pixels. a canvas with fewer of them puts those edges between
// two of its own, where a hairline covers neither and a rounded row parts from the square one
// under it, so such a box moves to the pixels drawCoreAnimationRect picks.
void settleOnCanvasPixels(const Walk& walk, double& x, double& y, double& w, double& h) {
    if (paintPersonality != 1 || !(walk.dpr < paintDevice.scale)) return;
    const auto matrix = walk.canvas->getTotalMatrix();
    const double pending = recordingScale(walk);
    if (!matrix.isScaleTranslate() || std::abs(matrix.getScaleX() * pending - walk.dpr) > 1e-3 ||
        std::abs(matrix.getScaleY() * pending - walk.dpr) > 1e-3)
        return;
    const double ox = matrix.getTranslateX() * pending / walk.dpr;
    const double oy = matrix.getTranslateY() * pending / walk.dpr;
    double edges[] = {x + ox, y + oy, x + w + ox, y + h + oy};
    for (double& edge : edges) {
        // a box still moving is between the phone's pixels too, and keeps its soft edge
        const double phone = edge * paintDevice.scale;
        if (std::abs(phone - std::round(phone)) > 0.02) return;
        edge = std::ceil(edge * walk.dpr - 0.5) / walk.dpr;
    }
    // a separator is often a view a hairline high, and it still takes a pixel
    if (w > 0) edges[2] = std::max(edges[2], edges[0] + 1 / walk.dpr);
    if (h > 0) edges[3] = std::max(edges[3], edges[1] + 1 / walk.dpr);
    x = edges[0] - ox;
    y = edges[1] - oy;
    w = edges[2] - edges[0];
    h = edges[3] - edges[1];
}

bool drawCoreAnimationRect(SkCanvas* canvas, const SkColor4f& color, const SkRect& rect) {
    const auto matrix = canvas->getTotalMatrix();
    if (!matrix.rectStaysRect()) return false;
    const SkRect deviceRect = matrix.mapRect(rect);
    if (!deviceRect.isFinite()) return false;
    // core animation includes pixel centers on the near edges only
    const auto edge = [](float point) { return std::ceil(double(point) - 0.5); };
    const SkRect snapped = SkRect::MakeLTRB(edge(deviceRect.left()), edge(deviceRect.top()),
                                          edge(deviceRect.right()), edge(deviceRect.bottom()));
    SkPaint paint;
    paint.setColor(color, nullptr);
    if (snapped == deviceRect) {
        canvas->drawRect(rect, paint);
    } else if (!snapped.isEmpty()) {
        SkAutoCanvasRestore restore(canvas, true);
        canvas->resetMatrix();
        canvas->drawRect(snapped, paint);
    }
    return true;
}

// continuous fill coverage reads the playback canvas scale. retaining the
// operation keeps that input live while its immutable paint stays owned by
// the same retained program as the surrounding drawing.
class RetainedFillDraw final : public SkDrawable {
public:
    RetainedFillDraw(SkColor4f color, std::array<double, 9> geometry, int antiAlias,
                     int blendMode, SkShader* shader, SkBlender* blender, int caRounded,
                     bool coreAnimationRect)
        : fColor(color), fGeometry(geometry), fAntiAlias(antiAlias), fBlendMode(blendMode),
          fShader(sk_ref_sp(shader)), fBlender(sk_ref_sp(blender)), fCaRounded(caRounded),
          fCoreAnimationRect(coreAnimationRect) {}
private:
    // coverage reaches outside the authored box by a playback-sized pixel.
    SkRect onGetBounds() override { return SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f); }
    void onDraw(SkCanvas* canvas) override {
        const auto& g = fGeometry;
        if (fCoreAnimationRect &&
            drawCoreAnimationRect(canvas, fColor, SkRect::MakeXYWH(g[0], g[1], g[2], g[3]))) return;
        peach_box_fill(canvas, fColor.fR, fColor.fG, fColor.fB, fColor.fA,
                       g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7], g[8],
                       fAntiAlias, fBlendMode, fShader.get(), fBlender.get(), fCaRounded,
                       recordingPendingScale(canvas));
    }
    SkColor4f fColor;
    std::array<double, 9> fGeometry;
    int fAntiAlias, fBlendMode;
    sk_sp<SkShader> fShader;
    sk_sp<SkBlender> fBlender;
    int fCaRounded;
    bool fCoreAnimationRect;
};



void paintFill(Walk& walk, float r, float g, float b, float a, double x, double y,
               double w, double h, double tl, double tr, double br, double bl,
               double shape, int antiAlias, int blendMode, SkShader* shader,
               SkBlender* blender, int caRounded, const peach_paint::CssRoundedBox* cssBox,
               bool coreAnimationLayer) {
    if (cssBox) {
        SkPaint paint;
        paint.setColor(SkColor4f{r, g, b, a}, nullptr);
        paint.setAntiAlias(true);
        if (blendMode >= 0) paint.setBlendMode(static_cast<SkBlendMode>(blendMode));
        if (shader) paint.setShader(sk_ref_sp(shader));
        if (blender) paint.setBlender(sk_ref_sp(blender));
        cssBox->draw(walk.canvas, paint);
        return;
    }
    settleOnCanvasPixels(walk, x, y, w, h);
    const std::array<double, 9> geometry = {x, y, w, h, tl, tr, br, bl, shape};
    const bool coreAnimationRect = coreAnimationLayer && !shader && !blender && blendMode < 0 &&
        shape < 0 && tl == 0 && tr == 0 && br == 0 && bl == 0;
    // android views fill a plain rect by pixel centers, so boxes that share an edge leave no seam.
    if (walk.android && shape < 0 && tl == 0 && tr == 0 && br == 0 && bl == 0 &&
        std::min(w, h) * walk.dpr >= 1 && walk.canvas->getTotalMatrix().rectStaysRect())
        antiAlias = 0;
    const auto outer = peach_recorded::canvases.find(walk.canvas);
    if ((walk.retaining || outer != peach_recorded::canvases.end()) &&
        (coreAnimationRect || (shape == 1 && tl > 0 &&
                               peach_box::radiiCircular(geometry.data() + 4, w, h)))) {
        if (walk.retaining) walk.retainedLive++;
        if (outer != peach_recorded::canvases.end()) outer->second.live = true;
        const auto draw = sk_make_sp<RetainedFillDraw>(SkColor4f{r, g, b, a}, geometry,
                                                      antiAlias, blendMode, shader, blender,
                                                      caRounded, coreAnimationRect);
        walk.canvas->drawDrawable(draw.get());
        return;
    }
    const bool trackLevelScrim = walk.surface && !walk.retaining &&
        !(walk.flags & kWalkRecording) && !shader && !blender && blendMode < 0 &&
        tl == 0 && tr == 0 && br == 0 && bl == 0 && shape <= 0 &&
        walk.canvas == walk.surface->getCanvas() &&
        glassMaterial.levels().current(walk.surface) != nullptr &&
        walk.canvas->getTotalMatrix().rectStaysRect();
    bool coversSurface = false;
    if (trackLevelScrim) {
        auto* device = SkCanvasPriv::TopDevice(walk.canvas);
        // portal damage limits replay. an authored clip has its own canvas save.
        const bool damageOnly = walk.scissored &&
            walk.portalScissorDepth == walk.canvas->getSaveCount() &&
            device->isClipRect() && device->devClipBounds() == walk.scissor;
        coversSurface = peach_backdrop::persistentDevice(walk.canvas, device) &&
            (device->isClipWideOpen() || damageOnly) && walk.canvas->getTotalMatrix()
                .mapRect(SkRect::MakeXYWH(x, y, w, h))
                .contains(SkRect::MakeWH(walk.surface->width(), walk.surface->height()));
    }
    if (!coreAnimationRect ||
        !drawCoreAnimationRect(walk.canvas, {r, g, b, a}, SkRect::MakeXYWH(x, y, w, h))) {
        peach_box_fill(walk.canvas, r, g, b, a, x, y, w, h, tl, tr, br, bl, shape,
                       antiAlias, blendMode, shader, blender, caRounded, recordingScale(walk));
    }
    if (coversSurface) glassMaterial.levels().noteScrim(walk.surface, {r, g, b, a});
}

// whether ink in these device pixels can change a pixel the damage clip repaints
bool damageKeeps(const Walk& walk, const SkIRect& ink) {
    return SkIRect::Intersects(walk.scissor, ink);
}

bool paintBounded(const Walk& walk, int slot, double ancestors) {
    extentPaintFloor = walk.floor;
    subtreePaintExtent(slot, walk.layoutVersion, walk.android, ancestors);
    return doubles(slot)[kBounded] == 1;
}

// isLayoutOutsideClip: half-open on the right and bottom
bool outsideClip(double x, double y, double w, double h, const Clip& clip) {
    return x + w <= clip.left || x >= clip.right || y + h <= clip.top || y >= clip.bottom;
}

void orderChildren(int parent);

// a hoisted member's parent origin below its stacking host's child origin:
// the layout offsets of the flattened views between them, which have no
// scroll, transform or clip (view-flattening.ts entryOrigin), and the path
// generation under those views' own generations
inline void entryOrigin(int host, int child, double& x, double& y, double& pathGen) {
    const int32_t* ci = ints(child);
    if (!(ci[kFlags] & kHoisted) && ci[kParent] == host) return;
    const bool css = peach_paint::cssPaintParent(child) == host;
    if (css) {
        const auto placement = peach_paint::projectedPlacement(child);
        x += placement.x;
        y += placement.y;
    }
    for (int a = ci[kParent]; a >= 0 && a != host; a = ints(a)[kParent]) {
        if (!css) {
            x += doubles(a)[kX];
            y += doubles(a)[kY];
        }
        pathGen = std::max(pathGen, doubles(a)[kSelfGen]);
    }
}



bool backingInMotion(const Walk& walk, const sk_sp<SkPicture>& picture) {
    const Backing* backing = backings.find(walk.canvas, picture, walk.dpr);
    return backing && backing->motion;
}

}  // namespace peach_walk

using namespace peach_walk;
using namespace peach_scene;

int glassContainerOwner(int slot, int* tag) {
    const int owner = nearestGlassContainer(slot);
    if (owner >= 0) *tag = ints(owner)[peach_scene::kTag];
    return owner;
}


namespace peach_walk {


bool clientHostLayerEnabled(const Walk& walk, int slot) {
    using namespace peach_paint;
    if (!policyChild(slot) || (walk.flags & kWalkLiveHosts)) return false;
    if (styleFacts(slot).policyBits & (kPolicyGlassEffectId | kPolicyGlassContainer)) return false;
    if ((ints(slot)[peach_scene::kFlags] & peach_scene::kSwiftUIOpacity) != 0 ||
        policyTrue(nodeProps(slot).get("_swiftUIOpacity"))) {
        const auto& opacity = policyStyle(slot, "opacity");
        if ((opacity.kind == kNull || opacity.kind == kUndefined ? 1 : opacity.numericValue()) < 1)
            return false;
    }
    return policyLayerHostReason(slot);
}
[[clang::noinline]] bool withinPrewarmReach(double x, double y, double w, double h) {
    if (w <= 0 || h <= 0) return false;
    SkScalar values[9];
    prewarmSlice.reachCanvas->getTotalMatrix().get9(values);
    double matrix[9];
    std::copy_n(values, 9, matrix);
    Rect bounds;
    if (!projectedBounds(matrix, x, y, x+w-x, y+h-y, bounds)) return true;
    const auto& pass = prewarmSlice;
    const double left = bounds.x / pass.reachDpr, top = bounds.y / pass.reachDpr;
    return (bounds.x+bounds.w)/pass.reachDpr >= -pass.viewRight*pass.reachX &&
        left <= pass.viewRight*(1+pass.reachX) &&
        (bounds.y+bounds.h)/pass.reachDpr >= -pass.viewBottom*pass.reachY &&
        top <= pass.viewBottom*(1+pass.reachY);
}

// a missed host whose chunks no longer hold, recorded at the children's origin
// drawNodeImpl gives them: by javascript for a javascript node
// (peach_walk_record), else here, and the walk composites them as it
// composites a current host. `record` takes the record's answer. null when
// javascript draws the node without a layer

bool paintedBox(const Walk& walk, int slot, double parentX, double parentY, double& x,
                double& y, double& w, double& h) {
    double sampled[4];
    peach_classic_layout::sample(slot, walk.frameMs, sampled);
    const double* d = doubles(slot);
    const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
    x = parentX + d[presented ? kPresentedX : kX];
    y = parentY + d[presented ? kPresentedY : kY];
    w = d[presented ? kPresentedWidth : kWidth];
    h = d[presented ? kPresentedHeight : kHeight];
    if (ints(slot)[kFlags] & kStickyHeader) {
        const auto pinned = stickyTranslate(slot);
        x += pinned.x;
        y += pinned.y;
    }
    if (peach_paint::policyContext.negctlEnabled && peach_paint::paintNegctlMoves(slot)) x += 1;
    if (!(w > 0 && h > 0)) return false;
    const double dpr = walk.dpr;
    if (h < 1) {
        y = jsRound(y * dpr) / dpr;
        h = jsMax(1 / dpr, h);
    }
    if (w < 1) {
        x = jsRound(x * dpr) / dpr;
        w = jsMax(1 / dpr, w);
    }
    if (ints(slot)[kPaintBits] & kPaintSwiftUIFrame) {
        const double right = jsRound((x + w) * dpr) / dpr;
        const double bottom = jsRound((y + h) * dpr) / dpr;
        x = jsRound(x * dpr) / dpr;
        y = jsRound(y * dpr) / dpr;
        w = right - x;
        h = bottom - y;
    }
    if (w != d[presented ? kPresentedWidth : kWidth] ||
        h != d[presented ? kPresentedHeight : kHeight]) {
        refreshResolvedMatrices(slot, w, h);
        if (ints(slot)[kFlags] & kOverflowClip) bumpHostOverflowClipEpoch();
    }
    return true;
}

// the caster's legacy shadows from the union of its silhouette boxes, its
// children starting at childX, childY: the boxes fill one layer whose filter
// keeps only their shadow, as the content-alpha shadow does

// a host culled before it has a record keeps the inputs it would composite
// under, so the record an idle prewarm publishes while it is out of view
// replays when it comes into view
void armCulledHost(const Walk& walk, int slot, double parentX, double parentY, double txOffX,
                   double txOffY, const Clip* clip) {
    if (ints(slot)[kPaintKind] != kKindHost || !hostReplays(walk, slot) ||
        autoRetainedGpu(walk, slot)) return;
    Layer& layer = layers.at(slot);
    if (layer.live) return;
    double x, y, w, h;
    if (!paintedBox(walk, slot, parentX, parentY, x, y, w, h)) return;
    double key[kKeySize];
    hostKey(walk, slot, x, y, w, h, parentX, parentY, txOffX, txOffY, clip, childOpacity(walk, slot), key);
    layer.arm(key, kArmedCull);
}


void nodeMatrix(const Walk& walk, int slot, double x, double y, double out[9]) {
    double local[9];
    const bool transformed = (ints(slot)[kFlags] & kTransform) != 0;
    if (transformed) paintMatrix(slot, x, y, local);
    deviceMatrix(walk.canvas, transformed ? local : nullptr, out);
}

// a draw's local bounds join the ink the visit in progress collects; under
// perspective no rect bounds it, so no ancestor records its ink
void addInk(Walk& walk, const SkRect& local) {
    if (!walk.collect) return;
    const SkM44& m = walk.canvas->getLocalToDevice();
    if (m.rc(3, 0) != 0.0f || m.rc(3, 1) != 0.0f || m.rc(3, 3) != 1.0f) {
        walk.unrecorded++;
        return;
    }
    const float sx = m.rc(0, 0), kx = m.rc(0, 1), tx = m.rc(0, 3);
    const float ky = m.rc(1, 0), sy = m.rc(1, 1), ty = m.rc(1, 3);
    if (kx == 0.0f && ky == 0.0f) {
        const float x0 = sx * local.fLeft + tx;
        const float x1 = sx * local.fRight + tx;
        const float y0 = sy * local.fTop + ty;
        const float y1 = sy * local.fBottom + ty;
        walk.ink.join(SkRect::MakeLTRB(
                std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)));
        return;
    }
    const float x0 = sx * local.fLeft + kx * local.fTop + tx;
    const float y0 = ky * local.fLeft + sy * local.fTop + ty;
    const float x1 = sx * local.fRight + kx * local.fTop + tx;
    const float y1 = ky * local.fRight + sy * local.fTop + ty;
    const float x2 = sx * local.fLeft + kx * local.fBottom + tx;
    const float y2 = ky * local.fLeft + sy * local.fBottom + ty;
    const float x3 = sx * local.fRight + kx * local.fBottom + tx;
    const float y3 = ky * local.fRight + sy * local.fBottom + ty;
    walk.ink.join(SkRect::MakeLTRB(
            std::min(std::min(x0, x1), std::min(x2, x3)),
            std::min(std::min(y0, y1), std::min(y2, y3)),
            std::max(std::max(x0, x1), std::max(x2, x3)),
            std::max(std::max(y0, y1), std::max(y2, y3))));
}

// what drawText touches relative to the box origin: each line's box, the
// extent of every font it sets (its tallest glyph and its underline) across
// the line, and every glyph's own bounds, with the overlay, all under the

// the node's ink record when it still holds
const InkRecord* inkRecord(const Walk& walk, int slot, double pathGen) {
    if (slot >= static_cast<int>(inkRecords.size())) return nullptr;
    const InkRecord& record = inkRecords[slot];
    const double* d = doubles(slot);
    if (record.tag != ints(slot)[kTag] || record.boundsGen != d[kBoundsGen] ||
        record.stamp < d[kSubGen] || record.stamp < pathGen || record.stamp < walk.floor ||
        record.dpr != walk.dpr || record.paintEpoch != walk.paintEpoch ||
        record.fontGeneration != walk.fontGeneration) {
        return nullptr;
    }
    return &record;
}

// the device pixels a record's ink covers under the node's matrix, grown by a
// pixel for antialiasing and the float mapping; false past the perspective
// horizon
bool recordedBounds(const InkRecord& record, const double m[9], double x, double y,
                    SkRect& out) {
    Rect r;
    if (!projectedBounds(m, x + record.ink.fLeft, y + record.ink.fTop, record.ink.width(),
                         record.ink.height(), r)) {
        return false;
    }
    out = SkRect::MakeLTRB(static_cast<float>(r.x - 1), static_cast<float>(r.y - 1),
                           static_cast<float>(r.x + r.w + 1), static_cast<float>(r.y + r.h + 1));
    return true;
}

// keep what the visit collected as the node's ink record, in its own space
void writeInkRecord(const Walk& walk, int slot, double pathGen, const double m[9], double x,
                    double y) {
    SkMatrix device;
    device.setAll(static_cast<float>(m[0]), static_cast<float>(m[1]), static_cast<float>(m[2]),
                  static_cast<float>(m[3]), static_cast<float>(m[4]), static_cast<float>(m[5]),
                  static_cast<float>(m[6]), static_cast<float>(m[7]), static_cast<float>(m[8]));
    SkMatrix inverse;
    if (device.hasPerspective() || !device.invert(&inverse)) return;
    if (slot >= static_cast<int>(inkRecords.size())) inkRecords.resize(slot + 1);
    InkRecord& record = inkRecords[slot];
    const double* d = doubles(slot);
    record.tag = ints(slot)[kTag];
    record.stamp = std::max({d[kSubGen], pathGen, walk.floor});
    record.boundsGen = d[kBoundsGen];
    record.dpr = walk.dpr;
    record.paintEpoch = walk.paintEpoch;
    record.fontGeneration = walk.fontGeneration;
    record.ink = walk.ink.isEmpty()
                         ? SkRect::MakeEmpty()
                         : inverse.mapRect(walk.ink).makeOffset(static_cast<float>(-x),
                                                                static_cast<float>(-y));
}


// and font generation it was shaped under
void leafSize(int slot, double& width, double& height) {
    const double* d = doubles(slot);
    const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
    width = d[presented ? kPresentedWidth : kWidth];
    height = d[presented ? kPresentedHeight : kHeight];
}



// only classified native boxes with no own paint may carry alpha to their
// sole drawing child. no callback, replay host, hoisted member or backdrop can
// enter this chain. classification freshness is checked as visit checks it.
bool singlePathSubtree(const Walk& walk, int slot, double pathGen) {
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int kind = i[kPaintKind];
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < pathGen || stamp < walk.floor) return false;
    if ((i[kFlags] & (kHoisted | kHoistHost | kMaskSlot)) || mirrorChildren(slot)) return false;
    const int ownPaint = kPaintGradient | kPaintBorder | kPaintShadow | kPaintOutline |
                         kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintMixBlend;
    if ((i[kPaintBits] & ownPaint) || peach_paint::nodeFacts(slot).gradientMask ||
        peach_paint::nodeFacts(slot).cssClip ||
        filterRecord(slot) || glassEdge(slot) ||
        androidRipple(slot) || androidSwitch(slot) || peach_activity_indicator::hasPaint(slot))
        return false;
    if ((i[kPaintBits] & kPaintFill) && floats(slot)[kFill + 3] != 0) return false;
    if ((slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        drawsIndicatorInWalk(slot))
        return false;
    if (kind == kKindPicture) {
        return pictureCurrent(walk, slot) && pictures[slot].fontGeneration < 0 &&
               pictures[slot].singlePath && (!pictures[slot].contentsOnly || i[kFirstChild] < 0);
    }
    if (kind != kKindBox || peach_text_input::isField(slot)) return false;
    const int child = i[kFirstChild];
    return child >= 0 && ints(child)[kNextSibling] < 0 &&
           singlePathSubtree(walk, child, std::max(pathGen, d[kSelfGen]));
}

// unwraps renderMaskedView's empty __sootsimMaskSlot wrapper to its sole child
// when present, returning the gradient leaf slot (or -1 if not a simple wrapper).
int unwrapSimpleMaskSlot(const Walk& walk, int slot, double pathGen, double& outPathGen,
                         bool& outWrapped) {
    outWrapped = false;
    outPathGen = pathGen;
    const int32_t* i = ints(slot);
    if (i[kPaintKind] != kKindBox) return -1;
    const int first = i[kFirstChild];
    if (first < 0) return slot;
    if (ints(first)[kNextSibling] >= 0 || peach_text_input::isField(slot)) return -1;
    const double* d = doubles(slot);
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < pathGen || stamp < walk.floor) return -1;
    if (d[kOpacity] < 1 || d[kZoomScale] != 0 ||
        (i[kFlags] & (kTransform | kTransformStyle | kHoisted | kHoistHost | kPortalView |
                      kPortalHost | kSourceLayerProjection | kStickyHeader | kPresentedBox |
                      kDisplayContents | kSwiftUIOpacity)) ||
        mirrorChildren(slot))
        return -1;
    const int bits = i[kPaintBits];
    const int ownPaint = kPaintGradient | kPaintBorder | kPaintShadow | kPaintOutline |
                         kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintMixBlend |
                         kPaintClip | kPaintFillBlend;
    if (bits & ownPaint) return -1;
    if ((bits & kPaintFill) && floats(slot)[kFill + 3] > 0.001f) return -1;
    if (peach_paint::nodeFacts(slot).gradientMask || peach_paint::nodeFacts(slot).cssClip ||
        peach_paint::nodeFacts(slot).cssBlendIsolation || glassEdge(slot) ||
        androidRipple(slot) || androidSwitch(slot) || peach_activity_indicator::hasPaint(slot) ||
        peach_glass_tint::at(slot))
        return -1;
    if (FilterRecord* f = filterRecord(slot); f && filterChain(*f, slot)) return -1;
    if ((slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        drawsIndicatorInWalk(slot))
        return -1;
    outWrapped = true;
    outPathGen = std::max(pathGen, d[kSelfGen]);
    return first;
}

bool isSimpleGradientMaskBox(const Walk& walk, int slot, double pathGen) {
    double leafGen = pathGen;
    bool wrapped = false;
    const int leaf = unwrapSimpleMaskSlot(walk, slot, pathGen, leafGen, wrapped);
    if (leaf < 0) return false;
    const int32_t* i = ints(leaf);
    const double* d = doubles(leaf);
    if (i[kPaintKind] != kKindBox || i[kFirstChild] >= 0 || peach_text_input::isField(leaf))
        return false;
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < leafGen || stamp < walk.floor) return false;
    if (d[kOpacity] < 1 || d[kZoomScale] != 0 ||
        (i[kFlags] & (kTransform | kTransformStyle | kHoisted | kHoistHost | kPortalView |
                      kPortalHost | kSourceLayerProjection | kStickyHeader | kPresentedBox |
                      kDisplayContents | kSwiftUIOpacity)) ||
        mirrorChildren(leaf))
        return false;
    const int bits = i[kPaintBits];
    const int forbidden = kPaintBorder | kPaintShadow | kPaintOutline | kPaintGlass |
                          kPaintMaterial | kPaintBlendLayer | kPaintMixBlend | kPaintClip |
                          kPaintFillBlend;
    if ((bits & (kPaintGradient | forbidden)) != kPaintGradient) return false;
    if ((bits & kPaintFill) && floats(leaf)[kFill + 3] > 0.001f) return false;
    if (peach_paint::nodeFacts(leaf).gradientMask || peach_paint::nodeFacts(leaf).cssClip ||
        peach_paint::nodeFacts(leaf).pixelSnapped || peach_paint::nodeFacts(leaf).cssBlendIsolation ||
        glassEdge(leaf) || androidRipple(leaf) || androidSwitch(leaf) ||
        peach_glass_tint::at(leaf))
        return false;
    if (FilterRecord* f = filterRecord(leaf); f && filterChain(*f, leaf)) return false;
    if ((leaf < static_cast<int>(fadingEdges.size()) && fadingEdges[leaf].edges) ||
        drawsIndicatorInWalk(leaf))
        return false;
    for (int c = 0; c < 4; c++)
        if (d[kRadii + c] != 0) return false;
    const auto& gradient = peach_style_store::gradientPainter(leaf);
    if (!gradient) return false;
    gradient->set(leaf, (static_cast<int64_t>(walk.paintEpoch) & 1) != 0);
    if (gradient->layers.size() != 1 || gradient->tiled || gradient->hasBoxes ||
        gradient->hasTextClip || !gradient->images.empty() || !gradient->vectors.empty() ||
        !peach_style_store::backgroundBlendModes(leaf).empty())
        return false;
    const auto& first = gradient->layers.front();
    return first.style.type != peach_style_store::kGradMesh && first.colors.size() >= 2;
}

bool simpleGradientMaskShader(const Walk& walk, int slot, double childX, double childY,
                              double pathGen, sk_sp<SkShader>& outShader, SkRect& outRect) {
    if (!isSimpleGradientMaskBox(walk, slot, pathGen)) return false;
    double leafGen = pathGen;
    bool wrapped = false;
    const int leaf = unwrapSimpleMaskSlot(walk, slot, pathGen, leafGen, wrapped);
    double parentX = childX, parentY = childY;
    if (wrapped) {
        double wx, wy, ww, wh;
        if (!paintedBox(walk, slot, childX, childY, wx, wy, ww, wh)) return false;
        const double* wd = doubles(slot);
        parentX = wx - wd[kScrollX];
        parentY = wy - wd[kScrollY];
    }
    double mx, my, mw, mh;
    if (!paintedBox(walk, leaf, parentX, parentY, mx, my, mw, mh)) return false;
    if (peach_paint::cssRoundedBox(leaf, mx, my, mw, mh)) return false;
    const auto& gradient = peach_style_store::gradientPainter(leaf);
    auto& first = gradient->layers.front();
    first.prepare(mx, my, mw, mh, leaf, (static_cast<int64_t>(walk.paintEpoch) & 1) != 0, 0);
    if (!first.shader) return false;
    outShader = first.shader;
    outRect = SkRect::MakeXYWH(static_cast<float>(mx), static_cast<float>(my),
                               static_cast<float>(mw), static_cast<float>(mh));
    return true;
}

// masked content needs a single leaf at full opacity. when gathering the
// sampling outset, plain tint boxes and groups of these blurs are also safe.
bool simpleVariableBlurChild(const Walk& walk, int slot, double pathGen, double* outset = nullptr) {
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (i[kPaintKind] != kKindBox || peach_text_input::isField(slot))
        return false;
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < pathGen || stamp < walk.floor) return false;
    if ((!outset && (i[kFirstChild] >= 0 || d[kOpacity] < 1)) ||
        (outset && (i[kFlags] & kPresentedBox)) || d[kZoomScale] != 0 ||
        (i[kFlags] & (kTransform | kTransformStyle | kHoisted | kHoistHost | kMaskSlot |
                      kPortalView | kPortalHost | kSourceLayerProjection | kStickyHeader |
                      kDisplayContents | kSwiftUIOpacity)) ||
        mirrorChildren(slot))
        return false;
    const int bits = i[kPaintBits];
    const int forbidden = kPaintGradient | kPaintBorder | kPaintShadow |
                          kPaintOutline | kPaintGlass | kPaintBlendLayer | kPaintMixBlend |
                          kPaintClip;
    if (bits & forbidden) return false;
    if (!outset && (!(bits & kPaintMaterial) ||
                    ((bits & kPaintFill) && floats(slot)[kFill + 3] > 0.001f))) return false;
    if (peach_paint::nodeFacts(slot).gradientMask || peach_paint::nodeFacts(slot).cssClip ||
        peach_paint::nodeFacts(slot).cssBlendIsolation || glassEdge(slot) ||
        androidRipple(slot) || androidSwitch(slot) || peach_activity_indicator::hasPaint(slot) ||
        peach_glass_tint::at(slot))
        return false;
#ifndef PEACH_GUEST
    if (peach_tenant_blur::read(slot)) return false;
#endif
    if (FilterRecord* f = filterRecord(slot); f && filterChain(*f, slot)) return false;
    if ((slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        drawsIndicatorInWalk(slot))
        return false;
    if (!(bits & kPaintMaterial)) {
        if (bits & ~(kPaintFill | kPaintAntialias | kPaintFold | kPaintLayer | kPaintSizeFree |
                     kPaintCaRounded)) return false;
        const double childGen = std::max(pathGen, doubles(slot)[kSelfGen]);
        for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
            if (!simpleVariableBlurChild(walk, child, childGen, outset)) return false;
        return true;
    }
    if (ints(slot)[kFirstChild] >= 0) return false;
    const MaterialRecord* mat = materialRecord(slot);
    if (!mat) return false;
    const MaterialRecord& m = *mat;
    if (m.cssBackdrop || m.captureOnly || !(m.flags & kMaterialVariable) ||
        (m.flags & (kMaterialCapture | kMaterialBlur))) return false;
    const auto blur = variableBlurs.find(slot);
    if (blur == variableBlurs.end()) return false;
    // paintVariableBlur snaps outward to the panel grid. normal fill doubles its step.
    if (outset) {
        if (!(blur->second.factor > 0)) return false;
        *outset = std::max(*outset, 2 * blur->second.factor + 1);
    }
    return true;
}

bool simpleDirectMaskedChild(const Walk& walk, int slot, double pathGen) {
    if (simpleVariableBlurChild(walk, slot, pathGen)) return true;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (i[kPaintKind] != kKindBox || i[kFirstChild] >= 0 || peach_text_input::isField(slot))
        return false;
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < pathGen || stamp < walk.floor) return false;
    if (d[kOpacity] < 1 || d[kZoomScale] != 0 ||
        (i[kFlags] & (kTransform | kTransformStyle | kHoisted | kHoistHost | kMaskSlot |
                      kPortalView | kPortalHost | kSourceLayerProjection | kStickyHeader |
                      kDisplayContents | kSwiftUIOpacity)) ||
        mirrorChildren(slot))
        return false;
    if (peach_paint::nodeFacts(slot).gradientMask || peach_paint::nodeFacts(slot).cssClip ||
        peach_paint::nodeFacts(slot).cssBlendIsolation || glassEdge(slot) ||
        androidRipple(slot) || androidSwitch(slot) || peach_activity_indicator::hasPaint(slot) ||
        peach_glass_tint::at(slot))
        return false;
    if (FilterRecord* f = filterRecord(slot); f && filterChain(*f, slot)) return false;
    if ((slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        drawsIndicatorInWalk(slot))
        return false;
    const int bits = i[kPaintBits];
    const int commonForbidden = kPaintGradient | kPaintBorder | kPaintShadow | kPaintOutline |
                                kPaintGlass | kPaintBlendLayer | kPaintMixBlend | kPaintClip;
    if ((bits & (kPaintMaterial | commonForbidden)) == kPaintMaterial) {
        if ((bits & kPaintFill) && floats(slot)[kFill + 3] > 0.001f) return false;
#ifndef PEACH_GUEST
        if (peach_tenant_blur::read(slot)) return false;
#endif
        const MaterialRecord* mat = materialRecord(slot);
        if (!mat) return false;
        const MaterialRecord& m = *mat;
        return !m.cssBackdrop && !m.captureOnly && m.effect &&
               !(m.flags & (kMaterialCapture | kMaterialBlur | kMaterialVariable));
    }
    if ((bits & (kPaintFill | kPaintMaterial | kPaintFillBlend | commonForbidden)) == kPaintFill) {
        return slot >= static_cast<int>(inlineFragments.size()) || inlineFragments[slot].empty();
    }
    return false;
}

// a single backdrop-sampling draw whose alpha folds into kSrcOver without
// opening a seeded opacity layer (algebraically identical to opacityPaint).
bool foldableBackdropOpacity(const Walk& walk, int slot, double pathGen) {
    if (walk.swiftUIOpacity < 1 || (walk.flags & (kWalkBackdropMask | kWalkRecording)))
        return false;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const double stamp = paintClassificationStamp(d);
    if (stamp < d[kSubGen] || stamp < pathGen || stamp < walk.floor) return false;
    if (d[kZoomScale] != 0 ||
        (i[kFlags] & (kHoisted | kHoistHost | kMaskSlot | kPortalHost | kSourceLayerProjection |
                      kDisplayContents | kSwiftUIOpacity)) ||
        mirrorChildren(slot))
        return false;
    if (peach_paint::nodeFacts(slot).gradientMask || peach_paint::nodeFacts(slot).cssClip ||
        peach_paint::nodeFacts(slot).cssBlendIsolation || glassEdge(slot) ||
        androidRipple(slot) || androidSwitch(slot) || peach_activity_indicator::hasPaint(slot) ||
        peach_glass_tint::at(slot))
        return false;
    if (FilterRecord* f = filterRecord(slot); f && filterChain(*f, slot)) return false;
    if ((slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        drawsIndicatorInWalk(slot))
        return false;
    const int bits = i[kPaintBits];
    const int kind = i[kPaintKind];
    if (kind == kKindBox && i[kFirstChild] < 0 && !peach_text_input::isField(slot)) {
        if (canFuseBlendedBackdropBlur(walk, slot)) return true;
        const int forbidden = kPaintGradient | kPaintBorder | kPaintShadow |
                              kPaintOutline | kPaintGlass | kPaintBlendLayer | kPaintMixBlend |
                              kPaintClip;
        if ((bits & (kPaintMaterial | forbidden)) != kPaintMaterial) return false;
        if ((bits & kPaintFill) && floats(slot)[kFill + 3] > 0.001f) return false;
        const MaterialRecord* mat = materialRecord(slot);
        if (!mat) return false;
#ifndef PEACH_GUEST
        if (peach_tenant_blur::read(slot)) return false;
#endif
        const MaterialRecord& m = *mat;
        return !m.cssBackdrop && !m.captureOnly && m.effect &&
               !(m.flags & (kMaterialCapture | kMaterialBlur | kMaterialVariable));
    }
    if (kind == kKindMaskedView) {
        const int forbidden = kPaintGradient | kPaintBorder | kPaintShadow | kPaintOutline |
                              kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintMixBlend |
                              kPaintClip | kPaintMaskSeedsBackdrop;
        if (bits & forbidden) return false;
        if ((bits & kPaintFill) && floats(slot)[kFill + 3] > 0.001f) return false;
        int mask = -1, content = -1, count = 0;
        for (int child = i[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            if (++count > 2) return false;
            if (ints(child)[kFlags] & kMaskSlot) mask = child;
            else content = child;
        }
        if (mask < 0 || content < 0) return false;
        const double childGen = std::max(pathGen, d[kSelfGen]);
        return isSimpleGradientMaskBox(walk, mask, childGen) &&
               simpleVariableBlurChild(walk, content, childGen);
    }
    return false;
}

// the bytes every motion image, overview cell and scroll strip together may hold
constexpr double kDefaultMotionMaxBytes = 256.0 * 1024 * 1024;
constexpr double kConstrainedMotionMaxBytes = 24.0 * 1024 * 1024;
double motionMaxBytes = kDefaultMotionMaxBytes;

extern "C" void peach_box_set_border_image_budget(size_t bytes);

namespace {
bool gPaintConstrainedMemory = false;
}

extern "C" int peach_is_constrained_memory() {
    return gPaintConstrainedMemory ? 1 : 0;
}

extern "C" void peach_paint_set_constrained_memory(int constrained) {
    gPaintConstrainedMemory = constrained != 0;
    glassBackdropCache.setConstrainedMemory(gPaintConstrainedMemory);
    motionMaxBytes = constrained ? kConstrainedMotionMaxBytes : kDefaultMotionMaxBytes;
    hosts.params.maxTotalBytes = constrained ? (24.0 * 1024.0 * 1024.0) : (128.0 * 1024.0 * 1024.0);
    hosts.params.maxAreaPt = constrained ? (220.0 * 1024.0) : (512.0 * 1024.0);
    peach_box_set_border_image_budget(constrained ? (4u << 20) : (32u << 20));
#if defined(__ANDROID__)
    SkResourceCache::SetTotalByteLimit(constrained ? (4u << 20) : (32u << 20));
    SkGraphics::SetFontCacheLimit(constrained ? (2u << 20) : (8u << 20));
#else
    SkResourceCache::SetTotalByteLimit(constrained ? (12u << 20) : (32u << 20));
    SkGraphics::SetFontCacheLimit(constrained ? (4u << 20) : (8u << 20));
#endif
#ifdef __EMSCRIPTEN__
    SkGraphics::SetFontCacheCountLimit(constrained ? 256 : 512);
#endif
}



bool hasViewportCullTransform(int slot, int flags) {
    return (flags & kTransformStyle) ||
           ((flags & kTransform) && peach_layout::usesCssLayout(slot));
}

[[clang::noinline]] bool boxOutsideViewport(Walk& walk, int slot, double x, double y,
                                            double w, double h, double txOffX,
                                            double txOffY, const Clip* clip) {
    const double* d = doubles(slot);
    // an isolated backing paints its root before the compositor places it.
    const int flags = slot == walk.flattened && (slot == walk.root || peach_layout::usesCssLayout(slot))
                          ? 0 : ints(slot)[kFlags];
    const bool transformed = (flags & kTransform) != 0;
    const double dpr = walk.dpr;
    SkCanvas* canvas = walk.canvas;
    if ((walk.flags & kWalkNoViewportCull) == 0) {
        Clip bounds = clip ? *clip : Clip{0, 0, walk.viewRight, walk.viewBottom};
        Rect screen;
        bool projected;
        double matrix[9];
        if (clip) {
            const double cullX = x + txOffX;
            const double cullY = y + txOffY;
            if (hasViewportCullTransform(slot, flags)) {
                projected = false;
                if (transformed) {
                    paintMatrix(slot, cullX, cullY, matrix);
                    projected = projectedBounds(matrix, cullX, cullY, w, h, screen);
                }
            } else {
                screen = {cullX, cullY, w, h};
                projected = true;
            }
        } else {
            double local[9];
            if (transformed) paintMatrix(slot, x, y, local);
            deviceMatrix(canvas, transformed ? local : nullptr, matrix);
            projected = projectedBounds(matrix, x, y, w, h, screen);
            if (projected) {
                screen.x /= dpr;
                screen.y /= dpr;
                screen.w /= dpr;
                screen.h /= dpr;
            }
        }
        if (projected &&
            (bounds.right <= bounds.left || bounds.bottom <= bounds.top ||
             screen.y + screen.h < bounds.top || screen.y > bounds.bottom ||
             screen.x + screen.w < bounds.left || screen.x > bounds.right) &&
            paintBounded(walk, slot)) {
            return true;
        }
    }
    return false;
}

// the renderer's drawNodeImpl for a plain box, from the zero-area check on;
// a host's children come from its replay record, unless it has no area; a
// leaf draws its record between its box clip and its children; a text's
// nested text children are runs its paragraph already holds, and an svg
// root's children are the shapes its picture already holds
void paintBox(Walk& walk, int slot, double parentX, double parentY, double txOffX,
              double txOffY, const Clip* clip, double pathGen, int kind);


int maskSlotChild(int slot) {
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
        if (ints(child)[kFlags] & kMaskSlot) return child;
    return -1;
}

// whether a view mask covers paint of the masked box itself. content that reads
// what lies behind it keeps its own seeded layer
bool masksOwnPaint(int slot, int kind, int bits) {
    if (kind != kKindMaskedView || !(bits & kPaintViewMask) || (bits & kPaintMaskSeedsBackdrop) ||
        drawsWireframe())
        return false;
    return (bits & (kPaintGradient | kPaintBorder | kPaintShadow | kPaintOutline)) ||
           ((bits & kPaintFill) && floats(slot)[kFill + 3] > 0.001f);
}

// whether core animation flattens the node with its sublayers now: an ios
// warp or a group of at least two children whose transform has left the plane
bool flattensGroup(const Walk& walk, int slot) {
    const int mode = peach_paint::nodeFacts(slot).flatten;
    if (slot == walk.flattened || !mode) return false;
    if (mode == kFlattenWarp) return true;
    if (!(ints(slot)[kFlags] & kTransform)) return false;
    const double* d = doubles(slot);
    peach_transform_resolve(slot, 0, 0, d[kWidth], d[kHeight]);
    const double* resolved = peach_style_store::outputBuffer();
    return resolved[peach_style_store::kTResValid] == 1 &&
           resolved[peach_style_store::kTResPlanar] != 1;
}

bool captureWarpBackdrop(const Walk& walk, SkCanvas* group, int slot, const double matrix[9],
                         bool filtered, double x, double y, double w, double h) {
    SkSurface* surface = walk.canvas->getSurface();
    if (!surface || (walk.flags & (kWalkNoBackdrop | kWalkPrewarm))) return true;
    double global[9];
    deviceMatrix(walk.canvas, matrix, global);
    const SkMatrix canvasTransform = SkMatrix::MakeAll(global[0], global[1], global[2],
                                                      global[3], global[4], global[5],
                                                      global[6], global[7], global[8]);
    // a saveLayer can hold draws that have not yet reached the root surface.
    const SkDevice* source = SkCanvasPriv::TopDevice(walk.canvas);
    const SkMatrix transform = SkMatrix::Concat(source->globalToDevice().asM33(), canvasTransform);
    double device[9];
    for (int i = 0; i < 9; i++) device[i] = transform.get(i);
    SkMatrix inverse;
    Rect region;
    if (!transform.invert(&inverse) || !projectedBounds(device, x, y, w, h, region)) return true;
    const auto pixels = SkIRect::MakeLTRB(
            std::max(0.0, std::floor(region.x)), std::max(0.0, std::floor(region.y)),
            std::min<double>(source->width(), std::ceil(region.x + region.w)),
            std::min<double>(source->height(), std::ceil(region.y + region.h)));
    if (pixels.isEmpty()) return false;
    sampleBackdrop(walk.canvas, walk.damageId, walk.dpr, canvasTransform, x, y, w, h);
    sk_sp<SkImage> image = peach_backdrop::snapshot(walk.canvas, pixels);
    if (!image) return true;
    SkAutoCanvasRestore restore(group, true);
    group->concat(inverse);
    if (filtered) {
        if (const auto* filter = filterRecord(slot)) {
            sk_sp<SkImageFilter> chain = buildFilterChain(
                    *filter, slot, std::hypot(device[0], device[3]),
                    std::hypot(device[1], device[4]), nullptr, true);
            if (chain) {
                // keep backdrop filtering within the captured snapshot bounds
                const SkIRect bounds = SkIRect::MakeWH(image->width(), image->height());
                SkIRect out;
                SkIPoint offset;
                sk_sp<SkImage> filteredImage;
#if defined(SK_GRAPHITE)
                if (auto* recorder = surface->recorder())
                    filteredImage = SkImages::MakeWithFilter(recorder, image, chain.get(), bounds,
                                                             bounds, &out, &offset);
                else
#endif
                    filteredImage = SkImages::MakeWithFilter(image, chain.get(), bounds, bounds,
                                                             &out, &offset);
                if (filteredImage) {
                    group->drawImageRect(
                            filteredImage, SkRect::Make(out),
                            SkRect::MakeXYWH(static_cast<float>(pixels.left() + offset.x()),
                                             static_cast<float>(pixels.top() + offset.y()),
                                             static_cast<float>(out.width()),
                                             static_cast<float>(out.height())),
                            SkSamplingOptions(), nullptr, SkCanvas::kFast_SrcRectConstraint);
                    return true;
                }
            }
        }
    }
    group->drawImage(image, pixels.left(), pixels.top(), SkSamplingOptions());
    return true;
}

// the flattened group: the subtree drawn without the node's transform into an
// image at the layer's rasterizationScale, which react native sets to the
// screen scale only for shouldRasterizeIOS and core animation leaves at 1,
// composited once through the transform. false when it has no paint bounds,
// and the node draws directly
bool flattenGroup(Walk& walk, int slot, double parentX, double parentY, double pathGen,
                  int kind, double x, double y, double w, double h) {
    const int mode = peach_paint::nodeFacts(slot).flatten;
    const bool warp = mode == kFlattenWarp;
    const auto& authored = paintStyleValue(slot, "_coreAnimationWarp");
    const auto& warpKind = authored.get("kind").text;
    double matrix[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (ints(slot)[kFlags] & kTransform) paintMatrix(slot, x, y, matrix);
    double bounds[4];
    if (warp) {
        if (w <= 0 || h <= 0) return true;
        double pad = 0;
        if (warpKind == "displacement") {
            const double ox = authored.get("offsetX").number, oy = authored.get("offsetY").number;
            pad = std::abs(authored.get("amount").number) *
                  std::max({std::abs(ox), std::abs(1 - ox), std::abs(oy), std::abs(1 - oy)});
        }
        // ios 27 uicabackdroplayer defaults to marginWidth=0 (ran oracle)
        if (warpKind != "backdrop" && authored.get("filterBackdrop").truthy()) {
            if (const auto* filter = filterRecord(slot)) pad += filterReach(*filter, slot, true);
        }
        bounds[0] = x - pad;
        bounds[1] = y - pad;
        bounds[2] = x + w + pad;
        bounds[3] = y + h + pad;
    } else if (!layerBounds(walk, slot, x, y, w, h, 0, bounds)) return false;
    const double density = mode != kFlattenPoints ? walk.dpr : 1;
    SkCanvas* canvas = walk.canvas;
    // core animation renders the offscreen pass over only the part of the
    // layer its clip leaves on screen: the device clip mapped back through the
    // transform, one texel wider for linear sampling. only a canvas drawn this
    // frame bounds it, as the viewport cull rules: a recording or a baked
    // image replays under other clips and transforms, and keeps the whole
    // paint bounds, as does a clip the transform cannot map back
    Rect visible{};
    bool bounded = false;
    if (!warp && !(walk.flags & (kWalkRecording | kWalkPrewarm | kWalkBakedPass)) && !walk.retaining &&
        walk.swiftUIOpacity == 1) {
        float t[9];
        canvas->getTotalMatrix().get9(t);
        double m[9];
        for (int row = 0; row < 3; row++)
            for (int col = 0; col < 3; col++)
                m[row * 3 + col] = t[row * 3] * matrix[col] + t[row * 3 + 1] * matrix[3 + col] +
                                   t[row * 3 + 2] * matrix[6 + col];
        // canvaskit's Matrix.invert, term for term
        const double det = m[0] * m[4] * m[8] + m[1] * m[5] * m[6] + m[2] * m[3] * m[7] -
                           m[2] * m[4] * m[6] - m[1] * m[3] * m[8] - m[0] * m[5] * m[7];
        if (det != 0 && !std::isnan(det)) {
            const double inverse[9] = {(m[4] * m[8] - m[5] * m[7]) / det,
                                       (m[2] * m[7] - m[1] * m[8]) / det,
                                       (m[1] * m[5] - m[2] * m[4]) / det,
                                       (m[5] * m[6] - m[3] * m[8]) / det,
                                       (m[0] * m[8] - m[2] * m[6]) / det,
                                       (m[2] * m[3] - m[0] * m[5]) / det,
                                       (m[3] * m[7] - m[4] * m[6]) / det,
                                       (m[1] * m[6] - m[0] * m[7]) / det,
                                       (m[0] * m[4] - m[1] * m[3]) / det};
            const SkIRect clip = canvas->getDeviceClipBounds();
            bounded = projectedBounds(inverse, clip.fLeft, clip.fTop, clip.width(), clip.height(),
                                      visible);
        }
    }
    const double texel = 1 / density;
    const double left =
            std::floor(jsMax(bounds[0], bounded ? visible.x - texel : bounds[0]) * density);
    const double top =
            std::floor(jsMax(bounds[1], bounded ? visible.y - texel : bounds[1]) * density);
    const double width =
            std::ceil(jsMin(bounds[2], bounded ? visible.x + visible.w + texel : bounds[2]) *
                      density) - left;
    const double height =
            std::ceil(jsMin(bounds[3], bounded ? visible.y + visible.h + texel : bounds[3]) *
                      density) - top;
    walk.unrecorded++;
    if (width <= 0 || height <= 0) return true;
    // a strip cannot hold what the group's javascript visits draw
    scrollAbort(kStripAbortVolatile);

    // the image moves and resizes with the animation every frame, so the
    // backing takes skia's approximate fit, as its own layers do: a power of
    // two, or one and a half of the power below past 1024, which the next
    // frames reuse from the gpu cache. a recording canvas makes no surface, so
    // its group records a picture the image rasterizes where it draws
    const auto approx = [](double size) {
        const double value = std::max(16.0, size);
        const double ceil = std::exp2(std::ceil(std::log2(value)));
        return static_cast<int>(value <= 1024 || value > ceil * 0.75 ? ceil : ceil * 0.75);
    };
    sk_sp<SkSurface> surface = canvas->makeSurface(
            SkImageInfo::Make(approx(width), approx(height), canvas->imageInfo().colorType(),
                              kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
    SkPictureRecorder recorder;
    SkCanvas* group = surface ? surface->getCanvas()
                              : recorder.beginRecording(SkRect::MakeWH(
                                        static_cast<float>(width), static_cast<float>(height)));
    if (surface) group->clear(SK_ColorTRANSPARENT);
    group->translate(static_cast<float>(-left), static_cast<float>(-top));
    group->scale(static_cast<float>(density), static_cast<float>(density));
    if (warp && authored.get("backdrop").truthy() &&
        !captureWarpBackdrop(walk, group, slot, matrix, authored.get("filterBackdrop").truthy(),
                             left / density, top / density, width / density, height / density))
        return true;
    Walk nested = walk;
    nested.canvas = group;
    nested.dpr = density;
    nested.flags = (walk.flags | kWalkNoViewportCull | kWalkNoReplay | kWalkNoGlassReplay) &
                   ~(kWalkAppMotion | kWalkRecording | kWalkBakedPass);
    nested.damage = nullptr;
    nested.scissored = false;
    nested.damageId = 0;
    nested.collect = false;
    nested.retaining = false;
    nested.flattened = slot;
    SkCanvas* const outerMask = maskRecordingCanvas;
    ScrollRaster* const outerScroll = scrollRaster;
    TableRaster* const outerTable = tableRaster;
    SkCanvas* const outerFlatten = flattenCanvas;
    const double outerDensity = flattenDensity;
    const int outerRoot = flattenRoot;
    Walk* const outerRetained = retainedWalk;
    maskRecordingCanvas = nullptr;
    scrollRaster = nullptr;
    tableRaster = nullptr;
    flattenCanvas = group;
    flattenDensity = density;
    flattenRoot = slot;
    retainedWalk = &nested;
    // the image is local to the group; its glass still samples the live
    // parent beneath the group's presented transform
    canvas->save();
    concat(canvas, matrix);
    glassPrograms.pushCaptureSpace(canvas, group, true);
    // a flat bake replays no layer, so a host draws its box and walks its
    // children into the image
    if (kind != kKindSkip)
        paintBox(nested, slot, parentX, parentY, 0, 0, nullptr, pathGen,
                 kind == kKindHost ? kKindBox : kind);
    glassPrograms.popCaptureSpace();
    canvas->restore();
    maskRecordingCanvas = outerMask;
    scrollRaster = outerScroll;
    tableRaster = outerTable;
    flattenCanvas = outerFlatten;
    flattenDensity = outerDensity;
    flattenRoot = outerRoot;
    retainedWalk = outerRetained;
    walk.drawn += nested.drawn;

    const SkISize size = SkISize::Make(static_cast<int>(width), static_cast<int>(height));
    const sk_sp<SkImage> image =
            surface ? peach_surface_snapshot::snapshot(surface.get(), SkIRect::MakeSize(size))
                    : SkImages::DeferredFromPicture(recorder.finishRecordingAsPicture(), size,
                                                    nullptr, nullptr, SkImages::BitDepth::kU8,
                                                    SkColorSpace::MakeSRGB(),
                                                    canvas->getBaseProps());
    if (!image) return true;
    canvas->save();
    concat(canvas, matrix);
    if (warp) {
        const auto& warpVal = paintStyleValue(slot, "_coreAnimationWarp");
        if (warpVal.get("kind").text == "backgroundExtension") {
            const auto& dev = peach_core_scene::sceneDevice();
            peach_core_animation_warp::backgroundExtension(
                canvas, image, warpVal, x, y, w, h, density, left, top,
                dev.width, dev.height, dev.safe_top, dev.safe_left, dev.safe_bottom, dev.safe_right);
        } else {
            peach_core_animation_warp::draw(canvas, image, warpVal, x, y, w, h, density, left, top);
        }
    } else {
        canvas->drawImageRect(
                image, SkRect::MakeWH(static_cast<float>(width), static_cast<float>(height)),
                SkRect::MakeXYWH(static_cast<float>(left / density), static_cast<float>(top / density),
                                 static_cast<float>(width / density),
                                 static_cast<float>(height / density)),
                SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), nullptr,
                SkCanvas::kFast_SrcRectConstraint);
    }
    canvas->restore();
    return true;
}




// canvas chrome with a screen size rests on whole device pixels, so its lines and
// type stay sharp. while the camera moves it follows the board exactly.
bool restsOnPixels(const Walk& walk, const SkMatrix& total) {
    return !cameraMotion && !walk.retaining &&
           !(walk.flags & (kWalkAppMotion | kWalkRecording)) && total.isScaleTranslate() &&
           total.getScaleX() > 0 && total.getScaleY() > 0;
}

[[clang::noinline]] void drawCanvasOutline(Walk& walk, SkCanvas* canvas, int slot, double x, double y, double w,
                       double h, const double* radii, double alphaScale) {
    const auto& cprops = peach_paint::canvasProps(slot);
    const double widthPx = cprops.outlineWidth;
    const float* c = peach_style_store::authoredBorderColor(
            slot, (static_cast<int64_t>(walk.paintEpoch) & 1) != 0);
    const float alpha = static_cast<float>(c[3] * alphaScale);
    if (!(widthPx > 0 && alpha > 0.001f)) return;
    walk.unrecorded++;
    const SkMatrix total = canvas->getTotalMatrix();
    const double zoom = std::max(0.01, std::hypot(total.getScaleX(), total.getSkewY()) *
                                           recordingScale(walk) / walk.dpr);
    const double bw = widthPx / zoom;
    const double radiusPx = cprops.outlineRadius;
    double r = radii[0];
    if (radiusPx > 0) {
        r = radiusPx / zoom;
        if (cprops.outlineMaxRadius >= 0)
            r = std::min(r, static_cast<double>(cprops.outlineMaxRadius));
        if (restsOnPixels(walk, total)) {
            const double sx = total.getScaleX(), sy = total.getScaleY();
            const double tx = total.getTranslateX(), ty = total.getTranslateY();
            const double right = (std::round((x + w) * sx + tx) - tx) / sx;
            const double bottom = (std::round((y + h) * sy + ty) - ty) / sy;
            x = (std::round(x * sx + tx) - tx) / sx;
            y = (std::round(y * sy + ty) - ty) / sy;
            w = right - x;
            h = bottom - y;
        }
    }
    const double half = bw / 2;
    const double rw = std::max(0.0, w - bw);
    const double rh = std::max(0.0, h - bw);
    const float ir = static_cast<float>(std::max(0.0, r - half));
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(static_cast<float>(bw));
    paint.setColor4f({c[0], c[1], c[2], alpha});
    const SkRect rect = SkRect::MakeXYWH(static_cast<float>(x + half),
                                         static_cast<float>(y + half),
                                         static_cast<float>(rw),
                                         static_cast<float>(rh));
    if (ir > 0.01f) canvas->drawRRect(SkRRect::MakeRectXY(rect, ir, ir), paint);
    else canvas->drawRect(rect, paint);
}

// the glass views the uikit container being painted has already drawn
std::vector<int> containedGlass;

bool drawGlassBox(Walk& walk, int slot, double x, double y, double w, double h,
                  double pathGen, std::unique_ptr<peach_uikit_glass::HighlightLayer>* highlight = nullptr) {
    SkCanvas* canvas = walk.canvas;
    // the backdrop image belongs to the compositor, so the producer's
    // portable program cannot bind it.
    if (!glassPrograms.hasProgram(slot, ints(slot)[kTag]) ||
        peach_paint::policyStyle(slot, "_liquidGlass").get("backdropSource").text == "tenant" ||
        (!peach_core_scene::sceneReplayed(slot) &&
         peach_paint::policyStyle(slot, "_liquidGlassSdf").truthy()))
        peach_glass_author::author(slot);
    const peach_glass::Key key = glassKey(walk, slot, x, y, w, h, pathGen);
    const bool glass = glassPrograms.draw(canvas, slot, key, walk.flags & kWalkMaskedContent, highlight);
    if (glassPrograms.lastMoved() && !glassPrograms.lastMovedDev().isEmpty()) {
        const SkRect& r = glassPrograms.lastMovedDev();
        canvas->save();
        canvas->resetMatrix();
        noteMotion(canvas, walk.damageId, walk.dpr, r.left(), r.top(), r.width(), r.height());
        canvas->restore();
    }
    return glass;
}

// uikit draws the glass in the container's space. intervening views clip their content only.
template <typename Draw>
void eachContainedGlass(Walk& walk, int parent, double originX, double originY, double pathGen,
                        const Draw& draw) {
    const size_t base = order.size();
    orderChildren(parent);
    const size_t end = order.size();
    for (size_t index = base; index < end; ++index) {
        const int slot = order[index];
        const auto& effect = peach_style_store::effectRecord(slot);
        const int32_t* i = ints(slot);
        const double* d = doubles(slot);
        if (effect.container || i[kTextRole] == kTextFragment || (i[kFlags] & kPortalView) ||
            d[kOpacity] <= 0 ||
            (peach_paint::nodeFacts(slot).flags & (peach_paint::kNodeHidden | peach_paint::kNodeDetached)) ||
            peach_style_store::visualVisibility(slot) != PEACH_ENUM_visibility_visible)
            continue;
        double x = originX, y = originY, generation = pathGen;
        entryOrigin(parent, slot, x, y, generation);
        double w, h, parentX = x, parentY = y;
        paintedBox(walk, slot, parentX, parentY, x, y, w, h);
        generation = std::max(generation, d[kSelfGen]);
        SkAutoCanvasRestore restore(walk.canvas, true);
        if (i[kFlags] & kTransform) {
            double matrix[9];
            paintMatrix(slot, x, y, matrix);
            concat(walk.canvas, matrix);
        }
        if (d[kOpacity] < 1) walk.canvas->saveLayerAlphaf(nullptr, static_cast<float>(d[kOpacity]));
        if (effect.glass) {
            draw(slot, x, y, w, h, generation);
            // authoring a glass can move the tables
            d = doubles(slot);
        }
        eachContainedGlass(walk, slot, x - d[kScrollX], y - d[kScrollY], generation, draw);
    }
    order.resize(base);
}

// each material reads the same backdrop. uikit also draws all the glass below the content.
void walkGlassContainer(Walk& walk, int slot, double childX, double childY, double txOffX,
                        double txOffY, const Clip* clip, double pathGen) {
    walk.unrecorded++;
    const bool uiKit = peach_style_store::effectRecord(slot).containerUiKit;
    const size_t base = containedGlass.size();
    SkRect region = SkRect::MakeEmpty();
    eachContainedGlass(walk, slot, childX, childY, pathGen,
                       [&](int glass, double x, double y, double w, double h, double) {
        if (uiKit) containedGlass.push_back(glass);
        const float pad = static_cast<float>(peach_style_store::effectRecord(glass).glassPadding + 48);
        region.join(walk.canvas->getTotalMatrix().mapRect(
                SkRect::MakeXYWH(x, y, w, h).makeOutset(pad, pad)));
    });
    auto outer = glassPrograms.holdBackdrop(region.roundOut());
    if (!uiKit) {
        walkChildren(walk, slot, childX, childY, txOffX, txOffY, clip, pathGen);
        glassPrograms.restoreBackdrop(std::move(outer));
        return;
    }
    eachContainedGlass(walk, slot, childX, childY, pathGen,
                       [&](int glass, double x, double y, double w, double h, double generation) {
        drawGlassBox(walk, glass, x, y, w, h, generation);
    });
    glassPrograms.restoreBackdrop(std::move(outer));
    const int flags = walk.flags;
    const bool retaining = walk.retaining;
    walk.flags |= kWalkNoReplay | kWalkNoGlassReplay | kWalkBakedPass;
    walk.retaining = false;
    walkChildren(walk, slot, childX, childY, txOffX, txOffY, clip, pathGen);
    walk.flags = flags;
    walk.retaining = retaining;
    containedGlass.resize(base);
}

void paintBoxEffects(Walk& walk, int slot, double parentX, double parentY, double txOffX,
              double txOffY, const Clip* clip, double pathGen, int kind) {
    SkCanvas* canvas = walk.canvas;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int flags = i[kFlags];
    const bool ownVisible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
    constexpr int selfPaint = kPaintFill | kPaintBorder | kPaintBorderImage | kPaintBorderOver |
                              kPaintShadow | kPaintOutline | kPaintMaterial | kPaintFillBlend |
                              kPaintGradient | kPaintGlass;
    const int bits = ownVisible ? i[kPaintBits] : i[kPaintBits] & ~selfPaint;
    if (!ownVisible) kind = kKindBox;
    const bool capturingBackdrop =
#if defined(__APPLE__)
        peach_paint::cssBackdropCapture && peach_paint::cssBackdropCapture->slot == slot;
#else
        false;
#endif
#if defined(__APPLE__)
    const int backdropSaveCount = capturingBackdrop ? canvas->getSaveCount() : 0;
#endif
    // the native layer applies the panel's opacity and masks to the composed result.
    // compare the alpha SkPaint receives. an opaque saveLayer hides its contents from glass.
    const float opacity = capturingBackdrop ? 1.f : static_cast<float>(d[kOpacity]);
    // a hidden subtree must not publish empty ink that would cull it after
    // its transform or opacity changes.
    if ((opacity <= 0 || (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeSingularTransform)) &&
        !(walk.flags & kWalkPrewarm)) {
        walk.unrecorded++;
        return;
    }
    if (flags & kDisplayContents) {
        walkChildren(walk, slot, parentX + d[kX] - d[kScrollX],
                     parentY + d[kY] - d[kScrollY], txOffX, txOffY, clip,
                     std::max(pathGen, d[kSelfGen]));
        return;
    }
    const auto* cssTransforms = peach_paint::cssTransformQuery;
    const bool depth = cssTransforms && peach_layout::usesCssLayout(slot) &&
        (walk.preserveDepth || cssTransforms->preservesDepth(cssTransforms->context, slot));
    double depthMatrix[16];
    const bool projectDepth = depth && slot != walk.flattened &&
        cssTransforms->depthMatrix(cssTransforms->context, slot, depthMatrix);
    const bool distributed = (flags & kSwiftUIOpacity) != 0;
    const float inheritedOpacity = walk.swiftUIOpacity;
    const int inheritedFlags = walk.flags;
    struct RestoreSwiftUIOpacity {
        Walk& walk;
        float opacity;
        int flags;
        bool fade;
        ~RestoreSwiftUIOpacity() { walk.swiftUIOpacity = opacity; walk.flags = flags; walk.fadeNoReplay = fade; }
    } restoreSwiftUIOpacity{walk, inheritedOpacity, inheritedFlags, walk.fadeNoReplay};
    if (inheritedOpacity < 1 || (distributed && opacity < 1)) {
        if (!(walk.flags & kWalkNoReplay)) walk.fadeNoReplay = true;
        walk.flags |= kWalkNoReplay;
        walk.unrecorded++;
    }
    const FilterRecord* foreground = !distributed && opacity < 1 ? filterRecord(slot) : nullptr;
    const bool filterOpacity = foreground && foreground->css;
    const MaterialRecord* mat = (bits & kPaintMaterial) ? materialRecord(slot) : nullptr;
    const bool cssBackdrop = mat && mat->cssBackdrop;
    const bool gradientMask = !capturingBackdrop && peach_paint::nodeFacts(slot).gradientMask &&
                              !drawsWireframe();
    const bool cssClip = peach_paint::nodeFacts(slot).cssClip && !drawsWireframe() &&
        (!capturingBackdrop || std::holds_alternative<peach_style_store::ClipDifference>(
            peach_style_store::effectRecord(slot).clipPath));
    const bool fold = !filterOpacity && !distributed && (bits & kPaintFold) && opacity < 1;
    // a shared material copy walks hosted content at the copy's origin, outside
    // the source layer's retained chunks.
    const bool sharedSource = slot == walk.sourceRoot && walk.sourceShared;
    const bool host = kind == kKindHost && !walk.sourceShared && !autoRetainedGpu(walk, slot);
    // a host's replay and its bookkeeping stay live every frame
    if (host) walk.unrecorded++;
    const double childPathGen = std::max(pathGen, d[kSelfGen]);
    // glass in a fading or isolated group reads that group over what is beneath it
    struct GroupGlass {
        std::optional<peach_glass::GlassPrograms::GlassLayers> outer;
        void enter(SkCanvas* canvas, bool seeded, SkDevice* from = nullptr) {
            auto left = glassPrograms.enterLayer(canvas, seeded, from);
            if (!outer) outer = std::move(left);
        }
        ~GroupGlass() {
            if (outer) glassPrograms.leaveLayer(std::move(*outer));
        }
    } groupGlass;
    const auto openOpacityLayer = [&](double x, double y, double w, double h, bool transform = false,
                                      bool clipBlur = false) {
        double bounds[4];
        const int bounded = layerBounds(walk, slot, x, y, w, h, transform, bounds);
        const bool seeded = cssBackdrop || peach_style_store::backdropSubtreeReads(slot) ||
                            (mirrorChildren(slot) &&
                             paintStyleValue(slot, "_portalSourceLayers").truthy());
        // read after the callbacks: javascript can move the table
        d = doubles(slot);
        const SkRect rect = SkRect::MakeLTRB(
                static_cast<float>(bounds[0]), static_cast<float>(bounds[1]),
                static_cast<float>(bounds[2]), static_cast<float>(bounds[3]));
        const int saveCount = canvas->getSaveCount();
#if PEACH_CPU_GLASS_RASTER
        // skia ignores saveLayer bounds with an initialized backdrop and a custom
        // blender. outside the sampled group the blend mixes identical pixels.
        if (clipBlur && seeded && bounded && !rect.isEmpty() && !drawsWireframe() &&
            !(walk.flags & kWalkRecording)) {
            const SkMatrix matrix = canvas->getTotalMatrix();
            const auto* device = SkCanvasPriv::TopDevice(canvas);
            double outset = 0;
            if (matrix.isScaleTranslate() && matrix.getScaleX() > 0 && matrix.getScaleY() > 0 &&
                device->isPixelAlignedToGlobal() &&
                (device->imageInfo().colorType() == kRGBA_8888_SkColorType ||
                 device->imageInfo().colorType() == kRGBA_F16_SkColorType) &&
                simpleVariableBlurChild(walk, slot, pathGen, &outset) && outset > 0) {
                const auto area = matrix.mapRect(rect).makeOutset(outset, outset);
                if (area.isFinite() && !area.roundOut().contains(canvas->getDeviceClipBounds())) {
                    canvas->save();
                    canvas->clipRegion(SkRegion(area.roundOut()));
                }
            }
        }
#endif
        SkPaint paint;
        if (seeded) peach_backdrop::opacityPaint(paint, opacity);
        else paint.setAlphaf(opacity);
        auto* from = SkCanvasPriv::TopDevice(canvas);
        canvas->saveLayer(SkCanvas::SaveLayerRec(
                bounded ? &rect : nullptr, &paint, nullptr, SkTileMode::kClamp, nullptr,
                seeded ? SkCanvas::kInitWithPrevious_SaveLayerFlag |
                                        peach_uikit_glass::backdropF16Flag(canvas)
                              : 0));
        if (seeded) groupGlass.enter(canvas, true, from);
        return saveCount;
    };
    double x, y, w, h;
    // an empty box can paint an outline, cast a spread shadow, or contain unclipped paint
    const bool area = paintedBox(walk, slot, parentX, parentY, x, y, w, h);
    if (!area && gradientMask) return;
#ifndef PEACH_GUEST
    if (peach::one_layer_shader::hasAny() && !drawsWireframe() &&
        !(walk.flags & (kWalkPrewarm | kWalkRecording))) {
        int shaderSlot = -1;
        if (SkSurface* offscreen = peach::one_layer_shader::beginContentCapture(
                slot, w, h, walk.dpr, shaderSlot)) {
            walk.unrecorded++;
            const SkMatrix contentToDevice = canvas->getTotalMatrix();
            const SkRect contentLocalRect = SkRect::MakeXYWH(
                    static_cast<float>(x), static_cast<float>(y),
                    static_cast<float>(w), static_cast<float>(h));
            SkCanvas* offCanvas = offscreen->getCanvas();
            offCanvas->clear(SK_ColorTRANSPARENT);
            offCanvas->save();
            offCanvas->scale(static_cast<float>(walk.dpr), static_cast<float>(walk.dpr));
            offCanvas->translate(static_cast<float>(-x), static_cast<float>(-y));
            Walk subWalk = walk;
            subWalk.canvas = offCanvas;
            subWalk.flags = (walk.flags | kWalkLiveHosts) & ~kWalkRecording;
            subWalk.retaining = false;
            subWalk.damageId = 0;
            const Clip offClip{x, y, x + w, y + h};
            visit(subWalk, slot, parentX, parentY, 0, 0, &offClip, pathGen, distributed);
            offCanvas->restore();
            peach::one_layer_shader::endContentCapture(shaderSlot, contentToDevice,
                                                       contentLocalRect);
            return;
        }
    }
#endif
    if (flattensGroup(walk, slot) &&
        flattenGroup(walk, slot, parentX, parentY, pathGen, kind, x, y, w, h))
        return;
    const bool pictureInk = kind == kKindPicture && !(bits & kPaintClip) &&
            ((slot < static_cast<int>(pictures.size()) && pictures[slot].picture &&
              !pictures[slot].picture->cullRect().isEmpty()) ||
             (peach_paint::nodeFacts(slot).pictureContents &&
              (
#if PEACH_LOCAL_PICTURE_CONTENTS
               (slot < static_cast<int>(localPictureContents.size()) && localPictureContents[slot].picture) ||
#endif
               peach_leaf_record::read(slot).length > 0)));
    const bool spreadInk = !area && (bits & kPaintShadow) && slot < static_cast<int>(shadows.size()) &&
        std::any_of(shadows[slot].begin(), shadows[slot].end(), [&](const ShadowOp& shadow) {
            return shadow.kind == kShadowOuter && w + 2 * shadow.spread > 0 && h + 2 * shadow.spread > 0;
        });
    const bool boxInk = area || pictureInk || spreadInk || (bits & kPaintOutline);
    const int clipAxis = i[kOverflowClipAxis];
    if (!boxInk && (((bits & kPaintClip) && clipAxis == ClipBoth && !overflowClipStyle(slot).margin) ||
        i[kFirstChild] < 0)) {
        if (bits & kPaintMixBlend) walk.flatDep = true;
        return;
    }
    const auto* emptyBoxFilter = !boxInk ? filterRecord(slot) : nullptr;
    const bool cssBlendIsolation = peach_paint::nodeFacts(slot).cssBlendIsolation;
    if (!boxInk && kind != kKindMaskedView && !depth && !(flags & (kTransform | kTransformStyle)) &&
        !cssClip && !cssBlendIsolation && !castsLayerShadow(slot) && !(emptyBoxFilter && emptyBoxFilter->css) &&
        !(bits & kPaintClip)) {
        if (bits & kPaintMixBlend) walk.flatDep = true;
        const bool fade = !distributed && (bits & kPaintLayer) && opacity < 1;
        if (fade) openOpacityLayer(x, y, w, h);
        walkChildren(walk, slot, x - d[kScrollX], y - d[kScrollY], txOffX, txOffY, clip,
                     childPathGen);
        if (fade) canvas->restore();
        return;
    }
    const double dpr = walk.dpr;

    // a flattened group draws its own node into its image untransformed
    const double rimShadowZoom = (bits & kPaintShadow)
        ? peach_paint::canvasProps(slot).rimShadowZoom : 0;
    const bool transformed = projectDepth || ((flags & kTransform) != 0 && slot != walk.flattened);
    if (!depth && boxOutsideViewport(walk, slot, x, y, w, h, txOffX, txOffY, clip)) {
        walk.unrecorded++;
        if (host) armCulledHost(walk, slot, parentX, parentY, txOffX, txOffY, clip);
        return;
    }
    if (bits & kPaintMixBlend) walk.flatDep = true;

#if defined(__APPLE__)
    if (peach_paint::cssForegroundCapture >= 0 && kind == kKindBox && !depth && !cssBlendIsolation &&
        !capturingBackdrop && !cssBackdrop && !gradientMask && !cssClip && !drawsWireframe() &&
        opacity == 1 && walk.swiftUIOpacity == 1 &&
        drawCssBlurredCircle(walk, slot, x, y, w, h, transformed)) return;
#endif

    // a host replays its layer when the inputs that change its draws match
    // the layer's; a move alone composites the layer, and so does a new affine
    // linear part under vector chunks, and the walk settles the damage. a miss
    // is armed with the inputs, so a composite that changes nothing but
    // position, linear part or opacity publishes a layer the next visit
    // replays. the walk composites a missed host whose chunks are current
    // itself, and one whose chunks javascript records first; a host javascript
    // declines to record draws its children live.
    bool moved = false;
    bool linearMoved = false;
    peach_host::Host* composite = nullptr;
    int record = 0;
    const bool prewarm = (walk.flags & kWalkPrewarm) != 0;
    const float prewarmAlpha = host && prewarm ? childOpacity(walk, slot) : 1;
    // a host that holds no layer paints live, as a flattened group's own host
    // does: one without children, a source-less one in a pass that replays no
    // layer, and any in a pass no host layer holds in
    const bool glassContainer = !prewarm && !walk.sourceShared && !drawsWireframe() &&
            !(walk.flags & kWalkBackdropMask) && !(walk.flags & kWalkMaskedContent) &&
            peach_paint::sharesGlassBackdrop(slot);
    bool liveHost =
            host && !prewarm &&
            (i[kFirstChild] < 0 || glassContainer ||
             (!hostReplays(walk, slot) &&
              ((walk.flags & kWalkLiveHosts) ||
               (!(walk.flags & kWalkJsImage) && !peach_paint::nodeFacts(slot).clientInputs))));
    if (host && !prewarm && !liveHost) {
        const float childAlpha = childOpacity(walk, slot);
        double key[kKeySize];
        hostKey(walk, slot, x, y, w, h, parentX, parentY, txOffX, txOffY, clip, childAlpha, key);
        Layer& layer = layers.at(slot);
        const bool replayable = hostReplays(walk, slot);
        const int miss = !replayable                     ? kMissNoReplay
                         : walk.frameMs >= layer.settleAtMs ? kMissSettle
                                                            : layer.accepts(key, moved,
                                                                            linearMoved, canvas);
        if (miss != kMissNone) {
            if (walk.retainedStats) walk.retainedStats[kRetainedStats + miss - 1]++;
            if (replayable) layer.arm(key, kArmedMiss);
            if (replayable) composite = currentHost(walk, slot, childAlpha);
            if (!composite && !liveHost) {
                composite = recordHost(walk, slot, x, y, txOffX, txOffY, clip, childAlpha,
                                       record);
            }
            if (!composite) liveHost = true;
            // read after the record: javascript can move the table
            i = ints(slot);
            d = doubles(slot);
        }
    }

    if (distributed) walk.swiftUIOpacity *= opacity;
    const bool isolatedOpacity = walk.swiftUIOpacity < 1 &&
                                (bits & kPaintBlendLayer) &&
                                !(bits & kPaintMixBlend);
    if (isolatedOpacity) {
        double bounds[4];
        const int bounded = layerBounds(walk, slot, x, y, w, h, transformed, bounds);
        d = doubles(slot);
        const SkRect rect = SkRect::MakeLTRB(bounds[0], bounds[1], bounds[2], bounds[3]);
        canvas->saveLayerAlphaf((bounded & 1) ? &rect : nullptr, walk.swiftUIOpacity);
        walk.swiftUIOpacity = 1;
    }
    const bool clips = (bits & kPaintClip) != 0;
    // vibrant ink takes its coverage from the backdrop it blends with, and a blur layer
    // around it has none. such a group passes its blur down, past boxes that paint
    // nothing, and each descendant that paints blurs inside its own blend layer
    const int inheritedFilter = walk.inkFilter;
    struct RestoreInkFilter {
        Walk& walk;
        int slot;
        ~RestoreInkFilter() { walk.inkFilter = slot; }
    } restoreInkFilter{walk, inheritedFilter};
    const bool passesInkFilter = kind == kKindBox && ints(slot)[kFirstChild] >= 0 && !host &&
        !transformed && !clips && !cssClip && !gradientMask && opacity == 1 && !filterRecord(slot) &&
        !(flags & (kPortalHost | kPortalView | kSourceLayerProjection | kTransformStyle)) &&
        !(bits & ~(kPaintFold | kPaintLayer | kPaintSizeFree | kPaintAntialias | kPaintCaRounded));
    const int ownInkFilter = passesInkFilter ? -1 : inheritedFilter;
    if (ownInkFilter >= 0) walk.inkFilter = -1;
    const bool screenRim = rimShadowZoom > 0 && area;
    const bool outerSave = transformed || (flags & kTransformStyle) || clips || cssClip || screenRim;
    if (outerSave) canvas->save();

    // the blend or isolation layer opens before the node's transform, as
    // drawNodeImpl's does, bounded to what the subtree paints mapped through
    // that transform. an isolated presentation keeps its scrim out of the
    // glass backdrop even when none of its descendants blend.
    const auto subtreeUsesBlend = [](int root) {
        for (int at = ints(root)[kFirstChild]; at >= 0;) {
            const auto* ci = ints(at);
            if (ci[kPaintBits] & (kPaintMixBlend | kPaintFillBlend)) return true;
            if (peach_style_store::visualBlendMode(at) != 0) return true;
            const auto& bd = peach_style_store::backdropRecord(at);
            if (bd.legacy || bd.plus || bd.matrix) return true;
            if (ci[kFirstChild] >= 0) {
                at = ci[kFirstChild];
                continue;
            }
            while (at != root && ints(at)[kNextSibling] < 0) at = ints(at)[kParent];
            at = at == root ? -1 : ints(at)[kNextSibling];
        }
        return false;
    };
    const auto isolation = bits & kPaintBlendLayer ? peach_style_store::visualIsolation(slot)
                                                    : peach_style_store::kNoIsolation;
    const bool pureIsolation = isolation == peach_style_store::kIsolate && !(bits & kPaintMixBlend);
    // a curved clip covers the isolated result once, not each overlapping draw.
    const bool explicitBlendLayer = (bits & kPaintBlendLayer) != 0 &&
        (!pureIsolation || (flags & kPortalView) || !canvas->isClipRect() || subtreeUsesBlend(slot));
    bool blendLayer = explicitBlendLayer || cssBlendIsolation;
    const int blendMode = (bits >> kPaintBlendShift) & kPaintBlendMask;
    const bool wireframe = drawsWireframe();
    FilterRecord* backdropForeground = cssBackdrop && !wireframe ? filterRecord(slot) : nullptr;
    const bool cssForeground = backdropForeground && backdropForeground->css;
    const bool backdropBeforeContent = cssBackdrop && !wireframe &&
                                       (cssForeground || (blendLayer && !backdropForeground));
    const bool backdropOpacity = backdropBeforeContent && !distributed && opacity < 1;
    const auto clipPath = [&] {
        if (!cssClip) return;
        auto& path = peach_style_store::effectRecord(slot).clipPath;
        if (const auto* box = std::get_if<peach_style_store::ClipDifference>(&path)) {
            const auto& b = *box;
            peach_box::clipContinuousDifference(
                canvas, x + b[0], y + b[1], b[2], b[3], {b[4], b[5], b[6], b[7]});
            return;
        }
        namespace clip = peach_paint::css_clip;
        auto* shape = clip::parsedShape(slot);
        if (!shape) return;
        if (shape->legacy) canvas->clipRect(clip::legacyRect(*shape, w, h).makeOffset(x, y));
        if (shape->type != 'n') canvas->clipPath(clip::resolve(*shape, slot, w, h, d + kRadii)
            .makeOffset(x, y), SkClipOp::kIntersect, true);
    };
    if (backdropOpacity) openOpacityLayer(x, y, w, h, transformed);
    double matrix[9];
    if (transformed && !projectDepth) {
        paintMatrix(slot, x, y, matrix);
        const auto& caption = peach_paint::canvasProps(slot);
        if (caption.captionLift > 0 && caption.labelWidth < 0) {
            const SkMatrix total = canvas->getTotalMatrix();
            if (restsOnPixels(walk, total)) {
                const double left = (matrix[0] * x + matrix[1] * y + matrix[2]) *
                                            total.getScaleX() + total.getTranslateX();
                const double top = (matrix[3] * x + matrix[4] * y + matrix[5]) *
                                           total.getScaleY() + total.getTranslateY();
                matrix[2] += (std::round(left) - left) / total.getScaleX();
                matrix[5] += (std::round(top) - top) / total.getScaleY();
            }
        }
    }
    const auto concatTransform = [&] {
        if (projectDepth) {
            canvas->concat(depthTransform(depthMatrix, x, y));
        } else if (transformed) {
            concat(canvas, matrix);
        }
    };
    if (backdropBeforeContent) {
        // read the destination before opening an empty content layer.
        canvas->save();
        concatTransform();
        clipPath();
        paintMaterial(walk, slot, x, y, w, h, cssForeground ? backdropForeground : nullptr);
        canvas->restore();
#if defined(__APPLE__)
        if (capturingBackdrop && peach_paint::cssBackdropCapture->image) {
            canvas->restoreToCount(backdropSaveCount);
            return;
        }
#endif
    }
    bool blendClipped = false;
    BackdropInkLayer blendInk;
    bool blendInked = false;
    std::optional<CssBlendBackdrop> blendBackdrop;
    struct MatrixInkScope {
        Walk* walk = nullptr;
        SkCanvas* saved = nullptr;
        std::optional<MatrixInkCanvas> direct;
        SkIRect need = SkIRect::MakeEmpty();
        bool active = false;
        ~MatrixInkScope() {
            if (walk) walk->canvas = saved;
            if (active) glassPrograms.noteMatrixBackdropDraw(need);
        }
    } matrixInkScope;
    if (blendLayer) {
        double bounds[4];
        const int bounded = layerBounds(walk, slot, x, y, w, h, transformed, bounds);
        // read after the callback: javascript can move the table
        d = doubles(slot);
        SkRect rect = SkRect::MakeLTRB(
                static_cast<float>(bounds[0]), static_cast<float>(bounds[1]),
                static_cast<float>(bounds[2]), static_cast<float>(bounds[3]));
        if (ownInkFilter >= 0) {
            const float reach = static_cast<float>(filterReach(*filterRecord(ownInkFilter), ownInkFilter));
            rect.outset(reach, reach);
        }
        SkPaint paint;
        bool directMatrix = false;
        if (explicitBlendLayer && isBlenderMode(blendMode)) {
            // saveBlenderLayer: clipped two device pixels past its bounds
            if (bounded & 1) {
                const SkMatrix total = canvas->getTotalMatrix();
                const double scale = std::max(
                        1e-6, (std::hypot(total.getScaleX(), total.getSkewY()) +
                               std::hypot(total.getSkewX(), total.getScaleY())) /
                                      2 * recordingScale(walk));
                const float outset = static_cast<float>(2 / scale);
                canvas->save();
                canvas->clipRect(rect.makeOutset(outset, outset), SkClipOp::kIntersect, false);
                blendClipped = true;
            }
            const bool recording = (walk.flags & kWalkRecording) != 0;
            const bool isMatrixSlot = slot < static_cast<int>(slotBackdropMatrix.size()) &&
                                      slotBackdropMatrix[slot] && !recording;
            const auto& backdrop = peach_style_store::backdropRecord(slot);
            if (!recording && (isMatrixSlot || backdrop.plus)) {
                blendInked = openBackdropInkLayer(canvas, slotBlender(slot),
                                                  (bounded & 1) ? &rect : nullptr, backdrop,
                                                  SkRect::MakeXYWH(x, y, w, h), blendInk);
                if (!blendInked && isMatrixSlot && (bounded & 1)) {
                    SkIRect need;
                    if (auto backdrop = glassPrograms.captureMatrixBackdrop(canvas, rect, need)) {
                        auto deviceInk = SkShaders::Blend(sk_ref_sp(slotBlender(slot)),
                                                          std::move(backdrop),
                                                          SkShaders::Color(SK_ColorWHITE));
                        int budget = 64;
                        if (deviceInk && ownInkFilter < 0 &&
                            directMatrixInkSubtree(walk, slot, pathGen, true, budget)) {
                            matrixInkScope.walk = &walk;
                            matrixInkScope.saved = canvas;
                            matrixInkScope.need = need;
                            matrixInkScope.active = true;
                            matrixInkScope.direct.emplace(canvas, std::move(deviceInk));
                            walk.canvas = canvas = &*matrixInkScope.direct;
                            directMatrix = true;
                        } else if (deviceInk) {
                            SkMatrix toLocal;
                            if (canvas->getLocalToDevice().asM33().invert(&toLocal)) {
                                blendInk.ink = deviceInk->makeWithLocalMatrix(toLocal);
                                blendInk.matrix = canvas->getLocalToDevice();
                                canvas->saveLayer(&rect, nullptr);
                                blendInked = true;
                                matrixInkScope.need = need;
                                matrixInkScope.active = true;
                            }
                        }
                    }
                }
            }
            if (!blendInked && !directMatrix) paint.setBlender(sk_ref_sp(slotBlender(slot)));
        } else {
            paint.setBlendMode(explicitBlendLayer ? static_cast<SkBlendMode>(blendMode)
                                                  : SkBlendMode::kSrcOver);
        }
        if (directMatrix) blendLayer = false;
        else if (!blendInked) {
            auto* parentDevice = explicitBlendLayer ? nullptr : SkCanvasPriv::TopDevice(canvas);
            const auto space = isolation >= peach_style_store::kIsolateLinear
                ? SkColorSpace::MakeSRGBLinear() : nullptr;
            const auto flags = isolation == peach_style_store::kIsolateExtendedLinear
                ? SkCanvas::kF16ColorType : 0;
            canvas->saveLayer(SkCanvas::SaveLayerRec((bounded & 1) ? &rect : nullptr, &paint,
                                                     nullptr, space.get(), flags));
            // a portal's scrim stays out of its own glass
            if (explicitBlendLayer && !(ints(slot)[kFlags] & kPortalView) &&
                (pureIsolation || glassPrograms.inLayer()))
                groupGlass.enter(canvas, false);
            // a stacking context isolates blending without starting a backdrop root.
            if (parentDevice) {
                auto* layer = SkCanvasPriv::TopDevice(canvas);
                if (layer != parentDevice) blendBackdrop.emplace(parentDevice, layer);
            }
        }
    }

    const bool axisAligned = !transformed || (!projectDepth && matrix[1] == 0 && matrix[3] == 0 &&
                                              matrix[6] == 0 && matrix[7] == 0 &&
                                              matrix[8] == 1);
    double childTxOffX = txOffX;
    double childTxOffY = txOffY;
    if (transformed) {
        concatTransform();
        if (axisAligned) {
            childTxOffX += matrix[2];
            childTxOffY += matrix[5];
        }
    }
    double shadowAlpha = fold ? opacity : 1;
    if (screenRim) {
        walk.unrecorded++;
        // a moving artboard can be recorded at unit scale before its camera is applied.
        const double zoom = std::max(0.01, overviewRasterizing
                ? static_cast<double>(canvas->getTotalMatrix().getScaleX()) / dpr
                : walkCameraScale(walk, slot));
        const double cx = x + w / 2, cy = y + h / 2;
        canvas->translate(cx, cy);
        canvas->scale(1 + 2 / (zoom * w), 1 + 2 / (zoom * h));
        canvas->translate(-cx, -cy);
        const double ramp = std::clamp((zoom / rimShadowZoom - 1.0) / 0.55, 0.0, 1.0);
        shadowAlpha *= ramp * ramp * (3.0 - 2.0 * ramp);
    }

    // each edge of a pixel-snapped shape rounds on the device grid, under the
    // matrix every ancestor and this node applied (math.round's half up)
    if (axisAligned && kind != kKindText && peach_paint::nodeFacts(slot).pixelSnapped) {
        float m[9];
        canvas->getTotalMatrix().get9(m);
        if (m[1] == 0 && m[3] == 0) {
            const double left = std::floor(m[0] * x + m[2] + 0.5);
            const double right = std::floor(m[0] * (x + w) + m[2] + 0.5);
            const double top = std::floor(m[4] * y + m[5] + 0.5);
            const double bottom = std::floor(m[4] * (y + h) + m[5] + 0.5);
            x = (left - m[2]) / m[0];
            y = (top - m[5]) / m[4];
            w = (right - left) / m[0];
            h = (bottom - top) / m[4];
        }
    }

    const bool foregroundOpacity = filterOpacity && !backdropOpacity;
    if (foregroundOpacity) openOpacityLayer(x, y, w, h);
    clipPath();

    int maskSave = 0;
    if (gradientMask) {
        maskSave = canvas->save();
        const SkRect rect = peach_paint::clipCssMask(*canvas, slot, x, y, w, h);
        SkPaint paint;
        const bool seed = cssBackdrop && !backdropBeforeContent;
        if (seed) paint.setBlendMode(SkBlendMode::kSrc);
        canvas->saveLayer(SkCanvas::SaveLayerRec(
                &rect, &paint, nullptr, SkTileMode::kClamp, nullptr,
                seed ? SkCanvas::kInitWithPrevious_SaveLayerFlag |
                               peach_uikit_glass::backdropF16Flag(canvas)
                     : 0));
    }
    // core animation masks a layer's own fill, border and shadow with its content,
    // so they and the children share one layer that finishBox masks
    const int ownMask = masksOwnPaint(slot, kind, ints(slot)[kPaintBits]) ? maskSlotChild(slot) : -1;
    SkRect ownMaskRect;
    const SkRect* ownMaskBounds = nullptr;
    if (ownMask >= 0) {
        double bounds[4];
        if (layerBounds(walk, slot, x, y, w, h, 0, bounds) & 1) {
            ownMaskRect = SkRect::MakeLTRB(static_cast<float>(bounds[0]), static_cast<float>(bounds[1]),
                                           static_cast<float>(bounds[2]), static_cast<float>(bounds[3]));
            ownMaskBounds = &ownMaskRect;
        }
        d = doubles(slot);
        maskSave = canvas->save();
        canvas->saveLayer(ownMaskBounds, nullptr);
    }

    // a non-css filter layer opens under the node's own transform and outside its
    // opacity layer, as drawNodeImpl's does, bounded to what the subtree
    // paints; what it filters reaches past those bounds by the farthest blur
    bool filterLayer = false;
    bool filterDevice = false;
    bool filterClip = false;
    double filterOutset = 0;
    const int filterSlot = ownInkFilter >= 0 ? ownInkFilter : slot;
    FilterRecord* filter = filterRecord(filterSlot);
    if (ownInkFilter < 0 && filter && !filter->css && !filter->opaque && !filter->metal && !wireframe &&
        singleBlurSigma(*filter, slot) > 0 && passesBlurToInk(slot) &&
        !peach_filter_ops::deviceBlurTransform(canvas->getTotalMatrix()).has_value()) {
        walk.inkFilter = slot;
        walk.flags |= kWalkNoReplay;
        walk.fadeNoReplay = false;
        walk.unrecorded++;
        filter = nullptr;
    }
    if (peach_paint::nodeFacts(slot).flatten == kFlattenWarp &&
        paintStyleValue(slot, "_coreAnimationWarp").get("filterBackdrop").truthy())
        filter = nullptr;
#if !defined(PEACH_CORE_ABI) && defined(SK_GRAPHITE)
    if (kClientPaintWalk && filter && filter->metal) {
        if (filter->metalEnabled) {
            double metal[6] = {0, 0, x, y, 0, 0};
            const bool prepared = peach_metal_output(slot, metal);
            if (!prepared && !(walk.flags & kWalkPrewarm))
                peach_fatal("Metal effect painted without its compositor output");
            d = doubles(slot);
            filter = filterRecord(slot);
            if (filter) {
                filter->chain = buildFilterChain(*filter, slot, 1, 1, prepared && metal[0] == 0 ? nullptr : metal);
                filter->built = true;
            }
        }
        walk.unrecorded++;
    }
#endif
    double blurredBorderSigma = 0;
    if (filter && !wireframe && kind == kKindBox && ints(slot)[kFirstChild] < 0 &&
        opacity == 1 && walk.swiftUIOpacity == 1 &&
        !(flags & (kPortalHost | kSourceLayerProjection | kTransformStyle | kSwiftUIOpacity)) &&
        (bits & (kPaintBorder | kPaintBorderUniform)) == (kPaintBorder | kPaintBorderUniform) &&
        !(bits & ~(kPaintBorder | kPaintBorderUniform | kPaintBorderImage | kPaintAntialias |
                   kPaintFold | kPaintLayer | kPaintSizeFree | kPaintCaRounded)) &&
        !gradientMask && !cssClip && !cssBlendIsolation && !glassEdge(slot) &&
        !androidRipple(slot) && !androidSwitch(slot) && !peach_activity_indicator::hasPaint(slot) &&
        !peach_paint::nodeFacts(slot).canvasOutline && !peach_glass_tint::at(slot) &&
        !peach_style_store::cssHasCornerGeometry(slot) &&
        !peach_layout::collapsesTableBorder(slot) &&
#ifndef PEACH_GUEST
        !peach::one_layer_shader::hasShader(slot) &&
#endif
        !(slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) &&
        !drawsIndicatorInWalk(slot) &&
        doubles(slot)[kBorderWidths] > 0 &&
        doubles(slot)[kBorderWidths] == doubles(slot)[kBorderWidths + 1] &&
        doubles(slot)[kBorderWidths] == doubles(slot)[kBorderWidths + 2] &&
        doubles(slot)[kBorderWidths] == doubles(slot)[kBorderWidths + 3] &&
        floats(slot)[kBorderColors + 3] > 0 &&
        !peach_filter_ops::deviceBlurTransform(canvas->getTotalMatrix()).has_value()) {
        blurredBorderSigma = singleBlurSigma(*filter, slot);
    }
    if (filter && !(blurredBorderSigma > 0)) {
        const bool foldFilterOpacity = filter->css && filter->ops.size() == 2 &&
            filter->ops[0].code == peach_filter_ops::kBlur &&
            filter->ops[1].code == peach_filter_ops::kOpacity &&
            filter->ops[1].in[1] >= 0 && filter->ops[1].in[1] <= 1 &&
            filterSigma(filter->ops[0], slot) > 0;
        auto chain = foldFilterOpacity
            ? peach_filter_ops::filter(filter->ops[0].in, nullptr, 1, 1, laneSigma(slot))
            : filterChain(*filter, filterSlot);
        if (chain) {
            const bool unbounded = filter->unbounded;
            const double reach = filterReach(*filter, filterSlot);
            filterOutset = reach;
            double bounds[4];
            const int bounded = layerBounds(walk, slot, x, y, w, h, 0, bounds);
            // read after the callback: javascript can move the table
            d = doubles(slot);
            SkRect rect = SkRect::MakeLTRB(
                    static_cast<float>(bounds[0]), static_cast<float>(bounds[1]),
                    static_cast<float>(bounds[2]), static_cast<float>(bounds[3]));
            // core animation scales a blur by the length of each column of
            // the layer's matrix and runs it along the device axes, so under a
            // rotation or skew the kernel does not turn with the content
            // (scripts/debug/swiftui-blur-transform.swift); offsets and clamps
            // stay in local space
            const SkMatrix total = canvas->getTotalMatrix();
            const auto axes = !walk.android && reach > 0 && !filter->localOnly
                ? peach_filter_ops::deviceBlurTransform(total) : std::nullopt;
            filterDevice = axes.has_value();
            // an opaque blur samples its own box rounded in to whole device
            // pixels and draws nothing outside it
            if (filter->opaque) {
                float m[9];
                total.get9(m);
                const double left = std::ceil(m[0] * x + m[2] - 0.001);
                const double top = std::ceil(m[4] * y + m[5] - 0.001);
                const double right = std::floor(m[0] * (x + w) + m[2] + 0.001);
                const double bottom = std::floor(m[4] * (y + h) + m[5] + 0.001);
                rect = m[1] == 0 && m[3] == 0 && m[0] > 0 && m[4] > 0
                               ? SkRect::MakeLTRB(static_cast<float>((left - m[2]) / m[0]),
                                                  static_cast<float>((top - m[5]) / m[4]),
                                                  static_cast<float>((right - m[2]) / m[0]),
                                                  static_cast<float>((bottom - m[5]) / m[4]))
                               : SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                                  static_cast<float>(x + w),
                                                  static_cast<float>(y + h));
                canvas->save();
                canvas->clipRect(rect, SkClipOp::kIntersect, false);
                filterClip = true;
            }
            const bool hasBounds = filter->opaque || (bounded & 1);
            const float sx = axes ? axes->scaleX : 1;
            const float sy = axes ? axes->scaleY : 1;
            const SkRect layerRect = filterDevice ? total.mapRect(rect) : rect;
            SkPaint paint;
            if (foldFilterOpacity) paint.setAlphaf(static_cast<float>(filter->ops[1].in[1]));
            paint.setImageFilter(filterDevice ? buildFilterChain(*filter, filterSlot, sx, sy)
                                              : std::move(chain));
            if (filterDevice) {
                canvas->save();
                canvas->concat(axes->inverse);
            }
            canvas->saveLayer(hasBounds ? &layerRect : nullptr, &paint);
            filterLayer = true;
            const float outset = static_cast<float>(reach);
            if (!hasBounds || unbounded) walk.unrecorded++;
            else addInk(walk, layerRect.makeOutset(outset * sx, outset * sy));
            if (filterDevice) canvas->concat(total);
        }
    }

    // a fading zoom card dissolves over its screen's opaque background, which
    // sits under the card's opacity layer at full strength
    if (peach_zoom::Backdrop backdrop; peach_zoom::backdropFor(slot, w, h, backdrop)) {
        paintFill(walk, backdrop.color[0], backdrop.color[1], backdrop.color[2],
                  backdrop.color[3], x, y, backdrop.width, backdrop.height, backdrop.radii[0],
                  backdrop.radii[1], backdrop.radii[2], backdrop.radii[3], 1, 1, -1, nullptr,
                  nullptr, 0);
    }

    // the opacity layer opens under the node's own transform, as
    // drawNodeImpl's does, bounded to what the subtree paints
    const float savedPathAlpha = walk.pathAlpha;
    struct RestorePathAlpha {
        Walk& walk;
        float alpha;
        ~RestorePathAlpha() { walk.pathAlpha = alpha; }
    } restorePathAlpha{walk, savedPathAlpha};
    const bool layeredOpacity = !filterOpacity && !backdropOpacity && !distributed &&
                                (bits & kPaintLayer) && opacity < 1;
    const bool pathFold = !wireframe && layeredOpacity &&
                          (singlePathSubtree(walk, slot, pathGen) ||
                           foldableBackdropOpacity(walk, slot, pathGen));
    if (pathFold) walk.pathAlpha *= static_cast<float>(opacity);
    const int layer = layeredOpacity && !pathFold ? openOpacityLayer(x, y, w, h, false, true) : 0;

    // a material tint multiplies a fill that is the one paint of its node, and
    // the finished subtree of any other in a layer (or direct color-filter pass
    // when opaque tint commutes with kSrcOver) inside the opacity layer
    sk_sp<SkShader> tintShader;
    peach_glass_tint::Layer tintLayer;
    struct TintCanvasScope {
        Walk* walk = nullptr;
        SkCanvas* saved = nullptr;
        std::optional<TintFilterCanvas> direct;
        ~TintCanvasScope() {
            if (walk) walk->canvas = saved;
        }
    } tintCanvasScope;
    if (const peach_glass_tint::Record* tint = wireframe ? nullptr : peach_glass_tint::at(slot)) {
        walk.unrecorded++;
        if ((bits & kPaintFold) || (bits & kPaintFillBlend)) {
            tintShader = peach_glass_tint::shader(*tint, slot, glasses.inks(),
                                                  (bits & kPaintFold) ? floats(slot) + kFill
                                                                      : nullptr);
        }
        if (!(bits & kPaintFold)) {
            float rgba[4];
            if (peach_glass_tint::resolvedTint(*tint, slot, glasses.inks(), rgba)) {
                auto cf = peach_glass_tint::colorFilter(rgba);
                int budget = 64;
                if (cf && rgba[3] >= 0.9999f && !(walk.flags & kWalkRecording) &&
                    directTintSubtree(walk, slot, pathGen, true, budget)) {
                    tintCanvasScope.walk = &walk;
                    tintCanvasScope.saved = canvas;
                    tintCanvasScope.direct.emplace(canvas, std::move(cf));
                    walk.canvas = canvas = &*tintCanvasScope.direct;
                } else {
                    tintLayer.open(canvas, std::move(cf), x, y, w, h);
                }
            }
        }
    }

    // the content shadow layer opens inside the opacity layer, as
    // drawNodeImpl's does, bounded to what the subtree paints; the shadow it
    // casts reaches past those bounds
    int contentLayer = 0;
    if (!wireframe && (bits & kPaintShadow)) {
        if (sk_sp<SkImageFilter> filter = contentShadowFilter(slot)) {
            contentLayer = canvas->getSaveCount();
            // drawNodeImpl clips a box that clips its own layer before the shadow's layer
            if (shadows[slot].front().clipped) {
                canvas->save();
                peach_box_clip_padding(canvas, x, y, w, h, d[kRadii], d[kRadii + 1],
                                       d[kRadii + 2], d[kRadii + 3], d[kShape], 0, 0, 0, 0);
            }
            double bounds[4];
            const int bounded = layerBounds(walk, slot, x, y, w, h, 0, bounds);
            // read after the callback: javascript can move the table
            d = doubles(slot);
            const SkRect rect = SkRect::MakeLTRB(
                    static_cast<float>(bounds[0]), static_cast<float>(bounds[1]),
                    static_cast<float>(bounds[2]), static_cast<float>(bounds[3]));
            SkPaint paint;
            paint.setImageFilter(std::move(filter));
            canvas->saveLayer((bounded & 1) ? &rect : nullptr, &paint);
            const float outset = static_cast<float>(contentShadowReach(slot));
            if (!(bounded & 1)) walk.unrecorded++;
            else addInk(walk, rect.makeOutset(outset, outset));
        }
    }

    std::optional<PreservedChildren> preserved;
    if (depth && cssTransforms->preservesDepth(cssTransforms->context, slot) &&
        !walk.retaining && kind == kKindBox && ints(slot)[kFirstChild] >= 0 && !clips &&
        !(flags & (kPortalHost | kSourceLayerProjection)) &&
        !(bits & (kPaintGlass | kPaintBorderOver | kPaintBorderClipsContent)) &&
        !mirrorChildren(slot) && !sharedSource &&
        d[kZoomScale] == 0 && !stretches(slot) && !peach_paint::nodeFacts(slot).displaced) {
        preserved = orderAroundParent(walk, slot, x - d[kScrollX], y - d[kScrollY]);
        if (preserved && preserved->split != preserved->base) {
            drawPreservedRange(walk, slot, preserved->base, preserved->split,
                               x - d[kScrollX], y - d[kScrollY], childTxOffX, childTxOffY,
                               childPathGen, preserved->end == preserved->base + 1);
            d = doubles(slot);
        }
    }

    const GlassEdgeRecord* edge = glassEdge(slot);
    const AndroidRippleRecord* ripple = androidRipple(slot);
    const AndroidSwitchRecord* androidSwitchPaint = androidSwitch(slot);
    const bool canvasOutline = peach_paint::nodeFacts(slot).canvasOutline && area;
    const bool activityIndicator = peach_activity_indicator::hasPaint(slot);
    const bool leafOpacity = walk.swiftUIOpacity < 1;
    const bool ownOpacity = leafOpacity &&
        (edge || ripple || androidSwitchPaint || canvasOutline || activityIndicator ||
#ifndef PEACH_GUEST
         peach::one_layer_shader::hasShader(slot) ||
#endif
         (bits & (kPaintFill | kPaintGradient | kPaintBorder | kPaintOutline |
                          kPaintShadow | kPaintMaterial | kPaintGlass)));
    bool boundedOpacity = false;
    SkRect opacityBounds;
    if (leafOpacity) {
        double bounds[4];
        const int bounded = layerBounds(walk, slot, x, y, w, h, 0, bounds);
        d = doubles(slot);
        opacityBounds = SkRect::MakeLTRB(bounds[0], bounds[1], bounds[2], bounds[3]);
        boundedOpacity = (bounded & 1) != 0;
    }
    const bool shadowed = !wireframe && (bits & kPaintShadow) != 0 && shadowAlpha > 0;
    const bool glassBox = !wireframe && (bits & kPaintGlass) != 0 &&
                          (!(walk.flags & kWalkPrewarm) || prewarmRealize) && !glassLeavesThroughMorph(slot);
    const bool preOwnOpacity = ownOpacity && (shadowed || (!wireframe && (bits & kPaintMaterial)));
    // a material and the tint blended over it read what is behind them, so both fade in one seeded layer.
    const bool materialOpacity = preOwnOpacity && !wireframe && (bits & kPaintMaterial);
    const bool tintOpacity = materialOpacity && (bits & kPaintFillBlend) &&
                             !(bits & (kPaintBorderOver | kPaintBorderClipsContent));
    if (materialOpacity) {
        SkPaint paint;
        peach_backdrop::opacityPaint(paint, walk.swiftUIOpacity);
        canvas->saveLayer(SkCanvas::SaveLayerRec(
                boundedOpacity ? &opacityBounds : nullptr, &paint, nullptr,
                SkCanvas::kInitWithPrevious_SaveLayerFlag | peach_uikit_glass::backdropF16Flag(canvas)));
    } else if (preOwnOpacity) {
        canvas->saveLayerAlphaf(boundedOpacity ? &opacityBounds : nullptr, walk.swiftUIOpacity);
    }
    addInk(walk, SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                  static_cast<float>(x + w), static_cast<float>(y + h)));
    const double* radii = d + kRadii;
    double shape = d[kShape];
    if (shadowed && castsFromSilhouette(slot)) {
        paintSilhouetteShadow(walk, canvas, slot, x - d[kScrollX], y - d[kScrollY],
                              shadowAlpha);
    } else if (shadowed) {
        paintShadows(canvas, walk.damageId, slot, kShadowOuter, x, y, w, h, radii,
                     shadowAlpha,
                     (walk.flags & kWalkRecording) ? 1 : walk.dpr,
                     (walk.flags & kWalkAppMotion) && !(walk.flags & kWalkRecording) &&
                                     !walk.retaining
                             ? walk.frameMs
                             : -1, glassBox);
    }

    bool fusedBackdropFill = false;
    bool fallbackOpacityLayer = false;
    if (!wireframe && (bits & kPaintMaterial)) {
        if (!backdropBeforeContent) {
            fusedBackdropFill = paintBlendedBackdropBlur(
                    walk, slot, x, y, w, h, radii, d[kFillShape], (bits & kPaintAntialias) != 0,
                    (bits & kPaintCaRounded) != 0);
            if (!fusedBackdropFill) {
                if ((pathFold || (fold && opacity < 1)) && (bits & kPaintFillBlend)) {
                    SkPaint layerPaint;
                    layerPaint.setAlphaf(static_cast<float>(opacity));
                    SkRect bounds = SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                                     static_cast<float>(w), static_cast<float>(h));
                    SkCanvas::SaveLayerFlags layerFlags =
                            SkCanvas::kInitWithPrevious_SaveLayerFlag;
#if defined(SK_GRAPHITE)
                    layerFlags |= peach_uikit_glass::backdropF16Flag(canvas);
#endif
                    canvas->saveLayer(
                            SkCanvas::SaveLayerRec(&bounds, &layerPaint, nullptr, layerFlags));
                    if (pathFold) walk.pathAlpha = savedPathAlpha;
                    fallbackOpacityLayer = true;
                }
                paintMaterial(walk, slot, x, y, w, h);
            }
        }
#if defined(__APPLE__)
        if (capturingBackdrop && peach_paint::cssBackdropCapture->image) {
            canvas->restoreToCount(backdropSaveCount);
            return;
        }
#endif
#ifndef PEACH_GUEST
        const SkMatrix total = canvas->getTotalMatrix();
        if (!(walk.flags & (kWalkNoBackdrop | kWalkPrewarm)) &&
            peach_tenant_blur::paint(canvas, slot, x, y, w, h, mat ? mat->radius : 0))
            sampleBackdrop(canvas, walk.damageId, walk.dpr, total, x, y, w, h);
#endif
    }

    const double* widths = d + kBorderWidths;
    // the border drawn over the children lands outside the clip, and an opaque
    // one clips the background and children at its centerline, as core
    // animation's one mask composites
    const bool borderOver = (bits & kPaintBorderOver) != 0;
    const bool borderClipsContent = !wireframe && (bits & kPaintBorderClipsContent) != 0;
    if (preOwnOpacity && !tintOpacity) canvas->restore();
    // ran: native rn keeps both dots complete even with overflow:hidden on the field.
    const int fieldSelection = paintFieldSelection(slot);
    if (fieldSelection >= 0) canvas->save();
    if (borderOver) canvas->save();
    if (borderClipsContent) {
        const double half = widths[0] / 2;
        peach_box_clip_padding(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3],
                               shape, half, half, half, half);
    }
    const bool foldSwiftUIFill = ownOpacity && !wireframe && !edge && !ripple &&
        !androidSwitchPaint && !activityIndicator && !glassBox &&
        !(bits & (kPaintGradient | kPaintBorder | kPaintOutline | kPaintShadow | kPaintFillBlend)) &&
        (bits & kPaintFill) && !tintShader && !walk.android &&
        (slot >= static_cast<int>(inlineFragments.size()) || inlineFragments[slot].empty());
    const bool postHasPaint = wireframe || edge || ripple || androidSwitchPaint ||
        activityIndicator || glassBox || (bits & (kPaintGradient | kPaintFill | kPaintOutline)) ||
        ((bits & kPaintBorder) && !borderOver) || shadowed || walk.android;
    const bool postOwnOpacity = ownOpacity && !foldSwiftUIFill && postHasPaint && !tintOpacity;
    if (postOwnOpacity) canvas->saveLayerAlphaf(boundedOpacity ? &opacityBounds : nullptr, walk.swiftUIOpacity);
    bool glass = false;
    std::unique_ptr<peach_uikit_glass::HighlightLayer> glassHighlight;
    // a replaying container poses its members' glass each frame, and paints out
    // the ids it removed in its own glass when it has one
    // 1 a member, 2 a container, 3 a container holding only removed ids
    int glassMorph = 0;
    double glassExtent[4] = {};
    const auto readGlassMorph = [&] {
        peach_glass_container::Frame* frame = nullptr;
        if (const auto* member = peach_glass_container::member(slot, frame)) {
            glassMorph = 1;
            if (frame->posed) {
                std::copy_n(frame->extent, 4, glassExtent);
                glassExtent[0] -= member->x;
                glassExtent[1] -= member->y;
            }
        } else if (const auto* container = peach_glass_container::container(slot)) {
            glassMorph = container->empty ? 3 : 2;
            std::copy_n(container->extent, 4, glassExtent);
        }
    };
    // the portal copies the children independently of the source glass container.
    if (!sharedSource && !(walk.flags & kWalkPrewarm)) {
        readGlassMorph();
        if (glassMorph == 3 || (glassBox &&
            (glassMorph == 1 || (peach_core_scene::sceneImported(slot) &&
             peach_paint::policyStyle(slot, "_glassEffectId").truthy())))) {
            peach_glass_author::author(slot);
            readGlassMorph();
        }
        if (!glassMorph && !importedGlassContent.empty()) {
            const auto importedGlass = importedGlassContent.find(slot);
            if (importedGlass != importedGlassContent.end()) {
                glassMorph = importedGlass->second.paint.mode;
                std::copy_n(importedGlass->second.paint.extent, 4, glassExtent);
                if (glassMorph == 3 && !glassPrograms.hasProgram(slot, ints(slot)[kTag]))
                    peach_glass_author::author(slot);
            }
        }
    }
    const peach_wireframe::Target wireframeTarget{canvas, recordingScale(walk), dpr,
                                                  (static_cast<int64_t>(walk.paintEpoch) & 1) != 0};
    if (wireframe) {
        peach_wireframe::drawBox(wireframeTarget, slot, x, y, w, h, distributed ? 1 : opacity,
                                 peach_wireframe::state().scope[1] != 0, nullptr,
                                 [&] { paintOwnBackground(walk, slot, x, y, true); });
    } else if (glassBox && (walk.flags & kWalkBackdropMask) &&
               !(walk.flags & kWalkMaskedContent)) {
        SkVector corners[4];
        for (int corner = 0; corner < 4; ++corner)
            corners[corner].set(radii[corner], radii[corner]);
        SkRRect coverage;
        coverage.setRectRadii(SkRect::MakeXYWH(x, y, w, h), corners);
        SkPaint paint;
        paint.setColor(SK_ColorWHITE);
        canvas->drawRRect(coverage, paint);
        glass = true;
    } else if (glassBox && walk.sourceShared && !(walk.flags & kWalkBackdropMask)) {
        // the portal's shared material stands in for a source's own
        glass = true;
    } else if (glassBox && std::find(containedGlass.begin(), containedGlass.end(), slot) !=
                               containedGlass.end()) {
        glass = true;
    } else if (glassBox && tableRaster && canvas == tableRaster->canvas) {
        // a frame table draws the glass live over the runs before it
        glass = !(walk.flags & kWalkMaskedContent);
        if (glass) {
            const TableCanvas& table = *tableRaster->canvas;
            TableOp op = {slot, ints(slot)[kTag], 0, 0, 0, 0, childPathGen, walk.retainedTx,
                          walk.retainedTy, false, false, Clip{0, 0, 0, 0}, walk.pathAlpha,
                          walk.flags, table.getTotalMatrix(), table.levels};
            op.glass = true;
            op.x = x;
            op.y = y;
            op.w = w;
            op.h = h;
            tableSplit(std::move(op));
        }
    } else if (glassBox) {
        walk.unrecorded++;
        glass = drawGlassBox(walk, slot, x, y, w, h, childPathGen, &glassHighlight);
    }
    if (glassBox && glassMorph == 1 && glassExtent[2] > 0)
        glassAnimationDamage(walk, canvas, x + glassExtent[0], y + glassExtent[1], glassExtent[2],
                             glassExtent[3]);
    bool deferContinuousClip = false;
    double deferredClipWidths[4] = {};
    bool deferContinuousFill = false;
    float deferredFill[4] = {};
    double deferredFillShape = -1;
    int deferredFillAA = 1, deferredFillCaRounded = 0;
    if (clips && !borderClipsContent && walk.retaining && !walk.inContinuousClip &&
        clipAxis == ClipBoth && radii[0] > 0 && radii[1] == radii[0] &&
        radii[2] == radii[0] && radii[3] == radii[0] &&
        !peach_paint::cssRoundedBox(slot, x, y, w, h) &&
        kind == kKindBox && !host && !composite && !preserved && d[kZoomScale] == 0 &&
        !(slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) &&
        !borderOver && !ownOpacity && !wireframe && !peach_paint::surfaceFrameDraws(slot) &&
        !glassMorph && !peach_text_input::ownsString(slot) && !peach_text_input::isField(slot) &&
        !drawsIndicatorInWalk(slot) &&
        !peach_core_scene::controllerAppearanceAt(slot) &&
        !(ints(slot)[kFlags] & (kPortalHost | kVerticalScroll)) && d[kScrollX] == 0 &&
        !peach_paint::nodeFacts(slot).displaced && !stretches(slot) &&
        !peach_layout::collapsedTableBorders(slot) && !peach_paint::refreshShows(slot)) {
        const auto clipInsets = overflowClipInsets(slot, widths, (bits & kPaintClipBorderBox) != 0);
        if (clipInsets[0] >= 0 && clipInsets[1] >= 0 && clipInsets[2] >= 0 && clipInsets[3] >= 0) {
            if (canvasAncestorScale(slot) == peach_paint::CanvasNoteScale::camera) {
                bool deferrable = shape >= 0;
                if (!deferrable && clipInsets[0] == 0 && clipInsets[1] == 0 &&
                    clipInsets[2] == 0 && clipInsets[3] == 0) {
                    auto hasImageChild = [](auto& self, int parent, int depth) -> bool {
                        if (depth > 4) return false;
                        for (int child = ints(parent)[kFirstChild]; child >= 0;
                             child = ints(child)[kNextSibling]) {
                            if (ints(child)[kFlags] & kImageNode) return true;
                            if (self(self, child, depth + 1)) return true;
                        }
                        return false;
                    };
                    deferrable = hasImageChild(hasImageChild, slot, 0);
                }
                if (deferrable) {
                    deferContinuousClip = true;
                    std::copy_n(clipInsets.data(), 4, deferredClipWidths);
                }
            }
        }
    }
    bool paintedInsets = false;
    if (wireframe) {
    } else if (edge && !glass) {
        paintGlassEdge(canvas, dpr, walk.deviceScale, x, y, w, h, edge->radius, edge->angle,
                       edge->intensity, edge->opacity);
    } else if (ripple) {
        paintAndroidRipple(canvas, *ripple, x, y, w, h);
    } else if (androidSwitchPaint) {
        paintAndroidSwitch(canvas, *androidSwitchPaint, x, y, w, h);
    } else if (activityIndicator) {
        peach_activity_indicator::drawPaint(slot, canvas, x, y, w, h, walk.frameMs,
                                            peach_paint::policyContext.dark);
    } else if (!glass && (bits & kPaintGradient)) {
        paintedInsets = paintGradient(walk, slot, x, y, w, h, radii, d[kFillShape],
                                      (bits & kPaintAntialias) != 0, shadowed && !(bits & kPaintBorder));
    } else if (!glass && !fusedBackdropFill && (bits & kPaintFill)) {
        const float* fill = floats(slot) + kFill;
        auto cssBox = peach_paint::cssRoundedBox(slot, x, y, w, h);
        float alpha = fill[3];
        if (fold && !fallbackOpacityLayer) alpha = static_cast<float>(alpha * opacity);
        if (foldSwiftUIFill) alpha *= walk.swiftUIOpacity;
        SkBlender* blender =
                (bits & kPaintFillBlend) && isBlenderMode(blendMode) ? slotBlender(slot) : nullptr;
        if (alpha > 0.001 && blender && slot < static_cast<int>(slotBackdropMatrix.size()) &&
            slotBackdropMatrix[slot] && glassPrograms.capturing() &&
            !(walk.flags & kWalkRecording)) {
            if (auto shader = backdropMatrixShader(canvas, blender, SkRect::MakeXYWH(x, y, w, h)))
                paintFill(walk, 1, 1, 1, alpha, x, y, w, h, radii[0], radii[1], radii[2],
                          radii[3], d[kFillShape], (bits & kPaintAntialias) ? 1 : 0, -1,
                          shader.get(), nullptr, (bits & kPaintCaRounded) ? 1 : 0,
                          cssBox ? &*cssBox : nullptr);
        } else if (alpha > 0.001 && slot < static_cast<int>(inlineFragments.size()) &&
                   !inlineFragments[slot].empty()) {
            const auto& pieces = inlineFragments[slot];
            for (size_t at = 0; at < pieces.size(); at++) {
                const bool first = at == 0;
                const bool last = at + 1 == pieces.size();
                const auto& p = pieces[at];
                auto fragment = cssBox ? peach_paint::cssRoundedBox(slot, x + p[0], y + p[1], p[2], p[3])
                                       : std::nullopt;
                if (fragment) {
                    if (!first) fragment->corners[0] = fragment->corners[3] = {};
                    if (!last) fragment->corners[1] = fragment->corners[2] = {};
                }
                paintFill(walk, fill[0], fill[1], fill[2], alpha, x + p[0], y + p[1], p[2], p[3],
                          first ? radii[0] : 0, last ? radii[1] : 0, last ? radii[2] : 0,
                          first ? radii[3] : 0, d[kFillShape], (bits & kPaintAntialias) ? 1 : 0,
                          -1, nullptr, nullptr, (bits & kPaintCaRounded) ? 1 : 0,
                          fragment ? &*fragment : nullptr);
            }
        } else if (alpha > 0.001) {
            const int fillBlend = (bits & kPaintFillBlend) && !isBlenderMode(blendMode) ? blendMode : -1;
            SkShader* fillShader = (bits & kPaintFold) || blender ? tintShader.get() : nullptr;
            if (deferContinuousClip && !cssBox && !blender && !fillShader && fillBlend < 0 &&
                !peach_paint::nodeFacts(slot).coreAnimationLayer && !(bits & kPaintBorder) &&
                !shadowed && !canvasOutline && !(bits & kPaintOutline)) {
                deferContinuousFill = true;
                deferredFill[0] = fill[0];
                deferredFill[1] = fill[1];
                deferredFill[2] = fill[2];
                deferredFill[3] = alpha;
                deferredFillShape = d[kFillShape];
                deferredFillAA = (bits & kPaintAntialias) ? 1 : 0;
                deferredFillCaRounded = (bits & kPaintCaRounded) ? 1 : 0;
            } else {
                const int stroke = (bits >> kPaintBorderStyleShift) & kPaintBorderStyleMask;
                if (cssBox && !cssBox->curves && (bits & kPaintBorder) &&
                    (bits & kPaintBorderUniform) && !(bits & kPaintBorderImage) && !fold &&
                    stroke == 0 && floats(slot)[kBorderColors + 3] == 1 &&
                    !peach_layout::collapsesTableBorder(slot)) {
                    const double* border = d + kBorderWidths;
                    if (std::all_of(border, border + 4, [](double width) { return width > 0; })) {
                        // keep the fill clear of the outer antialiasing of an opaque border.
                        const double inset[] = {border[0] / 2, border[1] / 2, border[2] / 2, border[3] / 2};
                        *cssBox = cssBox->inset(inset);
                    }
                }
                paintFill(walk, fill[0], fill[1], fill[2], alpha, x, y, w, h, radii[0],
                               radii[1], radii[2], radii[3], d[kFillShape],
                               (bits & kPaintAntialias) ? 1 : 0, fillBlend, fillShader,
                               blender, (bits & kPaintCaRounded) ? 1 : 0, cssBox ? &*cssBox : nullptr,
                               peach_paint::nodeFacts(slot).coreAnimationLayer);
            }
        }
    }
    if (tintOpacity) canvas->restore();
    if (fallbackOpacityLayer) {
        canvas->restore();
        if (pathFold) walk.pathAlpha = savedPathAlpha * static_cast<float>(opacity);
    }

    if (!wireframe && mat && (mat->flags & kMaterialScroll) &&
        !(walk.flags & kWalkNoBackdrop)) {
        if (SkSurface* surface = canvas->getSurface()) {
            auto& inputs = backdropGroupInputs[slot];
            const double* band = nullptr;
            if (peach_core_scene::sceneReplayed(slot)) {
                if (static_cast<int>(inputs[0]) & 2) band = inputs.data() + 9;
            } else {
                band = peach_backdrop_band(slot, h);
                inputs[0] = (static_cast<int>(inputs[0]) & 1) | (band ? 2 : 0);
                if (band) std::copy_n(band, 4, inputs.data() + 9);
            }
            uint32_t scrollCapId = 0;
            if (band)
                scrollCapId = captureBackdropGroup(surface, walk.damageId, walk.dpr, mat->capture,
                                                   band[0] * walk.dpr, band[1] * walk.dpr, band[2] * walk.dpr,
                                                   band[3] * walk.dpr, &walk, slot, true);
            else if (backdropGroups[surface].erase(mat->capture) > 0) ++backdropGroupVersion;
            if (mat->captureOnly) {
                auto& sm = *materialRecord(slot);
                const bool sameScrollCap = scrollCapId != 0 && scrollCapId == sm.lastOutputImageId &&
                    band && band[0] == sm.lastScrollBand[0] && band[1] == sm.lastScrollBand[1] &&
                    band[2] == sm.lastScrollBand[2] && band[3] == sm.lastScrollBand[3];
                sm.lastOutputImageId = scrollCapId;
                if (band) std::copy_n(band, 4, sm.lastScrollBand);
                if (!sameScrollCap) peach_backdrop::invalidate(slot);
            }
        }
    }

    if (shadowed && glassBox) {
        paintShadows(canvas, walk.damageId, slot, kShadowAfterGlass, x, y, w, h, radii,
                     fold ? opacity : 1,
                     (walk.flags & kWalkRecording) ? 1 : walk.dpr, -1, true);
    }
    if (walk.android)
        peach_text_input::paintUnderline(canvas, slot, x, y, w, h, fold ? d[kOpacity] : 1);

    // reads the table fresh: a leaf's javascript callback can move it before
    // the border drawn over the children
    const auto drawBorder = [&] {
        if (wireframe) {
            peach_wireframe::drawBorders(wireframeTarget, slot, x, y, w, h);
        } else if (blurredBorderSigma > 0) {
            const float* c = floats(slot) + kBorderColors;
            const double* bw = doubles(slot) + kBorderWidths;
            const int motion = (walk.flags & kWalkAppMotion) && !(walk.flags & kWalkRecording) &&
                    !walk.retaining ? 1 : 0;
            peach_box_cached_blurred_border(canvas, c[0], c[1], c[2], c[3], blurredBorderSigma,
                                            shape, bw[0], x, y, w, h, radii[0], radii[1],
                                            radii[2], radii[3], motion,
                                            (bits & kPaintBorderImage) ? 1 : 0, dpr);
            const float outset = static_cast<float>(3 * blurredBorderSigma);
            addInk(walk, SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                          static_cast<float>(w), static_cast<float>(h))
                                 .makeOutset(outset, outset));
        } else {
            double bx = x, by = y, bw = w, bh = h;
            settleOnCanvasPixels(walk, bx, by, bw, bh);
            paintNodeBorder(canvas, slot, bx, by, bw, bh, shape, bits, dpr, walk.android);
        }
    };
    if ((wireframe || (bits & kPaintBorder)) && !borderOver) drawBorder();
    if (!wireframe && canvasOutline) {
        drawCanvasOutline(walk, canvas, slot, x, y, w, h, radii, fold ? opacity : 1.0);
    }
    if (shadowed && !paintedInsets)
        paintShadows(canvas, walk.damageId, slot, kShadowInset, x, y, w, h, radii, 1,
                     (walk.flags & kWalkRecording) ? 1 : walk.dpr,
                     (walk.flags & kWalkAppMotion) && !(walk.flags & kWalkRecording) &&
                                     !walk.retaining
                             ? walk.frameMs
                             : -1);
    // drawOutline from the visual record, in the scheme the walk paints under
    const auto o = !wireframe && (bits & kPaintOutline)
                           ? peach_style_store::visualOutline(
                                     slot, (static_cast<int64_t>(walk.paintEpoch) & 1) != 0)
                           : peach_style_store::OutlineStroke{};
    if (o.width > 0 && static_cast<double>(o.color[3]) > 0.001) {
        const double reach = jsMax(0, o.width + o.offset);
        addInk(walk, SkRect::MakeLTRB(static_cast<float>(x - reach), static_cast<float>(y - reach),
                                      static_cast<float>(x + w + reach),
                                      static_cast<float>(y + h + reach)));
        if (const auto cssBox = peach_paint::cssRoundedBox(slot, x, y, w, h))
            peach_paint::drawCssRoundedOutline(canvas, *cssBox, o.color, o.width, o.offset, o.style);
        else
            peach_box_outline(canvas, o.color[0], o.color[1], o.color[2], o.color[3], x, y, w, h,
                              o.width, o.offset, radii[0], radii[1], radii[2], radii[3], shape, o.style);
    }

    if (postOwnOpacity) canvas->restore();

    // applyCullScaleAdjustments: an axis-aligned scale maps the clip back
    // into the children's pre-scale space about the translated origin
    Clip transformedClip;
    const Clip* childClip = nullptr;
    if (clip && axisAligned && !depth) {
        if (!transformed) {
            transformedClip = *clip;
            childClip = &transformedClip;
        } else {
            const double scaleX = matrix[0];
            const double scaleY = matrix[4];
            if (std::isfinite(childTxOffX) && std::isfinite(childTxOffY) &&
                std::isfinite(scaleX) && std::isfinite(scaleY) && scaleX != 0 &&
                scaleY != 0) {
                const double left = (clip->left - childTxOffX) / scaleX + childTxOffX;
                const double right = (clip->right - childTxOffX) / scaleX + childTxOffX;
                const double top = (clip->top - childTxOffY) / scaleY + childTxOffY;
                const double bottom = (clip->bottom - childTxOffY) / scaleY + childTxOffY;
                transformedClip = {jsMin(left, right), jsMin(top, bottom), jsMax(left, right),
                                   jsMax(top, bottom)};
                childClip = &transformedClip;
            }
        }
        // an ancestor clips the filtered result, so ink in reach outside it still contributes
        if (childClip && filterOutset > 0) {
            transformedClip.left -= filterOutset;
            transformedClip.top -= filterOutset;
            transformedClip.right += filterOutset;
            transformedClip.bottom += filterOutset;
        }
    }

    // overflow clips at the border box on ios, the padding edge on android
    Clip overflowClip;
    bool glowOverClip = false;
    if (clips) {
        const bool borderBox = (bits & kPaintClipBorderBox) != 0;
        const auto clipInsets = overflowClipInsets(slot, widths, borderBox);
        const double* clipWidths = clipInsets.data();
        const double topBW = clipWidths[0], rightBW = clipWidths[1];
        const double bottomBW = clipWidths[2], leftBW = clipWidths[3];
        const double clipX = x + leftBW;
        const double clipY = y + topBW;
        const double clipW = jsMax(0, w - leftBW - rightBW);
        const double clipH = jsMax(0, h - topBW - bottomBW);
        if (!borderClipsContent && !deferContinuousClip) {
            // the interactive highlight is a sibling of the masked contents.
            if (kind == kKindBox && peach_core_scene::hasAnyControllerGlow()) {
                const auto* appearance = peach_core_scene::controllerAppearanceAt(slot);
                glowOverClip = appearance && appearance->glow();
                if (glowOverClip) canvas->save();
            }
            clipOverflowBox(canvas, slot, x, y, w, h, radii, shape, clipWidths, clipAxis);
        }
        const Clip box = {clipAxis == ClipY ? -INFINITY : clipX + childTxOffX,
                          clipAxis == ClipX ? -INFINITY : clipY + childTxOffY,
                          clipAxis == ClipY ? INFINITY : clipX + childTxOffX + clipW,
                          clipAxis == ClipX ? INFINITY : clipY + childTxOffY + clipH};
        overflowClip = childClip ? Clip{jsMax(childClip->left, box.left),
                                        jsMax(childClip->top, box.top),
                                        jsMin(childClip->right, box.right),
                                        jsMin(childClip->bottom, box.bottom)}
                                 : box;
        childClip = &overflowClip;
    }

#ifndef PEACH_GUEST
    // drawNodeImpl's captured page, under the clip and over the box
    if (peach_paint::webViewFrameDraws(slot) && !(walk.flags & kWalkPrewarm) &&
        !drawsWireframe()) {
        walk.unrecorded++;
        addInk(walk, SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                      static_cast<float>(w), static_cast<float>(h)));
        if (ownOpacity) canvas->saveLayerAlphaf(boundedOpacity ? &opacityBounds : nullptr, walk.swiftUIOpacity);
        peach_backdrop::invalidate(slot);
        peach_webview_frame::draw(canvas, slot, x, y, w, h,
                                  (walk.flags & kWalkRecording) ? walk.dpr : 0);
        if (ownOpacity) canvas->restore();
        d = doubles(slot);
    }
    if (peach::one_layer_shader::hasAny() && peach::one_layer_shader::hasShader(slot) &&
        !(walk.flags & kWalkPrewarm) && !drawsWireframe()) {
        walk.unrecorded++;
        addInk(walk, SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                      static_cast<float>(w), static_cast<float>(h)));
        if (ownOpacity) canvas->saveLayerAlphaf(boundedOpacity ? &opacityBounds : nullptr, walk.swiftUIOpacity);
        peach_backdrop::invalidate(slot);
        if (peach::one_layer_shader::paint(
                canvas, slot, x, y, w, h, radii, walk.dpr, walk.frameMs,
                [&](const SkRect& bounds) -> sk_sp<SkShader> {
                    return glassPrograms.captureBackdrop(canvas, bounds);
                })) {
            hostContinues.push_back(slot);
        }
        if (ownOpacity) canvas->restore();
        d = doubles(slot);
    }
#endif

    if (glassMorph == 3) {
        walk.unrecorded++;
        if (!glassBox) {
            glassPrograms.draw(canvas, slot, glassKey(walk, slot, x, y, 0, 0, childPathGen),
                               walk.flags & kWalkMaskedContent);
            if (glassPrograms.lastMoved() && !glassPrograms.lastMovedDev().isEmpty()) {
                const SkRect& r = glassPrograms.lastMovedDev();
                canvas->save();
                canvas->resetMatrix();
                noteMotion(canvas, walk.damageId, walk.dpr, r.left(), r.top(), r.width(),
                           r.height());
                canvas->restore();
            }
        }
        glassAnimationDamage(walk, canvas, x + glassExtent[0], y + glassExtent[1], glassExtent[2],
                             glassExtent[3]);
    }

    const auto finishBox = [&] {
        if (borderOver) {
            canvas->restore();
            if (ownOpacity) canvas->saveLayerAlphaf(boundedOpacity ? &opacityBounds : nullptr, walk.swiftUIOpacity);
            drawBorder();
            if (ownOpacity) canvas->restore();
        }
        if (fieldSelection >= 0) {
            canvas->restore();
            d = doubles(slot);
            const bool inlineField = fieldSelection == slot;
            drawFieldHandles(canvas, fieldSelection,
                    x - (inlineField ? d[kX] + d[kScrollX] : d[kScrollX]),
                    y - (inlineField ? d[kY] + d[kScrollY] : d[kScrollY]), walk.dpr);
        }
        if (contentLayer) canvas->restoreToCount(contentLayer);
        tintLayer.close(canvas);
        if (layer) canvas->restoreToCount(layer);
        if (filterLayer) canvas->restore();
        if (filterDevice) canvas->restore();
        if (filterClip) canvas->restore();
        if (ownMask >= 0) {
            SkPaint maskPaint;
            maskPaint.setBlendMode(SkBlendMode::kDstIn);
            canvas->saveLayer(ownMaskBounds, &maskPaint);
            const float ownMaskOpacity = std::exchange(walk.swiftUIOpacity, 1.0f);
            d = doubles(slot);
            {
                peach_wireframe::Scope coverage(0, kClientPaintWalk);
                visit(walk, ownMask, x - d[kScrollX], y - d[kScrollY], childTxOffX, childTxOffY,
                      childClip, childPathGen, true);
            }
            walk.swiftUIOpacity = ownMaskOpacity;
            canvas->restore();
        }
        if (maskSave) canvas->restoreToCount(maskSave);
        if (foregroundOpacity) canvas->restore();
        if (blendInked) restoreBackdropInkLayer(canvas, blendInk);
        else if (blendLayer) canvas->restore();
        if (blendClipped) canvas->restore();
        if (backdropOpacity) canvas->restore();
        if (outerSave) canvas->restore();
        if (isolatedOpacity) canvas->restore();
    };

    const bool imageKind = kind == kKindImage || kind == kKindJs;
    bool fieldCaret = false;
    if (kind == kKindText || imageKind || kind == kKindPicture) {
        if (leafOpacity) canvas->saveLayerAlphaf(boundedOpacity ? &opacityBounds : nullptr, walk.swiftUIOpacity);
        const bool recorded = paintLeaf(walk, slot, kind, x, y, w, h);
        if (kind != kKindText && peach_text_input::ownsString(slot))
            paintLeaf(walk, slot, kKindText, x, y, w, h);
        if (leafOpacity) canvas->restore();
        // drawNodeImpl's inline attachments reached through nested texts, from
        // the text's scrolled origin and unclipped, each under the generations
        // of the nested texts between it and the text
        if (kind == kKindText && recorded) {
            d = doubles(slot);
            const double embedX = x - d[kScrollX];
            const double embedY = y - d[kScrollY];
            std::vector<int> embeds;
            textBranchEmbeds(slot, embeds);
            for (const int embed : embeds) {
                double embedPathGen = childPathGen;
                for (int p = ints(embed)[kParent]; p >= 0 && p != slot; p = ints(p)[kParent])
                    embedPathGen = std::max(embedPathGen, doubles(p)[kSelfGen]);
                visit(walk, embed, embedX, embedY, childTxOffX, childTxOffY, nullptr,
                      embedPathGen, false);
            }
        }
        // a text's direct attachment children take the child walk, which skips
        // the nested texts its paragraph shapes
        if (kind == kKindText) {
            d = doubles(slot);
            const size_t base = order.size();
            orderChildren(slot);
            const size_t end = order.size();
            for (size_t index = base; index < end; index++) {
                if (ints(order[index])[kFlags] & kTextNode) continue;
                double entryX = x - d[kScrollX];
                double entryY = y - d[kScrollY];
                double entryPathGen = childPathGen;
                entryOrigin(slot, order[index], entryX, entryY, entryPathGen);
                visit(walk, order[index], entryX, entryY, childTxOffX, childTxOffY, childClip,
                      entryPathGen, false);
            }
            order.resize(base);
        }
        const bool pictureContentsOnly = kind == kKindPicture &&
            (peach_paint::nodeFacts(slot).pictureContents ||
             (slot < static_cast<int>(pictures.size()) && pictures[slot].contentsOnly));
        if (!imageKind && !pictureContentsOnly) {
            finishBox();
            return;
        }
        // read after the callback: javascript can move the table
        d = doubles(slot);
    } else if (peach_text_input::ownsString(slot)) {
        paintLeaf(walk, slot, kKindText, x, y, w, h);
        d = doubles(slot);
    } else {
        fieldCaret = !wireframe && !(walk.flags & (kWalkRecording | kWalkPrewarm)) &&
                     peach_text_input::isField(slot);
    }

    const double childX = x - d[kScrollX];
    const double childY = y - d[kScrollY];
    // android fading edges erase the children's layer at the edges, as
    // drawNodeImpl's do. a copy: a classification the child walk calls back
    // for can grow the records
    const FadingEdgeRecord fading =
            slot < static_cast<int>(fadingEdges.size()) ? fadingEdges[slot] : FadingEdgeRecord{};
    if (fading.edges) {
        const SkRect rect = SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                             static_cast<float>(w), static_cast<float>(h));
        canvas->saveLayer(&rect, nullptr);
    }
    // a zoomed scroll view scales its children about the scrolled content
    // origin, and the cull clip maps back into their pre-scale space about
    // that origin on screen
    const double zoom = d[kZoomScale];
    Clip zoomClip;
    if (zoom != 0) {
        canvas->save();
        canvas->translate(static_cast<float>(childX), static_cast<float>(childY));
        canvas->scale(static_cast<float>(zoom), static_cast<float>(zoom));
        canvas->translate(static_cast<float>(-childX), static_cast<float>(-childY));
        if (childClip) {
            const double pivotX = childX + childTxOffX;
            const double pivotY = childY + childTxOffY;
            zoomClip = {(childClip->left - pivotX) / zoom + pivotX,
                        (childClip->top - pivotY) / zoom + pivotY,
                        (childClip->right - pivotX) / zoom + pivotX,
                        (childClip->bottom - pivotY) / zoom + pivotY};
            childClip = &zoomClip;
        }
    }
    if (composite) {
        compositeHost(walk, *composite, slot, x, y, w, h, clip, clips, childX, childY,
                      childTxOffX, childTxOffY, childClip, childPathGen, record);
    } else if (host && prewarm && !liveHost) {
        prewarmHost(walk, slot, x, y, w, h, clips, childX, childY, childTxOffX, childTxOffY,
                    childClip, childPathGen, prewarmAlpha, distributed ? 1 : opacity);
    } else if (host && !liveHost) {
        if (walk.retainedStats) walk.retainedStats[kBoundaryReplays]++;
        // under the matrix the composite reads, against the clip it was given
        if (moved) hostMoved(walk, slot, x, y, w, h, clip);
        replay(walk, slot, x, y, childX, childY, childTxOffX, childTxOffY, childClip,
               childPathGen, linearMoved);
    } else if (glassMorph == 1 &&
               (recordGlassMember(walk, slot, x, y, w, h, childX, childY,
                                  childTxOffX, childTxOffY, childPathGen) ||
                (peach_core_scene::sceneReplayed(slot) && importedGlassContent.count(slot)))) {
    } else if (glassContainer) {
        walkGlassContainer(walk, slot, childX, childY, childTxOffX, childTxOffY, childClip,
                           childPathGen);
    } else if (kind == kKindMaskedView) {
        walkMasked(walk, slot, x, y, w, h, childX, childY, childTxOffX, childTxOffY, childClip,
                   childPathGen, ints(slot)[kPaintBits]);
    } else if (preserved) {
        drawPreservedRange(walk, slot, preserved->split, preserved->end, childX, childY,
                           childTxOffX, childTxOffY, childPathGen,
                           preserved->end == preserved->base + 1);
        order.resize(preserved->base);
    } else if (deferContinuousClip) {
        SkPictureRecorder childRecorder;
        static SkRTreeFactory childBounds;
        SkCanvas* outerCanvas = walk.canvas;
        const int savedLive = walk.retainedLive;
        const bool savedInContinuousClip = walk.inContinuousClip;
        walk.canvas = childRecorder.beginRecording(
                SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f), &childBounds);
        walk.retainedLive = 0;
        walk.inContinuousClip = true;
        walkChildren(walk, slot, childX, childY, childTxOffX, childTxOffY, childClip, childPathGen);
        walk.inContinuousClip = savedInContinuousClip;
        walk.canvas = outerCanvas;
        sk_sp<SkDrawable> childProgram;
        sk_sp<SkPicture> childPicture;
        if (walk.retainedLive > 0) childProgram = childRecorder.finishRecordingAsDrawable();
        else childPicture = childRecorder.finishRecordingAsPicture();
        walk.retainedLive = savedLive + 1;
        CoverChain cover;
        if (deferredClipWidths[0] == 0 && deferredClipWidths[1] == 0 &&
            deferredClipWidths[2] == 0 && deferredClipWidths[3] == 0) {
            constexpr double kEps = 1e-3;
            int stackSlots[CoverChain::kMax] = {};
            int stackTags[CoverChain::kMax] = {};
            auto findCover = [&](auto& self, int parent, int depth, double ox, double oy,
                                 bool solePath) -> void {
                if (depth >= CoverChain::kMax) return;
                const int first = ints(parent)[kFirstChild];
                const bool onlyChild = first >= 0 && ints(first)[kNextSibling] < 0;
                for (int child = first; child >= 0; child = ints(child)[kNextSibling]) {
                    const int32_t* ci = ints(child);
                    const double* cd = doubles(child);
                    if (cd[kOpacity] != 1 || cd[kStickyHidden] != 0) continue;
                    const int cf = ci[kFlags];
                    const int cb = ci[kPaintBits];
                    if ((cf & (kPresentedBox | kStickyHeader | kPortalView)) ||
                        (cb & (kPaintBlendLayer | kPaintFillBlend | kPaintMixBlend |
                               kPaintViewMask)) ||
                        filterRecord(child))
                        continue;
                    const int ck = ci[kPaintKind];
                    const double cx = ox + cd[kX], cy = oy + cd[kY];
                    stackSlots[depth] = child;
                    stackTags[depth] = ci[kTag];
                    if (ck == kKindImage || (cf & kImageNode)) {
                        double left = 0, top = 0, scaleX = 1, scaleY = 1;
                        bool validTransform = false;
                        bool covers = false;
                        if (!(cf & (kTransform | kTransformStyle))) {
                            left = cx;
                            top = cy;
                            validTransform = true;
                        } else if (cf & kTransform) {
                            double m[9];
                            paintMatrix(child, cx, cy, m);
                            if (m[1] == 0 && m[3] == 0 && m[6] == 0 && m[7] == 0 &&
                                m[8] == 1 && m[0] > 0 && m[4] > 0) {
                                left = m[0] * cx + m[2];
                                top = m[4] * cy + m[5];
                                scaleX = m[0];
                                scaleY = m[4];
                                validTransform = true;
                            }
                        }
                        if (validTransform) {
                            const double right = left + scaleX * cd[kWidth];
                            const double bottom = top + scaleY * cd[kHeight];
                            covers = left <= kEps && top <= kEps &&
                                     right >= w - kEps && bottom >= h - kEps;
                        }
                        const bool soleCandidate = solePath && onlyChild && validTransform &&
                                                   ci[kFirstChild] < 0 &&
                                                   isPlainClipChainNode(child, true);
                        if ((covers || soleCandidate) && cover.len == 0) {
                            cover.len = depth + 1;
                            cover.parentSlot = slot;
                            cover.parentTag = ints(slot)[kTag];
                            std::copy_n(stackSlots, cover.len, cover.slots);
                            std::copy_n(stackTags, cover.len, cover.tags);
                            cover.left = left;
                            cover.top = top;
                            cover.scaleX = scaleX;
                            cover.scaleY = scaleY;
                            cover.soleLeaf = soleCandidate;
                        }
                    } else if ((ck == 0 || ck == kKindBox || ck == kKindSkip) &&
                               !(cf & kTransform) && !(cb & kPaintClip) &&
                               cx <= kEps && cy <= kEps &&
                               cx + cd[kWidth] >= w - kEps && cy + cd[kHeight] >= h - kEps) {
                        self(self, child, depth + 1, cx, cy,
                             solePath && onlyChild && isPlainClipChainNode(child, false));
                    }
                }
            };
            findCover(findCover, slot, 0, 0, 0, true);
        }
        const auto clipDraw = sk_make_sp<RetainedContinuousClipDraw>(
                x, y, w, h, radii, shape, deferredClipWidths,
                std::move(childProgram), std::move(childPicture),
                deferContinuousFill, deferredFill, deferredFillShape,
                deferredFillAA, deferredFillCaRounded, cover);
        walk.canvas->drawDrawable(clipDraw.get());
    } else if (!walkStretched(walk, slot, x, y, w, h, childX, childY, childTxOffX, childTxOffY,
                              childClip, childPathGen) &&
               !walkDisplaced(walk, slot, x, y, w, h, childX, childY, childTxOffX, childTxOffY,
                              childClip, childPathGen) &&
               (zoom != 0 || fading.edges ||
                !scrollContent(walk, slot, childX, childY, childTxOffX, childTxOffY,
                               clips ? childClip : nullptr, childPathGen))) {
        walkChildren(walk, slot, childX, childY, childTxOffX, childTxOffY, childClip,
                     childPathGen);
    }
    // a host's layer holds its own children; the portals it hosts draw over it
    if (host && (ints(slot)[kFlags] & kPortalHost))
        walkHosted(walk, slot, childX, childY, childTxOffX, childTxOffY, childClip,
                   childPathGen);
    if (zoom != 0) canvas->restore();
    if (fading.edges) {
        peach_box_fading_edges(canvas, x, y, w, h, fading.horizontal, fading.length,
                               fading.edges);
        canvas->restore();
    }
    if (fieldCaret)
        peach_text_input::paintTextInput(peach_text_input::PaintStage::caret, slot, canvas, x, y, walk.dpr);
    // over the children, inside the padding clip and the opacity layer
    if (!(walk.flags & kWalkPrewarm) && scrollRefresh(walk, slot, x, y, w, h))
        hostContinues.push_back(slot);
    if (drawsIndicatorInWalk(slot))
        drawIndicator(canvas, slot, x, y, w, h);
    if (glassMorph > 1) drawGlassContainerContent(walk, slot, x, y);
    if (glassHighlight) canvas->drawRect(glassHighlight->bounds, glassHighlight->paint);
    if (glowOverClip) canvas->restore();
    if (!wireframe && !(walk.flags & kWalkPrewarm) && w > 0 && h > 0) {
        const auto* appearance = peach_core_scene::controllerAppearanceAt(slot);
        const auto* glow = appearance && appearance->glow() ? &*appearance->glow() : nullptr;
        double shape[]{0, 0, w, h, NAN};
        double origin[2]{};
        if (!glow && glassMorph == 1) glow = peach_glass_author::carriedGlow(slot, shape, origin);
        if (glow && (glow->opacity > 0 || glow->littleOpacity > 0)) {
            constexpr double coverage[]{0, 0, 0, 1};
            constexpr float big[]{
                1.1575f, -0.1431f, -0.0144f, 0, 0.05f,
                -0.0425f, 1.057f, -0.0145f, 0, 0.05f,
                -0.0426f, -0.143f, 1.1856f, 0, 0.05f};
            static const auto bigBlend = backdropColorMatrixBlender(big, coverage);
            using namespace peach_glass_resolve;
            const auto glass = peach_core_scene::controllerGlass(slot);
            double radius = std::min(w, h) / 2;
            if (!glass.empty()) {
                const double corner = glass[fieldOffset(Field::CornerRadius)];
                if (corner >= 0) radius = std::min(radius, corner);
            } else if (std::isfinite(glow->cornerRadius) && glow->cornerRadius >= 0) {
                radius = std::min(radius, glow->cornerRadius);
            }
            if (std::isfinite(shape[4])) radius = shape[4];
            const double uniform[]{radius, radius, radius, radius};
            const auto* corners = glowOverClip && radius == 0 ? radii : uniform;
            const double glowX = x + shape[0], glowY = y + shape[1];
            SkPaint paint;
            const auto drawGlow = [&] {
                const auto color = paint.getColor4f();
                peach_box_fill(canvas, color.fR, color.fG, color.fB, color.fA,
                               glowX, glowY, shape[2], shape[3],
                               corners[0], corners[1], corners[2], corners[3], doubles(slot)[kShape],
                               !glowOverClip, -1, paint.getShader(), paint.getBlender(), 1, recordingScale(walk));
            };
            if (glow->opacity > 0) {
                paint.setBlender(bigBlend);
                paint.setAlphaf(std::min(1.0, glow->opacity));
                drawGlow();
            }
            if (glow->littleOpacity > 0 && glow->scale > 0) {
                const double littleRadius = glow->scale * std::min(1.5 * std::min(shape[2], shape[3]), 160.0) / 2;
                const double lightX = x + origin[0] + glow->x, lightY = y + origin[1] + glow->y;
                // the little glow is a white shadow drawn source-over: its layer is empty, so
                // the vibrant matrix uikit installs on it never reaches the shadow. its blur
                // radius is its disc radius, so it has one profile at every size and scale
                paint.setBlender(nullptr);
                paint.setColor(SK_ColorWHITE);
                paint.setAlphaf(std::min(1.0, glow->littleOpacity));
                paint.setShader(SkShaders::RadialGradient(
                    {float(lightX), float(lightY)}, float(kLittleGlowReach * littleRadius),
                    littleGlowProfile()));
                const double reach = kLittleGlowReach * littleRadius;
                SkAutoCanvasRestore restore(canvas, true);
                canvas->clipRect(SkRect::MakeLTRB(lightX - reach, lightY - reach,
                                                  lightX + reach, lightY + reach));
                drawGlow();
            }
        }
    }
    if (ownVisible && !wireframe) paintTableBorders(walk, slot, x, y);
    finishBox();
}

bool cssPreservesDepth(int slot) {
    const auto* query = peach_paint::cssTransformQuery;
    return query && query->preservesDepth(query->context, slot);
}

// plain wrappers keep the effects painter's scratch out of their recursive frames.
void paintBox(Walk& walk, int slot, double parentX, double parentY, double txOffX,
              double txOffY, const Clip* clip, double pathGen, int kind) {
    if (peach_layout::inlineElided(slot)) return;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int bits = i[kPaintBits];
    if (peach_paint::nodeFacts(slot).backface && !(walk.flags & kWalkPrewarm)) {
        const auto* query = peach_paint::cssTransformQuery;
        bool hidden;
        if (query && peach_layout::usesCssLayout(slot)) {
            hidden = query->hidden(query->context, slot);
        } else {
            peach_transform_resolve(slot, 0, 0, d[kWidth], d[kHeight]);
            const double* resolved = peach_style_store::outputBuffer();
            hidden = resolved[peach_style_store::kTResValid] == 1 &&
                     resolved[peach_style_store::kTResFacesAway] == 1;
        }
        if (hidden) {
            walk.unrecorded++;
            return;
        }
    }
    constexpr int plainBits = kPaintFill | kPaintAntialias | kPaintFold | kPaintLayer |
                              kPaintCaRounded | kPaintSizeFree;
    const bool plainKind = kind == kKindBox || (kind == kKindHost && autoRetainedGpu(walk, slot));
    const auto& nf = peach_paint::nodeFacts(slot);
    const auto* appearance = peach_core_scene::hasAnyControllerGlow()
        ? peach_core_scene::controllerAppearanceAt(slot) : nullptr;
    if (!plainKind || (bits & ~plainBits) ||
        (i[kFlags] & (kDisplayContents | kTransformStyle | kTransform | kVerticalScroll |
                      kPresentedBox | kStickyHeader)) ||
        d[kOpacity] != 1 || d[kZoomScale] != 0 || walk.preserveDepth ||
        (appearance && appearance->glow()) ||
        (drawsWireframe() && (bits & kPaintFill)) ||
        nf.gradientMask || nf.cssClip || nf.cssBlendIsolation ||
        nf.pixelSnapped || nf.displaced || nf.flatten ||
        (nf.canvasOutline && (drawsWireframe() || walk.swiftUIOpacity < 1)) ||
        (nf.flags & (peach_paint::kNodeTextInput | peach_paint::kNodeTextContent)) ||
        filterRecord(slot) || glassEdge(slot) || peach_glass_tint::at(slot) ||
        (!importedGlassContent.empty() && importedGlassContent.count(slot)) ||
        (!peach_glass_container::frames.empty() && peach_glass_container::container(slot)) ||
        peach_style_store::effectRecord(slot).containerUiKit ||
        androidRipple(slot) || androidSwitch(slot) ||
        peach_paint::surfaceFrameDraws(slot) ||
        (slot < static_cast<int>(inlineFragments.size()) && !inlineFragments[slot].empty()) ||
        drawsIndicatorInWalk(slot) ||
        (slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges) ||
        peach_activity_indicator::hasPaint(slot) ||
        cssPreservesDepth(slot) ||
        peach_style_store::visualVisibility(slot) != PEACH_ENUM_visibility_visible) {
        paintBoxEffects(walk, slot, parentX, parentY, txOffX, txOffY, clip, pathGen, kind);
        return;
    }
    double x, y, w, h;
    const bool area = paintedBox(walk, slot, parentX, parentY, x, y, w, h);
    if (!area && i[kFirstChild] < 0) return;
    if (area) {
        if (peach_zoom::Backdrop backdrop; peach_zoom::backdropFor(slot, w, h, backdrop)) {
            paintBoxEffects(walk, slot, parentX, parentY, txOffX, txOffY, clip, pathGen, kind);
            return;
        }
        if (boxOutsideViewport(walk, slot, x, y, w, h, txOffX, txOffY, clip)) {
            walk.unrecorded++;
            return;
        }
        addInk(walk, SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                      static_cast<float>(x + w), static_cast<float>(y + h)));
        const float* fill = floats(slot) + kFill;
        if ((bits & kPaintFill) && fill[3] > 0.001) {
            const auto cssBox = peach_style_store::cssHasCornerGeometry(slot)
                ? peach_paint::cssRoundedBox(slot, x, y, w, h) : std::nullopt;
            paintFill(walk, fill[0], fill[1], fill[2], fill[3] * walk.swiftUIOpacity, x, y, w, h, d[kRadii],
                      d[kRadii + 1], d[kRadii + 2], d[kRadii + 3], d[kFillShape],
                      (bits & kPaintAntialias) ? 1 : 0, -1, nullptr, nullptr,
                      (bits & kPaintCaRounded) ? 1 : 0, cssBox ? &*cssBox : nullptr,
                      peach_paint::nodeFacts(slot).coreAnimationLayer);
        }
        if (peach_paint::nodeFacts(slot).canvasOutline) {
            drawCanvasOutline(walk, walk.canvas, slot, x, y, w, h, d + kRadii, 1.0);
        }
    }
    [[clang::always_inline]] walkChildren(walk, slot, x - d[kScrollX], y - d[kScrollY], txOffX, txOffY, clip,
                 std::max(pathGen, d[kSelfGen]));
    if (area && !drawsWireframe()) paintTableBorders(walk, slot, x, y);
}

// the retained program owns static pictures and references live scene nodes.
// its compilation enumerates children once; playback traverses only the
// recorded drawing program and reads live native nodes at its insertion sites.

// a subtree whose ink passes its layout box (glass, a shadow, a backdrop
// sampler, or any ancestor of one) keeps no ink record; its paint extent
// bounds it instead. when that ink misses every pixel the damage clip keeps,
// the visit draws nothing the frame repaints, nor copies any backdrop
bool extentCulled(Walk& walk, int slot, double childX, double childY, double txOffX,
                  double txOffY, const Clip* clip) {
    const int flags = ints(slot)[kFlags];
    if (!walk.scissored || (flags & (kPresentedBox | kStickyHeader)) ||
        ((flags & kTransformStyle) && !(flags & kTransform)) || paintBounded(walk, slot))
        return false;
    double x, y, w, h;
    if (!paintedBox(walk, slot, childX, childY, x, y, w, h)) return false;
    const InkExtent extent = computePaintExtent(slot, 0, 0, w, h, false, true, false);
    if (!extent.known || extent.keep || extent.left > extent.right) return false;
    double m[9];
    Rect screen;
    nodeMatrix(walk, slot, x, y, m);
    if (!projectedBounds(m, x + extent.left, y + extent.top, extent.right - extent.left,
                         extent.bottom - extent.top, screen))
        return false;
    const SkRect ink = SkRect::MakeLTRB(
            static_cast<float>(screen.x - 1), static_cast<float>(screen.y - 1),
            static_cast<float>(screen.x + screen.w + 1), static_cast<float>(screen.y + screen.h + 1));
    if (damageKeeps(walk, ink.roundOut())) return false;
    walk.unrecorded++;
    armCulledHost(walk, slot, childX, childY, txOffX, txOffY, clip);
    return true;
}

// one child of the parent loop: shouldCullChild, then drawNode. a chunk of a
// replayed host skips the cull, as the composite's drawNode does
#include "source_portal.h"
#include "isolated_walk.h"

bool anchorLocalBounds(int slot, Rect& out) {
    int visited = 0;
    double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
    auto walkBounds = [&](auto& self, int current, int depth, double ox, double oy) -> bool {
        if (depth > 4 || ++visited > 16) return false;
        const int32_t* ci = ints(current);
        const int cf = ci[kFlags];
        if (cf & (kPresentedBox | kPortalView | kDisplayContents | kStickyHeader))
            return false;
        const double* cd = doubles(current);
        if (cd[kOpacity] <= 0 || cd[kStickyHidden] != 0) return true;
        const double cx = ox + cd[kX], cy = oy + cd[kY];
        const double cw = cd[kWidth], ch = cd[kHeight];
        if (cf & (kTransform | kTransformStyle)) {
            double cLeft = 0, cTop = 0, cRight = cw > 0 ? cw : 0, cBottom = ch > 0 ? ch : 0;
            bool hasChild = cw > 0 && ch > 0;
            if (!hasChild) {
                cLeft = INFINITY; cTop = INFINITY; cRight = -INFINITY; cBottom = -INFINITY;
            }
            auto subBounds = [&](auto& subSelf, int node, int d, double sx, double sy) -> bool {
                if (d > 4 || ++visited > 16) return false;
                const int32_t* ni = ints(node);
                const int nf = ni[kFlags];
                if (nf & (kPresentedBox | kPortalView | kDisplayContents | kTransformStyle |
                          kTransform | kStickyHeader))
                    return false;
                const double* nd = doubles(node);
                if (nd[kOpacity] <= 0 || nd[kStickyHidden] != 0) return true;
                const double nx = sx + nd[kX], ny = sy + nd[kY];
                const double nw = nd[kWidth], nh = nd[kHeight];
                if (nw > 0 && nh > 0) {
                    cLeft = std::min(cLeft, nx);
                    cTop = std::min(cTop, ny);
                    cRight = std::max(cRight, nx + nw);
                    cBottom = std::max(cBottom, ny + nh);
                    hasChild = true;
                }
                for (int k = ni[kFirstChild]; k >= 0; k = ints(k)[kNextSibling]) {
                    if (!subSelf(subSelf, k, d + 1, nx - nd[kScrollX], ny - nd[kScrollY]))
                        return false;
                }
                return true;
            };
            for (int k = ci[kFirstChild]; k >= 0; k = ints(k)[kNextSibling]) {
                if (!subBounds(subBounds, k, depth + 1, -cd[kScrollX], -cd[kScrollY]))
                    return false;
            }
            if (!hasChild) return true;
            double m[9];
            peach_scene::paintMatrix(current, cx, cy, m);
            Rect box;
            if (!projectedBounds(m, cx + cLeft, cy + cTop, cRight - cLeft, cBottom - cTop, box))
                return false;
            left = std::min(left, box.x);
            top = std::min(top, box.y);
            right = std::max(right, box.x + box.w);
            bottom = std::max(bottom, box.y + box.h);
            return true;
        }
        if (cw > 0 && ch > 0) {
            left = std::min(left, cx);
            top = std::min(top, cy);
            right = std::max(right, cx + cw);
            bottom = std::max(bottom, cy + ch);
        }
        for (int k = ci[kFirstChild]; k >= 0; k = ints(k)[kNextSibling]) {
            if (!self(self, k, depth + 1, cx - cd[kScrollX], cy - cd[kScrollY])) return false;
        }
        return true;
    };
    const double* d = doubles(slot);
    if (d[kWidth] > 0 && d[kHeight] > 0) {
        left = 0; top = 0; right = d[kWidth]; bottom = d[kHeight];
    }
    for (int k = ints(slot)[kFirstChild]; k >= 0; k = ints(k)[kNextSibling]) {
        if (!walkBounds(walkBounds, k, 1, -d[kScrollX], -d[kScrollY])) return false;
    }
    if (!(right > left && bottom > top) || !std::isfinite(left) || !std::isfinite(right))
        return false;
    out = {left, top, right - left, bottom - top};
    return true;
}

void visit(Walk& walk, int slot, double childX, double childY, double txOffX, double txOffY,
           const Clip* clip, double pathGen, bool chunk) {
#if defined(__APPLE__)
    if (const auto* capture = peach_paint::cssBackdropCapture; capture && (capture->image || capture->failed)) return;
#endif
    if (walk.excludedSlots && slot != walk.root &&
        std::binary_search(walk.excludedSlots->begin(), walk.excludedSlots->end(), slot)) return;
    if (ints(slot)[kTextRole] == kTextFragment) return;
    if (drawsWireframe() && (peach_paint::policyTrue(peach_paint::policyStyle(slot, "_wireframeHidden")) ||
        (peach_wireframe::state().wallpaperHidden &&
         peach_paint::policyTrue(peach_paint::policyStyle(slot, "_wireframeWallpaper"))))) return;
    if (walkTrace) walkTrace->visits++;
    const bool sole = walk.soleChild;
    walk.soleChild = false;
#if defined(__EMSCRIPTEN__)
    if (emscripten_stack_get_current() <
        reinterpret_cast<uintptr_t>(&__stack_low) + kWalkStackReserve)
        peach_walk_stack_exhausted(slot);
#endif
    if (walk.excluded && std::binary_search(walk.excluded->begin(), walk.excluded->end(),
                                            ints(slot)[kTag])) {
        walk.unrecorded++;
        return;
    }
    if (ints(slot)[kFlags] & kPortalView) {
        walk.flatDep = true;
        if (slot != walk.root && slot != walk.hosted) return;
    }
    const bool prewarm = (walk.flags & kWalkPrewarm) != 0;
    if (prewarm) {
        if (prewarmStopped) return;
        if (prewarmPass && slot < static_cast<int>(prewarmDone.size()) &&
            prewarmDone[slot].pass == prewarmPass && prewarmDone[slot].tag == ints(slot)[kTag])
            return;
        if (prewarmSlice.resumable && prewarmOutOfBudget(false)) return;
        // its scratch canvas places nothing a frame's ink records may keep
        walk.unrecorded++;
        if (prewarmSlice.reachX > 0 || prewarmSlice.reachY > 0) clip = nullptr;
    } else if (walk.canvas->isClipEmpty()) {
        walk.unrecorded++;
        return;
    }
    const SchemePin pin(walk, peach_style_store::visualInterfaceStyle(slot));
#ifndef PEACH_CORE_ABI
    const auto rowMotion = peach::scene_list::presentation(slot);
    const bool listMoving = rowMotion.offset != 0 || rowMotion.opacity != 1 || rowMotion.clipping;
#else
    constexpr bool listMoving = false;
#endif
    if (scrollRaster) scrollVisit(walk, slot, childX, childY);
    if (tableRaster && !walk.retaining && !listMoving &&
        tableVisit(walk, slot, childX, childY, txOffX, txOffY, clip, pathGen, chunk))
        return;
    if (const auto& facts = peach_paint::nodeFacts(slot); !walk.retaining &&
        (facts.canvasOutline || facts.noteScale == peach_paint::CanvasNoteScale::anchor)) {
        // a host chunk replays under later camera scales, and these read the scale
        if (const auto outer = peach_recorded::canvases.find(walk.canvas);
            outer != peach_recorded::canvases.end()) {
            outer->second.live = true;
            const auto drawable = makeLiveRetainedDraw(
                    walk, slot, childX, childY, txOffX, txOffY, pathGen);
            walk.canvas->drawDrawable(drawable.get());
            return;
        }
    }
    if (walk.retaining) {
        // a stale node classifies now. left live, a fresh subtree would nest
        // one playback of the parent's program per level of its depth
        if (!classificationCurrent(walk, slot, pathGen)) classifyNative(walk, slot, pathGen);
        if (!listMoving && retainedStatic(walk, slot, pathGen)) {
            retainedSite(slot, false);
            // an only child, skip node, simple static leaf, or any descendant of
            // a small purely-static retained subtree records inside its parent's
            // program instead of nesting a per-node SkPicture + RetainedDraw
            const int slotKind = ints(slot)[kPaintKind];
            if (walkInStaticSubtree || sole || slotKind == kKindSkip ||
                (slotKind != kKindHost && slotKind != kKindImage && ints(slot)[kFirstChild] < 0)) {
                walk.retainedStatic++;
                if (slotKind == kKindText || peach_text_input::ownsString(slot))
                    walk.retainedHasText = true;
                if (slotKind != kKindSkip)
                    paintBox(walk, slot, childX, childY, txOffX, txOffY, nullptr, pathGen, slotKind);
                return;
            }
            const auto record = retainPaint(walk, slot, childX, childY, txOffX, txOffY, pathGen);
            // motion reuses a moved record at its new origin; the compiling
            // program then records exact coordinates again once motion settles
            const double dx = childX - record->key[7];
            const double dy = childY - record->key[8];
            const double dtx = txOffX - record->key[9];
            const double dty = txOffY - record->key[10];
            const bool shifted = dx != 0 || dy != 0;
            const auto integerShift = [&](double delta) {
                if (delta == 0) return true;
                if (!(walk.dpr > 0)) return false;
                const double px = delta * walk.dpr;
                return std::isfinite(px) && std::abs(px - std::round(px)) <= 1e-6;
            };
            const bool subpixelShift =
                    shifted && (record->viewport || !integerShift(dx) || !integerShift(dy));
            if (subpixelShift || record->moved) {
                walk.retainedMoved = true;
                const SkRect& moved = shifted ? record->bounds : record->movedBounds;
                walk.retainedMovedBounds.join(
                        walk.canvas->getTotalMatrix().mapRect(moved.makeOffset(dx, dy)));
            }
            if (record->viewport) walk.retainedViewport = true;
            if (record->hasText) walk.retainedHasText = true;
            if (record->live) {
                walk.retainedLive += record->live;
                const auto drawable = makeRetainedDraw(record, true, dx, dy, dtx, dty);
                walk.canvas->drawDrawable(drawable.get());
            } else {
                // closed pictures collapse whole static subtrees into one image
                // at motion time, rather than replaying their individual draws.
                walk.retainedStatic += record->nodes;
                for (int image : record->images) {
                    paintedImages.push_back(image);
                }
                if (record->picture) {
                    const auto drawable = makeRetainedDraw(record, false, dx, dy, dtx, dty);
                    walk.canvas->drawDrawable(drawable.get());
                }
            }
        } else {
            retainedSite(slot, true);
            walk.retainedLive++;
            const auto drawable = makeLiveRetainedDraw(
                    walk, slot, childX, childY, txOffX, txOffY, pathGen);
            walk.canvas->drawDrawable(drawable.get());
        }
        return;
    }
    SkAutoCanvasRestore restoreProjection(walk.canvas, false);
    if (peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor) {
        const auto& caption = peach_paint::canvasProps(slot);
        if (caption.minZoom > 0 || caption.labelWidth >= 0) {
            const double camScale = walkCameraScale(walk, slot);
            const double opacity = caption.anchorOpacity(camScale);
            if (opacity <= 0) {
                walk.unrecorded++;
                return;
            }
            // bound the anchor's fade layer to its projected box and skip offscreen captions
            // before allocating an offscreen saveLayer target
            SkRect layerBounds;
            bool hasBounds = false;
            const double* d = doubles(slot);
            const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
            const double nodeW = d[presented ? kPresentedWidth : kWidth];
            const double nodeH = d[presented ? kPresentedHeight : kHeight];
            if (nodeW > 0 && nodeH > 0 && camScale > 0) {
                const double nodeX = childX + d[presented ? kPresentedX : kX];
                const double nodeY = childY + d[presented ? kPresentedY : kY];
                double m[9];
                peach_scene::paintMatrix(slot, nodeX, nodeY, m);
                Rect box;
                if (projectedBounds(m, nodeX, nodeY, nodeW, nodeH, box)) {
                    const double scale = caption.anchorScale(camScale);
                    const double pad = 16.0 / std::max(0.01, scale);
                    layerBounds = SkRect::MakeXYWH(
                            static_cast<float>(box.x - pad), static_cast<float>(box.y - pad),
                            static_cast<float>(box.w + 2 * pad),
                            static_cast<float>(box.h + 2 * pad));
                    hasBounds = layerBounds.isFinite() && !layerBounds.isEmpty();
                }
            }
            if (hasBounds && !scrollRaster && !walk.collect &&
                !(walk.flags & (kWalkPrewarm | kWalkRecording | kWalkNoViewportCull)) &&
                walk.canvas->quickReject(layerBounds)) {
                walk.unrecorded++;
                armCulledHost(walk, slot, childX, childY, txOffX, txOffY, clip);
                return;
            }
            if (opacity < 1) {
                walk.canvas->saveLayerAlphaf(hasBounds ? &layerBounds : nullptr,
                                             static_cast<float>(opacity));
            }
        } else if (!scrollRaster && !walk.collect &&
                   !(walk.flags & (kWalkPrewarm | kWalkRecording | kWalkNoViewportCull)) &&
                   !(ints(slot)[kFlags] & kPresentedBox)) {
            const double camScale = walkCameraScale(walk, slot);
            Rect local;
            if (camScale > 0 && anchorLocalBounds(slot, local)) {
                const double* d = doubles(slot);
                const double nodeX = childX + d[kX], nodeY = childY + d[kY];
                const double inv = 1.0 / caption.anchorScale(camScale);
                double m[9];
                peach_scene::paintMatrix(slot, nodeX, nodeY, m);
                Rect box;
                if (projectedBounds(m, nodeX + local.x * inv, nodeY + local.y * inv,
                                    local.w * inv, local.h * inv, box)) {
                    const double pad = 24.0 / std::max(0.01, camScale);
                    const SkRect layerBounds = SkRect::MakeXYWH(
                            static_cast<float>(box.x - pad), static_cast<float>(box.y - pad),
                            static_cast<float>(box.w + 2 * pad),
                            static_cast<float>(box.h + 2 * pad));
                    if (layerBounds.isFinite() && !layerBounds.isEmpty() &&
                        walk.canvas->quickReject(layerBounds)) {
                        walk.unrecorded++;
                        armCulledHost(walk, slot, childX, childY, txOffX, txOffY, clip);
                        return;
                    }
                }
            }
        }
    }
#ifndef PEACH_CORE_ABI
    if (listMoving) {
        (rowMotion.horizontal ? childX : childY) += rowMotion.offset;
        if (rowMotion.clipping) {
            walk.canvas->save();
            double x, y, w, h;
            paintedBox(walk, slot, childX, childY, x, y, w, h);
            const bool horizontal = rowMotion.horizontal;
            const auto [visible, fade] = peach::list::revealEdge(horizontal ? w : h, rowMotion);
            const auto rect = SkRect::MakeXYWH(x, y, horizontal ? visible : w, horizontal ? h : visible);
            walk.canvas->clipRect(rect);
            if (fade > 0.5 && !rect.isEmpty()) {
                const SkColor4f colors[]{{0, 0, 0, 1}, {0, 0, 0, 0}};
                const SkGradient gradient({{colors, 2}, {}, SkTileMode::kClamp, nullptr}, {});
                const SkPoint edge[]{
                    {SkDoubleToScalar(horizontal ? rect.right() - fade : x),
                     SkDoubleToScalar(horizontal ? y : rect.bottom() - fade)},
                    {horizontal ? rect.right() : rect.left(), horizontal ? rect.top() : rect.bottom()}};
                walk.canvas->clipShader(SkShaders::LinearGradient(edge, gradient, nullptr));
            }
        }
        if (rowMotion.opacity < 1) walk.canvas->saveLayerAlphaf(nullptr, rowMotion.opacity);
        walk.unrecorded++;
    }
#endif
    // an isolated root's ancestor clips belong to the composite that places it
    if (const auto projection = peach_paint::cssPaintProjection(slot);
        projection.host >= 0 && slot != walk.flattened) {
        struct ProjectedClips {
            SkCanvas* canvas;
            double x, y;
            bool saved = false;
        } clips{walk.canvas, childX, childY};
        peach_paint::projectedPlacement(slot, projection, +[](void* context, int at, double x, double y) {
            auto& clips = *static_cast<ProjectedClips*>(context);
            if (!clips.saved) {
                clips.canvas->save();
                clips.saved = true;
            }
            const double* d = doubles(at);
            const double* radii = d + kRadii;
            const auto* i = ints(at);
            const auto widths = overflowClipInsets(at, d + kBorderWidths, i[kPaintBits] & kPaintClipBorderBox);
            clipOverflowBox(clips.canvas, at, clips.x + x, clips.y + y, d[kWidth], d[kHeight],
                            radii, d[kShape], widths.data(), i[kOverflowClipAxis]);
        }, &clips);
    }
    if (sourceProjectionCanvas && !drawingSourceProjections &&
        !(walk.flags & kWalkRecording) && (ints(slot)[kFlags] & kSourceLayerProjection)) {
        if (scrollAbort(kStripAbortProjection, true)) return;
        // capture the matrix while the real ancestors are on the canvas. only
        // their alpha follows the source into the destination, never their clip.
        double opacity = 1;
        for (int parent = ints(slot)[kParent]; parent >= 0; parent = ints(parent)[kParent])
            opacity *= doubles(parent)[kOpacity];
        sourceProjections.push_back({walk, slot, childX, childY, txOffX, txOffY,
                                     pathGen, opacity, walk.canvas->getTotalMatrix(),
                                     walk.damage ? *walk.damage : Clip{0, 0, 0, 0}});
        walk.unrecorded++;
        return;
    }
    if (!classificationCurrent(walk, slot, pathGen)) classifyNative(walk, slot, pathGen);
    const int kind = ints(slot)[kPaintKind];
    const bool depth = walk.preserveDepth || cssPreservesDepth(slot);
    if (depth) walk.unrecorded++;
    if (!listMoving && !depth && !chunk && extentCulled(walk, slot, childX, childY, txOffX, txOffY, clip)) return;
    if (kind != kKindSkip && mirrorChildren(slot)) {
        if (!sourcePortalDraws(walk, slot)) {
            walk.unrecorded++;
            return;
        }
    }

    const bool counting = (walk.flags & kWalkCullCounts) != 0;
    if (counting) cullCounts[0]++;
    bool largeClippedContainer = false;
    // read after the callbacks: javascript can move the table
    if (!depth && clip && !chunk) {
        extentPaintFloor = walk.floor;
        const PaintExtent extent = subtreePaintExtent(slot, walk.layoutVersion, walk.android, NAN);
        const double* d = doubles(slot);
        const int nodeFlags = ints(slot)[kFlags];
        const bool presented = (nodeFlags & kPresentedBox) != 0;
        const bool bounded = d[kBounded] == 1;
        const double x = childX + d[presented ? kPresentedX : kX] + txOffX;
        const double y = childY + d[presented ? kPresentedY : kY] + txOffY;
        const bool axisAlignedCull = !hasViewportCullTransform(slot, nodeFlags);
        if (extent.finite) {
            if (axisAlignedCull && (bounded || !presented)) {
                const double cx = bounded ? x : x + extent.left;
                const double cy = bounded ? y : y + extent.top;
                const double cw = bounded ? d[presented ? kPresentedWidth : kWidth]
                                          : extent.right - extent.left;
                const double ch = bounded ? d[presented ? kPresentedHeight : kHeight]
                                          : extent.bottom - extent.top;
                if (outsideClip(cx, cy, cw, ch, *clip)) {
                    if (counting) cullCounts[1]++;
                    walk.unrecorded++;
                    armCulledHost(walk, slot, childX, childY, txOffX, txOffY, clip);
                    return;
                }
            } else if (bounded && (nodeFlags & kTransform) && !presented) {
                // the projected quad's bounds. a presented box sizes its matrix to
                // another box, and a quad across the perspective horizon has no
                // finite bound: both keep the child
                double m[9];
                Rect screen;
                paintMatrix(slot, x, y, m);
                if (projectedBounds(m, x, y, d[kWidth], d[kHeight], screen) &&
                    outsideClip(screen.x, screen.y, screen.w, screen.h, *clip)) {
                    if (counting) cullCounts[1]++;
                    walk.unrecorded++;
                    armCulledHost(walk, slot, childX, childY, txOffX, txOffY, clip);
                    return;
                }
            }
        }
        // do not compile a tall/wide clipped container into an unclipped retained
        // program (which disables viewport culling for all off-screen children)
        if (axisAlignedCull && ints(slot)[kFirstChild] >= 0 &&
            !(walk.flags & kWalkNoViewportCull)) {
            const bool useExtent = extent.finite && !bounded && !presented;
            const double bx = useExtent ? x + extent.left : x;
            const double by = useExtent ? y + extent.top : y;
            const double bw = useExtent ? extent.right - extent.left
                                        : d[presented ? kPresentedWidth : kWidth];
            const double bh = useExtent ? extent.bottom - extent.top
                                        : d[presented ? kPresentedHeight : kHeight];
            const double clipW = clip->right - clip->left;
            const double clipH = clip->bottom - clip->top;
            const double outY =
                    std::max(0.0, clip->top - by) + std::max(0.0, by + bh - clip->bottom);
            const double outX =
                    std::max(0.0, clip->left - bx) + std::max(0.0, bx + bw - clip->right);
            if ((std::isfinite(clipH) && clipH > 0 && outY > clipH * 0.5) ||
                (std::isfinite(clipW) && clipW > 0 && outX > clipW * 0.5)) {
                largeClippedContainer = true;
            }
        }
    }

    if (kind != kKindSkip && !listMoving && !depth && (walk.flags & kWalkGpuBacked) &&
        !(walk.flags & (kWalkRecording | kWalkNoReplay | kWalkLiveHosts)) &&
        (kind == kKindHost || kind == kKindImage || ints(slot)[kFirstChild] >= 0) &&
        retainedStatic(walk, slot, pathGen)) {
        const auto record = largeClippedContainer
                ? findDirectRetained(walk, slot, childX, childY, txOffX, txOffY, pathGen)
                : retainPaint(walk, slot, childX, childY, txOffX, txOffY, pathGen);
        if (record) {
            drawRetained(walk, walk.canvas, *record, true,
                         childX - record->key[7], childY - record->key[8],
                         txOffX - record->key[9], txOffY - record->key[10]);
            return;
        }
    }

    // a sticky header pins to a scroll view outside its subtree, and a
    // presented box paints another box than its lanes' generations follow
    const int flags = ints(slot)[kFlags];
    if (flags & (kStickyHeader | kPresentedBox)) walk.unrecorded++;

    // the ink record: a bounded subtree whose recorded ink misses the damage
    // scissor draws nothing the clip keeps, so it is culled whole; one that
    // draws is recorded again whenever its record no longer holds
    double x, y, w, h;
    paintedBox(walk, slot, childX, childY, x, y, w, h);
    const InkRecord* record = depth || listMoving ? nullptr : inkRecord(walk, slot, pathGen);
    double m[9];
    SkRect recorded = SkRect::MakeEmpty();
    if (record && (walk.collect || walk.scissored)) {
        nodeMatrix(walk, slot, x, y, m);
        if (!recordedBounds(*record, m, x, y, recorded)) record = nullptr;
    }
    if (record && walk.scissored && !(flags & kPresentedBox) &&
        ((flags & kTransform) || !(flags & kTransformStyle)) &&
        !damageKeeps(walk, recorded.roundOut()) && paintBounded(walk, slot)) {
        if (walk.collect) walk.ink.join(recorded);
        return;
    }
    const bool collect = walk.collect;
    const SkRect ink = walk.ink;
    const int unrecorded = walk.unrecorded;
    walk.collect = !record;
    walk.ink.setEmpty();

    walk.drawn++;
    const int unfinished = prewarmUnfinished;
    // a promoted container skips its parent backing, but its own backing still needs the children.
    const bool prepareLayer = prewarm && (walk.flags & kWalkLiveHosts) && kind == kKindSkip &&
            ints(slot)[kFirstChild] >= 0 && peach_paint::paintNodeSkips(slot) == 2;
    if (kind != kKindSkip || prepareLayer)
        [[clang::always_inline]] paintBox(walk, slot, childX, childY, txOffX, txOffY, clip, pathGen,
                                          prepareLayer ? kKindBox : kind);
    if (prewarm && prewarmPass && !prewarmStopped && prewarmUnfinished == unfinished) {
        if (slot >= static_cast<int>(prewarmDone.size())) prewarmDone.resize(slot + 1);
        prewarmDone[slot] = {ints(slot)[kTag], prewarmPass};
        prewarmSlice.completedNodes++;
        // a live-hosts prewarm finished this subtree inside the slice, so its
        // retained program compiles now over children it already compiled, as
        // the frame's own walk will look it up
        const int prewarmFlags = walk.flags;
        const int frameFlags = prewarmFlags & ~(kWalkPrewarm | kWalkLiveHosts | kWalkNoReplay |
                kWalkNoGlassReplay | kWalkPrewarmContext | kWalkHostPrewarm);
        if ((prewarmFlags & kWalkLiveHosts) && kind != kKindSkip && !listMoving && !depth &&
            !largeClippedContainer && (frameFlags & kWalkGpuBacked) &&
            !(frameFlags & kWalkRecording) &&
            (kind == kKindHost || kind == kKindImage || ints(slot)[kFirstChild] >= 0) &&
            retainedStatic(walk, slot, pathGen)) {
            walk.flags = frameFlags;
            retainPaint(walk, slot, childX, childY, txOffX, txOffY, pathGen);
            walk.flags = prewarmFlags;
        }
    }

    const SkRect drew = record ? recorded : walk.ink;
    if (!listMoving && !depth && !record && walk.unrecorded == unrecorded && paintBounded(walk, slot)) {
        nodeMatrix(walk, slot, x, y, m);
        writeInkRecord(walk, slot, pathGen, m, x, y);
    }
    walk.collect = collect;
    walk.ink = ink;
    if (collect) walk.ink.join(drew);
}

// pictureOutsideDamageClip under the walk's damage clip
bool outsideDamage(const Walk& walk, const SkMatrix& m, double x, double y,
                   const double* bounds) {
    double v[9];
    for (int i = 0; i < 9; i++) v[i] = m.get(i);
    return peach_damage::pictureOutside(walk.damage, v, walk.dpr, x, y, bounds);
}

// a moving picture chunk from its backing image at the box origin, as core
// animation keeps a layer's backing store while its transform animates: the
// picture rastered once at the device scale on the device pixel grid and
// sampled under every later transform with linear filtering, whatever scale
// the motion passes through, and rastered again when the device scale changes.
// a host layer's chunks and a retained record's picture draw this way. a chunk
// without finite bounds, an image past the side or byte limits, or a canvas
// that makes no surface draws the picture
bool backingDraw(Walk& walk, int slot, const sk_sp<SkPicture>& picture, const SkRect& localBounds,
                 double x, double y) {
    if (walk.viewRight > 0 && walk.viewBottom > 0 && localBounds.isFinite() &&
        !localBounds.isEmpty() &&
        static_cast<double>(localBounds.width()) * localBounds.height() >
                peach_paint::kMaxSingleBackingScreens * walk.viewRight * walk.viewBottom)
        return false;
    bool rastered = false;
    const Backing* backing = backings.raster(walk.canvas, picture, localBounds, walk.dpr,
                                            hosts.params.maxSidePx, motionMaxBytes, walk.frameMs, rastered);
    if (!backing) return false;
    if (rastered && walk.retainedStats) {
        walk.retainedStats[6]++;
        walk.retainedStats[7] += backing->bytes;
    }
    const SkRect& bounds = backing->bounds;
    walk.canvas->save();
    walk.canvas->translate(static_cast<float>(x), static_cast<float>(y));
    peach_replay::observe(walk.canvas, -1, "motion-cache", backing->image, bounds,
                         backing->dpr, walk.dpr);
    walk.canvas->drawImageRect(backing->image, bounds, SkSamplingOptions(SkFilterMode::kLinear));
    walk.canvas->restore();
    noteMotion(walk.canvas, walk.damageId, walk.dpr, x + bounds.left(), y + bounds.top(),
               bounds.width(), bounds.height());
    const bool motionChanged = backings.setMotion(walk.canvas, picture, walk.dpr, true);
    if (rastered || motionChanged) peach_backdrop::bumpSubtreeDataGen(slot);
    return true;
}

// a host's layer on the canvas under its transform, opacity and clip: each
// picture and raster skipped outside the damage clip, and each child visited
// uncull, as the composite's drawNode draws it
void replay(Walk& walk, int slot, double x, double y, double childX, double childY,
            double txOffX, double txOffY, const Clip* clip, double pathGen, bool linearMoved) {
    const SkMatrix composite = walk.canvas->getTotalMatrix();
    auto held = layers.hold(slot);
    if (!held) return;
    Layer& layer = *held;
    if (layer.external && scrollAbort(kStripAbortExternal)) return;
    if (auto* host = hosts.find(layer.host)) publishLayerHost(walk, *host);
    peach_replay::Scope observation(walk.frameMs, slot, !walk.retaining && !(walk.flags & kWalkRecording));
    const bool appMotion = (walk.flags & kWalkAppMotion) && !(walk.flags & kWalkRecording);
    if (!appMotion && !(walk.flags & kWalkRecording) && !scrollRaster) {
        for (const auto& chunk : layer.chunks)
            if (backings.setMotion(walk.canvas, chunk.picture, walk.dpr, false))
                peach_backdrop::bumpSubtreeDataGen(slot);
    }
    const bool useMotion =
            appMotion && !scrollRaster && !layer.external && !composite.hasPerspective();
    const SkMatrix placed = SkMatrix(composite).preTranslate(static_cast<float>(x), static_cast<float>(y));
    const bool translated = layer.hasComposite && layer.lastComposite != placed;
    layer.lastComposite = placed;
    layer.hasComposite = true;
    layer.composite(
            walk.canvas, x, y,
            [&](const double* bounds) { return outsideDamage(walk, composite, x, y, bounds); },
            [&](int child) {
                double entryX = childX;
                double entryY = childY;
                double entryPathGen = pathGen;
                entryOrigin(slot, child, entryX, entryY, entryPathGen);
                visit(walk, child, entryX, entryY, txOffX, txOffY, clip, entryPathGen, true);
            },
            [&](size_t, const peach_layer::Chunk& chunk) {
                // another view's motion must not change a stationary picture's coverage
                if (!useMotion || !chunk.picture || chunk.program) return false;
                if (!linearMoved && !translated && !backingInMotion(walk, chunk.picture)) return false;
                const double* b = chunk.bounds;
                return backingDraw(walk, slot, chunk.picture, SkRect::MakeLTRB(b[0], b[1], b[2], b[3]), x, y);
            });
    if (layer.live) paintedImages.push_back(~slot);
}

// append the parent's children to `order` in paint order. a stacking host
// orders its children among the members fabric hoists into it through
// flattened views (view-flattening.ts setMember); a hoisted member paints
// there and never under its own parent

// hit testing keeps a reference to the order while descendants can grow the index
std::vector<std::unique_ptr<RetainedChildOrder>> retainedChildOrders;

const std::vector<int32_t>& resolveChildOrder(int parent) {
    static const std::vector<int32_t> kEmptyChildren;
    const int32_t* i = ints(parent);
    const int orderFlags = i[kFlags] & kHoistHost;
    if (i[kFirstChild] < 0 && !orderFlags) {
        if (static_cast<size_t>(parent) < retainedChildOrders.size())
            retainedChildOrders[parent].reset();
        return kEmptyChildren;
    }
    if (static_cast<size_t>(parent) >= retainedChildOrders.size())
        retainedChildOrders.resize(static_cast<size_t>(parent) + 1);
    auto& retained = retainedChildOrders[parent];
    if (!retained) retained = std::make_unique<RetainedChildOrder>();
    RetainedChildOrder& record = *retained;
    const uint64_t revision = parent < static_cast<int>(retainedOrderRevisions.size())
                                      ? retainedOrderRevisions[parent] : 0;
    bool changed = false;
    if (record.tag != i[kTag] || record.revision != revision || record.flags != orderFlags) {
        if (retainedWalk && retainedWalk->retainedStats) retainedWalk->retainedStats[0]++;
        record.tag = i[kTag];
        record.revision = revision;
        record.flags = orderFlags;
        record.children.clear();
        for (int child = i[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            if (ints(child)[kTextRole] != kTextFragment && !(ints(child)[kFlags] & kHoisted))
                record.children.push_back(child);
        }
        if (i[kFlags] & kHoistHost) {
            peach_paint::appendHoistedMembers(parent, record.children);
            // fabric breaks z ties by tree preorder, including a hoisted
            // member's path through flattened ancestors. establish that
            // source order once so native z samples can restore later ties.
            // slots are dense. a pass stamp lets each sibling list be indexed
            // once without clearing the whole scene or trusting recycled slots.
            struct Rank { uint64_t pass; int32_t index; };
            static thread_local std::vector<Rank> ranks;
            static thread_local uint64_t pass = 0;
            ++pass;
            const auto siblingIndex = [](int ancestor, int child) {
                if (ancestor < 0) return 0;
                if (size_t(child) < ranks.size() && ranks[child].pass == pass) return ranks[child].index;
                int index = 0;
                for (int sibling = ints(ancestor)[kFirstChild]; sibling >= 0; sibling = ints(sibling)[kNextSibling]) {
                    if (size_t(sibling) >= ranks.size()) ranks.resize(size_t(sibling) + 1);
                    ranks[sibling] = {pass, index++};
                }
                return size_t(child) < ranks.size() && ranks[child].pass == pass ? ranks[child].index : index;
            };
            struct Path { int32_t child; std::vector<std::pair<int32_t, int32_t>> key; };
            std::vector<Path> paths;
            paths.reserve(record.children.size());
            for (int child : record.children) {
                auto& path = paths.emplace_back(Path{child, {}}).key;
                for (int at = child; at >= 0 && at != parent; at = ints(at)[kParent]) {
                    const int ancestor = ints(at)[kParent];
                    const int flexOrder = peach_layout::isCssFlexContainer(ancestor) ? peach_layout::flexItemOrder(at) : 0;
                    path.emplace_back(flexOrder, siblingIndex(ancestor, at));
                }
                std::reverse(path.begin(), path.end());
            }
            std::stable_sort(paths.begin(), paths.end(), [](const Path& a, const Path& b) { return a.key < b.key; });
            for (size_t n = 0; n < paths.size(); ++n) record.children[n] = paths[n].child;
        }
        // preserve mount order for stable ties, including hoisted members.
        record.dynamic.clear();
        for (int child : record.children) {
            if ((ints(child)[kFlags] & kZDynamic) || peach_animation::drivesSlot(child))
                record.dynamic.push_back(child);
        }
        record.z.assign(record.dynamic.size(), NAN);
        changed = true;
    }
    for (size_t index = 0; index < record.dynamic.size(); index++) {
        const double z = doubles(record.dynamic[index])[kZIndex];
        if (record.z[index] != z) changed = true;
        record.z[index] = z;
    }
    if (changed) {
        record.sorted = record.children;
        const bool flex = peach_layout::isCssFlexContainer(parent);
        const auto less = [flex](int32_t a, int32_t b) {
            return peach_paint::childPaintOrderLess(a, doubles(a), b, doubles(b), flex);
        };
        if (!std::ranges::is_sorted(record.sorted, less))
            std::stable_sort(record.sorted.begin(), record.sorted.end(), less);
    }
    return record.sorted;
}

void orderChildren(int parent) {
    const int32_t* pi = ints(parent);
    if (!(pi[kFlags] & kHoistHost) && !peach_layout::isCssFlexContainer(parent)) {
        const size_t base = order.size();
        bool fast = true;
        bool seenAbove = false;
        for (int child = pi[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            const int32_t* ci = ints(child);
            if (ci[kTextRole] == kTextFragment || (ci[kFlags] & kHoisted)) continue;
            const double* cd = doubles(child);
            if (cd[kZIndex] != 0) {
                fast = false;
                break;
            }
            const bool above = peach_paint::paintsAboveInFlow(child, cd[kOpacity]);
            if (seenAbove && !above) {
                fast = false;
                break;
            }
            seenAbove |= above;
            order.push_back(child);
        }
        if (fast) return;
        order.resize(base);
    }
    const auto& children = resolveChildOrder(parent);
    order.insert(order.end(), children.begin(), children.end());
}

// whether the child's own fill paints its whole box opaque at source-over
bool opaqueFill(const Walk& walk, int slot, double pathGen) {
    if (walk.pathAlpha != 1) return false;
    const int32_t* i = ints(slot);
    const int kind = i[kPaintKind];
    if ((kind != kKindBox && kind != kKindHost) || !classificationCurrent(walk, slot, pathGen))
        return false;
    if (i[kFlags] & (kPortalView | kSourceLayerProjection)) return false;
    const int bits = i[kPaintBits];
    if (!(bits & kPaintFill) ||
        (bits & (kPaintGlass | kPaintGradient | kPaintMaterial | kPaintBlendLayer |
                 kPaintFillBlend | kPaintMixBlend | kPaintBorderClipsContent)))
        return false;
    const double* d = doubles(slot);
    if (floats(slot)[kFill + 3] != 1 || d[kOpacity] != 1 || filterRecord(slot) ||
        peach_paint::nodeFacts(slot).gradientMask || peach_paint::nodeFacts(slot).cssClip) return false;
    if (d[kRadii] != 0 || d[kRadii + 1] != 0 || d[kRadii + 2] != 0 || d[kRadii + 3] != 0 ||
        peach_style_store::cssHasCornerGeometry(slot))
        return false;
    return slot >= static_cast<int>(inks.size()) || inks[slot].glass < 0;
}

// whether the child's opaque fill is at least the viewport's size, as a
// fill that covers a frame's whole clip usually is. only an opaque fill's
// answer turns on the viewport, so only it ties the program to one
bool viewportFill(Walk& walk, int slot, double pathGen) {
    if (!opaqueFill(walk, slot, pathGen)) return false;
    walk.retainedViewport = true;
    const double* d = doubles(slot);
    return d[kWidth] >= walk.viewRight && d[kHeight] >= walk.viewBottom;
}

// whether the child's opaque fill covers every pixel of the canvas clip, so
// no earlier sibling's draw survives it
bool coversClip(Walk& walk, int slot, double x, double y, double pathGen) {
    if (!opaqueFill(walk, slot, pathGen)) return false;
    double w, h;
    if (!paintedBox(walk, slot, x, y, x, y, w, h)) return false;
    double m[9];
    nodeMatrix(walk, slot, x, y, m);
    if (m[1] != 0 || m[3] != 0 || m[6] != 0 || m[7] != 0 || m[8] != 1 || !(m[0] > 0) ||
        !(m[4] > 0))
        return false;
    const SkRect box = SkRect::MakeLTRB(static_cast<float>(m[0] * x + m[2]),
                                        static_cast<float>(m[4] * y + m[5]),
                                        static_cast<float>(m[0] * (x + w) + m[2]),
                                        static_cast<float>(m[4] * (y + h) + m[5]));
    const SkIRect device = walk.canvas->getDeviceClipBounds();
    return !device.isEmpty() && box.contains(SkRect::Make(device));
}

// whether a subtree holds a source the source projection captures where the
// walk reaches it, which an occluded draw still has to visit
bool holdsProjection(int slot) {
    if (ints(slot)[kFlags] & kSourceLayerProjection) return true;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
        if (holdsProjection(child)) return true;
    return false;
}

// a child at its entry origin and path generation
struct Entry {
    int slot;
    double x, y, pathGen;
};

// a cover can hide pixels while a live backdrop capture or source projection
// beneath it still needs those pixels.
bool cullsUnder(Walk& walk, const Entry& cover, const std::vector<Entry>& under,
                double txOffX, double txOffY, const Clip* clip) {
    if (walk.retaining || (walk.flags & (kWalkRecording | kWalkNoViewportCull))) return false;
    if (!coversClip(walk, cover.slot, cover.x, cover.y, cover.pathGen)) return false;
    const bool projecting = sourceProjectionCanvas && !drawingSourceProjections;
    for (const Entry& entry : under)
        if (peach_backdrop_live_under(entry.slot) || (projecting && holdsProjection(entry.slot)))
            return false;
    for (const Entry& entry : under) {
        walk.unrecorded++;
        armCulledHost(walk, entry.slot, entry.x, entry.y, txOffX, txOffY, clip);
    }
    return true;
}

// a retained program's children under a later sibling that may cover the
// clip: whether it does is a fact of the frame that replays the program, as
// a live node's paint is
class OccludedDraw final : public SkDrawable {
public:
    OccludedDraw(const Walk& walk, Entry cover, std::vector<Entry> under,
                 sk_sp<SkDrawable> children, double tx, double ty)
        : fCover(cover), fTag(ints(cover.slot)[kTag]), fUnder(std::move(under)),
          fChildren(std::move(children)), fTx(tx - walk.retainedTx),
          fTy(ty - walk.retainedTy), fAlpha(walk.pathAlpha), fFlags(walk.retainedFlags) {}
private:
    SkRect onGetBounds() override { return SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f); }
    void onDraw(SkCanvas* canvas) override {
        if (!retainedWalk) peach_fatal("an occluded draw escaped its paint walk");
        Walk& walk = *retainedWalk;
        if (ints(fCover.slot)[kTag] == fTag && !walk.retaining) {
            SkCanvas* previous = walk.canvas;
            const float alpha = walk.pathAlpha;
            const int flags = walk.flags;
            walk.canvas = canvas;
            walk.pathAlpha = fAlpha;
            walk.flags = (fFlags & ~kRetainedFrameFlags) | (flags & kRetainedFrameFlags);
            const bool culled = cullsUnder(walk, fCover, fUnder, fTx + walk.retainedTx,
                                           fTy + walk.retainedTy, nullptr);
            walk.flags = flags;
            walk.pathAlpha = alpha;
            walk.canvas = previous;
            if (culled) return;
        }
        peach_recorded::draw(canvas, fChildren.get());
    }
    Entry fCover;
    int fTag;
    std::vector<Entry> fUnder;
    sk_sp<SkDrawable> fChildren;
    double fTx, fTy;
    float fAlpha;
    int fFlags;
};

// drawChildren's hosted portals: each over the host's children from the host's
// child origin, its own box placed there whatever host position it holds. its
// path reaches through its source ancestors, whose changes it follows
void walkHosted(Walk& walk, int host, double childX, double childY, double txOffX,
                double txOffY, const Clip* clip, double pathGen) {
    const auto found = hostedPortals.find(host);
    if (found == hostedPortals.end()) return;
    const int previous = walk.hosted;
    const int previousHost = walk.hostedHost;
    walk.hostedHost = host;
    for (const int32_t portal : found->second) {
        double portalGen = pathGen;
        for (int a = ints(portal)[kParent]; a >= 0; a = ints(a)[kParent])
            portalGen = std::max(portalGen, doubles(a)[kSelfGen]);
        walk.hosted = portal;
        walk.unrecorded++;
        visit(walk, portal, childX - doubles(portal)[kX], childY - doubles(portal)[kY], txOffX,
              txOffY, clip, portalGen, false);
    }
    walk.hosted = previous;
    walk.hostedHost = previousHost;
}

// a host's hosted portals, written by javascript into the `count` slots
// returned; zero clears the host
extern "C" int32_t* peach_portal_hosted(int host, int count) {
    // frame tables recorded the hosted portals where their hosts drew them
    releaseFrameTables(0);
    ++hostedPortalsVersion;
    if (count == 0) {
        hostedPortals.erase(host);
        return nullptr;
    }
    std::vector<int32_t>& portals = hostedPortals[host];
    portals.assign(count, -1);
    return portals.data();
}

// each root's app portal views in paint order, as slot, tag and presentation
// level rows javascript publishes with its portal plan, and the lists a
// publication replaced. level 0 paints with the root; each level past it
// paints over a retained base, up to `top`
struct AppPortals {
    std::vector<int32_t> rows;
    std::unordered_map<int, int> slotToRow;
    uint64_t revision = 0;
    bool indexDirty = false;
    int top = 1;
};
std::unordered_map<int, AppPortals> appPortals;
std::vector<std::pair<int, std::vector<int32_t>>> appPortalsReplaced;
uint64_t appPortalOrderRevision = 0;

static void refreshAppPortalOrder(AppPortals& list) {
    if (!list.indexDirty) return;
    list.indexDirty = false;
    bool sameOrder = list.slotToRow.size() == list.rows.size() / 3;
    if (sameOrder) {
        for (size_t i = 0; i + 2 < list.rows.size(); i += 3) {
            const auto found = list.slotToRow.find(list.rows[i]);
            if (found == list.slotToRow.end() || found->second != static_cast<int>(i)) {
                sameOrder = false;
                break;
            }
        }
    }
    if (sameOrder && list.revision != 0) return;
    list.slotToRow.clear();
    list.slotToRow.reserve(list.rows.size() / 3);
    for (size_t i = 0; i + 2 < list.rows.size(); i += 3)
        list.slotToRow[list.rows[i]] = static_cast<int>(i);
    list.revision = ++appPortalOrderRevision;
}
// counts the publications where a portal left the portal pass alive and
// paints in its root's walk from there: damage taken under the old split
// misses a base taken before, so every such base is dropped. a base follows
// its rows through every other publication (syncBases)
int overAppLeft = 0;

// the level an app portal paints in, 0 for one under every base or unlisted
static int overAppLevel(int slot, int tag) {
    for (const auto& [root, list] : appPortals)
        for (size_t i = 0; i + 2 < list.rows.size(); i += 3)
            if (list.rows[i] == slot && list.rows[i + 1] == tag) return list.rows[i + 2];
    return 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE int32_t* peach_portal_over_app(int root, int count, int top) {
    AppPortals& list = appPortals[root];
    if (!list.rows.empty()) appPortalsReplaced.emplace_back(root, list.rows);
    list.rows.assign(static_cast<size_t>(count) * 3, -1);
    list.indexDirty = true;
    list.top = std::clamp(top, 1, peach_damage::kMaxLevels - 1);
    return list.rows.data();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_portal_over_app_finish(int root) {
    if (const auto list = appPortals.find(root); list != appPortals.end())
        refreshAppPortalOrder(list->second);
}

// javascript fills a published list after the call that sized it, so the
// lists it replaced settle here, before a frame reads them
static void settleOverAppPortals() {
    using namespace peach_scene;
    for (const auto& [root, oldRows] : appPortalsReplaced) {
        const AppPortals& now = appPortals[root];
        bool changed = false;
        for (size_t i = 0; !changed && i + 2 < oldRows.size(); i += 3) {
            const int slot = oldRows[i];
            const int tag = oldRows[i + 1];
            bool listed = false;
            for (size_t j = 0; !listed && j + 2 < now.rows.size(); j += 3)
                listed = now.rows[j] == slot && now.rows[j + 1] == tag;
            changed = !listed && slot >= 0 && ints(slot)[kTag] == tag &&
                      (ints(slot)[kFlags] & kPortalView) && !peach_paint::paintNodeSkips(slot);
        }
        if (changed) overAppLeft++;
    }
    appPortalsReplaced.clear();
}

// settles the published lists, then keys each of the accumulator's `top`
// bases by the portal rows its root paints under that level and carries every
// base whose rows a base held last frame
void syncBases(peach_damage::Accumulator& a) {
    settleOverAppPortals();
    if (a.overAppSeen != overAppLeft) {
        a.overAppSeen = overAppLeft;
        a.dropBases();
    }
    std::vector<std::vector<int32_t>> keys(static_cast<size_t>(a.top));
    const auto list = appPortals.find(a.root);
    if (list != appPortals.end()) {
        const std::vector<int32_t>& rows = list->second.rows;
        size_t end = 0;
        for (int level = 1; level <= a.top; ++level) {
            while (end + 2 < rows.size() && rows[end + 2] < level) end += 3;
            keys[level - 1].reserve(end / 3 * 2);
            for (size_t i = 0; i < end; i += 3) {
                keys[level - 1].push_back(rows[i]);
                keys[level - 1].push_back(rows[i + 1]);
            }
        }
    }
    if (keys == a.baseKeys) return;
    if (!a.bases.empty()) {
        std::vector<peach_damage::RetainedBase> carried(keys.size());
        const size_t count = std::min(a.baseKeys.size(), a.bases.size());
        for (size_t level = 0; level < keys.size(); ++level) {
            for (size_t held = count; held > 0; --held) {
                auto& prior = a.bases[held - 1];
                if (prior.image && a.baseKeys[held - 1] == keys[level]) {
#ifdef SK_GRAPHITE
                    if (prior.target) carried[level] = std::move(prior);
                    else
#endif
                        carried[level].image = prior.image;
                    break;
                }
            }
        }
        a.bases = std::move(carried);
    }
    a.baseKeys = std::move(keys);
}

// the level `slot` paints in: its nearest portal view's, 0 under every
// retained base. a node the walk skips paints nothing where it sits, and what
// shows it presents over its level (the accumulator bounds a level by its own)
extern "C" int peach_portal_over_app_of(int slot) {
    using namespace peach_scene;
    int skipped = 0;
    for (int at = slot; at >= 0; at = ints(at)[kParent]) {
        if (ints(at)[kPaintKind] == kKindSkip) skipped = 1;
        if (ints(at)[kFlags] & kPortalView) return overAppLevel(at, ints(at)[kTag]) + skipped;
    }
    return skipped;
}

// the host a hosted portal view draws at, or -1
extern "C" int peach_portal_host_of(int portal) {
    for (const auto& [host, portals] : hostedPortals)
        if (std::find(portals.begin(), portals.end(), portal) != portals.end()) return host;
    return -1;
}



Entry childEntry(int parent, size_t index, double x, double y, double pathGen) {
    const int slot = order[index];
    entryOrigin(parent, slot, x, y, pathGen);
    return {slot, x, y, pathGen};
}

std::optional<size_t> sortPreservedChildren(const Walk& walk, int slot, size_t base, size_t end,
                                           double childX, double childY, bool includeParent = false) {
    struct Plane {
        size_t index;
        int slot;
        double center;
        double corners[4];
    };
    const auto* query = peach_paint::cssTransformQuery;
    const auto frame = walk.canvas->getBaseLayerSize();
    const SkM44 parent = walk.canvas->getLocalToDevice();
    std::vector<Plane> planes;
    planes.reserve(end - base + includeParent);
    const auto addPlane = [&](const SkM44& matrix, size_t index, int slot) {
        const SkMatrix projected = SkMatrix::MakeAll(
            matrix.rc(0, 0), matrix.rc(0, 1), matrix.rc(0, 3),
            matrix.rc(1, 0), matrix.rc(1, 1), matrix.rc(1, 3),
            matrix.rc(3, 0), matrix.rc(3, 1), matrix.rc(3, 3));
        SkMatrix inverse;
        if (!projected.invert(&inverse)) return false;
        double depth[3];
        for (int col = 0; col < 3; ++col)
            depth[col] = matrix.rc(2, 0) * inverse[col] +
                         matrix.rc(2, 1) * inverse[3 + col] +
                         matrix.rc(2, 3) * inverse[6 + col];
        const auto z = [&](double x, double y) { return depth[0] * x + depth[1] * y + depth[2]; };
        const double width = frame.width(), height = frame.height();
        Plane plane{index, slot, z(width / 2, height / 2),
                    {z(0, 0), z(width, 0), z(width, height), z(0, height)}};
        if (!std::isfinite(plane.center) ||
            !std::all_of(plane.corners, plane.corners + 4, [](double n) { return std::isfinite(n); }))
            return false;
        planes.push_back(plane);
        return true;
    };
    if (includeParent && !addPlane(parent, base, -1)) return std::nullopt;
    for (size_t index = base; index < end; ++index) {
        const Entry child = childEntry(slot, index, childX, childY, 0);
        const auto* i = ints(child.slot);
        const auto* d = doubles(child.slot);
        const bool presented = i[kFlags] & kPresentedBox;
        if (i[kParent] != slot || !peach_layout::usesCssLayout(child.slot) ||
            (i[kFirstChild] >= 0 && cssPreservesDepth(child.slot)) ||
            (i[kFlags] & (kDisplayContents | kStickyHeader | kSourceLayerProjection)) ||
            (i[kPaintBits] & kPaintSwiftUIFrame))
            return std::nullopt;
        const double x = child.x + d[presented ? kPresentedX : kX];
        const double y = child.y + d[presented ? kPresentedY : kY];
        double resolved[16];
        auto matrix = parent;
        if (query->depthMatrix(query->context, child.slot, resolved))
            matrix = matrix * depthTransform(resolved, x, y);
        if (!addPlane(matrix, index + includeParent, child.slot)) return std::nullopt;
    }
    std::sort(planes.begin(), planes.end(), [](const Plane& a, const Plane& b) {
        return a.center == b.center ? a.index < b.index : a.center < b.center;
    });
    // the difference between projected depths is affine in device coordinates
    for (size_t at = 1; at < planes.size(); ++at) {
        bool coplanar = true;
        for (int corner = 0; corner < 4; ++corner) {
            const double difference = planes[at].corners[corner] - planes[at - 1].corners[corner];
            if (difference < -1e-5) return std::nullopt;
            coplanar &= difference <= 1e-5;
        }
        if (coplanar && planes[at].index < planes[at - 1].index) return std::nullopt;
    }
    size_t next = base;
    size_t split = base;
    for (const Plane& plane : planes) {
        if (plane.slot < 0) split = next;
        else order[next++] = plane.slot;
    }
    return split;
}

std::optional<PreservedChildren> orderAroundParent(Walk& walk, int slot, double childX, double childY) {
    const size_t base = order.size();
    orderChildren(slot);
    const size_t end = order.size();
    const auto split = sortPreservedChildren(walk, slot, base, end, childX, childY, true);
    if (split) return PreservedChildren{base, *split, end};
    order.resize(base);
    return std::nullopt;
}

struct DepthScope {
    Walk& walk;
    bool previous;
    ~DepthScope() { walk.preserveDepth = previous; }
};

void drawPreservedRange(Walk& walk, int parent, size_t begin, size_t end,
                        double childX, double childY, double txOffX, double txOffY,
                        double pathGen, bool soleChild) {
    DepthScope scope{walk, std::exchange(walk.preserveDepth, true)};
    for (size_t index = begin; index < end; ++index) {
        const Entry at = childEntry(parent, index, childX, childY, pathGen);
        walk.soleChild = soleChild;
        visit(walk, at.slot, at.x, at.y, txOffX, txOffY, nullptr, at.pathGen, false);
    }
}

// keep the sort and occlusion scratch off the stack of each wrapper.
[[clang::noinline]] static void walkOrderedChildren(Walk& walk, int parent, double childX, double childY,
                                double txOffX, double txOffY, const Clip* clip, double pathGen) {
    const bool preserve = walk.preserveDepth;
    const size_t base = order.size();
    orderChildren(parent);
    // a javascript exception unwinding a nested level leaves its slots above
    // this level's, so the level stops at its own end
    const size_t end = order.size();
    const auto entry = [&](size_t index) {
        return childEntry(parent, index, childX, childY, pathGen);
    };
    if (preserve && end > base + 1 && !walk.retaining)
        sortPreservedChildren(walk, parent, base, end, childX, childY);
    // the children under the last one whose opaque fill covers the canvas
    // clip draw nothing that survives. a frame walk decides it here; a
    // retained program records them apart under its last opaque child the
    // size of the viewport, for the frame that replays it to decide, and
    // keeps every other program a closed picture
    const int frameFlags = walk.retaining ? walk.retainedFlags : walk.flags;
    size_t cover = end;
    if (!preserve && walk.pathAlpha == 1 && !(frameFlags & (kWalkRecording | kWalkNoViewportCull)) && !walk.excluded) {
        for (size_t index = end; index-- > base + 1;) {
            const int child = order[index];
            if (!(ints(child)[kPaintBits] & kPaintFill) || floats(child)[kFill + 3] != 1) continue;
            const Entry at = entry(index);
            if (walk.retaining ? viewportFill(walk, at.slot, at.pathGen)
                               : coversClip(walk, at.slot, at.x, at.y, at.pathGen)) {
                cover = index;
                break;
            }
        }
    }
    size_t index = base;
    if (cover < end) {
        std::vector<Entry> under;
        under.reserve(cover - base);
        for (size_t at = base; at < cover; at++) under.push_back(entry(at));
        const Entry top = entry(cover);
        if (walk.retaining) {
            SkPictureRecorder recorder;
            SkCanvas* canvas = walk.canvas;
            walk.canvas = recorder.beginRecording(SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f));
            for (const Entry& at : under)
                visit(walk, at.slot, at.x, at.y, txOffX, txOffY, clip, at.pathGen, false);
            walk.canvas = canvas;
            walk.retainedLive++;
            const auto drawable = sk_make_sp<OccludedDraw>(
                    walk, top, std::move(under), recorder.finishRecordingAsDrawable(), txOffX,
                    txOffY);
            walk.canvas->drawDrawable(drawable.get());
            index = cover;
        } else if (cullsUnder(walk, top, under, txOffX, txOffY, clip)) {
            index = cover;
        }
    }
    for (; index < end; index++) {
        const Entry at = entry(index);
        walk.soleChild = end - base == 1;
        visit(walk, at.slot, at.x, at.y, txOffX, txOffY, clip, at.pathGen, false);
    }
    order.resize(base);
}

void walkChildren(Walk& walk, int parent, double childX, double childY, double txOffX,
                  double txOffY, const Clip* clip, double pathGen) {
    const bool preserve = (ints(parent)[kFlags] & kDisplayContents) ? walk.preserveDepth :
        cssPreservesDepth(parent);
    const bool flatten = walk.preserveDepth && !preserve;
    SkAutoCanvasRestore flattenScope(walk.canvas, flatten);
    if (flatten) walk.canvas->concat(SkM44::Scale(1, 1, 0));
    DepthScope depthScope{walk, std::exchange(walk.preserveDepth, preserve)};
    if (preserve || flatten) clip = nullptr;
    if (walkSource(walk, parent, childX, childY, txOffX, txOffY, clip, pathGen)) return;
    const int first = ints(parent)[kFirstChild];
    if ((ints(parent)[kFlags] & kHoistHost) || (first >= 0 && ints(first)[kNextSibling] >= 0)) {
        walkOrderedChildren(walk, parent, childX, childY, txOffX, txOffY, clip, pathGen);
    } else if (first >= 0 && ints(first)[kTextRole] != kTextFragment && !(ints(first)[kFlags] & kHoisted)) {
        double entryX = childX, entryY = childY, entryPathGen = pathGen;
        entryOrigin(parent, first, entryX, entryY, entryPathGen);
        walk.soleChild = true;
        visit(walk, first, entryX, entryY, txOffX, txOffY, clip, entryPathGen, false);
    }
    if (ints(parent)[kFlags] & kPortalHost)
        walkHosted(walk, parent, childX, childY, txOffX, txOffY, clip, pathGen);
}

// drawMaskedViewChildren: without a mask slot child the children paint as any
// parent's do; with one, the last in paint order, the other children draw
// uncull in a layer, then the mask child in a DstIn layer over them, both
// bounded to the box when the node's paint is and otherwise to what its
// subtree paints. a masked view without content paints no children
void walkMasked(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                double childY, double txOffX, double txOffY, const Clip* clip, double pathGen,
                int paintBits) {
    const size_t base = order.size();
    orderChildren(slot);
    const size_t end = order.size();
    int mask = -1;
    bool content = false;
    for (size_t index = base; index < end; index++) {
        if (ints(order[index])[kFlags] & kMaskSlot) {
            mask = order[index];
        } else {
            content = true;
        }
    }
    if (!content) {
        order.resize(base);
        return;
    }
    // the box opened the layer its own paint and its children are masked in
    const bool boxMasks = mask >= 0 && masksOwnPaint(slot, kKindMaskedView, paintBits);
    if (mask < 0 || boxMasks) {
        for (size_t index = base; index < end; index++) {
            if (order[index] == mask) continue;
            double entryX = childX;
            double entryY = childY;
            double entryPathGen = pathGen;
            entryOrigin(slot, order[index], entryX, entryY, entryPathGen);
            visit(walk, order[index], entryX, entryY, txOffX, txOffY, clip, entryPathGen, false);
        }
        order.resize(base);
        return;
    }

    SkCanvas* canvas = walk.canvas;
    SkRect rect;
    bool bounded = true;
    if (paintBounded(walk, slot)) {
        rect = SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                static_cast<float>(x + w), static_cast<float>(y + h));
    } else {
        double bounds[4];
        bounded = (layerBounds(walk, slot, x, y, w, h, 0, bounds) & 1) != 0;
        rect = SkRect::MakeLTRB(static_cast<float>(bounds[0]), static_cast<float>(bounds[1]),
                                static_cast<float>(bounds[2]), static_cast<float>(bounds[3]));
    }
    // content that samples the backdrop composites through a half-float layer,
    // and a plain blur in it starts the layer from what is beneath
    const bool seeded = (paintBits & kPaintMaskSeedsBackdrop) != 0;
    sk_sp<SkShader> simpleMask;
    SkRect simpleMaskRect;
    if (!seeded && !drawsWireframe() && !(walk.flags & (kWalkBackdropMask | kWalkRecording)) &&
        simpleGradientMaskShader(walk, mask, childX, childY, pathGen, simpleMask, simpleMaskRect)) {
        int soleContent = -1;
        int contentCount = 0;
        for (size_t index = base; index < end; index++) {
            const int child = order[index];
            if (ints(child)[kFlags] & kMaskSlot) continue;
            soleContent = child;
            contentCount++;
        }
        if (contentCount == 1 && simpleDirectMaskedChild(walk, soleContent, pathGen)) {
            canvas->save();
            if (bounded) canvas->clipRect(rect, SkClipOp::kIntersect, false);
            canvas->clipRect(simpleMaskRect, SkClipOp::kIntersect, false);
            canvas->clipShader(simpleMask);
            const int flags = walk.flags;
            walk.flags |= (paintBits & kPaintViewMask) ? kWalkMaskedContent : 0;
            double entryX = childX;
            double entryY = childY;
            double entryPathGen = pathGen;
            entryOrigin(slot, soleContent, entryX, entryY, entryPathGen);
            peach_wireframe::Scope masked(1, kClientPaintWalk);
            visit(walk, soleContent, entryX, entryY, txOffX, txOffY, clip, entryPathGen, true);
            walk.flags = flags;
            canvas->restore();
            order.resize(base);
            return;
        }
        canvas->save();
        canvas->clipRect(simpleMaskRect, SkClipOp::kIntersect, false);
        canvas->clipShader(simpleMask);
        SkPaint contentPaint;
        canvas->saveLayer(SkCanvas::SaveLayerRec(
                bounded ? &rect : nullptr, &contentPaint, nullptr, SkTileMode::kClamp, nullptr,
                (paintBits & kPaintMaskSamplesBackdrop)
                        ? peach_uikit_glass::backdropF16Flag(canvas)
                        : 0));
        const int flags = walk.flags;
        walk.flags |= (paintBits & kPaintViewMask) ? kWalkMaskedContent : 0;
        peach_wireframe::Scope masked(1, kClientPaintWalk);
        for (size_t index = base; index < end; index++) {
            const int child = order[index];
            if (ints(child)[kFlags] & kMaskSlot) continue;
            double entryX = childX;
            double entryY = childY;
            double entryPathGen = pathGen;
            entryOrigin(slot, child, entryX, entryY, entryPathGen);
            visit(walk, child, entryX, entryY, txOffX, txOffY, clip, entryPathGen, true);
        }
        walk.flags = flags;
        canvas->restore();
        canvas->restore();
        order.resize(base);
        return;
    }
    if (seeded) {
        SkPictureRecorder recorder;
        SkRTreeFactory factory;
        Walk recording = walk;
        recording.swiftUIOpacity = 1;
        recording.canvas = recorder.beginRecording(
                SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f), &factory);
        recording.flags |= kWalkRecording | kWalkNoGlassReplay | kWalkNoViewportCull;
        recording.retaining = false;
        recording.damage = nullptr;
        recording.damageId = 0;
        recording.scissored = false;
        recording.collect = false;
        recording.retainedStats = nullptr;
        struct MaskRecordingScope {
            SkCanvas* previous = maskRecordingCanvas;
            SkCanvas* outer = maskOuterCanvas;
            int outerDamageId = maskOuterDamageId;
            ScrollRaster* scroll = scrollRaster;
            TableRaster* table = tableRaster;
            MaskRecordingScope(SkCanvas* canvas, SkCanvas* into, int damageId) {
                maskRecordingCanvas = canvas;
                maskOuterCanvas = into;
                maskOuterDamageId = damageId;
                scrollRaster = nullptr;
                tableRaster = nullptr;
            }
            ~MaskRecordingScope() {
                maskRecordingCanvas = previous;
                maskOuterCanvas = outer;
                maskOuterDamageId = outerDamageId;
                scrollRaster = scroll;
                tableRaster = table;
            }
        };
        {
            MaskRecordingScope scope(recording.canvas, canvas, walk.damageId);
            peach_wireframe::Scope coverage(0, kClientPaintWalk);
            visit(recording, mask, childX, childY, txOffX, txOffY, clip, pathGen, true);
        }
        auto picture = recorder.finishRecordingAsPicture();
        canvas->save();
        peach_backdrop::maskClip(canvas, picture.get());
    }
    SkPaint contentPaint;
    if (seeded) contentPaint.setBlendMode(SkBlendMode::kSrc);
    canvas->saveLayer(SkCanvas::SaveLayerRec(
            bounded ? &rect : nullptr, &contentPaint, nullptr, SkTileMode::kClamp, nullptr,
            (seeded ? SkCanvas::kInitWithPrevious_SaveLayerFlag : 0) |
                    ((paintBits & kPaintMaskSamplesBackdrop)
                             ? peach_uikit_glass::backdropF16Flag(canvas)
                             : 0)));
    const int flags = walk.flags;
    walk.flags |= ((paintBits & kPaintViewMask) ? kWalkMaskedContent : 0) |
                  (seeded ? kWalkBackdropSeeded : 0);
    auto outerLayer = seeded ? glassPrograms.enterLayer(canvas)
                             : peach_glass::GlassPrograms::GlassLayers{};
    peach_wireframe::Scope masked(1, kClientPaintWalk);
    for (size_t index = base; index < end; index++) {
        const int child = order[index];
        if (ints(child)[kFlags] & kMaskSlot) continue;
        double entryX = childX;
        double entryY = childY;
        double entryPathGen = pathGen;
        entryOrigin(slot, child, entryX, entryY, entryPathGen);
        visit(walk, child, entryX, entryY, txOffX, txOffY, clip, entryPathGen, true);
    }
    walk.flags = flags;

    if (seeded) {
        glassPrograms.leaveLayer(std::move(outerLayer));
        canvas->restore();
        canvas->restore();
        order.resize(base);
        return;
    }
    SkPaint maskPaint;
    maskPaint.setBlendMode(SkBlendMode::kDstIn);
    canvas->saveLayer(SkCanvas::SaveLayerRec(bounded ? &rect : nullptr, &maskPaint, nullptr,
                                             SkTileMode::kClamp, nullptr, 0));
    const float contentOpacity = walk.swiftUIOpacity;
    walk.swiftUIOpacity = 1;
    peach_wireframe::Scope coverage(0, kClientPaintWalk);
    double mx = x, my = y, mw = w, mh = h;
    settleOnCanvasPixels(walk, mx, my, mw, mh);
    if (w > 0 && h > 0) {
        canvas->translate(float(mx), float(my));
        canvas->scale(float(mw / w), float(mh / h));
        canvas->translate(float(-x), float(-y));
    }
    visit(walk, mask, childX, childY, txOffX, txOffY, clip, pathGen, true);
    walk.flags = flags;
    walk.swiftUIOpacity = contentOpacity;
    canvas->restore();
    canvas->restore();
    order.resize(base);
}

// a children walk javascript starts: a masked view's at drawNodeImpl's box,
// which is the children's origin past its scroll offset
void walkLevel(Walk& walk, int slot, int level, double childX, double childY, double txOffX,
               double txOffY, const Clip* clip, double pathGen) {
    if (!level) {
        walkChildren(walk, slot, childX, childY, txOffX, txOffY, clip, pathGen);
        return;
    }
    const double* d = doubles(slot);
    const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
    double w = d[presented ? kPresentedWidth : kWidth];
    double h = d[presented ? kPresentedHeight : kHeight];
    if (h > 0 && h < 1) h = jsMax(1 / walk.dpr, h);
    if (w > 0 && w < 1) w = jsMax(1 / walk.dpr, w);
    const double x = childX + d[kScrollX], y = childY + d[kScrollY];
    if (level & kWalkMaskedLevel)
        walkMasked(walk, slot, x, y, w, h, childX, childY, txOffX, txOffY, clip, pathGen,
                   peach_paint::maskedViewBits(slot));
    else if (!walkStretched(walk, slot, x, y, w, h, childX, childY, txOffX, txOffY, clip, pathGen) &&
             !walkDisplaced(walk, slot, x, y, w, h, childX, childY, txOffX, txOffY, clip, pathGen))
        walkChildren(walk, slot, childX, childY, txOffX, txOffY, clip, pathGen);
}


std::vector<double> paintStyleInput;
std::vector<double> paintClientInput;

}  // namespace peach_walk

using namespace peach_walk;
using namespace peach_scene;

namespace peach_paint {

void retainedChanged(int slot) {
    invalidateExtentParameters(slot);
    retainedGeometryChanged(slot);
    peach_backdrop::invalidate(slot, true);
}

double subtreeExtentRevision(int slot) {
    return slot >= 0 && static_cast<size_t>(slot) < extentParameterGenerations.size()
        ? extentParameterGenerations[slot] : 0;
}

uint64_t retainedSubtreeRevision(int slot) {
    return slot >= 0 && static_cast<size_t>(slot) < retainedRevisions.size() ? retainedRevisions[slot] : 0;
}

void retainedGeometryChanged(int slot) {
    if (!paintInvalidationActive || slot < 0 || !peach_scene::scene_integers) return;
    const bool batched = retainedBatchDepth > 0;
    const uint64_t revision = batched ? batchRetainedRevision : ++retainedRevision;
    bool stopProgram = false;
    for (int current = slot; current >= 0; current = ints(current)[peach_scene::kParent]) {
        if (current >= static_cast<int>(retainedRevisions.size()))
            retainedRevisions.resize(current + 1);
        const bool revDone = batched && retainedRevisions[current] == revision;
        if (!revDone) retainedRevisions[current] = revision;
        if (!stopProgram) {
            if (current >= static_cast<int>(retainedProgramRevisions.size()))
                retainedProgramRevisions.resize(current + 1);
            if (batched && retainedProgramRevisions[current] == revision) {
                stopProgram = true;
            } else {
                retainedProgramRevisions[current] = revision;
                // a live site with no valid ancestor still baking it statically only
                // replays through LiveRetainedDraw; the first climb while live bumps
                // every ancestor above it and clears everStatic so later ticks stop here
                if (current < static_cast<int>(retainedSites.size()) &&
                    retainedSites[current].live &&
                    retainedSites[current].tag == ints(current)[kTag]) {
                    if (!retainedSites[current].everStatic) stopProgram = true;
                    else retainedSites[current].everStatic = false;
                }
            }
        }
        if (revDone && stopProgram) break;
    }
}

// the parent's program records its children in order
void childOrderChanged(int parent) {
    if (parent < 0 || !peach_scene::scene_integers) return;
    if (parent >= static_cast<int>(retainedOrderRevisions.size()))
        retainedOrderRevisions.resize(parent + 1, 0);
    retainedOrderRevisions[parent] = ++retainedOrderRevision;
    retainedChanged(parent);
}

// a driven child joins its parent's z order
void retainedOrderChanged(int slot) {
    if (slot >= 0 && peach_scene::scene_integers) childOrderChanged(ints(slot)[kParent]);
}

const std::vector<int32_t>& paintOrder(int parent) {
    return resolveChildOrder(parent);
}



const std::vector<int32_t>* hostedPortalViews(int host) {
    const auto hosted = hostedPortals.find(host);
    return hosted == hostedPortals.end() ? nullptr : &hosted->second;
}

const std::vector<int32_t>* appPortalRows(int root) {
    const auto list = appPortals.find(root);
    return list == appPortals.end() ? nullptr : &list->second.rows;
}

AppPortalOrder appPortalOrder(int root) {
    const auto list = appPortals.find(root);
    if (list == appPortals.end()) return {};
    refreshAppPortalOrder(list->second);
    return {list->second.revision, &list->second.slotToRow};
}

void hoistedEntryOrigin(int host, int child, double& x, double& y) {
    double pathGen = 0;
    entryOrigin(host, child, x, y, pathGen);
}

ScreenPoint stickyHeaderTranslate(int slot) { return stickyTranslate(slot); }

}  // namespace peach_paint

namespace {

std::vector<double> paintDamageOutput;
std::map<std::tuple<uint32_t, double, int>, std::set<double>> paintVisibleAnimations;
double paintVisibilityRevision = 1;

using peach_paint::paintField;
}

extern "C" EMSCRIPTEN_KEEPALIVE uint32_t peach_paint_intern(const char* bytes, int length) {
    const auto inserted = peach_paint::paintNames.emplace(std::string(bytes, length), peach_paint::paintNames.size() + 1);
    if (inserted.second) peach_paint::paintStrings.emplace_back(bytes, length);
    return inserted.first->second;
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_paint_style_input(int count) {
    paintStyleInput.resize(count);
    return paintStyleInput.data();
}

extern "C" void peach_backdrop_membership(int slot, bool retire);
extern "C" int peach_backdrop_membership_has_any();

extern "C" int peach_node_style_scope(uint64_t node, uint32_t field);

namespace {
int styleChange(int slot, const peach_paint::PaintStyleFacts& next) {
    using namespace peach_paint;
    using namespace peach_core_scene;
    const auto& previous = styleFacts(slot);
    const auto node = peach_scene_node_handle(slot);
    const auto own = [](const PaintKey* key) { return key && (key->flags & kKeyPresent); };
    const auto plainTransform = [](const PaintKey& key) {
        return (key.flags & kKeyAdmissionTransform) && !key.value.elements.empty();
    };
    int change = 0;
    size_t matched = 0;
    for (size_t i = 0; i < next.keys.size(); ++i) {
        const auto& key = next.keys[i];
        if (!own(&key)) continue;
        const auto* before = i < previous.keys.size() && previous.keys[i].field == key.field
            ? &previous.keys[i] : previous.key(key.field);
        if (own(before)) {
            ++matched;
            if (key.field == paintField("_scrollPresentationOffsetY")) continue;
            if (key.field == paintField("opacity") && key.value.kind == kNumber &&
                before->value.kind == kNumber && (key.flags & before->flags & kKeySnapshot) &&
                opacityPaintShape(key.value.number) == opacityPaintShape(before->value.number))
                continue;
            if (key.field == paintField("transform") && plainTransform(key) && plainTransform(*before))
                continue;
            if ((key.authoredIdentity && key.authoredIdentity == before->authoredIdentity) ||
                ((key.flags & before->flags & kKeySnapshot) && samePaintValue(key.value, before->value)))
                continue;
        }
        change = std::max(change, peach_node_style_scope(node, key.field));
        if (change == 3) return change;
    }
    if (matched == std::count_if(previous.keys.begin(), previous.keys.end(),
                                 [&](const PaintKey& key) { return own(&key); }))
        return change;
    for (const auto& key : previous.keys) {
        if (own(&key) && !own(next.key(key.field)))
            change = std::max(change, peach_node_style_scope(node, key.field));
        if (change == 3) break;
    }
    return change;
}
}

// a transform readback (mode 1) answers its entries address as double(uintptr_t)
extern "C" EMSCRIPTEN_KEEPALIVE double peach_paint_style_commit(int slot, int mode,
                                                               const double* input) {
    using namespace peach_paint;
    const bool tenantRow = mode & 256;
    if (!tenantRow && slot >= 0) peach_animation::styleWritten(slot);
    const unsigned sampledGeometry = (unsigned(mode) >> 4) & 15;
    PaintStyleFacts next;
    if (sampledGeometry) {
      if (sampledGeometry == 5 || sampledGeometry == 6) {
        next.keys.resize(size_t(*input++));
        for (auto& key : next.keys) {
          key.field = uint32_t(*input++);
          key.flags = uint32_t(*input++);
          key.value = readPaintValue(input, slot);
        }
        return sampledGeometry == 5 ? peach_style_store::stageBackdropStyle(slot, next)
                                    : peach_style_store::stageEffectStyle(slot, next);
      }
      const auto* text = reinterpret_cast<const char16_t*>(input + size_t(*input));
      ++input;
      const auto flags = unsigned(*input++);
      if (sampledGeometry == 1 && (flags & peach_style_store::kPackedShadowSample))
        return peach_style_store::stagePackedShadowSample(slot, input, text, flags);
      next.keys.resize(size_t(*input++));
      for (auto& key : next.keys) {
        key.field = uint32_t(*input++);
        key.value = readPaintValue(input, slot, text);
      }
      switch (sampledGeometry) {
        case 1: return peach_style_store::stageShadowStyle(slot, next, flags);
        case 2:
            if (!peach_style_store::stageTransformStyle(slot, next, flags)) return 0;
            return mode & 1 ? double(peach_style_store::normalizedTransformEntries(slot)) : 1;
        case 3: return peach_style_store::stageBorderStyle(slot, next, flags);
        case 4: return peach_style_store::stageVisualStyle(slot, next, flags);
        default: return 0;
      }
    }
    next.laneIdentity = *input++;
    if (*input++) next.flags |= kLiveStyle;
    if (*input++) next.flags |= kAnimatedStyle;
    const int keyCount = *input++, leaseHandle = *input++;
    next.keys.resize(keyCount);
    std::vector<uint32_t> layoutNames;
    if (mode & 4) layoutNames.reserve(keyCount);
    for (auto& key : next.keys) {
        const auto [name, field] = readPaintField(input);
        key.field = field;
        if (mode & 4) layoutNames.push_back(name);
        key.flags = static_cast<uint32_t>(*input++) | boundaryStyleFlags(key.field);
        key.authoredIdentity = *input++;
        key.laneIdentity = *input++;
        key.value = readPaintValue(input, slot);
        if (slot >= 0 && key.field == paintField("_uiBlurMaterial")) {
            const auto blur = key.value.members.find(paintField("variableBlur"));
            if (blur != key.value.members.end() && !resolveCAFilterVariableBlur(blur->second))
                peach_fatal("invalid CAFilter variable blur radius or backdrop scale");
        }
    }
    if (slot == -1) {
        for (auto& key : next.keys) {
            key.flags &= ~(kKeyAccessor | kKeyLive | kKeyObject);
            if (key.value.kind == kArray || key.value.kind == kObject)
                key.flags |= kKeyObject;
        }
        return peach_style_store::stageTextStyle(slot, next) ? 128 : -PEACH_E_SCHEMA;
    }
    next.leases = peach::shell::paintStyleLeases(leaseHandle);
    if (tenantRow) {
        peach_tenant_style::keep(slot, next);
        return 1;
    }
    const int change = mode & 1 ? styleChange(slot, next) : 0;
    const bool visual = (mode & 2) && peach_style_store::stageVisualStyle(slot, next);
    const bool border = (mode & 2) && peach_style_store::stageBorderStyle(slot, next);
    const bool layout = (mode & 4) && peach_style_store::stageLayoutStyle(slot, next, layoutNames);
    const bool textStyle = (mode & 2) && peach_style_store::stageTextStyle(slot, next);
    const bool transform = (mode & 8) && peach_style_store::stageTransformStyle(slot, next);
    const bool shadow = (mode & 8) && peach_style_store::stageShadowStyle(slot, next);
    commitStyleFacts(slot, std::move(next));
    if (mode & 512) {
        if (const auto status = peach_style_store::stageBackdropStyle(slot, styleFacts(slot), mode & 1024))
            return -double(status);
        if (const auto status = peach_style_store::stageEffectStyle(slot, styleFacts(slot), mode & 1024))
            return -double(status);
    }
    const int gradient = mode & 2048 ? peach_style_store::stageGradientStyle(slot, styleFacts(slot), mode & 1024) : 0;
    if (gradient < 0) return gradient;
    return change | (visual ? 4 : 0) | (border ? 8 : 0) | (layout ? 16 : 0) |
        (transform ? 32 : 0) | (shadow ? 64 : 0) | (textStyle ? 128 : 0) | (gradient ? 256 : 0);
}

namespace {
peach_paint::MenuPaintStyleChangedFn menuPaintStyleChangedHook = nullptr;

inline void notifyMenuPaintStyleChanged(int slot) {
    if (menuPaintStyleChangedHook) menuPaintStyleChangedHook(slot);
}
}  // namespace

void peach_paint::setMenuPaintStyleChangedHook(MenuPaintStyleChangedFn hook) {
    menuPaintStyleChangedHook = hook;
}

uint64_t peach_paint::nextStyleFactsRevision() {
    static uint64_t styleFactsRevision = 0;
    return ++styleFactsRevision;
}

void peach_paint::commitSharedStyleFacts(int slot, const std::shared_ptr<PaintStyleFacts>& shared,
                                         bool skipNotify) {
    using namespace peach_paint;
    const auto* prevPtr = findStyleFacts(slot);
    if (!shared) {
        if (skipNotify && !prevPtr) return;
        if (!prevPtr && !liveLeafProps(slot) && !peach_animation::liveStyle(slot)) return;
        commitStyleFacts(slot, PaintStyleFacts{});
        return;
    }
    if (prevPtr == shared.get()) return;
    const bool prevGlass = prevPtr && (prevPtr->policyBits & kPolicyLiquidGlass) != 0;
    const bool nextGlass = (shared->policyBits & kPolicyLiquidGlass) != 0;
    if (prevGlass != nextGlass)
        liveGlassStyleCount += nextGlass ? 1u : static_cast<uint32_t>(-1);
    if (((prevPtr ? prevPtr->policyBits : 0) ^ shared->policyBits) & kPolicyBackdropFilter)
        peach_style_store::backdropPaintChanged(slot);
    const bool prevMirror = prevPtr && (prevPtr->flags & kMirrorChildren) != 0;
    const bool nextMirror = (shared->flags & kMirrorChildren) != 0;
    if (prevMirror != nextMirror)
        liveMirrorStyleCount += nextMirror ? 1u : static_cast<uint32_t>(-1);
    if (skipNotify && !prevPtr) {
        if (static_cast<size_t>(slot) >= paintStyleFacts.size())
            paintStyleFacts.resize(static_cast<size_t>(slot) + 1);
        paintStyleFacts[slot] = shared;
        if (!peach_paint::externalPaintSubtrees.empty()) peach_paint::externalPaintSubtrees.clear();
        return;
    }
    const bool liveProps = liveLeafProps(slot);
    if (liveProps || peach_animation::liveStyle(slot)) {
        peach_animation::setLiveStyle(slot, liveProps, liveProps);
    }
    bool changed = true;
    if (prevPtr) {
        const auto& previous = *prevPtr;
        const auto& next = *shared;
        changed = next.flags != previous.flags || next.keys.size() != previous.keys.size();
        for (size_t i = 0; !changed && i < next.keys.size(); ++i) {
            const auto& a = next.keys[i];
            const auto& b = previous.keys[i];
            changed = a.field != b.field || a.flags != b.flags || a.owned() != b.owned();
        }
    }
    if (static_cast<size_t>(slot) >= paintStyleFacts.size())
        paintStyleFacts.resize(static_cast<size_t>(slot) + 1);
    paintStyleFacts[slot] = shared;
    notifyMenuPaintStyleChanged(slot);
    if (prevPtr) peach_backdrop_membership(slot, false);
    if (changed) {
        if (!peach_paint::externalPaintSubtrees.empty()) peach_paint::externalPaintSubtrees.clear();
        double* d = const_cast<double*>(doubles(slot));
        d[kKindStamp] = -1;
        d[kPaintInputStamp] = -1;
        retainedChanged(slot);
    }
}

void peach_paint::commitStyleFacts(int slot, PaintStyleFacts next) {
    using namespace peach_paint;
    if (next.keys.empty() && next.leases.empty() && next.flags == 0 && next.laneIdentity == 0 &&
        !findStyleFacts(slot) && !liveLeafProps(slot) && !peach_animation::liveStyle(slot)) {
        return;
    }
    if (!next.keys.empty() && next.laneIdentity == 0 &&
        peach_paint_style_record::isStaticCacheable(next)) {
        commitSharedStyleFacts(slot, peach_paint_style_record::internStaticStyleFacts(std::move(next)),
                               false);
        return;
    }
    for (const auto& key : next.keys) {
        if (!(key.flags & kKeyLane)) continue;
        if (key.field == paintField("opacity")) next.flags |= kOpacityLane;
        if (key.field == paintField("transform")) next.flags |= kTransformLane;
        if (key.field == paintField("backgroundColor")) next.flags |= kFillLane;
        if (key.field == paintField("_filter")) next.flags |= kFilterLane;
    }
    bool driven = false, unowned = false, liveGeometry = false;
    for (auto& key : next.keys) {
        key.flags &= ~kKeyDriven;
        for (const auto& lease : next.leases) {
            if (lease.retirement || !lease.has(key.field)) continue;
            bool retired = false;
            for (const auto& retirement : next.leases)
                if (retirement.retires(lease, key.field)) { retired = true; break; }
            if (!retired) { key.flags |= kKeyDriven; break; }
        }
        if (key.flags & kKeyDriven) {
            driven = true;
            if (!key.owned()) unowned = true;
            if ((key.flags & (kKeyPresent | kKeyAccessor | kKeyLaneEqual)) !=
                (kKeyPresent | kKeyLaneEqual)) liveGeometry = true;
        }
    }
    if ((next.flags & kLiveStyle) && (!driven || unowned)) next.flags |= kUnownedLiveStyle;
    if ((next.flags & kLiveStyle) && (!driven || liveGeometry)) next.flags |= kLiveGeometry;
    bool live = next.flags & kUnownedLiveStyle;
    for (const auto& key : next.keys) live = live || ((key.flags & kKeyLive) && !key.owned());
    const auto& previous = styleFacts(slot);
    const bool liveProps = liveLeafProps(slot);
    peach_animation::setLiveStyle(slot, live || liveProps,
                                  liveProps || (live && liveLeafChanged(slot, previous, next)));
    const auto* mirror = next.key(paintField("_mirrorChildrenOf"));
    const auto* portal = next.key(paintField("_portalSourceTag"));
    const auto* glassContainer = next.key(paintField("_glassContainer"));
    if (glassContainer && glassContainer->value.truthy()) glassContainerFacts.try_emplace(slot);
    if ((mirror && mirror->value.defined()) || (portal && portal->value.defined()))
        next.flags |= kMirrorChildren;
    for (const auto* name : {"color", "textDecorationColor", "textShadowColor"}) {
        const auto* key = next.key(paintField(name));
        if (key && !key->owned() && !(key->flags & kKeyPlainColor)) next.flags |= kTextColorUnowned;
    }
    bool changed = next.flags != previous.flags || next.keys.size() != previous.keys.size();
    for (size_t i = 0; !changed && i < next.keys.size(); ++i) {
        const auto& a = next.keys[i];
        const auto& b = previous.keys[i];
        changed = a.field != b.field || a.flags != b.flags || a.owned() != b.owned();
    }
    const uint32_t previousPolicy = previous.policyBits;
    const bool prevGlass = (previousPolicy & kPolicyLiquidGlass) != 0;
    const bool prevMirror = (previous.flags & kMirrorChildren) != 0;
    next.rebuildIndex(nextStyleFactsRevision());
    if ((previousPolicy ^ next.policyBits) & kPolicyBackdropFilter)
        peach_style_store::backdropPaintChanged(slot);
    const bool nextGlass = (next.policyBits & kPolicyLiquidGlass) != 0;
    if (prevGlass != nextGlass)
        liveGlassStyleCount += nextGlass ? 1u : static_cast<uint32_t>(-1);
    const bool nextMirror = (next.flags & kMirrorChildren) != 0;
    if (prevMirror != nextMirror)
        liveMirrorStyleCount += nextMirror ? 1u : static_cast<uint32_t>(-1);
    ensureStyleFacts(slot) = std::move(next);
    notifyMenuPaintStyleChanged(slot);
    peach_backdrop_membership(slot, false);
    if (changed) {
        if (!peach_paint::externalPaintSubtrees.empty()) peach_paint::externalPaintSubtrees.clear();
        double* d = const_cast<double*>(doubles(slot));
        d[kKindStamp] = -1;
        d[kPaintInputStamp] = -1;
        retainedChanged(slot);
    }
}

namespace peach_paint {
int effectFlags(int slot) {
    using namespace peach_scene;
    const auto& style = styleFacts(slot);
    const auto truthy = [&](const char* name) {
        const auto* key = style.key(paintField(name));
        return key && (key->flags & kKeyTruthy);
    };
    const double outline = peach_style_store::visualOutlineWidth(slot);
    const bool elevation = peach_style_store::shadowReach(slot).elevation > 0;
    const bool effects = (style.policyBits & kPolicyCoreAnimationWarp) ||
                         peach_style_store::shadowAuthored(slot) || truthy("filter") ||
                         truthy("backdropFilter") || truthy("_liquidGlass") ||
                         truthy("_backdropGroupCapture") || truthy("_numericText") ||
                         peach_style_store::textShadowSet(slot);
    return
        (effects || truthy("_tenantBlur") || truthy("_fieldLine") || outline > 4 ? kPaintEscapes
                                                                                : 0) |
        (effects || elevation || outline > 0 ? kDamageOutsets : 0) |
        (elevation ? kElevationShadow : 0);
}

// scene-table.ts writeStyle's record: the style flags, z object and positioned
// z from the slot's style keys and its shadow, text and visual records, over
// the z, opacity and shadow opacity javascript resolved into it. the
// transform's extent flags are peach_transform_fill_scene_record's
void composeStyleRecord(int slot, double* record) {
    using namespace peach_scene;
    const auto& style = styleFacts(slot);
    const auto truthy = [&](const char* name) {
        const auto* key = style.key(paintField(name));
        return key && (key->flags & kKeyTruthy);
    };
    const auto spells = [&](const char* name, const char* value) {
        const auto* key = style.key(paintField(name));
        return key && key->value.kind == kString && key->value.text == value;
    };
    const auto* layer = style.key(paintField("_presentationLayerTransform"));
    const auto* z = style.key(paintField("zIndex"));
    const bool positioned = !spells("position", "static");
    const bool zObject = z && (z->flags & kKeyObject);
    record[0] =
        effectFlags(slot) |
        (style.flags & (kAnimatedStyle | kLiveStyle) ? kLiveExtentStyle : 0) |
        (spells("overflow", "hidden") || spells("overflow", "scroll") ? kExtentClip | kOverflowClip
                                                                      : 0) |
        (truthy("_liquidGlass") ? kLiquidGlassStyle : 0) |
        (spells("display", "contents") ? kDisplayContents : 0) |
        (truthy("_sourceLayerProjection") ? kSourceLayerProjection : 0) |
        (layer && layer->value.kind == kBoolean && layer->value.number != 0
             ? kPresentationLayerTransform
             : 0) |
        // a reader of the motion z lane publishes its order with the lane
        (positioned && zObject && !(z->value.kind == kBoundScalar && z->value.lane == kMotionZ)
             ? kZDynamic
             : 0);
    record[4] = positioned && std::isfinite(record[4]) ? record[4] : 0;
    record[13] = zObject ? 1 : 0;
}
}  // namespace peach_paint

extern "C" EMSCRIPTEN_KEEPALIVE uint32_t peach_paint_style_flags(int slot) {
    return peach_paint::styleFacts(slot).flags;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_node_set(
        int slot, uint32_t kind, uint32_t flags, uint32_t surface, double generation, int tag,
        double refreshPull, double stretchX, double stretchY, double selectionStart, double selectionEnd,
        double contentWidth, double contentHeight, int uikitScroll, double wireSubtreeRevision,
        double styleEpoch, double contentEpoch, double scrollX, double scrollY, double zoomScale) {
    flags |= peach_paint::nodeFacts(slot).flags & (peach_paint::kNodeLiveCapture | peach_paint::kNodeRtl);
    const double stamp = peach_paint::nodeFacts(slot).leafPaintStamp;
    const auto previous = peach_paint::nodeFacts(slot);
    if (previous.surface != surface || previous.generation != generation)
        if (auto* host = slotHost(slot)) host->withdrawLayerHost();
    peach_paint::setPaintNode(slot, {kind, flags, surface, generation, tag, 0,
        refreshPull, stretchX, stretchY, selectionStart, selectionEnd,
        contentWidth, contentHeight, uikitScroll != 0, previous.displaced, previous.gradientMask,
        previous.cssClip, previous.cssBlendIsolation, previous.pictureContents, previous.clipMode,
        previous.noteScale, stamp,
        wireSubtreeRevision});
    peach_paint::paintNodeFacts[slot].clientInputs = true;
    auto& facts = peach_paint::paintNodeFacts[slot];
    facts.styleEpoch = styleEpoch;
    facts.contentEpoch = contentEpoch;
    facts.scrollX = scrollX;
    facts.scrollY = scrollY;
    facts.zoomScale = zoomScale;
    facts.subtreeStyleRevision = previous.subtreeStyleRevision;
    facts.backface = previous.backface;
    facts.pixelSnapped = previous.pixelSnapped;
    facts.coreAnimationLayer = previous.coreAnimationLayer;
    facts.swiftLayout = previous.swiftLayout;
    facts.imageContents = previous.imageContents;
    facts.canvasOutline = previous.canvasOutline;
    facts.flatten = previous.flatten;
    if (previous.styleEpoch != styleEpoch)
        for (int at = slot; at >= 0; at = ints(at)[kParent])
            ++peach_paint::paintNodeFacts[at].subtreeStyleRevision;
}

// a scroll, zoom or style write that leaves the paint input as it was: the
// only node facts it moves, as a full node write would restate them
extern "C" void peach_paint_node_restate(int slot, double wireSubtreeRevision, double styleEpoch,
        double scrollX, double scrollY, double zoomScale) {
    peach_paint::ensurePaintCapacity(static_cast<size_t>(slot) + 1);
    auto& facts = peach_paint::paintNodeFacts[slot];
    const bool restyled = facts.styleEpoch != styleEpoch;
    facts.wireSubtreeRevision = wireSubtreeRevision;
    facts.styleEpoch = styleEpoch;
    facts.scrollX = scrollX;
    facts.scrollY = scrollY;
    facts.zoomScale = zoomScale;
    if (restyled)
        for (int at = slot; at >= 0; at = ints(at)[kParent])
            ++peach_paint::paintNodeFacts[at].subtreeStyleRevision;
}


extern "C" EMSCRIPTEN_KEEPALIVE double* peach_paint_props_input(int count) {
    paintClientInput.resize(count);
    return paintClientInput.data();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_context(int flags, double deviceScale) {
    peach_uikit::setShaderImageContext(deviceScale, (flags & 2) != 0);
    flags = (flags & 2) | int(peach_wireframe::drawing());
    paintMode = flags;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_mirror_source(int slot, double tag) {
    return findPaintMirrorSource(slot, tag);
}

extern "C" void peach_scene_invalidate_paint();

void peach_walk::invalidatePaintContext(int flags) {
    peach_scene_invalidate_paint();
    peach_paint_context(flags, 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_policy_context(int flags, double glassTintAmount, int target, uint32_t personality) {
    auto& c = peach_paint::policyContext;
    // every field below changes what painted content draws, so a change repaints it
    const auto painted = [&c] {
        return std::make_tuple(c.android, c.pinnedOverride, c.reduceTransparency, c.increaseContrast,
                               c.flattensGroups, c.elevationShadow, c.imageFade, c.swiftUIImagePixelSnap,
                               c.rootRtl, c.noBackdrop, c.personality, c.glassTintAmount);
    };
    const auto before = painted();
    c.android = flags & 1;
    const bool explicitScheme = flags & 65536;
    c.pinnedOverride = explicitScheme ? (flags >> 18) & 3 : 0;
    c.reduceTransparency = flags & 4;
    c.increaseContrast = flags & 8;
    c.flattensGroups = flags & 256;
    c.elevationShadow = flags & 512;
    c.imageFade = flags & 8192;
    c.swiftUIImagePixelSnap = flags & 16384;
    c.rootRtl = flags & 32768;
    c.noBackdrop = flags & 2048;
    c.personality = personality;
    const auto& nextTarget = peach_paint::paintStrings[target];
    const bool nextEnabled = flags & 4096;
    if (nextEnabled != c.negctlEnabled || (nextEnabled && nextTarget != c.negctlTarget)) {
        invalidatePaintContext(flags);
        peach_paint::retainedChanged(-1);
    }
    c.negctlEnabled = nextEnabled;
    c.negctlTarget = nextTarget;
    c.glassTintAmount = glassTintAmount;
    if (painted() != before) peach_scene_invalidate_paint();
    peach_paint::setUnpinnedDark(flags & (explicitScheme ? 131072 : 2));
}

extern "C" int peach_scene_boundary_count();
extern "C" EMSCRIPTEN_KEEPALIVE void peach_scroll_retention(bool retain, bool rows) {
    auto& c = peach_paint::policyContext;
    c.retainContent = retain;
    c.rowRaster = rows;
    invalidatePaintContext(paintMode);
}
extern "C" void peach_scroll_transition(bool active) {
    auto& c = peach_paint::policyContext;
    if (std::exchange(c.transitionActive, active) != active && c.retainContent)
        invalidatePaintContext(paintMode);
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_scroll_paint_invalidates(int slot) {
    using namespace peach_paint;
    if (slot < 0 || !peach_scene_boundary_count()) return 0;
    bool hasVisible = false;
    bool promoted = true;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        if (policyRawText(child) || policyNoInkChild(child)) continue;
        hasVisible = true;
        if (!(nodeFacts(child).flags & kNodePromoted)) { promoted = false; break; }
    }
    if (hasVisible && promoted) return 0;
    if (!policyChild(slot) || (!policyContext.retainContent &&
        !policyStyle(slot, "_scrollPresentationOffsetY").defined())) return 1;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
        if (policyRawText(child) || !policyLayerHostReason(child)) return 1;
    return 0;
}

// true when every backdrop sampler inside root sits behind an opaque full-box
// surface painted earlier in the same subtree, with no live/external samplers
bool opaqueImageCoversBox(int slot, double offX, double offY, double rootW, double rootH) {
    const auto* rec = opaqueImageRecord(slot);
    if (!rec || !rec->live || !rec->image || !rec->image->isOpaque()) return false;
    const int imgFlags = static_cast<int>(rec->lanes[peach_image_paint::kFlags]);
    if (imgFlags & (peach_image_paint::kBlurred | peach_image_paint::kCapPatches |
                    peach_image_paint::kWireframe | peach_image_paint::kContentsCenter |
                    peach_image_paint::kPlaced | peach_image_paint::kSwiftSnap |
                    peach_image_paint::kMirrored | peach_image_paint::kMultiply))
        return false;
    if (rec->lanes[peach_image_paint::kAlpha] < 1 ||
        rec->lanes[peach_image_paint::kBlurRadius] != 0 ||
        rec->lanes[peach_image_paint::kTint + 3] >= 0)
        return false;
    for (int i = 0; i < 4; ++i)
        if (rec->lanes[peach_image_paint::kPad + i] != 0 ||
            rec->lanes[peach_image_paint::kRadii + i] > 0 ||
            rec->lanes[peach_image_paint::kSlices + i] > 0)
            return false;
    const double iw = rec->image->width(), ih = rec->image->height();
    const double recW = doubles(slot)[kWidth], recH = doubles(slot)[kHeight];
    if (iw <= 0 || ih <= 0 || recW <= 0 || recH <= 0) return false;
    constexpr double kEps = 1e-3;
    if (rec->boxWidth > 0 && rec->boxHeight > 0 &&
        (std::abs(rec->boxWidth - recW) > kEps || std::abs(rec->boxHeight - recH) > kEps))
        return false;
    const int mode = static_cast<int>(rec->lanes[peach_image_paint::kMode]);
    if (mode == peach_image::kRepeat) return false;
    double placeIn[26];
    std::copy_n(rec->lanes + peach_image_paint::kPlacement, 26, placeIn);
    placeIn[0] = mode;
    placeIn[2] = iw;
    placeIn[3] = ih;
    placeIn[4] = recW;
    placeIn[5] = recH;
    double placeOut[10];
    peach_image::place(placeIn, placeOut);
    const double left = offX + placeOut[4] + placeOut[5];
    const double top = offY + placeOut[6] + placeOut[7];
    return left <= kEps && top <= kEps &&
           left + placeOut[8] >= rootW - kEps && top + placeOut[9] >= rootH - kEps;
}

bool opaqueGradientCoversBox(int slot) {
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const int bits = i[kPaintBits];
    if ((i[kPaintKind] != kKindBox && i[kPaintKind] != kKindHost) || !(bits & kPaintGradient) ||
        d[kOpacity] != 1 ||
        d[kRadii] != 0 || d[kRadii + 1] != 0 || d[kRadii + 2] != 0 || d[kRadii + 3] != 0 ||
        (bits & (kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintFillBlend |
                 kPaintMixBlend | kPaintViewMask | kPaintMaskSamplesBackdrop |
                 kPaintMaskSeedsBackdrop)))
        return false;
    const auto& gradient = peach_style_store::gradientPainter(slot);
    if (!gradient || gradient->layers.empty() || gradient->tiled || gradient->hasBoxes ||
        gradient->hasTextClip || !peach_style_store::backgroundBlendModes(slot).empty())
        return false;
    for (const auto& layer : gradient->layers) {
        if (layer.style.type == peach_style_store::kGradMesh || layer.colors.size() < 2) continue;
        bool allOpaque = true;
        for (const SkColor4f& c : layer.colors) {
            if (c.fA < 1.0f) { allOpaque = false; break; }
        }
        if (allOpaque) return true;
    }
    return false;
}

bool nodeOwnOpaqueCoversBox(int slot, double offX, double offY, double rootW, double rootH) {
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (d[kOpacity] != 1 || peach_style_store::transformActive(slot) ||
        (i[kFlags] & (kTransform | kTransformStyle | kHoisted | kPortalView | kStickyHeader |
                      kPresentedBox | kDisplayContents | kSwiftUIOpacity)))
        return false;
    const int bits = i[kPaintBits];
    if (bits & (kPaintBlendLayer | kPaintMixBlend | kPaintViewMask |
                kPaintMaskSamplesBackdrop | kPaintMaskSeedsBackdrop))
        return false;
    constexpr double kEps = 1e-3;
    if (offX <= kEps && offY <= kEps &&
        offX + d[kWidth] >= rootW - kEps && offY + d[kHeight] >= rootH - kEps) {
        SkColor4f fill;
        if (opaqueBackground(slot, fill) || opaqueGradientCoversBox(slot)) return true;
    }
    return opaqueImageCoversBox(slot, offX, offY, rootW, rootH);
}

bool peach_walk::subtreeOccludesBackdrop(int root, bool ownCoverOnly) {
    using namespace peach_paint;
    using namespace peach_scene;
    if (root < 0) return false;
    const double rootW = doubles(root)[kWidth], rootH = doubles(root)[kHeight];
    if (!(rootW > 0 && rootH > 0)) return false;
    if (policyAdaptiveGlass(root) >= 0 || policySamplesItself(root, true)) return false;
    const bool rootClips = policyText(policyStyle(root, "overflow"), "hidden");
    auto& slots = peach_core_scene::sceneSlots();
    auto inSubtree = [&](int target) {
        for (int at = target; at >= 0; at = ints(at)[kParent]) {
            if (at == root) return true;
        }
        return false;
    };
    bool occluded = nodeOwnOpaqueCoversBox(root, 0, 0, rootW, rootH);
    constexpr double kEps = 1e-3;
    auto walk = [&](auto& self, int slot, double offX, double offY, bool trackOcc, int parentGlass) -> bool {
        const auto* rec = slots.record(slots.handle(slot));
        const bool childTrackBase = trackOcc && !(rec && rec->stacking.hasOrder);
        for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
            if (policyRawText(child)) continue;
            const auto& facts = nodeFacts(child);
            const double* cd = doubles(child);
            if ((facts.flags & (kNodeHidden | kNodeDetached)) || cd[kOpacity] == 0 ||
                policyText(policyStyle(child, "display"), "none"))
                continue;
            const auto& props = nodeProps(child);
            if (policyLiveImage(child) ||
                (props.get("__peachNativeSurfaceId").kind == kString &&
                 !policyTrue(props.get("__peachNativeSurfaceCapture"))))
                return false;
            const int mirror = policyMirrorSource(child);
            if (mirror >= 0 && !inSubtree(mirror)) return false;
            const double cx = offX + cd[kX], cy = offY + cd[kY];
            const int childGlass = policyAdaptiveGlassStep(child, parentGlass);
            if (policyReadsBackdrop(child) || childGlass >= 0) {
                if (!occluded) return false;
                if (!rootClips &&
                    (cx < -kEps || cy < -kEps ||
                     cx + cd[kWidth] > rootW + kEps || cy + cd[kHeight] > rootH + kEps))
                    return false;
            }
            const int32_t* ci = ints(child);
            const bool plainBox = childTrackBase && cd[kOpacity] == 1 &&
                !peach_style_store::transformActive(child) &&
                !(ci[kFlags] & (kTransform | kTransformStyle | kHoisted | kPortalView |
                                kStickyHeader | kPresentedBox | kDisplayContents | kSwiftUIOpacity)) &&
                !(ci[kPaintBits] & (kPaintBlendLayer | kPaintMixBlend | kPaintViewMask |
                                    kPaintMaskSamplesBackdrop | kPaintMaskSeedsBackdrop));
            if (!occluded && plainBox && nodeOwnOpaqueCoversBox(child, cx, cy, rootW, rootH))
                occluded = true;
            const bool clipsChild = (ci[kPaintBits] & kPaintClip) != 0 ||
                policyText(policyStyle(child, "overflow"), "hidden");
            const bool childTrack = plainBox &&
                (!clipsChild ||
                 (cx <= kEps && cy <= kEps &&
                  cx + cd[kWidth] >= rootW - kEps && cy + cd[kHeight] >= rootH - kEps));
            if (!self(self, child, cx - cd[kScrollX], cy - cd[kScrollY], childTrack, childGlass))
                return false;
        }
        return true;
    };
    // a clip's descendants may become independent backings in this promotion pass.
    return walk(walk, root, -doubles(root)[kScrollX], -doubles(root)[kScrollY], !ownCoverOnly,
                policyAdaptiveGlass(root));
}

extern "C" EMSCRIPTEN_KEEPALIVE double peach_paint_policy(int slot, int operation, int flags) {
    using namespace peach_paint;
    using namespace peach_scene;
    switch (operation) {
        case 0: return policyLayerHostReason(slot);
        case 1: return policyAutoRetainedBase(slot);
        case 2: return policyAutoRetained(slot);
        case 3: return policyScrollContent(slot);
        case 4:
            for (int current = policyParent(slot), depth = 0; current >= 0 && depth < 64;
                 current = policyParent(current), ++depth)
                if (policyKind(current, "scrollview")) return 1;
            return 0;
        case 5: return policySamplesBackdrop(slot);
        case 6: return policySamplesBackdrop(slot, true);
        case 7: return policyReadsBackdrop(slot);
        case 8: return policySamplesItself(slot, flags != 0);
        case 9: return policyAdaptiveGlass(slot, flags != 0);
        case 10: return policyGlassLabel(slot);
        case 11: return policyTextInputSubtree(slot);
        case 13: return 0;
        case 14: return paintNegctlMoves(slot);
        case 15: return peach_animation::liveStyle(slot);
        case 16: return paintOtherChildren(slot);
        case 17: return paintSwiftFrame(slot);
        case 18: return subtreeOccludesBackdrop(slot, flags != 0);
        case 100:
            setPinnedColorSchemeOverride(flags);
            return effectiveDark() ? 2 : 1;
        case 101:
            setUnpinnedDark(flags != 0);
            return effectiveDark() ? 2 : 1;
        case 102:
            return currentPaintEpoch();
        case 103:
            return effectiveDark() ? 2 : 1;
        case 104:
            syncClassificationContext(0, flags != 0);
            return 0;
        case 105:
            return policyContext.pinnedOverride ? policyContext.pinnedOverride : walkPinnedColorScheme();
    }
    peach_fatal("invalid native paint policy query");
}

#if !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_GUEST)
extern "C" void peach_wireframe_target(double target, int dark);
extern "C" int peach_wireframe_flags();
extern "C" int peach_image_kit_version();
#endif
extern "C" double peach_paint_epoch(int globalDark, int contrast, int pinned, int dark);

namespace peach_paint {
int walkPinnedColorScheme() { return walkPinnedScheme; }

bool effectiveDark() {
    if (policyContext.pinnedOverride) return policyContext.pinnedOverride == 2;
    if (walkPinnedScheme) return walkPinnedScheme == 2;
    return policyContext.unpinnedDark;
}

void syncPaintContext() {
    const bool dark = effectiveDark();
    policyContext.dark = dark;
    peach_paint_context(dark ? 2 : 0, policyContext.deviceScale);
}

double currentPaintEpoch() {
    const bool dark = effectiveDark();
    const bool pinned = policyContext.pinnedOverride != 0 || walkPinnedScheme != 0;
    return peach_paint_epoch(policyContext.unpinnedDark ? 1 : 0,
        policyContext.increaseContrast ? 1 : 0, pinned ? 1 : 0, dark ? 1 : 0);
}

void syncClassificationContext(double surfaceHandle, bool inPaintContext) {
    syncPaintContext();
#if !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_GUEST)
    // image preparation can refresh classification in the middle of a surface pass.
    if (surfaceHandle) peach_wireframe_target(surfaceHandle, policyContext.unpinnedDark ? 1 : 0);
    const int wf = peach_wireframe_flags();
    const double stamp = currentPaintEpoch();
    const double fontGen = static_cast<double>(
        peach_text::fontPaintGeneration(peach_text::widgetFontScope()));
    const double ckVer = static_cast<double>(peach_image_kit_version());
    classificationContext = {
        (wf & 1) | ((wf & 4) >> 1) | (policyContext.negctlEnabled ? 4 : 0) | (inPaintContext ? 8 : 0),
        stamp, 0, fontGen, ckVer, policyContext.deviceScale,
    };
#else
    (void)surfaceHandle;
    (void)inPaintContext;
#endif
}

void setPinnedColorSchemeOverride(int scheme) {
    policyContext.pinnedOverride = scheme;
    syncPaintContext();
}

void setUnpinnedDark(bool dark) {
    if (policyContext.unpinnedDark != dark) {
        policyContext.unpinnedDark = dark;
        peach_scene_invalidate_paint();
    }
    syncPaintContext();
}

ScopedPaintDevice::ScopedPaintDevice(bool enabled, bool android, double width, double height,
                                     double deviceScale) {
    if (!enabled) return;
    // an iPhone-only board already matches the host's iOS paint device and takes a single branch
    if (!android && !paintsAndroid && !policyContext.android) return;
    const double nextScale =
        android && deviceScale > 0 ? deviceScale : policyContext.deviceScale;
    const double nextWidth = width > 0 ? width : paintDevice.width;
    const double nextHeight = height > 0 ? height : paintDevice.height;
    const double nextPaintScale = deviceScale > 0 ? deviceScale : paintDevice.scale;
    if (android == paintsAndroid && android == policyContext.android &&
        nextScale == policyContext.deviceScale && nextWidth == paintDevice.width &&
        nextHeight == paintDevice.height && nextPaintScale == paintDevice.scale)
        return;
    active = true;
    prevPaintsAndroid = paintsAndroid;
    prevPersonality = paintPersonality;
    prevPolicyAndroid = policyContext.android;
    prevDeviceScale = policyContext.deviceScale;
    prevDeviceWidth = paintDevice.width;
    prevDeviceHeight = paintDevice.height;
    prevPaintDeviceScale = paintDevice.scale;
    paintsAndroid = android;
    paintPersonality = android ? 2 : 1;
    policyContext.android = android;
    policyContext.deviceScale = nextScale;
    paintDevice = {nextWidth, nextHeight, nextPaintScale};
    syncPaintContext();
}

ScopedPaintDevice::~ScopedPaintDevice() {
    if (!active) return;
    paintsAndroid = prevPaintsAndroid;
    paintPersonality = prevPersonality;
    policyContext.android = prevPolicyAndroid;
    policyContext.deviceScale = prevDeviceScale;
    paintDevice = {prevDeviceWidth, prevDeviceHeight, prevPaintDeviceScale};
    syncPaintContext();
}
}  // namespace peach_paint

namespace peach_paint {
void setWalkFonts(uintptr_t fonts) {
    walkFonts = reinterpret_cast<skia::textlayout::FontCollection*>(fonts);
#ifndef PEACH_STANDALONE_CORE
    if (walkFonts) peach_text::setFontCollection(sk_ref_sp(walkFonts));
#endif
}

int policyMirrorSource(int slot) {
    const auto& portal = policyStyle(slot, "_portalSourceTag");
    const auto& tag = portal.kind != kUndefined && portal.kind != kNull ? portal : policyStyle(slot, "_mirrorChildrenOf");
    return tag.kind == kNumber ? findPaintMirrorSource(slot, tag.number) : -1;
}
}
extern "C" void peach_border_read(int slot, int dark);
namespace peach_paint {
inline bool paintPotentialColor(const PaintValue& value) { return potentialPaintColor(value); }
inline bool paintVisibleAnimation(int slot) {
    if (paintVisibleAnimations.empty()) return false;
    const auto& node = nodeFacts(slot);
    return paintVisibleAnimations.count(std::make_tuple(node.surface, node.generation, node.tag)) != 0;
}
inline bool paintNegctlMoves(int slot) {
    const auto& id = nodeProps(slot).get("testID");
    if (id.kind != kString) return false;
    return !policyContext.negctlTarget.empty() ? id.text == policyContext.negctlTarget :
        !id.text.empty() && (id.text.size() < 5 || id.text.substr(id.text.size() - 5) != "-root");
}
// an ios group core animation flattens with its sublayers once its transform
// leaves the plane: at least two children under a transform that can
inline bool paintFlattens(int slot) {
    if (!policyContext.flattensGroups || !paintTransformLength(slot)) return false;
    using namespace peach_scene;
    const int first = ints(slot)[kFirstChild];
    return first >= 0 && ints(first)[kNextSibling] >= 0 &&
        peach_style_store::transformMayLeavePlane(slot);
}
}


std::vector<double>& paintInputRecord() { return paintStyleInput; }

extern "C" int* peach_paint_glass_owners(int slot);
extern "C" void peach_scene_drop_leaf(int slot);
extern "C" void peach_paint_leaf_prepare(int slot, int kind, double stamp, double fontGeneration, double ckVersion, double scale);
extern "C" void peach_paint_build_ink(int slot);
extern "C" void peach_paint_admission_stamp(int slot);
void peach_paint_admission_stamp_with(int slot, int8_t layerHost, int8_t clips);
extern "C" void peach_scene_bookkeeping_stamp(int slot);
extern "C" double peach_paint_generation();
extern "C" double peach_paint_floor();
namespace peach_walk {
void publishBoxInputs(int slot) {
#if !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_GUEST)
    constexpr unsigned geometryFamilies = 1u | 2u | 4u | 64u;
    if (peach_paint::nodeFacts(slot).clientInputs)
        peach_paint::samplePaintInputs(slot,
            peach_core_scene::styleFamiliesToSample(slot, geometryFamilies));
#endif
}
}
namespace peach_paint { int buildBoxPaint(int slot); }
extern "C" void peach_paint_classify(int slot) {
    if (!kClientPaintWalk) return;
    using namespace peach_paint;
    using namespace peach_scene;
    const auto context = classificationContext;
    const int flags = context.flags;
    const double paintStamp = context.paintStamp, fontGeneration = context.fontGeneration,
        ckVersion = context.ckVersion, scale = context.scale;
#ifdef PEACH_GUEST
    constexpr bool client = false;
#else
    const bool client = kClientPaintWalk && nodeFacts(slot).clientInputs;
#endif
    shadowBackdropWatch(slot,false);
#ifndef PEACH_GUEST
    if (client) {
        const int* owners = peach_paint_glass_owners(slot);
        const std::vector<int> glassOwners(owners + 1, owners + 1 + owners[0]);
        for (const int owner : glassOwners) peach_paint_glass_inputs_publish(owner);
        samplePaintNodeInputs(slot);
    }
#endif
    const auto result = peach_paint::classifyPaintWith(slot, [&] {
        if (client) publishBoxInputs(slot);
        return peach_paint::buildBoxPaint(slot);
    });
    if (result.kind == kKindText || result.kind == kKindImage || result.kind == kKindPicture) {
        if (result.kind != kKindImage || client)
            peach_paint_leaf_prepare(slot,result.kind,paintStamp,fontGeneration,ckVersion,scale);
        peach_paint_build_ink(slot);
    } else if (peach_text_input::ownsString(slot)) peach_scene_drop_leaf(slot);
    if (policyKind(slot,"scrollview") && (result.kind == kKindHost || result.kind == kKindBox) &&
        peach::scroll::prepare_chrome_at_rest(slot, policyContext.frameTime))
        tickIndicator(slot, policyContext.frameTime);
    const int prevKind = ints(slot)[kPaintKind];
    const_cast<int32_t*>(ints(slot))[kPaintKind] = result.kind;
    if (result.kind == kKindHost) {
        markHostKindSlot(slot, true);
        if (hostKindSlots.insert(slot).second) ++hostKindVersion;
    } else if (prevKind == kKindHost) {
        markHostKindSlot(slot, false);
        if (hostKindSlots.erase(slot)) ++hostKindVersion;
        peach_host_retire(slot);
    }
    const_cast<int32_t*>(ints(slot))[kPaintBits] = result.bits;
    paintNodeFacts[slot].classifiedDark = policyContext.dark;
    const_cast<double*>(doubles(slot))[kKindStamp] = client ? peach_paint_generation() :
        std::max(peach_paint_generation(), context.minGeneration);
    peach_scene_bookkeeping_stamp(slot);
    peach_paint_admission_stamp_with(slot, result.layerHost, result.clips);
    // an imported glass whose author never painted has no program until this realm authors it
    if (result.bits & kPaintGlass) {
        const bool nativeGlass = !peach_core_scene::controllerGlass(slot).empty();
        const bool missingReplayed = peach_core_scene::sceneReplayed(slot) &&
            !glassPrograms.hasProgram(slot, ints(slot)[kTag]);
        const bool authorsGlass = nativeGlass || (client ? (flags & 8) != 0
            : peach_core_scene::sceneImported(slot) &&
              (!peach_core_scene::sceneReplayed(slot) || missingReplayed));
        if (authorsGlass) peach_glass_author::author(slot);
    }
    paintNodeFacts[slot].censusReason = result.kind == kKindHost ? 1 : 0;
    const uint32_t pbits = styleFacts(slot).policyBits;
    paintNodeFacts[slot].backface = peach_style_store::visualBackfaceHidden(slot);
    paintNodeFacts[slot].pixelSnapped = (pbits & kPolicyPixelSnapped) != 0;
    paintNodeFacts[slot].displaced = (pbits & kPolicySdfDisplacement) != 0;
    // the drawing effect keeps its strokes at display resolution through a
    // transformed group, where core animation leaves the backing at one
    paintNodeFacts[slot].flatten = (pbits & kPolicyCoreAnimationWarp) ? kFlattenWarp :
        !paintFlattens(slot) ? 0 :
        (flags & 1) || policyTrue(nodeProps(slot).get("shouldRasterizeIOS")) ? kFlattenScreen : kFlattenPoints;
}

extern "C" void peach_border_read(int slot, int dark);
extern "C" int peach_gradient_layer_count(int slot);

namespace peach_paint {

bool paintClips(int slot) {
    return extentClipsChildren(slot,policyNumber(slot,peach_scene::kWidth),policyNumber(slot,peach_scene::kHeight));
}
inline bool paintAdmissionClips(int slot) { return paintClips(slot); }
inline bool paintOwnClip(int slot, bool clips) {
    return clips && peach_style_store::visualOutlineWidth(slot) <= 0 &&
        peach_style_store::boxShadowCount(slot) == 0;
}
inline int paintGradientCount(int slot) { return peach_gradient_layer_count(slot); }
bool paintHasRadius(int slot) {
    peach_border_read(slot,policyContext.dark);
    return peach_style_store::outputBuffer()[peach_style_store::kOutHasNonZeroRadius] != 0;
}
inline bool paintLegacyShadow(int slot, bool ownClip) {
    return policyContext.usesLegacyShadows() &&
        peach_style_store::paintsLegacyShadow(slot, policyContext.dark) &&
        (!ownClip || !peach_style_store::shadowCastsFromPath(slot, policyContext.dark) ||
         peach_style_store::borderHasShadowPath(slot));
}
// whether an image, an opaque gradient or an opaque color covers a clipping box edge to edge
bool filledToClip(int root) {
    using namespace peach_scene;
    namespace store = peach_style_store;
    const double width = policyNumber(root,kWidth), height = policyNumber(root,kHeight);
    const auto opaque = [&](int slot) {
        // a shadow is drawn before what casts it, so neither an image nor a gradient may be ready yet
        if (policyKind(slot,"image") || store::borderBox(slot,policyContext.dark).fill[3] >= 1) return true;
        if (paintGradientCount(slot) == 0) return false;
        auto& gradient = ensureGradientPainter(slot);
        gradient.set(slot,policyContext.dark);
        return !gradient.tiled &&
            std::any_of(gradient.layers.begin(), gradient.layers.end(), [](const auto& layer) {
                return layer.colors.size() > 1 && std::all_of(layer.colors.begin(), layer.colors.end(),
                    [](const SkColor4f& color) { return color.fA >= 1; });
            });
    };
    const auto fills = [&](auto&& fills, int parent, double left, double top, int depth) -> bool {
        for (int child = policyInteger(parent,kFirstChild); child >= 0; child = policyInteger(child,kNextSibling)) {
            if (policyRawText(child) || policyNumber(child,kOpacity) < 1 || (policyInteger(child,kFlags) & kTransform)) continue;
            const double x = left + policyNumber(child,kX), y = top + policyNumber(child,kY);
            if (x > 0.5 || y > 0.5 || x + policyNumber(child,kWidth) < width - 0.5 ||
                y + policyNumber(child,kHeight) < height - 0.5 || store::backdropSigma(child) > 0) continue;
            if (opaque(child)) return true;
            if (depth < 16 && fills(fills,child,x - policyNumber(child,kScrollX),y - policyNumber(child,kScrollY),depth + 1)) return true;
        }
        return false;
    };
    return width > 0 && height > 0 &&
        (opaque(root) || fills(fills,root,-policyNumber(root,kScrollX),-policyNumber(root,kScrollY),0));
}

inline bool paintShadowSilhouette(int slot, std::vector<int>& links) {
    using namespace peach_scene;
    namespace store = peach_style_store;
    // a material casts its own box; what the links cannot hold is then left out
    bool material = false, omitted = false;
    const auto visit = [&](auto&& visit, int parent, int depth) -> void {
        for (int child = policyInteger(parent,kFirstChild); child >= 0; child = policyInteger(child,kNextSibling)) {
            if (policyRawText(child)) {
                omitted = true;
                continue;
            }
            const auto mark = links.size();
            const auto link = [&]() -> bool {
                if (depth >= 16 || links.size() >= 64 * 3) return false;
                if (policyKind(child,"scrollview") && paintClips(child) && paintHasRadius(child)) {
                    links.insert(links.end(),{child,depth,4});
                    return true;
                }
                if (!policyKind(child,"view")) return false;
                if (policyStyle(child,"_liquidGlass").truthy()) {
                    links.insert(links.end(),{child,depth,1});
                    return true;
                }
                if (store::backdropSigma(child) > 0 && !policyStyle(child,"_tenantBlur").truthy()) {
                    links.insert(links.end(),{child,depth,2});
                    material |= policyNumber(child,kOpacity) != 0;
                    return true;
                }
                const bool clips = paintClips(child);
                const auto& blend = policyStyle(child,"mixBlendMode");
                // sizes settle after this, so the draw decides whether the clip or what is in it casts
                if (clips && !store::effectRecord(child).clips() && !policyStyle(child,"_tenantBlur").truthy() &&
                    !policyStyle(child,"_backdropColorMatrix").truthy() &&
                    (!blend.truthy() || policyText(blend,"normal"))) {
                    links.insert(links.end(),{child,depth,3});
                    const bool outside = omitted, blurred = material;
                    omitted = material = false;
                    visit(visit,child,depth + 1);
                    // the clip's own shape stands in for content the links cannot hold
                    if (omitted && !material) {
                        links[mark + 2] = 4;
                        omitted = false;
                    }
                    omitted |= outside;
                    material |= blurred;
                    return true;
                }
                if (policyStyle(child,"experimental_backgroundImage").truthy() ||
                    policyStyle(child,"_squircle").truthy() || policyStyle(child,"_tenantBlur").truthy() ||
                    policyStyle(child,"_backdropColorMatrix").truthy() ||
                    (blend.truthy() && !policyText(blend,"normal")) ||
                    !store::boxPaintsAtMostFill(child,child,child,child,child,
                        (clips ? 1 : 0) | (policyContext.usesLegacyShadows() ? 8 : 0) |
                        (policyContext.elevationShadow ? 16 : 0) | (policyContext.dark ? 32 : 0))) return false;
                if (store::borderFillVisible(child) ||
                    paintPotentialColor(policyStyle(child,"backgroundColor"))) {
                    const auto* fill = styleFacts(child).key(paintField("backgroundColor"));
                    if ((fill && !fill->staticShadowInput()) ||
                        store::borderBox(child,policyContext.dark).fill[3] < 1 || !paintOwnClip(child,clips)) return false;
                    links.insert(links.end(),{child,depth,1});
                    return true;
                }
                links.insert(links.end(),{child,depth,0});
                visit(visit,child,depth + 1);
                return true;
            };
            if (link()) continue;
            omitted |= policyNumber(child,kOpacity) != 0;
            links.resize(mark);
        }
    };
    visit(visit,slot,1);
    bool valid = !omitted || material, member = false;
    for (size_t i = 2; i < links.size(); i += 3) member |= links[i] != 0 && links[i] != 3;
    if (!valid || !member) links.clear();
    return valid && member;
}

}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_field_selection(int slot) {
    return paintFieldSelection(slot);
}

extern "C" EMSCRIPTEN_KEEPALIVE uint32_t peach_paint_node_flags(int slot) {
    return peach_paint::nodeFacts(slot).flags |
           (externalPaintSubtree(slot) ? peach_paint::kNodeExternalPaint : 0);
}

bool peach_paint::sourceHidden(int slot) {
    if (!(styleFacts(slot).policyBits & kPolicyPortalSourceHidden)) return false;
    const auto& hidden = policyStyle(slot, "_portalSourceHidden");
    if (!hidden.truthy()) return false;
#ifndef PEACH_STANDALONE_PAINT
    if (hidden.kind == kNumber && hidden.number == kHiddenAtScrollTop) {
        int scroll = -1;
        for (int at = ints(ints(slot)[kParent])[kFirstChild]; at >= 0 && at != slot; at = ints(at)[kNextSibling])
            scroll = at;
        if (scroll < 0 || !policyKind(scroll, "scrollview")) return false;
        const auto handle = peach_core_scene::sceneSlots().handle(scroll);
        const double inset = peach::scroll::sceneDragCandidate(handle, PEACH_PERSONALITY_IOS).inset_top;
        if (inset <= 0 || doubles(scroll)[kScrollY] + inset > 0.5) return false;
        // a list that starts inside the status bar's band rests with content under it (signatures, iOS 27.0)
        double bounds[4];
        return !peach_core_scene::readPresentedBounds(handle, bounds) ||
            bounds[1] + inset >= peach_core_scene::sceneDevice().safe_top - 0.5;
    }
#endif
    return true;
}

int peach_paint::paintNodeSkips(int slot, int display) {
    using namespace peach_paint;
    const auto& node = nodeFacts(slot);
    if (node.flags & (kNodeHidden | kNodeDetached)) return 1;
    if ((display >= 0 ? display : peach_style_store::visualDisplay(slot)) == 1) return 1;
    if (slot != sourceRootShown && sourceHidden(slot)) return 1;
    if (slot != filterInputRoot && (node.flags & kNodePromoted) &&
        (!(node.flags & kNodeLiveCapture) || node.kind == paintField("scrollview"))) return 2;
    return 0;
}

extern "C" int peach_paint_visible_read(uint32_t surface, double generation, int tag) {
    return paintVisibleAnimations.count(std::make_tuple(surface, generation, tag)) != 0;
}
extern "C" double peach_paint_visible_revision() {
    return paintVisibilityRevision;
}

extern "C" void peach_driver_mark(double id);

namespace {
const bool visibleAnimationHot = peach::shell::hot::add(peach::shell::hot::kVisibleAnimation,
    [](double action, double surface, double generation, double tag) -> double {
        if (action == 0) return paintVisibilityRevision;
        const auto key = std::make_tuple(static_cast<uint32_t>(surface), generation, static_cast<int>(tag));
        const auto found = paintVisibleAnimations.find(key);
        if (action == 1) return found != paintVisibleAnimations.end();
        if (action == 2) {
            if (found != paintVisibleAnimations.end())
                for (const double id : found->second) peach_driver_mark(id);
            return 0;
        }
        const double animation = peach::shell::hot::buffer()[0];
        if (action == 3) {
            auto [entry, first] = paintVisibleAnimations.try_emplace(key);
            entry->second.insert(animation);
            if (!first) return 0;
        } else {
            if (found == paintVisibleAnimations.end()) return 0;
            found->second.erase(animation);
            if (!found->second.empty()) return 0;
            paintVisibleAnimations.erase(found);
        }
        ++paintVisibilityRevision;
        return 1;
    });
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_key_owned(int slot, uint32_t field) {
    const auto* key = peach_paint::styleFacts(slot).key(field);
    return key && key->owned();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_scene_retained_changed(int slot) {
    peach_paint::retainedChanged(slot);
}

// a layout, transform, scroll, sticky or zoom write. intrinsic extent records
// key the box and bounds generation they read, so only retained geometry and
// backdrop proofs move
extern "C" EMSCRIPTEN_KEEPALIVE void peach_scene_bounds_changed(int slot) {
    peach_paint::retainedGeometryChanged(slot);
    peach_backdrop::invalidate(slot, true);
}

extern "C" void peach_scene_presentation_changed(int slot) {
    if (slot < 0 || slot >= static_cast<int>(retainedSites.size())) return;
    RetainedSite& site = retainedSites[slot];
    if (site.tag == ints(slot)[kTag]) site.presented = true;
}

extern "C" void peach_scene_child_order_changed(int parent) {
    peach_paint::childOrderChanged(parent);
}

#ifndef PEACH_STANDALONE_CORE
namespace peach_image_paint {
uint64_t liveDigest(int slot);
uint64_t liveDigestEpoch();
}
#endif


extern "C" double peach_scene_reader_reach(int slot) {
    return readerReach(slot);
}


// the simulated device: its personality, a peach_personality code
// (core/peach_core.h, whose peach_surface handle type this file cannot see),
// and its size in points and scale
extern "C" void peach_paint_set_device(int personality, double width, double height, double scale,
                                       [[maybe_unused]] const double* cornerRadii) {
    constexpr int kPersonalityAndroid = 2;
    paintsAndroid = personality == kPersonalityAndroid;
    paintPersonality = personality;
    paintDevice = {width, height, scale};
    peach_paint::policyContext.deviceScale = scale > 0 ? scale : 1.0;
    peach_paint::policyContext.android = paintsAndroid;
    peach_paint::syncPaintContext();
    if constexpr (kClientPaintWalk) {
        peach::scroll::set_chrome_device(personality, width, height, scale, cornerRadii);
    }
}

extern "C" bool peach_paint_ios_text_mask() {
    return paintPersonality == 1;
}

extern "C" __attribute__((weak)) void peach_set_constrained_memory(int);

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_device(const double* device) {
    peach_paint_set_device(device[0], device[1], device[2], device[3], device + 4);
    const int packed = static_cast<int>(device[8]);
    paintInterfaceOrientation = packed & 15;
    if (peach_set_constrained_memory) peach_set_constrained_memory((packed & 16) != 0 ? 1 : 0);
}

// paint a node's children at (childX, childY) as the renderer's child loop
// does, or with `self` the node itself as a layer composite draws its chunk,
// returning how many nodes this walk drew itself
// shared by the native paint walk and JavaScript's cull sites

namespace peach_walk {
std::vector<int32_t> excludedInput;
std::vector<MovedChild> movedChildren;
std::vector<uint8_t> presentationRead;
std::vector<peach_host::Chunk> recordedChunks;
std::vector<int32_t> recordedReport;
std::vector<PrewarmInvalidation> prewarmInvalidations;
double prewarmInvalidationOverflows = 0;
bool tracksPrewarmInvalidations = false;
}  // namespace peach_walk


extern "C" EMSCRIPTEN_KEEPALIVE void peach_source_projection_begin(SkCanvas* canvas) {
    sourceProjections.clear();
    sourceProjectionCanvas = canvas;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_source_projection_end() {
    drawingSourceProjections = true;
    for (const SourceProjection& source : sourceProjections) {
        if (!(source.opacity > 0)) continue;
        if (source.walk.damageId) damages.at(source.walk.damageId).overlayUnknown = true;
        SkCanvas* canvas = sourceProjectionCanvas;
        canvas->save();
        canvas->setMatrix(source.matrix);
        if (source.opacity < 1) canvas->saveLayerAlphaf(nullptr, source.opacity);
        Walk walk = source.walk;
        walk.canvas = canvas;
        walk.damage = source.walk.damage ? &source.damage : nullptr;
        walk.retainedStats = nullptr;
        // ancestor alpha is applied by the destination layer exactly once,
        // including ancestors whose ordinary draw folds alpha into a path.
        walk.pathAlpha = 1;
        walk.flags = (walk.flags | kWalkPortal | kWalkNoReplay | kWalkNoViewportCull) & ~kWalkRecording;
        walk.fadeNoReplay = false;
        walk.scissored = false;
        walk.collect = false;
        // the copy holds the scheme its visit pinned, which has since unpinned
        const int scheme = walk.scheme;
        walk.scheme = 0;
        const SchemePin pin(walk, scheme);
        visit(walk, source.slot, source.childX, source.childY, source.txOffX,
              source.txOffY, nullptr, source.pathGen, true);
        if (source.opacity < 1) canvas->restore();
        canvas->restore();
    }
    drawingSourceProjections = false;
    sourceProjectionCanvas = nullptr;
    sourceProjections.clear();
}

// the ids javascript stages for the next walk to leave out


// a recorded child that moves or repaints its paint parameters again within
// this long of its last change keeps changing: a resizing container
// relayouts its children every frame, a fade restyles one every frame

// 0 = absent, 1 = false, 2 = true


// the chunks a host record made and, for javascript's profile, each chunk's
// kind, child slot (-1 for a picture) and live reason

extern "C" EMSCRIPTEN_KEEPALIVE int* peach_walk_cull_counts() {
    return cullCounts;
}

extern "C" int peach_paint_mount_parent(int slot);



extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_prewarm_queue(int slot) {
    if (!tracksPrewarmInvalidations) return;
    constexpr size_t kPendingLimit = 4096;
    if (slot == -2 || prewarmInvalidations.size() == kPendingLimit) {
        prewarmInvalidations.clear();
        prewarmInvalidationOverflows++;
        return;
    }
    prewarmInvalidations.push_back({slot, slot >= 0 ? peach_scene_node_handle(slot) : 0});
}

// a negative root keeps no finished subtrees across slices.
bool peach_walk::admitPrewarmSlice(
        int root, bool realize, double stamp, double fonts,
        double dpr, double reachX, double reachY, double budgetMs, int requireProgress) {
    for (const auto& invalidation : prewarmInvalidations) {
        if (!invalidation.node || !peach_scene_node_valid(invalidation.node)) continue;
        for (int slot = invalidation.slot; slot >= 0; slot = peach_paint_mount_parent(slot))
            if (slot < static_cast<int>(prewarmDone.size())) prewarmDone[slot] = {};
    }
    prewarmInvalidations.clear();
    const double deadline = peach::wallClockNow() + budgetMs;
    prewarmPass = 0;
    if (root >= 0) {
        if (root >= static_cast<int>(prewarmSearches.size())) prewarmSearches.resize(root + 1);
        auto& search = prewarmSearches[root];
        const std::array<double, 6> version{
            stamp, fonts, prewarmInvalidationOverflows, dpr, reachX, reachY};
        if (search.tag != ints(root)[kTag] || search.version != version) {
            search = {ints(root)[kTag], ++nextPrewarmPass, version};
        }
        prewarmPass = search.pass;
    }
    prewarmRealize = realize;
    prewarmStopped = false;
    prewarmUnfinished = 0;
    prewarmSlice = {deadline, reachX, reachY, requireProgress != 0, !realize};
    return !prewarmPass || root >= static_cast<int>(prewarmDone.size()) ||
        prewarmDone[root].pass != prewarmPass || prewarmDone[root].tag != ints(root)[kTag];
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_glass_capture_clips_input(int count) {
    peach_capture::clips.resize(static_cast<size_t>(count) * 5);
    return peach_capture::clips.data();
}

extern "C" EMSCRIPTEN_KEEPALIVE int32_t* peach_paint_excluded_input(int count) {
    excludedInput.assign(count, -1);
    return excludedInput.data();
}

int recordHostChunks(int host, double childX, double childY, double dpr,
                     const std::function<int(SkCanvas*, int, double, double)>& walkChild);

int peach_paint_walk(
        SkCanvas* canvas, SkSurface* surface, int slot, int self, double childX, double childY,
        int flags, double txOffX, double txOffY, int hasClip, double clipLeft, double clipTop, double clipRight,
        double clipBottom, double dpr, int surfaceWidth, int surfaceHeight,
        double layoutVersion, double floor, double paintEpoch, double fontGeneration,
        int hasDamage, double damageLeft, double damageTop, double damageRight,
        double damageBottom, int damageId, double frameMs, double swiftUIOpacity,
        double deviceScale, double fonts,
        const std::shared_ptr<const std::vector<int32_t>>& excludedSlots,
        bool isolated) {
    paintInvalidationActive = true;
    peach_measure::Scope measure(peach_measure::kPaint);
    struct FontsScope {
        skia::textlayout::FontCollection* previous = callerFonts;
        ~FontsScope() { callerFonts = previous; }
    } fontsScope;
    if (fonts) {
        callerFonts = peach::lanePointer<skia::textlayout::FontCollection>(fonts);
#ifndef PEACH_STANDALONE_CORE
        if (callerFonts) peach_text::setFontCollection(sk_ref_sp(callerFonts));
#endif
    }
    peach_replay::Scope observation(frameMs, slot, !(flags & kWalkRecording));
    // one walk record per walk: its root, flags and counts, with the walk's
    // time and the part its javascript callbacks spent. a nested walk runs
    // inside a callback, so its time is also in its parent's callback time
    struct TraceScope {
        WalkTrace counts;
        WalkTrace* previous = walkTrace;
        int slot;
        int flags;
        double start = 0;
        TraceScope(int slot, int flags) : slot(slot), flags(flags) {
            if (!peach_trace::on(peach_trace::kWalk)) return;
            counts.depth = previous ? previous->depth + 1 : 0;
            start = peach::hostNow();
            walkTrace = &counts;
        }
        ~TraceScope() {
            if (walkTrace != &counts) return;
            walkTrace = previous;
            peach_trace::Record& record = peach_trace::push(peach_trace::kWalk, peach_trace::kWalkRun);
            record.i[0] = slot;
            record.i[1] = flags;
            record.i[2] = counts.visits;
            record.i[3] = counts.leaves;
            record.i[4] = counts.records;
            record.i[5] = counts.depth;
            record.d[0] = peach::hostNow() - start;
            record.d[1] = counts.callbackMs;
        }
    } traceScope(slot, flags);
    peach_classic_layout::sampleAll(frameMs);
    const int level = flags & (kWalkMaskedLevel | kWalkStretchLevel);
    const Clip damage = {damageLeft, damageTop, damageRight, damageBottom};
    Walk walk = {canvas, surface, flags & ~level, dpr, surfaceWidth / dpr, surfaceHeight / dpr,
                 layoutVersion, floor, paintEpoch, fontGeneration, hasDamage ? &damage : nullptr, 0,
                 paintsAndroid};
    const SchemePin inheritedScheme(walk, peach_paint::inheritedInterfaceStyle(slot));
    walk.swiftUIOpacity = static_cast<float>(swiftUIOpacity);
    walk.deviceScale = deviceScale;
    if (walk.swiftUIOpacity < 1) {
        walk.fadeNoReplay = !(walk.flags & kWalkNoReplay);
        walk.flags |= kWalkNoReplay;
    }
    walk.damageId = damageId;
    walk.frameMs = frameMs;
    if (flags & kWalkOwnBackground) {
        paintOwnBackground(walk, slot, childX, childY, self == 2);
        return 0;
    }
    if (kClientPaintWalk && (flags & kWalkOwnRefresh))
        return peach_paint::drawScrollRefresh(canvas, slot, childX, childY, txOffX, txOffY, refreshFrame(walk));
    if (flags & kWalkOwnGlass) {
        walk.flags &= ~kWalkOwnGlass;
        if (self == 2) {
            drawGlassContainerContent(walk, slot, childX, childY);
            return 0;
        }
        const double* d = doubles(slot);
        return recordGlassMember(walk, slot, childX, childY, txOffX, txOffY, childX - d[kScrollX],
                                 childY - d[kScrollY], 0, 0,
                                 std::max(ancestorGeneration(slot), d[kSelfGen]));
    }
    if (!excludedInput.empty()) {
        std::sort(excludedInput.begin(), excludedInput.end());
        walk.excluded = std::make_shared<const std::vector<int32_t>>(excludedInput);
        excludedInput.clear();
    }
    if (self) walk.root = slot;
    walk.excludedSlots = excludedSlots;
    if ((flags & kWalkPrewarm) && !prewarmSlice.reachCanvas) {
        // a flattened group still measures reach on the search canvas
        prewarmSlice.reachCanvas = canvas;
        prewarmSlice.reachDpr = dpr;
        prewarmSlice.viewRight = walk.viewRight;
        prewarmSlice.viewBottom = walk.viewBottom;
    }
    SkCanvas* target = peach_recorded::ProgramCanvas::target(canvas);
    const uintptr_t targetId = reinterpret_cast<uintptr_t>(target);
    if (!(flags & (kWalkAppMotion | kWalkRecording | kWalkPortal))) {
        releaseScrollBackings(targetId);
        releaseFrameTables(targetId);
    }
    double retainedStats[kCensusStats] = {};
    walk.retainedStats = retainedStats;
    struct RetainedScope {
        Walk* previous;
        bool previousMotionClip;
        explicit RetainedScope(Walk& current)
            : previous(retainedWalk), previousMotionClip(peach_box::gMotionClipActive) {
            retainedWalk = &current;
            peach_box::gMotionClipActive =
                (current.flags & kWalkAppMotion) && !(current.flags & (kWalkRecording | kWalkPrewarm));
            peach_backdrop::beginWalk();
            bumpHostOverflowClipEpoch();
        }
        ~RetainedScope() {
            retainedWalk = previous;
            peach_box::gMotionClipActive = previousMotionClip;
            peach_backdrop::beginWalk();
            bumpHostOverflowClipEpoch();
        }
    } retainedScope(walk);
    // a walk javascript starts onto a canvas of its own, such as a boundary's
    // recording for a host a strip or table reaches, draws none of that
    // raster: its nodes classify and draw into the recording it makes
    struct RasterScope {
        ScrollRaster* scroll = scrollRaster;
        TableRaster* table = tableRaster;
        SkCanvas* mask = maskRecordingCanvas;
        explicit RasterScope(SkCanvas* canvas) {
            if (canvas == scrollStripCanvas()) return;
            scrollRaster = nullptr;
            tableRaster = nullptr;
            maskRecordingCanvas = nullptr;
        }
        ~RasterScope() {
            scrollRaster = scroll;
            tableRaster = table;
            maskRecordingCanvas = mask;
        }
    } rasterScope(canvas);
    // a walk the clip does not bound in surface space (a boundary's recording,
    // a portal's included) culls nothing by damage. a portal draws to the
    // surface as the root does, and ink past the frame's clip stays as the
    // last frame left it
    if (hasDamage && (!(flags & kWalkNoViewportCull) ||
                      (damageId && (flags & kWalkPortal) && !(flags & kWalkRecording)))) {
        walk.scissored = true;
        if (flags & kWalkPortal) walk.portalScissorDepth = canvas->getSaveCount();
        walk.scissor = peach_damage::deviceScissor(damageLeft, damageTop, damageRight,
                                                   damageBottom, dpr);
    }
    double pathGen = 0;
    for (int at = self ? ints(slot)[kParent] : slot; at >= 0; at = ints(at)[kParent]) {
        pathGen = std::max(pathGen, doubles(at)[kSelfGen]);
    }
    Clip clip = {clipLeft, clipTop, clipRight, clipBottom};
#if defined(__APPLE__)
    if (const auto* capture = peach_paint::cssBackdropCapture;
        hasClip && capture && capture->target == canvas->getSurface()) {
        const auto& pixels = capture->screenPixels;
        clip = {std::max(clip.left, (pixels.left() - 1) / dpr),
                std::max(clip.top, (pixels.top() - 1) / dpr),
                std::min(clip.right, (pixels.right() + 1) / dpr),
                std::min(clip.bottom, (pixels.bottom() + 1) / dpr)};
    }
#endif
    const Clip* walkClip = hasClip ? &clip : nullptr;
    const auto finish = [&](int drawn) {
        if (slot >= 0 && !(flags & (kWalkRecording | kWalkPrewarm)) && !isolated &&
            target == canvas && canvas->getSurface() == glassPrograms.surface()) {
            frameWalkedRoots.push_back(slot);
        }
        lastFlatDep = walk.flatDep ? 1 : 0;
        std::copy(retainedStats, retainedStats + kCensusStats, lastRetainedStats);
        for (int at = 0; at < kCensusStats; at++) retainedCensusTotals[at] += retainedStats[at];
        return drawn;
    };
    if (int tableDrawn = 0; runFrameTableWalk(walk, canvas, target, targetId, slot, self, level,
            childX, childY, txOffX, txOffY, flags, hasClip, clipLeft, clipTop, clipRight,
            clipBottom, dpr, surfaceWidth, surfaceHeight, layoutVersion, floor, paintEpoch,
            fontGeneration, isolated, walkClip, pathGen, tableDrawn)) {
        return finish(tableDrawn);
    }
#if defined(__APPLE__)
    if (self && peach_paint::cssForegroundCapture == slot) {
        const SourceRootPose pose(slot);
        pose.classify(walk);
        walk.flattened = slot;
        visit(walk, slot, childX, childY, txOffX, txOffY, walkClip, pathGen, true);
        return finish(walk.drawn);
    }
#endif
    const bool isolatedWalk = kClientPaintWalk && isolated;
    if (isolatedWalk && self) {
        walkFilterInput(walk, slot, childX, childY, txOffX, txOffY, walkClip, pathGen);
    } else if (isolatedWalk) {
        walkContentSize(walk, slot, txOffX, txOffY, pathGen);
    } else if (self) {
        visit(walk, slot, childX, childY, txOffX, txOffY, walkClip, pathGen, true);
    } else {
        walkLevel(walk, slot, level, childX, childY, txOffX, txOffY, walkClip, pathGen);
    }
    return finish(walk.drawn);
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_walk_retained_census() {
    return lastRetainedStats;
}

void peach_paint::appendRetainedCensus(std::string& out) {
    peach::diagnostics::appendCounters(out, kRetainedCensusNames, retainedCensusTotals);
}

// whether the last walk painted a node with a css blend mode
extern "C" EMSCRIPTEN_KEEPALIVE int peach_walk_flat_dep() { return lastFlatDep; }

// the replayed host moves every walk has settled
extern "C" EMSCRIPTEN_KEEPALIVE int peach_walk_host_moves() { return hostMoves; }

extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_backing_count() { return backings.images(); }

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_backings_clear(SkCanvas* canvas) {
    if (canvas) backings.clearFor(canvas);
    else {
        backings.clear();
        // drop captured images before graphite purges, keeping authored programs and live tenants.
        glassPrograms.frame(nullptr, 0, 1, 0);
        glasses.inks().clear();
        glassBackdropCache.clear();
        glassBlurSurfaces.clear();
        glassMaterial.clear();
        variableBlur.clear();
        peach_uikit_glass::SdfDisplacementDraw::clearCache();
        damages.dropAllBases();
        peach_box_clear_shadow_masks();
        clearRimShadowImages();
    }
    const uintptr_t targetId = reinterpret_cast<uintptr_t>(canvas);
    releaseScrollBackings(targetId);
    releaseFrameTables(targetId);
    for (auto& records : retainedPaints) {
        for (const auto& record : records) {
            if (!canvas || record->stillKey.canvas == canvas) {
                if (record->still.image) releaseStill(*record);
                else record->stillKey = {};
                record->stillFrames = 0;
            }
            clearRetainedOverview(*record, canvas);
        }
    }
}

// whether a walk drew a motion image since the last call, so the surface
// repaints exactly when its app motion ends. accumulator `damageId` keeps the
// draws' bounds for that repaint
extern "C" EMSCRIPTEN_KEEPALIVE int peach_walk_motion_take(int damageId) {
    const bool drawn = motionDrawn;
    if (drawn && damageId) peach_damage::unite(damages.at(damageId).motion, motionBounds);
    motionDrawn = false;
    motionBounds = {};
    return drawn ? 1 : 0;
}


namespace peach_paint { sk_sp<SkRuntimeEffect> uiMaterialEffect(); }

// the uikit glass material's effects in a fixed order, for graphite's
// known-effect list: capture, downsample, material, tint, highlight, vibrant,
// variable blur, soft glass, outer warp, continuous fill, adaptive foreground,
// material state, material crossfade, material tint.
extern "C" EMSCRIPTEN_KEEPALIVE const char* peach_runtime_effect_source(SkRuntimeEffect* effect) {
    return effect->source().c_str();
}

// append factory indices; javascript retains each serialized known-effect slot
sk_sp<SkRuntimeEffect> peach_walk::uikitGlassEffect(int index) {
    if (index == 53) return peach_uikit_glass::flatInteriorEffect();
    if (index >= 48 && index <= 52) {
        const sk_sp<SkRuntimeEffect> fused[] = {
            peach_uikit_glass::effects().fusedMaterial,
            peach_uikit_glass::cornerEffects().fusedMaterial,
            peach_uikit_glass::groupEffects().fusedMaterial,
            peach_uikit_glass::popoverEffects().fusedMaterial,
            peach_uikit_glass::fieldEffects().fusedMaterial};
        return fused[index - 48];
    }
    if (index == 45) return peach::stretch::effect();
    if (index == 46) return peach_wireframe::effect(0);
    if (index >= 40 && index <= 44) {
        const auto& corner = peach_uikit_glass::cornerEffects();
        const sk_sp<SkRuntimeEffect> shapes[] = {
            corner.material, corner.tint, corner.highlight, corner.outerWarp, corner.interactionGlow};
        return shapes[index - 40];
    }
    if (index >= 33 && index <= 36) {
        const auto& field = peach_uikit_glass::fieldEffects();
        const sk_sp<SkRuntimeEffect> shapes[] = {
            field.material, field.tint, field.highlight, field.interactionGlow};
        return shapes[index - 33];
    }
    if (index >= 28 && index <= 32) {
        const auto& group = peach_uikit_glass::groupEffects();
        const sk_sp<SkRuntimeEffect> shapes[] = {
            group.material, group.tint, group.highlight, group.outerWarp, group.interactionGlow};
        return shapes[index - 28];
    }
    if (index >= 19 && index <= 22) {
        const auto& popover = peach_uikit_glass::popoverEffects();
        const sk_sp<SkRuntimeEffect> shapes[] = {
            popover.material, popover.tint, popover.highlight, popover.outerWarp};
        return shapes[index - 19];
    }
    switch (index) {
        case 47: return peach_paint::uiMaterialEffect();
        case 25: return peach_uikit_glass::sdfUnionEffect();
        case 26: return peach_uikit_glass::sampledSdfWarpEffect();
        case 27: return peach_uikit_glass::SdfField::kernelEffect();
        case 23: return peach_uikit_glass::effects().interactionGlow;
        case 24: return peach_uikit_glass::popoverEffects().interactionGlow;
        case 14: return peach_glass::containerBodyEffect();
        case 15: return peach_glass::containerEdgeEffect();
        case 16: return peach_glass::refractionLensEffect();
        case 17: return peach_glass::refractionEndsEffect();
        case 18: return peach_glass::lensFoldEffect();
        case 37: return sk_ref_sp(peach_glass::boxDownsample());
        case 38: return sk_ref_sp(peach_glass::smallGaussian());
        case 39: return peach_backdrop::opacityEffect();
    }
    const peach_uikit_glass::Effects& fx = peach_uikit_glass::effects();
    const sk_sp<SkRuntimeEffect> all[] = {
        fx.capture, fx.downsample, fx.material, fx.tint, fx.highlight,
        fx.vibrant, fx.variableBlur, peach_soft_glass::effect(), fx.outerWarp,
        peach_uikit_glass::continuousFillEffect(), peach_glass::adaptiveForegroundEffect(),
        peach_glass::materialStateEffect(), peach_glass::materialCrossfadeEffect(),
        peach_glass::materialTintEffect()};
    return index >= 0 && index < 14 ? all[index] : nullptr;
}

// a leaf javascript draws under adaptive glass: `picture`, the leaf recorded
// in the canvas's space, played onto `canvas` through `shader`, the leaf's
// ink, as the walk inks its leaves; `text` is 1 for a leaf holding text,
// whose layer spans left, top, right and bottom
extern "C" EMSCRIPTEN_KEEPALIVE void peach_ink_draw_picture(double canvas, double picture,
                                                           double shader, int text,
                                                           float left, float top,
                                                           float right, float bottom) {
    SkCanvas* target = peach::lanePointer<SkCanvas>(canvas);
    const SkPicture* leaf = peach::lanePointer<SkPicture>(picture);
    const SkRect layer = SkRect::MakeLTRB(left, top, right, bottom);
    Inked inked(target, sk_ref_sp(peach::lanePointer<SkShader>(shader)),
                text ? &layer : nullptr);
    inked.canvas()->drawPicture(leaf);
}


// the record of one extendedVisit over the paragraph (paragraph_visitor.h),
// valid until the next call; the reader takes over each run's font
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_paragraph_visit(
        skia::textlayout::Paragraph* paragraph) {
    return peach_paint::paragraphExtendedVisit(*paragraph);
}

// the canvas of the leaf javascript is drawing for the walk: a native mask,
// scroll strip or frame recording, borrowed for one visit
extern "C" EMSCRIPTEN_KEEPALIVE SkCanvas* peach_walk_leaf_canvas() { return clientLeafCanvas; }

// the runtime effects the gpu pipeline warms, each as one reference the
// caller adopts
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_ink_effect() { return inkEffect().release(); }
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_legacy_vibrancy_effect(int dark) {
    return legacyVibrancyEffect(dark != 0).release();
}
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_blend_effect(int kind) {
    return blendEffect(kind).release();
}
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_uikit_glass_effect(int index) {
    return uikitGlassEffect(index).release();
}
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_symbol_effect() {
    return peach_symbol::effect().release();
}
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_android_ripple_effect() {
    return peach_android_ripple::effect().release();
}
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_android_elevation_effect() {
    return peach_android_elevation::effect().release();
}



// make a css inline box paint on its lines: `count` rects of x, y, width and
// height; 0 paints it as one box
extern "C" void peach_scene_set_inline_fragments(int slot, const double* rects,
                                                                     int count) {
    if (slot < 0) return;
    if (slot >= static_cast<int>(inlineFragments.size())) {
        if (!count) return;
        inlineFragments.resize(slot + 1);
    }
    std::vector<std::array<double, 4>> pieces(count);
    for (int at = 0; at < count; at++)
        pieces[at] = {rects[4 * at], rects[4 * at + 1], rects[4 * at + 2], rects[4 * at + 3]};
    if (pieces == inlineFragments[slot]) return;
    peach_paint::retainedChanged(slot);
    inlineFragments[slot] = std::move(pieces);
}

// make a view's glass rim the one drawLiquidGlassEdge draws; `set` 0 clears it
extern "C" void peach_scene_set_glass_edge(int slot, int set, double radius,
                                                               double angle, double intensity,
                                                               double opacity) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    if (slot >= static_cast<int>(glassEdges.size())) {
        if (!set) return;
        glassEdges.resize(slot + 1);
    }
    glassEdges[slot] = {set != 0, radius, angle, intensity, opacity};
}

// make a view's ripple the one javascript's drawNodeImpl draws; `set` 0 clears it
extern "C" void peach_scene_set_android_ripple(
        int slot, int set, double width, double height, double touchX, double touchY,
        double progress, double phase, double density, float r, float g, float b, float a) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    if (slot >= static_cast<int>(androidRipples.size())) {
        if (!set) return;
        androidRipples.resize(slot + 1);
    }
    androidRipples[slot] = {set != 0, width, height, touchX, touchY, progress, phase, density,
                            {r, g, b, a}};
}

// make a view's switch the one javascript's drawNodeImpl draws; `set` 0 clears it
extern "C" void peach_scene_set_android_switch(
        int slot, int set, double position, double density, int checked, int rtl, float trackR,
        float trackG, float trackB, float trackA, float thumbR, float thumbG, float thumbB,
        float thumbA) {
    if (slot < 0) return;
    peach_paint::retainedChanged(slot);
    if (slot >= static_cast<int>(androidSwitches.size())) {
        if (!set) return;
        androidSwitches.resize(slot + 1);
    }
    androidSwitches[slot] = {set != 0,
                             position,
                             density,
                             checked != 0,
                             rtl != 0,
                             {trackR, trackG, trackB, trackA},
                             {thumbR, thumbG, thumbB, thumbA}};
}

// a glass rim javascript draws on a node it paints itself
extern "C" EMSCRIPTEN_KEEPALIVE void peach_box_glass_edge(SkCanvas* canvas, double dpr,
                                                         double deviceScale, double x, double y,
                                                         double w, double h, double radius,
                                                         double angle, double intensity,
                                                         double opacity) {
    paintGlassEdge(canvas, dpr, deviceScale, x, y, w, h, radius, angle, intensity, opacity);
}


extern "C" EMSCRIPTEN_KEEPALIVE void peach_scene_drop_leaf(int slot) {
    if (slot < 0) return;
    peach_replay::forget(slot);
    if (kClientPaintWalk && ints(slot)[kTag] < 0) {
        glassPrograms.drop(slot);
        peach_glass_container::drop(slot);
        if (!peach_paint::glassContainerFacts.empty()) peach_paint::glassContainerFacts.erase(slot);
        peach_glass_author::retire(slot);
        forgetGlassPublication(slot);
    }
    peach_paint::retainedChanged(slot);
    if (slot < static_cast<int>(texts.size()) && texts[slot]) texts[slot].reset();
    if (slot < static_cast<int>(images.size()) && images[slot]) images[slot].reset();
#ifndef PEACH_STANDALONE_CORE
    liveImages.erase(slot);
#endif
    if (slot < static_cast<int>(pictures.size())) {
        auto& p = pictures[slot];
        if (p.live || p.picture || p.painter || p.wireRevision >= 0) p = PictureRecord{};
    }
}



extern "C" void peach_scene_bookkeeping_admission(int slot, int present);
extern "C" double peach_paint_generation();
extern "C" double peach_paint_floor();
namespace peach_paint {
namespace {
bool g_retirePaintExtras = true;
}
void retirePaintAdmissionBatch(bool begin) {
    g_retirePaintExtras = !begin || peach_backdrop_membership_has_any() ||
                          peach_activity_indicator::hasAnyPaint() || !filters.empty() ||
                          !materials.empty() || !inks.empty() || !glassEdges.empty() ||
                          !fadingEdges.empty() || !slotBlenders.empty() ||
                          !slotBackdropMatrix.empty() || !androidRipples.empty() ||
                          !androidSwitches.empty() || !inlineFragments.empty() ||
                          !variableBlurs.empty() || peach_glass_morph_frame::hasAny();
}
void retirePaintAdmission(int slot) {
    if (slot < 0) return;
    dropPaintAdmission(slot);
    if (paintInvalidationActive) retirePaintExtents(slot);
    peach_backdrop::retireDependencies(slot);
    if (!g_retirePaintExtras) return;
    peach_backdrop_membership(slot, true);
    peach_activity_indicator::retirePaint(slot);
    if (auto* filter = filterRecord(slot)) {
        if (filter->foregroundWhiteMix > 0) setForegroundWhiteMix(slot, 0);
        *filter = {};
    }
    if (!variableBlurs.empty()) variableBlurs.erase(slot);
    clearMaterialRecord(slot);
    if (slot < static_cast<int>(inks.size()) &&
        (inks[slot].glass >= 0 || inks[slot].label != 0)) {
        peach_scene_set_ink(slot, -1, 0, 0);
    }
    if (slot < static_cast<int>(glassEdges.size()) && glassEdges[slot].set)
        glassEdges[slot] = {};
    if (slot < static_cast<int>(fadingEdges.size()) && fadingEdges[slot].edges)
        fadingEdges[slot] = {};
    if (slot < static_cast<int>(slotBlenders.size()) && slotBlenders[slot])
        slotBlenders[slot].reset();
    if (slot < static_cast<int>(slotBackdropMatrix.size()) && slotBackdropMatrix[slot])
        slotBackdropMatrix[slot] = false;
    if (slot < static_cast<int>(androidRipples.size()) && androidRipples[slot].set)
        androidRipples[slot] = {};
    if (slot < static_cast<int>(androidSwitches.size()) && androidSwitches[slot].set)
        androidSwitches[slot] = {};
    if (slot < static_cast<int>(inlineFragments.size()) && !inlineFragments[slot].empty())
        inlineFragments[slot].clear();
    peach_glass_morph_frame::retire(slot);
}
bool hasAnyPaintAdmission() {
    return !paintAdmissions.empty() || g_retirePaintExtras || hasPaintExtents() ||
           peach_backdrop::hasDependencies();
}
}
extern "C" int peach_paint_admission_matches(int slot) {
#ifndef PEACH_GUEST
    if (kClientPaintWalk && peach_paint::nodeFacts(slot).clientInputs)
        peach_paint::samplePaintNodeInputs(slot);
#endif
    return peach_paint::paintAdmissionMatches(slot);
}
extern "C" void peach_paint_admission_drop(int slot) {
    peach_paint::dropPaintAdmission(slot);
}
void peach_paint_admission_stamp_with(int slot, int8_t layerHost, int8_t clips) {
    const bool present = peach_paint::stampPaintAdmission(slot, layerHost, clips);
    peach_scene_bookkeeping_admission(slot,present);
    const_cast<double*>(doubles(slot))[peach_scene::kPaintInputStamp] =
        present ? peach_paint_generation() : -1;
}
extern "C" void peach_paint_admission_stamp(int slot) {
    peach_paint_admission_stamp_with(slot, -1, -1);
}
extern "C" int* peach_paint_glass_owners(int slot) {
    using namespace peach_paint;
    static std::vector<int> owners;
    owners.assign(1,0);
    if (policyStyle(slot,"_glassContainer").truthy()) owners.push_back(slot);
    if (policyStyle(slot,"_liquidGlass").truthy() && policyStyle(slot,"_glassEffectId").truthy()) {
        for (int parent = policyParent(slot); parent >= 0; parent = policyParent(parent)) {
            if (!policyStyle(parent,"_glassContainer").truthy()) continue;
            owners.push_back(parent);
            break;
        }
    }
    owners[0] = owners.size() - 1;
    return owners.data();
}

extern "C" uintptr_t peach_anim_values(int id);
namespace peach_paint {
double paintBoundScalar(int slot, int program, int index, int lane) {
    return lane >= 0 ? peach_scene::scene_doubles[slot * peach_scene::kF64Stride + lane] :
        reinterpret_cast<const double*>(peach_anim_values(program))[index];
}
inline double paintDecorationNumber(const PaintValue& value, double fallback) {
    return value.kind == kUndefined || value.kind == kNull ? fallback : value.numericValue();
}
void preparePaintDecorations(int slot) {
    const uint32_t pbits = styleFacts(slot).policyBits;
    if (!(pbits & (kPolicyActivityIndicator | kPolicySkipFillEffect)) &&
        !peach_activity_indicator::hasPaint(slot) && !glassEdge(slot) &&
        !androidRipple(slot) && !androidSwitch(slot))
        return;
    const auto& indicator = policyStyle(slot,"_peachActivityIndicator");
    if (indicator.defined()) peach_activity_indicator::setPaint(slot, indicator);
    else peach_activity_indicator::retirePaint(slot);
    const auto& edge = policyStyle(slot,"_liquidGlassEdge");
    if (edge.truthy() || glassEdge(slot))
        peach_scene_set_glass_edge(slot,edge.truthy(),
            paintDecorationNumber(edge.get("cornerRadius"),16),
            paintDecorationNumber(edge.get("lightAngle"),135),
            paintDecorationNumber(edge.get("lightIntensity"),0.7),
            paintDecorationNumber(edge.get("opacity"),1));
    const auto color = [](const PaintValue& value, int component) {
        const int at = (policyContext.dark ? 4 : 0) + component;
        return value.kind == kArray && at < static_cast<int>(value.elements.size()) ? value.elements[at].numericValue() : 0;
    };
    const auto& ripple = policyStyle(slot,"_androidRipple");
    if (ripple.truthy() || androidRipple(slot)) {
        const auto& rgba = ripple.get("color");
        peach_scene_set_android_ripple(slot,ripple.truthy(),
            ripple.get("width").numericValue(),ripple.get("height").numericValue(),
            ripple.get("touchX").numericValue(),ripple.get("touchY").numericValue(),
            ripple.get("progress").numericValue(),ripple.get("phase").numericValue(),
            ripple.get("density").numericValue(),color(rgba,0),color(rgba,1),color(rgba,2),
            std::floor(color(rgba,3) * 255 * ripple.get("alpha").numericValue() + 0.5) / 255);
    }
    const auto& sw = policyStyle(slot,"_androidSwitch");
    if (sw.truthy() || androidSwitch(slot)) {
        const auto& track = sw.get("trackColor");
        const auto& thumb = sw.get("thumbColor");
        peach_scene_set_android_switch(slot,sw.truthy(),sw.get("position").numericValue(),
            sw.get("density").numericValue(),sw.get("checked").truthy(),sw.get("rtl").truthy(),
            color(track,0),color(track,1),color(track,2),color(track,3),
            color(thumb,0),color(thumb,1),color(thumb,2),color(thumb,3));
    }
}
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_paint_decoration(
        int slot, SkCanvas* canvas, double x, double y, double width, double height, int dark) {
    peach_paint::policyContext.dark = dark != 0;
    peach_paint::preparePaintDecorations(slot);
    if (const auto* ripple = androidRipple(slot)) paintAndroidRipple(canvas,*ripple,x,y,width,height);
    else if (const auto* sw = androidSwitch(slot)) paintAndroidSwitch(canvas,*sw,x,y,width,height);
    else if (peach_activity_indicator::hasPaint(slot))
        peach_activity_indicator::drawPaint(slot, canvas, x, y, width, height,
            peach_paint::policyContext.frameTime, dark != 0);
}
namespace peach_paint {

void preparePaintDecorations(int slot);



extern "C" void peach_paint_flush_memo(int active) {
    if (active) peach_paint::flushScrollMemo.begin();
    else peach_paint::flushScrollMemo.end();
}

int buildBoxPaint(int slot) {
    using namespace peach_scene;
    const bool dark = policyGlassDark(slot);
    const double w = policyNumber(slot,kWidth), h = policyNumber(slot,kHeight);
    const auto* sfPtr = findStyleFacts(slot);
    const auto* derived = peach_style_store::authoredDerivedStyles(slot);
    constexpr uint32_t kComplexBoxPolicyBits =
        kPolicyLiquidGlass | kPolicyTenantBlur | kPolicyHasTransform |
        kPolicyBackdropFilter | kPolicyBackdropGroupCapture | kDecorationInk;
    const uint32_t pbits = sfPtr ? sfPtr->policyBits : 0u;
    if (!(pbits & kComplexBoxPolicyBits) &&
        peach_style_store::slotStyleFamilyMask(slot) == 0 &&
        !peach_glass_any_recorded() && !cssHasBackdropFilter(slot) &&
        (!materialRecord(slot) || !(materialRecord(slot)->flags & kMaterialVariable))) {
        const bool hasBorderOrVisual = derived && (derived->border || derived->visual);
        const bool clips = paintClips(slot);
        const bool ownClip = clips && (!derived || !derived->visual ||
            peach_style_store::visualOutlineWidth(slot) <= 0);
        int blendFlags = (clips ? 8 : 0) | (dark ? 16 : 0);
        if (hasBorderOrVisual) {
            if (!(kClientPaintWalk && peach_wireframe::state().structural) && policyKind(slot, "view") &&
                !policyChild(slot) && !paintOtherChildren(slot) &&
                !(nodeFacts(slot).flags & kNodeTextContent))
                blendFlags |= 1;
            if (peach_style_store::borderFillVisible(slot)) blendFlags |= 2;
        }
        int bits = (clips ? kPaintClip : 0) |
            peach_scene_build_blend(slot, slot, slot, slot, slot, slot, blendFlags) |
            (hasBorderOrVisual && peach_style_store::borderHasFill(slot) ? kPaintFill : 0) |
            peach_scene_build_box(slot, slot, slot, -1,
                (clips ? kBoxClips : 0) | (ownClip ? kBoxClipsOwnLayer : 0) | (dark ? kBoxDark : 0), w, h);
        if (nodeFacts(slot).flags & kNodeFillInMask) bits &= ~kPaintFill;
        if (slot < static_cast<int>(filters.size()) && filters[slot].active)
            preparePaintFilter(slot, dark);
        if (peach_activity_indicator::hasPaint(slot) || glassEdge(slot) ||
            androidRipple(slot) || androidSwitch(slot))
            preparePaintDecorations(slot);
        if (peach_glass_tint::at(slot)) peach_glass_tint::build(slot);
        return bits;
    }
    auto plan = planBoxPaint(slot);
    const bool transform = (pbits & kPolicyHasTransform) != 0;
    const bool hasGlass = (pbits & kPolicyLiquidGlass) || peach_glass_recorded(slot);
    int bits = (plan.clips ? kPaintClip : 0) |
        (!policyContext.noBackdrop && hasGlass ? kPaintGlass : 0);
    bits |= peach_scene_build_blend(slot,slot,slot,slot,slot,slot,
        (!(kClientPaintWalk && peach_wireframe::state().structural) && policyKind(slot,"view") && !policyChild(slot) &&
         !paintOtherChildren(slot) && !(nodeFacts(slot).flags & kNodeTextContent) ? 1 : 0) |
        (peach_style_store::borderFillVisible(slot) ? 2 : 0) |
        (plan.gradient ? 4 : 0) | (plan.clips ? 8 : 0) | (dark ? 16 : 0));
    if (plan.gradient) {
        peach_scene_build_gradient(slot,slot,dark);
        bits |= kPaintGradient;
    }
    if (!plan.gradient && peach_style_store::borderHasFill(slot)) bits |= kPaintFill;
    bits |= peach_scene_build_box(slot,slot,slot,transform ? slot : -1,
        (plan.clips ? kBoxClips : 0) | (plan.ownClip ? kBoxClipsOwnLayer : 0) |
        (dark ? kBoxDark : 0) | (plan.gradient ? kBoxGradient : 0) | (transform ? kBoxTransform : 0),w,h);
    if (plan.material || cssHasBackdropFilter(slot)) bits |= kPaintMaterial;
    if (pbits & kPolicySkipFillEffect) bits &= ~(kPaintFill | kPaintGradient);
    if (nodeFacts(slot).flags & kNodeFillInMask) bits &= ~kPaintFill;
    std::copy(plan.silhouette.begin(),plan.silhouette.end(),silhouetteInput);
    const int shadows = peach_scene_build_shadows(slot,slot,slot,
        (plan.legacyShadow ? kShadowsLegacy : 0) | (plan.contentShadow ? kShadowsContent : 0) |
        (plan.clippedShadow ? kShadowsClipped : 0) |
        (plan.ownClip ? kShadowsOwnClip : 0) |
        (dark ? kShadowsDark : 0),w,h,plan.silhouette.size() / 3);
    if (shadows > 0) bits |= kPaintShadow;
    preparePaintFilter(slot, dark);
    preparePaintDecorations(slot);
    peach_glass_tint::build(slot);
    return bits;
}

void buildPaintInk(int slot) {
    if (liveGlassStyleCount == 0 && !peach_glass_any_recorded()) {
        if (slot >= 0 && static_cast<size_t>(slot) < inks.size() &&
            (inks[slot].glass >= 0 || inks[slot].label != 0))
            peach_scene_set_ink(slot, -1, 0, 0);
        return;
    }
    int glass = -1;
    uint32_t label = 0;
    if (policyTakesInk(slot)) policyGlassInk(slot, glass, label);
    peach_scene_set_ink(slot, glass, glass >= 0 ? policyInteger(glass,peach_scene::kTag) : 0, label);
}

}

extern "C" void peach_paint_build_ink(int slot) { peach_paint::buildPaintInk(slot); }



#include "walk_policy.h"
#include "visibility.h"

#include "compositor_paint.h"



extern "C" void peach_paint_camera_motion(int on) { cameraMotion = on != 0; }
extern "C" int peach_paint_is_camera_motion() { return cameraMotion ? 1 : 0; }
