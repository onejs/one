// the compositor's animated presentation entries, stepped once per frame.
//
// a drive is a react-native Animated drive (peach_motion's Drive): the step
// advances every running drive before its entries, and lists the drives that
// finished.
//
// an entry is its values: a value is an animation curve the step samples at
// the frame instant, a scroll link that reads a scroll view's presented offset
// from its scene slot, a drive's value, or an external number: a shared slot
// the shell writes under the entry's seqlock, which the prepare pass reads
// coherently from the slots javascript gathers and the step commits. a
// curve, a scroll link or a drive value then runs its program: react-native's
// Animated arithmetic and interpolation over it. an entry with lanes, on the
// scene slot its lanes name, writes its values straight into the scene table's
// opacity, translate, scale and rotate lanes and its fill color, writes an
// animated width or height into the node's yoga style, resolves the node's
// matrix and unions its damage into its surface's. an entry without lanes, a moved value
// the lanes do not carry, or a forced entry goes back to javascript's style
// object path with its values. a lane entry whose every graph settled writes
// its final values through its lanes and hands the node back.

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <vector>
#include "../core/handle_table.h"
#include "../core/scene_program.h"
#include "../core/style/border_style.h"
#include "../core/style/style_store.h"
#include "../paint/boundary_policy.h"
#include "../core/hot_ops.h"
#include "keyboard_view_animation.h"
#include "layout_animation_bridge.h"
#include "layout_presentation.h"
#include "stepped_layers.h"

#include "../paint/animated_glass.h"
#include "../paint/damage.h"
#include "../paint/box_geometry.h"
#include "../paint/retained_state.h"
#include "../scene_bounds.h"
#include "../scene_transform.h"
#include "../scene_table.h"
#include "../core/trace.h"
#include "../layout/layout.h"
#include "kernel.h"
#include "motion.h"
#include "presentation_state.h"
#include "presentation_profile_state.h"
#include "presentation_program.h"
#include "presentation_program_source.h"
#ifndef PEACH_NO_REANIMATED
#include "reanimated_graph_bindings.h"
#include "reanimated_store.h"
#endif
#ifndef PEACH_EMBIND_SHIM
#include "presentation_host.h"
#include "presentation_lane_writes.h"
#endif

extern "C" void peach_border_read(int slot, int purpose);

using namespace peach_scene;
using peach_damage::Damage;
using peach_damage::kFullDamage;
using peach_damage::kNoDamage;

// the paint unit's extent of a node's own ink, in the same module
extern "C" {
int peach_scene_paint_extent(int slot, double x, double y, double w, double h,
                             int skipPortalViews, int subtree);
double* peach_scene_paint_extent_out();
peach_damage::Damage peach_scene_glass_damage(int slot);
int peach_portal_over_app_of(int slot);
}

