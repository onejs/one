#ifndef PEACH_GUEST
#include "compositor_recording.h"
#include "../animation/animation_clock.h"
#include "../core/value_codec.h"
#include "../core/hot_ops.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
double* peach_host_ledger();
}

namespace {

using peach::services::Value;
namespace hot = peach::shell::hot;

constexpr size_t kMaxTimingSamples = 600;
constexpr size_t kMaxSchedulerEvents = kMaxTimingSamples * 4;
using peach_composite::kFrameProductionBudgetMs;
constexpr size_t kWorldRealizeReportedPasses = 8;
constexpr size_t kDefaultScrollTraceLimit = 4000;
constexpr int kTailScrollSlotRead = 83;

inline double round2(double n) { return std::round(n * 100.0) / 100.0; }
inline double round3(double n) { return std::round(n * 1000.0) / 1000.0; }

template <typename T>
void boundedPush(std::vector<T>& vec, T value, size_t limit = kMaxTimingSamples) {
  vec.push_back(std::move(value));
  if (vec.size() > limit) {
    vec.erase(vec.begin(),
              vec.begin() + static_cast<std::ptrdiff_t>(vec.size() - limit));
  }
}

struct TimingSummary {
  size_t count = 0;
  double avg = 0.0;
  double p50 = 0.0;
  double p95 = 0.0;
  double max = 0.0;
};

TimingSummary computeTimingSummary(const std::vector<double>& values) {
  TimingSummary out;
  const size_t count = values.size();
  if (count == 0) return out;
  std::vector<double> sorted = values;
  double sum = 0.0;
  for (double v : sorted) sum += v;
  if (count > 1) {
    std::qsort(sorted.data(), count, sizeof(double), [](const void* a, const void* b) {
      const double left = *static_cast<const double*>(a);
      const double right = *static_cast<const double*>(b);
      if (std::isnan(left)) return std::isnan(right) ? 0 : 1;
      if (std::isnan(right)) return -1;
      return left < right ? -1 : (left > right ? 1 : 0);
    });
  }
  out.count = count;
  out.avg = sum / static_cast<double>(count);
  out.p50 = sorted[count / 2];
  out.p95 = sorted[std::min(count - 1, static_cast<size_t>(static_cast<double>(count) * 0.95))];
  out.max = sorted.back();
  return out;
}

Value timingToValue(const TimingSummary& t) {
  auto o = Value::object();
  o.set("count", static_cast<double>(t.count));
  o.set("avg", t.avg);
  o.set("p50", t.p50);
  o.set("p95", t.p95);
  o.set("max", t.max);
  return o;
}

const char* frameSourceStr(int src) {
  if (src == 1) return "timer";
  if (src == 2) return "demand";
  return "display";
}

// ===========================================================================
// 1. WorldRealizeLog
// ===========================================================================

struct WorldRealizeState {
  uint64_t passes = 0;
  double msTotal = 0.0;
  std::vector<Value> passLog;
};

WorldRealizeState& worldLog() {
  static WorldRealizeState s;
  return s;
}

// ===========================================================================
// 2. CompositorTraceRecorder
// ===========================================================================

struct PendingScrollSample {
  std::string surfaceId;
  double generation = 0;
  double nodeId = 0;
  double x = 0;
  double y = 0;
  Value slotX = Value::null();
  Value slotY = Value::null();
  Value slotSampleTime = Value::null();
  Value appliedSampleTime = Value::null();
  bool drag = false;
  double paint = 0;
};

struct PendingTraceFrame {
  double generation = 0;
  double surfaceEpoch = 0;
  double textureEpoch = 0;
  double lastPresentedToken = -1;
  std::vector<PendingScrollSample> scroll;
  Value layout = Value::null();
};

struct PendingPressTrace {
  std::string inputSurfaceId;
  double pointerT = 0;
  bool hasBaseline = false;
  std::string baselinePress;
  Value baselineAuthoredPress = Value::null();
  bool hasTargetSurface = false;
  std::string targetSurfaceId;
  bool hasTreeT = false;
  double treeT = 0;
};

struct TraceRecorderState {
  bool enabled = false;
  size_t limit = kDefaultScrollTraceLimit;
  size_t start = 0;
  std::vector<Value> samples;
  uint64_t sequence = 0;
  std::optional<std::string> pressTestID;
  std::optional<std::string> layoutTestID;
  std::optional<PendingPressTrace> pendingPress;
  std::unordered_map<std::string, PendingTraceFrame> pendingFrames;

  void push(Value sample) {
    if (samples.size() < limit) {
      samples.push_back(std::move(sample));
      return;
    }
    samples[start] = std::move(sample);
    start = (start + 1) % limit;
  }

  Value orderedArray() const {
    auto out = Value::array();
    out.items.reserve(samples.size());
    if (start == 0 || samples.empty()) {
      for (const auto& s : samples) out.items.push_back(s);
    } else {
      for (size_t i = start; i < samples.size(); ++i) out.items.push_back(samples[i]);
      for (size_t i = 0; i < start; ++i) out.items.push_back(samples[i]);
    }
    return out;
  }
};

TraceRecorderState& traceState() {
  static TraceRecorderState s;
  return s;
}

// ===========================================================================
// 3. CompositorFrameProfile
// ===========================================================================

struct OpenProfileFrame {
  double intervalMs = 0;
  int frameSource = 0;
  bool hasPrevious = false;
  bool previousEngineDemandAfter = false;
  uint64_t previousCanvaskitFlushes = 0;
  double previousPaints = 0;
  double previousPrewarmPasses = 0;
  bool engineQueuedAtStart = false;
  uint64_t inputMessages = 0;
  double slotEpochDelta = 0;
  bool slotEpochChanged = false;
  double captureBetweenFramesMs = 0;
  std::optional<double> demandObservedAtMs;
  std::optional<int> admissionDepth;
  double prepareMs = 0;
  double layoutMs = 0;
  double paintMs = 0;
  double layersMs = 0;
  double prewarmMs = 0;
  double textureUploadMs = 0;
  double gpuSubmitMs = 0;
  double compositeMs = 0;
  double captureMs = 0;
  uint64_t canvaskitFlushes = 0;
  double canvaskitFlushMs = 0;
  std::optional<double> lastFlushAt;
};

struct NativeFrameObservation {
  uint32_t before;
  uint32_t after;
  bool painted;
  bool idleAnimationTick;
  // peach_frame_app_progress as the frame began, and the retained scroll slot holds in it
  uint32_t appProgress;
  std::array<double, 15> scrollSlotHolds;
  // the vertical offset a retained scroll slot applied in the frame, NaN when none did
  double scrollSlotY;
  // graphite submissions still running on the gpu as the frame began, -1 without graphite
  int gpuOutstanding;
  // the native frame's status (frame.cpp kFrame*), and which early exit of renderFrame handed it
  // back to javascript, 0 for none
  int frameStatus;
  int needsJsAt;
};

struct FramePhaseSample {
  uint64_t sequence = 0;
  double t = 0;
  double frameToken = 0;
  bool nativeFrame = false;
  std::optional<NativeFrameObservation> nativeObservation;
  int frameSource = 0;
  double rafMs = 0;
  double intervalMs = 0;
  double productionMs = 0;
  double productionStartedAtMs = 0;
  double productionEndedAtMs = 0;
  std::optional<double> presentedAtMs;
  std::optional<double> displayTimestampMs;
  std::optional<double> demandObservedAtMs;
  std::optional<int> admissionDepth;
  bool deferred = false;
  double prepareMs = 0;
  double javascriptMs = 0;
  double layoutMs = 0;
  double paintMs = 0;
  double layersMs = 0;
  double prewarmMs = 0;
  double textureUploadMs = 0;
  double gpuSubmitMs = 0;
  double compositeMs = 0;
  double captureMs = 0;
  double captureBetweenFramesMs = 0;
  uint64_t inputMessages = 0;
  double slotEpochDelta = 0;
  double scrollSlotApplies = 0;
  double scrollMessageApplies = 0;
  double appTreeUpdates = 0;
  std::vector<double> scrollDragStartsMs;
  bool slotEpochChanged = false;
  bool engineQueuedAtStart = false;
  bool engineDemandAfter = false;
  bool motionPending = false;
  double paints = 0;
  double presentedSurfaces = 0;
  std::vector<std::string> presentedSurfaceIds;
  // the live views whose picture changed in this present
  std::vector<std::string> viewPictures;
  double settlePaints = 0;
  // device pixels the present could change, and its frame's; 0 when nothing was noted
  double damagedPixels = 0;
  double framePixels = 0;
  Value motionProgress = Value::array();
  double prewarmPasses = 0;
  uint64_t canvaskitFlushes = 0;
  double canvaskitFlushMs = 0;
  std::optional<double> canvaskitSubmissionIntervalMs;
  bool afterCanvaskitFlush = false;
  bool uninterruptedEngineEmpty = false;
};

struct NativeReceiptRecord {
  uint64_t sequence = 0;
  Value receipt;
};

struct SchedulerEvent {
  int kind = 1;  // 1=arm, 2=fire, 3=cancel, 4=demand
  double t = 0;
  uint64_t requestId = 0;
  double plannedFireMs = 0;
  bool coalesced = false;
};

struct DrawnView {
  uint32_t surface;
  std::string view;
  uint64_t revision;
};

struct FrameProfileState {
  bool active = false;
  // views drawn by the surface being painted, then by every surface painted this tick
  std::vector<DrawnView> drawingViews;
  std::vector<DrawnView> paintedViews;
  double settlePaints = 0;
  std::unordered_map<std::string, uint64_t> presentedRevisions;
  bool presentationFrames = false;
  // damage noted since the last present
  double pendingDamagedPixels = 0;
  double pendingFramePixels = 0;
  std::array<double, 9> nativeTickPhases{};

