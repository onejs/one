#pragma once
#include "backdrop_policy.h"
#include "../text/word_fade_ink.h"
#include "../core/host_census.h"
#include "glass_author_input.h"
#include "../frame/surface_render.h"
#include "../text/text_runs.h"
#include "../core/hot_ops.h"
#include "../animation/driven_style.h"
#include "../animation/style_schema.h"
#include "../core/style/gradient_style.h"
#include "text_geometry.h"
#include "svg_paint.h"
#include "text_input_paint.h"
#include "text_leaf_policy.h"
#include "paragraph_visitor.h"
#include "../core/node_record_columns.h"
#include "../core/scene_slots.h"
#ifndef PEACH_STANDALONE_CORE
#include "../core/swift_edge_animation.h"
#endif
#include "../core/uikit_commit.h"
#include "../core/swift_edge_effects_text.h"
#ifndef PEACH_CORE_ABI
#include "../core/list/scene_list.h"
#include "../core/one_surface.h"
#endif
#include "walk_hooks.h"
#include "../core/tenant_style.h"
#include "../core/paint_style_record.h"
#include "../core/node_mutation.h"
#include "../core/hot_ops.h"
#include "../core/paragraph_program.h"
#include "../text/attributed_paragraph.h"
#include "../text/font_registry.h"
#include "android_stretch.h"
#include "core_animation_warp.h"
#include "scroll_refresh.h"
#include "scroll_chrome.h"
#include "gradient_paint.h"
#include "border_image.h"
#include "css_border_dash.h"
#include "../core/input/scroll_sticky.h"
#include "../core/input/scroll_scene.h"
#include "../pointer_lane.h"
#include "../scene_transform.h"
#include "../frame-breakdown.h"
#include "../core/trace.h"
#include "walk_order.h"
#include "walk_inputs.h"
#include "../core/image_record.h"
#include "../core/leaf_record.h"
#include "../core/scene_record_types.h"
#include "../gif/abi.h"
#include "filter_ops.h"
#include "core_animation_warp.h"
#include "image_paint.h"
#include "../image/image_node_lifecycle.h"
#if !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_GUEST)
#include "realization.h"
#endif
#include "paint_facts.h"
#include "paint_inputs.h"
#include "variable_blur_input.h"
#include "live_keys.h"
#include "glass_facts.h"
#include "glass_author.h"

#include "glass_rect.h"
#include "box_policy.h"
#include "surface_frame.h"
#include "paint_admission.h"
#include "portal_frame.h"
#ifndef PEACH_GUEST
#include "one_layer_shader.h"
#include "webview_frame.h"
#endif
#include "../core/style/shadow_style.h"
#include "../core/style/slot_records.h"
#include "../core/style/border_style.h"
#include "../core/style/layout_style.h"
#include "../core/style/visual_style.h"
#include "../core/style/transform_style.h"
#include "../core/style/text_style.h"
#include "../layout/block_layout.h"
#include "../layout/layout.h"
#include "include/effects/SkDashPathEffect.h"
extern "C" double* peach_scene_bookkeeping_clock();
// the paint walk: a node's children in paint order, each plain box (a view
// whose one paint is its fill, border and padding clip) painted here from the
// scene lanes, and every other node handed back to the renderer's
// javascript drawNode, whose own children come back through this entry.
//
// a text or an image whose box is plain paints here too: its box from the
// lanes, then its leaf from the record javascript published at its last paint
// (a shaped paragraph and where it sits in the box, or an image and its source
// and destination rects). classification can drop those client records so
// the next paint asks javascript to publish again.
//
// a masked view whose own paint is a plain box paints here too: its content
// children in a layer, then its mask slot child in a DstIn layer over them.
//
// a layer host whose own paint is a plain box paints here too while its
// layer holds (layer_tree.h): javascript publishes the layer's chunks from a
// composite that changed nothing, with the inputs of the visit that ran it,
// and the walk composites them while the inputs match. a composite that could
// change anything happens in javascript, which drops the layer first.
//
// liquid glass publishes authored parameters once (glass_program.h). native
// visits compute geometry, capture the backdrop, blur and shade at the live box.
//
// a paint boundary's recording draws through the walk too: javascript keeps
// the recorder, where its chunks split and which tier each takes, and the walk
// draws each picture chunk's child into the recording canvas, leaving a nested
// host to its own chunk and reporting a css blend mode, which
// keeps the recording out of the texture flatten.
//
// every step repeats the renderer's drawNodeImpl for the same node: the same
// double math in the same operation order, the same float narrowing, and the
// same box painter calls, so a frame paints the same pixels either way.
//
// a node's kind lanes are trusted while its classification stamp is at or
// above its subtree generation, every ancestor's own generation, and the
// table's floor; otherwise javascript classifies it again on the visit.

#include "include/core/SkBBHFactory.h"
#include "include/core/SkGraphics.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkDrawable.h"
#include "include/core/SkImage.h"
#include "include/core/SkM44.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkRRect.h"
#include "include/core/SkImageInfo.h"
#if defined(__APPLE__)
#include "include/core/SkPixmap.h"
#endif
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkRect.h"
#include "include/core/SkRegion.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTileMode.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkLumaColorFilter.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/utils/SkPaintFilterCanvas.h"
#include "include/utils/SkParsePath.h"
#include "css_clip.h"
#include "css_mask.h"
#if defined(__APPLE__) || defined(__ANDROID__)
#include "css_backdrop.h"
#endif
#if defined(__APPLE__)
#include "css_circle_blur.h"
#endif
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skparagraph/src/ParagraphImpl.h"
#include "modules/skparagraph/src/ParagraphPainterImpl.h"
#include "numeric_text.h"
#ifndef PEACH_GUEST
#include "tenant_blur.h"
#endif
#include "text_decoration.h"
#include "text_draw.h"
#include "text_prepare.h"
#include "../core/utf.h"
#include "text_transport.h"
#include "../core/text_record.h"
#include "../text/grapheme_boundaries.h"
#include "text_overlay.h"
#include "text_receipt.h"
#include "text_input_paint.h"
#include "../text/line_break.h"
#include "../text/typography.h"
#include "../text/paragraph_build.h"
#include "../text/text_measure.h"
#include "../text-data/icu-data.h"
#include "../text/paragraph_edit.h"
#include "src/core/SkColorSpacePriv.h"
#include "src/core/SkPictureData.h"
#include "src/core/SkPicturePriv.h"
#include "src/shaders/SkShaderBase.h"


#include "../core/host_import.h"
#include "../core/host_now.h"
#include "../core/scene_text.h"
#include "../core/value_codec.h"
#include "../fatal.h"
#include <emscripten/emscripten.h>
#if defined(__EMSCRIPTEN__)
#include <emscripten/stack.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../scene_bounds.h"
#include "../scene_geometry.h"
#include "../animation/presentation_state.h"
#include "../animation/classic_layout.h"
#include "../animation/motion.h"
#include "../core/style/visual_style.h"
#include "retained_state.h"

extern "C" int peach_paint_build_svg(int, double, double, double, double, double, double,
                                    int, double, double, double, double, double, double);
#include "include/utils/SkNWayCanvas.h"
#include "recorded_program.h"
#include "box_geometry.h"
#include "../image/image_geometry.h"
#include "css_rounded_box.h"
#include "../scene_table.h"
#include "../frame/zoom_overlay.h"
#include "glass_resolve.h"
#include "damage.h"
#include "glass_container.h"
#include "glass_content.h"
#include "glass_tint.h"
#include "glass_morph.h"
#include "../core/style/backdrop_style.h"
#include "../core/style/effect_style.h"
#include "../core/style/style_store.h"
#include "glass.h"
#include "glass_material.h"
#include "glass_program.h"
#include "backdrop_layer.h"
#include "sdf_displacement.h"
#include "soft_glass.h"
#include "symbol_image.h"
#include "android_elevation.h"
#include "activity_indicator.h"
#include "android_ripple.h"
#include "host_composite.h"
#include "../core/counter_stats.h"
#include "retained_census.h"
#include "layer_tree.h"
#include "../composite/layer_damage.h"
#include "wireframe.h"

extern "C" {
void peach_transform_resolve(int slot, double x, double y, double w, double h);
void peach_scene_layout_matrix_write(int slot, int styleSlot);
int peach_box_fill(SkCanvas* canvas, float r, float g, float b, float a, double x, double y,
                   double w, double h, double tl, double tr, double br, double bl,
                   double squircle, int antiAlias, int blendMode, SkShader* shader,
                   SkBlender* blender, int caRounded, double pendingDeviceScale);
void peach_box_clip(SkCanvas* canvas, double x, double y, double w, double h, double tl,
                    double tr, double br, double bl, double squircle);
int peach_box_draw(SkCanvas* canvas, const SkPaint* paint, double x, double y, double w,
                   double h, double tl, double tr, double br, double bl, double squircle);
void peach_box_clip_padding(SkCanvas* canvas, double x, double y, double w, double h,
                            double tl, double tr, double br, double bl, double squircle,
                            double topBW, double rightBW, double bottomBW, double leftBW);
void peach_box_clip_background(SkCanvas* canvas, double x, double y, double w, double h,
                               const double* radii, const double* edges);
int peach_box_border(SkCanvas* canvas, double dpr, double x, double y, double w, double h,
                     double tl, double tr, double br, double bl, double squircle, int style,
                     int uniformColor, int borderImage, int caRounded, int android, double topW,
                     double rightW, double bottomW, double leftW, float topR, float topG,
                     float topB, float topA, float rightR, float rightG, float rightB,
                     float rightA, float bottomR, float bottomG, float bottomB, float bottomA,
                     float leftR, float leftG, float leftB, float leftA);
int peach_box_shadow(SkCanvas* canvas, float r, float g, float b, float a, SkMaskFilter* blur,
                     int antiAlias, double squircle, int hole, double x, double y, double w,
                     double h, double tl, double tr, double br, double bl, int alwaysRRect,
                     double sx, double sy, double sw, double sh, double stl, double str,
                     double sbr, double sbl);
void peach_box_elevation_shadow(
        SkCanvas* canvas, float r, float g, float b, float a, double rootScale,
        double elevation, double lightX, double lightZ, double lightRadius,
        double x, double y, double w, double h, double tl, double tr,
        double br, double bl, double squircle);
void peach_box_shadow_inset(SkCanvas* canvas, float r, float g, float b, float a,
                            SkMaskFilter* blur, double squircle, double x, double y, double w,
                            double h, double tl, double tr, double br, double bl,
                            const double* widths, double offsetX, double offsetY, double spread,
                            double blurRadius);
void peach_box_layer_shadow(SkCanvas* canvas, float r, float g, float b, float a,
                            double squircle, double sigma, double x, double y, double w,
                            double h, double tl, double tr, double br, double bl,
                            double offsetX, double offsetY, int motion, double grid);
void peach_box_clip_difference(SkCanvas* canvas, double x, double y, double w, double h,
                               double tl, double tr, double br, double bl, double squircle);
void peach_box_cached_outer_shadow(SkCanvas* canvas, float r, float g, float b, float a,
                                   double squircle, double sigma, double sx, double sy, double sw,
                                   double sh, double stl, double str, double sbr, double sbl,
                                   const SkPixmap* composite = nullptr, int motion = 0,
                                   double divisor = 0);
int peach_box_cached_inset_shadow(SkCanvas* canvas, float r, float g, float b, float a,
                                  double sigma, double squircle, double x, double y, double w,
                                  double h, double tl, double tr, double br, double bl,
                                  const double* widths, double offsetX, double offsetY,
                                  double spread, int motion = 0);
void peach_box_cached_blurred_border(SkCanvas* canvas, float r, float g, float b, float a,
                                     double sigma, double squircle, double borderWidth,
                                     double x, double y, double w, double h,
                                     double tl, double tr, double br, double bl, int motion = 0,
                                     int borderImage = 0, double dpr = 1);
void peach_box_outline(SkCanvas* canvas, float r, float g, float b, float a, double x, double y,
                       double w, double h, double width, double offset, double tl, double tr,
                       double br, double bl, double squircle, int style);
void peach_box_scroll_indicator(SkCanvas* canvas, double x, double y, double w, double h,
                                int horizontal, double pos, double length, double thickness,
                                double margin, double radius, float alpha, int white, int rtl);
void peach_box_scroll_indicator_rect(double x, double y, double w, double h, int horizontal,
                                     double pos, double length, double thickness, double margin,
                                     int rtl, double* out);
void peach_box_fading_edges(SkCanvas* canvas, double x, double y, double w, double h,
                            int horizontal, double length, int edges);
int peach_box_android_ripple(SkCanvas* canvas, double x, double y, double w, double h,
                             double touchX, double touchY, double radius, double progress,
                             double phase, double density, float r, float g, float b, float a);
int peach_box_android_switch(SkCanvas* canvas, double x, double y, double w, double h,
                             double position, double density, int checked, int rtl, float trackR,
                             float trackG, float trackB, float trackA, float thumbR,
                             float thumbG, float thumbB, float thumbA);
void peach_box_clear_shadow_masks();
}

extern "C" void peach_paint_classify(int slot);

#ifndef PEACH_GUEST
#if !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_CORE_ABI)
#include "../image/image_paint_host.h"
#endif
#endif
extern int peach_lottie_prepare_leaf(int, double, double, double, double, double, bool, bool);
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
extern "C" int peach_surface_render_svg(int, double, double, double, double, double, double, int,
                                        double, double, double);