namespace {

using peach_animation::kCompositorOwned;
using peach_animation::kDriveColor;
using peach_animation::kDriveValue;
using peach_animation::kExternal;
using peach_animation::kProgramValue;
using peach_animation::kScrollLink;

struct ProgramSceneWatch {
  int slot;
  int tag;
  int parent;
  double values[6];
};

struct ExpressionProgram {
  bool live = false;
  bool presentationClock = false;
  double serial = 0;
  double endEpoch = 0;
  double epoch = -1;
  std::vector<double> info = {-1, 0, 0, 0};  // epoch, applies, changed targets, sample count
  bool hasLast = false;
  // its values are the kernel's own (kernel.values)
  peach_kernel_ir::Kernel kernel;
  std::vector<int32_t> inputSlots;
  size_t gatherAt = 0;
  std::vector<int32_t> sharedVersions;
  bool coherent = true;
  std::vector<double> inputs;
  std::vector<double> last;
  std::vector<int32_t> guards;
  std::vector<std::vector<int32_t>> groups;
  std::vector<ProgramSceneWatch> sceneWatches;
};
std::vector<ExpressionProgram> programs;
std::vector<int> freePrograms;
double programSerial = 0;
double programTime = 0;
std::vector<double> gathered;

ExpressionProgram* liveProgram(int id, double serial) {
  if (id < 0 || id >= static_cast<int>(programs.size())) return nullptr;
  ExpressionProgram& program = programs[id];
  return program.live && program.serial == serial ? &program : nullptr;
}

bool coherentProgramInput(double before, double value, double after, int32_t versionSlot) {
  return std::isfinite(value) &&
      (versionSlot < 0 || (std::isfinite(before) && before == after && std::fmod(before, 2) == 0));
}

void samplePrograms(double transitionMs, double presentationMs) {
#ifndef PEACH_NO_REANIMATED
  peach_reanimated_program::step(transitionMs);
#endif
  for (ExpressionProgram& program : programs) {
    if (!program.live) continue;
    const double epochMs = program.presentationClock ? presentationMs : transitionMs;
    const bool sameEpoch = program.hasLast && program.epoch == epochMs &&
        std::signbit(program.epoch) == std::signbit(epochMs);
    if (sameEpoch && program.sharedVersions.empty()) continue;
    if (sameEpoch && program.coherent) {
      bool inputChanged = false;
      size_t shared = program.gatherAt, version = 0;
      for (size_t at = 0; at < program.inputSlots.size(); ++at) {
        if (program.inputSlots[at] >= 0) continue;
        const double before = gathered[shared++];
        const double value = gathered[shared++];
        const double after = gathered[shared++];
        if (!coherentProgramInput(before, value, after, program.sharedVersions[version++])) {
          program.coherent = false;
          break;
        }
        inputChanged |= program.inputs[at + 1] != value;
      }
      if (!program.coherent || !inputChanged) continue;
    }
    program.coherent = true;
    program.inputs[0] = epochMs;
    size_t shared = program.gatherAt, version = 0;
    for (size_t at = 0; at < program.inputSlots.size(); ++at) {
      const int slot = program.inputSlots[at];
      if (slot >= 0) {
#ifndef PEACH_NO_REANIMATED
        program.inputs[at + 1] = peach_reanimated_program::value(slot);
#endif
        continue;
      }
      const double before = gathered[shared++];
      const double value = gathered[shared++];
      const double after = gathered[shared++];
      program.coherent &= coherentProgramInput(before, value, after, program.sharedVersions[version++]);
      program.inputs[at + 1] = value;
    }
    if (!program.coherent) continue;
    program.epoch = epochMs;
    peach_kernel_ir::run(program.kernel, program.inputs.data());
    const std::vector<double>& values = program.kernel.values;
    int changes = 0;
    for (const auto& group : program.groups) {
      bool changed = !program.hasLast;
      for (int at : group)
        if (!program.hasLast || values[at] != program.last[at]) changed = true;
      if (changed) changes++;
    }
    program.info[0] = epochMs;
    program.info[1] = static_cast<double>(program.groups.size());
    program.info[2] = changes;
    program.info[3] += 1;
    program.last = values;
    program.hasLast = true;
    if (peach_trace::on(peach_trace::kKernel)) {
      peach_trace::Record& record = peach_trace::push(peach_trace::kKernel, peach_trace::kProgramRun);
      record.i[0] = static_cast<int32_t>(&program - programs.data());
      record.i[1] = static_cast<int32_t>(program.groups.size());
      record.i[2] = changes;
      record.i[3] = static_cast<int32_t>(values.size());
      record.d[0] = epochMs;
      record.d[1] = values.empty() ? NAN : values[0];
    }
  }
}

// a fill's alpha class, the alpha byte of the processed argb color reanimated
// hands the style: translucent, opaque, or none of the two (transparent),
// which only the object path applies. classification reads the class (a
// visible fill, an opaque shadow path), so a lane write keeps it
constexpr int kFillNone = -1;
constexpr int kFillTranslucent = 1;
constexpr int kFillOpaque = 2;

struct Graph {
  int kind;
  double params[peach_motion::kLeafParams];
  // the serials of the drives a drive value or a color's channels read
  double serials[4];
  // the value's kernel over its source in slot 1 (kernel.h); an empty one is the source
  peach_kernel_ir::Kernel kernel;
};

std::unordered_map<int,peach_animation::ProfileDriveHistory*> profileDriveBindings;
bool profileDrives = false;

struct Entry {
  bool live = false;
  bool hasLast = false;
  bool lanes = false;
  // the shared slots of the entry's seqlock version and owner, and per
  // external value its index and shared slot
  int32_t versionSlot = -1;
  int32_t ownerSlot = -1;
  std::vector<int32_t> externalIndexes;
  std::vector<int32_t> externalSlots;
  // where its reads sit in the gather; the version its values were last read
  // at; a coherent read the next step commits
  int gatherAt = 0;
  bool hasVersion = false;
  double lastVersion = 0;
  bool staged = false;
  std::vector<double> stagedValues;
  int slot = -1;
  int tag = -1;
  int geometryFlags = 0;
  int colorLanes[4] = {-1, -1, -1, -1};
  double smoothing = 1;
  int surface = -1;
  std::vector<Graph> graphs;
  std::vector<double> values;
  std::vector<double> last;
  std::shared_ptr<const peach_scene_program::LaneWriter> writer;
  int fillClass = kFillNone;
  bool acceptsSteppedWrites = false;
  bool paintsPresentationInline = false;
  bool capturePromoted = false;
  std::unique_ptr<peach_animation::SteppedLayerWrites> stepped;
};

struct PresentationSlot {
  int tag = -1;
  int owners = 0;
  double written = 0;
};
std::vector<PresentationSlot> presentationSlots;
std::vector<int> steppedEntries;

bool ownsSlot(const Entry& entry) {
  return entry.live && entry.lanes && entry.slot >= 0 && scene_integers &&
      scene_integers[entry.slot * kI32Stride + kTag] == entry.tag &&
      (scene_integers[entry.slot * kI32Stride + kFlags] & kPresentationStyle) != 0;
}

void releaseSlot(Entry& entry) {
  if (entry.writer) {
    const auto& writer = *entry.writer;
    peach_animated_glass::table().release(entry.slot, entry.tag, writer.glass.data(), writer.glass.size() / 2);
    peach_animated_reach::table().release(entry.slot, entry.tag, writer.reach.data(), writer.reach.size() / 2);
  }
  if (entry.slot >= 0 && entry.slot < static_cast<int>(presentationSlots.size())) {
    PresentationSlot& slot = presentationSlots[entry.slot];
    if (slot.tag == entry.tag && slot.owners > 0) {
      slot.owners--;
      if (ownsSlot(entry)) {
        if (slot.owners == 0)
          const_cast<int32_t*>(scene_integers)[entry.slot * kI32Stride + kFlags] &= ~kPresentationStyle;
        peach_paint::retainedChanged(entry.slot);
        peach_paint::retainedOrderChanged(entry.slot);
      }
    }
  }
  entry.lanes = false;
}

void enrollSlot(Entry& entry) {
  if (entry.slot < 0 || !scene_integers) return;
  entry.tag = scene_integers[entry.slot * kI32Stride + kTag];
  if (entry.tag < 0) return;
  if (static_cast<int>(presentationSlots.size()) <= entry.slot)
    presentationSlots.resize(entry.slot + 1);
  PresentationSlot& slot = presentationSlots[entry.slot];
  if (slot.tag != entry.tag) slot = {entry.tag, 0};
  slot.owners++;
  entry.lanes = true;
  const_cast<int32_t*>(scene_integers)[entry.slot * kI32Stride + kFlags] |= kPresentationStyle;
  if (scene_doubles && scene_doubles[entry.slot * kF64Stride + kOpacity] <= 0)
    const_cast<double*>(scene_doubles)[entry.slot * kF64Stride + kKindStamp] = -1;
  peach_paint::retainedChanged(entry.slot);
  peach_paint::retainedOrderChanged(entry.slot);
}

struct DriveSlot {
  bool live = false;
  bool stepped = false;
  bool done = false;
  // tells a drive from a later one on the same id
  double serial = 0;
  // its first step's instant, and its last
  double anchor = 0;
  double last = 0;
  // the shared slots javascript publishes its values to: value n to
  // valueSlots[n], under the seqlock in versionSlot
  int versionSlot = -1;
  std::vector<int32_t> valueSlots;
  peach_motion::Drive drive;
};

std::vector<DriveSlot> drives;
std::vector<int> freeDrives;
double driveSerial = 0;
// the live drives' ids in creation order, the order their values publish in:
// a later drive writing a slot an earlier one also writes is the one it holds
std::vector<int> drivesCreated;
// the live drives' values to publish, built by peach_anim_drive_publication
std::vector<double> drivePublication(1, 0);
// the drive a value reads, or null once that drive was dropped
const DriveSlot* liveDrive(int id, double serial) {
  if (id < 0 || id >= static_cast<int>(drives.size())) return nullptr;
  const DriveSlot& slot = drives[id];
  return slot.live && slot.serial == serial ? &slot : nullptr;
}

double driveSerialOf(int id) {
  return id >= 0 && id < static_cast<int>(drives.size()) && drives[id].live ? drives[id].serial
                                                                            : -1;
}

// the drives that finished in the last step: count, then per drive its id,
// value count and values
std::vector<double> finishedDrives(1, 0);

std::vector<Entry> entries;
std::vector<int> freeIds;
// javascript's per-frame byte per entry: 0 steps it, kSkip keeps it out of
// this step, kForce samples it and hands its values back through the object
// path without touching its lanes
std::vector<uint8_t> skips;
constexpr uint8_t kSkip = 1;
constexpr uint8_t kForce = 2;
// the prepare pass's byte per entry, from javascript: read the entry's shared
// slots, whether the object path owes it an apply, whether the wire retired a
// key its lanes hold, whether it samples graphs. an entry prepare reads keeps
// the byte; one it holds out reads kSkip
constexpr uint8_t kRead = 4;
constexpr uint8_t kDirty = 8;
constexpr uint8_t kRetired = 16;
constexpr uint8_t kGraphs = 32;
// the shared slots javascript copies before a prepare, per live entry its
// version, owner, externals and version again, in that order so each entry's
// reads keep the seqlock's order: count, an unused word, then the slots.
// peach_anim_gather_values holds the copies
std::vector<int32_t> gatherSlots(2, 0);
bool gatherStale = true;
// the step's output, until the next step: record count, damaged surface
// count, lane applies, layout surface count, then id and flags per record,
// then surface, full (1 or 0), left, top, right, bottom and whether the
// damage paints over the app per damage box, then each surface whose yoga
// style a size lane changed
std::vector<double> output;
std::vector<double> outputRecords;

// record flags: the entry goes through the object path with its values, and
// that is its endpoint frame, which hands the node back
constexpr int kObject = 1;
constexpr int kSettled = 2;

// each surface's damage this step, per presentation level its entries paint
// in: the boxes they damaged, kept apart so the space between them stays out
// of the repaint, or the whole surface
struct StepDamage {
  bool full = false;
  std::vector<peach_damage::Rect> boxes;
};
std::vector<StepDamage> damage[peach_damage::kMaxLevels];

// the presentation generations this driver writes, negative so they never repeat
// one javascript wrote
double boundsGen = 0;

// the color as javascript's `value >>> 0` reads it
uint32_t argbOf(double value) {
  if (!std::isfinite(value)) return 0;
  double wrapped = std::fmod(std::trunc(value), 4294967296.0);
  if (wrapped < 0) wrapped += 4294967296.0;
  return static_cast<uint32_t>(wrapped);
}

// node.ts hasPotentiallyVisibleColor and native-paint.ts colorAlpha of the
// number
int fillClassOf(const Entry& entry) {
  const uint32_t alpha = argbOf(entry.values[entry.writer->fillIndex]) >> 24;
  if (alpha == 0) return kFillNone;
  return alpha == 255 ? kFillOpaque : kFillTranslucent;
}

// the fill lane as the renderer's parseColor holds the number
void writeFill(const Entry& entry) {
  float* fill = const_cast<float*>(scene_floats) + entry.slot * kF32Stride + kFill;
  const uint32_t argb = argbOf(entry.values[entry.writer->fillIndex]);
  fill[0] = static_cast<float>(static_cast<double>((argb >> 16) & 0xff) / 255);
  fill[1] = static_cast<float>(static_cast<double>((argb >> 8) & 0xff) / 255);
  fill[2] = static_cast<float>(static_cast<double>(argb & 0xff) / 255);
  fill[3] = static_cast<float>(static_cast<double>(argb >> 24) / 255);
}

// the same corner and border decisions as native-paint.ts, evaluated from
// authored inputs after each sample rather than frozen at admission.
void writeColor(float* color, double value) {
  const uint32_t argb = argbOf(value);
  color[0] = static_cast<float>(static_cast<double>((argb >> 16) & 255) / 255);
  color[1] = static_cast<float>(static_cast<double>((argb >> 8) & 255) / 255);
  color[2] = static_cast<float>(static_cast<double>(argb & 255) / 255);
  color[3] = static_cast<float>(static_cast<double>(argb >> 24) / 255);
}

bool terminalLayoutFrame(const double* d) {
  return peach_layout_presentation::terminal(d[kMotionOffsetX], d[kMotionOffsetY],
      d[kMotionWidth], d[kMotionHeight], d[kMotionTargetWidth], d[kMotionTargetHeight]);
}

void writeGeometry(const Entry& entry) {
  double* d = const_cast<double*>(scene_doubles) + entry.slot * kF64Stride;
  int32_t* ints = const_cast<int32_t*>(scene_integers) + entry.slot * kI32Stride;
  float* colors = const_cast<float*>(scene_floats) + entry.slot * kF32Stride + kBorderColors;
  if ((entry.geometryFlags & 32) != 0) {
    // layout frames already carry yoga's resolved target. geometry readers and
    // painting share these lanes, just as the object path's layout setter did.
    const bool terminal = terminalLayoutFrame(d);
    d[kX] = d[kMotionTargetX] + (terminal ? 0 : d[kMotionOffsetX]);
    d[kY] = d[kMotionTargetY] + (terminal ? 0 : d[kMotionOffsetY]);
    d[kWidth] = terminal ? d[kMotionTargetWidth] : d[kMotionWidth];
    d[kHeight] = terminal ? d[kMotionTargetHeight] : d[kMotionHeight];
    ints[kFlags] &= ~kPresentedBox;
  }
  if ((entry.geometryFlags & 1) == 0) return;
  const double radius = std::isnan(d[kMotionRadii]) ? 0 : d[kMotionRadii];
  const double width = std::isnan(d[kMotionWidths]) ? 0 : d[kMotionWidths];
  for (int side = 0; side < 4; side++) {
    d[kRadii + side] = std::isnan(d[kMotionRadii + side + 1]) ? radius : d[kMotionRadii + side + 1];
    d[kBorderWidths + side] = std::isnan(d[kMotionWidths + side + 1]) ? width : d[kMotionWidths + side + 1];
    if (entry.colorLanes[side] >= 0) writeColor(colors + 4 * side, d[entry.colorLanes[side]]);
  }
  const bool presented = (ints[kFlags] & kPresentedBox) != 0;
  const double w = d[presented ? kPresentedWidth : kWidth];
  const double h = d[presented ? kPresentedHeight : kHeight];
  const bool circular = peach_box::radiiCircular(d + kRadii, w, h);
  const bool clips = (ints[kPaintBits] & kPaintClip) != 0;
  const bool ios = (entry.geometryFlags & 64) == 0;
  bool uniformColor = true;
  bool uniformWidth = true;
  bool border = false;
  bool rounded = false;
  for (int side = 0; side < 4; side++) {
    uniformWidth = uniformWidth && d[kBorderWidths + side] == d[kBorderWidths];
    border = border || d[kBorderWidths + side] > 0;
    rounded = rounded || d[kRadii + side] > 0.001;
    for (int c = 0; c < 4; c++) uniformColor = uniformColor && colors[4 * side + c] == colors[c];
  }
  const bool swiftBorder = peach_paint::nodeFacts(entry.slot).swiftLayout ||
      peach_style_store::layoutSwiftStyle(entry.slot).present ||
      (ints[kPaintBits] & kPaintSwiftUIFrame) != 0;
  const bool caBorder = circular && uniformWidth && uniformColor &&
      (entry.geometryFlags & 8) != 0 && (d[kBorderWidths] == 0 || clips || swiftBorder || colors[3] == 0);
  const bool squircle = (entry.geometryFlags & 4) != 0;
  const bool continuous = (entry.geometryFlags & 2) != 0;
  d[kFillShape] = squircle ? entry.smoothing : continuous && circular ? 1 : -1;
  d[kShape] = squircle ? entry.smoothing : continuous && circular && (!(border || clips) || caBorder) ? 1 : -1;
  int bits = ints[kPaintBits] & ~(kPaintBorder | kPaintBorderUniform | kPaintCaRounded |
      kPaintBorderImage | kPaintBorderOver | kPaintBorderClipsContent | kPaintAntialias);
  if (border) {
    bits |= kPaintBorder;
    if (uniformColor) bits |= kPaintBorderUniform;
    if (ios) {
      if (!caBorder) bits |= kPaintBorderImage;
      else if (clips) bits |= kPaintBorderOver;
      if (clips && (entry.geometryFlags & 16) != 0 && caBorder && colors[3] == 1)
        bits |= kPaintBorderClipsContent;
    }
  }
  // a changing border cannot retain fill-only opacity admission.
  if (border && (bits & kPaintFold) != 0) bits = (bits & ~kPaintFold) | kPaintLayer;
  if (ios && d[kShape] < 0 && circular) bits |= kPaintCaRounded;
  if (squircle || rounded || ((bits & kPaintGradient) == 0 && (ints[kFlags] & kTransformStyle) != 0))
    bits |= kPaintAntialias;
  ints[kPaintBits] = bits;
}

// a presentation change moves all ink the node paints, including unclipped
// descendants outside its own box. the layer extent excludes the root's
// transform; visualDamage applies it and every presented ancestor once.
Damage laneDamage(const Entry& entry) {
  const double* d = scene_doubles + entry.slot * kF64Stride;
  if (!peach_scene_paint_extent(entry.slot, 0, 0, d[kWidth], d[kHeight], 1, 0))
    return kFullDamage;
  const double* ext = peach_scene_paint_extent_out();
  double left = ext[0], top = ext[1], right = ext[2], bottom = ext[3];
  if (entry.writer && entry.writer->filterBlur) {
    // the extent publisher can grow the scene table.
    d = scene_doubles + entry.slot * kF64Stride;
    const double sigma = d[kMotionFilterBlur];
    if (std::isfinite(sigma) && sigma > 0) {
      left = std::fmin(left, -3 * sigma);
      top = std::fmin(top, -3 * sigma);
      right = std::fmax(right, d[kWidth] + 3 * sigma);
      bottom = std::fmax(bottom, d[kHeight] + 3 * sigma);
    }
  }
  return peach_damage::join(visualDamage(entry.slot, left, top, right, bottom),
                            peach_scene_glass_damage(entry.slot));
}

// each surface owes a layout pass this step
std::vector<uint8_t> layoutSurfaces;

extern "C" void peach_scene_note_motion_lanes();
// returns whether the node's yoga style changed
bool writeLanes(const Entry& entry) {
  peach_scene_note_motion_lanes();
  double* f64 = const_cast<double*>(scene_doubles);
  const int fb = entry.slot * kF64Stride;
  const auto& writer = *entry.writer;
  const auto& writes = writer.writes;
  for (size_t index = 0; index < writes.size(); index += 3) {
    f64[fb + static_cast<int>(writes[index])] =
        entry.values[static_cast<int>(writes[index + 1])] * writes[index + 2];
  }
  if ((entry.geometryFlags & 128) != 0) {
    double tx = writer.txBase;
    for (int32_t index : writer.txIndexes) tx += entry.values[index];
    double ty = writer.tyBase;
    for (int32_t index : writer.tyIndexes) ty += entry.values[index];
    f64[fb + kTranslateX] = tx;
    f64[fb + kTranslateY] = ty;
  }
  if (entry.fillClass != kFillNone && fillClassOf(entry) == entry.fillClass) writeFill(entry);
  writeGeometry(entry);
  if (writer.transform || ((entry.geometryFlags & 32) != 0 &&
      (scene_integers[entry.slot * kI32Stride + kFlags] & kTransformStyle) != 0))
    resolveSlotMatrices(entry.slot);
  // the lane contains the resolved z value; sibling ordering can stay native.
  for (size_t index = 0; index < writes.size(); index += 3) {
    if (static_cast<int>(writes[index]) == kMotionZ) {
      const double value = f64[fb + kMotionZ];
      f64[fb + kZIndex] = (entry.geometryFlags & 256) == 0 && std::isfinite(value) ? value : 0;
      const_cast<int32_t*>(scene_integers)[entry.slot * kI32Stride + kFlags] &= ~kZDynamic;
    }
  }
  // every lane write changes pixels a backdrop cache depends on. opacity and
  // fill changes invalidate ancestors just as presentation matrices do.
  const double gen = --boundsGen;
  if (entry.slot < static_cast<int>(presentationSlots.size()))
    presentationSlots[entry.slot].written = gen;
  for (int slot = entry.slot; slot >= 0; slot = scene_integers[slot * kI32Stride + kParent]) {
    f64[slot * kF64Stride + kBoundsGen] = gen;
    f64[slot * kF64Stride + kBoundedVersion] = -1;
  }
  if (!writer.glass.empty())
    peach_animated_glass::table().write(entry.slot, entry.tag, writer.glass.data(),
                                        static_cast<int>(writer.glass.size() / 2),
                                        entry.values.data());
  if (!writer.reach.empty())
    peach_animated_reach::table().write(entry.slot, entry.tag, writer.reach.data(),
                                        static_cast<int>(writer.reach.size() / 2),
                                        entry.values.data());
  return !writer.layoutStyle.empty() &&
      peach_layout::writeAnimatedStyle(entry.slot, entry.tag, writer.layoutStyle.data(),
                                       static_cast<int>(writer.layoutStyle.size() / 2),
                                       entry.values.data());
}

bool populateEntryGraphs(Entry& entry, const int32_t* ints, const double* doubles,
                         bool keepValues) {
  const int count = ints[0];
  std::vector<Graph> graphs(count);
  std::vector<int32_t> externalIndexes;
  std::vector<int32_t> externalSlots;
  int ic = 3;
  int dc = 0;
  for (int n = 0; n < count; n++) {
    Graph& graph = graphs[n];
    graph.kind = ints[ic++];
    if (graph.kind == kExternal) {
      externalIndexes.push_back(n);
      externalSlots.push_back(ints[ic++]);
      continue;
    }
    const size_t words = static_cast<size_t>(ints[ic++]);
    for (int p = 0; p < peach_motion::kLeafParams; p++) graph.params[p] = doubles[dc++];
    if (graph.kind == kProgramValue)
      graph.serials[0] = programs[static_cast<int>(graph.params[0])].serial;
    if (graph.kind == kDriveValue)
      graph.serials[0] = driveSerialOf(static_cast<int>(graph.params[0]));
    if (graph.kind == kDriveColor) {
      for (int c = 0; c < 4; c++)
        graph.serials[c] = driveSerialOf(static_cast<int>(graph.params[2 * c]));
    }
    if (peach_kernel_ir::read(doubles + dc, words, graph.kernel, 2) != words) return false;
    dc += static_cast<int>(words);
  }
  entry.versionSlot = ints[1];
  entry.ownerSlot = ints[2];
  entry.graphs = std::move(graphs);
  entry.externalIndexes = std::move(externalIndexes);
  entry.externalSlots = std::move(externalSlots);
  if (!keepValues || static_cast<int>(entry.values.size()) != count) {
    entry.values.assign(count, 0);
    entry.last.assign(count, 0);
    entry.hasLast = false;
  }
  entry.stagedValues.assign(entry.externalIndexes.size(), 0);
  entry.hasVersion = false;
  entry.lastVersion = 0;
  entry.staged = false;
  return true;
}

}  // namespace

