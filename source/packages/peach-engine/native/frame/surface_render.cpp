#include "../paint/glass_author_input.h"
#include "surface_render.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>
#include <utility>

#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkPixmap.h"
#include "include/encode/SkPngEncoder.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkSurface.h"

#include "../paint/symbol_image.h"
#include "../core/node_author.h"
#include "../core/node_record_columns.h"
#include "../core/node_stacking.h"
#include "../core/scene_ownership.h"
#include "../layout/yoga_pass_input.h"
#include "../image/image_cache.h"
#include "../composite/rotation_viewport.h"
#include "../paint/portal_frame.h"
#include "../paint/retained_census.h"
#include "../paint/text_transport.h"
#include "../paint/walk_inputs.h"
#include "../paint/paint_facts.h"
#include "../paint/text_input_paint.h"
#include "../paint/text_edit_menu.h"
#include "../paint/wireframe.h"
#include "../paint/boundary_policy.h"
#include "../paint/box_geometry.h"
#include "../core/value_codec.h"
#include "../paint/svg_client_wasm.h"
#include "../paint/svg_paint.h"
#include "../pointer_lane.h"
#include "../scene_bounds.h"
#include "../scene_geometry.h"
#include "../scene_table.h"
#include "../site_gate.h"
#include "../paint/zoom_source.h"
#include "../text/font_registry.h"
#include "zoom_overlay.h"

using namespace peach_scene;
namespace peach::shell { bool hasLiveAnimatedStyles(); }
std::array<peach_render::PreparedFrameSurface, peach_render::kMaxFrameSurfaces>
    peach_render::preparedFrameSurfaces;
void peach_paint_sync_root_glass(int slot, bool refresh, double now, double imageVersion);

extern "C" {
int32_t* peach_paint_excluded_input(int count);
void peach_paint_camera_motion(int on);
int32_t* peach_layout_damage_slots(int count);
int peach_paint_walk_flags(uint32_t input);
double peach_node_clock(int column, double delta);
double peach_paint_floor();
double peach_paint_epoch(int dark, int contrast, int pinned, int scheme);
double peach_font_frame(int operation, double value, unsigned length, int active);
const double* peach_backdrop_policy(int op, int slot, double query, int kit, double dpr, double w, double h);
void peach_paint_root_glass(int slot, double time, double layout, double revision, int refresh);
double peach_paint_glass_query(int operation, int slot, double a, double b, double c, double d);
int peach_paint_frame_eligibility(int slot, uint32_t input, double ck, double dpr);
const double* peach_scene_absolute_position(int slot, int self, int ignorePresentation);
const double* peach_paint_isolated_begin(SkCanvas* canvas, int slot, int mode);
int peach_paint_client_walk(SkCanvas* canvas, int slot, int self, double childX, double childY,
    uint32_t input, double txOffX, double txOffY, int hasClip, double clipLeft, double clipTop,
    double clipRight, double clipBottom, double dpr, double surfaceHandle, double layoutVersion,
    double floor, double paintEpoch, double fontGeneration, int hasDamage, double damageLeft,
    double damageTop, double damageRight, double damageBottom, int damageId, double frameMs,
    double swiftUIOpacity, double deviceScale, double fonts, int mode);
int peach_paint_scope(int field, int slot, int write);
int peach_overlay_base(int root, int damageId, SkSurface* surface, int count, int flags,
                       double tree, double layout, double result);
int peach_walk_motion_take(int damageId);
int peach_walk_host_continues();
int peach_walk_flat_dep();
int peach_walk_painted_image_base();
void peach_walk_drain_painted_images(int base);
void peach_material_dispose(double surface);
void peach_image_paint_dispose_surface(SkSurface* surface);
void peach_paint_backings_clear(SkCanvas* canvas);
double* peach_walk_retained_census();
void peach_scene_bookkeeping_flush(int root, int fresh, int self);
void peach_scene_bookkeeping_refresh();
void peach_damage_add(int id, int bucket, double left, double top, double right,
                      double bottom);
void peach_damage_level_clip(int id, int level);
int peach_damage_level0_clips(int id, double* out, int maxRects);
void peach_damage_begin(int id, double width, double height, double dpr, double threshold,
                        int forced, int root, double paintFloor);
void peach_damage_end(int id);
void peach_damage_base(int id, SkCanvas* canvas);
void peach_damage_overlay_unknown(int id);
uintptr_t peach_damage_read(int id, int which);
double* peach_damage_out();
void peach_glass_program_frame(SkSurface* surface, double id, double dpr, double now);
void peach_glass_frame(double surface, int width, int height, double epoch);
int peach_glass_cache_frame(double surface, double dpr, int damageId);
void peach_host_frame();
void peach_source_projection_begin(SkCanvas* canvas);
void peach_source_projection_end();
// compositor_recording.cpp, absent where the frame profile is not linked
__attribute__((weak)) void peach_rec_profile_note_damage(double damagedPixels, double framePixels);
__attribute__((weak)) double peach_rec_profile_phase_begin();
__attribute__((weak)) void peach_rec_profile_phase_end(int, double);
const double* peach_portal_plan_current(int query, int slot);
void peach_image_render_scale(double scale);
void peach_image_queue_root(int root, int sliced);
int peach_image_queued_count_for_root(int root);
void peach_paint_root_image(int slot, double version, double dpr);
int peach_image_kit_version();
void peach_paint_visibility(int root, double width, double height, int flags, double* counts);
void peach_portal_refresh_host(peach_node handle);
peach_node peach_scene_node_handle(int slot);
const double* peach_text_input_overlay_state(int operation, int allowed);
int peach_text_input_loupe_flags(int handle);
void peach_text_input_loupe(SkCanvas*, SkSurface*, double dpr, int handle, double now);
bool peach_paint_has_client_animations();
void peach_layout_set_frame_text(int surface, double fontManager, double flags);
#ifdef __EMSCRIPTEN__
const double* peach_ck_surface_flush(SkSurface* surface, bool presentPixels);
#endif
}