#endif
extern int peach_host_client_flags;
extern "C" bool peach_backdrop_live_under(int root);
extern bool peach_metal_output(int slot, double* out);
extern "C" const double* peach_backdrop_band(int slot, double height);
extern "C" int32_t* peach_paint_excluded_input(int count);
extern "C" uint64_t peach_scene_node_handle(int slot);
extern "C" int peach_scene_node_valid(uint64_t node);
extern "C" const char16_t* peach_selection_collect(int slot);
extern "C" int peach_selection_text_length();
extern "C" double peach_paint_generation();
extern "C" double peach_paint_floor();
extern "C" const double* peach_portal_plan(int query, int slot, double tree, double layout, double layoutResult);
extern "C" double peach_node_clock(int column, double delta);
extern "C" void peach_scene_bounds(int slot, int hasExtent, double left, double top, double right, double bottom);
extern "C" uintptr_t peach_scene_bounds_out();
extern "C" void peach_damage_add(int id, int bucket, double left, double top, double right, double bottom);
extern "C" int peach_damage_create();
extern "C" double* peach_paint_subtree_damage(int slot, int keep, int coveredCount);
extern "C" int peach_paint_resize_damage(int slot);
extern "C" int peach_paint_ink_damage(int slot);
extern "C" void peach_paint_glass_draw(int slot, int part);
extern "C" int peach_scene_dirty(int slot, int kind, int geometry);
extern "C" int peach_paint_mount_parent(int slot);
extern "C" void peach_host_retire(int slot);
extern "C" int peach_scene_boundary_count();
extern "C" int peach_frame_current_surface();
extern "C" void peach_scene_set_picture(int slot, double picture, double fontGeneration, int drawnNodes, double dpr);
extern "C" void peach_scene_set_picture_contents(int slot, double picture);
extern "C" int peach_layout_rtl(int32_t slot);
extern "C" int peach_layout_style_live(int slot);
extern "C" int peach_image_kit_version();
extern "C" void peach_paint_build_ink(int slot);
extern "C" void peach_scene_drop_leaf(int slot);
extern "C" void peach_paint_leaf_prepare(int slot, int kind, double stamp, double fontGeneration, double ckVersion, double scale);
extern "C" void peach_paint_admission_stamp(int slot);
extern "C" void peach_scene_bookkeeping_stamp(int slot);
extern "C" void peach_border_read(int slot, int dark);
extern "C" int peach_gradient_layer_count(int slot);
extern "C" void peach_scene_bookkeeping_batch(int begin);
extern "C" void peach_backdrop_membership(int slot, bool retire);
extern "C" int peach_node_style_scope(uint64_t node, uint32_t field);
extern "C" int peach_portal_host_of(int portal);
extern "C" int peach_portal_over_app_of(int slot);
extern "C" int peach_paint_host_flags(int slot, double opacity);
extern "C" int* peach_paint_glass_owners(int slot);
extern "C" int peach_scene_build_box(int slot, int borderSlot, int visualSlot, int transformSlot, int flags, double width, double height);
extern "C" int peach_scene_build_shadows(int slot, int shadowSlot, int borderSlot, int flags, double width, double height, int silhouetteCount);
extern "C" void peach_scene_build_gradient(int slot, int gradientSlot, int dark);
extern "C" int peach_scene_build_blend(int slot, int visualSlot, int borderSlot, int effectSlot, int backdropSlot, int maskSlot, int flags);
extern "C" void peach_scene_set_ink(int slot, int glass, double id, double label);
bool glassMorphContentBlends(int slot);
double* glassMorphContentText(int slot);
int glassContainerOwner(int slot, int* tag);
bool peach_glass_recorded(int slot);
void publishGlassPortals(int slot);
int glassFrameLifecycle(int mode, SkSurface* surface, double id, double dpr, double value);
void peach_paint_sync_root_glass(int slot, bool refresh, double now, double imageVersion);
void peach_paint_glass_inputs_publish(int slot);
peach_paint::PaintValue paintGlassValues(int slot, int flags);
#ifndef PEACH_GUEST
double peach_tenant_snapshot(double* scale);
#endif
#ifndef PEACH_STANDALONE_CORE
namespace peach_image_paint {
uint64_t liveDigest(int slot);
uint64_t liveDigestEpoch();
}
#endif

namespace peach_backdrop {
void beginWalk();
std::optional<peach_scene::ScreenPoint> sourcePortalOffset(int portal, int source);
void bumpSubtreeDataGen(int slot);
void dropSubtreeMemo(int slot);
void retireDependencies(int slot);
bool hasDependencies();
bool dependencies(int slot, std::vector<double>& inputs);
}  // namespace peach_backdrop

namespace peach_scene_client {
void yieldFrame();
}

namespace peach_paint {
int walkPinnedColorScheme();
bool effectiveDark();
void syncPaintContext();
double currentPaintEpoch();
void syncClassificationContext(double surfaceHandle, bool inPaintContext);
void setPinnedColorSchemeOverride(int scheme);
void setUnpinnedDark(bool dark);
void setWalkFonts(uintptr_t fonts);
int policyMirrorSource(int slot);
bool paintClips(int slot);
bool paintHasRadius(int slot);
void preparePaintFilter(int slot, bool dark);
bool readPaintMaterial(int slot);
bool preparePaintMaterial(int slot);
void buildPaintInk(int slot);
bool filledToClip(int root);
}  // namespace peach_paint