  std::vector<double> intervals;
  std::vector<double> workTimes;
  uint64_t workFrames = 0;
  uint64_t mipPixels = 0;
  double mipBuildMs = 0;
  std::vector<FramePhaseSample> samples;
  std::vector<NativeReceiptRecord> nativeReceipts;
  uint64_t inputMessages = 0;
  uint64_t lastInputMessages = 0;
  std::vector<double> scrollDragStarts;
  double lastDemandEpoch = 0;
  bool hasPrevious = false;
  bool prevEngineDemandAfter = false;
  uint64_t prevCanvaskitFlushes = 0;
  double prevPaints = 0;
  double prevPrewarmPasses = 0;
  std::optional<double> lastCanvaskitFlushAt;
  std::optional<OpenProfileFrame> openFrame;
  double captureBetweenFramesMs = 0;
  uint64_t sequence = 0;
  double lastScrollSlotApplies = 0;
  double lastScrollMessageApplies = 0;
  double lastAppTreeUpdatesApplied = 0;
  uint64_t displayTicks = 0;
  uint64_t timerTicks = 0;
  uint64_t producedDisplayFrames = 0;
  uint64_t producedTimerFrames = 0;
  uint64_t producedDemandFrames = 0;
  uint64_t paintedDisplayFrames = 0;
  uint64_t paintedTimerFrames = 0;
  uint64_t paintedDemandFrames = 0;
  uint64_t flushedDisplayFrames = 0;
  uint64_t flushedTimerFrames = 0;
  uint64_t flushedDemandFrames = 0;
  uint64_t presentedDisplayFrames = 0;
  uint64_t presentedTimerFrames = 0;
  uint64_t presentedDemandFrames = 0;
  bool clockIntervalOpen = false;
  uint64_t paintFramesInClockInterval = 0;
  uint64_t presentationFramesInClockInterval = 0;
  uint64_t multiPaintClockIntervals = 0;
  uint64_t multiPresentationClockIntervals = 0;
  uint64_t productionFramesWithSlotDemand = 0;
  uint64_t coalescedSlotWrites = 0;
  std::vector<SchedulerEvent> schedulerEvents;
  std::unordered_map<double, uint64_t> armedTimers;
  uint64_t nextTimerRequest = 0;
  uint64_t timerArms = 0;
  uint64_t timerFires = 0;
  uint64_t timerCancels = 0;
  uint64_t demandWakes = 0;
  uint64_t coalescedDemandWakes = 0;
  std::optional<double> demandObservedAtMs;
};

FrameProfileState& profileState() {
  static FrameProfileState s;
  return s;
}

// a view's first picture in a recording is its baseline, so a still view counts none
std::vector<std::string> takeViewPictures(FrameProfileState& p,
                                          const std::vector<uint32_t>& presentedSurfaces) {
  std::vector<std::string> changed;
  for (auto& drawn : p.paintedViews) {
    if (std::find(presentedSurfaces.begin(), presentedSurfaces.end(), drawn.surface) ==
        presentedSurfaces.end())
      continue;
    const auto [seen, first] = p.presentedRevisions.try_emplace(drawn.view, drawn.revision);
    if (first || seen->second == drawn.revision) continue;
    seen->second = drawn.revision;
    changed.push_back(std::move(drawn.view));
  }
  p.paintedViews.clear();
  return changed;
}

// overlapping damage counts twice, so the sum stops at the frame
void takeDamage(FrameProfileState& p, FramePhaseSample& sample) {
  sample.framePixels = p.pendingFramePixels;
  sample.damagedPixels = std::min(p.pendingDamagedPixels, p.pendingFramePixels);
  p.pendingDamagedPixels = 0;
  p.pendingFramePixels = 0;
}

Value sampleToValue(const FramePhaseSample& s) {
  auto o = Value::object();
  o.set("sequence", static_cast<double>(s.sequence));
  o.set("t", s.t);
  o.set("frameToken", s.frameToken);
  o.set("nativeFrame", s.nativeFrame);
  o.set("frameSource", frameSourceStr(s.frameSource));
  o.set("rafMs", s.rafMs);
  o.set("intervalMs", s.intervalMs);
  o.set("productionMs", s.productionMs);
  o.set("productionStartedAtMs", s.productionStartedAtMs);
  o.set("productionEndedAtMs", s.productionEndedAtMs);
  if (s.presentedAtMs) o.set("presentedAtMs", *s.presentedAtMs);
  o.set("displayTimestampMs",
        s.displayTimestampMs.has_value() ? Value(*s.displayTimestampMs) : Value::null());
  o.set("demandObservedAtMs",
        s.demandObservedAtMs.has_value() ? Value(*s.demandObservedAtMs) : Value::null());
  o.set("admissionDepth",
        s.admissionDepth.has_value() ? Value(static_cast<double>(*s.admissionDepth)) : Value::null());
  o.set("productionOutcome", s.deferred ? "deferred" : "admitted");
  auto phases = Value::object();
  phases.set("prepareMs", s.prepareMs);
  phases.set("javascriptMs", s.javascriptMs);
  phases.set("layoutMs", s.layoutMs);
  phases.set("paintMs", s.paintMs);
  phases.set("layersMs", s.layersMs);
  phases.set("prewarmMs", s.prewarmMs);
  phases.set("textureUploadMs", s.textureUploadMs);
  phases.set("gpuSubmitMs", s.gpuSubmitMs);
  phases.set("compositeMs", s.compositeMs);
  phases.set("captureMs", s.captureMs);
  o.set("phases", std::move(phases));
  o.set("captureBetweenFramesMs", s.captureBetweenFramesMs);
  o.set("inputMessages", static_cast<double>(s.inputMessages));
  o.set("slotEpochDelta", s.slotEpochDelta);
  o.set("scrollSlotApplies", s.scrollSlotApplies);
  o.set("scrollMessageApplies", s.scrollMessageApplies);
  o.set("appTreeUpdates", s.appTreeUpdates);
  auto drags = Value::array();
  drags.items.reserve(s.scrollDragStartsMs.size());
  for (double d : s.scrollDragStartsMs) drags.items.push_back(d);
  o.set("scrollDragStartsMs", std::move(drags));
  o.set("slotEpochChanged", s.slotEpochChanged);
  o.set("engineQueuedAtStart", s.engineQueuedAtStart);
  o.set("engineDemandAfter", s.engineDemandAfter);
  if (s.nativeObservation) {
    o.set("demandBefore", static_cast<double>(s.nativeObservation->before));
    o.set("demandAfter", static_cast<double>(s.nativeObservation->after));
    o.set("painted", s.nativeObservation->painted);
    if (s.nativeObservation->idleAnimationTick) o.set("idleAnimationTick", true);
    o.set("appProgress", static_cast<double>(s.nativeObservation->appProgress));
    auto holds = Value::array();
    for (double held : s.nativeObservation->scrollSlotHolds) holds.items.push_back(held);
    o.set("scrollSlotHolds", std::move(holds));
    const double slotY = s.nativeObservation->scrollSlotY;
    o.set("scrollSlotY", std::isnan(slotY) ? Value::null() : Value(slotY));
    if (s.nativeObservation->gpuOutstanding >= 0)
      o.set("gpuOutstanding", static_cast<double>(s.nativeObservation->gpuOutstanding));
    o.set("frameStatus", static_cast<double>(s.nativeObservation->frameStatus));
    o.set("needsJsAt", static_cast<double>(s.nativeObservation->needsJsAt));
    auto surfaces = Value::array();
    for (const auto& id : s.presentedSurfaceIds) surfaces.items.emplace_back(id);
    o.set("presentedSurfaceIds", std::move(surfaces));
    if (!s.viewPictures.empty()) {
      auto views = Value::array();
      for (const auto& view : s.viewPictures) views.items.emplace_back(view);
      o.set("viewPictures", std::move(views));
    }
  }
  o.set("motionPending", s.motionPending);
  o.set("paints", s.paints);
  if (s.settlePaints > 0) o.set("settlePaints", s.settlePaints);
  o.set("presentedSurfaces", s.presentedSurfaces);
  if (s.framePixels > 0) {
    o.set("damagedPixels", s.damagedPixels);
    o.set("framePixels", s.framePixels);
  }
  o.set("motionProgress", s.motionProgress);
  o.set("prewarmPasses", s.prewarmPasses);
  o.set("canvaskitFlushes", static_cast<double>(s.canvaskitFlushes));
  o.set("canvaskitFlushMs", s.canvaskitFlushMs);
  o.set("canvaskitSubmissionIntervalMs",
        s.canvaskitSubmissionIntervalMs.has_value() ? Value(*s.canvaskitSubmissionIntervalMs)
                                                    : Value::null());
  o.set("afterCanvaskitFlush", s.afterCanvaskitFlush);
  o.set("uninterruptedEngineEmpty", s.uninterruptedEngineEmpty);
  return o;
}

Value schedulerEventToValue(const SchedulerEvent& ev) {
  auto o = Value::object();
  if (ev.kind == 1) {
    o.set("kind", "arm");
    o.set("t", ev.t);
    o.set("requestId", static_cast<double>(ev.requestId));
    o.set("plannedFireMs", ev.plannedFireMs);
  } else if (ev.kind == 2) {
    o.set("kind", "fire");
    o.set("t", ev.t);
    o.set("requestId", static_cast<double>(ev.requestId));
  } else if (ev.kind == 3) {
    o.set("kind", "cancel");
    o.set("t", ev.t);
    o.set("requestId", static_cast<double>(ev.requestId));
  } else {
    o.set("kind", "demand");
    o.set("t", ev.t);
    o.set("coalesced", ev.coalesced);
  }
  return o;
}

// ===========================================================================
// 4. CanvasKit RenderProfile
// ===========================================================================

constexpr const char* kFlattenRejectNames[6] = {
    "liveChunk",
    "nonDirectDepth",
    "unstableParams",
    "contentUnclean",
    "economics",
    "budget",
};

constexpr const char* kRpNumericKeys[] = {
    "frames",
    "nodeVisits",
    "boundaryRecordMs",
    "blurMs",
    "blurViewMs",
    "glassBackdropMs",
    "glassDrawMs",
    "rasterPromotionMs",
    "rasterBlitMs",
    "textureLayerPromotionMs",
    "textureLayerBlitMs",
    "boundaryRecords",
    "boundaryStaticSvgRejects",
    "boundaryStaticSvgReuses",
    "boundaryReplays",
    "prewarmRecords",
    "prewarmRecordMs",
    "boundaryRecordsInvalidated",
    "boundaryRecordsOrigin",
    "boundaryRecordsFirst",
    "boundaryRecordsScheme",
    "boundaryRecordsFont",
    "paragraphBuilds",
    "paragraphBuildMs",
    "prewarmParagraphBuilds",
    "prewarmParagraphBuildMs",
    "paragraphLayouts",
    "paragraphLayoutMs",
    "boundaryPictureDamageSkips",
    "rasterPromotions",
    "rasterBlits",
    "textureLayerPromotions",
    "textureLayerBlits",
    "textureLayerPromotionFailures",
    "textureLayerBlitFailures",
    "textureLayerReleases",
    "textureLayerRejectRebuild",
    "textureLayerRejectChunks",
    "textureLayerRejectWork",
    "textureLayerRejectBounds",
    "textureLayerRejectPixels",
    "textureLayerRejectBudget",
    "textureLayerWarming",
    "textureLayerDeferred",
    "textureLayerFlattenValidationMs",
    "textureLayerFlattenPromotions",
    "textureLayerFlattenBlits",
    "textureLayerFlattenClosureChunks",
    "textureLayerFlattenReleaseParamChange",
    "textureLayerFlattenReleaseContentChange",
    "textDraws",
    "imageDraws",
    "pathDraws",
    "chunkPictures",
    "chunkLayers",
    "chunkLayerReasonWindowLight",
    "chunkLayerReasonExplicit",
    "chunkLayerReasonAutoRetainedScroll",
    "chunkLayerReasonScrollContainer",
    "chunkLayerReasonPresentation",
    "chunkLayerReasonDrivenTransform",
    "chunkLayerReasonDrivenOpacity",
    "chunkLayerReasonDrivenFrame",
    "chunkLayerReasonAnimatedValue",
    "chunkLayerReasonStaleDriven",
    "chunkLiveExternalPaint",
    "chunkLiveNestedPresentation",
    "chunkLiveBackdrop",
    "chunkLiveTextInput",
    "chunkLiveMetalEffect",
    "chunkLiveSticky",
    "chunkLiveMoving",
    "scrollViewsDrawn",
    "scrollContainersEligible",
    "scrollContainersRetained",
    "saveLayers",
    "maskLayersFolded",
    "rasterRejectRebuild",
    "rasterRejectLinear",
    "rasterRejectAnimated",
    "rasterRejectTransform",
    "rasterRejectOpacity",
    "rasterRejectCacheable",
    "rasterRejectBounds",
    "rasterRejectPixels",
    "rasterRejectBudget",
    "rasterWarming",
    "rasterRejectAlsoBlocked",
    "glassDownsampleActive",
    "glassDownsampleFactor",
    "glassDownsampledDraws",
    "glassBackdropCacheHits",
    "glassBackdropCacheMisses",
    "glassBackdropCacheInvalidations",
    "glassBackdropFreezeHits",
    "glassBackdropFreezeCaptures",
    "glassBackdropMotionBlurs",
    "glassBlurTexels",
};

constexpr const char* kRpSurfaceMapKeys[] = {
    "boundaryRecordsBySurface",
    "prewarmRecordsBySurface",
    "boundaryRecordsInvalidatedBySurface",
    "boundaryRecordsOriginBySurface",
    "boundaryRecordsFirstBySurface",
    "boundaryRecordsSchemeBySurface",
    "boundaryRecordsFontBySurface",
    "textureLayerPromotionsBySurface",
    "textureLayerBlitsBySurface",
    "textureLayerPromotionFailuresBySurface",
    "textureLayerBlitFailuresBySurface",
    "textureLayerReleasesBySurface",
    "textureLayerRejectWorkBySurface",
};

struct SaveLayerSample {
  std::string reason;
  double nodeId = 0;
  std::string nodeType;
  Value testID = Value::null();
  double count = 0;
  Value ancestry = Value::array();
};

struct RenderProfileState {
  bool enabled = false;
  uint64_t profileNumber = 0;
  std::unordered_map<std::string, double> nums;
  std::unordered_map<std::string, std::unordered_map<std::string, double>> surfaceMaps;
  std::unordered_map<std::string, double> nodeVisitsByType;
  std::unordered_map<std::string, double> saveLayerReasons;
  std::array<double, 7> flattenReject{};  // 6 reasons + alsoBlocked
  std::vector<Value> boundaryRecordSamples;
  std::vector<Value> layerChunkSamples;
  std::vector<SaveLayerSample> saveLayerSamples;