namespace {

// damage.h's buckets and reads
constexpr int kSourceBucket = 0;
constexpr int kReadSource = 0;
constexpr int kReadLastDamage = 6;
constexpr int kReadClip = 9;
constexpr int kReadMainClip = 11;
// walk.cpp's flags for a portal pass
constexpr int kWalkPortal = 1;
constexpr int kWalkNoViewportCull = 2;
constexpr int kCensusSize = std::size(peach_paint::kRetainedCensusNames);
constexpr const char* kClipReasons[] = {nullptr, "no-damage", "full-damage", "empty-damage",
    "empty-surface", "threshold"};

// what a client reads back from the frame it drove: whether it painted, the
// clip, the draws, the hosts that continue, the damage a debug trace names and
// the frame's walk census
constexpr int kOutSplit = 2;
constexpr int kOutFlatDep = 6;
constexpr int kOutGlassInvalidations = 7;
constexpr int kOutClipArea = 8;
constexpr int kOutClipRatio = 9;
constexpr int kOutClip = 10;
constexpr int kOutMainClip = 14;
constexpr int kOutDiscovered = 18;
constexpr int kOutDamage = 23;
constexpr int kOutDeferred = 28;
constexpr int kOutCensus = 33;
double rendered[kOutCensus + kCensusSize];

const double* doubles(int slot) { return scene_doubles + slot * kF64Stride; }

void readRect(int id, int which, double* into) {
  peach_damage_read(id, which);
  std::copy_n(peach_damage_out(), 5, into);
}

// surface-painter.ts #drawZoomTransitionSource: the snapshot of the pushed
// card's source rides the card, fitted from its top-left corner or covering its
// centre, inside every clipping view above the card and the card's own
// continuous-corner mask. all in device pixels, as that painter draws them
void drawZoomSources(SkCanvas* canvas, int root, double dpr, bool programs) {
  for (peach_zoom::Overlay& overlay : peach_zoom::overlays) {
    if (overlay.root != root || (!programs && !overlay.stackSample)) continue;
    overlay.drawn = SkRect::MakeEmpty();
    const double* sample = peach_zoom::values(overlay);
    if (!sample) continue;
    const double opacity = peach_zoom::read(sample, overlay.sourceOpacity);
    if (opacity <= 0) continue;
    const peach_zoom::SourceQuad rect = {peach_zoom::read(sample, overlay.rect.at[0]),
                            peach_zoom::read(sample, overlay.rect.at[1]),
                            peach_zoom::read(sample, overlay.rect.at[2]),
                            peach_zoom::read(sample, overlay.rect.at[3])};
    const peach_zoom::SourceQuad snapshot = {peach_zoom::read(sample, overlay.snapshot.at[0]),
                                peach_zoom::read(sample, overlay.snapshot.at[1]),
                                peach_zoom::read(sample, overlay.snapshot.at[2]),
                                peach_zoom::read(sample, overlay.snapshot.at[3])};
    const peach_zoom::SourceQuad corners{
        peach_zoom::read(sample, overlay.radii.at[0]), peach_zoom::read(sample, overlay.radii.at[1]),
        peach_zoom::read(sample, overlay.radii.at[2]), peach_zoom::read(sample, overlay.radii.at[3])};
    peach_zoom::drawSource(canvas, overlay.image.get(), opacity, dpr, rect, corners, snapshot, [&] {
      for (const int ancestor : overlay.ancestors) {
        double x = 0, y = 0;
        absolutePosition(ancestor, true, x, y);
        const double* d = doubles(ancestor), *radii = d + kRadii;
        peach_zoom::clipSource(canvas, {x * dpr, y * dpr, d[kWidth] * dpr, d[kHeight] * dpr,
            radii[0] * dpr, radii[1] * dpr, radii[2] * dpr, radii[3] * dpr, d[kShape]});
      }
    }, true);
    overlay.drawn = SkRect::MakeXYWH(static_cast<float>(rect[0]), static_cast<float>(rect[1]),
                                     static_cast<float>(rect[2]), static_cast<float>(rect[3]));
  }
}

// the snapshot moves with the card's lanes, but its own rect and opacity are
// the program's samples, so the frame repaints where it was and where it is
void addZoomDamage(int root, int damageId, bool programs) {
  for (const peach_zoom::Overlay& overlay : peach_zoom::overlays) {
    if (overlay.root != root || (!programs && !overlay.stackSample)) continue;
    SkRect bounds = overlay.drawn;
    if (const double* sample = peach_zoom::values(overlay)) {
      bounds.join(SkRect::MakeXYWH(static_cast<float>(peach_zoom::read(sample, overlay.rect.at[0])),
                                   static_cast<float>(peach_zoom::read(sample, overlay.rect.at[1])),
                                   static_cast<float>(peach_zoom::read(sample, overlay.rect.at[2])),
                                   static_cast<float>(peach_zoom::read(sample, overlay.rect.at[3]))));
    }
    if (bounds.isEmpty()) continue;
    peach_damage_add(damageId, kSourceBucket, bounds.left(), bounds.top(), bounds.right(),
                     bounds.bottom());
  }
}

}  // namespace