namespace peach_walk {

using namespace peach_scene;
using namespace peach_layer;
using peach_damage::Clip;
using peach_glass::concat;
using peach_paint::svgPathExtents;

extern double pinnedPaintEpoch;
extern int walkPinnedScheme;
extern std::vector<double> walkDamageTraces;
constexpr size_t kMaxWalkDamageTraceDoubles = 4096 * 8;
double paintEpochStamp(double epoch, int dark);

struct WalkTrace {
    int visits = 0;
    int records = 0;
    int leaves = 0;
    int depth = 0;
    double callbackMs = 0;
};
extern WalkTrace* walkTrace;
extern skia::textlayout::FontCollection* walkFonts;
extern skia::textlayout::FontCollection* callerFonts;
extern SkCanvas* clientLeafCanvas;

template <typename Call> inline int traced(int WalkTrace::*count, Call call) {
    WalkTrace* trace = walkTrace;
    if (!trace) return call();
    trace->*count += 1;
    const double start = peach::hostNow();
    const int result = call();
    trace->callbackMs += peach::hostNow() - start;
    return result;
}

#if defined(PEACH_STANDALONE_PAINT)
constexpr bool kClientPaintWalk = false;
#else
constexpr bool kClientPaintWalk = true;
#endif

constexpr int clientWalkFlag(int flag) {
    return kClientPaintWalk ? flag : 0;
}

inline bool drawsWireframe() {
    return kClientPaintWalk && peach_wireframe::drawing();
}

constexpr int kWalkPortal = 1;
constexpr int kWalkNoViewportCull = 2;
constexpr int kWalkNoReplay = 8;
constexpr int kWalkForceHostRecord = 16;
constexpr int kWalkHostPrewarm = 32;
constexpr int kWalkJsText = clientWalkFlag(64);
constexpr int kWalkJsImage = clientWalkFlag(128);
constexpr int kWalkGpuBacked = clientWalkFlag(256);
constexpr int kWalkMaskedContent = 512;
constexpr int kWalkFlatBakeContext = clientWalkFlag(1024);
constexpr int kWalkNoGlassReplay = 2048;
constexpr int kWalkDebugDamage = clientWalkFlag(4096);
constexpr int kWalkRecording = 8192;
constexpr int kWalkBackdropSeeded = 16384;
constexpr int kWalkAppMotion = clientWalkFlag(32768);
constexpr int kWalkMotionEnded = clientWalkFlag(131072);
constexpr int kRetainedFrameFlags =
        kWalkAppMotion | kWalkMotionEnded | peach_paint::kWalkImageHistoryPartial;
constexpr int kWalkNoBackdrop = clientWalkFlag(262144);
constexpr int kWalkHostFlatAncestor = 524288;
constexpr int kWalkPrewarm = clientWalkFlag(1048576);
constexpr int kWalkCullCounts = clientWalkFlag(2097152);
constexpr int kWalkOwnBackground = clientWalkFlag(4194304);
constexpr int kWalkBakedPass = 8388608;
constexpr int kVisitFlatten = 16777216;
constexpr int kWalkPrewarmContext = clientWalkFlag(33554432);
constexpr int kWalkStretchLevel = clientWalkFlag(67108864);
constexpr int kWalkMaskedLevel = clientWalkFlag(134217728);
constexpr int kWalkOwnGlass = clientWalkFlag(268435456);
constexpr int kWalkOwnRefresh = clientWalkFlag(536870912);
constexpr int kWalkBackdropMask = clientWalkFlag(1073741824);
constexpr int kWalkLiveHosts = clientWalkFlag(static_cast<int>(1u << 31));
constexpr int kWalkInputFlags = kWalkPortal | kWalkNoViewportCull | kWalkNoReplay | kWalkJsText |
                                kWalkForceHostRecord | kWalkHostPrewarm | kWalkHostFlatAncestor |
                                kWalkJsImage | kWalkGpuBacked | kWalkNoGlassReplay |
                                kWalkDebugDamage | kWalkRecording | kWalkAppMotion |
                                kWalkMotionEnded | kWalkNoBackdrop |
                                kWalkPrewarm | kWalkPrewarmContext | kWalkFlatBakeContext | kWalkCullCounts | kWalkBakedPass |
                                kWalkLiveHosts;

constexpr int kBoundaryReplays = 8;
constexpr int kBoundaryRecords = 9;
constexpr int kRetainedStats = 10;
constexpr int kRetainedKeys = 15;
constexpr int kTableStats = kRetainedStats + kMissReasons - 1;
constexpr int kTableRecorded = 0;
constexpr int kTableComposited = 1;
constexpr int kTableAborted = 2;
constexpr int kTableKeyMiss = 3;
constexpr int kTableVisitMiss = 4;
constexpr int kTableRuns = 5;
constexpr int kTableOps = 6;
constexpr int kTableRasterBytes = 7;
constexpr int kTableRefused = 8;
constexpr int kTableAbortReasons = 9;
constexpr int kTableAbortLayer = 0;
constexpr int kTableAbortCanvas = 1;
constexpr int kTableAbortFlags = 2;
constexpr int kTableAbortBudget = 3;
constexpr int kTableStatCount = kTableAbortReasons + 4;
constexpr int kScrollStats = kTableStats + kTableStatCount;
constexpr int kScrollReached = 0;
constexpr int kScrollRastered = 1;
constexpr int kScrollComposited = 2;
constexpr int kScrollLive = 3;
constexpr int kScrollBudget = 4;
constexpr int kScrollRefused = 5;
constexpr int kScrollEntered = 6;
constexpr int kScrollGates = 7;
enum StripGate { kStripGateMotion, kStripGateGpu, kStripGateWalk, kStripGateState,
                 kStripGateRefused, kStripGateStill, kStripGateMatrix, kStripGateKey,
                 kStripGateSize, kStripGateCount };
constexpr int kScrollAbortReasons = kScrollGates + kStripGateCount;
enum StripAbort { kStripAbortFlags, kStripAbortReader, kStripAbortLayout, kStripAbortVolatile,
                  kStripAbortImage, kStripAbortProjection, kStripAbortExternal, kStripAbortCount };
constexpr int kBackdropStats = kScrollStats + kScrollAbortReasons + kStripAbortCount;
constexpr int kCensusStats = kBackdropStats + peach_glass::kBackdropCensusCount;
static_assert(std::size(peach_paint::kRetainedCensusNames) == kCensusStats);

constexpr int kMovedOld = 0;
constexpr int kMovedNew = 1;
constexpr int kMovedRaster = 2;
constexpr int kContentOld = 3;
constexpr int kContentNew = 4;
constexpr int kSettleRebuild = 1;
constexpr int kSettleCapture = 2;
constexpr int kSettleDamageClip = 4;
constexpr int kHostRecorded = 1 << 20;
constexpr int kHostRecordRebuilt = 1 << 21;
constexpr int kHostRecordRepaints = 1 << 22;
constexpr int kHostRecordPass = peach_host::kFlatBake | peach_host::kFlatAncestor |
                                peach_host::kNoBlit | peach_host::kProfile | peach_host::kDebug;
constexpr int kSettlePrevious = 8;

struct Rect {
    double x, y, w, h;
};

struct Walk {
    SkCanvas* canvas;
    // picture recorders have no surface to allocate compatible siblings from
    SkSurface* surface;
    int flags;
    double dpr;
    double viewRight;
    double viewBottom;
    double layoutVersion;
    double floor;
    double paintEpoch;
    double fontGeneration;
    const Clip* damage;
    int drawn;
    bool android;
    // the simulated device's own scale, which sizes a glass rim in its pixels;
    // 0 when no device is known, where the rim takes the walk's dpr
    double deviceScale = 0;
    // the damage clip in device pixels, when the walk draws to the surface it
    // clips: a subtree whose ink record misses it changes no pixel
    bool scissored = false;
    int portalScissorDepth = 0;
    SkIRect scissor = SkIRect::MakeEmpty();
    // bumped by every node the walk leaves to javascript, culls, or draws with
    // state an ink record does not follow, so no ancestor records its ink
    int unrecorded = 0;
    // whether the visit in progress collects the device bounds of what it
    // draws, and those bounds
    bool collect = false;
    SkRect ink = SkRect::MakeEmpty();
    // whether a node the walk reached has a css blend mode or is a portal
    // view, which keeps the boundary recording that holds it out of the
    // texture flatten
    bool flatDep = false;
    // the node a walk with `self` paints, the only portal view it draws: any
    // other paints in its own portal's pass, as drawNodeImpl defers it
    int root = -1;
    // the hosted portal view the walk draws at its host, as drawChildren
    // draws the portals a host holds
    int hosted = -1;
    int hostedHost = -1;
    // the flattened group this walk draws into its image, whose own node
    // draws without its transform
    int flattened = -1;
    // the source a content portal draws itself, and whether its glass draws
    // on the portal's shared material (source_portal.h)
    int sourceRoot = -1;
    bool sourceShared = false;
    // the interface style a node above pinned: 1 light, 2 dark
    int scheme = 0;
    // the render context's damage accumulator, 0 for a pass that records
    // none, and the frame instant
    int damageId = 0;
    double frameMs = 0;
    // alpha carried through a chain proven to draw one svg path
    float pathAlpha = 1;
    float swiftUIOpacity = 1;
    // the group whose blur the first descendants that paint apply for themselves
    int inkFilter = -1;
    // kWalkNoReplay is set only by swiftui alpha, which a host's record carries
    bool fadeNoReplay = false;
    // the walk visits the children of a host whose flattening texture keeps
    // them from compositing their own
    bool flatAncestor = false;
    bool preserveDepth = false;
    // a retained program records static paint and inserts live native nodes.
    // frame execution replays the program without enumerating scene children.
    bool retaining = false;
    bool inContinuousClip = false;
    int retainedFlags = 0;
    int retainedLive = 0;
    int retainedStatic = 0;
    // the program this walk compiles placed a moved child's record at a motion
    // translation, so it records exact coordinates again once motion settles,
    // and where in its coordinates those records draw
    bool retainedMoved = false;
    SkRect retainedMovedBounds = SkRect::MakeEmpty();
    // the program this walk compiles asked whether an opaque child fills the
    // viewport, itself or in a record it holds, so it holds for this viewport only
    bool retainedViewport = false;
    // whether the program this walk compiles recorded any text leaf
    bool retainedHasText = false;
    // set by walkChildren for its visit of an only child, read and cleared by
    // that visit: a retained program records such a static child inline
    bool soleChild = false;
    double retainedTx = 0, retainedTy = 0;
    double* retainedStats = nullptr;
    // 1-entry cache for canvasCameraScale during a single paint walk (scene parents/matrices are read-only)
    int lastCameraParent = -1;
    double lastCameraScale = 0;
    // the sorted ids of the nodes a capture leaves out with their subtrees
    std::shared_ptr<const std::vector<int32_t>> excluded;
    std::shared_ptr<const std::vector<int32_t>> excludedSlots;
};

// a scroll content strip's raster in progress (scrollContent): its canvas,
// which javascript visits draw into, the nodes it visited with the inputs that
// change what they draw, and whether something in it cannot stand for its content
struct ScrollVisit {
    int slot;
    int tag;
    uint64_t layerGeneration;
    uint64_t revision;
    double boundsGen, selfGen, subGen, opacity, scrollX, scrollY;
    // what a strip check reads to tell the node's own changes from its subtree's
    double kindStamp = 0, x = 0, y = 0, width = 0, height = 0;
    uint64_t orderRevision = 0;
};
struct ScrollRaster {
    SkCanvas* canvas = nullptr;
    std::vector<ScrollVisit> visits;
    bool aborted = false;
    // the abort reached a node drawn away from its band (pinned, hoisted,
    // projected, laid out by a running animation), so no band may stand alone
    bool whole = false;
    // capture closure is tracked in strip pixels against the original target
    int scroll = -1;
    SkIRect pixels = SkIRect::MakeEmpty();
    SkIRect target = SkIRect::MakeEmpty();
    bool opaque = false;
    bool localCapture = false;
    SkRegion cover;
    SkRegion uncertain;
    SkDevice* device = nullptr;
};

extern ScrollRaster* scrollRaster;
extern bool cameraMotion;

struct ClipLevel {
    struct Op {
        int kind;
        SkMatrix matrix;
        SkRect rect;
        SkRRect rrect;
        SkPath path;
        SkClipOp op;
        bool aa;
    };
    bool layer = false;
    // the matrix the canvas had at this level's save, which its restore returns to
    SkMatrix saved;
    std::vector<Op> clips;
};
void applyClipLevels(SkCanvas* canvas, const std::vector<ClipLevel>& levels, const SkMatrix& matrix);
class TableCanvas final : public SkNWayCanvas {
public:
    TableCanvas(int width, int height) : SkNWayCanvas(width, height) { levels.emplace_back(); }
    std::vector<ClipLevel> levels;
    int layers = 0;
    bool unsupported = false;

protected:
    void willSave() override {
        levels.emplace_back().saved = getTotalMatrix();
        SkNWayCanvas::willSave();
    }
    SaveLayerStrategy getSaveLayerStrategy(const SaveLayerRec& rec) override {
        if (rec.fBackdrop || (rec.fSaveLayerFlags & kInitWithPrevious_SaveLayerFlag))
            unsupported = true;
        ClipLevel& level = levels.emplace_back();
        level.layer = true;
        level.saved = getTotalMatrix();
        layers++;
        return SkNWayCanvas::getSaveLayerStrategy(rec);
    }
    void willRestore() override {
        if (levels.size() > 1) {
            if (levels.back().layer) layers--;
            levels.pop_back();
        }
        SkNWayCanvas::willRestore();
    }
    void onClipRect(const SkRect& rect, SkClipOp op, ClipEdgeStyle edge) override {
        levels.back().clips.push_back(
                {0, getTotalMatrix(), rect, {}, {}, op, edge == kSoft_ClipEdgeStyle});
        SkNWayCanvas::onClipRect(rect, op, edge);
    }
    void onClipRRect(const SkRRect& rrect, SkClipOp op, ClipEdgeStyle edge) override {
        levels.back().clips.push_back(
                {1, getTotalMatrix(), {}, rrect, {}, op, edge == kSoft_ClipEdgeStyle});
        SkNWayCanvas::onClipRRect(rrect, op, edge);
    }
    void onClipPath(const SkPath& path, SkClipOp op, ClipEdgeStyle edge) override {
        levels.back().clips.push_back(
                {2, getTotalMatrix(), {}, {}, path, op, edge == kSoft_ClipEdgeStyle});
        SkNWayCanvas::onClipPath(path, op, edge);
    }
    void onClipShader(sk_sp<SkShader> shader, SkClipOp op) override {
        unsupported = true;
        SkNWayCanvas::onClipShader(std::move(shader), op);
    }
    void onClipRegion(const SkRegion& region, SkClipOp op) override {
        unsupported = true;
        SkNWayCanvas::onClipRegion(region, op);
    }
    void onResetClip() override {
        unsupported = true;
        SkNWayCanvas::onResetClip();
    }
    // a run holds a drawable's operations, never the drawable
    void onDrawDrawable(SkDrawable* drawable, const SkMatrix* matrix) override {
        drawable->draw(this, matrix);
    }
};

// a node a frame table draws live each frame, where the walk reached it
struct TableOp {
    int slot, tag;
    double childX, childY, txOffX, txOffY, pathGen, retainedTx, retainedTy;
    bool hasClip, chunk;
    Clip clip;
    float pathAlpha;
    int flags;
    SkMatrix matrix;
    std::vector<ClipLevel> levels;
    // a glass node's glass alone, in its box, between the runs that hold the
    // rest of its paint
    bool glass = false;
    double x = 0, y = 0, w = 0, h = 0;
    // the hosted portal the walk was drawing, which a hosted portal view needs
    // to draw at its host
    int hosted = -1;
};
// the static paint between two live nodes, recorded in device space, and its
// raster on the device pixel grid
struct TableRun {
    sk_sp<SkPicture> picture;
    sk_sp<SkImage> image;
    SkIPoint at = {0, 0};
    SkIRect bounds = SkIRect::MakeEmpty();
    double bytes = 0;
    bool rasterizable = false;
};
// the box a frame table's visited node drew itself in and its last
// presentation write. an ancestor of a live node holds by it, since its
// bounds generation also moves with the live nodes under it
constexpr int kTableGeometry = 19;
using TableGeometry = std::array<double, kTableGeometry>;
// a frame table recording in progress (frameTable below)
struct TableRaster {
    TableCanvas* canvas = nullptr;
    std::unordered_map<int, size_t> visited;
    std::vector<TableGeometry> geometries;
    std::vector<double> stamps;
    SkPictureRecorder recorder;
    SkRTreeFactory bbh;
    SkRect cull = SkRect::MakeEmpty();
    std::vector<TableRun> runs;
    std::vector<TableOp> ops;
    std::vector<ScrollVisit> visits;
    const std::vector<int>* changedLive = nullptr;
    int abort = -1;
};

extern TableRaster* tableRaster;
extern SkCanvas* maskRecordingCanvas;
extern SkCanvas* maskOuterCanvas;
extern int maskOuterDamageId;
extern SkCanvas* flattenCanvas;
extern double flattenDensity;
extern int flattenRoot;
extern Walk* retainedWalk;

void scrollCensus(int stat);
bool scrollAbort(StripAbort reason, bool whole = false);

extern LayerTree layers;
extern int hostMoves;
extern peach_damage::DamageTable damages;
extern int lastFlatDep;
extern peach_glass::GlassTable glasses;
extern peach_glass::GlassBackdropCache glassBackdropCache;
extern peach_glass::GlassBlurSurfaces glassBlurSurfaces;
extern peach_uikit_glass::GlassMaterial glassMaterial;
extern peach_glass::GlassPrograms glassPrograms;
extern peach_host::HostTable hosts;

extern double textBackingLedger[4];
extern double textVisitLedger[6];

struct TextBackingRaster {
    sk_sp<SkImage> image;
    double bytes;
    TextBackingRaster(sk_sp<SkImage> next, int width, int height)
            : image(std::move(next)), bytes(static_cast<double>(width) * height * 4) {
        if (!image) abort();
        textBackingLedger[0]++;
        textBackingLedger[1] += bytes;
        textBackingLedger[2]++;
    }
    ~TextBackingRaster() {
        textBackingLedger[0]--;
        textBackingLedger[1] -= bytes;
        textBackingLedger[3]++;
    }
};
struct TextVisitPicture {
    std::vector<double> key;
    sk_sp<SkPicture> picture;
    explicit TextVisitPicture(std::vector<double> inputs, sk_sp<SkPicture> output)
            : key(std::move(inputs)), picture(std::move(output)) {
        textVisitLedger[0]++;
        textVisitLedger[1] += picture->approximateBytesUsed();
        textVisitLedger[2]++;
    }
    ~TextVisitPicture() {
        textVisitLedger[0]--;
        textVisitLedger[1] -= picture->approximateBytesUsed();
        textVisitLedger[4]++;
    }
};

struct TextRecord {
    bool live = false;
    bool geometryLive = false, geometryAttributed = false;
    uintptr_t geometryParagraph = 0;
    double geometry[peach_text_paint::kLanes] = {};
    bool selectionLive = false;
    double selection[peach_text_input::kSelectionRecordSize] = {};
    double boxWidth = 0, boxHeight = 0;
    skia::textlayout::Paragraph* paragraph = nullptr;
    peach_text::AttributedParagraph* attributed = nullptr;
    double dpr = 0;
    double fontGeneration = 0;
    double realizationGeneration = -1, realizationFloor = -1;
    double padLeft = 0;
    double padTop = 0;
    double clipOffset = 0;
    double offsetX = 0;
    double offsetY = 0;
    double localBaselineY = NAN;
    // snapped glyph placement depends on the untransformed layout ancestry.
    // cache its root bounds generation so static replay does no ancestry walk.
    int originRoot = -1;
    double originBounds = -1;
    double originX = 0, originY = 0;
    bool originTransformed = false;
    uint64_t originPromotedGen = 0;
    bool clip = false;
    // input text keeps its live drawing origin instead of a retained picture.
    bool direct = false;
    double maxWidth = 0;
    double contentHeight = 0;
    // an imported text's paragraph, built here from its packet's program at a
    // program revision and font generation
    peach_text_transport::Imported imported;
    std::unique_ptr<peach_text_prepare::Plan> prepared;
    sk_sp<SkPicture> overlay;
    sk_sp<SkPicture> underlay;
    std::vector<float> lineShifts;
    peach_text_draw::Numeric numeric;
    double inputPadTop = 0, inputPadBottom = 0, padBottom = 0;
    double numericOffsetX = 0, numericOffsetY = 0;
    // the resolved paragraph's local layer image, released with this record.
    std::unique_ptr<TextBackingRaster> backing;
    // a live text's complete draw, including its own opacity and filter.
    // drop_leaf already owns paragraph replacement and slot disposal.
    std::shared_ptr<TextVisitPicture> visitPicture;
    // what the draw can touch relative to the box origin, measured at the
    // first walk that records ink after the record was set
    bool inked = false;
    SkRect ink = SkRect::MakeEmpty();
    // the drawn glyphs alone, without the font's own line metrics
    bool lettered = false;
    SkRect letters = SkRect::MakeEmpty();
};

// an image's draw as javascript resolved it at its last paint (image_paint.h)
using ImageRecord = peach_image_paint::Record;


// an svg root's draw as drawSvgRoot recorded it at its box origin, and the
// font generation its text shaped under, or -1 when it holds no text. a null
// picture draws nothing
struct PictureRecord {
    double wireRevision = -1, ckVersion = -1, deviceScale = -1, paintWidth = -1, paintHeight = -1;
    bool live = false;
    bool contentsOnly = false;
    bool inlineTextRaster = false;
    bool localContent = false;
    double boxWidth = 0, boxHeight = 0;
    sk_sp<SkPicture> picture;
    double fontGeneration = -1;
    // the svg nodes drawSvgRoot counted recording it, which a draw from the
    // record counts as javascript's redraw would
    int drawnNodes = 0;
    bool singlePath = false;
    // the device scale a pattern tile rasterized at, or 0 when it holds none
    double dpr = 0;
    // saved PEACH_SCENE_SVG_PICTURE revision this record decoded from (0 if locally built)
    uint64_t leafRevision = 0;
    SkPoint anchorOrigin = {NAN, NAN};
    // a leaf its native owner paints at the box instead, over `bounds` from
    // the box origin (peach/animation/lottie_view.inc)
    void (*painter)(void* owner, SkCanvas* canvas, double x, double y) = nullptr;
    void* owner = nullptr;
    SkRect bounds = SkRect::MakeEmpty();
};

// the adaptive glass whose foreground ink a leaf takes, by its slot and node
// id, written at classification; -1 when it takes none
struct LeafInk {
    int glass = -1;
    double id = 0;
    // the argb ink of a leaf over a glass drawing its uikit material, which reads no backdrop
    uint32_t label = 0;
};


extern std::vector<std::unique_ptr<TextRecord>> texts;
inline TextRecord* textRecord(int slot) {
    return static_cast<size_t>(slot) < texts.size() ? texts[slot].get() : nullptr;
}
inline TextRecord& ensureTextRecord(int slot) {
    if (static_cast<size_t>(slot) >= texts.size()) texts.resize(static_cast<size_t>(slot) + 1);
    auto& entry = texts[slot];
    if (!entry) entry = std::make_unique<TextRecord>();
    return *entry;
}
extern std::vector<std::unique_ptr<ImageRecord>> images;
inline const ImageRecord* imageRecord(int slot) {
    return static_cast<size_t>(slot) < images.size() ? images[slot].get() : nullptr;
}
extern std::vector<PictureRecord> pictures;
#if !defined(__EMSCRIPTEN__) && !defined(PEACH_STANDALONE_CORE) && !defined(PEACH_GUEST)
#define PEACH_LOCAL_PICTURE_CONTENTS 1
#else
#define PEACH_LOCAL_PICTURE_CONTENTS 0
#endif
#if PEACH_LOCAL_PICTURE_CONTENTS
struct LocalPictureContent {
    sk_sp<SkPicture> picture;
    bool iosInlineText = false;
};
extern std::vector<LocalPictureContent> localPictureContents;
#endif
extern std::vector<LeafInk> inks;

constexpr int kShadowOuter = 1;
constexpr int kShadowInset = 2;
constexpr int kShadowAfterGlass = 5;
constexpr int kShadowLayer = 3;
constexpr int kShadowElevation = 4;
constexpr int kShadowContent = 6;
constexpr int kShadowContentLayer = 6;
constexpr int kShadowContentBox = 7;
constexpr double kMaskBlurMaxDeviceSigma = 128;

struct ShadowOp {
    int kind;
    float color[4];
    sk_sp<SkMaskFilter> blur;
    sk_sp<SkImageFilter> imageBlur;
    double sigma;
    bool antiAlias;
    bool hole;
    bool alwaysRRect;
    bool fold;
    bool skipEmpty;
    double offsetX;
    double offsetY;
    double spread;
    double radii[4];
    double shape;
    int shapeMode;
    // a layer shadow's mask texels per point
    double grid = 1;
    mutable double sampledDivisor = 1;
    // a shadow cast inside the box's own clip
    bool clipped = false;
    // a layer shadow cast from core animation's shadow path: its x, y, width,
    // height and corner radius
    bool pathed = false;
    double path[5] = {};
    std::unique_ptr<SkPath> outline;
};
extern std::vector<std::vector<ShadowOp>> shadows;
struct SilhouetteLink {
    int slot;
    int depth;
    bool member;
    // it samples what lies behind the caster, without the caster's own shadow
    bool material;
    // it casts its own outline when what it clips covers it
    bool clip;
};
extern std::vector<std::vector<SilhouetteLink>> silhouettes;
constexpr int kSilhouetteCapacity = 64;
extern int silhouetteInput[kSilhouetteCapacity * 3];

struct GlassEdgeRecord {
    bool set = false;
    double radius = 0;
    double angle = 0;
    double intensity = 0;
    double opacity = 0;
};
extern std::vector<GlassEdgeRecord> glassEdges;
inline const GlassEdgeRecord* glassEdge(int slot) {
    return slot < static_cast<int>(glassEdges.size()) && glassEdges[slot].set ? &glassEdges[slot] : nullptr;
}

struct AndroidRippleRecord {
    bool set = false;
    double width = 0;
    double height = 0;
    double touchX = 0;
    double touchY = 0;
    double progress = 0;
    double phase = 0;
    double density = 0;
    float color[4] = {0, 0, 0, 0};
};
struct AndroidSwitchRecord {
    bool set = false;
    double position = 0;
    double density = 0;
    bool checked = false;
    bool rtl = false;
    float track[4] = {0, 0, 0, 0};
    float thumb[4] = {0, 0, 0, 0};
};
struct EmbeddedPicture {
    // the tag tells a reused slot from the node registered on it
    int hostTag;
    sk_sp<SkPicture> picture;
    double width;
    double height;
};
struct EmbeddedRaster {
    uint32_t pictureId;
    // the gpu context whose textures hold the raster
    const void* context;
    int step;
    sk_sp<SkImage> image;
};
constexpr int kEmbeddedRasterReaders = 2;
constexpr int kEmbeddedRasterMaxWidth = 1024;
constexpr int kEmbeddedRasterSmallWidth = 192;
constexpr int kEmbeddedRastersPerPicture = 4;
struct FadingEdgeRecord {
    int horizontal = 0;
    double length = 0;
    int edges = 0;
};

struct FilterOp {
    int code = peach_filter_ops::kBlur;
    double in[peach_filter_ops::kStride] = {};
};
struct FilterTransition {
    std::vector<FilterOp> from;
    std::vector<FilterOp> to;
};
struct FilterFrame {
    std::vector<FilterOp> ops;
    bool last;
    bool url;
};
struct FilterRecord {
    std::vector<FilterOp> ops;
    std::unique_ptr<FilterTransition> transition;
    std::unique_ptr<std::vector<FilterFrame>> keyframes;
    bool css = false;
    bool active = false, dark = false;
    // a color matrix that lights transparent pixels, past any bounds
    bool unbounded = false;
    // a blur that reads the motion lane's sigma
    bool lane = false, dynamicSigma = false;
    bool metal = false, metalEnabled = false;
    bool localOnly = false, opaque = false;
    bool built = false;
    double builtSigma = 0;
    float foregroundWhiteMix = 0;
    sk_sp<SkImageFilter> chain;
};
extern std::vector<FilterRecord> filters;
inline FilterRecord* filterRecord(int slot) {
    if (slot < 0 || slot >= static_cast<int>(filters.size())) return nullptr;
    auto& record = filters[slot];
    return record.active || record.foregroundWhiteMix > 0 ? &record : nullptr;
}
inline double laneSigma(int slot) { return scene_doubles[slot * kF64Stride + kMotionFilterBlur]; }
double filterSigma(const FilterOp& op, int slot);
sk_sp<SkImageFilter> buildFilterChain(const FilterRecord& record, int slot, float sx, float sy,
                                      const double* metal = nullptr, bool backdrop = false);
sk_sp<SkImageFilter> filterChain(FilterRecord& record, int slot);
double filterReach(const FilterRecord& record, int slot, bool backdrop = false);

inline const int32_t* ints(int slot) { return scene_integers + slot * kI32Stride; }
inline const double* doubles(int slot) { return scene_doubles + slot * kF64Stride; }
inline const float* floats(int slot) { return scene_floats + slot * kF32Stride; }

inline double jsMin(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    if (a == 0 && b == 0) return std::signbit(a) || std::signbit(b) ? -0.0 : 0.0;
    return a < b ? a : b;
}
inline double jsMax(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    if (a == 0 && b == 0) return std::signbit(a) && std::signbit(b) ? -0.0 : 0.0;
    return a > b ? a : b;
}

extern bool paintsAndroid;
extern int paintPersonality;
extern int paintInterfaceOrientation;
extern int paintMode;
struct PaintDevice {
    double width = 0, height = 0, scale = 1;
};
extern PaintDevice paintDevice;

extern std::unordered_map<int, std::vector<int32_t>> hostedPortals;
extern uint64_t hostedPortalsVersion;

void elevationReach(int slot, double elevation, double scale, double lightX, double lightZ,
                    double radius, double& horizontal, double& vertical);
void effectOutsets(int slot, double w, double h, bool clips, bool elevation, double out[4],
                   bool includeFilter = true);

constexpr int kMaterialRecipe = 11;
constexpr int kMaterialMirror = 1;
constexpr int kMaterialWithinBounds = 2;
constexpr int kMaterialColorMatrix = 4;
constexpr int kMaterialBlur = 8;
constexpr int kMaterialVariable = 16;
constexpr int kMaterialCapture = 32;
constexpr int kMaterialScroll = 64;

struct MaterialRecord {
    sk_sp<SkRuntimeEffect> effect;
    std::unique_ptr<FilterRecord> cssBackdrop;
    double lightSigma = 0;
    double darkSigma = 0;
    double amount = 0;
    int flags = 0;
    double insetX = 0;
    double radius = 0;
    float light[kMaterialRecipe] = {};
    float dark[kMaterialRecipe] = {};
    float colorMatrix[20] = {};
    sk_sp<SkColorFilter> colorFilter;
    // the backdrop group it records for (kMaterialCapture), and the one its
    // variable blur reads
    std::string capture;
    std::string group;
    // a group member with no backdrop filter of its own
    bool captureOnly = false;
    // a lane drives the radius, so each paint reads the presented one
    bool laneRadius = false;
    // uneven corners have no one radius, so the box's own corners clip it
    bool unevenCorners = false;
    // trackBackdropSignature's last matrix, opacity, and css bounds
    bool signedOnce = false;
    float signedMatrix[9] = {};
    double signedOpacity = 1;
    peach_damage::Rect signedBounds;
    // last cached output image id and parameters, to avoid poisoning
    // backdrop outputVersions when a material replays bit-for-bit identical output
    uint32_t lastOutputImageId = 0;
    bool lastOutputDark = false;
    float lastOutputAlpha = -1;
    double lastOutputAmount = -1;
    double lastOutputRadius = -1;
    double lastScrollBand[4] = {};
};

// a variable blur's measured core animation inputs: per appearance the fill
// darken, lighten and normal opacities, the plate opacity and its colour
struct VariableBlurRecord {
    double factor = 2;
    double radius = 0;
    double fillRadius = 0;
    double light[7] = {};
    double dark[7] = {};
    double matrix[20] = {};
    std::string maskHex;
    sk_sp<SkImage> maskImage;
    sk_sp<SkShader> mask;
    bool maskFill = false;
    bool clipInset = false;
};

extern std::vector<std::unique_ptr<MaterialRecord>> materials;
inline MaterialRecord* materialRecord(int slot) {
    if (slot < 0 || slot >= static_cast<int>(materials.size())) return nullptr;
    return materials[slot].get();
}
inline MaterialRecord& ensureMaterialRecord(int slot) {
    if (slot >= static_cast<int>(materials.size())) materials.resize(slot + 1);
    auto& entry = materials[slot];
    if (!entry) entry = std::make_unique<MaterialRecord>();
    return *entry;
}
inline void clearMaterialRecord(int slot) {
    if (slot >= 0 && slot < static_cast<int>(materials.size())) materials[slot].reset();
}
extern std::unordered_map<int, VariableBlurRecord> variableBlurs;
extern peach_uikit_glass::VariableBlur variableBlur;

struct BackdropGroupCapture {
    sk_sp<SkImage> image;
    double left = 0, top = 0, right = 0, bottom = 0;
    bool synthesized = false;
    double color[4] = {};
};
extern std::unordered_map<SkSurface*, std::unordered_map<std::string, BackdropGroupCapture>> backdropGroups;
extern uint64_t backdropGroupVersion;
extern std::unordered_map<int, std::array<double, 13>> backdropGroupInputs;
extern std::vector<int> frameWalkedRoots;
extern std::unordered_map<int, uint32_t> frameMaterialImages;
extern std::unordered_map<int, uint32_t> frameVariableBlurImages;
struct ImportedGlassContent {
    peach_scene_glass_content_record paint;
    sk_sp<SkPicture> picture;
};
extern std::unordered_map<int, ImportedGlassContent> importedGlassContent;

struct ScrollIndicatorRecord {
    bool track = false;
    int horizontal = 0;
    int ios = 0;
    double minOffset = 0;
    double scrollRange = 0;
    double viewport = 0;
    // where the track starts and ends in from the viewport's edges
    double startInset = 0;
    double endInset = 0;
    double minLength = 0;
    // the metrics' margin along the track, and the margin from the cross edge
    double trackMargin = 0;
    double margin = 0;
    double thickness = 0;
    double radius = 0;
    double alphaScale = 0;
    double idleOpacity = 0;
    double scale = 1;
    int white = 0;
    int rtl = 0;
    double lastScroll = NAN;
    double opacity = 0;
    double lastActive = 0;
    double flashStart = NAN;
    double hideMs = 250;
    // what the last tick laid out, which a tick that changes damages
    double drawnPos = 0;
    double drawnLength = 0;
    double drawnAlpha = 0;
    bool promotedLayer = false;
    peach_damage::Damage drawnBox = peach_damage::kNoDamage;
};
extern std::vector<ScrollIndicatorRecord> scrollIndicators;
extern std::vector<int32_t> liveIndicators;
inline bool drawsIndicatorInWalk(int slot) {
    return slot >= 0 && slot < static_cast<int>(scrollIndicators.size()) &&
           scrollIndicators[slot].drawnAlpha > 0 && !scrollIndicators[slot].promotedLayer;
}

struct InkRecord {
    int32_t tag = -1;
    double stamp = -1;
    double boundsGen = 0;
    double dpr = 0;
    double paintEpoch = 0;
    double fontGeneration = 0;
    SkRect ink = SkRect::MakeEmpty();
};
extern std::vector<InkRecord> inkRecords;
extern std::vector<uint64_t> retainedRevisions;
extern std::vector<uint64_t> retainedProgramRevisions;
extern uint64_t retainedRevision;
extern std::vector<uint64_t> retainedOrderRevisions;
extern uint64_t retainedOrderRevision;
inline uint64_t orderRevisionAt(int slot) {
    return slot < static_cast<int>(retainedOrderRevisions.size()) ? retainedOrderRevisions[slot] : 0;
}

extern double extentParameterFloor;
extern double extentPaintFloor;
extern double extentParameterSerial;
extern bool paintInvalidationActive;
extern uint64_t walkEpoch;
extern int retainedBatchDepth;
extern double batchExtentSerial;
extern uint64_t batchRetainedRevision;
extern double batchOutputVersion;
extern std::vector<double> extentOwnGenerations;
extern std::vector<double> extentParameterGenerations;
void invalidateExtentParameters(int slot);
bool hasPaintExtents();
void retirePaintExtents(int slot);

constexpr int kPaintExtentDescendants = 512;
constexpr int kPaintExtentAncestors = 1024;
constexpr int kPaintExtentSizeFree = 64;
struct ExtentParameterKey {
    int32_t tag = -1;
    double self = -1, subtree = -1, ancestors = -1, bounds = -1;
    double floor = -1, paintFloor = -1, parameters = -1, width = NAN, height = NAN;
    double layoutWidth = NAN, layoutHeight = NAN;
    bool transformed = false;
    bool matchesBesideSize(const ExtentParameterKey& other) const {
        return tag == other.tag && self == other.self && subtree == other.subtree &&
               ancestors == other.ancestors && bounds == other.bounds &&
               floor == other.floor && paintFloor == other.paintFloor &&
               parameters == other.parameters && transformed == other.transformed;
    }
    bool matches(const ExtentParameterKey& other) const {
        return matchesBesideSize(other) && width == other.width && height == other.height &&
               layoutWidth == other.layoutWidth && layoutHeight == other.layoutHeight;
    }
};
// the newest own generation among a node's ancestors
double ancestorGeneration(int slot);
// whether an extent record maps through the node's transform: a bounds write can
// start or end one without a new parameter generation
bool extentTransformed(int slot);
ExtentParameterKey extentParameterKey(int slot, double w, double h,
                                      const ExtentParameterKey& previous,
                                      int reads = kPaintExtentDescendants | kPaintExtentAncestors,
                                      double ancestorGen = NAN);

extern double paintExtentOutput[4];
extern std::vector<double> paintStyleInput;
extern std::vector<double> paintDamageOutput;
extern std::vector<double> walkDamageTraces;
extern double retainedCensusTotals[kCensusStats];

constexpr int kPaintExtentSkip = 1;
constexpr int kPaintExtentUnknown = 2;
constexpr int kPaintExtentChildren = 4;
constexpr int kPaintExtentFilter = 8;
constexpr int kPaintExtentTransform = 16;
constexpr int kPaintExtentKeep = 128;
constexpr int kPaintExtentMirror = 256;
constexpr int kPaintExtentClips = 2048;

struct InkExtent {
    bool known = true;
    double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
    bool positionDependent = false;
    // the subtree holds a node the damage cull must visit whatever its ink:
    // a kPaintExtentKeep node, or a presented box drawn away from its layout
    bool keep = false;
    // the subtree read an ancestor's generation (glass or mirror)
    bool ancestorDependent = false;
    void join(const InkExtent& other) {
        positionDependent = positionDependent || other.positionDependent;
        keep = keep || other.keep;
        ancestorDependent = ancestorDependent || other.ancestorDependent;
        left = jsMin(left, other.left);
        top = jsMin(top, other.top);
        right = jsMax(right, other.right);
        bottom = jsMax(bottom, other.bottom);
    }
};

struct PaintExtent {
    bool finite = false;
    double left = 0, top = 0, right = 0, bottom = 0;
};

constexpr int kPaintExtentParameterCount = 24;
struct IntrinsicPaintExtent {
    ExtentParameterKey key;
    int flags = 0;
    double parameters[kPaintExtentParameterCount] = {};
    // the box the parameters were published at
    double width = 0, height = 0;
    uint64_t walkHitEpoch = 0;
    double walkHitClock0 = -1;
    double walkHitSerial = -1;
    double walkHitPaintFloor = -1;
    double walkHitW = NAN;
    double walkHitH = NAN;
};
const IntrinsicPaintExtent& intrinsicPaintExtent(int slot, double w, double h, bool subtree,
                                                 double ancestors = NAN);

struct OverviewCache;
struct RetainedPaint {
    int slot = -1;
    double key[kRetainedKeys] = {};
    uint64_t revision = 0;
    // the paint kind it recorded under: a filter input root paints a promoted node the walks
    // around it skip, with no new revision
    int kind = 0;
    sk_sp<SkPicture> picture;
    sk_sp<SkPicture> analyticPicture;
    double squircleRadius = 0;
    sk_sp<SkDrawable> program;
    std::vector<sk_sp<peach_recorded::WalkDrawable>> directChildren;
    std::unique_ptr<OverviewCache> overview;
    // device pixels retained while another view moves, and their stable frames
    peach_paint::DestinationPixels still;
    peach_backdrop::Key stillKey;
    SkIRect stillPixels;
    int stillFrames = 0;
    SkMatrix lastMatrix;
    bool hasMatrix = false;
    uint8_t motionFrames = 0;
    SkRect bounds = SkRect::MakeEmpty();
    std::vector<int32_t> images;
    int live = 0;
    int nodes = 0;
    // its program holds a descendant's record placed at a motion translation,
    // which draws inside movedBounds
    bool moved = false;
    SkRect movedBounds = SkRect::MakeEmpty();
    // its program split children under one the viewport's size: it holds for
    // the viewport it compiled in, as every other program holds for any
    bool viewport = false;
    // whether this record or any static descendant paints text (depends on fontGeneration)
    bool hasText = false;
    // finite paint-extent bounds for viewport-culling a live program, placed at
    // the origin it recorded at. an edit below a live site keeps the program,
    // so the full subtree revision measures them again
    bool hasCullBounds = false;
    SkRect cullBounds = SkRect::MakeEmpty();
    double cullX = 0, cullY = 0;
    double cullBoundsGen = 0;
    uint64_t cullRevision = 0;
    bool hasProgram() const { return program != nullptr || !directChildren.empty(); }
    ~RetainedPaint();
};
extern std::vector<std::vector<std::shared_ptr<RetainedPaint>>> retainedPaints;

bool fillingOverview(int slot, int flags);

peach_host::Host* slotHost(int slot);
const peach_paint::PaintValue& paintStyleValue(int slot, const char* name);
bool potentialPaintColor(const peach_paint::PaintValue& value);
void eraseEmbeddedRasters(uint32_t pictureId, size_t keep);
void eraseEmbedded(int host);

inline bool castsFromSilhouette(int slot) {
    return slot < static_cast<int>(silhouettes.size()) && !silhouettes[slot].empty() &&
           (ints(slot)[kPaintBits] & kPaintShadow);
}
bool paintBounded(const Walk& walk, int slot, double ancestors = NAN);
bool classificationCurrent(const Walk& walk, int slot, double pathGen);

// Cross-unit declarations (extents, material, backdrop, damage, core walk)
peach_gradient::Background& ensureGradientPainter(int slot);
bool mirrorChildren(int slot);
int findPaintMirrorSource(int mirror, double tag);
bool externalPaintSubtree(int slot);
int paintRoot(int slot);
int paintFieldSelection(int slot);
bool extentClipsChildren(int slot, double w, double h);
const double* extentLayoutMatrix(int slot);
InkExtent placePaintExtent(const IntrinsicPaintExtent& record, int slot,
                           double x, double y, double w, double h, bool skipPortalViews,
                           bool subtree, bool transform, bool includeChildren,
                           double ancestors = NAN, bool applyFilter = true,
                           bool skipPromoted = false, bool letters = false);
InkExtent computePaintExtent(int slot, double x, double y, double w, double h,
                             bool skipPortalViews, bool subtree, bool transform = true,
                             bool includeChildren = true, double ancestors = NAN,
                             bool applyFilter = true, bool skipPromoted = false,
                             bool letters = false);
InkExtent paintExtent(int slot, double x, double y, double w, double h,
                      bool skipPortalViews, bool subtree, double ancestors = NAN);
int layerBounds(const Walk& walk, int slot, double x, double y, double w, double h,
                int parent, double* out);
PaintExtent subtreePaintExtent(int slot, double version, bool android, double ancestors = NAN);

// Material & backdrop painting (walk_material.cpp)
void noteMotion(SkCanvas* canvas, int damageId, double dpr, double x, double y, double w, double h);
void sampleBackdrop(SkCanvas* canvas, int damageId, double dpr, const SkMatrix& total, double x,
                    double y, double w, double h);
uint32_t captureBackdropGroup(SkSurface* surface, int damageId, double dpr, const std::string& group,
                              double x0, double y0, double x1, double y1,
                              const Walk* walk = nullptr, int slot = -1, bool includeOwn = false);
void paintBackdropBlur(SkCanvas* canvas, int damageId, double dpr, bool seeded,
                       double x, double y, double w, double h, double sigma, double radius,
                       bool mirror, bool withinBounds, double insetX, bool android,
                       int slot = -1, const FilterRecord* cssBackdrop = nullptr,
                       const FilterRecord* foreground = nullptr);
void addSurfaceSample(int damageId, double dpr, double left, double top, double right,
                      double bottom);
const BackdropGroupCapture* backdropGroupSample(SkSurface* surface, int damageId, double dpr,
                                                const std::string& group, double left, double top,
                                                double right, double bottom);
struct CssBlendBackdrop;
inline thread_local const CssBlendBackdrop* cssBlendBackdrop = nullptr;
struct CssBlendBackdrop {
    const CssBlendBackdrop* enclosing = cssBlendBackdrop;
    SkDevice* parent;
    SkDevice* layer;
    CssBlendBackdrop(SkDevice* parent, SkDevice* layer) : parent(parent), layer(layer) {
        cssBlendBackdrop = this;
    }
    ~CssBlendBackdrop() { cssBlendBackdrop = enclosing; }
};
void eraseBackdropStreaksForPrefix(const std::string& prefix);
bool canFuseBlendedBackdropBlur(const Walk& walk, int slot);
bool paintBlendedBackdropBlur(Walk& walk, int slot, double x, double y, double w, double h,
                              const double* radii, double shape, bool antialias, bool caRounded);
void paintMaterial(Walk& walk, int slot, double x, double y, double w, double h,
                   FilterRecord* foreground = nullptr);
uint32_t paintUIMaterial(SkCanvas* canvas, SkSurface* surface, int damageId, double dpr,
                         double* stats, const MaterialRecord& m, bool dark, bool motion,
                         double radius, double x, double y, double w, double h,
                         const Walk* walk = nullptr, int slot = -1);

bool prepareRasterTransformFullRedraw(int root, double paintFloor);
// Damage (walk_damage.cpp)
constexpr int kHoistFlags = kHoisted | kHoistHost;
constexpr int kComplexPaintProjection = kDamageOutsets | kMaskSlot | kTransformUnbounded |
    kSourceLayerProjection | kPresentedBox | kHoistFlags;
bool projectionMatchesTree(int slot, bool insideDamageSubtree = false);
bool subtreeProjectionMatchesTree(int root);
bool axisAlignedViewTransform(int slot, double zoom);
std::optional<peach_damage::Damage> projectedPaintDamage(int slot, bool subtree, bool checkHoists = false);

extern std::vector<std::vector<std::array<double, 4>>> inlineFragments;
extern std::vector<AndroidRippleRecord> androidRipples;
inline const AndroidRippleRecord* androidRipple(int slot) {
    return slot < static_cast<int>(androidRipples.size()) && androidRipples[slot].set
                   ? &androidRipples[slot]
                   : nullptr;
}
extern std::vector<AndroidSwitchRecord> androidSwitches;
inline const AndroidSwitchRecord* androidSwitch(int slot) {
    return slot < static_cast<int>(androidSwitches.size()) && androidSwitches[slot].set
                   ? &androidSwitches[slot]
                   : nullptr;
}
extern std::vector<FadingEdgeRecord> fadingEdges;
extern std::vector<int32_t> paintedImages;
extern std::vector<sk_sp<SkBlender>> slotBlenders;
extern std::vector<bool> slotBackdropMatrix;
extern double motionMaxBytes;
extern std::unordered_map<int, EmbeddedPicture> embeddedPictures;
extern std::unordered_map<uint32_t, int> embeddedReaders;
extern std::vector<EmbeddedRaster> embeddedRasters;

inline SkBlender* slotBlender(int slot) {
    return slot < static_cast<int>(slotBlenders.size()) ? slotBlenders[slot].get() : nullptr;
}
sk_sp<SkRuntimeEffect> legacyVibrancyEffect(bool dark);
sk_sp<SkRuntimeEffect> blendEffect(int kind);
template <typename T>
inline sk_sp<SkBlender> backdropColorMatrixBlender(const T* matrix, const double* coverage) {
    const float uniforms[16] = {
        static_cast<float>(matrix[0]), static_cast<float>(matrix[5]), static_cast<float>(matrix[10]),
        static_cast<float>(matrix[1]), static_cast<float>(matrix[6]), static_cast<float>(matrix[11]),
        static_cast<float>(matrix[2]), static_cast<float>(matrix[7]), static_cast<float>(matrix[12]),
        static_cast<float>(matrix[4]), static_cast<float>(matrix[9]), static_cast<float>(matrix[14]),
        static_cast<float>(coverage[0]), static_cast<float>(coverage[1]),
        static_cast<float>(coverage[2]), static_cast<float>(coverage[3])};
    return blendEffect(0)->makeBlender(SkData::MakeWithCopy(uniforms, sizeof(uniforms)));
}
bool sourceLinearBlendMode(int mode);
extern const SkBlendMode viewBlendModes[peach_style_store::kUIKitBlendCount];
int viewBlendEffect(unsigned mode);
inline bool isBlenderMode(int blendMode) {
    return blendMode == kPaintBlendRuntime || blendMode == kPaintBlendMatrix;
}

double shadowMotionDivisor(int slot, int tag, double w, double h, const double* radii,
                           double sigma, double motionMs);
double recordingScale(const Walk& walk);
void settleOnCanvasPixels(const Walk& walk, double& x, double& y, double& w, double& h);
double recordingPendingScale(SkCanvas* canvas);
void addInk(Walk& walk, const SkRect& local);
void nodeMatrix(const Walk& walk, int slot, double x, double y, double out[9]);
void leafSize(int slot, double& width, double& height);
template <typename Record>
inline bool leafSizeCurrent(int slot, const Record& record) {
    double width, height;
    leafSize(slot, width, height);
    return width == record.boxWidth && height == record.boxHeight;
}
bool paintedBox(const Walk& walk, int slot, double parentX, double parentY, double& x,
                double& y, double& w, double& h);
void paintFill(Walk& walk, float r, float g, float b, float a, double x, double y,
               double w, double h, double tl, double tr, double br, double bl,
               double shape, int antiAlias, int blendMode, SkShader* shader,
               SkBlender* blender, int caRounded, const peach_paint::CssRoundedBox* cssBox = nullptr,
               bool coreAnimationLayer = false);
bool outsideClip(double x, double y, double w, double h, const Clip& clip);
bool outsideDamage(const Walk& walk, const SkMatrix& m, double x, double y, double w, double h);

extern bool prewarmStopped;
extern double prewarmPass;
extern int prewarmUnfinished;
extern bool prewarmRealize;
struct PrewarmSlice {
    double deadline = 0, reachX = 1, reachY = 1;
    bool requireProgress = true, resumable = true;
    // work counters, budget stop, realized flag, bounds, bytes and replay time
    std::array<double, 13> counts{};
    SkCanvas* reachCanvas = nullptr;
    double reachDpr = 1, viewRight = 0, viewBottom = 0;
    unsigned surface = 0;
    double generation = 0;
    int completedNodes = 0;
};
extern PrewarmSlice prewarmSlice;
void leavePrewarmUnfinished(bool stop);
bool prewarmOutOfBudget(bool host);

enum FlattenMode { kFlattenPoints = 1, kFlattenScreen, kFlattenWarp };

#ifndef PEACH_STANDALONE_CORE
struct LiveImageCache {
    enum class Output { Other, Empty, Image };
    Output output = Output::Other;
    bool needsResolve = false;
    bool hasTint = false;
    bool rootRtl = false;
    bool dark = false;
    int tag = -1;
    int node = 0;
    int rtl = -1;
    double selfGen = -1;
    double boxWidth = 0, boxHeight = 0;
    double dpr = 0;
    double paintEpoch = -1;
    uint64_t frameRevision = 0;
    std::string uri;
    std::shared_ptr<const peach_image::DeviceFrameSlot> frameSlot;
    ImageRecord record;
};
extern peach_style_store::SlotPool<LiveImageCache> liveImages;
#endif

const ImageRecord* opaqueImageRecord(int slot);

struct CoverChain {
    static constexpr int kMax = 6;
    int slots[kMax] = {};
    int tags[kMax] = {};
    int len = 0;
    int parentSlot = -1;
    int parentTag = -1;
    double left = 0, top = 0, scaleX = 1, scaleY = 1;
    bool soleLeaf = false;
};

struct OverviewItem;
struct OverviewAnchor;
bool inspectOverviewDrawable(Walk& walk, peach_recorded::WalkDrawable* drawable,
                             double zoom, double ox, double oy, double dtx, double dty,
                             int depth, uint32_t itemIdx, OverviewItem& out,
                             std::vector<int32_t>& staticImgSlots,
                             std::vector<int32_t>& paintedImgSlots,
                             std::vector<OverviewAnchor>& anchors);

bool drawDirectSoleClipImage(Walk& walk, SkCanvas* target, double x, double y,
                             double w, double h, const double radii[4], double shape,
                             bool hasFill, const float fill[4], double fillShape,
                             int fillAA, int fillCaRounded, const CoverChain& cover);
// uniform rounded overflow clip evaluated on the live playback canvas so
// zoomed-out GPU draws switch cleanly to analytic clipRRect without recompiling,
// and a deferred plain solid fill is skipped while an opaque full-bleed child
// image covers the box.
struct OverviewOverlay;
class RetainedContinuousClipDraw final : public peach_recorded::WalkDrawable {
public:
    uint8_t walkKind() const override { return peach_recorded::kWalkDrawableClip; }
    friend bool inspectOverviewDrawable(Walk&, peach_recorded::WalkDrawable*, double,
                                        double, double, double, double, int, uint32_t,
                                        OverviewItem&, std::vector<int32_t>&,
                                        std::vector<int32_t>&, std::vector<OverviewAnchor>&,
                                        std::vector<OverviewOverlay>&);
    RetainedContinuousClipDraw(double x, double y, double w, double h, const double radii[4],
                               double shape, const double widths[4],
                               sk_sp<SkDrawable> program, sk_sp<SkPicture> picture,
                               bool hasFill, const float fill[4], double fillShape,
                               int fillAA, int fillCaRounded, const CoverChain& cover)
        : fX(x), fY(y), fW(w), fH(h), fShape(shape),
          fProgram(std::move(program)), fPicture(std::move(picture)),
          fHasFill(hasFill), fFillShape(fillShape), fFillAA(fillAA),
          fFillCaRounded(fillCaRounded), fCover(cover) {
        std::copy_n(radii, 4, fRadii);
        std::copy_n(widths, 4, fWidths);
        if (hasFill) std::copy_n(fill, 4, fFill);
    }
    bool dispatchDirect(SkCanvas* target, peach_recorded::ProgramCanvas& pc) override {
        if (fCover.soleLeaf && retainedWalk &&
            drawDirectSoleClipImage(*retainedWalk, target, fX, fY, fW, fH, fRadii, fShape,
                                    fHasFill, fFill, fFillShape, fFillAA, fFillCaRounded, fCover)) {
            return true;
        }
        drawDeferredFill(target);
        SkAutoCanvasRestore restore(target, true);
        peach_box_clip_padding(target, fX, fY, fW, fH, fRadii[0], fRadii[1], fRadii[2], fRadii[3],
                               fShape, fWidths[0], fWidths[1], fWidths[2], fWidths[3]);
        SkCanvas* previous = retainedWalk ? retainedWalk->canvas : nullptr;
        if (retainedWalk) retainedWalk->canvas = target;
        if (fProgram) pc.drawNestedClipped(fProgram.get());
        else if (fPicture) target->drawPicture(fPicture.get());
        if (retainedWalk) retainedWalk->canvas = previous;
        return true;
    }
private:
    bool fillOccluded() const {
        if (fCover.len <= 0 || drawsWireframe()) return false;
        for (int i = 0; i < fCover.len; i++) {
            const int s = fCover.slots[i];
            const int tag = fCover.tags[i];
            if (s < 0 || ints(s)[kTag] != tag) return false;
            const double* sd = doubles(s);
            if (sd[kOpacity] != 1 || sd[kStickyHidden] != 0) return false;
            if (retainedWalk) {
                if (retainedWalk->excludedSlots &&
                    std::binary_search(retainedWalk->excludedSlots->begin(),
                                       retainedWalk->excludedSlots->end(), s))
                    return false;
                if (retainedWalk->excluded &&
                    std::binary_search(retainedWalk->excluded->begin(),
                                       retainedWalk->excluded->end(), tag))
                    return false;
            }
        }
        const int leafSlot = fCover.slots[fCover.len - 1];
        const auto* rec = opaqueImageRecord(leafSlot);
        if (!rec || !rec->live || !rec->image || !rec->image->isOpaque()) return false;
        const int imgFlags = static_cast<int>(rec->lanes[peach_image_paint::kFlags]);
        if (imgFlags & (peach_image_paint::kBlurred | peach_image_paint::kCapPatches |
                        peach_image_paint::kWireframe | peach_image_paint::kContentsCenter |
                        peach_image_paint::kSwiftSnap))
            return false;
        if (rec->lanes[peach_image_paint::kAlpha] < 1 ||
            rec->lanes[peach_image_paint::kBlurRadius] != 0 ||
            rec->lanes[peach_image_paint::kTint + 3] >= 0)
            return false;
        for (int i = 0; i < 4; i++) {
            if (!std::isfinite(rec->lanes[peach_image_paint::kPad + i]) ||
                rec->lanes[peach_image_paint::kRadii + i] > 0)
                return false;
        }
        const double iw = rec->image->width(), ih = rec->image->height();
        const double recW = doubles(leafSlot)[kWidth], recH = doubles(leafSlot)[kHeight];
        const double padL = rec->lanes[peach_image_paint::kPad];
        const double padT = rec->lanes[peach_image_paint::kPad + 1];
        const double padR = rec->lanes[peach_image_paint::kPad + 2];
        const double padB = rec->lanes[peach_image_paint::kPad + 3];
        const double contentW = recW - padL - padR;
        const double contentH = recH - padT - padB;
        if (iw <= 0 || ih <= 0 || recW <= 0 || recH <= 0 || contentW <= 0 || contentH <= 0)
            return false;
        constexpr double kEps = 1e-3;
        if (rec->boxWidth > 0 && rec->boxHeight > 0 &&
            (std::abs(rec->boxWidth - recW) > kEps || std::abs(rec->boxHeight - recH) > kEps))
            return false;
        const int mode = static_cast<int>(rec->lanes[peach_image_paint::kMode]);
        if (mode == peach_image::kRepeat) return false;
        double placeOut[10];
        if (imgFlags & peach_image_paint::kPlaced) {
            std::copy_n(rec->lanes + peach_image_paint::kPlacement, 10, placeOut);
        } else {
            double placeIn[26];
            std::copy_n(rec->lanes + peach_image_paint::kPlacement, 26, placeIn);
            placeIn[0] = mode;
            placeIn[2] = iw;
            placeIn[3] = ih;
            placeIn[4] = contentW;
            placeIn[5] = contentH;
            peach_image::place(placeIn, placeOut);
        }
        const double contentLeft = fCover.left + padL * fCover.scaleX;
        const double contentTop = fCover.top + padT * fCover.scaleY;
        const double contentRight = contentLeft + contentW * fCover.scaleX;
        const double contentBottom = contentTop + contentH * fCover.scaleY;
        const double dstLeft = contentLeft + (placeOut[4] + placeOut[5]) * fCover.scaleX;
        const double dstTop = contentTop + (placeOut[6] + placeOut[7]) * fCover.scaleY;
        const double dstRight = dstLeft + placeOut[8] * fCover.scaleX;
        const double dstBottom = dstTop + placeOut[9] * fCover.scaleY;
        const double parentLeft = std::max(contentLeft, dstLeft);
        const double parentTop = std::max(contentTop, dstTop);
        const double parentRight = std::min(contentRight, dstRight);
        const double parentBottom = std::min(contentBottom, dstBottom);
        return parentLeft <= kEps && parentTop <= kEps &&
               parentRight >= fW - kEps && parentBottom >= fH - kEps;
    }
    void drawDeferredFill(SkCanvas* canvas) const {
        if (!fHasFill || fillOccluded()) return;
        const double pendingScale = retainedWalk ? recordingScale(*retainedWalk) : 1.0;
        peach_box_fill(canvas, fFill[0], fFill[1], fFill[2], fFill[3], fX, fY, fW, fH,
                       fRadii[0], fRadii[1], fRadii[2], fRadii[3], fFillShape, fFillAA, -1,
                       nullptr, nullptr, fFillCaRounded, pendingScale);
    }
    SkRect onGetBounds() override { return SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f); }
    void onDraw(SkCanvas* canvas) override {
        drawDeferredFill(canvas);
        SkAutoCanvasRestore restore(canvas, true);
        peach_box_clip_padding(canvas, fX, fY, fW, fH, fRadii[0], fRadii[1], fRadii[2], fRadii[3],
                               fShape, fWidths[0], fWidths[1], fWidths[2], fWidths[3]);
        SkCanvas* previous = retainedWalk ? retainedWalk->canvas : nullptr;
        if (retainedWalk) retainedWalk->canvas = canvas;
        if (fProgram) peach_recorded::draw(canvas, fProgram.get());
        else if (fPicture) canvas->drawPicture(fPicture.get());
        if (retainedWalk) retainedWalk->canvas = previous;
    }
    double fX, fY, fW, fH, fShape;
    double fRadii[4], fWidths[4];
    sk_sp<SkDrawable> fProgram;
    sk_sp<SkPicture> fPicture;
    bool fHasFill = false;
    float fFill[4] = {};
    double fFillShape = -1;
    int fFillAA = 1, fFillCaRounded = 0;
    CoverChain fCover;
};