namespace peach_animation {
ProfileDriveHistory::~ProfileDriveHistory() {
  if (entry >= 0) {
    const auto found = profileDriveBindings.find(entry);
    if (found != profileDriveBindings.end() && found->second == this)
      profileDriveBindings.erase(found);
  }
  unbind();
}

void bindPresentationProfile(int id, ProfileDriveHistory& history) {
  if (history.entry >= 0 && history.entry != id)
    profileDriveBindings.erase(history.entry);
  history.entry = id;
  profileDriveBindings[id] = &history;
  const auto& values = entries[id].values;
  if (values.size() > history.previous.size()) history.previous.resize(values.size(), NAN);
  history.pending.resize(history.indexes.size());
  history.sample(values);
}

void enablePresentationProfile(bool active) { profileDrives = active; }
bool presentationProfileEnabled() { return profileDrives; }

std::optional<PresentationProgramSource> presentationProgramSource(int id, double serial) {
  const auto* program = liveProgram(id, serial);
  if (!program) return std::nullopt;
  const auto input = program->hasLast && program->coherent
      ? std::span<const double>{program->inputs} : std::span<const double>{};
  return PresentationProgramSource{program->kernel.code, program->kernel.pool, program->inputSlots,
      program->sharedVersions, program->endEpoch, input};
}

bool drivesSlot(int slot) {
  if (liveStyle(slot)) return true;
  if (slot < 0 || slot >= static_cast<int>(presentationSlots.size()) || !scene_integers) return false;
  const PresentationSlot& owned = presentationSlots[slot];
  return owned.owners > 0 && owned.tag == scene_integers[slot * kI32Stride + kTag] &&
      (scene_integers[slot * kI32Stride + kFlags] & kPresentationStyle) != 0;
}
double slotWritten(int slot) {
  return slot >= 0 && slot < static_cast<int>(presentationSlots.size())
      ? presentationSlots[slot].written : 0;
}
}  // namespace peach_animation