namespace peach_render {

SurfaceRendered renderSurface(const SurfaceRender& frame) {
#if defined(PEACH_STANDALONE_PAINT)
  constexpr bool clientPasses = false;
#else
  constexpr bool clientPasses = true;
#endif
  const bool client = clientPasses && frame.client;
  const bool zoom = clientPasses && (frame.zoom || std::ranges::any_of(peach_zoom::overlays,
      [&](const auto& overlay) { return overlay.root == frame.root && overlay.stackSample; }));
  const int top = clientPasses ? frame.top : 0;
  const peach_glass_author::FrameInputScope glassScope;
  peach_glass_author::frameInput = {frame.epoch, peach::pointerLane(frame.canvas),
      peach::pointerLane(frame.surface), frame.dpr, double(frame.damageId), 0};
  if (!frame.client) peach_paint_glass_query(9, -1, 1, frame.epoch, 0, 0);
#ifndef PEACH_CORE_ABI
  peach_paint_sync_root_glass(frame.root, false, frame.epoch, peach_image_kit_version());
#endif
  SurfaceRendered result;
  SkCanvas* canvas = frame.canvas;
  const double dpr = frame.dpr;
  const double width = frame.physicalWidth / dpr;
  const double height = frame.physicalHeight / dpr;
  const int damageId = frame.damageId;
  const int root = frame.root;
  if (clientPasses && peach_core_scene::sceneImported(root))
    peach_paint_glass_query(19, root, frame.epoch, 0, 0, 0);
  std::fill(rendered, rendered + kOutCensus + kCensusSize, 0);
  double* out = peach_damage_out();
  bool split = false;
  int reason = 0;
  bool grown = false;
  double changed = 0;
  const auto window = peach::shell::rotationViewport(root);
  // rotation changes the destination, while unchanged local paint keeps its backing.
  const int walkFlags = window && damageId
      ? frame.walkFlags | peach_paint_walk_flags(peach_paint::kInputAppMotion)
      : frame.walkFlags;
  const bool forceFull = frame.forceFull || window.has_value();
  if (damageId) {
    if (zoom) addZoomDamage(root, damageId, frame.zoom);
#ifndef PEACH_STANDALONE_PAINT
    peach_text_input::addEditMenuDamage(root, damageId, width, height);
#endif
    constexpr double kClipThreshold = 0.8;
    peach_damage_begin(damageId, width, height, dpr, kClipThreshold,
                       forceFull ? 1 : 0, root, frame.paintFloor);
    reason = static_cast<int>(out[0]);
    rendered[kOutClipArea] = out[1];
    changed = out[6];
    rendered[kOutClipRatio] = out[2];
    grown = out[3] != 0;
    split = clientPasses && out[5] != 0;
    // the backing did not change, so it keeps its pixels, last backdrop sample
    // and paint history. begin consumed only damage proved outside this surface
    if (out[4] != 0 && !frame.paintsOver) return result;
    double rect[5];
    readRect(damageId, kReadClip, rect);
    result.clipped = rect[0] != 0;
    std::copy_n(rect + 1, 4, rendered + kOutClip);
    // a split frame's root repaints its own clip inside the frame's
    if (split) {
      readRect(damageId, kReadMainClip, rect);
      std::copy_n(rect + 1, 4, rendered + kOutMainClip);
    }
    rendered[kOutSplit] = split ? 1 : 0;
  }
  result.painted = true;
  // the device pixels this paint can change: what its damage boxes cover, else the whole surface
  if (peach_rec_profile_note_damage) {
    const double whole = double(frame.physicalWidth) * frame.physicalHeight;
    const double area = changed * dpr * dpr;
    peach_rec_profile_note_damage(std::isfinite(area) && area > 0 ? std::min(whole, area) : whole, whole);
  }
  result.fullImageHistory = !frame.rasterHeld && !result.clipped &&
      !peach_paint::imageHistoryPartial(walkFlags);
  const double* frameClip = rendered + kOutClip;
  // the clip the walks cull and scissor by: the root's, then each level's
  double active[4];
  std::copy_n(split ? rendered + kOutMainClip : frameClip, 4, active);
  bool clipped = result.clipped;
  if (frame.clipReason) *frame.clipReason = reason;
  result.clipOutcome = clipped ? -1 : !damageId || forceFull ? -2 : reason + (grown ? 8 : 0);
  if (frame.imageOwner) peach_image::image_cache().paint_begin(frame.imageOwner, result.fullImageHistory);
  peach_box::ClipFrame clipFrame(damageId);
  peach_glass_program_frame(frame.surface, frame.glassSurface, dpr, frame.frameMs);
  peach_glass_frame(frame.glassSurface, frame.physicalWidth, frame.physicalHeight,
                    frame.glassEpoch);
  rendered[kOutGlassInvalidations] = peach_glass_cache_frame(frame.glassSurface, dpr, damageId);
  const int entrySave = canvas->save();
  // a device clip outlives the matrix resets of the composite tiers: the whole
  // surface on a page that may render, nothing on a refused one (site_gate.h)
  const double site = peach_site::unit();
  canvas->clipRect(SkRect::MakeWH(frame.physicalWidth * site, frame.physicalHeight * site),
                   SkClipOp::kIntersect, false);
  const double pointScale = peach_site::frameScale(dpr);
  canvas->scale(pointScale, pointScale);
  if (split) canvas->save();
  const SkColor4f clearColor{frame.clear[0], frame.clear[1], frame.clear[2],
                             window && window->opaque ? 1.0f : frame.clear[3]};
  double level0Boxes[8 * 4];
  const int level0BoxCount = (split && damageId && !window)
      ? peach_damage_level0_clips(damageId, level0Boxes, 8)
      : 0;
  if (clipped && level0BoxCount <= 1)
    canvas->clipRect(SkRect::MakeLTRB(active[0], active[1], active[2], active[3]),
                     SkClipOp::kIntersect, false);
  if (level0BoxCount <= 1) canvas->clear(clearColor);
  double viewWidth = width;
  double viewHeight = height;
  if (window) {
    // canvas transforms act before the destination backing clips. text and
    // images keep their own scale while their view frames interpolate
    viewWidth = window->width;
    viewHeight = window->height;
    canvas->translate(width / 2, height / 2);
    canvas->rotate(window->angle, 0, 0);
    canvas->translate(-viewWidth / 2, -viewHeight / 2);
    canvas->clipRect(SkRect::MakeLTRB(0, 0, viewWidth, viewHeight), SkClipOp::kIntersect, false);
  }
  if (clientPasses && frame.rasterHeld) viewWidth = viewHeight = 0;
  if (client) {
    peach_symbol::beginImageBatch();
    peach_paint_scope(0, -1, 1);
  }
  peach_host_frame();
  peach_source_projection_begin(canvas);
  double* census = rendered + kOutCensus;
  const auto walk = [&](int slot, int self, double childX, double childY, int walkFlags,
                        int hasClip) {
    const bool portal = client && (walkFlags & kWalkPortal);
    // a portal starts its own walk, whose root bypasses descendant exclusions.
    if (portal && frame.excluded &&
        std::ranges::find(*frame.excluded, slot) != frame.excluded->end()) return;
    const int previousPortal = portal ? peach_paint_scope(0, -1, 0) : -1;
    if (portal) peach_paint_scope(0, slot, 1);
    if (client) {
      peach_scene_bookkeeping_refresh();
      if (!frame.search) peach_scene_bookkeeping_flush(slot, frame.appMotion ? 1 : 0, self);
      if (frame.excluded && !frame.excluded->empty())
        std::copy(frame.excluded->begin(), frame.excluded->end(),
                  peach_paint_excluded_input(static_cast<int>(frame.excluded->size())));
    }
    result.drawn += peach_paint_walk(
        canvas, frame.surface, slot, self, childX, childY, walkFlags, 0, 0, hasClip, 0, 0,
        hasClip ? viewWidth : 0, hasClip ? viewHeight : 0, dpr, frame.physicalWidth,
        frame.physicalHeight, frame.layoutVersion, frame.paintFloor, frame.paintStamp,
        frame.fontGeneration, clipped ? 1 : 0, clipped ? active[0] : 0, clipped ? active[1] : 0,
        clipped ? active[2] : 0, clipped ? active[3] : 0, damageId, frame.frameMs,
        frame.swiftUIOpacity, frame.deviceScale, frame.fonts, frame.excludedSlots);
    if (portal) peach_paint_scope(0, previousPortal, 1);
    if (peach_walk_flat_dep()) rendered[kOutFlatDep] = 1;
    if (clientPasses && frame.census) {
      const double* counts = peach_walk_retained_census();
      for (int at = 0; at < kCensusSize; at++) census[at] += counts[at];
    }
  };
  if (zoom) peach_zoom::nativeFrame = true;
  // each portal paints once in its physical host's layer, from its own origin
  // and unclipped. those under the first presentation paint with the root, and
  // each level past it after its base step, inside the clip that step leaves
  static const std::vector<int32_t> none;
  const std::vector<int32_t>& listed = clientPasses && frame.portals && !frame.rasterHeld ? *frame.portals : none;
  const int portalFlags = walkFlags | kWalkPortal | kWalkNoViewportCull;
  size_t next = 0;
  const auto walkLevel = [&](int level) {
    for (; next + 1 < listed.size() && listed[next + 1] <= level; next += 2)
      walk(listed[next], 1, 0, 0, portalFlags, 0);
  };
  if (level0BoxCount > 1) {
    for (int box = 0; box < level0BoxCount; ++box) {
      next = 0;
      clipped = true;
      std::copy_n(level0Boxes + box * 4, 4, active);
      canvas->save();
      canvas->clipRect(SkRect::MakeLTRB(active[0], active[1], active[2], active[3]),
                       SkClipOp::kIntersect, false);
      canvas->clear(clearColor);
      if (frame.rootWalks) {
        result.drawn += 1;
        walk(root, frame.paintSelf, frame.childX, frame.childY, walkFlags, 1);
      } else {
        walk(root, 1, 0, 0, walkFlags, 1);
      }
      if (clientPasses) walkLevel(0);
      canvas->restore();
    }
  } else {
    if (frame.rootWalks) {
      result.drawn += 1;
      walk(root, frame.paintSelf, frame.childX, frame.childY, walkFlags, 1);
    } else {
      walk(root, 1, 0, 0, walkFlags, 1);
    }
    if (clientPasses) walkLevel(0);
  }
  if (split) canvas->restore();
  // everything under a presentation level is painted: its retained base takes
  // that and, on a split frame, copies back over the level's clip, which then
  // clips the canvas for the level. the topmost level's clip is the frame's,
  // which holds for what follows
  for (int level = 1; level <= top; level++) {
    const bool scoped = damageId && level < top;
    if (scoped) canvas->save();
    if (damageId) {
      peach_damage_base(damageId, canvas);
      if (split) {
        peach_damage_level_clip(damageId, level);
        clipped = out[0] != 0;
        std::copy_n(out + 1, 4, active);
        if (frame.levelClips)
          frame.levelClips->push_back({double(clipped), active[0], active[1], active[2], active[3]});
      } else {
        clipped = result.clipped;
        std::copy_n(frameClip, 4, active);
      }
    }
    walkLevel(level);
    if (scoped) canvas->restore();
  }
  if (clientPasses && frame.windows && !frame.rasterHeld)
    for (const int32_t portal : *frame.windows) walk(portal, 1, 0, 0, portalFlags, 0);
  if (zoom) peach_zoom::nativeFrame = false;
  peach_source_projection_end();
  if (zoom) {
    for (const peach_zoom::Overlay& overlay : peach_zoom::overlays)
      if (overlay.root == root) peach_damage_overlay_unknown(damageId);
    drawZoomSources(canvas, root, dpr, frame.zoom);
  }
  peach_zoom::SourceBacking::retain(root, frame.surface, dpr);
  if (client) peach_symbol::endImageBatch();
#ifndef PEACH_STANDALONE_PAINT
  peach_text_input::drawEditMenu(canvas, frame.surface, root, dpr, frame.frameMs,
                                 frame.glassSurface, peach_paint::effectiveDark());
#endif
  result.motion = peach_walk_motion_take(damageId) != 0;
  result.continues = peach_walk_host_continues();
  if (!frame.overlays) canvas->restoreToCount(entrySave);
  return result;
}

}  // namespace peach_render