  RenderProfileState() { reset(); }

  void reset() {
    nums.clear();
    for (const char* k : kRpNumericKeys) nums[k] = 0.0;
    nums["glassDownsampleFactor"] = 1.0;
    surfaceMaps.clear();
    for (const char* k : kRpSurfaceMapKeys) surfaceMaps[k] = {};
    nodeVisitsByType.clear();
    saveLayerReasons.clear();
    flattenReject.fill(0.0);
    boundaryRecordSamples.clear();
    layerChunkSamples.clear();
    saveLayerSamples.clear();
  }

  double num(const char* k) const {
    auto it = nums.find(k);
    return it != nums.end() ? it->second : 0.0;
  }
};

RenderProfileState& rpState() {
  static RenderProfileState s;
  return s;
}

Value mapToObject(const std::unordered_map<std::string, double>& m) {
  auto o = Value::object();
  for (const auto& [k, v] : m) o.set(k, v);
  return o;
}

Value buildRpSummary() {
  const auto& rp = rpState();
  auto out = Value::object();
  for (const char* k : kRpNumericKeys) {
    out.set(k, rp.num(k));
  }
  for (const char* k : kRpSurfaceMapKeys) {
    auto it = rp.surfaceMaps.find(k);
    out.set(k, it != rp.surfaceMaps.end() ? mapToObject(it->second) : Value::object());
  }
  out.set("nodeVisitsByType", mapToObject(rp.nodeVisitsByType));
  out.set("saveLayerReasons", mapToObject(rp.saveLayerReasons));

  auto bSamples = Value::array();
  bSamples.items = rp.boundaryRecordSamples;
  out.set("boundaryRecordSamples", std::move(bSamples));

  auto lSamples = Value::array();
  lSamples.items = rp.layerChunkSamples;
  out.set("layerChunkSamples", std::move(lSamples));

  auto sSamples = Value::array();
  sSamples.items.reserve(rp.saveLayerSamples.size());
  for (const auto& s : rp.saveLayerSamples) {
    auto row = Value::object();
    row.set("reason", s.reason);
    row.set("nodeId", s.nodeId);
    row.set("nodeType", s.nodeType);
    row.set("testID", s.testID);
    row.set("count", s.count);
    row.set("ancestry", s.ancestry);
    sSamples.items.push_back(std::move(row));
  }
  out.set("saveLayerSamples", std::move(sSamples));

  auto rej = Value::object();
  for (int i = 0; i < 6; ++i) rej.set(kFlattenRejectNames[i], rp.flattenReject[i]);
  rej.set("alsoBlocked", rp.flattenReject[6]);
  out.set("textureLayerFlattenRejectReason", std::move(rej));

  const double* ledger = peach_host_ledger();
  out.set("textureLayerFlattenRetainedBytes", ledger ? ledger[2] : 0.0);

  const double frames = rp.num("frames");
  const double f = frames > 0.0 ? frames : 1.0;
  out.set("nodeVisitsPerFrame", round2(rp.num("nodeVisits") / f));
  out.set("avgBoundaryRecordMs", round3(rp.num("boundaryRecordMs") / f));
  out.set("avgBlurMs", round3(rp.num("blurMs") / f));
  out.set("avgBlurViewMs", round3(rp.num("blurViewMs") / f));
  out.set("avgGlassBackdropMs", round3(rp.num("glassBackdropMs") / f));
  out.set("avgGlassDrawMs", round3(rp.num("glassDrawMs") / f));
  out.set("avgRasterPromotionMs", round3(rp.num("rasterPromotionMs") / f));
  out.set("avgRasterBlitMs", round3(rp.num("rasterBlitMs") / f));
  out.set("avgTextureLayerPromotionMs", round3(rp.num("textureLayerPromotionMs") / f));
  out.set("avgTextureLayerBlitMs", round3(rp.num("textureLayerBlitMs") / f));
  out.set("recordsPerFrame", round2(rp.num("boundaryRecords") / f));
  out.set("avgPrewarmRecordMs", round3(rp.num("prewarmRecordMs") / f));
  out.set("replaysPerFrame", round2(rp.num("boundaryReplays") / f));
  out.set("pictureDamageSkipsPerFrame", round2(rp.num("boundaryPictureDamageSkips") / f));
  out.set("rasterPromotionsPerFrame", round2(rp.num("rasterPromotions") / f));
  out.set("rasterBlitsPerFrame", round2(rp.num("rasterBlits") / f));
  out.set("textureLayerPromotionsPerFrame", round2(rp.num("textureLayerPromotions") / f));
  out.set("textureLayerBlitsPerFrame", round2(rp.num("textureLayerBlits") / f));
  out.set("textDrawsPerFrame", round2(rp.num("textDraws") / f));
  out.set("imageDrawsPerFrame", round2(rp.num("imageDraws") / f));
  out.set("pathDrawsPerFrame", round2(rp.num("pathDraws") / f));
  out.set("scrollViewsDrawnPerFrame", round2(rp.num("scrollViewsDrawn") / f));
  out.set("scrollContainersRetainedPerFrame", round2(rp.num("scrollContainersRetained") / f));
  out.set("saveLayersPerFrame", round2(rp.num("saveLayers") / f));

  const double hits = rp.num("glassBackdropCacheHits");
  const double misses = rp.num("glassBackdropCacheMisses");
  out.set("glassBackdropCacheHitRate",
          (hits + misses) > 0.0 ? round3(hits / (hits + misses)) : 0.0);
  return out;
}

}  // namespace

void peach::composite::recordMipBuild(uint64_t pixels, double ms) {
  auto& p = profileState();
  p.mipPixels += pixels;
  p.mipBuildMs += ms;
}

void peach::composite::recordScrollObservation(peach::services::Value sample) {
  auto& trace = traceState();
  sample.set("seq", double(trace.sequence++));
  trace.push(std::move(sample));
}