// an entry's values. ints: value count, the shared slots of its seqlock
// version and owner, then per value its kind (a leaf kind, kScrollLink,
// kDriveValue or kExternal) and its kernel's word count; an external value has
// its shared slot in place of a word count. a slot outside the shared array
// reads as no number, and a version slot of kCompositorOwned makes every
// external value the compositor's own (peach_anim_prepare). doubles: per value
// that is not external its shared leaf params (a leaf's, a scroll link's slot
// and axis, a drive value's drive id and value index then zeros, or a color's
// four channels), then its kernel, which reads that source in slot 1. a drive
// value or a color channel reads the drive live at its create. returns the
// entry's id, or -1 when a kernel is not valid; the skip block may have moved.
extern "C" EMSCRIPTEN_KEEPALIVE int peach_anim_create(const int32_t* ints,
                                                      const double* doubles) {
  int id;
  if (!freeIds.empty()) {
    id = freeIds.back();
    freeIds.pop_back();
  } else {
    id = static_cast<int>(entries.size());
    entries.emplace_back();
    skips.push_back(0);
  }
  Entry& entry = entries[id];
  releaseSlot(entry);
  entry = Entry();
  entry.live = true;
  if (!populateEntryGraphs(entry, ints, doubles, false)) {
    entries[id] = Entry();
    freeIds.push_back(id);
    return -1;
  }
  skips[id] = 0;
  gatherStale = true;
  return id;
}

extern "C" int peach_anim_update(int id, const int32_t* ints,
                                                      const double* doubles) {
  if (id < 0 || id >= static_cast<int>(entries.size())) return -1;
  Entry& entry = entries[id];
  if (!entry.live || !populateEntryGraphs(entry, ints, doubles, true)) return -1;
  skips[id] = 0;
  gatherStale = true;
  return 0;
}

extern "C" void peach_anim_drop(int id) {
  if (id < 0 || id >= static_cast<int>(entries.size()) || !entries[id].live) return;
  releaseSlot(entries[id]);
  if (entries[id].stepped) std::erase(steppedEntries, id);
  entries[id] = Entry();
  const auto profile = profileDriveBindings.find(id);
  if (profile != profileDriveBindings.end()) {
    profile->second->entry = -1;
    profile->second->unbind();
    profileDriveBindings.erase(profile);
  }
  freeIds.push_back(id);
  gatherStale = true;
}

void registerSteppedLayer(int id, Entry& entry) {
  if (!entry.acceptsSteppedWrites || entry.paintsPresentationInline || !entry.lanes || entry.stepped) return;
  entry.stepped = std::make_unique<peach_animation::SteppedLayerWrites>();
  steppedEntries.push_back(id);
}

namespace peach_animation {
void setSteppedLayerInline(int id, bool paintsInline) {
  auto& entry = entries[id];
  entry.paintsPresentationInline = paintsInline;
  if (paintsInline && entry.stepped) {
    std::erase(steppedEntries, id);
    entry.stepped.reset();
  } else registerSteppedLayer(id, entry);
}
void configureSteppedLayer(int id, bool accepts, bool promoted, bool paintsInline) {
  auto& entry = entries[id];
  entry.acceptsSteppedWrites = accepts;
  entry.capturePromoted = promoted;
  setSteppedLayerInline(id, paintsInline);
}
}

extern "C" bool peach_anim_stepped_layer_active(int id) {
  const auto* state = entries[id].stepped.get();
  return state && state->active();
}