#ifndef PEACH_STANDALONE_CORE
namespace {
using peach::value::Value;

Value rectValue(const double* values) {
  auto out = Value::object();
  out.set("left", values[0]); out.set("top", values[1]);
  out.set("right", values[2]); out.set("bottom", values[3]);
  return out;
}

Value frameTrace(const peach_render::SurfaceRender& frame, bool clipped, int reason) {
  const auto rect = [](int index) {
    const auto* values = rendered + index;
    return values[0] ? rectValue(values + 1) : Value::null();
  };
  auto out = Value::object();
  out.set("event", "frame");
  out.set("damage", rect(kOutDamage));
  out.set("discovered", rect(kOutDiscovered));
  out.set("deferred", rect(kOutDeferred));
  out.set("clip", clipped ? rectValue(rendered + kOutClip) : Value::null());
  // the root clip is only written for a split pass
  out.set("mainClip", rendered[kOutSplit] ? rectValue(rendered + kOutMainClip) : Value::null());
  auto levels = Value::array();
  for (const auto& level : *frame.levelClips)
    levels.items.push_back(level[0] ? rectValue(level.data() + 1) : Value::null());
  out.set("levelClips", levels);
  out.set("clipReason", reason ? Value(kClipReasons[reason]) : Value::null());
  out.set("clipArea", rendered[kOutClipArea]);
  out.set("clipRatio", rendered[kOutClipRatio]);
  const auto* damage = rendered + kOutDamage;
  out.set("area", damage[0] ? (damage[3] - damage[1]) * (damage[4] - damage[2]) : 0);
  auto surface = Value::object();
  surface.set("width", frame.physicalWidth / frame.dpr);
  surface.set("height", frame.physicalHeight / frame.dpr);
  out.set("surface", surface);
  return out;
}

Value censusValues(const double* counts) {
  auto out = Value::object();
  for (int index = 0; index < kCensusSize; ++index) {
    if (counts[index]) out.set(peach_paint::kRetainedCensusNames[index], counts[index]);
  }
  return out;
}

int svgFlags(bool recording, bool suppressText) {
  return peach_svg::frameFlags(peach_paint::policyContext.android,
      peach_paint::policyContext.dark, recording, suppressText, peach_wireframe::drawing());
}

struct SurfaceRenderRecord {
  double root;
  double surface;
  double damage;
  double dpr;
  double time;
  double stamp;
  double fontGeneration;
  double reserved;
  double scale;
  double fonts;
  double opacity;
  double input;
  double flags;
  double eligibility;
  double excluded;
  double windows;
  double layout;
  double floor;
  double canvas;
  double width;
  double height;
  double childX;
  double childY;
  double flat;
  double motion;
  double continues;
  double invalidations;
  double imageBase;
  double overlays;
  double clipOutcome;
  double epoch;
  double target;
  double spanX;
  double spanY;
  double budget;
  double mode;
  double requireProgress;
  double hasClip;
  double clip[4];
  double loupe;
  double imageOwner;
  double wireframeComposite;
  double svgWidth;
  double svgHeight;
  double visibility[2];
  double caret[6];
  double prewarmSurface;
  double prewarmGeneration;
};
static_assert(sizeof(SurfaceRenderRecord) == 57 * sizeof(double));

enum SurfacePass {
  kFrame = 2, kRender, kPrewarm, kIsolated, kPrepare,
  kPrepareContent, kDispose, kRenderCombined,
  kRasterLayout = 10, kRasterDraw, kRasterCopyRegion, kRasterRelease,
};
constexpr int kIsolatedLayerContents = 8;
SurfaceRenderRecord paintRecord{};
std::vector<int32_t> paintSlots;
Value paintTrace = Value::null();

// the prewarm pass answers its receipt address as double(uintptr_t)
double surfaceRenderPass(int pass) {
  using namespace peach_paint;
  auto r = paintRecord;
  const auto bits = static_cast<uint32_t>(r.flags);
  auto* surface = peach::lanePointer<SkSurface>(r.surface);
  if (surface && r.canvas == 0) r.canvas = peach::pointerLane(surface->getCanvas());
  if (r.imageOwner == 0 && r.surface != 0) r.imageOwner = r.surface;
  const peach_glass_author::FrameInputScope glassScope;
  peach_glass_author::frameInput = {r.epoch, r.canvas, r.surface, r.dpr, r.damage, double(bool(bits & 2048))};
  if (pass == kPrepare || pass == kRenderCombined) {
    if (bits & 16) {
      peach_paint_glass_query(27, r.root, r.epoch, 0, 0, 0);
      peach_portal_plan_current(5, r.root);
    }
    peach_portal_plan_current(2, r.root);
    if (bits & 16) peach_node_stacking::command(0, 2, 0, 0);
    if (pass == kPrepare) return 0;
  }
  peach_paint::syncClassificationContext(r.surface, true);
  r.layout = peach_node_clock(3, 0);
  r.floor = peach_paint_floor();
  if (r.time == 0) r.time = policyContext.frameTime;
  const auto input = static_cast<uint32_t>(r.input);
  if (pass != kRender) {
    if (r.stamp < 0) {
      r.stamp = peach_paint::currentPaintEpoch();
    } else {
      const int style = r.stamp;
      r.stamp = peach_paint_epoch(style & 1, style & 2, style & 4, (style >> 3) & 1);
    }
    r.fontGeneration = peach_text::fontPaintGeneration(peach_text::widgetFontScope());
    r.fonts = peach_font_frame(0, r.fonts, 0, 0);
    r.scale = classificationContext.scale;
  }
  if (pass == kPrepareContent || pass == kRenderCombined) {
    peach_paint_glass_query(9, -1, 1, r.epoch, 0, 0);
    peach_paint_root_image(r.root, peach_image_kit_version(), r.dpr);
    peach_image_render_scale(r.dpr);
    if ((bits & 16) || peach_image_queued_count_for_root(r.root)) {
      auto slots = paintSlots;
#ifndef PEACH_GUEST
      peach_image_queue_root(r.root, bits & 4096);
#endif
      if (bits & 16) {
        const int scan = (input & kInputCull ? 1 : 0) | (input & kInputPrewarm ? 2 : 0) |
            (input & kInputFlatBake ? 4 : 0) | (input & kInputRecording ? 8 : 0);
        // a root painted in another surface's walk names its own viewport
        const bool viewport = bits & 8192;
        peach_paint_visibility(r.root, viewport ? r.spanX : surface->width() / r.dpr,
                               viewport ? r.spanY : surface->height() / r.dpr, scan, r.visibility);
        peach_paint_root_glass(r.root, r.time, r.layout, nodeFacts(r.root).wireSubtreeRevision, 0);
      }
      paintSlots.swap(slots);
    }
    if (pass == kPrepareContent) {
      paintRecord = r;
      return 0;
    }
  }
  peach_render::SurfaceRender frame;
  frame.root = r.root;
  frame.surface = surface;
  frame.canvas = surface->getCanvas();
  frame.damageId = r.damage;
  frame.glassSurface = r.surface;
  frame.physicalWidth = surface->width();
  frame.physicalHeight = surface->height();
  frame.dpr = r.dpr;
  frame.frameMs = r.time;
  frame.epoch = r.epoch;
  frame.walkFlags = peach_paint_walk_flags(input);
  frame.paintStamp = r.stamp;
  frame.layoutVersion = r.layout;
  frame.paintFloor = r.floor;
  frame.fontGeneration = r.fontGeneration;
  frame.glassEpoch = peach_paint_glass_query(25, 0, 0, 0, 0, 0);
  frame.deviceScale = r.scale;
  frame.fonts = r.fonts;
  frame.swiftUIOpacity = r.opacity;
  frame.paintsOver = bits & 1;
  frame.rasterHeld = bits & 2;
  peach_paint_camera_motion(bits & 16384);
  const bool structural = peach_wireframe::state().structural;
  const bool composite = peach_wireframe::state().composite >= 0;
  if (pass == kRender || pass == kRenderCombined) peach_paint_glass_query(24, 0, 0, 0, 0, r.time);
#if defined(PEACH_STAGE_CORE)
  constexpr int loupeFlags = 0;
  constexpr bool textOverlay = false;
#else
  const int loupeFlags = peach_text_input_loupe_flags(r.loupe);
  const bool textOverlay = (loupeFlags & 1) != 0;
#endif
  frame.forceFull = composite;
  frame.overlays = textOverlay || (loupeFlags & 2);
  frame.search = prewarmSearch(input);
  frame.appMotion = input & kInputAppMotion;
  frame.census = input & kInputCensus;
  frame.client = true;
  frame.imageOwner = r.imageOwner;
  frame.rootWalks = false;
  if (pass == kFrame) {
#if !defined(SK_GRAPHITE)
    // headless and ganesh lack the graphite frame queue, so arming would paint
    // in runArmed and fail on submit before renderMarked repaints the surface.
    return 1;
#endif
    const bool debug = composite || (input & (kInputCensus | kInputCull | kInputDamage |
        kInputForceBoundary | kInputPaintBoundaries | kInputNoBackdrop | kInputImageAudit));
    const uint32_t eligible = static_cast<uint32_t>(r.eligibility) | (frame.damageId != 0) |
        (bits & 256 ? 2 : 0) | (bits & 1024 ? 8 : 0) |
        (bits & 32 ? 16 : 0) | (input & kInputSuppressText ? 32 : 0) |
        (input & kInputFlatAncestor ? 64 : 0) | (input & kInputRecording ? 128 : 0) |
        (r.excluded ? 256 : 0) | (debug ? 512 : 0) |
        (peach_node_author::descriptor[2] ? 1 << 19 : 0) |
        (peach_scene_ownership::classicLayoutActive(-1) ? 1 << 22 : 0) |
        (peach_paint_has_client_animations() ? 1 << 24 : 0);
    const int reason = peach_paint_frame_eligibility(frame.root, eligible, classificationContext.ckVersion, frame.dpr);
    if (reason) return reason;
    peach_portal_plan_current(2, frame.root);
    const int overlay = peach_overlay_base(frame.root, frame.damageId, surface, 0,
        5 | (textOverlay ? 2 : 0), peach_node_clock(0, 0), r.layout, peach_node_clock(5, 0));
    if (overlay) return overlay;
    peach_paint_root_glass(frame.root, frame.frameMs, r.layout, nodeFacts(frame.root).wireSubtreeRevision, 1);
    const auto* d = doubles(frame.root);
    peach_render::preparedFrameSurfaces.at(static_cast<size_t>(r.mode)) = {
        frame.root, peach::pointerLane(frame.canvas), r.surface, frame.damageId,
        frame.physicalWidth, frame.physicalHeight, frame.dpr,
        d[kX] - d[kScrollX], d[kY] - d[kScrollY], frame.walkFlags, frame.fonts, frame.paintStamp,
        peach_text::widgetFontScope()};
    const double measureFlags = (!policyContext.android ? 3.0 : 128.0) + ((bits & 65536u) ? 4.0 : 0.0);
    peach_layout_set_frame_text(static_cast<int>(r.mode), paintRecord.fonts, measureFlags);

    return 0;
  }

  if (pass == kPrewarm || pass == kIsolated) {
    const auto excludedEnd = paintSlots.begin() + static_cast<int>(r.excluded);
    const std::vector<int32_t> excluded(paintSlots.begin(), excludedEnd);
    frame.excluded = &excluded;
    r.imageBase = peach_walk_painted_image_base();
    if (pass == kPrewarm) {
      const double prewarmStart = peach_rec_profile_phase_begin ? peach_rec_profile_phase_begin() : -1.0;
      peach_scene_bookkeeping_refresh();
      auto* target = peach::lanePointer<SkSurface>(r.target);
      const auto* result = peach_render::prewarmSurface(frame, target, !target && !r.mode,
          r.spanX, r.spanY, r.budget, r.requireProgress, r.prewarmSurface, r.prewarmGeneration);
      peach_walk_drain_painted_images(r.imageBase);
      if (prewarmStart >= 0.0 && peach_rec_profile_phase_end)
        peach_rec_profile_phase_end(4, prewarmStart);
      return double(reinterpret_cast<uintptr_t>(result));
    }
#ifndef PEACH_GUEST
    if (peach_image_queued_count_for_root(r.root)) {
      peach_image_render_scale(r.dpr);
      peach_image_queue_root(r.root, 1);
    }
#endif
    if (bits & 512) peach_paint_glass_query(27, r.root, r.epoch, 0, 0, 0);
    peach_node_stacking::command(0, 2, 0, 0);
    frame.canvas = peach::lanePointer<SkCanvas>(r.canvas);
    const int options = r.mode;
    const bool layerContents = options & kIsolatedLayerContents;
    const int mode = layerContents ? 0 : (options & 4) && policyKind(frame.root, "svg-root") ? 4 :
        (options & 1) ? 3 : (options & 2) ? 2 : 1;
    if (mode == 4) {
      peach_svg_draw(r.canvas, r.surface, frame.root, 0, 0, r.svgWidth, r.svgHeight,
          svgFlags(input & kInputRecording, input & kInputSuppressText),
          frame.dpr, frame.deviceScale, frame.fonts);
      return 0;
    }
    if (mode < 3 && peach::shell::hasLiveAnimatedStyles())
      peach_portal_refresh_host(peach_scene_node_handle(frame.root));
    const bool sized = mode == 3;
    const int self = !sized && !layerContents;
    peach_scene_bookkeeping_refresh();
    if (!frame.search) peach_scene_bookkeeping_flush(frame.root, frame.appMotion, self);
    if (!excluded.empty())
      std::copy(excluded.begin(), excluded.end(), peach_paint_excluded_input(excluded.size()));
    const int saved = frame.canvas->getSaveCount();
    const double* origin = peach_paint_isolated_begin(frame.canvas, frame.root, mode);
    int hasViewportClip = 0;
    double clipLeft = 0, clipTop = 0, clipRight = 0, clipBottom = 0;
    if ((input & kInputLayerRaster) && !sized) {
      const SkRect localClip = frame.canvas->getLocalClipBounds();
      if (localClip.isFinite() && !localClip.isEmpty()) {
        hasViewportClip = 1;
        clipLeft = localClip.left() - 1.0;
        clipTop = localClip.top() - 1.0;
        clipRight = localClip.right() + 1.0;
        clipBottom = localClip.bottom() + 1.0;
      }
    }
    peach_paint_client_walk(frame.canvas, frame.root, self, origin[0], origin[1],
        input, sized ? r.spanX : 0, sized ? r.spanY : 0,
        hasViewportClip, clipLeft, clipTop, clipRight, clipBottom, frame.dpr,
        r.surface, r.layout, r.floor, r.stamp, frame.fontGeneration,
        r.hasClip, r.clip[0], r.clip[1], r.clip[2], r.clip[3], frame.damageId,
        frame.frameMs, frame.swiftUIOpacity, frame.deviceScale, frame.fonts, mode);
    frame.canvas->restoreToCount(saved);
    r.flat = peach_walk_flat_dep() != 0;
    r.motion = peach_walk_motion_take(frame.damageId) != 0;
    r.continues = peach_walk_host_continues();
    if (bits & 32768u) peach_walk_drain_painted_images(r.imageBase);
    paintRecord = r;
    return 1;
  }

  // imported roots bypass the author's root glass preparation.
  if (!(bits & 16)) peach_backdrop_policy(6, frame.root, 0, 0, 0, 0, 0);

  const auto excludedEnd = paintSlots.begin() + static_cast<int>(r.excluded);
  const std::vector<int32_t> excluded(paintSlots.begin(), excludedEnd);
  const std::vector<int32_t> windows(excludedEnd, excludedEnd + static_cast<int>(r.windows));
  frame.excluded = &excluded;
  r.imageBase = peach_walk_painted_image_base();
  if (frame.damageId && !windows.empty()) {
    std::copy(windows.begin(), windows.end(), peach_layout_damage_slots(windows.size()));
  }
  const bool eligible = !peach::shell::rotationViewport(frame.root) && !composite && !(bits & 32) &&
      !(input & (kInputPrewarm | kInputFlatBake | kInputRecording | kInputFlatAncestor | kInputSuppressText)) &&
      excluded.empty();
  peach_overlay_base(frame.root, frame.damageId, surface, windows.size(),
      (eligible ? 1 : 0) | (textOverlay ? 2 : 0),
      peach_node_clock(0, 0), r.layout, peach_node_clock(5, 0));
  if (bits & 16) peach_scene_bookkeeping_refresh();
  const auto& plan = peach_portals::framePlan(frame.root);
  const auto portals = plan.app;
  std::vector<int32_t> allWindows;
  for (const auto& planned : plan.windows)
    if (planned.target == 0 || !(bits & 64))
      allWindows.insert(allWindows.end(), planned.portals.begin(), planned.portals.end());
  allWindows.insert(allWindows.end(), windows.begin(), windows.end());
  frame.portals = &portals;
  frame.top = plan.top;
  frame.windows = &allWindows;
  if (!(bits & 128) && structural) {
    const auto ground = peach_wireframe::state().ground;
    frame.clear[0] = ground.fR; frame.clear[1] = ground.fG;
    frame.clear[2] = ground.fB; frame.clear[3] = ground.fA;
  }

  const bool trace = (input & kInputDamage) && frame.damageId;
  int reason = 0;
  std::vector<std::array<double, 5>> levels;
  if (trace) {
    frame.clipReason = &reason;
    frame.levelClips = &levels;
  }
  peach_backdrop_policy(3, 1, 0, 0, 0, 0, 0);
  const auto result = peach_render::renderSurface(frame);
  peach_backdrop_policy(3, 0, 0, 0, 0, 0, 0);
  if (result.painted && frame.damageId) {
    if (trace) readRect(frame.damageId, kReadSource, rendered + kOutDiscovered);
    peach_damage_end(frame.damageId);
    if (trace) {
      readRect(frame.damageId, kReadLastDamage, rendered + kOutDamage);
      readRect(frame.damageId, kReadSource, rendered + kOutDeferred);
    }
  }
  if (!result.painted) return 0;
#if !defined(PEACH_STAGE_CORE)
  if (frame.overlays && r.loupe)
    peach_text_input_loupe(frame.canvas, surface, frame.dpr, r.loupe, r.time);
#endif
  paintTrace = trace ? frameTrace(frame, result.clipped, reason) : Value::null();
  r.overlays = frame.overlays;
  r.wireframeComposite = composite;
  r.clipOutcome = result.clipOutcome;
  r.flat = rendered[kOutFlatDep];
  r.motion = result.motion;
  r.continues = result.continues;
  r.invalidations = rendered[kOutGlassInvalidations];
  peach_text_input::finishCaretPaint(r.caret);
  if (pass == kRenderCombined) {
    peach_walk_drain_painted_images(r.imageBase);
#ifdef __EMSCRIPTEN__
    if (!(bits & 256u) && !frame.overlays && !composite)
      peach_ck_surface_flush(surface, false);
#endif
  }
  paintRecord = r;
  return 1;
}

}  // namespace