// Shadows, borders, and Inked canvases (walk_shadows_borders.cpp)
sk_sp<SkRuntimeEffect> inkEffect();
sk_sp<SkColorFilter> inkFilter(sk_sp<SkShader> shader);
class InkCanvas final : public SkPaintFilterCanvas {
public:
    InkCanvas(SkCanvas* canvas, sk_sp<SkShader> ink, sk_sp<SkColorFilter> filter)
            : SkPaintFilterCanvas(canvas), fInk(std::move(ink)), fFilter(std::move(filter)) {}

protected:
    bool onFilter(SkPaint& paint) const override {
        SkColor4f color = paint.getColor4f();
        const SkShader* shader = paint.getShader();
        SkColor4f constant;
        if (fColored || (shader && !as_SB(shader)->isConstant(&constant))) {
            paint.setColorFilter(SkColorFilters::Compose(fFilter, paint.refColorFilter()));
            return true;
        }
        if (shader) color = {constant.fR, constant.fG, constant.fB, constant.fA * color.fA};
        if (const SkColorFilter* own = paint.getColorFilter()) {
            color = own->filterColor4f(color, sk_srgb_singleton(), sk_srgb_singleton());
        }
        paint.setColorFilter(nullptr);
        paint.setShader(fInk);
        paint.setAlphaf(color.fA);
        return true;
    }

    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix,
                       const SkPaint* paint) override {
        SkAutoCanvasRestore restore(this, true);
        if (matrix) this->concat(*matrix);
        if (paint) {
            const SkRect bounds = picture->cullRect();
            this->saveLayer(&bounds, paint);
        }
        picture->playback(this);
    }

    void onDrawImage2(const SkImage* image, SkScalar x, SkScalar y,
                      const SkSamplingOptions& sampling, const SkPaint* paint) override {
        Colored colored(this);
        SkPaintFilterCanvas::onDrawImage2(image, x, y, sampling, paint);
    }

    void onDrawImageRect2(const SkImage* image, const SkRect& src, const SkRect& dst,
                          const SkSamplingOptions& sampling, const SkPaint* paint,
                          SrcRectConstraint constraint) override {
        Colored colored(this);
        SkPaintFilterCanvas::onDrawImageRect2(image, src, dst, sampling, paint, constraint);
    }

    void onDrawImageLattice2(const SkImage* image, const Lattice& lattice, const SkRect& dst,
                             SkFilterMode filter, const SkPaint* paint) override {
        Colored colored(this);
        SkPaintFilterCanvas::onDrawImageLattice2(image, lattice, dst, filter, paint);
    }

    void onDrawAtlas2(const SkImage* image, const SkRSXform xforms[], const SkRect src[],
                      const SkColor colors[], int count, SkBlendMode mode,
                      const SkSamplingOptions& sampling, const SkRect* cull,
                      const SkPaint* paint) override {
        Colored colored(this);
        SkPaintFilterCanvas::onDrawAtlas2(image, xforms, src, colors, count, mode, sampling, cull,
                                          paint);
    }

    void onDrawEdgeAAImageSet2(const ImageSetEntry set[], int count, const SkPoint dstClips[],
                               const SkMatrix preViewMatrices[], const SkSamplingOptions& sampling,
                               const SkPaint* paint, SrcRectConstraint constraint) override {
        Colored colored(this);
        SkPaintFilterCanvas::onDrawEdgeAAImageSet2(set, count, dstClips, preViewMatrices, sampling,
                                                   paint, constraint);
    }

    void onDrawVerticesObject(const SkVertices* vertices, SkBlendMode mode,
                              const SkPaint& paint) override {
        Colored colored(this);
        SkPaintFilterCanvas::onDrawVerticesObject(vertices, mode, paint);
    }

    void onDrawPatch(const SkPoint cubics[12], const SkColor colors[4], const SkPoint texCoords[4],
                     SkBlendMode mode, const SkPaint& paint) override {
        Colored colored(this);
        SkPaintFilterCanvas::onDrawPatch(cubics, colors, texCoords, mode, paint);
    }