const bool steppedLayersHot = peach::shell::hot::add(peach::shell::hot::kSteppedLayers,
    [](double operation, double first, double second, double) -> double {
      static std::vector<double> slots, values, actions;
      const auto readable = [](const Entry& entry) {
        return entry.acceptsSteppedWrites && !entry.capturePromoted && ownsSlot(entry) &&
            entry.externalSlots.size() == entry.values.size();
      };
      switch (static_cast<int>(operation)) {
        case 0: {
          auto& entry = entries[static_cast<int>(first)];
          auto* state = entry.stepped.get();
          if (!state) return 0;
          state->layer = second == 1 && ownsSlot(entry)
              ? peach_core_scene::sceneSlots().handle(entry.slot) : 0;
          state->walked |= second == 2;
          return state->active();
        }
        case 1:
          entries[static_cast<int>(first)].capturePromoted = second != 0;
          return 0;
        case 2: {
          if (steppedEntries.empty()) return 0;
          slots.assign(2, 0);
          for (int id : steppedEntries) {
            const auto& entry = entries[id];
            if (readable(entry)) slots.insert(slots.end(), entry.externalSlots.begin(), entry.externalSlots.end());
          }
          const size_t count = slots.size() - 2;
          values.resize(count);
          slots[0] = count;
          slots[1] = reinterpret_cast<uintptr_t>(values.data());
          return reinterpret_cast<uintptr_t>(slots.data());
        }
        case 3: {
          const bool drain = second != 0;
          if (drain) actions.assign(1, 0);
          size_t at = 0;
          bool pending = false;
          for (int id : steppedEntries) {
            auto& entry = entries[id];
            auto& state = *entry.stepped;
            const bool read = readable(entry);
            if (read) {
              const size_t count = entry.externalSlots.size();
              state.observe(first, true, std::span<const double>(values).subspan(at, count));
              at += count;
            } else if (state.layer || state.owed) {
              state.observe(first, false, {});
            }
            pending |= state.owed;
            if (!drain || !(state.owed || (state.layer && state.stale))) continue;
            actions.push_back(id);
            actions.push_back(state.expired ? 0 : state.layer ? 2 : 1);
            state.owed = false;
            state.stale = false;
          }
          if (!drain) return pending;
          actions[0] = actions.size();
          return actions.size() > 1 ? reinterpret_cast<uintptr_t>(actions.data()) : 0;
        }
        default: return peach_anim_stepped_layer_active(first);
      }
    });

// the slots javascript copies into the gather's doubles before a prepare
// (layout above), valid until the next create or drop
extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_anim_gather() {
  if (gatherStale) {
    gatherStale = false;
    gatherSlots.resize(2);
    for (Entry& entry : entries) {
      if (!entry.live) continue;
      entry.gatherAt = static_cast<int>(gatherSlots.size()) - 2;
      gatherSlots.push_back(entry.versionSlot);
      gatherSlots.push_back(entry.ownerSlot);
      gatherSlots.insert(gatherSlots.end(), entry.externalSlots.begin(),
                         entry.externalSlots.end());
      gatherSlots.push_back(entry.versionSlot);
    }
    for (ExpressionProgram& program : programs) {
      if (!program.live) continue;
      program.gatherAt = gatherSlots.size() - 2;
      size_t version = 0;
      for (int slot : program.inputSlots) {
        if (slot >= 0) continue;
        const int stamp = program.sharedVersions[version++];
        gatherSlots.push_back(stamp);
        gatherSlots.push_back(-slot - 1);
        gatherSlots.push_back(stamp);
      }
    }
    const int count = static_cast<int>(gatherSlots.size()) - 2;
    gathered.assign(count, NAN);
    gatherSlots[0] = count;
  }
  return reinterpret_cast<uintptr_t>(gatherSlots.data());
}

// the doubles javascript copies the gather's slots into, valid with the gather
extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_anim_gather_values() {
  return reinterpret_cast<uintptr_t>(gathered.data());
}

// every entry whose byte asks for a read takes one coherent reading of its
// gathered slots: its version even before and after, the same both times,
// its owner released (a transition drive that owns the node paints it), and
// every external value a number. an unchanged version with nothing else owed
// holds, as the shell writes owner and values only inside a version change.
// a held entry's byte reads kSkip; a read one keeps its byte and its values
// wait for the step. a compositor-owned entry keeps its byte and stages
// nothing: its values are already in place. returns the count of incoherent
// reads.
extern "C" EMSCRIPTEN_KEEPALIVE int peach_anim_prepare() {
  int incoherent = 0;
  const int size = static_cast<int>(entries.size());
  for (int id = 0; id < size; id++) {
    Entry& entry = entries[id];
    const uint8_t byte = skips[id];
    if (!entry.live || (byte & kRead) == 0) continue;
    if (entry.versionSlot == kCompositorOwned) {
      entry.staged = false;
      continue;
    }
    skips[id] = kSkip;
    const double* read = gathered.data() + entry.gatherAt;
    const double version = read[0];
    if (!std::isfinite(version) || std::fmod(version, 2.0) != 0) {
      incoherent++;
      continue;
    }
    if ((byte & (kDirty | kRetired | kGraphs)) == 0 && entry.hasVersion &&
        version == entry.lastVersion)
      continue;
    const double owner = entry.ownerSlot == kCompositorOwned ? 0 : read[1];
    if (!std::isfinite(owner)) {
      incoherent++;
      continue;
    }
    if (owner != 0) continue;
    const int externals = static_cast<int>(entry.externalIndexes.size());
    bool coherent = true;
    for (int at = 0; at < externals; at++) {
      const double value = read[2 + at];
      if (!std::isfinite(value)) {
        coherent = false;
        break;
      }
      entry.stagedValues[at] = value;
    }
    const double after = read[2 + externals];
    if (!coherent || !std::isfinite(after) || after != version) {
      incoherent++;
      continue;
    }
    entry.hasVersion = true;
    entry.lastVersion = version;
    entry.staged = true;
    skips[id] = byte;
  }
  return incoherent;
}

// a react-native Animated drive over its values, which the step advances from
// its next call until it finishes. ints: value count, flags (1: a
// low-priority infinite loop's phase is absolute), the version slot, the value
// count value slots, then the root node and its subtree in preorder, each node
// its type, then:
//   timing (0): value index, acquire current start (1 or 0), frame count (-1: linear)
//   spring (1): value index, overshoot clamping (1 or 0)
//   decay (2): value index
//   delay (3): nothing
//   loop (4): reset before iteration (1 or 0), then its child
//   sequence (5) and parallel (6): child count, then the children
//   css (7), a root only: motion.cpp parseCss's layout
// doubles: the anchor, the instant of the root's first step; the values'
// starting numbers; then per node in preorder its numbers:
//   timing: from, to, duration, then the frame table
//   spring: from, to, stiffness, damping, mass, initial velocity, rest
//     displacement and rest speed thresholds (a resolved SpringConfig)
//   decay: from, velocity, deceleration
//   delay: milliseconds
//   loop: iterations (-1: infinite)
//   css: motion.cpp parseCss's layout
// returns the drive's id.
extern "C" int peach_anim_drive_create(const int32_t* ints,
                                                            const double* doubles) {
  int id;
  if (!freeDrives.empty()) {
    id = freeDrives.back();
    freeDrives.pop_back();
  } else {
    id = static_cast<int>(drives.size());
    drives.emplace_back();
  }
  DriveSlot& slot = drives[id];
  slot = DriveSlot();
  slot.live = true;
  slot.serial = ++driveSerial;
  const int count = ints[0];
  slot.drive.absolutePhase = (ints[1] & 1) != 0;
  slot.versionSlot = ints[2];
  slot.valueSlots.assign(ints + 3, ints + 3 + count);
  drivesCreated.push_back(id);
  slot.anchor = doubles[0];
  slot.drive.values.assign(doubles + 1, doubles + 1 + count);
  const int32_t* ic = ints + 3 + count;
  const double* dc = doubles + 1 + count;
  peach_motion::buildDrive(slot.drive, ic, dc);
  if (peach_trace::on(peach_trace::kDrive)) {
    peach_trace::Record& record = peach_trace::push(peach_trace::kDrive, peach_trace::kDriveCreate);
    record.i[0] = id;
    record.i[1] = static_cast<int32_t>(slot.serial);
    record.i[2] = count;
    record.i[3] = slot.drive.absolutePhase ? 1 : 0;
    record.i[4] = slot.versionSlot;
    record.i[5] = ic[0];
    record.d[0] = slot.anchor;
    record.d[1] = count > 0 ? slot.drive.values[0] : NAN;
  }
  return id;
}