extern "C" {

// ===========================================================================
// WorldRealizeLog exports
// ===========================================================================

EMSCRIPTEN_KEEPALIVE void peach_rec_world_note_pass() {
  ++worldLog().passes;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_world_note_realized(double realizeMs,
                                                        const uint8_t* entryPayload) {
  auto& w = worldLog();
  w.msTotal += realizeMs;
  w.passLog.push_back(peach::value::decode(entryPayload));
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rec_world_summary(int enabled) {
  const auto& w = worldLog();
  auto out = Value::object();
  out.set("enabled", enabled != 0);
  out.set("passes", static_cast<double>(w.passes));
  out.set("realizeMs", round2(w.msTotal));
  auto log = Value::array();
  const size_t start = w.passLog.size() > kWorldRealizeReportedPasses
                           ? w.passLog.size() - kWorldRealizeReportedPasses
                           : 0;
  for (size_t i = start; i < w.passLog.size(); ++i) {
    log.items.push_back(w.passLog[i]);
  }
  out.set("passLog", std::move(log));
  return peach::value::result(out);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_world_reset() {
  auto& w = worldLog();
  w.passes = 0;
  w.msTotal = 0.0;
  w.passLog.clear();
}

// ===========================================================================
// CompositorTraceRecorder exports
// ===========================================================================

EMSCRIPTEN_KEEPALIVE int peach_rec_trace_enabled() {
  return traceState().enabled ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rec_trace_press_test_id() {
  const auto& t = traceState();
  return peach::value::result(t.pressTestID.has_value() ? Value(*t.pressTestID) : Value::null());
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rec_trace_layout_test_id() {
  const auto& t = traceState();
  return peach::value::result(t.layoutTestID.has_value() ? Value(*t.layoutTestID) : Value::null());
}

EMSCRIPTEN_KEEPALIVE void peach_rec_trace_start(double limit, const uint8_t* optionsPayload) {
  auto& t = traceState();
  if (std::isfinite(limit)) {
    const double floored = std::floor(limit);
    t.limit = floored >= 1.0 ? static_cast<size_t>(floored) : 1;
  } else {
    t.limit = kDefaultScrollTraceLimit;
  }
  t.samples.clear();
  t.start = 0;
  t.sequence = 0;
  t.pressTestID.reset();
  t.layoutTestID.reset();
  if (optionsPayload) {
    const Value opts = peach::value::decode(optionsPayload);
    const auto& press = opts["pressTestID"];
    if (press.kind == PEACH_SERVICE_TEXT) t.pressTestID = press.text;
    const auto& layout = opts["layoutTestID"];
    if (layout.kind == PEACH_SERVICE_TEXT) t.layoutTestID = layout.text;
  }
  t.pendingPress.reset();
  t.pendingFrames.clear();
  t.enabled = true;
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rec_trace_stop() {
  auto& t = traceState();
  t.enabled = false;
  t.pressTestID.reset();
  t.layoutTestID.reset();
  t.pendingPress.reset();
  t.pendingFrames.clear();
  Value out = t.orderedArray();
  t.samples.clear();
  t.start = 0;
  return peach::value::result(out);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_trace_push(const uint8_t* samplePayload) {
  traceState().push(peach::value::decode(samplePayload));
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rec_trace_read_scroll() {
  const auto& t = traceState();
  const Value all = t.orderedArray();
  auto out = Value::array();
  for (const auto& s : all.items) {
    if (s.kind == PEACH_SERVICE_OBJECT && !s.has("kind")) {
      out.items.push_back(s);
    }
  }
  return peach::value::result(out);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_trace_note_paint(const uint8_t* payload) {
  auto& t = traceState();
  if (!t.enabled) return;
  const Value v = peach::value::decode(payload);
  const std::string surfaceId = v["surfaceId"].text;
  const double generation = v["generation"].number;
  const double paints = v["paints"].number;
  const double surfaceEpoch = v["surfaceEpoch"].number;
  const double textureEpoch = v["textureEpoch"].number;

  PendingTraceFrame frame;
  frame.generation = generation;
  frame.surfaceEpoch = surfaceEpoch;
  frame.textureEpoch = textureEpoch;
  frame.lastPresentedToken = -1;
  frame.layout = v["layout"];

  const auto& nodes = v["scrollNodes"];
  if (nodes.kind == PEACH_SERVICE_ARRAY) {
    for (const auto& entry : nodes.items) {
      if (entry["generation"].number != generation) continue;
      const double dragHandle = entry["dragHandle"].number;
      hot::run(hot::kTailRecords, kTailScrollSlotRead, dragHandle, 0.0, 0.0);
      const double* buf = hot::buffer();
      const double x = buf[0];
      const double y = buf[1];
      const bool drag = buf[3] != 0.0;
      if (!std::isfinite(x) || !std::isfinite(y)) continue;

      Value applied = Value::null();
      if (dragHandle != 0.0) {
        const double presented =
            hot::run(hot::kScrollDragSample, dragHandle, 0.0, 0.0, -2.0);
        if (!std::isnan(presented)) applied = Value(presented);
      }

      PendingScrollSample s;
      s.surfaceId = surfaceId;
      s.generation = generation;
      s.nodeId = entry["nodeId"].number;
      s.x = x;
      s.y = y;
      s.slotX = entry["slotX"];
      s.slotY = entry["slotY"];
      s.slotSampleTime = entry["slotSampleTime"];
      s.appliedSampleTime = std::move(applied);
      s.drag = drag;
      s.paint = paints + 1.0;
      frame.scroll.push_back(std::move(s));
    }
  }
  t.pendingFrames.insert_or_assign(surfaceId, std::move(frame));
}

EMSCRIPTEN_KEEPALIVE int peach_rec_trace_has_scroll_backing(const uint8_t* stampPayload) {
  const auto& t = traceState();
  if (!t.enabled) return 0;
  const Value v = peach::value::decode(stampPayload);
  const auto it = t.pendingFrames.find(v["surfaceId"].text);
  if (it == t.pendingFrames.end()) return 0;
  const auto& p = it->second;
  return (!p.scroll.empty() && p.generation == v["generation"].number &&
          p.surfaceEpoch == v["surfaceEpoch"].number &&
          p.textureEpoch == v["textureEpoch"].number)
             ? 1
             : 0;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_trace_note_presentation(const uint8_t* payload) {
  auto& t = traceState();
  if (!t.enabled) return;
  const Value v = peach::value::decode(payload);
  const std::string surfaceId = v["surfaceId"].text;
  const double generation = v["generation"].number;
  const double surfaceEpoch = v["surfaceEpoch"].number;
  const double textureEpoch = v["textureEpoch"].number;
  const double frameToken = v["frameToken"].number;
  const double presentedAtEpochMs = v["presentedAtEpochMs"].number;

  auto it = t.pendingFrames.find(surfaceId);
  if (it == t.pendingFrames.end()) return;
  auto& pending = it->second;
  if (pending.generation != generation || pending.surfaceEpoch != surfaceEpoch ||
      pending.textureEpoch != textureEpoch || frameToken <= pending.lastPresentedToken) {
    return;
  }

  if (pending.layout.kind == PEACH_SERVICE_OBJECT) {
    Value layoutSample = pending.layout;
    layoutSample.set("t", presentedAtEpochMs);
    layoutSample.set("frameToken", frameToken);
    t.push(std::move(layoutSample));
  }

  pending.lastPresentedToken = frameToken;
  const uint64_t seq = t.sequence++;
  const auto& nodes = v["scrollNodes"];

  for (const auto& sample : pending.scroll) {
    double dragHandle = 0.0;
    if (nodes.kind == PEACH_SERVICE_ARRAY) {
      for (const auto& node : nodes.items) {
        if (node["nodeId"].number == sample.nodeId &&
            node["generation"].number == sample.generation) {
          dragHandle = node["dragHandle"].number;
          break;
        }
      }
    }
    hot::run(hot::kTailRecords, kTailScrollSlotRead, dragHandle, 0.0, 0.0);
    const bool momentum = hot::buffer()[4] != 0.0;

    auto out = Value::object();
    out.set("t", presentedAtEpochMs);
    out.set("seq", static_cast<double>(seq));
    out.set("surfaceId", sample.surfaceId);
    out.set("generation", sample.generation);
    out.set("surfaceEpoch", surfaceEpoch);
    out.set("textureEpoch", textureEpoch);
    out.set("frameToken", frameToken);
    out.set("nodeId", sample.nodeId);
    out.set("x", sample.x);
    out.set("y", sample.y);
    out.set("slotX", sample.slotX);
    out.set("slotY", sample.slotY);
    out.set("slotSampleTime", sample.slotSampleTime);
    out.set("appliedSampleTime", sample.appliedSampleTime);
    out.set("drag", sample.drag);
    out.set("momentum", momentum);
    out.set("paint", sample.paint);
    t.push(std::move(out));
  }
}

EMSCRIPTEN_KEEPALIVE void peach_rec_trace_arm_press(const uint8_t* payload) {
  auto& t = traceState();
  const Value v = peach::value::decode(payload);
  PendingPressTrace p;
  p.inputSurfaceId = v["inputSurfaceId"].text;
  p.pointerT = v["pointerT"].number;
  const auto& baseline = v["baseline"];
  if (baseline.kind == PEACH_SERVICE_OBJECT) {
    p.hasBaseline = true;
    p.baselinePress = baseline["press"].text;
    p.baselineAuthoredPress = baseline["authoredPress"];
  }
  const auto& target = v["targetSurfaceId"];
  if (target.kind == PEACH_SERVICE_TEXT) {
    p.hasTargetSurface = true;
    p.targetSurfaceId = target.text;
  }
  const auto& treeT = v["treeT"];
  if (treeT.kind == PEACH_SERVICE_NUMBER) {
    p.hasTreeT = true;
    p.treeT = treeT.number;
  }
  t.pendingPress = std::move(p);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_trace_mark_tree_arrival(const uint8_t* payload) {
  auto& t = traceState();
  if (!t.pendingPress.has_value() || t.pendingPress->hasTreeT || !t.pressTestID.has_value()) {
    return;
  }
  const Value v = peach::value::decode(payload);
  const auto& style = v["style"];
  if (style.kind != PEACH_SERVICE_OBJECT) return;
  const auto& press = style["press"];
  const auto& authored = style["authoredPress"];
  if (t.pendingPress->hasBaseline && authored.same(t.pendingPress->baselineAuthoredPress) &&
      press.kind == PEACH_SERVICE_TEXT && press.text == t.pendingPress->baselinePress) {
    return;
  }
  t.pendingPress->hasTargetSurface = true;
  t.pendingPress->targetSurfaceId = v["surfaceId"].text;
  t.pendingPress->hasTreeT = true;
  t.pendingPress->treeT = v["nowEpochMs"].number;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_trace_mark_paint(const uint8_t* payload) {
  auto& t = traceState();
  if (!t.pendingPress.has_value() || !t.pendingPress->hasTargetSurface ||
      !t.pendingPress->hasTreeT || !t.pressTestID.has_value()) {
    return;
  }
  const Value v = peach::value::decode(payload);
  const std::string surfaceId = v["surfaceId"].text;
  if (t.pendingPress->targetSurfaceId != surfaceId) return;
  const auto& style = v["style"];
  if (style.kind != PEACH_SERVICE_OBJECT) return;
  const auto& press = style["press"];
  if (press.kind != PEACH_SERVICE_TEXT || press.text.empty()) return;
  if (t.pendingPress->hasBaseline && press.text == t.pendingPress->baselinePress) return;

  auto out = Value::object();
  out.set("kind", "press");
  out.set("inputSurfaceId", t.pendingPress->inputSurfaceId);
  out.set("surfaceId", surfaceId);
  out.set("targetWasMounted", t.pendingPress->hasBaseline);
  out.set("pointerT", t.pendingPress->pointerT);
  out.set("treeT", t.pendingPress->treeT);
  out.set("paintT", v["nowEpochMs"].number);
  t.push(std::move(out));
  t.pendingPress.reset();
}

// ===========================================================================
// CompositorFrameProfile exports
// ===========================================================================

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_set_flags(int active, int presentationFrames) {
  auto& p = profileState();
  if (active >= 0) p.active = active != 0;
  if (presentationFrames >= 0) p.presentationFrames = presentationFrames != 0;
}

EMSCRIPTEN_KEEPALIVE int peach_rec_profile_get_flags() {
  const auto& p = profileState();
  return (p.active ? 1 : 0) | (p.presentationFrames ? 2 : 0);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_damage(double damagedPixels, double framePixels) {
  auto& p = profileState();
  if (!p.active) return;
  p.pendingDamagedPixels += damagedPixels;
  p.pendingFramePixels = std::max(p.pendingFramePixels, framePixels);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_input() {
  auto& p = profileState();
  if (p.active) ++p.inputMessages;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_scroll_drag_start(double epochMs) {
  auto& p = profileState();
  if (p.active) p.scrollDragStarts.push_back(epochMs);
}

EMSCRIPTEN_KEEPALIVE double peach_rec_profile_note_timer_armed(double handleId, double delayMs,
                                                               double epochNowMs) {
  auto& p = profileState();
  const uint64_t requestId = ++p.nextTimerRequest;
  if (!p.active) return static_cast<double>(requestId);
  p.armedTimers[handleId] = requestId;
  ++p.timerArms;
  SchedulerEvent ev;
  ev.kind = 1;
  ev.t = epochNowMs;
  ev.requestId = requestId;
  ev.plannedFireMs = epochNowMs + delayMs;
  boundedPush(p.schedulerEvents, ev, kMaxSchedulerEvents);
  return static_cast<double>(requestId);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_timer_settled(double handleId, int fired,
                                                               double epochNowMs) {
  auto& p = profileState();
  if (!p.active) return;
  const auto it = p.armedTimers.find(handleId);
  if (it == p.armedTimers.end()) return;
  const uint64_t requestId = it->second;
  p.armedTimers.erase(it);
  if (fired) ++p.timerFires;
  else ++p.timerCancels;
  SchedulerEvent ev;
  ev.kind = fired ? 2 : 3;
  ev.t = epochNowMs;
  ev.requestId = requestId;
  boundedPush(p.schedulerEvents, ev, kMaxSchedulerEvents);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_demand_wake(int coalesced, double epochNowMs) {
  auto& p = profileState();
  if (!p.active) return;
  ++p.demandWakes;
  if (coalesced) ++p.coalescedDemandWakes;
  if (!p.demandObservedAtMs.has_value()) p.demandObservedAtMs = epochNowMs;
  SchedulerEvent ev;
  ev.kind = 4;
  ev.t = epochNowMs;
  ev.coalesced = coalesced != 0;
  boundedPush(p.schedulerEvents, ev, kMaxSchedulerEvents);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_admission(int depth) {
  auto& p = profileState();
  if (p.openFrame.has_value()) p.openFrame->admissionDepth = depth;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_interval(double intervalMs) {
  boundedPush(profileState().intervals, intervalMs);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_work_time(double workMs) {
  auto& p = profileState();
  ++p.workFrames;
  boundedPush(p.workTimes, workMs);
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_clock_tick(int source) {
  auto& p = profileState();
  if (!p.active) return;
  if (source == 0) ++p.displayTicks;
  else ++p.timerTicks;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_produced_frame(int source) {
  auto& p = profileState();
  if (!p.active) return;
  if (source == 0) ++p.producedDisplayFrames;
  else if (source == 1) ++p.producedTimerFrames;
  else ++p.producedDemandFrames;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_phase(int phase, double durationMs) {
  auto& p = profileState();
  if (durationMs <= 0.0 || phase < 0 || phase >= 9) return;
  if (!p.openFrame.has_value()) {
    if (p.active) p.nativeTickPhases[static_cast<size_t>(phase)] += durationMs;
    return;
  }
  auto& f = *p.openFrame;
  switch (phase) {
    case 0: f.prepareMs += durationMs; break;
    case 1: f.layoutMs += durationMs; break;
    case 2: f.paintMs += durationMs; break;
    case 3: f.layersMs += durationMs; break;
    case 4: f.prewarmMs += durationMs; break;
    case 5: f.textureUploadMs += durationMs; break;
    case 6: f.gpuSubmitMs += durationMs; break;
    case 7: f.compositeMs += durationMs; break;
    case 8: f.captureMs += durationMs; break;
  }
}

void peach_rec_profile_begin_native_tick() {
  auto& p = profileState();
  if (p.active) p.nativeTickPhases.fill(0.0);
}

double peach_rec_profile_phase_begin() {
  if (!profileState().active) return -1.0;
#ifdef __EMSCRIPTEN__
  return emscripten_get_now();
#else
  return 0.0;
#endif
}

void peach_rec_profile_phase_end(int phase, double startMs) {
  if (startMs < 0.0) return;
#ifdef __EMSCRIPTEN__
  peach_rec_profile_note_phase(phase, emscripten_get_now() - startMs);
#else
  (void)phase;
#endif
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_capture_activity(double durationMs) {
  auto& p = profileState();
  if (!p.active || durationMs <= 0.0) return;
  p.captureBetweenFramesMs += durationMs;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_note_ck_flush(double startedAt, double endedAt) {
  auto& p = profileState();
  if (!p.openFrame.has_value()) return;
  ++p.openFrame->canvaskitFlushes;
  p.openFrame->canvaskitFlushMs += endedAt - startedAt;
  p.openFrame->lastFlushAt = endedAt;
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_open_frame(double intervalMs, int source,
                                                       double demandEpoch,
                                                       int intrinsicDemandBefore) {
  auto& p = profileState();
  OpenProfileFrame open;
  open.intervalMs = intervalMs;
  open.frameSource = source;
  open.hasPrevious = p.hasPrevious;
  open.previousEngineDemandAfter = p.prevEngineDemandAfter;
  open.previousCanvaskitFlushes = p.prevCanvaskitFlushes;
  open.previousPaints = p.prevPaints;
  open.previousPrewarmPasses = p.prevPrewarmPasses;

  const uint64_t inputDelta = p.inputMessages - p.lastInputMessages;
  const double epochDelta = demandEpoch - p.lastDemandEpoch;
  open.engineQueuedAtStart = (intrinsicDemandBefore != 0) ||
                             (p.hasPrevious && p.prevEngineDemandAfter) || inputDelta > 0 ||
                             epochDelta != 0.0;
  open.inputMessages = inputDelta;
  open.slotEpochDelta = epochDelta;
  open.slotEpochChanged = epochDelta != 0.0;
  open.captureBetweenFramesMs = p.captureBetweenFramesMs;
  open.demandObservedAtMs = p.demandObservedAtMs;

  p.lastInputMessages = p.inputMessages;
  p.lastDemandEpoch = demandEpoch;
  p.captureBetweenFramesMs = 0.0;
  p.demandObservedAtMs.reset();
  p.openFrame = std::move(open);
}

EMSCRIPTEN_KEEPALIVE double peach_rec_profile_close_frame(const uint8_t* closedPayload) {
  auto& p = profileState();
  const Value c = peach::value::decode(closedPayload);
  const OpenProfileFrame open = p.openFrame.value_or(OpenProfileFrame{});
  p.openFrame.reset();

  const double curScrollSlotApplies = c["scrollSlotApplies"].number;
  const double curScrollMessageApplies = c["scrollMessageApplies"].number;
  const double curAppTreeUpdates = c["appTreeUpdatesApplied"].number;
  const double scrollSlotApplies = curScrollSlotApplies - p.lastScrollSlotApplies;
  const double scrollMessageApplies = curScrollMessageApplies - p.lastScrollMessageApplies;
  const double appTreeUpdates = curAppTreeUpdates - p.lastAppTreeUpdatesApplied;

  const double paints = c["paints"].number;
  const double presentedSurfaces = c["presentedSurfaces"].number;
  const bool painted = paints > 0.0;
  const bool flushed = open.canvaskitFlushes > 0;
  const bool presented = presentedSurfaces > 0.0;

  if (open.frameSource == 0) {
    if (painted) ++p.paintedDisplayFrames;
    if (flushed) ++p.flushedDisplayFrames;
    if (presented) ++p.presentedDisplayFrames;
  } else if (open.frameSource == 1) {
    if (painted) ++p.paintedTimerFrames;
    if (flushed) ++p.flushedTimerFrames;
    if (presented) ++p.presentedTimerFrames;
  } else {
    if (painted) ++p.paintedDemandFrames;
    if (flushed) ++p.flushedDemandFrames;
    if (presented) ++p.presentedDemandFrames;
  }

  if (open.frameSource == 2) {
    if (p.clockIntervalOpen) {
      if (painted) ++p.paintFramesInClockInterval;
      if (presented) ++p.presentationFramesInClockInterval;
    }
  } else {
    if (p.clockIntervalOpen) {
      if (p.paintFramesInClockInterval > 1) ++p.multiPaintClockIntervals;
      if (p.presentationFramesInClockInterval > 1) ++p.multiPresentationClockIntervals;
    }
    p.clockIntervalOpen = true;
    p.paintFramesInClockInterval = painted ? 1 : 0;
    p.presentationFramesInClockInterval = presented ? 1 : 0;
  }

  if (open.slotEpochChanged) {
    ++p.productionFramesWithSlotDemand;
    if (open.slotEpochDelta > 1.0) {
      p.coalescedSlotWrites += static_cast<uint64_t>(open.slotEpochDelta - 1.0);
    }
  }
  p.lastScrollSlotApplies = curScrollSlotApplies;
  p.lastScrollMessageApplies = curScrollMessageApplies;
  p.lastAppTreeUpdatesApplied = curAppTreeUpdates;

  std::optional<double> submissionInterval;
  if (open.lastFlushAt.has_value()) {
    if (p.lastCanvaskitFlushAt.has_value()) {
      submissionInterval = *open.lastFlushAt - *p.lastCanvaskitFlushAt;
    }
    p.lastCanvaskitFlushAt = *open.lastFlushAt;
  }

  const double productionMs = c["productionMs"].number;
  const double namedProductionMs =
      open.prepareMs + open.layoutMs + open.paintMs + open.layersMs + open.prewarmMs +
      open.textureUploadMs + open.gpuSubmitMs + open.compositeMs + open.captureMs;

  FramePhaseSample sample;
  sample.sequence = ++p.sequence;
  sample.t = c["nowEpochMs"].number;
  sample.frameToken = c["frameToken"].number;
  sample.nativeFrame = c["nativeFrame"].truthy();
  sample.frameSource = open.frameSource;
  sample.rafMs = c["rafMs"].number;
  sample.intervalMs = open.intervalMs;
  sample.productionMs = productionMs;
  sample.productionStartedAtMs = c["productionStartedAtMs"].number;
  sample.productionEndedAtMs = c["productionEndedAtMs"].number;
  sample.demandObservedAtMs = open.demandObservedAtMs;
  sample.admissionDepth = open.admissionDepth;
  sample.deferred = c["deferred"].truthy();
  sample.prepareMs = open.prepareMs;
  sample.javascriptMs = std::max(0.0, productionMs - namedProductionMs);
  sample.layoutMs = open.layoutMs;
  sample.paintMs = open.paintMs;
  sample.layersMs = open.layersMs;
  sample.prewarmMs = open.prewarmMs;
  sample.textureUploadMs = open.textureUploadMs;
  sample.gpuSubmitMs = open.gpuSubmitMs;
  sample.compositeMs = open.compositeMs;
  sample.captureMs = open.captureMs;
  sample.captureBetweenFramesMs = open.captureBetweenFramesMs;
  sample.inputMessages = open.inputMessages;
  sample.slotEpochDelta = open.slotEpochDelta;
  sample.scrollSlotApplies = scrollSlotApplies;
  sample.scrollMessageApplies = scrollMessageApplies;
  sample.appTreeUpdates = appTreeUpdates;
  sample.scrollDragStartsMs = std::move(p.scrollDragStarts);
  p.scrollDragStarts.clear();
  sample.slotEpochChanged = open.slotEpochChanged;
  sample.engineQueuedAtStart = open.engineQueuedAtStart;
  sample.engineDemandAfter = c["engineDemandAfter"].truthy();
  sample.motionPending = c["motionPending"].truthy();
  sample.paints = paints;
  sample.presentedSurfaces = presentedSurfaces;
  if (presented) takeDamage(p, sample);
  const auto& mp = c["motionProgress"];
  sample.motionProgress = mp.kind == PEACH_SERVICE_ARRAY ? mp : Value::array();
  sample.prewarmPasses = c["prewarmPasses"].number;
  sample.canvaskitFlushes = open.canvaskitFlushes;
  sample.canvaskitFlushMs = open.canvaskitFlushMs;
  sample.canvaskitSubmissionIntervalMs = submissionInterval;
  sample.afterCanvaskitFlush = open.hasPrevious && open.previousCanvaskitFlushes > 0;
  sample.uninterruptedEngineEmpty =
      open.hasPrevious && !open.previousEngineDemandAfter &&
      open.previousCanvaskitFlushes == 0 && open.previousPaints == 0.0 &&
      open.previousPrewarmPasses == 0.0 && !sample.engineQueuedAtStart &&
      !sample.engineDemandAfter && sample.paints == 0.0 && sample.prewarmPasses == 0.0 &&
      sample.canvaskitFlushes == 0;

  p.hasPrevious = true;
  p.prevEngineDemandAfter = sample.engineDemandAfter;
  p.prevCanvaskitFlushes = sample.canvaskitFlushes;
  p.prevPaints = sample.paints;
  p.prevPrewarmPasses = sample.prewarmPasses;

  const uint64_t seq = sample.sequence;
  boundedPush(p.samples, std::move(sample));
  const auto& receipt = c["nativeReceipt"];
  if (receipt.kind == PEACH_SERVICE_OBJECT) {
    boundedPush(p.nativeReceipts, NativeReceiptRecord{seq, receipt});
  }
  return static_cast<double>(seq);
}

void peach_rec_profile_note_settle() {
  auto& p = profileState();
  if (p.active) ++p.settlePaints;
}

void peach_rec_profile_note_live_view(const char* view, uint64_t revision) {
  auto& p = profileState();
  if (p.active) p.drawingViews.push_back({0, view, revision});
}

void peach_rec_profile_close_surface(uint32_t surface, bool painted) {
  auto& p = profileState();
  if (painted) {
    for (auto& drawn : p.drawingViews) {
      drawn.surface = surface;
      p.paintedViews.push_back(std::move(drawn));
    }
  }
  p.drawingViews.clear();
}

void peach_rec_profile_record_native_tick(
    uint64_t frameNumber, double intervalMs, double rafMs, double startedAtMs, double endedAtMs,
    double timeOriginMs, double presentedAtMs, double appTreeUpdates, double paints,
    double presentedSurfaces, int deferred, std::vector<std::string> presentedSurfaceIds,
    const std::vector<uint32_t>& presentedSurfaceKeys,
    double canvaskitFlushes, double scrollSlotApplies,
    uint32_t demandBefore, uint32_t demandAfter, bool didPaint, bool motionPending, bool idleAnimationTick,
    uint32_t appProgress, const std::array<double, 15>& scrollSlotHolds, double scrollSlotY,
    int gpuOutstanding, int frameStatus, int needsJsAt) {
  auto& p = profileState();
  if (!p.active) return;

  const double workMs = std::max(0.0, endedAtMs - startedAtMs);
  ++p.workFrames;
  boundedPush(p.workTimes, workMs);

  const bool painted = paints > 0.0;
  const uint64_t flushes = canvaskitFlushes > 0.0 ? static_cast<uint64_t>(canvaskitFlushes) : 0;
  const bool flushed = flushes > 0;
  const bool presented = presentedSurfaces > 0.0;
  ++p.displayTicks;
  if (intervalMs > 0.0) boundedPush(p.intervals, intervalMs);
  ++p.producedDisplayFrames;
  if (painted) ++p.paintedDisplayFrames;
  if (flushed) ++p.flushedDisplayFrames;
  if (presented) ++p.presentedDisplayFrames;
  if (p.clockIntervalOpen) {
    if (p.paintFramesInClockInterval > 1) ++p.multiPaintClockIntervals;
    if (p.presentationFramesInClockInterval > 1) ++p.multiPresentationClockIntervals;
  }
  p.clockIntervalOpen = true;
  p.paintFramesInClockInterval = painted ? 1 : 0;
  p.presentationFramesInClockInterval = presented ? 1 : 0;

  const uint64_t inputDelta = p.inputMessages - p.lastInputMessages;
  p.lastInputMessages = p.inputMessages;
  if (scrollSlotApplies > 0.0) p.lastScrollSlotApplies += scrollSlotApplies;

  std::optional<double> submissionInterval;
  if (flushed) {
    if (p.lastCanvaskitFlushAt.has_value()) {
      submissionInterval = endedAtMs - *p.lastCanvaskitFlushAt;
    }
    p.lastCanvaskitFlushAt = endedAtMs;
  }

  FramePhaseSample sample;
  sample.sequence = ++p.sequence;
  sample.t = timeOriginMs + endedAtMs;
  sample.frameToken = static_cast<double>(frameNumber);
  sample.nativeFrame = true;
  sample.nativeObservation =
      NativeFrameObservation{demandBefore, demandAfter, didPaint,
                             idleAnimationTick && !inputDelta && !scrollSlotApplies && !paints && !flushes,
                             appProgress, scrollSlotHolds,
                             scrollSlotApplies > 0.0 ? scrollSlotY : NAN, gpuOutstanding,
                             frameStatus, needsJsAt};
  sample.rafMs = rafMs;
  sample.intervalMs = intervalMs;
  sample.productionMs = workMs;
  sample.productionStartedAtMs = timeOriginMs + startedAtMs;
  sample.productionEndedAtMs = sample.t;
  if (presented) sample.presentedAtMs = timeOriginMs + presentedAtMs;
  sample.displayTimestampMs = timeOriginMs + rafMs;
  sample.demandObservedAtMs = p.demandObservedAtMs;
  p.demandObservedAtMs.reset();
  sample.deferred = deferred != 0;
  sample.prepareMs = p.nativeTickPhases[0];
  sample.layoutMs = p.nativeTickPhases[1];
  sample.paintMs = p.nativeTickPhases[2];
  sample.layersMs = p.nativeTickPhases[3];
  sample.prewarmMs = p.nativeTickPhases[4];
  sample.textureUploadMs = p.nativeTickPhases[5];
  sample.gpuSubmitMs = p.nativeTickPhases[6];
  sample.compositeMs = p.nativeTickPhases[7];
  sample.captureMs = p.nativeTickPhases[8];
  p.nativeTickPhases.fill(0.0);
  if (painted && sample.paintMs == 0.0 &&
      (sample.prepareMs + sample.layoutMs + sample.layersMs + sample.prewarmMs +
       sample.textureUploadMs + sample.gpuSubmitMs + sample.compositeMs) == 0.0) {
    sample.paintMs = workMs;
  }
  sample.javascriptMs = 0.0;
  sample.captureBetweenFramesMs = p.captureBetweenFramesMs;
  p.captureBetweenFramesMs = 0.0;
  sample.inputMessages = inputDelta;
  sample.scrollSlotApplies = scrollSlotApplies;
  sample.scrollDragStartsMs = std::move(p.scrollDragStarts);
  p.scrollDragStarts.clear();
  sample.engineQueuedAtStart = demandBefore != 0 || inputDelta > 0;
  sample.engineDemandAfter = demandAfter != 0;
  sample.motionPending = motionPending;
  sample.appTreeUpdates = appTreeUpdates;
  sample.paints = paints;
  sample.presentedSurfaces = presentedSurfaces;
  sample.presentedSurfaceIds = std::move(presentedSurfaceIds);
  sample.viewPictures = takeViewPictures(p, presentedSurfaceKeys);
  sample.settlePaints = std::exchange(p.settlePaints, 0);
  if (presented) takeDamage(p, sample);
  sample.canvaskitFlushes = flushes;
  sample.canvaskitFlushMs = flushed ? workMs : 0.0;
  sample.canvaskitSubmissionIntervalMs = submissionInterval;
  sample.afterCanvaskitFlush = p.hasPrevious && p.prevCanvaskitFlushes > 0;
  sample.uninterruptedEngineEmpty =
      p.hasPrevious && !p.prevEngineDemandAfter && p.prevCanvaskitFlushes == 0 &&
      p.prevPaints == 0.0 && p.prevPrewarmPasses == 0.0 && !sample.engineQueuedAtStart &&
      !sample.engineDemandAfter && sample.paints == 0.0 && sample.canvaskitFlushes == 0;

  p.hasPrevious = true;
  p.prevEngineDemandAfter = sample.engineDemandAfter;
  p.prevCanvaskitFlushes = sample.canvaskitFlushes;
  p.prevPaints = sample.paints;
  p.prevPrewarmPasses = 0.0;
  boundedPush(p.samples, std::move(sample));
}

EMSCRIPTEN_KEEPALIVE void peach_rec_profile_reset(double demandEpoch, double scrollSlotApplies,
                                                  double scrollMessageApplies,
                                                  double appTreeUpdatesApplied) {
  auto& p = profileState();
  p.lastScrollSlotApplies = scrollSlotApplies;
  p.lastScrollMessageApplies = scrollMessageApplies;
  p.lastAppTreeUpdatesApplied = appTreeUpdatesApplied;
  p.intervals.clear();
  p.workTimes.clear();
  p.workFrames = 0;
  p.mipPixels = 0;
  p.mipBuildMs = 0;
  p.samples.clear();
  p.nativeReceipts.clear();
  p.pendingDamagedPixels = 0;
  p.pendingFramePixels = 0;
  p.nativeTickPhases.fill(0.0);
  p.inputMessages = 0;
  p.lastInputMessages = 0;
  p.scrollDragStarts.clear();
  peach::animation::takeShellDragStartMs();
  p.lastDemandEpoch = demandEpoch;
  p.hasPrevious = false;
  p.prevEngineDemandAfter = false;
  p.prevCanvaskitFlushes = 0;
  p.prevPaints = 0;
  p.prevPrewarmPasses = 0;
  p.lastCanvaskitFlushAt.reset();
  p.openFrame.reset();
  p.captureBetweenFramesMs = 0.0;
  p.drawingViews.clear();
  p.paintedViews.clear();
  p.presentedRevisions.clear();
  p.settlePaints = 0;
  p.sequence = 0;
  p.displayTicks = 0;
  p.timerTicks = 0;
  p.producedDisplayFrames = 0;
  p.producedTimerFrames = 0;
  p.producedDemandFrames = 0;
  p.paintedDisplayFrames = 0;
  p.paintedTimerFrames = 0;
  p.paintedDemandFrames = 0;
  p.flushedDisplayFrames = 0;
  p.flushedTimerFrames = 0;
  p.flushedDemandFrames = 0;
  p.presentedDisplayFrames = 0;
  p.presentedTimerFrames = 0;
  p.presentedDemandFrames = 0;
  p.clockIntervalOpen = false;
  p.paintFramesInClockInterval = 0;
  p.presentationFramesInClockInterval = 0;
  p.multiPaintClockIntervals = 0;
  p.multiPresentationClockIntervals = 0;
  p.productionFramesWithSlotDemand = 0;
  p.coalescedSlotWrites = 0;
  p.schedulerEvents.clear();
  p.armedTimers.clear();
  p.nextTimerRequest = 0;
  p.timerArms = 0;
  p.timerFires = 0;
  p.timerCancels = 0;
  p.demandWakes = 0;
  p.coalescedDemandWakes = 0;
  p.demandObservedAtMs.reset();
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rec_profile_summary(double frameSequenceAfter) {
  const auto& p = profileState();
  // incremental cadence drains only read new frameSeries entries (and displayTicks);
  // skip full-window percentile sorts and scheduler history so live polling stays sub-millisecond.
  if (!std::isnan(frameSequenceAfter)) {
    auto pc = Value::object();
    pc.set("displayTicks", static_cast<double>(p.displayTicks));
    auto series = Value::array();
    for (const auto& s : p.samples) {
      if (static_cast<double>(s.sequence) > frameSequenceAfter) {
        series.items.push_back(sampleToValue(s));
      }
    }
    auto cadence = Value::object();
    cadence.set("productionClock", std::move(pc));
    cadence.set("frameSeries", std::move(series));
    auto out = Value::object();
    out.set("cadence", std::move(cadence));
    return peach::value::result(out);
  }
  const TimingSummary intervalSummary = computeTimingSummary(p.intervals);

  auto phaseIntervals = [&](auto keep) {
    std::vector<double> values;
    for (const auto& s : p.samples) {
      if (s.intervalMs > 0.0 && keep(s)) values.push_back(s.intervalMs);
    }
    return timingToValue(computeTimingSummary(values));
  };

  std::vector<const FramePhaseSample*> produced;
  std::vector<const FramePhaseSample*> presentations;
  for (const auto& s : p.samples) {
    if (!s.deferred && (s.paints > 0.0 || s.presentedSurfaces > 0.0)) {
      produced.push_back(&s);
    }
    if (!s.deferred && s.presentedSurfaces > 0.0) {
      presentations.push_back(&s);
    }
  }

  std::vector<double> presentationIntervals;
  if (presentations.size() > 1) {
    presentationIntervals.reserve(presentations.size() - 1);
    for (size_t i = 1; i < presentations.size(); ++i) {
      const auto* next = presentations[i];
      const auto* prev = presentations[i - 1];
      presentationIntervals.push_back(next->presentedAtMs.value_or(next->productionEndedAtMs) -
                                      prev->presentedAtMs.value_or(prev->productionEndedAtMs));
    }
  }

  std::vector<double> productionTimes;
  productionTimes.reserve(produced.size());
  for (const auto* s : produced) productionTimes.push_back(s->productionMs);
  const TimingSummary productionSummary = computeTimingSummary(productionTimes);

  auto phaseSummary = [&](auto read) {
    std::vector<double> values;
    values.reserve(produced.size());
    for (const auto* s : produced) values.push_back(read(*s));
    return timingToValue(computeTimingSummary(values));
  };

  size_t over33 = 0, over100 = 0, gaps = 0;
  for (double v : p.intervals) {
    if (v > 33.0) ++over33;
    if (v > 100.0) ++over100;
    if (intervalSummary.p50 > 0.0 && v > intervalSummary.p50 * 1.5) ++gaps;
  }

  auto cadence = Value::object();
  cadence.set("intervals", static_cast<double>(intervalSummary.count));
  cadence.set("p50", intervalSummary.p50);
  cadence.set("p95", intervalSummary.p95);
  cadence.set("max", intervalSummary.max);
  cadence.set("gaps", static_cast<double>(gaps));

  auto cadencePhases = Value::object();
  cadencePhases.set("uninterruptedEngineEmpty",
                    phaseIntervals([](const FramePhaseSample& s) { return s.uninterruptedEngineEmpty; }));
  cadencePhases.set("withCanvaskitFlush",
                    phaseIntervals([](const FramePhaseSample& s) { return s.canvaskitFlushes > 0; }));
  cadencePhases.set("afterCanvaskitFlush",
                    phaseIntervals([](const FramePhaseSample& s) { return s.afterCanvaskitFlush; }));
  cadencePhases.set("queuedWithoutCanvaskitFlush", phaseIntervals([](const FramePhaseSample& s) {
                      return s.engineQueuedAtStart && !s.deferred && s.canvaskitFlushes == 0;
                    }));
  cadence.set("phases", std::move(cadencePhases));
  cadence.set("presentation", timingToValue(computeTimingSummary(presentationIntervals)));

  std::vector<double> submissions;
  for (const auto& s : p.samples) {
    if (s.canvaskitSubmissionIntervalMs.has_value()) {
      submissions.push_back(*s.canvaskitSubmissionIntervalMs);
    }
  }
  cadence.set("canvaskitSubmission", timingToValue(computeTimingSummary(submissions)));

  auto pc = Value::object();
  pc.set("displayTicks", static_cast<double>(p.displayTicks));
  pc.set("timerTicks", static_cast<double>(p.timerTicks));
  pc.set("producedDisplayFrames", static_cast<double>(p.producedDisplayFrames));
  pc.set("producedTimerFrames", static_cast<double>(p.producedTimerFrames));
  pc.set("producedDemandFrames", static_cast<double>(p.producedDemandFrames));
  pc.set("paintedDisplayFrames", static_cast<double>(p.paintedDisplayFrames));
  pc.set("paintedTimerFrames", static_cast<double>(p.paintedTimerFrames));
  pc.set("paintedDemandFrames", static_cast<double>(p.paintedDemandFrames));
  pc.set("flushedDisplayFrames", static_cast<double>(p.flushedDisplayFrames));
  pc.set("flushedTimerFrames", static_cast<double>(p.flushedTimerFrames));
  pc.set("flushedDemandFrames", static_cast<double>(p.flushedDemandFrames));
  pc.set("presentedDisplayFrames", static_cast<double>(p.presentedDisplayFrames));
  pc.set("presentedTimerFrames", static_cast<double>(p.presentedTimerFrames));
  pc.set("presentedDemandFrames", static_cast<double>(p.presentedDemandFrames));
  pc.set("multiPaintClockIntervals",
         static_cast<double>(p.multiPaintClockIntervals +
                             (p.clockIntervalOpen && p.paintFramesInClockInterval > 1 ? 1u : 0u)));
  pc.set("multiPresentationClockIntervals",
         static_cast<double>(
             p.multiPresentationClockIntervals +
             (p.clockIntervalOpen && p.presentationFramesInClockInterval > 1 ? 1u : 0u)));
  pc.set("productionFramesWithSlotDemand", static_cast<double>(p.productionFramesWithSlotDemand));
  pc.set("coalescedSlotWrites", static_cast<double>(p.coalescedSlotWrites));
  cadence.set("productionClock", std::move(pc));

  auto series = Value::array();
  series.items.reserve(p.samples.size());
  for (const auto& s : p.samples) {
    series.items.push_back(sampleToValue(s));
  }
  cadence.set("frameSeries", std::move(series));

  cadence.set("mipMsPerMegapixel", p.mipPixels ? p.mipBuildMs * 1e6 / p.mipPixels : 0.0);
  auto sched = Value::object();
  sched.set("timerArms", static_cast<double>(p.timerArms));
  sched.set("timerFires", static_cast<double>(p.timerFires));
  sched.set("timerCancels", static_cast<double>(p.timerCancels));
  sched.set("demandWakes", static_cast<double>(p.demandWakes));
  sched.set("coalescedDemandWakes", static_cast<double>(p.coalescedDemandWakes));
  auto evs = Value::array();
  evs.items.reserve(p.schedulerEvents.size());
  for (const auto& ev : p.schedulerEvents) evs.items.push_back(schedulerEventToValue(ev));
  sched.set("events", std::move(evs));
  cadence.set("scheduler", std::move(sched));

  size_t overBudget = 0;
  for (double v : productionTimes) {
    if (v > kFrameProductionBudgetMs) ++overBudget;
  }
  const double overBudgetPct =
      productionTimes.empty()
          ? 0.0
          : (static_cast<double>(overBudget) / static_cast<double>(productionTimes.size())) * 100.0;

  auto prodPhases = Value::object();
  prodPhases.set("prepare", phaseSummary([](const FramePhaseSample& s) { return s.prepareMs; }));
  prodPhases.set("javascript", phaseSummary([](const FramePhaseSample& s) { return s.javascriptMs; }));
  prodPhases.set("layout", phaseSummary([](const FramePhaseSample& s) { return s.layoutMs; }));
  prodPhases.set("paint", phaseSummary([](const FramePhaseSample& s) { return s.paintMs; }));
  prodPhases.set("layers", phaseSummary([](const FramePhaseSample& s) { return s.layersMs; }));
  prodPhases.set("prewarm", phaseSummary([](const FramePhaseSample& s) { return s.prewarmMs; }));
  prodPhases.set("textureUpload", phaseSummary([](const FramePhaseSample& s) { return s.textureUploadMs; }));
  prodPhases.set("gpuSubmit", phaseSummary([](const FramePhaseSample& s) { return s.gpuSubmitMs; }));
  prodPhases.set("composite", phaseSummary([](const FramePhaseSample& s) { return s.compositeMs; }));
  prodPhases.set("capture", phaseSummary([](const FramePhaseSample& s) { return s.captureMs; }));

  std::vector<double> captureBetween;
  captureBetween.reserve(p.samples.size());
  for (const auto& s : p.samples) captureBetween.push_back(s.captureBetweenFramesMs);

  std::vector<const FramePhaseSample*> worst;
  worst.reserve(std::min<size_t>(10, produced.size()));
  for (const FramePhaseSample* sample : produced) {
    size_t pos = worst.size();
    while (pos > 0 && sample->productionMs > worst[pos - 1]->productionMs) --pos;
    if (pos < 10) {
      if (worst.size() == 10) worst.pop_back();
      worst.insert(worst.begin() + static_cast<ptrdiff_t>(pos), sample);
    }
  }
  auto worstArr = Value::array();
  worstArr.items.reserve(worst.size());
  for (const FramePhaseSample* sample : worst) worstArr.items.push_back(sampleToValue(*sample));

  auto production = Value::object();
  production.set("budgetMs", kFrameProductionBudgetMs);
  production.set("frames", timingToValue(productionSummary));
  production.set("overBudget", static_cast<double>(overBudget));
  production.set("overBudgetPct", overBudgetPct);
  production.set("phases", std::move(prodPhases));
  production.set("captureBetweenFrames", timingToValue(computeTimingSummary(captureBetween)));
  production.set("worstFrames", std::move(worstArr));

  auto work = timingToValue(computeTimingSummary(p.workTimes));
  work.set("frames", static_cast<double>(p.workFrames));

  auto out = Value::object();
  out.set("count", static_cast<double>(p.intervals.size()));
  out.set("max", intervalSummary.max);
  out.set("avg", intervalSummary.avg);
  out.set("over33", static_cast<double>(over33));
  out.set("over100", static_cast<double>(over100));
  out.set("cadence", std::move(cadence));
  out.set("production", std::move(production));
  out.set("work", std::move(work));
  return peach::value::result(out);
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rec_profile_native_receipts_after(double sequence) {
  const auto& p = profileState();
  auto out = Value::array();
  for (const auto& rec : p.nativeReceipts) {
    if (static_cast<double>(rec.sequence) > sequence) {
      auto row = Value::object();
      row.set("sequence", static_cast<double>(rec.sequence));
      row.set("receipt", rec.receipt);
      out.items.push_back(std::move(row));
    }
  }
  return peach::value::result(out);
}

// ===========================================================================
// CanvasKit RenderProfile exports
// ===========================================================================

EMSCRIPTEN_KEEPALIVE void peach_rp_start() {
  auto& rp = rpState();
  rp.enabled = true;
  rp.reset();
  ++rp.profileNumber;
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rp_stop() {
  rpState().enabled = false;
  return peach::value::result(buildRpSummary());
}

EMSCRIPTEN_KEEPALIVE const uint8_t* peach_rp_read() {
  return peach::value::result(buildRpSummary());
}

EMSCRIPTEN_KEEPALIVE int peach_rp_enabled() {
  return rpState().enabled ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE double peach_rp_profile_number() {
  auto& rp = rpState();
  if (rp.profileNumber == 0) rp.profileNumber = 1;
  return static_cast<double>(rp.profileNumber);
}

EMSCRIPTEN_KEEPALIVE double peach_rp_frames() {
  return rpState().num("frames");
}

EMSCRIPTEN_KEEPALIVE int peach_rp_layer_sample_count() {
  return static_cast<int>(rpState().layerChunkSamples.size());
}

EMSCRIPTEN_KEEPALIVE int peach_rp_boundary_sample_count() {
  return static_cast<int>(rpState().boundaryRecordSamples.size());
}

EMSCRIPTEN_KEEPALIVE void peach_rp_frame_start() {
  auto& rp = rpState();
  if (rp.enabled) rp.nums["frames"] += 1.0;
}

EMSCRIPTEN_KEEPALIVE void peach_rp_count(const uint8_t* namePayload, double delta) {
  auto& rp = rpState();
  if (!rp.enabled) return;
  const Value v = peach::value::decode(namePayload);
  if (v.kind == PEACH_SERVICE_TEXT) {
    rp.nums[v.text] += delta;
  }
}

EMSCRIPTEN_KEEPALIVE void peach_rp_count_surface(const uint8_t* payload, double delta) {
  auto& rp = rpState();
  if (!rp.enabled) return;
  const Value v = peach::value::decode(payload);
  const auto& key = v["key"];
  const auto& surfaceId = v["surfaceId"];
  if (key.kind == PEACH_SERVICE_TEXT && surfaceId.kind == PEACH_SERVICE_TEXT) {
    rp.surfaceMaps[key.text][surfaceId.text] += delta;
  }
}

EMSCRIPTEN_KEEPALIVE void peach_rp_flatten_reject(int reasons) {
  auto& rp = rpState();
  if (!rp.enabled || reasons == 0) return;
  const int lsb = reasons & -reasons;
  int idx = 0;
  int bit = lsb;
  while (bit > 1 && idx < 5) {
    bit >>= 1;
    ++idx;
  }
  rp.flattenReject[static_cast<size_t>(idx)] += 1.0;
  if ((reasons & (reasons - 1)) != 0) {
    rp.flattenReject[6] += 1.0;
  }
}

EMSCRIPTEN_KEEPALIVE void peach_rp_flatten_closure_chunks(int count) {
  auto& rp = rpState();
  double& cur = rp.nums["textureLayerFlattenClosureChunks"];
  if (static_cast<double>(count) > cur) cur = static_cast<double>(count);
}

EMSCRIPTEN_KEEPALIVE void peach_rp_save_layer(const uint8_t* payload) {
  auto& rp = rpState();
  if (!rp.enabled) return;
  const Value v = peach::value::decode(payload);
  const std::string reason = v["reason"].text;
  rp.nums["saveLayers"] += 1.0;
  rp.saveLayerReasons[reason] += 1.0;
  const auto& nodeId = v["nodeId"];
  if (nodeId.kind != PEACH_SERVICE_NUMBER) return;
  for (auto& existing : rp.saveLayerSamples) {
    if (existing.nodeId == nodeId.number && existing.reason == reason) {
      existing.count += 1.0;
      return;
    }
  }
  if (rp.saveLayerSamples.size() >= 128) return;
  SaveLayerSample s;
  s.reason = reason;
  s.nodeId = nodeId.number;
  s.nodeType = v["nodeType"].text;
  s.testID = v["testID"];
  s.count = 1.0;
  s.ancestry = v["ancestry"];
  rp.saveLayerSamples.push_back(std::move(s));
}

EMSCRIPTEN_KEEPALIVE void peach_rp_apply_changes(const uint8_t* payload) {
  auto& rp = rpState();
  if (!rp.enabled) return;
  const Value v = peach::value::decode(payload);
  const auto& counts = v["counts"];
  if (counts.kind == PEACH_SERVICE_OBJECT) {
    for (size_t i = 0; i < counts.keys.size(); ++i) {
      if (counts.items[i].kind == PEACH_SERVICE_NUMBER) {
        rp.nums[counts.keys[i]] += counts.items[i].number;
      }
    }
  }
  const auto& layers = v["layers"];
  if (layers.kind == PEACH_SERVICE_ARRAY) {
    for (const auto& row : layers.items) {
      const size_t idx = static_cast<size_t>(row["index"].number);
      if (row.has("sample")) {
        if (idx >= rp.layerChunkSamples.size()) rp.layerChunkSamples.resize(idx + 1, Value::null());
        rp.layerChunkSamples[idx] = row["sample"];
      } else if (idx < rp.layerChunkSamples.size() &&
                 rp.layerChunkSamples[idx].kind == PEACH_SERVICE_OBJECT) {
        rp.layerChunkSamples[idx].set("compositeParamDiff", row["compositeParamDiff"]);
        rp.layerChunkSamples[idx].set("reason", row["reason"]);
      }
    }
  }
  const auto& boundary = v["boundary"];
  if (boundary.kind == PEACH_SERVICE_OBJECT) {
    rp.boundaryRecordSamples.push_back(boundary);
  }
}

}  // extern "C"

#endif