private:
    // a draw whose paint the draw itself colors, for its length
    class Colored {
    public:
        explicit Colored(const InkCanvas* canvas) : fCanvas(canvas) { fCanvas->fColored = true; }
        ~Colored() { fCanvas->fColored = false; }

    private:
        const InkCanvas* fCanvas;
    };

    sk_sp<SkShader> fInk;
    sk_sp<SkColorFilter> fFilter;
    mutable bool fColored = false;
};

// replays a kPaintBlendMatrix subtree directly with kSrcOver using device-space ink.
class MatrixInkCanvas final : public SkPaintFilterCanvas {
public:
    MatrixInkCanvas(SkCanvas* canvas, sk_sp<SkShader> deviceInk)
            : SkPaintFilterCanvas(canvas), fTarget(canvas), fDeviceInk(std::move(deviceInk)) {}

protected:
    bool onFilter(SkPaint& paint) const override {
        SkMatrix toLocal;
        if (!fTarget->getLocalToDevice().asM33().invert(&toLocal)) return false;
        auto ink = fDeviceInk->makeWithLocalMatrix(toLocal);
        SkColor4f color = paint.getColor4f();
        const auto* shader = paint.getShader();
        SkColor4f constant;
        if (shader && !as_SB(shader)->isConstant(&constant)) {
            // a displaced subtree returns as a shader. its coverage still masks the backdrop ink.
            auto mask = paint.refShader();
            if (auto filter = paint.refColorFilter()) mask = mask->makeWithColorFilter(std::move(filter));
            ink = SkShaders::Blend(SkBlendMode::kDstIn, std::move(ink), std::move(mask));
        } else {
            if (shader) color = {constant.fR, constant.fG, constant.fB, constant.fA * color.fA};
            if (const SkColorFilter* own = paint.getColorFilter())
                color = own->filterColor4f(color, sk_srgb_singleton(), sk_srgb_singleton());
        }
        paint.setColorFilter(nullptr);
        paint.setShader(std::move(ink));
        paint.setAlphaf(color.fA);
        return true;
    }