// every running drive's values after the last step, for javascript to copy to
// the shared slots: count, then per drive in creation order its version slot,
// value count and (value slot, value) pairs. valid until the next call
extern "C" uintptr_t peach_anim_drive_publication() {
  drivePublication.resize(1);
  drivePublication[0] = 0;
  for (int id : drivesCreated) {
    const DriveSlot& slot = drives[id];
    if (slot.done) continue;
    drivePublication[0] += 1;
    drivePublication.push_back(slot.versionSlot);
    drivePublication.push_back(static_cast<double>(slot.valueSlots.size()));
    for (size_t value = 0; value < slot.valueSlots.size(); value++) {
      drivePublication.push_back(slot.valueSlots[value]);
      drivePublication.push_back(slot.drive.values[value]);
    }
  }
#ifndef PEACH_NO_REANIMATED
  peach_reanimated_program::publish(drivePublication);
#endif
  return reinterpret_cast<uintptr_t>(drivePublication.data());
}

extern "C" void peach_anim_drive_drop(int id) {
  if (driveSerialOf(id) < 0) return;
  if (peach_trace::on(peach_trace::kDrive)) {
    peach_trace::Record& record = peach_trace::push(peach_trace::kDrive, peach_trace::kDriveDrop);
    record.i[0] = id;
    record.i[1] = static_cast<int32_t>(drives[id].serial);
    record.i[2] = drives[id].done ? 1 : 0;
  }
  drives[id] = DriveSlot();
  freeDrives.push_back(id);
  drivesCreated.erase(std::find(drivesCreated.begin(), drivesCreated.end(), id));
}

// the drives the last step finished, until the next step: count, then per
// drive its id, value count and final values
extern "C" uintptr_t peach_anim_drives_finished() {
  return reinterpret_cast<uintptr_t>(finishedDrives.data());
}

#if !defined(PEACH_EMBIND_SHIM) && !defined(PEACH_GUEST)
void peach_animation::installPresentationLaneWrites(int id, int slot, int surface, int handle, bool android) {
  Entry& entry = entries[id];
  releaseSlot(entry);
  entry.writer = peach_scene_program::laneWriter(handle);
  const auto& writer = *entry.writer;
  entry.slot = slot;
  entry.surface = surface;
  using namespace peach_paint;
  using namespace peach_style_store;
  peach_border_read(slot, 0);
  const auto* border = outputBuffer();
  entry.smoothing = border[kOutSmoothing];
  entry.geometryFlags = (writer.geometry || writer.layoutFrame ? 1 : 0) |
      (policyText(policyStyle(slot, "borderCurve"), "continuous") ? 2 : 0) |
      (border[kOutSquircle] ? 4 : 0) | (!border[kOutStrokeCode] ? 8 : 0) |
      (visualOutlineWidth(slot) <= 0 && boxShadowCount(slot) == 0 ? 16 : 0) |
      (writer.layoutFrame ? 32 : 0) | (android ? 64 : 0) | (writer.translates ? 128 : 0) |
      (policyText(policyStyle(slot, "position"), "static") ? 256 : 0);
  static constexpr const char* edges[] = {"borderTopColor", "borderRightColor", "borderBottomColor", "borderLeftColor"};
  for (int i = 0; i < 4; i++) {
    const auto& color = policyStyle(slot, edges[i]);
    entry.colorLanes[i] = color.kind == kNull || color.kind == kUndefined ? writer.borderColor : writer.edgeColors[i];
  }
  entry.fillClass = writer.fillIndex >= 0 ? fillClassOf(entry) : kFillNone;
  enrollSlot(entry);
  registerSteppedLayer(id, entry);
  if (ownsSlot(entry)) writeLanes(entry);
}

extern "C" uintptr_t peach_anim_values(int id);

// the plan lists the readers in the order typescript builds them: {key, index} reads one value,
// {key, inputs: [path, index]...} a record of them. `fields` are the style fields the writer's
// own readers cover, `at` the double index of the entry's values, and `dropFill` says the fill
// has no lane, so the style object loses backgroundColor
std::vector<uint32_t> peach_animation::installPresentationLaneReaders(int id, peach_handle client,
    peach_handle node, peach_handle host, const peach::services::Value& values) {
  using peach::services::Value;
  const auto& entry = entries[id];
  const auto& writer = *entry.writer;
  std::vector<uint32_t> fields;
  fields.reserve(writer.styleReaderKeys.size() + writer.layoutStyleIndexes.size() +
      writer.valueReaderIndexes.size() + writer.nestedReaderIndexes.size() + 4);
  for (const auto& key : writer.styleReaderKeys) fields.push_back(peach_paint::paintField(key.c_str()));
  auto readers = Value::array();
  std::vector<uint32_t> readerFields;
  const auto scalar = [&](const std::string& key, double index) {
    readers.items.push_back(peach::services::record({{"key", key}, {"index", index}}));
    readerFields.push_back(peach_paint::paintField(key.c_str()));
  };
  const auto compound = [&](const std::string& key, const peach_scene_program::Indexes& inputs) {
    if (inputs.empty()) return;
    auto paths = Value::array();
    for (const auto& [path, index] : inputs) paths.items.push_back(peach::shell::list({path, index}));
    readers.items.push_back(peach::services::record({{"key", key}, {"inputs", std::move(paths)}}));
    readerFields.push_back(peach_paint::paintField(key.c_str()));
  };
  const bool dropFill = writer.fillIndex >= 0 && entry.fillClass <= 0;
  if (dropFill) std::erase(fields, peach_paint::paintField("backgroundColor"));
  else if (writer.fillIndex >= 0) scalar("backgroundColor", writer.fillIndex);
  for (const auto& [key, index] : writer.layoutStyleIndexes) scalar(key, index);
  if (!writer.glassIndexes.empty()) compound("_liquidGlass", writer.glassIndexes);
  if (writer.glassOpacityIndex >= 0) scalar("_liquidGlassOpacity", writer.glassOpacityIndex);
  if (!writer.glassRectIndexes.empty()) compound("_liquidGlassRect", writer.glassRectIndexes);
  for (const auto& [key, index] : writer.valueReaderIndexes) scalar(key, index);
  for (const auto& [key, inputs] : writer.nestedReaderIndexes) compound(key, inputs);
  const auto installed = peach_animation::host::laneReaders(host, client, node, id, peach::services::record({
      {"at", static_cast<double>(peach_anim_values(id))},
      {"values", values}, {"dropFill", dropFill}, {"readers", std::move(readers)}}));
  for (const auto& index : installed.items) fields.push_back(readerFields[static_cast<size_t>(index.number)]);
  return fields;
}
#endif

extern "C" void peach_anim_drop_lanes(int id) {
  Entry& entry = entries[id];
  releaseSlot(entry);
  entry.slot = -1;
  entry.tag = -1;
  entry.geometryFlags = 0;
  entry.surface = -1;
  entry.writer.reset();
  entry.fillClass = kFillNone;
}

// the class of the fill the entry's lane writes, kFillNone when its style
// holds the object path's value instead of the fill lane's reader
// an entry's values, value count doubles for the entry's life: javascript
// writes its external values here before a step, and reads every value here
// for a record the step hands back
extern "C" uintptr_t peach_anim_values(int id) {
  return reinterpret_cast<uintptr_t>(entries[id].values.data());
}

// one byte per entry id, until the next create
extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_anim_skips() {
  return reinterpret_cast<uintptr_t>(skips.data());
}

// the last step's output block, including pending entry ids after layout surfaces while profiling.
extern "C" uintptr_t peach_anim_output() {
  return reinterpret_cast<uintptr_t>(output.data());
}

// the entry ids in use and, per entry, its scene slot and surface index, for
// the native frame (frame/frame.cpp)
extern "C" EMSCRIPTEN_KEEPALIVE int peach_anim_entry_count() {
  return static_cast<int>(entries.size());
}

extern "C" int peach_anim_entry_slot(int id) { return entries[id].slot; }

extern "C" int peach_anim_entry_surface(int id) {
  return entries[id].surface;
}

// whether the prepare holds the entry for its owner, as last gathered: a
// transition drive that owns the node paints it (peach_anim_prepare)
extern "C" int peach_anim_entry_owned(int id) {
  const Entry& entry = entries[id];
  if (gatherStale || !entry.live || entry.versionSlot == kCompositorOwned ||
      entry.ownerSlot == kCompositorOwned) return 0;
  return gathered[entry.gatherAt + 1] != 0 ? 1 : 0;
}