namespace {

bool firstTextLeading(int slot, double parentX, double& leading) {
  if (geometryInts(slot)[kFlags] & kTextNode) {
    leading = parentX + doubles(slot)[kX];
    return true;
  }
  const double childX = parentX + doubles(slot)[kX];
  for (int child = geometryInts(slot)[kFirstChild]; child >= 0;
       child = geometryInts(child)[kNextSibling])
    if (geometryInts(child)[kTextRole] != kTextFragment &&
        firstTextLeading(child, childX, leading))
      return true;
  return false;
}

double rasterExtent(double points, double scale) {
  const double pixels = points * scale;
  const double nearest = jsRound(pixels);
  // yoga's float32 rounding alone cannot add a raster pixel.
  return std::abs(pixels - nearest) <= std::abs(pixels) * 0x1p-23 ?
      nearest : std::ceil(pixels);
}

}  // namespace

namespace {

std::array<double, 4> synchronousBounds(int root) {
  constexpr double limit = std::numeric_limits<double>::infinity();
  double left = limit, top = limit, right = -limit, bottom = -limit;
  for (int child = geometryInts(root)[kFirstChild]; child >= 0;
       child = geometryInts(child)[kNextSibling]) {
    if (geometryInts(child)[kTextRole] == kTextFragment) continue;
    const double* box = doubles(child);
    left = std::min(left, box[kX]);
    top = std::min(top, box[kY]);
    right = maximum(right, box[kX] + box[kWidth]);
    bottom = maximum(bottom, box[kY] + box[kHeight]);
  }
  if (left == limit) return {};
  return {left, top, right, bottom};
}

std::array<double, 4> synchronousLayout(int root, double scale) {
  std::array<double, 4> out{};
  const auto bounds = synchronousBounds(root);
  double width = maximum(0., bounds[2]), height = maximum(0., bounds[3]);
  if (scale == 0) {
    out[0] = width;
    out[1] = height;
    out[3] = firstTextLeading(root, -doubles(root)[kX], out[2]);
    return out;
  }
  out[0] = width = rasterExtent(width, scale);
  out[1] = height = rasterExtent(height, scale);
  out[3] = width == 0 || height == 0 ? 0 :
      width > 0 && height > 0 && width * height <= 0x1fffffff ? 1 : 2;
  return out;
}

}  // namespace