    void onDrawImage2(const SkImage* image, SkScalar x, SkScalar y,
                      const SkSamplingOptions& sampling, const SkPaint* paint) override {
        if (!image) return;
        const SkRect src = SkRect::Make(image->dimensions());
        const SkRect dst = SkRect::MakeXYWH(x, y, src.width(), src.height());
        this->onDrawImageRect2(image, src, dst, sampling, paint, kFast_SrcRectConstraint);
    }

    void onDrawImageRect2(const SkImage* image, const SkRect& src, const SkRect& dst,
                          const SkSamplingOptions& sampling, const SkPaint* paint,
                          SrcRectConstraint) override {
        if (!image || src.isEmpty() || dst.isEmpty()) return;
        SkMatrix toLocal;
        if (!fTarget->getLocalToDevice().asM33().invert(&toLocal)) return;
        const float sx = dst.width() / src.width();
        const float sy = dst.height() / src.height();
        const SkMatrix imgMatrix = SkMatrix::MakeAll(
                sx, 0, dst.left() - src.left() * sx,
                0, sy, dst.top() - src.top() * sy,
                0, 0, 1);
        auto mask = image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp, sampling);
        if (!mask) return;
        if (src != SkRect::Make(image->dimensions())) {
            mask = SkShaders::CoordClamp(std::move(mask), src);
        }
        mask = mask->makeWithLocalMatrix(imgMatrix);
        SkPaint p;
        p.setAntiAlias(paint ? paint->isAntiAlias() : false);
        float alpha = paint ? paint->getAlphaf() : 1.0f;
        if (paint) {
            if (const SkColorFilter* cf = paint->getColorFilter()) {
                SkColor color;
                SkBlendMode mode;
                if (cf->asAColorMode(&color, &mode) && mode == SkBlendMode::kSrcIn)
                    alpha *= static_cast<float>(SkColorGetA(color)) * (1.0f / 255.0f);
            }
        }
        p.setAlphaf(alpha);
        p.setShader(SkShaders::Blend(SkBlendMode::kDstIn,
                                     fDeviceInk->makeWithLocalMatrix(toLocal),
                                     std::move(mask)));
        this->SkNWayCanvas::onDrawRect(dst, p);
    }

    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix,
                       const SkPaint* paint) override {
        SkAutoCanvasRestore restore(this, true);
        if (matrix) this->concat(*matrix);
        if (paint) {
            const SkRect bounds = picture->cullRect();
            this->saveLayer(&bounds, paint);
        }
        picture->playback(this);
    }