// whether a drive still steps
extern "C" int peach_anim_drives_running() {
#ifndef PEACH_NO_REANIMATED
  if (peach_reanimated_program::running()) return 1;
#endif
  for (const DriveSlot& slot : drives)
    if (slot.live && !slot.done) return 1;
  return 0;
}

static int retainProgram(peach_kernel_ir::Kernel kernel, double endEpoch,
                         const int32_t* bindings, const double* watchedValues,
                         bool presentationClock = false) {
  const int guards = bindings[0], groups = bindings[1], watches = bindings[2], sources = bindings[3];
#ifdef PEACH_NO_REANIMATED
  if (std::any_of(bindings + 4, bindings + 4 + sources, [](int slot) { return slot >= 0; }))
    return -1;
#endif
  int id;
  if (freePrograms.empty()) { id = static_cast<int>(programs.size()); programs.emplace_back(); }
  else { id = freePrograms.back(); freePrograms.pop_back(); }
  ExpressionProgram& program = programs[id];
  program = ExpressionProgram();
  program.live = true;
  program.presentationClock = presentationClock;
  program.serial = ++programSerial;
  program.endEpoch = endEpoch;
  const size_t count = kernel.code.size();
  program.kernel = std::move(kernel);
  program.inputSlots.assign(bindings + 4, bindings + 4 + sources);
  gatherStale = true;
  program.inputs.resize(1 + sources);
  int cursor = 4 + sources;
  program.last.resize(count);
  program.guards.assign(bindings + cursor, bindings + cursor + 2 * guards);
  cursor += 2 * guards;
  for (int at = 0; at < groups; at++) {
    const int size = bindings[cursor++];
    program.groups.emplace_back(bindings + cursor, bindings + cursor + size);
    cursor += size;
  }
  for (int at = 0; at < watches; at++, cursor += 3) {
    ProgramSceneWatch watch{bindings[cursor], bindings[cursor + 1], bindings[cursor + 2], {}};
    for (int lane = 0; lane < 6; lane++) watch.values[lane] = watchedValues[at * 6 + lane];
    program.sceneWatches.push_back(watch);
  }
  for (int slot : program.inputSlots)
    if (slot < 0) program.sharedVersions.push_back(bindings[cursor++]);
  return id;
}

int peach_animation::installExpressionProgram(const std::vector<peach_kernel_ir::Instruction>& code,
                                               const std::vector<double>& pool, double end,
                                               const int32_t* bindings, const double* watchedValues,
                                               bool presentationClock) {
  if (code.size() > 65536 || pool.size() > 65536) return -1;
  peach_kernel_ir::Kernel kernel;
  kernel.code = code;
  kernel.pool = pool;
  if (!peach_kernel_ir::compile(kernel, bindings[3] + 1)) return -1;
  return retainProgram(std::move(kernel), end, bindings, watchedValues, presentationClock);
}

// ints: kernel word count, guard/group/watch/input counts, input slots, guards, output groups,
// scene watches and shared slot versions. doubles: end epoch, kernel words, scene watch values.
extern "C" EMSCRIPTEN_KEEPALIVE int peach_anim_program_create(const int32_t* ints, const double* doubles) {
  peach_kernel_ir::Kernel kernel;
  const size_t words = static_cast<size_t>(ints[0]);
  const int sources = ints[4];
  if (sources < 0 || peach_kernel_ir::read(doubles + 1, words, kernel, sources + 1) != words) return -1;
  return retainProgram(std::move(kernel), doubles[0], ints + 1, doubles + 1 + words);
}

extern "C" void peach_anim_program_drop(int id) {
  if (id < 0 || id >= static_cast<int>(programs.size()) || !programs[id].live) return;
  programs[id] = ExpressionProgram();
  freePrograms.push_back(id);
  gatherStale = true;
}
extern "C" uintptr_t peach_anim_program_values(int id) {
  return reinterpret_cast<uintptr_t>(programs[id].kernel.values.data());
}
// the program's serial while it is live, else 0: a dropped id can come back as
// another transition's program
extern "C" double peach_anim_program_serial(int id) {
  return id >= 0 && id < static_cast<int>(programs.size()) && programs[id].live
             ? programs[id].serial
             : 0;
}
extern "C" uintptr_t peach_anim_program_info(int id) {
  return reinterpret_cast<uintptr_t>(programs[id].info.data());
}
// check every shape and endpoint before any presentation lane moves. the
// normal javascript frame owns a changed template and completion fences.
extern "C" void peach_anim_program_time(double animationMs) {
  programTime = animationMs;
}
int peach_animation::checkPresentationPrograms(double transitionMs, double presentationMs) {
  programTime = transitionMs;
  for (const ExpressionProgram& program : programs)
    if (program.live && (program.presentationClock ? presentationMs : transitionMs) >= program.endEpoch) return 1;
  samplePrograms(transitionMs, presentationMs);
  for (const ExpressionProgram& program : programs) {
    if (!program.live) continue;
    if (!program.coherent) return 3;
    for (const ProgramSceneWatch& watch : program.sceneWatches) {
      const int ib = watch.slot * kI32Stride;
      if (!scene_integers || scene_integers[ib + kTag] != watch.tag || scene_integers[ib + kParent] != watch.parent) return 2;
      const double* geometry = scene_doubles + watch.slot * kF64Stride;
      for (int lane = 0; lane < 6; lane++)
        if (geometry[lane] != watch.values[lane]) return 2;
    }
    for (size_t at = 0; at < program.guards.size(); at += 2)
      if ((program.kernel.values[program.guards[at]] != 0) != (program.guards[at + 1] != 0)) return 2;
  }
  return 0;
}

extern "C" int peach_anim_program_check(double epochMs) {
  return peach_animation::checkPresentationPrograms(epochMs, epochMs);
}