// the laid out extent of the element mounted under `root` as four doubles:
// width, height, then for a measure (`scale` 0) the first text's leading and
// whether it has one, and for a raster 0 and its outcome: 0 empty, 1 fits,
// 2 exceeds the transferable size
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_synchronous_layout(int root, double scale) {
  static std::array<double, 4> out;
  out = synchronousLayout(root, scale);
  return out.data();
}

// the next child of `root` a synchronous element draws after `after` (-1 for
// the first), or -1 past the last
static int peach_synchronous_child(int root, int after) {
  int child = after < 0 ? geometryInts(root)[kFirstChild] : geometryInts(after)[kNextSibling];
  while (child >= 0 && geometryInts(child)[kTextRole] == kTextFragment)
    child = geometryInts(child)[kNextSibling];
  return child;
}

// the cleared raster surface a synchronous element draws into, as one
// reference the caller adopts; null when it cannot be allocated
static SkSurface* peach_synchronous_surface(
    int width, int height, double scale, int opaque,
    peach_render::RasterColorMode mode = peach_render::RasterColorMode::nonLinear) {
  const bool extended = mode == peach_render::RasterColorMode::extendedLinear;
  const auto info = SkImageInfo::Make(width, height, extended ? kRGBA_F16_SkColorType : kRGBA_8888_SkColorType,
      kPremul_SkAlphaType, mode == peach_render::RasterColorMode::nonLinear
          ? SkColorSpace::MakeSRGB() : SkColorSpace::MakeSRGBLinear());
  auto surface = SkSurfaces::Raster(info);
  if (!surface) return nullptr;
  auto* canvas = surface->getCanvas();
  canvas->clear(opaque ? SK_ColorBLACK : SK_ColorTRANSPARENT);
  canvas->scale(scale, scale);
  return surface.release();
}