private:
    SkCanvas* fTarget;
    sk_sp<SkShader> fDeviceInk;
};

class TintFilterCanvas final : public SkPaintFilterCanvas {
public:
    TintFilterCanvas(SkCanvas* canvas, sk_sp<SkColorFilter> filter)
            : SkPaintFilterCanvas(canvas), fFilter(std::move(filter)) {}

protected:
    bool onFilter(SkPaint& paint) const override {
        if (const SkColorFilter* existing = paint.getColorFilter()) {
            paint.setColorFilter(SkColorFilters::Compose(fFilter, sk_ref_sp(existing)));
        } else {
            paint.setColorFilter(fFilter);
        }
        return true;
    }

    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix,
                       const SkPaint* paint) override {
        SkAutoCanvasRestore restore(this, true);
        if (matrix) this->concat(*matrix);
        if (paint) {
            const SkRect bounds = picture->cullRect();
            this->saveLayer(&bounds, paint);
        }
        picture->playback(this);
    }

private:
    sk_sp<SkColorFilter> fFilter;
};
class PathAlphaCanvas final : public SkPaintFilterCanvas {
public:
    PathAlphaCanvas(SkCanvas* canvas, float alpha, bool inspect)
            : SkPaintFilterCanvas(canvas), fAlpha(alpha), fInspect(inspect) {}

    bool singlePath() const { return fValid && fCount == 1; }

protected:
    bool onFilter(SkPaint& paint) const override {
        if (fInspect) {
            fCount++;
            fValid &= fPath && paint.asBlendMode() == SkBlendMode::kSrcOver &&
                      !paint.getImageFilter() && !paint.getMaskFilter() &&
                      !paint.getColorFilter();
            return false;
        }
        paint.setAlphaf(paint.getAlphaf() * fAlpha);
        return true;
    }

    void onDrawPath(const SkPath& path, const SkPaint& paint) override {
        fPath = true;
        SkPaintFilterCanvas::onDrawPath(path, paint);
        fPath = false;
    }

    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix,
                       const SkPaint* paint) override {
        if (paint) {
            fValid = false;
            return;
        }
        SkAutoCanvasRestore restore(this, true);
        if (matrix) this->concat(*matrix);
        picture->playback(this);
    }

    SaveLayerStrategy getSaveLayerStrategy(const SaveLayerRec& rec) override {
        fValid = false;
        return SkPaintFilterCanvas::getSaveLayerStrategy(rec);
    }

    void onDrawShadowRec(const SkPath&, const SkDrawShadowRec&) override { fValid = false; }

private:
    float fAlpha;
    bool fInspect;
    bool fPath = false;
    mutable bool fValid = true;
    mutable int fCount = 0;
};
class Inked {
public:
    Inked(SkCanvas* target, sk_sp<SkShader> ink, const SkRect* textLayer) : fTarget(target) {
        if (!ink) return;
        if (textLayer) {
            fLayer = *textLayer;
            fInk = std::move(ink);
            target->saveLayer(SkCanvas::SaveLayerRec(&fLayer, nullptr, nullptr,
                                                     SkTileMode::kClamp, nullptr, 0));
        } else if (sk_sp<SkColorFilter> filter = inkFilter(ink)) {
            fFiltered.emplace(target, std::move(ink), std::move(filter));
        }
    }

    ~Inked() {
        if (!fInk) return;
        SkPaint paint;
        paint.setShader(fInk);
        paint.setBlendMode(SkBlendMode::kSrcIn);
        fTarget->drawRect(fLayer, paint);
        fTarget->restore();
    }

    SkCanvas* canvas() { return fFiltered ? &*fFiltered : fTarget; }

private:
    SkCanvas* fTarget;
    sk_sp<SkShader> fInk;
    SkRect fLayer = SkRect::MakeEmpty();
    std::optional<InkCanvas> fFiltered;
};
sk_sp<SkShader> glassInkShader(double id, double offsetX, double offsetY);
sk_sp<SkShader> inkShader(const Walk& walk, int slot, double w, double h);
peach_glass::Key glassKey(const Walk& walk, int slot, double x, double y, double w, double h,
                          double pathGen);
sk_sp<SkImageFilter> contentShadowFilter(int slot);
// how far past its content a content shadow paints, 0 without one
double contentShadowReach(int slot);
// whether a core animation shadow falls from the content, which needs no box
bool castsLayerShadow(int slot);
constexpr double kLittleGlowReach = 4;
const SkGradient& littleGlowProfile();
// bound the overview warm list and lookups even for tiny rim masks.
constexpr size_t kRimShadowImages = 64;
void paintShadows(SkCanvas* canvas, int damageId, int slot, int kind, double x, double y, double w,
                  double h, const double* radii, double opacity, double rootScale,
                  double motionMs = -1, bool glass = false);
void paintSilhouetteShadow(const Walk& walk, SkCanvas* canvas, int caster, double childX,
                           double childY, double opacity);
SkRect prepareGradientMask(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                           const double* radii, double squircle, bool borderClip, double dpr);
void clipBackgroundBox(SkCanvas* canvas, const double* edges, double x, double y, double w,
                       double h, const double* radii, double squircle);
void paintBorderArea(SkCanvas* canvas, int slot, double x, double y, double w, double h, double dpr,
                     bool text);
void clipBorderArea(SkCanvas* canvas, int slot, double x, double y, double w, double h, double dpr,
                    bool text);
bool paintGradient(Walk& walk, int slot, double x, double y, double w, double h,
                   const double* radii, double shape, bool antiAlias, bool shareInsetClip);
void paintOwnBackground(SkCanvas* canvas, bool gpu, bool dark, int slot, double x, double y,
                        bool firstOnly);
void paintNodeBorder(SkCanvas* canvas, int slot, double x, double y,
                     double w, double h, double shape, int bits, double dpr, bool android, bool mask = false);
void paintTableBorders(Walk& walk, int slot, double x, double y);
SkM44 depthTransform(const double* matrix, double x, double y);
#if defined(__APPLE__)
bool drawCssBlurredCircle(Walk& walk, int slot, double x, double y, double w, double h, bool transformed);
#endif
bool directTintSubtree(const Walk& walk, int slot, double pathGen, bool isRoot, int& budget);
bool directMatrixInkSubtree(const Walk& walk, int slot, double pathGen, bool isRoot, int& budget);
bool pictureMatrixInkSafe(SkCanvas* target, const SkPicture* picture);

// Text leaf drawing (walk_text.cpp)
void paintParagraph(SkCanvas* canvas, const TextRecord& record, float x, float y, float scale);
void drawText(SkCanvas* canvas, const TextRecord& record, double x, double y,
              double pendingDeviceScale, int slot, double walkDpr, int flags = 0);
void drawFieldHandles(SkCanvas* canvas, int slot, double x, double y, double dpr);
// `drawn` leaves out the room the font reserves for letters this text does not have
SkRect measureTextInk(const TextRecord& record, bool drawn = false);
const SkRect& textLetters(TextRecord& record);
const SkRect& textInk(TextRecord& record);
int textLayoutOrigin(int slot, double& x, double& y, bool& transformed);
bool textCurrent(int slot, double dpr, double fontGeneration, int flags);
void textBranchEmbeds(int slot, std::vector<int>& embeds);
bool paintEmbedded(Walk& walk, int slot, double x, double y, double w, double h);
#ifndef PEACH_STANDALONE_CORE
bool importedTextLeaf(double dpr, double fontGeneration, int slot);
bool prepareWalkTextLeaf(const Walk& walk, int slot, double x, double y, double width);
#endif

// Image & picture leaf drawing (walk_image.cpp)
const double* imageClipRadii(int slot, const ImageRecord& record, const double* radii);
void drawImage(const Walk& walk, SkCanvas* canvas, const ImageRecord& record, double x,
               double y, double w, double h, const double* radii);
#ifndef PEACH_STANDALONE_CORE
bool paintNativeLiveImage(Walk& walk, int slot, double x, double y, double w, double h);
void refreshReplayedLiveImage(const Walk& walk, int slot, ImageRecord& rec);
bool importedImageLeaf(const Walk& walk, int slot);
#endif
const ImageRecord* opaqueImageRecord(int slot);
bool listRowMoving(int slot);
void recordStaticImagePainted(int slot);
bool isPlainClipChainNode(int slot, bool isLeaf);
bool drawDirectSoleClipImage(Walk& walk, SkCanvas* target, double x, double y,
                             double w, double h, const double radii[4], double shape,
                             bool hasFill, const float fill[4], double fillShape,
                             int fillAA, int fillCaRounded, const CoverChain& cover);

// Scroll & frame table (walk_scroll_table.cpp)
bool opaqueBackground(int slot, SkColor4f& color, double inset = 0);
bool tickIndicator(int slot, double now);
void dropIndicator(int slot, bool release);
peach_damage::Damage indicatorDamage(int slot, bool chrome);
void drawIndicator(SkCanvas* canvas, int slot, double x, double y, double w, double h);
void addCover(const Walk& walk, int slot, double childX, double childY);
bool readerHeld(const Walk& walk, int slot, double childX, double childY);
void scrollVisit(const Walk& walk, int slot, double childX, double childY);
void releaseScrollBackings(uintptr_t target);
bool scrollContent(Walk& walk, int slot, double childX, double childY, double txOffX,
                   double txOffY, const Clip* clip, double pathGen);
void releaseFrameTables(uintptr_t target);
bool tableAbort(int reason);
bool tableSplit(TableOp op);
bool tableVisit(Walk& walk, int slot, double childX, double childY, double txOffX,
                double txOffY, const Clip* clip, double pathGen, bool chunk);
bool runFrameTableWalk(Walk& walk, SkCanvas* canvas, SkCanvas* target, uintptr_t targetId,
                       int slot, int self, int level, double childX, double childY,
                       double txOffX, double txOffY, int flags, int hasClip,
                       double clipLeft, double clipTop, double clipRight, double clipBottom,
                       double dpr, int surfaceWidth, int surfaceHeight, double layoutVersion,
                       double floor, double paintEpoch, double fontGeneration, bool isolated,
                       const Clip* walkClip, double pathGen, int& outDrawn);
bool scrollRefresh(Walk& walk, int slot, double x, double y, double w, double h);
bool stretches(int slot);
bool walkStretched(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                   double childY, double txOffX, double txOffY, double pathGen, const Clip* clip);
bool walkDisplaced(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                   double childY, double txOffX, double txOffY, double pathGen, const Clip* clip);

extern bool drawingSourceProjections;
struct RetainedSite {
    int32_t tag = -1;
    bool live = false;
    bool presented = false;
    bool everStatic = false;
};
extern std::vector<RetainedSite> retainedSites;
void retainedSite(int slot, bool live);
inline bool presentedSite(int slot) {
    return slot < static_cast<int>(retainedSites.size()) && retainedSites[slot].presented &&
           retainedSites[slot].tag == ints(slot)[kTag];
}
inline peach_paint::RefreshFrame refreshFrame(const Walk& walk) {
    return {walk.android, (static_cast<int64_t>(walk.paintEpoch) & 1) != 0,
            !(walk.flags & kWalkJsText), walk.frameMs, walk.deviceScale > 0 ? walk.deviceScale : 1,
            walkFonts ? walkFonts : callerFonts};
}

// Forward declarations from core walk (walk.cpp)
void walkChildren(Walk& walk, int parent, double childX, double childY, double txOffX,
                  double txOffY, const Clip* clip, double pathGen);

void visit(Walk& walk, int slot, double childX, double childY, double txOffX, double txOffY,
           const Clip* clip, double pathGen, bool chunk);

struct PreservedChildren {
    size_t base, split, end;
};
std::optional<PreservedChildren> orderAroundParent(Walk&, int slot, double childX, double childY);
void drawPreservedRange(Walk&, int parent, size_t begin, size_t end, double childX, double childY,
                        double txOffX, double txOffY, double pathGen, bool soleChild);

// a morphing glass container's members and their content (glass_container.h)
bool recordGlassMember(Walk& walk, int slot, double x, double y, double w, double h,
                       double childX, double childY, double txOffX, double txOffY,
                       double pathGen);
void drawGlassContainerContent(Walk& walk, int slot, double x, double y);
void glassAnimationDamage(const Walk& walk, SkCanvas* canvas, double x, double y, double w,
                          double h);
extern "C" void peach_paint_glass_draw(int slot, int part);
extern "C" int peach_scene_dirty(int slot, int kind, int geometry);
extern "C" int peach_paint_mount_parent(int slot);
bool classificationCurrent(const Walk& walk, int slot, double pathGen);
void classifyNative(const Walk& walk, int slot, double pathGen);

void walkMasked(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                double childY, double txOffX, double txOffY, const Clip* clip, double pathGen,
                int paintBits);