// one frame at epochMs. returns the output block (layout above). a model step
// samples a layer's end ahead of the frame, so it leaves the drives' clocks alone
uintptr_t peach_animation::stepPresentationAnimations(double epochMs, int stepDrives, double presentationMs) {
  samplePrograms(programTime, presentationMs);
  finishedDrives.assign(1, 0);
  const int driveCount = stepDrives ? static_cast<int>(drives.size()) : 0;
  for (int id = 0; id < driveCount; id++) {
    DriveSlot& slot = drives[id];
    if (!slot.live || slot.done) continue;
    bool finished;
    if (!slot.stepped) {
      // the root's first step runs at the drive's anchor, then this frame's
      slot.stepped = true;
      slot.last = slot.anchor;
      finished = peach_motion::stepDrive(slot.drive, slot.anchor);
      if (!finished && epochMs > slot.last) {
        slot.last = epochMs;
        finished = peach_motion::stepDrive(slot.drive, epochMs);
      }
    } else {
      // one step per instant: a repeated instant would read as a stopped decay
      if (epochMs <= slot.last) continue;
      slot.last = epochMs;
      finished = peach_motion::stepDrive(slot.drive, epochMs);
    }
    if (peach_trace::on(peach_trace::kDrive)) {
      peach_trace::Record& record = peach_trace::push(peach_trace::kDrive, peach_trace::kDriveStep);
      record.i[0] = id;
      record.i[1] = static_cast<int32_t>(slot.serial);
      record.i[2] = static_cast<int32_t>(slot.drive.values.size());
      record.i[3] = finished ? 1 : 0;
      record.d[0] = slot.last;
      record.d[1] = slot.drive.values.empty() ? NAN : slot.drive.values[0];
    }
    if (!finished) continue;
    slot.done = true;
    finishedDrives[0] += 1;
    finishedDrives.push_back(id);
    finishedDrives.push_back(static_cast<double>(slot.drive.values.size()));
    finishedDrives.insert(finishedDrives.end(), slot.drive.values.begin(),
                          slot.drive.values.end());
  }
  outputRecords.clear();
  for (std::vector<StepDamage>& level : damage) level.assign(level.size(), StepDamage{});
  layoutSurfaces.assign(layoutSurfaces.size(), 0);
  int applies = 0;
  const int size = static_cast<int>(entries.size());
  for (int id = 0; id < size; id++) {
    Entry& entry = entries[id];
    if (!entry.live) continue;
    // disposal clears the tag/ownership flag before slot reuse. never let an
    // old entry write a new node, even when its JS release arrives later.
    if (entry.lanes && !ownsSlot(entry)) {
      releaseSlot(entry);
      entry.slot = -1;
    }
    if (skips[id] == kSkip) continue;
    if (entry.staged) {
      entry.staged = false;
      for (size_t at = 0; at < entry.externalIndexes.size(); at++)
        entry.values[entry.externalIndexes[at]] = entry.stagedValues[at];
    }
    const int count = static_cast<int>(entry.graphs.size());
    bool settled = count > 0;
    for (int n = 0; n < count; n++) {
      Graph& graph = entry.graphs[n];
      if (graph.kind == kExternal) {
        settled = false;
        continue;
      }
      double sample;
      if (graph.kind == kProgramValue) {
        const ExpressionProgram* program = liveProgram(static_cast<int>(graph.params[0]), graph.serials[0]);
        if (!program || !program->hasLast) { settled = false; continue; }
        sample = program->kernel.values[static_cast<int>(graph.params[1])];
        settled = false;
      } else if (graph.kind == kDriveValue) {
        const DriveSlot* slot = liveDrive(static_cast<int>(graph.params[0]), graph.serials[0]);
        if (!slot) continue;
        sample = slot->drive.values[static_cast<int>(graph.params[1])];
        if (!slot->done) settled = false;
      } else if (graph.kind == kDriveColor) {
        double channels[4];
        bool held = false;
        for (int c = 0; c < 4; c++) {
          const int id = static_cast<int>(graph.params[2 * c]);
          if (id < 0) {
            channels[c] = graph.params[2 * c + 1];
            continue;
          }
          const DriveSlot* slot = liveDrive(id, graph.serials[c]);
          if (!slot) {
            held = true;
            continue;
          }
          channels[c] = slot->drive.values[static_cast<int>(graph.params[2 * c + 1])];
          if (!slot->done) settled = false;
        }
        if (held) continue;
        sample = peach_motion::packColor(channels[0], channels[1], channels[2], channels[3]);
      } else if (graph.kind == kScrollLink) {
        const int lane = graph.params[1] == 0 ? kScrollX : kScrollY;
        sample = scene_doubles[static_cast<int>(graph.params[0]) * kF64Stride + lane];
        settled = false;
      } else {
        bool leafSettled = false;
        sample = peach_motion::sampleLeaf(graph.kind, graph.params, epochMs, &leafSettled);
        if (!leafSettled) settled = false;
      }
      if (graph.kernel.code.empty()) {
        entry.values[n] = sample;
      } else {
        const double inputs[2] = {epochMs, sample};
        peach_kernel_ir::run(graph.kernel, inputs, &settled);
        entry.values[n] = graph.kernel.values.back();
        if (peach_trace::on(peach_trace::kKernel)) {
          peach_trace::Record& record = peach_trace::push(peach_trace::kKernel, peach_trace::kGraphRun);
          record.i[0] = id;
          record.i[1] = n;
          record.i[2] = graph.kind;
          record.i[3] = entry.slot;
          record.i[4] = static_cast<int32_t>(graph.kernel.code.size());
          record.d[0] = sample;
          record.d[1] = entry.values[n];
        }
      }
    }
    if (profileDrives) {
      const auto profile = profileDriveBindings.find(id);
      if (profile != profileDriveBindings.end()) profile->second->sample(entry.values);
    }
    bool moved = !entry.hasLast;
    for (int n = 0; !moved && n < count; n++) {
      if (entry.values[n] != entry.last[n]) moved = true;
    }
    int flags = 0;
    bool writes = false;
    if (skips[id] == kForce) {
      flags = kObject;
    } else if (entry.lanes && settled) {
      flags = kObject | kSettled;
      writes = moved;
    } else if (!moved) {
      continue;
    } else if (!entry.lanes) {
      flags = kObject;
    } else if (!entry.writer->layoutStyle.empty() &&
               !peach_layout::holdsAnimatedStyle(entry.slot, entry.tag)) {
      // a yoga style lane on a node yoga holds no record for: javascript lays
      // it out from the values the object path applies
      flags = kObject;
    } else {
      for (int32_t index : entry.writer->objectIndexes) {
        if (entry.values[index] != entry.last[index]) flags = kObject;
      }
      // a fill whose class moves restamps on the object path, which applies
      // it as a value when it has no lane class
      if (entry.writer->fillIndex >= 0 &&
          entry.values[entry.writer->fillIndex] != entry.last[entry.writer->fillIndex]) {
        const int fillClass = fillClassOf(entry);
        if (fillClass != entry.fillClass || fillClass == kFillNone) flags = kObject;
      }
      writes = flags == 0;
    }
    // the object path applies these values, so the class they hold is the
    // one the style holds after it
    if ((flags & kObject) && entry.writer && entry.writer->fillIndex >= 0) entry.fillClass = fillClassOf(entry);
    if (writes) {
      const Damage before = laneDamage(entry);
      const bool layoutWasTerminal = (entry.geometryFlags & 32) != 0 &&
          terminalLayoutFrame(scene_doubles + entry.slot * kF64Stride);
      if (writeLanes(entry)) {
        // the layout pass damages the nodes the new size moves
        if (static_cast<int>(layoutSurfaces.size()) <= entry.surface)
          layoutSurfaces.resize(entry.surface + 1, 0);
        layoutSurfaces[entry.surface] = 1;
      }
      // shared-slot geometry can finish without its external values settling.
      // the object path retires the layout presentation at that endpoint.
      if ((entry.geometryFlags & 32) != 0 && !layoutWasTerminal &&
          terminalLayoutFrame(scene_doubles + entry.slot * kF64Stride))
        flags |= kObject;
      const Damage moved = peach_damage::join(before, laneDamage(entry));
      if (!moved.none) {
        std::vector<StepDamage>& phase = damage[std::clamp(
            peach_portal_over_app_of(entry.slot), 0, peach_damage::kMaxLevels - 1)];
        if (static_cast<int>(phase.size()) <= entry.surface) phase.resize(entry.surface + 1);
        const peach_damage::Rect rect =
            peach_damage::box(moved.left, moved.top, moved.right, moved.bottom);
        if (moved.full || !peach_damage::isFinite(rect)) phase[entry.surface].full = true;
        else peach_damage::addBox(phase[entry.surface].boxes, rect);
      }
      applies++;
    }
    if (flags != 0) {
      outputRecords.push_back(id);
      outputRecords.push_back(flags);
    }
    if (peach_trace::on(peach_trace::kDrive)) {
      peach_trace::Record& record = peach_trace::push(peach_trace::kDrive, peach_trace::kEntry);
      record.i[0] = id;
      record.i[1] = entry.slot;
      record.i[2] = entry.surface;
      record.i[3] = flags;
      record.i[4] = writes ? 1 : 0;
      record.i[5] = settled ? 1 : 0;
      record.i[6] = count;
      record.d[0] = count > 0 ? entry.values[0] : NAN;
      record.d[1] = count > 1 ? entry.values[1] : NAN;
    }
    entry.last = entry.values;
    entry.hasLast = true;
  }
  output.clear();
  output.push_back(static_cast<double>(outputRecords.size() / 2));
  output.push_back(0);
  output.push_back(applies);
  output.push_back(0);
  output.insert(output.end(), outputRecords.begin(), outputRecords.end());
  for (int over = 0; over < peach_damage::kMaxLevels; over++) {
    const std::vector<StepDamage>& phase = damage[over];
    for (size_t surface = 0; surface < phase.size(); surface++) {
      const StepDamage& at = phase[surface];
      if (at.full) {
        output[1] += 1;
        output.insert(output.end(), {static_cast<double>(surface), 1, 0, 0, 0, 0, 0});
        continue;
      }
      for (const peach_damage::Rect& rect : at.boxes) {
        output[1] += 1;
        output.insert(output.end(), {static_cast<double>(surface), 0, rect.left, rect.top,
                                     rect.right, rect.bottom, static_cast<double>(over)});
      }
    }
  }
  for (size_t surface = 0; surface < layoutSurfaces.size(); surface++) {
    if (!layoutSurfaces[surface]) continue;
    output[3] += 1;
    output.push_back(static_cast<double>(surface));
  }
  return reinterpret_cast<uintptr_t>(output.data());
}

extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_anim_step(double epochMs, int stepDrives) {
  return peach_animation::stepPresentationAnimations(epochMs, stepDrives, programTime);
}