// `paragraph` laid out on one unbounded line and drawn at `scale` into a png:
// its address, byte length, then the image's width and height in points. the
// bytes stay valid until the next call; a zero length draws nothing
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_text_image(
    double paragraphLane, double lineHeight, double scale, int hasText) {
  static sk_sp<SkData> png;
  static double output[4];
  png.reset();
  output[0] = output[1] = output[2] = output[3] = 0;
  auto* paragraph = peach::lanePointer<skia::textlayout::Paragraph>(paragraphLane);
  paragraph->layout(99999);
  const double width = paragraph->getLongestLine();
  const double naturalHeight = paragraph->getHeight();
  const double height = lineHeight > 0
      ? lineHeight * std::max(paragraph->lineNumber(), size_t(hasText != 0))
      : naturalHeight;
  const double pxWidth = std::max(1.0, std::ceil(width * scale));
  const double pxHeight = std::max(1.0, std::ceil(height * scale));
  if (pxWidth > INT32_MAX || pxHeight > INT32_MAX || !(pxWidth * pxHeight <= 0x1fffffff))
    return output;
  const auto surface = SkSurfaces::Raster(SkImageInfo::Make(
      static_cast<int>(pxWidth), static_cast<int>(pxHeight), kRGBA_8888_SkColorType,
      kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
  if (!surface) return output;
  auto* canvas = surface->getCanvas();
  canvas->clear(SK_ColorTRANSPARENT);
  canvas->scale(scale, scale);
  paragraph->paint(canvas, 0, lineHeight > 0 ? (height - naturalHeight) / 2 : 0);
  const auto image = surface->makeImageSnapshot();
  if (!image) return output;
  png = SkPngEncoder::Encode(nullptr, image.get(), {});
  if (!png || !png->size()) return output;
  output[0] = double(uintptr_t(png->bytes()));
  output[1] = double(png->size());
  output[2] = pxWidth / scale;
  output[3] = pxHeight / scale;
  return output;
}

// a capture encodes one up-filtered pass at zlib level 3. skia's default tries
// all five filters on every row at level 6, three times the cost for a file up
// to a third smaller. the bytes stay valid until the next call
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_surface_encode_png(
    double surface, int x, int y, int width, int height) {
  static sk_sp<SkData> encoded;
  static double output[2];
  encoded.reset();
  output[0] = output[1] = 0;
  const auto image = reinterpret_cast<SkSurface*>(uintptr_t(surface))
      ->makeImageSnapshot(SkIRect::MakeXYWH(x, y, width, height));
  if (!image) return output;
  SkPngEncoder::Options options;
  options.fFilterFlags = SkPngEncoder::FilterFlag::kUp;
  options.fZLibLevel = 3;
  encoded = SkPngEncoder::Encode(nullptr, image.get(), options);
  if (!encoded) return output;
  output[0] = double(uintptr_t(encoded->bytes()));
  output[1] = double(encoded->size());
  return output;
}

#if defined(__EMSCRIPTEN__) && !defined(CK_ENABLE_WEBGPU)
static void layoutHeadlessRaster(
    peach_node root, double width, double height, double scale, double fonts) {
  *peach_yoga_pass_input() = {
      width, height, width, height, scale,
      double(peach_text::fontRegistrationGeneration()), 0, 0, 0, fonts};
  peach_yoga_compute(root, 0);
}

static bool drawHeadlessRaster(
    SkSurface* surface, int root, double scale, double epoch, double fonts) {
  if (!surface || root < 0) return false;
  const auto previous = paintRecord;
  paintRecord = {};
  paintRecord.root = root;
  paintRecord.surface = peach::pointerLane(surface);
  paintRecord.dpr = scale;
  paintRecord.epoch = epoch;
  paintRecord.stamp = -1;
  paintRecord.fonts = fonts;
  paintRecord.opacity = 1;
  paintRecord.flags = 16;
  const bool painted = surfaceRenderPass(kRenderCombined) != 0;
  paintRecord = previous;
  return painted;
}

static void copyHeadlessRegion(
    SkSurface* source, SkSurface* target, int left, int top, int width, int height, int x, int y) {
  const auto image = source->makeImageSnapshot(SkIRect::MakeXYWH(left, top, width, height));
  if (image) target->getCanvas()->drawImage(image, x, y);
}
#endif

extern "C" EMSCRIPTEN_KEEPALIVE int peach_surface_render_svg(int slot, double canvas,
    double surface, double x, double y, double width, double height, int flags,
    double dpr, double stamp, double fonts) {
  const peach_glass_author::FrameInputScope glassScope;
  auto& frame = peach_glass_author::frameInput;
  frame.canvas = canvas; frame.surface = surface; frame.dpr = dpr;
  if (flags & 4) frame.damage = 0;
  const auto& scope = peach_paint::classificationContext;
  return peach_paint_build_svg(slot, canvas, surface, x, y, width, height,
      svgFlags(flags & 1, flags & 2), dpr, scope.scale, scope.fontGeneration,
      stamp, scope.ckVersion, fonts) >= 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE SurfaceRenderRecord* peach_surface_render_record() {
  return &paintRecord;
}
extern "C" EMSCRIPTEN_KEEPALIVE int32_t* peach_surface_render_slots(int count) {
  paintSlots.resize(count);
  return paintSlots.data();
}
extern "C" EMSCRIPTEN_KEEPALIVE double peach_surface_render_pass(int pass, double surface) {
#if defined(__EMSCRIPTEN__) && !defined(CK_ENABLE_WEBGPU)
  if (pass == kRasterLayout || pass == kRasterDraw || pass == kRasterCopyRegion) {
    const auto* input = peach::lanePointer<const double>(surface);
    if (!input) return 0;
    if (pass == kRasterLayout) {
      peach_node root;
      std::memcpy(&root, input, sizeof(root));
      layoutHeadlessRaster(root, input[1], input[2], input[3], input[4]);
      return 0;
    }
    if (pass == kRasterDraw) {
      return drawHeadlessRaster(peach::lanePointer<SkSurface>(input[0]),
        int(input[1]), input[2], input[3], input[4]);
    }
    copyHeadlessRegion(peach::lanePointer<SkSurface>(input[0]),
      peach::lanePointer<SkSurface>(input[1]), int(input[2]), int(input[3]),
      int(input[4]), int(input[5]), int(input[6]), int(input[7]));
    return 0;
  }
#endif
  if (pass == kDispose || pass == kRasterRelease) {
    peach_material_dispose(surface);
    peach_svg_dispose_surface(surface);
    peach_paint_glass_query(24, 2, surface, surface, 1, 0);
    auto* target = peach::lanePointer<SkSurface>(surface);
    peach_image_paint_dispose_surface(target);
    if (target) peach_paint_backings_clear(target->getCanvas());
    if (pass == kRasterRelease) target->unref();
    return 0;
  }
  return surfaceRenderPass(pass);
}

namespace {
peach_status readRaster(SkSurface& surface, peach_render::Raster& out,
                        peach_render::RasterColorMode mode = peach_render::RasterColorMode::nonLinear) {
  // ImageRenderer's eight-bit linear output stores sRGB bytes tagged as linear.
  const auto info = mode == peach_render::RasterColorMode::linear
      ? surface.imageInfo().makeColorSpace(SkColorSpace::MakeSRGB()) : surface.imageInfo();
  out.pixels.resize(info.computeMinByteSize());
  if (!surface.readPixels(info, out.pixels.data(), info.minRowBytes(), 0, 0)) {
    out = {};
    return PEACH_E_STATE;
  }
  out.width = info.width();
  out.height = info.height();
  return PEACH_OK;
}

void paintChildren(SkSurface& surface, SkCanvas& canvas, int root, double scale,
                   double fontProvider, uint32_t input) {
  const auto previous = paintRecord;
  const double surfaceHandle = peach::pointerLane(&surface);
  paintRecord = {};
  paintRecord.surface = surfaceHandle;
  paintRecord.canvas = peach::pointerLane(&canvas);
  paintRecord.dpr = scale;
  paintRecord.fonts = fontProvider;
  paintRecord.opacity = 1;
  paintRecord.flags = 16;
  paintRecord.input = input;
  const bool dark = peach_paint::policyContext.dark;
  paintRecord.stamp = dark ? 1 | 8 : 0;
  for (int child = peach_synchronous_child(root, -1); child >= 0;
       child = peach_synchronous_child(root, child)) {
    // peach_paint_isolated_begin draws at child's absolute scene position; cancel
    // any ancestor offset or presentation transform back into root's raster frame.
    const double* position = peach_scene_absolute_position(child, 0, 0);
    const double* box = doubles(child);
    const double dx = box[kX] - position[0];
    const double dy = box[kY] - position[1];
    canvas.save();
    canvas.translate(dx, dy);
    paintRecord.root = child;
    paintRecord.fonts = fontProvider;
    paintRecord.stamp = dark ? 1 | 8 : 0;
    surfaceRenderPass(kIsolated);
    canvas.restore();
    peach_walk_drain_painted_images(paintRecord.imageBase);
  }
  paintRecord = previous;
  peach_surface_render_pass(kDispose, surfaceHandle);
}
}

peach_status peach_render::rasterizeChildren(int root, double scale, bool opaque,
                                            double fontProvider, Raster& out, RasterColorMode mode) {
  out = {};
  const auto size = synchronousLayout(root, scale);
  if (!size[3]) return PEACH_OK;
  if (size[3] != 1) return PEACH_E_SCHEMA;
  if (mode == RasterColorMode::extendedLinear && size[0] * size[1] > 0xfffffff) return PEACH_E_SCHEMA;
  sk_sp<SkSurface> surface(peach_synchronous_surface(size[0], size[1], scale, opaque, mode));
  if (!surface) return PEACH_E_STATE;
  paintChildren(*surface, *surface->getCanvas(), root, scale, fontProvider, 0);
  return readRaster(*surface, out, mode);
}

peach_status peach_render::recordChildren(int root, double scale, double fontProvider,
                                          RecordedChildren& out) {
  const auto [left, top, right, bottom] = synchronousBounds(root);
  const double width = right - left, height = bottom - top;
  out = {width, height, {}};
  if (!width || !height) return PEACH_OK;
  const double pixelsWide = rasterExtent(width, scale), pixelsHigh = rasterExtent(height, scale);
  if (!(pixelsWide >= 1 && pixelsHigh >= 1 && pixelsWide * pixelsHigh <= 0x1fffffff))
    return PEACH_E_SCHEMA;
  sk_sp<SkSurface> surface(peach_synchronous_surface(pixelsWide, pixelsHigh, scale, false));
  if (!surface) return PEACH_E_STATE;
  SkPictureRecorder recorder;
  auto* canvas = recorder.beginRecording(SkRect::MakeWH(width, height));
  // a fixed-size symbol may sit at the center of the canvas's larger proposal
  canvas->translate(-left, -top);
  paintChildren(*surface, *canvas, root, scale, fontProvider, peach_paint::kInputRecording);
  out.bytes = peach_text_transport::picture(recorder.finishRecordingAsPicture(), true);
  return PEACH_OK;
}

void peach_render::paintIsolatedNode(SkSurface& surface, int slot, double scale, bool dark,
                                     uintptr_t fontManager, IsolatedPaint mode, double epoch,
                                     const std::vector<int32_t>& excluded, uint32_t input) {
  const auto previous = paintRecord;
  auto slots = excluded;
  paintSlots.swap(slots);
  paintRecord = {};
  paintRecord.root = slot;
  paintRecord.surface = peach::pointerLane(&surface);
  paintRecord.canvas = peach::pointerLane(surface.getCanvas());
  paintRecord.dpr = scale;
  paintRecord.fonts = static_cast<double>(fontManager);
  paintRecord.opacity = 1;
  paintRecord.input = peach_paint::kInputCapture | peach_paint::kInputGpu |
      (mode == IsolatedPaint::filterInput ? 0u : peach_paint::kInputLayerRaster) | input;
  paintRecord.flags = 16 | 32768;
  const int prevPinned = peach_paint::policyContext.pinnedOverride;
  const bool pinned = dark != peach_paint::policyContext.unpinnedDark;
  if (pinned) peach_paint::setPinnedColorSchemeOverride(dark ? 2 : 1);
  paintRecord.stamp = (peach_paint::policyContext.unpinnedDark ? 1 : 0) |
      (pinned ? 4 : 0) | (dark ? 8 : 0);
  paintRecord.time = epoch;
  paintRecord.epoch = epoch;
  paintRecord.mode = mode == IsolatedPaint::layerContents ? kIsolatedLayerContents :
      mode == IsolatedPaint::layerChild ? 0 : 2;
  paintRecord.excluded = static_cast<double>(excluded.size());
  surfaceRenderPass(kIsolated);
  if (pinned) peach_paint::setPinnedColorSchemeOverride(prevPinned);
  paintRecord = previous;
  paintSlots.swap(slots);
}

void peach_render::paintCaptureSurface(SkSurface& surface, int root, double scale, bool dark,
                                       uintptr_t fontManager, const std::vector<int32_t>& excluded,
                                       uint32_t input, double epoch) {
  const auto previous = paintRecord;
  auto slots = excluded;
  paintSlots.swap(slots);
  paintRecord = {};
  paintRecord.root = root;
  paintRecord.surface = peach::pointerLane(&surface);
  paintRecord.canvas = peach::pointerLane(surface.getCanvas());
  paintRecord.dpr = scale;
  const int prevPinned = peach_paint::policyContext.pinnedOverride;
  const bool pinned = dark != peach_paint::policyContext.unpinnedDark;
  if (pinned) peach_paint::setPinnedColorSchemeOverride(dark ? 2 : 1);
  paintRecord.stamp = (peach_paint::policyContext.unpinnedDark ? 1 : 0) |
      (pinned ? 4 : 0) | (dark ? 8 : 0);
  paintRecord.fonts = static_cast<double>(fontManager);
  paintRecord.opacity = 1;
  paintRecord.input = peach_paint::kInputCapture | peach_paint::kInputGpu | input;
  paintRecord.flags = 16 | 256;
  paintRecord.time = epoch;
  paintRecord.epoch = epoch;
  paintRecord.imageOwner = paintRecord.surface;
  paintRecord.excluded = static_cast<double>(excluded.size());
  surfaceRenderPass(kPrepareContent);
  if (surfaceRenderPass(kRender) != 0) {
    if (paintRecord.overlays != 0) surface.getCanvas()->restore();
    peach_walk_drain_painted_images(static_cast<int>(paintRecord.imageBase));
  }
  if (pinned) peach_paint::setPinnedColorSchemeOverride(prevPinned);
  paintRecord = previous;
  paintSlots.swap(slots);
}

peach_status peach_render::rasterizePicture(const SkPicture& picture, const peach_rect& rect,
                                          double scale, Raster& out) {
  const auto width = rasterExtent(rect.x + rect.width, scale);
  const auto height = rasterExtent(rect.y + rect.height, scale);
  if (!(width > 0 && height > 0 && width * height <= 0x1fffffff)) return PEACH_E_SCHEMA;
  sk_sp<SkSurface> surface(peach_synchronous_surface(width, height, scale, false));
  if (!surface) return PEACH_E_STATE;
  auto* canvas = surface->getCanvas();
  canvas->translate(rect.x, rect.y);
  canvas->drawPicture(&picture);
  return readRaster(*surface, out);
}

// the damage trace of the last traced frame as a value tree, taken once; null
// when none is held
extern "C" EMSCRIPTEN_KEEPALIVE const uint8_t* peach_surface_render_trace() {
  return peach::value::result(std::exchange(paintTrace, Value::null()));
}
// the nonzero census counts of the last frame, or of the last isolated walk,
// by name
extern "C" EMSCRIPTEN_KEEPALIVE const uint8_t* peach_surface_render_census(int isolated) {
  return peach::value::result(
      censusValues(isolated ? peach_walk_retained_census() : rendered + kOutCensus));
}
#endif