void walkLevel(Walk& walk, int slot, int level, double childX, double childY, double txOffX,
               double txOffY, const Clip* clip, double pathGen);
void walkHosted(Walk& walk, int host, double childX, double childY, double txOffX,
                double txOffY, const Clip* clip, double pathGen);
bool stretches(int slot);
bool scrollRefresh(Walk& walk, int slot, double x, double y, double w, double h);
bool walkStretched(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                   double childY, double txOffX, double txOffY, const Clip* clip, double pathGen);
bool walkDisplaced(Walk& walk, int slot, double x, double y, double w, double h, double childX,
                   double childY, double txOffX, double txOffY, const Clip* clip, double pathGen);

void replay(Walk& walk, int slot, double x, double y, double childX, double childY,
            double txOffX, double txOffY, const Clip* clip, double pathGen, bool linearMoved);

bool backingDraw(Walk& walk, int slot, const sk_sp<SkPicture>& picture, const SkRect& bounds,
                 double x, double y);

// Host compositing (walk_hosts.cpp)
void bumpHostOverflowClipEpoch();
peach_host::Host* currentHost(const Walk& walk, int slot, float childAlpha);
peach_host::Host* recordHost(Walk& walk, int slot, double x, double y, double txOffX,
                             double txOffY, const Clip* clip, float childAlpha, int& record);
void prewarmHost(Walk& walk, int slot, double x, double y, double w, double h, bool clips,
                 double childX, double childY, double childTxOffX, double childTxOffY,
                 const Clip* childClip, double pathGen, float childAlpha, double opacity);
void hostMoved(const Walk& walk, int slot, double x, double y, double w, double h,
               const Clip* clip);
float childOpacity(const Walk& walk, int slot);
bool hostReplays(const Walk& walk, int slot);
void hostKey(const Walk& walk, int slot, double x, double y, double w, double h,
             double parentX, double parentY, double txOffX, double txOffY, const Clip* clip,
             double childAlpha, double key[kKeySize]);
bool subtreeHoldsRaster(int slot);
bool prepareRasterTransformFullRedraw(int root, double paintFloor);
peach_host::Host* createSlotHost(int slot);
bool presentsHostLayers(const Walk& walk);
bool autoRetainedGpu(const Walk& walk, int slot);
void publishLayerHost(const Walk& walk, peach_host::Host& host);
void compositeHost(Walk& walk, peach_host::Host& host, int slot, double x, double y, double w,
                   double h, const Clip* clip, bool clips, double childX, double childY,
                   double txOffX, double txOffY, const Clip* childClip, double pathGen,
                   int record);
int recordNatively(Walk& walk, int slot, peach_host::Host& host, double x, double y,
                   double childX, double childY, double txOffX, double txOffY, float childAlpha,
                   int reasons, bool prewarm);
int recordHostChunks(int host, double childX, double childY, double dpr,
                     const std::function<int(SkCanvas*, int, double, double)>& walkChild);

// Retained paint programs (walk_retained.cpp)
void releaseStill(RetainedPaint& record);
bool stillDraw(Walk& walk, SkCanvas* canvas, RetainedPaint& record);
bool retainedStatic(const Walk& walk, int slot, double pathGen);
void drawRetained(Walk& walk, SkCanvas* canvas, RetainedPaint& record, bool account = true,
                  double dx = 0, double dy = 0, double dtx = 0, double dty = 0);
void drawDirectChildren(Walk& walk, SkCanvas* target, peach_recorded::ProgramCanvas& pc,
                        RetainedPaint& record);
bool subtreeHasHost(int slot);
std::shared_ptr<RetainedPaint> findRetained(const Walk& walk, int slot,
                                            const double key[kRetainedKeys], uint64_t revision,
                                            bool motion);
std::shared_ptr<RetainedPaint> findDirectRetained(const Walk& walk, int slot, double parentX,
                                                  double parentY, double txOffX, double txOffY,
                                                  double pathGen);
std::shared_ptr<RetainedPaint> retainPaint(Walk& walk, int slot, double parentX,
                                           double parentY, double txOffX, double txOffY,
                                           double pathGen);
sk_sp<peach_recorded::WalkDrawable> makeRetainedDraw(std::shared_ptr<RetainedPaint> record,
                                                     bool account, double dx, double dy,
                                                     double dtx, double dty);
sk_sp<peach_recorded::WalkDrawable> makeLiveRetainedDraw(const Walk& walk, int slot, double x,
                                                         double y, double tx, double ty,
                                                         double pathGen);
inline peach_paint::CanvasNoteScale canvasAncestorScale(int slot) {
    for (int p = ints(slot)[kParent]; p >= 0; p = ints(p)[kParent]) {
        const auto scale = peach_paint::nodeFacts(p).noteScale;
        if (scale != peach_paint::CanvasNoteScale::none) return scale;
    }
    return peach_paint::CanvasNoteScale::none;
}

inline double walkCameraScale(Walk& walk, int slot) {
    const int parent = ints(slot)[kParent];
    if (parent >= 0 && parent == walk.lastCameraParent) return walk.lastCameraScale;
    const double scale = peach_scene::canvasCameraScale(slot);
    if (parent >= 0) {
        walk.lastCameraParent = parent;
        walk.lastCameraScale = scale;
    }
    return scale;
}
// the walk paints a node and its subtree under the interface style it pins:
// the scheme's paint stamp, the policies' dark, and the native pinned scheme.
struct SchemePin {
    SchemePin(Walk& walk, int scheme)
        : walk(walk), epoch(walk.paintEpoch), outer(walk.scheme),
          outerPinned(walkPinnedScheme),
          dark(peach_paint::policyContext.dark), on(scheme && scheme != walk.scheme) {
        if (!on) return;
        walk.scheme = scheme;
        walkPinnedScheme = scheme;
        walk.paintEpoch = paintEpochStamp(pinnedPaintEpoch, scheme == 2);
        peach_paint::policyContext.dark = scheme == 2;
    }
    ~SchemePin() {
        if (!on) return;
        walk.scheme = outer;
        walkPinnedScheme = outerPinned;
        walk.paintEpoch = epoch;
        peach_paint::policyContext.dark = dark;
    }
    Walk& walk;
    double epoch;
    int outer;
    int outerPinned;
    bool dark, on;
};

// Glass (walk_glass.cpp)
void paintGlassEdge(SkCanvas* canvas, double dpr, double deviceScale, double x, double y,
                    double w, double h, double cornerRadius, double lightAngle,
                    double intensity, double opacity);
int nearestGlassContainer(int slot);
double glassContainerSpacing(int slot);
bool glassLeavesThroughMorph(int slot);
bool swiftAnimationExiting(int slot);
void forgetGlassPublication(int slot);
constexpr int kBoxClips = 1;
constexpr int kBoxClipsOwnLayer = 2;
constexpr int kBoxDark = 4;
constexpr int kBoxGradient = 8;
constexpr int kBoxTransform = 16;
constexpr int kShadowsLegacy = 1;
constexpr int kShadowsContent = 2;
constexpr int kShadowsDark = 4;
constexpr int kShadowsClipped = 8;
constexpr int kShadowsOwnClip = 16;

extern double lastRetainedStats[kCensusStats];
extern std::vector<int32_t> hostContinues;
extern std::vector<int32_t> hostContinuesTaken;
extern std::vector<peach_host::Chunk> recordedChunks;
extern std::vector<int32_t> recordedReport;
struct PrewarmDone {
    int tag = -1;
    double pass = 0;
};
struct PrewarmSearch {
    int tag = -1;
    double pass = 0;
    std::array<double, 6> version{};
};
extern std::vector<PrewarmDone> prewarmDone;
extern std::vector<PrewarmSearch> prewarmSearches;
extern double nextPrewarmPass;
struct PrewarmInvalidation {
    int slot;
    uint64_t node;
};
extern std::vector<PrewarmInvalidation> prewarmInvalidations;
extern double prewarmInvalidationOverflows;
extern bool tracksPrewarmInvalidations;
extern std::unordered_set<int> hostKindSlots;
extern std::vector<uint8_t> hostKindPresent;
extern uint64_t hostKindVersion;
inline bool hasHostKindSlot(int slot) {
    return slot >= 0 && static_cast<size_t>(slot) < hostKindPresent.size() && hostKindPresent[slot] != 0;
}
inline void markHostKindSlot(int slot, bool on) {
    if (slot < 0) return;
    if (on && static_cast<size_t>(slot) >= hostKindPresent.size())
        hostKindPresent.resize(static_cast<size_t>(slot) + 1, 0);
    if (static_cast<size_t>(slot) < hostKindPresent.size()) hostKindPresent[slot] = on ? 1 : 0;
}
extern std::vector<double> paintClientInput;
extern std::vector<int32_t> excludedInput;
extern bool recordingLeafDeferred;
struct RetainedChildOrder {
    int tag = -1;
    uint64_t revision = 0;
    int flags = 0;
    std::vector<int32_t> children;
    std::vector<int32_t> sorted;
    std::vector<int32_t> dynamic;
    std::vector<double> z;
};
extern std::vector<std::unique_ptr<RetainedChildOrder>> retainedChildOrders;

// Core helpers called from extracted TUs (defined in walk.cpp)
const std::vector<int32_t>& resolveChildOrder(int parent);
bool cssPreservesDepth(int slot);
bool textCurrent(const Walk& walk, int slot);
bool imageCurrent(const Walk& walk, int slot);
bool pictureCurrent(const Walk& walk, int slot);
void clipOverflowBox(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                     const double* radii, double shape, const double* widths, int axis = ClipBoth);
void paintOwnBackground(Walk& walk, int slot, double x, double y, bool firstOnly);
void syncBases(peach_damage::Accumulator& a);
double readerReach(int slot);
bool subtreeOccludesBackdrop(int root, bool ownCoverOnly);
void paintBox(Walk& walk, int slot, double parentX, double parentY, double txOffX, double txOffY,
              const Clip* clip, double pathGen, int kind);
void drawCanvasOutline(Walk& walk, SkCanvas* canvas, int slot, double x, double y, double w,
                       double h, const double* radii, double alphaScale);
void armCulledHost(const Walk& walk, int slot, double parentX, double parentY, double txOffX,
                   double txOffY, const Clip* clip);
bool backingInMotion(const Walk& walk, const sk_sp<SkPicture>& picture);
void deviceMatrix(SkCanvas* canvas, const double* local, double out[9]);
bool damageKeeps(const Walk& walk, const SkIRect& ink);
bool hasViewportCullTransform(int slot, int flags);
bool boxOutsideViewport(Walk& walk, int slot, double x, double y, double w, double h,
                        double txOffX, double txOffY, const Clip* clip);
bool anchorLocalBounds(int slot, Rect& out);
bool drawsDirect(int slot);
void entryOrigin(int host, int child, double& x, double& y, double& pathGen);
void paintGlass(Walk& walk, int slot, double x, double y, double w, double h, double pathGen,
                double opacity);
bool glassDraw(Walk& walk, int slot, double x, double y, double w, double h, double pathGen);
void invalidatePaintContext(int flags);
bool admitPrewarmSlice(int root, bool realize, double stamp, double fonts,
                       double dpr, double reachX, double reachY, double budgetMs,
                       int requireProgress);
bool withinPrewarmReach(double x, double y, double w, double h);
bool clientHostLayerEnabled(const Walk& walk, int slot);
void publishBoxInputs(int slot);
void orderChildren(int parent);
bool opaqueFill(const Walk& walk, int slot, double pathGen);
bool viewportFill(const Walk& walk, int slot, double pathGen);
bool coversClip(const Walk& walk, int slot, double x, double y, double pathGen);
bool holdsProjection(int slot);
int findRetainedKey(const Walk& walk, int slot, double parentX, double parentY, double pathGen,
                    double key[kRetainedKeys]);
inline SkRect picturePaintBounds(int slot, const SkRect& cull, double w, double h) {
    if (!cull.isEmpty() && peach_style_store::visualResizeMode(slot) == PEACH_ENUM_resizeMode_stretch)
        return SkRect::MakeWH(w, h);
    return cull;
}
bool paintLeaf(Walk& walk, int slot, int kind, double x, double y, double w, double h);
void clearHostOverflowClipMemo();
sk_sp<SkRuntimeEffect> uikitGlassEffect(int index);
extern "C" void peach_glass_cache_dispose(double surface);
extern "C" void peach_glass_blur_dispose(double parent);
extern "C" void peach_paint_prewarm_queue(int slot);
extern "C" void peach_paint_context(int flags, double deviceScale);
extern "C" void peach_scene_invalidate_paint();
extern "C" void peach_transform_translate(int slot, double width, double height);
extern "C" int peach_image_paint_op(int op, int slot, SkCanvas* canvas, SkSurface* surface);
extern "C" int peach_host_finish_record(int id, double stamp, double font, double originX,
                                        double originY, double dpr, double opacity,
                                        double wireframe, int phase, int prewarm);
extern "C" int peach_host_edit_boundary(uint64_t node, int mutation, int invalidate, int cause);
extern "C" void peach_paint_capture_set(int slot, int live);
extern "C" void peach_scroll_transition(bool active);
extern "C" double peach_paint_policy(int slot, int operation, int flags);
extern "C" int peach_scene_paint_bounded(int slot, double version);
extern "C" uint32_t peach_paint_node_flags(int slot);
extern peach_damage::Rect motionBounds;
extern std::vector<int32_t> order;
extern int cullCounts[2];
constexpr double kMovingChildMs = 250;
struct MovedChild {
    double lastMs = 0;
    bool moving = false;
    bool present = false;
};
extern std::vector<MovedChild> movedChildren;
bool isChildMoving(int slot);
extern std::vector<uint8_t> presentationRead;
extern bool overviewRasterizing;
extern std::unordered_set<int> rasterActiveHosts;
extern double rasterParameters[9];
void clearScrollStrips();
void clearFrameTables();
void clearBackdropStreaks();
void clearRetainedPaints();
void clearRetainedOverview(RetainedPaint& record, SkCanvas* canvas);
void clearRimShadowImages();

}  // namespace peach_walk

int peach_paint_walk(
        SkCanvas* canvas, SkSurface* surface, int slot, int self, double childX, double childY,
        int flags, double txOffX, double txOffY, int hasClip, double clipLeft, double clipTop, double clipRight,
        double clipBottom, double dpr, int surfaceWidth, int surfaceHeight,
        double layoutVersion, double floor, double paintEpoch, double fontGeneration,
        int hasDamage, double damageLeft, double damageTop, double damageRight,
        double damageBottom, int damageId, double frameMs, double swiftUIOpacity,
        double deviceScale, double fonts,
        const std::shared_ptr<const std::vector<int32_t>>& excludedSlots,
        bool isolated);
