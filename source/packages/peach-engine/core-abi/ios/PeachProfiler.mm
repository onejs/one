#import "PeachProfiler.h"
#import "PeachProfilerOverlay.h"
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <execinfo.h>
#include <mutex>
#include <notify.h>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "../core/core.h"
#include "../peach_core_accessibility.h"
#include "../native/BridgeWatch.h"
#include "../native/JscApiLock.h"
#include "PeachNativeSampler.h"

extern "C" {
bool JSContextGroupEnableSamplingProfiler(JSContextGroupRef group);
void JSContextGroupDisableSamplingProfiler(JSContextGroupRef group);
JSStringRef JSContextGroupTakeSamplesFromSamplingProfiler(JSContextGroupRef group);
}

namespace {

constexpr size_t kMaxSpans = 65536;
constexpr size_t kMaxFrames = 8192;
constexpr size_t kMaxTurns = 16384;
constexpr size_t kRollingWindowCapacity = 256;
constexpr NSUInteger kMaxReactCommits = 512;
// 16 ms misses a 60 Hz frame and 8 ms a 120 Hz ProMotion frame; 4 ms is the main-thread budget
// for any one piece of work, so backtrace from 4 ms and record interaction phases from 5 ms.
constexpr double kStallSec = 0.016;
constexpr double kWatchStallSec = 0.004;
constexpr double kInteractionPhaseSec = 0.005;
constexpr size_t kSlowBridgeCapacity = 16;
constexpr size_t kPhaseCount = static_cast<size_t>(PeachStallPhase::Count);

struct SpanRecord {
  double startSec;
  double durationSec;
  PeachStallPhase phase;
};

struct FrameRecord {
  double timestampSec;
  double intervalSec;
  double deltaSec;
  uint32_t dropped;
};

struct TurnRecord {
  double startSec;
  double durationSec;
  double caCommitSec;
};

struct RollingFrame {
  double timestampSec;
  double deltaMs;
  uint32_t dropped;
};

struct RollingTurn {
  double endSec;
  double durationSec;
  double phaseSec[static_cast<size_t>(PeachStallPhase::Count)];
};

struct StallRecord {
  double startWallMs = 0;
  double startSec = 0;
  double durationSec = 0;
  double phaseSec[kPhaseCount]{};
  char route[128]{};
  bool idle = false;
  double cpuShare = -1;
  uint32_t depth = 0;
  uintptr_t pcs[peach_native_sampler::kMaxFrames]{};
};

// a backtrace from the unattributed part of one slow turn, weighted by that part's length.
struct OtherSample {
  double seconds = 0;
  uint32_t depth = 0;
  uintptr_t pcs[peach_native_sampler::kMaxFrames]{};
};
constexpr size_t kOtherSampleCapacity = 64;

struct BridgeRecord {
  char op[96];
  char route[128];
  uint64_t bytes;
  double seconds;
  double wallMs;
  bool idle;
  uint32_t depth;
  uintptr_t pcs[peach_native_sampler::kMaxFrames];
};

// budgets behind the plain-English alarms in specs/one/profiler.md.
constexpr double kIdleBurnMsPerSec = 20.0;
constexpr double kStormCommitsPerIdleSec = 10.0;
constexpr uint32_t kStormCommitsPerScrollFrame = 2;
constexpr uint32_t kHostBloatViews = 10;
// the overlay and dev menu judge the last ten seconds.
constexpr size_t kBudgetSeconds = 10;

struct StateBudget {
  double wallSec = 0;
  double busySec = 0;
  uint32_t droppedFrames = 0;
  uint32_t commits = 0;
};

struct BudgetWindow {
  int64_t second = -1;
  StateBudget idle;
  StateBudget interaction;
  uint32_t scrollFrameCommits = 0;
  uint32_t scrollHostViews = 0;
  char bridgeOp[96]{};
  uint64_t bridgeBytes = 0;
  double bridgeSec = 0;
};

struct DeviceConditions {
  NSProcessInfoThermalState thermalState = NSProcessInfoThermalStateNominal;
  bool lowPowerMode = false;

  bool operator==(const DeviceConditions&) const = default;
};

struct DeviceConditionsChange {
  double atSec;
  DeviceConditions conditions;
};

struct DeviceConditionsWindow {
  DeviceConditions initial;
  std::vector<DeviceConditionsChange> changes;
  double endSec = 0;
};

struct SessionState {
  bool active = false;
  bool telemetry = false;
  bool diagnose = false;
  NSDictionary* telemetryOptions = nil;
  bool sampleJs = true;
  bool trackReact = true;
  bool samplingEnabled = false;
  // telemetry drains the sampler in small batches as javascript runs, so no one drain is long.
  std::vector<JSStringRef> traceBatches;
  double jsSecSinceTraceDrain = 0;
  bool traceDrainScheduled = false;
  double startMono = 0;
  uint64_t startWallMs = 0;
  double totalBusySec = 0;
  double totalCaCommitSec = 0;
  double phaseSec[static_cast<size_t>(PeachStallPhase::Count)]{};
  uint32_t droppedFrames = 0;
  uint32_t frameCount = 0;
  double longestFrameMs = 0;
  double longestTurnSec = 0;
  uint32_t stalledTurns = 0;
  uint32_t turnsOver4ms = 0;
  uint32_t turnsOver8ms = 0;
  uint32_t turnsOver16ms = 0;
  StallRecord worstStall;
  std::vector<OtherSample> otherSamples;
  BridgeRecord slowBridge[kSlowBridgeCapacity]{};
  size_t slowBridgeHead = 0;
  size_t slowBridgeCount = 0;
  uint32_t slowBridgeTotal = 0;
  uint32_t slowestBridgeOrdinal = 0;
  BridgeRecord slowestBridge{};
  BudgetWindow budget;
  std::vector<SpanRecord> spans;
  std::vector<FrameRecord> frames;
  std::vector<std::pair<double, double>> hostFrames;
  std::vector<TurnRecord> turns;
  std::vector<std::pair<double, double>> completionDeadlines;
  UIUpdateLink* completionLink = nil;
  NSMutableArray* reactCommits = nil;
  NSString* outputDir = nil;
  NSString* filePrefix = nil;
  NSString* commandId = nil;
  uint64_t sessionToken = 0;
};

struct RollingState {
  RollingFrame frames[kRollingWindowCapacity]{};
  size_t frameHead = 0;
  size_t frameCount = 0;
  RollingTurn turns[kRollingWindowCapacity]{};
  size_t turnHead = 0;
  size_t turnCount = 0;
  NSString* topOffender = nil;
};

SessionState gSession;
RollingState gRolling;
peach_native_sampler::Sampler gNativeSampler;
peach_native_sampler::StallWatch gStallWatch;
// the symbolizer keeps its tables for the process and is used only on this queue.
peach_native_sampler::Symbolizer* gSymbolizer = nullptr;
dispatch_queue_t gSymbolQueue = dispatch_queue_create("one.profiler.symbols", DISPATCH_QUEUE_SERIAL);
BudgetWindow gBudgetSeconds[kBudgetSeconds];
uint32_t gCommitsThisFrame = 0;
double gHostCensusAt = 0;
double gBudgetAt = 0;
std::mutex gDeviceConditionsMutex;
std::optional<DeviceConditionsWindow> gDeviceConditions;

DeviceConditions readDeviceConditions() {
  NSProcessInfo* info = NSProcessInfo.processInfo;
  return {info.thermalState, bool(info.lowPowerModeEnabled)};
}

void recordDeviceConditions(DeviceConditionsWindow& window, double now) {
  const DeviceConditions previous = window.changes.empty() ? window.initial : window.changes.back().conditions;
  const DeviceConditions current = readDeviceConditions();
  if (current != previous) window.changes.push_back({now, current});
}

void startDeviceConditions() {
  {
    const std::lock_guard lock(gDeviceConditionsMutex);
    gDeviceConditions = DeviceConditionsWindow{readDeviceConditions(), {}};
  }
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    void (^didChange)(NSNotification*) = ^(NSNotification*) {
      const std::lock_guard lock(gDeviceConditionsMutex);
      if (gDeviceConditions) recordDeviceConditions(*gDeviceConditions, CACurrentMediaTime());
    };
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center addObserverForName:NSProcessInfoThermalStateDidChangeNotification object:nil queue:nil usingBlock:didChange];
    [center addObserverForName:NSProcessInfoPowerStateDidChangeNotification object:nil queue:nil usingBlock:didChange];
  });
}

DeviceConditionsWindow takeDeviceConditions() {
  const std::lock_guard lock(gDeviceConditionsMutex);
  const double now = CACurrentMediaTime();
  recordDeviceConditions(*gDeviceConditions, now);
  auto window = std::move(*gDeviceConditions);
  window.endSec = now;
  gDeviceConditions = DeviceConditionsWindow{window.changes.empty() ? window.initial : window.changes.back().conditions, {}};
  return window;
}

NSString* thermalStateName(NSProcessInfoThermalState state) {
  switch (state) {
    case NSProcessInfoThermalStateNominal: return @"nominal";
    case NSProcessInfoThermalStateFair: return @"fair";
    case NSProcessInfoThermalStateSerious: return @"serious";
    case NSProcessInfoThermalStateCritical: return @"critical";
  }
  return @"unknown";
}

NSDictionary* describeDeviceConditions(const DeviceConditionsWindow& window, double startSec) {
  NSMutableArray* transitions = [NSMutableArray arrayWithCapacity:window.changes.size()];
  for (const auto& change : window.changes) {
    [transitions addObject:@{
      @"offsetMs": @((change.atSec - startSec) * 1000),
      @"thermalState": thermalStateName(change.conditions.thermalState),
      @"isLowPowerModeEnabled": @(change.conditions.lowPowerMode),
    }];
  }
  return @{
    @"thermalState": thermalStateName(window.initial.thermalState),
    @"isLowPowerModeEnabled": @(window.initial.lowPowerMode),
    @"changes": transitions,
  };
}

StateBudget& stateBudget(BudgetWindow& window, bool idle) { return idle ? window.idle : window.interaction; }

BudgetWindow& budgetBucket(int64_t second) {
  auto& bucket = gBudgetSeconds[size_t(second % int64_t(kBudgetSeconds))];
  if (bucket.second != second) {
    bucket = BudgetWindow{};
    bucket.second = second;
  }
  return bucket;
}

template <typename Apply> void recordBudget(double now, Apply&& apply) {
  apply(budgetBucket(int64_t(std::floor(now))));
  if (gSession.active) apply(gSession.budget);
}

void startBudgetClock(double now) {
  for (auto& bucket : gBudgetSeconds) bucket = BudgetWindow{};
  gBudgetAt = now;
  gCommitsThisFrame = 0;
  gHostCensusAt = 0;
}

void noteBridgeBudget(BudgetWindow& window, const char* op, uint64_t bytes, double seconds) {
  const auto weight = [](uint64_t b, double s) {
    return std::max(double(b) / double(peach::bridge_watch::kSlowBytes), s / peach::bridge_watch::kSlowSeconds);
  };
  if (window.bridgeOp[0] && weight(bytes, seconds) <= weight(window.bridgeBytes, window.bridgeSec)) return;
  strlcpy(window.bridgeOp, op, sizeof(window.bridgeOp));
  window.bridgeBytes = bytes;
  window.bridgeSec = seconds;
}

BudgetWindow recentBudget(double now) {
  const int64_t second = int64_t(std::floor(now));
  BudgetWindow sum;
  for (const auto& bucket : gBudgetSeconds) {
    if (bucket.second < 0 || bucket.second <= second - int64_t(kBudgetSeconds)) continue;
    for (const bool idle : {true, false}) {
      auto& into = stateBudget(sum, idle);
      const auto& from = idle ? bucket.idle : bucket.interaction;
      into.wallSec += from.wallSec;
      into.busySec += from.busySec;
      into.droppedFrames += from.droppedFrames;
      into.commits += from.commits;
    }
    sum.scrollFrameCommits = std::max(sum.scrollFrameCommits, bucket.scrollFrameCommits);
    sum.scrollHostViews = std::max(sum.scrollHostViews, bucket.scrollHostViews);
    if (bucket.bridgeOp[0]) noteBridgeBudget(sum, bucket.bridgeOp, bucket.bridgeBytes, bucket.bridgeSec);
  }
  return sum;
}

bool isHostingView(UIView* view) {
  static std::unordered_map<const void*, bool> known;
  const void* key = (__bridge const void*)view.class;
  auto found = known.find(key);
  if (found != known.end()) return found->second;
  const char* name = class_getName(view.class);
  const bool hosting = name && std::strstr(name, "_UIHostingView") != nullptr;
  known.emplace(key, hosting);
  return hosting;
}

// counts SwiftUI hosting views under view, keeping the most found inside one scroll view.
uint32_t countHostingViews(UIView* view, uint32_t& largest) {
  uint32_t count = isHostingView(view) ? 1 : 0;
  for (UIView* child in view.subviews) count += countHostingViews(child, largest);
  if ([view isKindOfClass:UIScrollView.class]) largest = std::max(largest, count);
  return count;
}

// walks the app's windows at most once a second during captures, or every 30s in telemetry.
void censusHostingViews(double now) {
  const double interval = gSession.telemetry ? 30.0 : 1.0;
  if (!NSThread.isMainThread || now - gHostCensusAt < interval) return;
  gHostCensusAt = now;
  uint32_t largest = 0;
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if (![scene isKindOfClass:UIWindowScene.class]) continue;
    for (UIWindow* window in static_cast<UIWindowScene*>(scene).windows) countHostingViews(window, largest);
  }
  recordBudget(now, [&](BudgetWindow& w) { w.scrollHostViews = std::max(w.scrollHostViews, largest); });
}

UIWindow* activeWindow() {
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if (scene.activationState != UISceneActivationStateForegroundActive ||
        ![scene isKindOfClass:UIWindowScene.class]) continue;
    if (UIWindow* window = static_cast<UIWindowScene*>(scene).keyWindow) return window;
  }
  return nil;
}

bool isBitmap(id contents) {
  return contents && CFGetTypeID((__bridge CFTypeRef)contents) == CGImageGetTypeID();
}

NSDictionary* windowGeometrySnapshot() {
  CALayer* root = activeWindow().layer;
  if (!root) return nil;
  struct Visit { CALayer* layer; CGRect clip; };
  std::vector<Visit> pending{{root, root.bounds}};
  uint32_t layers = 0;
  uint32_t bitmaps = 0;
  while (!pending.empty()) {
    auto [layer, clip] = pending.back();
    pending.pop_back();
    if (layer.hidden || layer.opacity <= 0) continue;
    const CGRect bounds = CGRectIntersection(clip, [layer convertRect:layer.bounds toLayer:root]);
    if (!CGRectIsEmpty(bounds)) {
      ++layers;
      bitmaps += isBitmap(layer.contents) + isBitmap(layer.mask.contents);
    }
    if (layer.masksToBounds) clip = bounds;
    if (CGRectIsEmpty(clip)) continue;
    for (CALayer* child in layer.sublayers) pending.push_back({child, clip});
  }
  return @{@"layers": @(layers), @"bitmaps": @(bitmaps)};
}

NSString* byteSize(uint64_t bytes) {
  if (bytes >= 1024 * 1024) return [NSString stringWithFormat:@"%.1f MB", double(bytes) / (1024.0 * 1024.0)];
  return [NSString stringWithFormat:@"%.0f KB", double(bytes) / 1024.0];
}

NSDictionary* describeStateBudget(const StateBudget& state) {
  const double seconds = state.wallSec;
  return @{
    @"seconds": @(std::round(seconds * 10.0) / 10.0),
    @"busyMsPerSec": @(seconds > 0 ? std::round(state.busySec * 10000.0 / seconds) / 10.0 : 0),
    @"droppedFrames": @(state.droppedFrames),
    @"commitsPerSec": @(seconds > 0 ? std::round(state.commits * 10.0 / seconds) / 10.0 : 0),
  };
}

NSDictionary* describeBudget(const BudgetWindow& window) {
  NSMutableArray* alarms = [NSMutableArray array];
  const auto alarm = [&](NSString* kind, NSString* title, NSString* detail) {
    [alarms addObject:@{@"kind": kind, @"title": title, @"detail": detail}];
  };
  const double idleSec = window.idle.wallSec;
  const double idleBusy = idleSec >= 1.0 ? window.idle.busySec * 1000.0 / idleSec : 0;
  if (idleBusy > kIdleBurnMsPerSec)
    alarm(@"idleBurn", @"Idle Burn", [NSString stringWithFormat:@"main thread busy %.0f ms/s while idle", idleBusy]);
  else if (window.idle.droppedFrames)
    alarm(@"idleBurn", @"Idle Burn", [NSString stringWithFormat:@"%u frames dropped while idle", window.idle.droppedFrames]);
  if (window.bridgeOp[0])
    alarm(@"bridgePayload", @"Bridge Payload", [NSString stringWithFormat:@"%s moved %@ in %.1f ms",
      window.bridgeOp, byteSize(window.bridgeBytes), window.bridgeSec * 1000.0]);
  const double idleCommits = idleSec >= 1.0 ? window.idle.commits / idleSec : 0;
  if (idleCommits > kStormCommitsPerIdleSec)
    alarm(@"renderStorm", @"Render Storm", [NSString stringWithFormat:@"React committed %.0f times a second while idle", idleCommits]);
  else if (window.scrollFrameCommits > kStormCommitsPerScrollFrame)
    alarm(@"renderStorm", @"Render Storm", [NSString stringWithFormat:@"React committed %u times in one scroll frame", window.scrollFrameCommits]);
  if (window.scrollHostViews > kHostBloatViews)
    alarm(@"swiftUIHostBloat", @"SwiftUI Host Bloat", [NSString stringWithFormat:@"%u SwiftUI hosting views in one scroll view", window.scrollHostViews]);
  return @{
    @"idle": describeStateBudget(window.idle),
    @"interaction": describeStateBudget(window.interaction),
    @"alarms": alarms,
  };
}

struct NativeLimits {
  size_t self, inclusive, stacks, frames;
};

NSArray* nativeEntries(const std::vector<peach_native_sampler::Entry>& entries) {
  NSMutableArray* rows = [NSMutableArray arrayWithCapacity:entries.size()];
  for (const auto& entry : entries)
    [rows addObject:@{@"name": @(entry.name.c_str()) ?: @"", @"samples": @(entry.samples)}];
  return rows;
}

// names the main thread stacks sampled since the last drain.
NSDictionary* summarizeNativeStacks(const peach_native_sampler::Stacks& stacks, NativeLimits limits) {
  if (stacks.empty()) return @{@"nativeSamples": @0};
  __block NSDictionary* fields = nil;
  dispatch_sync(gSymbolQueue, ^{
    if (!gSymbolizer) gSymbolizer = new peach_native_sampler::Symbolizer;
    const auto summary = peach_native_sampler::summarize(stacks, *gSymbolizer, limits.self,
      limits.inclusive, limits.stacks, limits.frames);
    fields = @{
      @"nativeSamples": @(summary.samples),
      @"topNativeSelf": nativeEntries(summary.self),
      @"topNativeInclusive": nativeEntries(summary.inclusive),
      @"topNativeStacks": nativeEntries(summary.stacks),
    };
  });
  return fields;
}

double roundMs(double seconds) { return std::round(seconds * 100000.0) / 100.0; }

NSString* utf8(const char* text) { return @(text) ?: @""; }

NSString* phaseNameString(PeachStallPhase phase);
NSString* phaseKeyString(PeachStallPhase phase);

// names a backtrace leaf first, folding repeated frames. a suspended thread's leaf is its pc;
// every other frame, and every frame backtrace() returns, is a return address.
NSArray* describeStack(const uintptr_t* pcs, uint32_t depth, bool leafIsPc) {
  NSMutableArray* stack = [NSMutableArray arrayWithCapacity:depth];
  if (!depth) return stack;
  dispatch_sync(gSymbolQueue, ^{
    if (!gSymbolizer) gSymbolizer = new peach_native_sampler::Symbolizer;
    uintptr_t lookups[peach_native_sampler::kMaxFrames];
    const uint32_t count = std::min<uint32_t>(depth, peach_native_sampler::kMaxFrames);
    for (uint32_t i = 0; i < count; ++i) lookups[i] = (i > 0 || !leafIsPc) ? pcs[i] - 1 : pcs[i];
    gSymbolizer->resolveBatch(lookups, count);
    const std::string* previous = nullptr;
    for (uint32_t i = 0; i < depth; ++i) {
      const std::string* frame = &gSymbolizer->name(pcs[i], i > 0 || !leafIsPc);
      if (frame != previous) [stack addObject:utf8(frame->c_str())];
      previous = frame;
    }
  });
  return stack;
}

// a stall with its backtrace named leaf first, or null when no turn reached the threshold.
id describeStall(const StallRecord& stall) {
  if (stall.durationSec <= 0) return NSNull.null;
  NSArray* stack = describeStack(stall.pcs, stall.depth, true);
  NSMutableDictionary* phases = [NSMutableDictionary dictionary];
  double attributed = 0, dominantSec = 0;
  NSString* dominant = @"Other";
  for (size_t p = 0; p < kPhaseCount; ++p) {
    const double sec = stall.phaseSec[p];
    attributed += sec;
    if (sec >= 0.00005) phases[phaseKeyString(static_cast<PeachStallPhase>(p))] = @(roundMs(sec));
    if (sec > dominantSec) {
      dominantSec = sec;
      dominant = phaseNameString(static_cast<PeachStallPhase>(p));
    }
  }
  const double otherSec = std::max(0.0, stall.durationSec - attributed);
  if (otherSec >= 0.00005) phases[@"otherMs"] = @(roundMs(otherSec));
  if (otherSec > dominantSec) dominant = @"Other";
  NSMutableDictionary* described = [@{
    @"startWallMs": @(stall.startWallMs),
    @"durationMs": @(roundMs(stall.durationSec)),
    @"phase": dominant,
    @"phases": phases,
    @"route": utf8(stall.route),
    @"idle": @(stall.idle),
    @"nativeStack": stack,
  } mutableCopy];
  if (stall.cpuShare >= 0) described[@"mainCpuShare"] = @(std::round(stall.cpuShare * 100) / 100);
  return described;
}

// names what ran during the main thread's unattributed time from one backtrace: the first rule
// with a matching frame wins, so work a system feature starts is charged to that feature.
struct OtherCauseRule {
  const char* cause;
  std::initializer_list<const char*> frames;
};
const OtherCauseRule kOtherCauseRules[] = {
  {"profiler", {"scheduleTraceDrain", "runTelemetrySnapshot", "SamplingProfiler", "censusHostingViews"}},
  {"heapSweep", {"scheduleHeapSweep", "_mi_thread_idle_work", "collectIdleHeap", "collectRetiredHeap"}},
  {"keyboard", {"Keyboard", "UIKB", "UIInputWindowController", "UIInputViewSet"}},
  {"navigationTransition", {"NavigationParallaxTransition", "UIPercentDrivenInteractiveTransition",
    "_UIViewControllerTransitionConductor", "UINavigationController", "_UIViewControllerTransition"}},
  {"presentation", {"UIPresentationController", "UISheetPresentationController", "presentViewController"}},
  {"textInput", {"UITextView", "UITextField", "UITextPasteController", "UITextInteraction", "PeachTextarea"}},
  {"media", {"AVPlayer", "AVFCore", "AVFAudio"}},
  {"swiftUI", {"SwiftUI", "AttributeGraph", "AGGraph"}},
  {"glass", {"Glass", "VisualEffect"}},
  {"viewInsertion", {"_addSubview:", "_didMoveFromWindow", "_willMoveToWindow", "removeFromSuperview"}},
  {"uikitLayout", {"layoutSublayersOfLayer", "layoutBelowIfNeeded", "layoutSubviews", "NSISEngine",
    "_calculatedSystemLayoutSize", "_updateConstraints"}},
  {"peachMount", {"PeachMount"}},
  {"peachFrame", {"PeachDisplayLinkTarget", "-[PeachJSC frame:]"}},
  {"gestures", {"UIGestureRecognizer", "Gestures`", "sendEvent:"}},
  {"timer", {"__NSFireTimer", "IS_CALLING_OUT_TO_A_TIMER"}},
  {"mainQueue", {"_dispatch_main_queue_callback"}},
};

NSArray* describeOtherCauses(const std::vector<OtherSample>& samples) {
  if (samples.empty()) return @[];
  constexpr size_t kRules = std::size(kOtherCauseRules);
  __block std::array<double, kRules + 1> seconds{};
  __block std::array<uint32_t, kRules + 1> turns{};
  __block std::array<const OtherSample*, kRules + 1> heaviest{};
  dispatch_sync(gSymbolQueue, ^{
    if (!gSymbolizer) gSymbolizer = new peach_native_sampler::Symbolizer;
    for (const auto& sample : samples) {
      uintptr_t lookups[peach_native_sampler::kMaxFrames];
      for (uint32_t i = 0; i < sample.depth; ++i) lookups[i] = i > 0 ? sample.pcs[i] - 1 : sample.pcs[i];
      gSymbolizer->resolveBatch(lookups, sample.depth);
      size_t matched = kRules;
      for (size_t rule = 0; rule < kRules && matched == kRules; ++rule) {
        for (uint32_t i = 0; i < sample.depth && matched == kRules; ++i) {
          const char* frame = gSymbolizer->name(sample.pcs[i], i > 0).c_str();
          for (const char* needle : kOtherCauseRules[rule].frames)
            if (std::strstr(frame, needle)) matched = rule;
        }
      }
      seconds[matched] += sample.seconds;
      ++turns[matched];
      if (!heaviest[matched] || heaviest[matched]->seconds < sample.seconds) heaviest[matched] = &sample;
    }
  });
  NSMutableArray* causes = [NSMutableArray array];
  for (size_t rule = 0; rule <= kRules; ++rule) {
    if (!turns[rule]) continue;
    [causes addObject:@{
      @"cause": rule < kRules ? @(kOtherCauseRules[rule].cause) : @"unknown",
      @"ms": @(roundMs(seconds[rule])),
      @"turns": @(turns[rule]),
      // a release build cannot name its own frames, so the heaviest backtrace goes out for offline symbols
      @"nativeStack": describeStack(heaviest[rule]->pcs, heaviest[rule]->depth, true),
    }];
  }
  [causes sortUsingDescriptors:@[[NSSortDescriptor sortDescriptorWithKey:@"ms" ascending:NO]]];
  return causes;
}

// keep the worst call even if newer calls filled the ring.
std::vector<BridgeRecord> slowBridgeCalls() {
  const size_t count = gSession.slowBridgeCount;
  std::vector<BridgeRecord> calls;
  calls.reserve(count);
  const bool evictedSlowest = gSession.slowestBridgeOrdinal > 0 &&
    gSession.slowestBridgeOrdinal <= gSession.slowBridgeTotal - count;
  if (evictedSlowest) calls.push_back(gSession.slowestBridge);
  for (size_t i = size_t(evictedSlowest); i < count; ++i)
    calls.push_back(gSession.slowBridge[(gSession.slowBridgeHead + kSlowBridgeCapacity - count + i) % kSlowBridgeCapacity]);
  return calls;
}

NSArray* describeSlowBridgeCalls(const std::vector<BridgeRecord>& calls) {
  NSMutableArray* rows = [NSMutableArray arrayWithCapacity:calls.size()];
  for (const auto& call : calls) {
    [rows addObject:@{
      @"op": utf8(call.op),
      @"bytes": @(call.bytes),
      @"durationMs": @(roundMs(call.seconds)),
      @"wallMs": @(call.wallMs),
      @"route": utf8(call.route),
      @"idle": @(call.idle),
      @"nativeStack": describeStack(call.pcs, call.depth, false),
    }];
  }
  return rows;
}

NSDictionary* describeInteractionState(const PeachInteractionState& state) {
  return @{
    @"idle": @(state.idle),
    @"touching": @(state.touching),
    @"scrolling": @(state.scrolling),
    @"sinceInputMs": state.sinceInputSec < 0 ? static_cast<id>(NSNull.null) : @(std::round(state.sinceInputSec * 1000.0)),
  };
}

NSDictionary* describeInteraction(double now) {
  return describeInteractionState(PeachDiagnosticsInteraction(now));
}

// the bridge watch sink: records crossings that passed its size or time threshold on main.
void recordSlowBridgeCall(const char* op, size_t opLength, const char* detail, size_t detailLength,
                          uint64_t bytes, double seconds) {
  if (!pthread_main_np()) return;
  char name[sizeof(BridgeRecord::op)];
  if (detailLength)
    std::snprintf(name, sizeof(name), "%.*s:%.*s", int(opLength), op, int(detailLength), detail);
  else
    std::snprintf(name, sizeof(name), "%.*s", int(opLength), op);
  const auto now = CACurrentMediaTime();
  recordBudget(now, [&](BudgetWindow& w) { noteBridgeBudget(w, name, bytes, seconds); });
  if (!gSession.active) return;
  auto& slot = gSession.slowBridge[gSession.slowBridgeHead];
  strlcpy(slot.op, name, sizeof(slot.op));
  strlcpy(slot.route, PeachDiagnosticsCurrentRouteName(), sizeof(slot.route));
  slot.bytes = bytes;
  slot.seconds = seconds;
  slot.wallMs = double(gSession.startWallMs) + roundMs(now - gSession.startMono);
  slot.idle = PeachDiagnosticsInteraction(now).idle;
  // the frames above the sink are the crossing and the javascript that made it.
  void* frames[peach_native_sampler::kMaxFrames + 1];
  const int depth = backtrace(frames, int(peach_native_sampler::kMaxFrames + 1));
  slot.depth = depth > 1 ? uint32_t(depth - 1) : 0;
  for (uint32_t i = 0; i < slot.depth; ++i) slot.pcs[i] = reinterpret_cast<uintptr_t>(frames[i + 1]);
  gSession.slowBridgeHead = (gSession.slowBridgeHead + 1) % kSlowBridgeCapacity;
  gSession.slowBridgeCount = std::min(gSession.slowBridgeCount + 1, kSlowBridgeCapacity);
  ++gSession.slowBridgeTotal;
  if (!gSession.slowestBridgeOrdinal || seconds > gSession.slowestBridge.seconds ||
      (seconds == gSession.slowestBridge.seconds && bytes > gSession.slowestBridge.bytes)) {
    gSession.slowestBridge = slot;
    gSession.slowestBridgeOrdinal = gSession.slowBridgeTotal;
  }
}

// sessions and the overlay both watch bridge crossings.
void syncBridgeSink() {
  peach::bridge_watch::sink.store(PeachProfilerActive ? recordSlowBridgeCall : nullptr, std::memory_order_relaxed);
}

void recordStall(StallRecord& stall, double startSec, double turnSec,
                 const double* phaseSeconds, size_t phaseCount, double caCommitSec) {
  stall.startWallMs = double(gSession.startWallMs) + roundMs(startSec - gSession.startMono);
  stall.startSec = startSec;
  stall.durationSec = turnSec;
  for (size_t i = 0; i < kPhaseCount; ++i) stall.phaseSec[i] = i < phaseCount ? phaseSeconds[i] : 0;
  stall.phaseSec[static_cast<size_t>(PeachStallPhase::CACommit)] += caCommitSec;
  strlcpy(stall.route, PeachDiagnosticsCurrentRouteName(), sizeof(stall.route));
  stall.idle = PeachDiagnosticsInteraction(CACurrentMediaTime()).idle;
  stall.depth = gStallWatch.take(stall.pcs);
  stall.cpuShare = gStallWatch.cpuShare();
}

void resetStallWindow() {
  gSession.turnsOver4ms = gSession.turnsOver8ms = gSession.turnsOver16ms = 0;
  gSession.otherSamples.clear();
  gSession.worstStall = StallRecord{};
  gSession.slowBridgeHead = gSession.slowBridgeCount = 0;
  gSession.slowBridgeTotal = 0;
  gSession.slowestBridgeOrdinal = 0;
  gSession.budget = BudgetWindow{};
}

JSGlobalContextRef gJSContext = nullptr;
double gJSTimeOriginMs = 0;
peach_core* gCore = nullptr;
BOOL gOverlayVisible = NO;
NSDictionary* gOverlayOptions = nil;
void (^gOverlayHandler)(BOOL visible, NSDictionary* options) = nil;
BOOL gPendingLaunchStart = NO;
NSDictionary* gPendingLaunchOptions = nil;
BOOL gPendingLaunchOverlay = NO;
int gDarwinTokenBundle = 0;
int gDarwinTokenGlobal = 0;
BOOL gInitialized = NO;
double gOverlaySelfSecThisTurn = 0;

NSString* phaseNameString(PeachStallPhase phase) {
  switch (phase) {
    case PeachStallPhase::Mount: return @"Mount";
    case PeachStallPhase::ReactCommit: return @"ReactCommit";
    case PeachStallPhase::JavaScriptTask: return @"JavaScriptTask";
    case PeachStallPhase::Markdown: return @"Markdown";
    case PeachStallPhase::Image: return @"Image";
    case PeachStallPhase::Layout: return @"Layout";
    case PeachStallPhase::CSS: return @"CSS";
    case PeachStallPhase::Text: return @"Text";
    case PeachStallPhase::CACommit: return @"CACommit";
    case PeachStallPhase::Table: return @"Table";
    case PeachStallPhase::Scroll: return @"Scroll";
    case PeachStallPhase::Input: return @"Input";
    case PeachStallPhase::Drawing: return @"Drawing";
    default: return @"Other";
  }
}

NSString* phaseKeyString(PeachStallPhase phase) {
  switch (phase) {
    case PeachStallPhase::Mount: return @"mountMs";
    case PeachStallPhase::ReactCommit: return @"reactCommitMs";
    case PeachStallPhase::JavaScriptTask: return @"jsTaskMs";
    case PeachStallPhase::Markdown: return @"markdownMs";
    case PeachStallPhase::Image: return @"imageMs";
    case PeachStallPhase::Layout: return @"layoutMs";
    case PeachStallPhase::CSS: return @"cssMs";
    case PeachStallPhase::Text: return @"textMs";
    case PeachStallPhase::CACommit: return @"caCommitMs";
    case PeachStallPhase::Table: return @"tableMs";
    case PeachStallPhase::Scroll: return @"scrollMs";
    case PeachStallPhase::Input: return @"inputMs";
    case PeachStallPhase::Drawing: return @"drawingMs";
    default: return @"otherMs";
  }
}

void corePhaseCallback(void*, peach_core_impl::CorePhase phase, bool begin) {
  const PeachStallPhase mapped = phase == peach_core_impl::CorePhase::Css
    ? PeachStallPhase::CSS : PeachStallPhase::Layout;
  static double layoutStart;
  if (mapped == PeachStallPhase::Layout && PeachWorkTrackingEnabled) {
    const double now = CACurrentMediaTime();
    if (begin) layoutStart = now;
    else if (layoutStart) {
      PeachDiagnosticWork(PeachWorkKind::Layout, now, now - layoutStart, "Yoga layout");
      layoutStart = 0;
    }
  }
  if (begin) PeachDevStallPushPhase(mapped);
  else PeachDevStallPopPhase(mapped);
}

void syncCorePhaseObserver() {
  if (!gCore) return;
  if (PeachWorkTrackingEnabled || PeachProfilerActive || PeachDevStallEnabled) {
    peach_core_impl::setCorePhaseObserver(gCore, corePhaseCallback, nullptr);
  } else {
    peach_core_impl::setCorePhaseObserver(gCore, nullptr, nullptr);
  }
}

void setJSProfilerFlag(bool active) {
  if (!gJSContext) return;
  peach::JscApiLock lock(gJSContext);
  JSStringRef key = JSStringCreateWithUTF8CString("__oneProfilerActive");
  JSValueRef flag = JSValueMakeBoolean(gJSContext, active);
  if (active && gSession.telemetry) {
    JSStringRef telemetry = JSStringCreateWithUTF8CString("telemetry");
    flag = JSValueMakeString(gJSContext, telemetry);
    JSStringRelease(telemetry);
  }
  JSObjectSetProperty(gJSContext, JSContextGetGlobalObject(gJSContext), key,
    flag, kJSPropertyAttributeNone, nullptr);
  JSStringRelease(key);
}

JSStringRef drainReactCommitsFromJS() {
  if (!gJSContext) return nullptr;
  peach::JscApiLock lock(gJSContext);
  JSObjectRef global = JSContextGetGlobalObject(gJSContext);
  JSStringRef key = JSStringCreateWithUTF8CString("__oneProfilerDrainReactCommits");
  JSValueRef fnVal = JSObjectGetProperty(gJSContext, global, key, nullptr);
  JSStringRelease(key);
  if (!fnVal || !JSValueIsObject(gJSContext, fnVal)) return nullptr;
  JSObjectRef fn = JSValueToObject(gJSContext, fnVal, nullptr);
  if (!fn || !JSObjectIsFunction(gJSContext, fn)) return nullptr;
  JSValueRef exception = nullptr;
  JSValueRef res = JSObjectCallAsFunction(gJSContext, fn, nullptr, 0, nullptr, &exception);
  if (exception || !res || !JSValueIsString(gJSContext, res)) return nullptr;
  return JSValueToStringCopy(gJSContext, res, nullptr);
}

JSStringRef takeJSCSamplingTraces(JSGlobalContextRef ctx) {
  if (!ctx) return nullptr;
  peach::JscApiLock lock(ctx);
  JSContextGroupRef group = JSContextGetGroup(ctx);
  return group ? JSContextGroupTakeSamplesFromSamplingProfiler(group) : nullptr;
}

id parseAndReleaseJSON(JSStringRef jsonRef) {
  if (!jsonRef) return nil;
  const size_t maxBytes = JSStringGetMaximumUTF8CStringSize(jsonRef);
  std::string utf8(maxBytes, '\0');
  const size_t written = JSStringGetUTF8CString(jsonRef, utf8.data(), utf8.size());
  JSStringRelease(jsonRef);
  if (written <= 1) return nil;
  NSData* data = [NSData dataWithBytesNoCopy:utf8.data() length:written - 1 freeWhenDone:NO];
  return [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
}

void appendReactCommit(NSDictionary* commit) {
  if (!gSession.reactCommits) gSession.reactCommits = [NSMutableArray array];
  if (gSession.reactCommits.count == kMaxReactCommits) [gSession.reactCommits removeObjectAtIndex:0];
  [gSession.reactCommits addObject:commit];
}

// react commit times come from performance.now; native spans read the display clock
NSArray* parseReactCommits(JSStringRef json) {
  id parsed = parseAndReleaseJSON(json);
  if (![parsed isKindOfClass:NSArray.class]) return @[];
  NSMutableArray* commits = [NSMutableArray arrayWithCapacity:[parsed count]];
  for (id commit in parsed) {
    if (![commit isKindOfClass:NSDictionary.class] || ![commit[@"startMs"] isKindOfClass:NSNumber.class]) {
      [commits addObject:commit];
      continue;
    }
    NSMutableDictionary* shifted = [commit mutableCopy];
    shifted[@"startMs"] = @([commit[@"startMs"] doubleValue] + gJSTimeOriginMs);
    [commits addObject:shifted];
  }
  return commits;
}

NSArray* capturedReactCommits() {
  if (!gSession.active || !gSession.trackReact) return @[];
  for (id commit in parseReactCommits(drainReactCommitsFromJS())) {
    if ([commit isKindOfClass:NSDictionary.class]) appendReactCommit(commit);
  }
  return gSession.reactCommits ?: @[];
}

NSNumber* nonnegativeNumber(id value) {
  if (![value isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID())
    return nil;
  const double number = [value doubleValue];
  return std::isfinite(number) && number >= 0 ? value : nil;
}

// parses and releases drained sampler batches in order, merging their traces and source urls.
NSArray* parseJSCSamplingTraces(const std::vector<JSStringRef>& batches, NSMutableDictionary* sourceURLs) {
  NSMutableArray* traces = [NSMutableArray array];
  for (JSStringRef json : batches) {
    id parsed = parseAndReleaseJSON(json);
    if ([parsed isKindOfClass:NSArray.class]) {
      [traces addObjectsFromArray:parsed];
      continue;
    }
    if (![parsed isKindOfClass:NSDictionary.class]) continue;
    NSDictionary* report = static_cast<NSDictionary*>(parsed);
    if ([report[@"sources"] isKindOfClass:NSArray.class]) {
      for (NSDictionary* source in report[@"sources"]) {
        if (![source isKindOfClass:NSDictionary.class]) continue;
        id key = source[@"sourceID"];
        id url = source[@"url"] ?: source[@"sourceURL"];
        if ([key isKindOfClass:NSNumber.class] && [url isKindOfClass:NSString.class]) sourceURLs[key] = url;
      }
    }
    if ([report[@"traces"] isKindOfClass:NSArray.class]) [traces addObjectsFromArray:report[@"traces"]];
  }
  return traces;
}

NSURL* defaultProfilerDirectory() {
  NSURL* support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
    inDomains:NSUserDomainMask].firstObject;
  NSURL* dir = [support URLByAppendingPathComponent:@"OneProfiler" isDirectory:YES];
  [NSFileManager.defaultManager createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:nil];
  return dir;
}

struct CpuNode {
  int id;
  std::string functionName;
  std::string scriptId;
  std::string url;
  std::string tier;
  bool builtin = false;
  int lineNumber;
  int columnNumber;
  uint32_t hitCount = 0;
  std::vector<int> children;
  std::unordered_map<std::string, int> childIndex;
};

struct FuncAgg {
  std::string name;
  std::string url;
  std::string tier;
  bool builtin = false;
  int line = -1;
  int column = -1;
  double selfUs = 0;
  double totalUs = 0;
  uint32_t selfSamples = 0;
  uint32_t totalSamples = 0;
};

struct JsTierCounts {
  uint32_t aot = 0;
  uint32_t interpreter = 0;
  uint32_t interpreterBuiltin = 0;
  uint32_t jit = 0;
  uint32_t host = 0;
  uint32_t native = 0;
  uint32_t regexp = 0;
  uint32_t wasm = 0;
  uint32_t unknown = 0;

  void record(const std::string& tier, bool builtin) {
    if (tier == "aot") ++aot;
    else if (tier == "interpreter") {
      ++interpreter;
      if (builtin) ++interpreterBuiltin;
    } else if (tier == "baseline" || tier == "dfg" || tier == "ftl") ++jit;
    else if (tier == "host") ++host;
    else if (tier == "native") ++native;
    else if (tier == "regexp") ++regexp;
    else if (tier == "wasm") ++wasm;
    else ++unknown;
  }

  NSDictionary* dictionary() const {
    return @{
      @"aot": @(aot),
      @"interpreter": @(interpreter),
      @"interpreterBuiltin": @(interpreterBuiltin),
      @"jit": @(jit),
      @"host": @(host),
      @"native": @(native),
      @"regexp": @(regexp),
      @"wasm": @(wasm),
      @"unknown": @(unknown),
    };
  }
};

struct BuiltCpuProfile {
  NSDictionary* cpuProfile;
  NSDictionary* jsTiers;
  NSArray* topFunctions;
  NSArray* topCallers;
  NSArray* topInterpretedFunctions;
  NSArray* traceSampleEvents;
  uint32_t sampleCount = 0;
  double totalSampledUs = 0;
};

struct TelemetryJsSummary {
  NSDictionary* jsTiers;
  NSArray* topFunctions;
  NSArray* topInterpretedFunctions;
};

NSString* strFromObj(id value) {
  return [value isKindOfClass:NSString.class] ? static_cast<NSString*>(value) : nil;
}

const char* jsTierName(NSString* category) {
  if (!category.length) return "unknown";
  if ([category isEqualToString:@"AOT"]) return "aot";
  if ([category isEqualToString:@"LLInt"]) return "interpreter";
  if ([category isEqualToString:@"Baseline"]) return "baseline";
  if ([category isEqualToString:@"DFG"]) return "dfg";
  if ([category isEqualToString:@"FTL"]) return "ftl";
  if ([category isEqualToString:@"Host"]) return "host";
  if ([category isEqualToString:@"C/C++"] || [category isEqualToString:@"C"]) return "native";
  if ([category isEqualToString:@"RegExp"]) return "regexp";
  if ([category isEqualToString:@"Wasm"] || [category isEqualToString:@"IPInt"] ||
      [category isEqualToString:@"BBQ"] || [category isEqualToString:@"OMG"]) return "wasm";
  return "unknown";
}

bool frameIsBuiltin(NSDictionary* frame) {
  id flags = frame[@"flags"];
  return [flags isKindOfClass:NSNumber.class] && ([static_cast<NSNumber*>(flags) unsignedIntValue] & 1u) != 0;
}

NSString* resolveFrameUrl(NSDictionary* frame, NSDictionary* sourceURLs, bool builtin) {
  NSString* url = strFromObj(frame[@"sourceURL"]) ?: strFromObj(frame[@"url"]);
  id source = frame[@"sourceID"];
  if (!url.length && sourceURLs && [source isKindOfClass:NSNumber.class]) url = sourceURLs[source];
  if (!url.length && builtin) url = @"(builtin)";
  return url ?: @"";
}

int parseJscPos(id value) {
  if (![value isKindOfClass:NSNumber.class]) return -1;
  const int64_t raw = [static_cast<NSNumber*>(value) longLongValue];
  if (raw <= 0 || raw >= 0x7fffffffLL) return -1;
  return int(raw - 1);
}

TelemetryJsSummary summarizeSampledFunctions(NSArray* traces, NSDictionary* sourceURLs) {
  JsTierCounts tiers{};
  std::unordered_map<std::string, FuncAgg> functions;
  std::unordered_map<std::string, FuncAgg> interpreted;
  for (NSDictionary* trace in traces) {
    if (![trace isKindOfClass:NSDictionary.class]) continue;
    NSArray* frames = [trace[@"frames"] isKindOfClass:NSArray.class] ? trace[@"frames"] : nil;
    if (!frames.count) continue;
    if ([frames[0] isKindOfClass:NSDictionary.class]) {
      NSDictionary* leaf = frames[0];
      tiers.record(jsTierName(strFromObj(leaf[@"category"])), frameIsBuiltin(leaf));
    }
    bool recordedTop = false;
    bool recordedInterpreted = false;
    for (NSUInteger i = 0; i < frames.count && (!recordedTop || !recordedInterpreted); ++i) {
      NSDictionary* frame = frames[i];
      if (![frame isKindOfClass:NSDictionary.class]) continue;
      const std::string tier = jsTierName(strFromObj(frame[@"category"]));
      const bool builtin = frameIsBuiltin(frame);
      NSString* name = strFromObj(frame[@"name"]) ?: strFromObj(frame[@"displayName"]) ?: strFromObj(frame[@"nameFromC"]);
      NSString* url = resolveFrameUrl(frame, sourceURLs, builtin);
      const int line = parseJscPos(frame[@"line"]) + 1;
      const int col = parseJscPos(frame[@"column"]) + 1;

      if (!recordedInterpreted && tier == "interpreter") {
        std::string fn = name.length ? std::string(name.UTF8String) : "(anonymous)";
        std::string shortUrl = url.length ? std::string(url.lastPathComponent.UTF8String) : "";
        std::string key = fn + "|" + shortUrl + "|" + std::to_string(line) + "|" + (builtin ? "1" : "0");
        auto& row = interpreted[key];
        if (row.name.empty()) {
          row.name = std::move(fn);
          row.url = std::move(shortUrl);
          row.tier = "interpreter";
          row.builtin = builtin;
          row.line = line;
          row.column = col;
        }
        row.totalSamples += 1;
        if (i == 0) row.selfSamples += 1;
        recordedInterpreted = true;
      }

      if (!recordedTop && name.length && ![name hasPrefix:@"("] && url.length) {
        std::string key(name.UTF8String);
        key.append("|").append(url.UTF8String).append("|").append(std::to_string(line)).append("|").append(tier);
        auto& row = functions[key];
        if (row.name.empty()) {
          row.name = name.UTF8String;
          row.url = url.lastPathComponent.UTF8String;
          row.tier = tier;
          row.builtin = builtin;
          row.line = line;
          row.column = col;
        }
        row.totalSamples += 1;
        if (i == 0) row.selfSamples += 1;
        recordedTop = true;
      }
    }
  }
  auto serializeRanked = [](const std::unordered_map<std::string, FuncAgg>& map, size_t limit) -> NSArray* {
    std::vector<const FuncAgg*> ranked;
    ranked.reserve(map.size());
    for (const auto& [_, row] : map) ranked.push_back(&row);
    const size_t count = std::min<size_t>(limit, ranked.size());
    std::partial_sort(ranked.begin(), ranked.begin() + count, ranked.end(), [](const auto* a, const auto* b) {
      if (a->totalSamples != b->totalSamples) return a->totalSamples > b->totalSamples;
      return a->selfSamples > b->selfSamples;
    });
    NSMutableArray* result = [NSMutableArray arrayWithCapacity:count];
    for (size_t i = 0; i < count; ++i) {
      const auto& row = *ranked[i];
      NSMutableDictionary* entry = [@{
        @"name": @(row.name.c_str()),
        @"url": @(row.url.c_str()),
        @"line": @(row.line),
        @"column": @(row.column),
        @"samples": @(row.totalSamples),
        @"selfSamples": @(row.selfSamples),
        @"tier": @(row.tier.c_str()),
      } mutableCopy];
      if (row.builtin) entry[@"builtin"] = @YES;
      [result addObject:entry];
    }
    return result;
  };
  return TelemetryJsSummary{
    tiers.dictionary(),
    serializeRanked(functions, 5),
    serializeRanked(interpreted, 10),
  };
}

BuiltCpuProfile buildCpuProfile(NSArray* rawTraces, NSDictionary* sourceURLs, double sessionStartSec, double sessionEndSec) {
  BuiltCpuProfile out{};
  std::vector<CpuNode> nodes;
  nodes.reserve(512);
  nodes.push_back(CpuNode{1, "(root)", "0", "", "unknown", false, -1, -1, 0, {}, {}});
  auto ensureChild = [&](int parentIdx, const std::string& fn, const std::string& scriptId,
                         const std::string& url, const std::string& tier, bool builtin,
                         int line, int col) -> int {
    std::string key;
    key.reserve(fn.size() + url.size() + tier.size() + 36);
    key.append(fn).push_back('\x1f');
    key.append(scriptId).push_back('\x1f');
    key.append(url).push_back('\x1f');
    key.append(tier).push_back('\x1f');
    key.push_back(builtin ? '1' : '0');
    key.push_back('\x1f');
    key.append(std::to_string(line)).push_back(':');
    key.append(std::to_string(col));
    auto& parent = nodes[parentIdx];
    auto it = parent.childIndex.find(key);
    if (it != parent.childIndex.end()) return it->second;
    const int nextIdx = int(nodes.size());
    const int nextId = nextIdx + 1;
    parent.children.push_back(nextId);
    parent.childIndex.emplace(std::move(key), nextIdx);
    nodes.push_back(CpuNode{nextId, fn, scriptId, url, tier, builtin, line, col, 0, {}, {}});
    return nextIdx;
  };

  const NSUInteger count = rawTraces.count;
  const int64_t durationUs = std::max<int64_t>(1, std::llround((sessionEndSec - sessionStartSec) * 1e6));

  const int idleNodeIdx = ensureChild(0, "(idle)", "0", "", "unknown", false, -1, -1);
  // JSC SamplingProfiler samples at ~1ms only while JS executes; gaps > 4ms are idle/native time.
  constexpr int64_t kMaxActiveSampleUs = 2000;
  constexpr int64_t kIdleGapThresholdUs = 4000;

  NSMutableArray* sampleIds = [NSMutableArray arrayWithCapacity:count * 2];
  NSMutableArray* timeDeltas = [NSMutableArray arrayWithCapacity:count * 2];
  NSMutableArray* traceEvents = [NSMutableArray arrayWithCapacity:std::min<NSUInteger>(count, 4000)];
  std::unordered_map<std::string, FuncAgg> agg;
  JsTierCounts tiers{};

  int64_t cursorUs = 0;
  for (NSDictionary* trace in rawTraces) {
    if (![trace isKindOfClass:NSDictionary.class]) continue;
    NSNumber* timestamp = trace[@"timestamp"];
    if (![timestamp isKindOfClass:NSNumber.class]) continue;
    // jsc's sample timestamp and the native session use the same mach absolute clock.
    const double sampleSec = timestamp.doubleValue;
    if (!(sampleSec >= sessionStartSec && sampleSec <= sessionEndSec)) continue;
    const int64_t sampleUs = std::llround((sampleSec - sessionStartSec) * 1e6);
    if (sampleUs < cursorUs) continue;
    const int64_t deltaUs = sampleUs - cursorUs;
    const int64_t activeUs = std::clamp<int64_t>(deltaUs, 1, kMaxActiveSampleUs);
    cursorUs = sampleUs;

    NSArray* frames = [trace[@"frames"] isKindOfClass:NSArray.class] ? trace[@"frames"] : nil;
    int nodeIdx = 0;
    std::unordered_set<std::string> seenInStack;
    std::string leafKey;
    NSString* leafName = @"(program)";
    std::string leafTier = "unknown";
    std::string leafUrl;
    int leafLine = -1;
    bool leafBuiltin = false;
    std::string innerJsName;
    std::string innerJsTier;

    if (frames.count == 0) {
      nodeIdx = idleNodeIdx;
      leafName = @"(idle)";
    } else {
      for (NSInteger f = NSInteger(frames.count) - 1; f >= 0; --f) {
        NSDictionary* frame = frames[f];
        if (![frame isKindOfClass:NSDictionary.class]) continue;
        NSString* rawName = strFromObj(frame[@"name"]) ?: strFromObj(frame[@"displayName"]) ?: strFromObj(frame[@"nameFromC"]);
        const std::string tier = jsTierName(strFromObj(frame[@"category"]));
        const bool builtin = frameIsBuiltin(frame);
        NSString* rawUrl = resolveFrameUrl(frame, sourceURLs, builtin);
        std::string fn = rawName.length ? std::string(rawName.UTF8String) : "(anonymous)";
        if (fn == "(anonymous)" && (tier == "native" || tier == "host")) {
          fn = "(native)";
        }
        std::string url = rawUrl.UTF8String ?: "";
        std::string scriptId = "0";
        if ([frame[@"sourceID"] isKindOfClass:NSNumber.class]) {
          scriptId = std::to_string([frame[@"sourceID"] longLongValue]);
        } else if ([frame[@"sourceID"] isKindOfClass:NSString.class]) {
          scriptId = [frame[@"sourceID"] UTF8String];
        }
        const int line = parseJscPos(frame[@"line"]);
        const int col = parseJscPos(frame[@"column"]);
        nodeIdx = ensureChild(nodeIdx, fn, scriptId, url, tier, builtin, line, col);

        std::string aggKey = fn + "|" + url + "|" + std::to_string(line) + "|" + tier + "|" + (builtin ? "1" : "0");
        if (seenInStack.insert(aggKey).second) {
          auto& entry = agg[aggKey];
          if (entry.name.empty()) {
            entry.name = fn;
            entry.url = url;
            entry.tier = tier;
            entry.builtin = builtin;
            entry.line = line >= 0 ? line + 1 : -1;
            entry.column = col >= 0 ? col + 1 : -1;
          }
          entry.totalUs += activeUs;
          entry.totalSamples += 1;
        }
        if (tier == "aot" || tier == "interpreter" || tier == "baseline" || tier == "dfg" || tier == "ftl") {
          innerJsName = fn;
          innerJsTier = tier;
        }
        if (f == 0) {
          leafKey = std::move(aggKey);
          leafName = @(fn.c_str());
          leafTier = tier;
          leafUrl = url;
          leafLine = line >= 0 ? line + 1 : -1;
          leafBuiltin = builtin;
        }
      }
      if (!leafKey.empty()) {
        auto& leaf = agg[leafKey];
        leaf.selfUs += activeUs;
        leaf.selfSamples += 1;
        tiers.record(leafTier, leafBuiltin);
      }
    }

    if (deltaUs > kIdleGapThresholdUs && nodeIdx != idleNodeIdx) {
      [sampleIds addObject:@(nodes[idleNodeIdx].id)];
      [timeDeltas addObject:@(deltaUs - activeUs)];
      [sampleIds addObject:@(nodes[nodeIdx].id)];
      [timeDeltas addObject:@(activeUs)];
    } else {
      [sampleIds addObject:@(nodes[nodeIdx].id)];
      [timeDeltas addObject:@(deltaUs)];
    }
    nodes[nodeIdx].hitCount += 1;
    if (nodeIdx != idleNodeIdx) {
      out.sampleCount += 1;
      out.totalSampledUs += activeUs;
    }

    if (traceEvents.count < 4000) {
      NSMutableDictionary* args = [@{
        @"tier": @(leafTier.c_str()),
      } mutableCopy];
      if (!leafUrl.empty()) args[@"url"] = @(leafUrl.c_str());
      if (leafLine > 0) args[@"line"] = @(leafLine);
      if (leafBuiltin) args[@"builtin"] = @YES;
      if ((leafTier == "host" || leafTier == "native") && !innerJsTier.empty()) {
        args[@"jsFrame"] = @(innerJsName.c_str());
        args[@"jsTier"] = @(innerJsTier.c_str());
      }
      [traceEvents addObject:@{
        @"name": leafName,
        @"cat": @"js.sample",
        @"ph": @"i",
        @"s": @"t",
        @"ts": @(cursorUs),
        @"pid": @(getpid()),
        @"tid": @1,
        @"args": args,
      }];
    }
  }

  NSMutableArray* serializedNodes = [NSMutableArray arrayWithCapacity:nodes.size()];
  for (const auto& node : nodes) {
    NSMutableArray* children = [NSMutableArray arrayWithCapacity:node.children.size()];
    for (int cid : node.children) [children addObject:@(cid)];
    NSMutableDictionary* callFrame = [@{
      @"functionName": @(node.functionName.c_str()),
      @"scriptId": @(node.scriptId.c_str()),
      @"url": @(node.url.c_str()),
      @"lineNumber": @(node.lineNumber),
      @"columnNumber": @(node.columnNumber),
      @"tier": @(node.tier.c_str()),
    } mutableCopy];
    if (node.builtin) callFrame[@"builtin"] = @YES;
    [serializedNodes addObject:@{
      @"id": @(node.id),
      @"callFrame": callFrame,
      @"hitCount": @(node.hitCount),
      @"children": children,
    }];
  }

  out.cpuProfile = @{
    @"nodes": serializedNodes,
    @"startTime": @0,
    @"endTime": @(durationUs),
    @"samples": sampleIds,
    @"timeDeltas": timeDeltas,
  };
  out.jsTiers = tiers.dictionary();

  std::vector<FuncAgg> ranked;
  ranked.reserve(agg.size());
  for (auto& [_, entry] : agg) ranked.push_back(entry);
  std::sort(ranked.begin(), ranked.end(), [](const FuncAgg& a, const FuncAgg& b) {
    if (a.selfUs != b.selfUs) return a.selfUs > b.selfUs;
    return a.totalUs > b.totalUs;
  });

  NSMutableArray* topFns = [NSMutableArray arrayWithCapacity:std::min<size_t>(ranked.size(), 30)];
  const double denom = std::max(1.0, out.totalSampledUs);
  auto toDict = [&](const FuncAgg& r) -> NSDictionary* {
    NSMutableDictionary* dict = [@{
      @"name": @(r.name.c_str()),
      @"url": @(r.url.c_str()),
      @"line": @(r.line),
      @"column": @(r.column),
      @"tier": @(r.tier.c_str()),
      @"selfMs": @(std::round(r.selfUs / 10.0) / 100.0),
      @"totalMs": @(std::round(r.totalUs / 10.0) / 100.0),
      @"selfSamples": @(r.selfSamples),
      @"totalSamples": @(r.totalSamples),
      @"selfPct": @(std::round((r.selfUs / denom) * 1000.0) / 10.0),
    } mutableCopy];
    if (r.builtin) dict[@"builtin"] = @YES;
    return dict;
  };
  for (size_t i = 0; i < std::min<size_t>(ranked.size(), 30); ++i) {
    [topFns addObject:toDict(ranked[i])];
  }

  NSMutableArray* topInterpreted = [NSMutableArray arrayWithCapacity:20];
  for (const auto& r : ranked) {
    if (topInterpreted.count >= 20) break;
    if (r.tier != "interpreter") continue;
    [topInterpreted addObject:toDict(r)];
  }

  std::sort(ranked.begin(), ranked.end(), [](const FuncAgg& a, const FuncAgg& b) {
    if (a.totalUs != b.totalUs) return a.totalUs > b.totalUs;
    return a.selfUs > b.selfUs;
  });
  NSMutableArray* topCallers = [NSMutableArray arrayWithCapacity:15];
  for (const auto& r : ranked) {
    if (topCallers.count >= 15) break;
    if (r.name == "(host)" || r.name == "(native)" || r.name == "(idle)") continue;
    [topCallers addObject:toDict(r)];
  }
  out.topFunctions = topFns;
  out.topCallers = topCallers;
  out.topInterpretedFunctions = topInterpreted;
  out.traceSampleEvents = traceEvents;
  return out;
}

NSArray* workWithReactRenders(NSArray* windows, NSArray* commits, double wallOriginMs) {
  if (!windows.count || !commits.count) return windows;
  NSMutableArray* enriched = [windows mutableCopy];
  NSUInteger cursor = 0;
  for (NSDictionary* commit in commits) {
    if (![commit isKindOfClass:NSDictionary.class] || ![commit[@"components"] isKindOfClass:NSArray.class]) continue;
    const double end = wallOriginMs + [commit[@"startMs"] doubleValue] + [commit[@"durationMs"] doubleValue];
    while (cursor < windows.count) {
      NSDictionary* window = windows[cursor];
      const double start = [window[@"startWallMs"] doubleValue];
      if (end < start) break;
      if (end >= start + [window[@"durationMs"] doubleValue]) { ++cursor; continue; }
      NSMutableDictionary* counts = enriched[cursor][@"renderCounts"];
      if (!counts) {
        counts = [NSMutableDictionary dictionary];
        NSMutableDictionary* row = [window mutableCopy];
        row[@"renderCounts"] = counts;
        enriched[cursor] = row;
      }
      for (NSDictionary* component in commit[@"components"]) {
        if (![component isKindOfClass:NSDictionary.class]) continue;
        NSString* name = strFromObj(component[@"name"]);
        if (!name.length) continue;
        NSArray* samples = [component[@"samples"] isKindOfClass:NSArray.class] ? component[@"samples"] : nil;
        if (!samples.count) counts[name] = @([counts[name] unsignedIntegerValue] + [component[@"count"] unsignedIntegerValue]);
        for (NSDictionary* sample in samples) {
          if (![sample isKindOfClass:NSDictionary.class]) continue;
          NSString* hook = strFromObj(sample[@"hook"]), *trigger = strFromObj(sample[@"trigger"]);
          NSString* key = [NSString stringWithFormat:@"%@%@%@%@%@", name, hook.length ? @" · " : @"",
                            hook ?: @"", trigger.length ? @" · " : @"", trigger ?: @""];
          counts[key] = @([counts[key] unsignedIntegerValue] + 1);
        }
      }
      break;
    }
  }
  return enriched;
}

NSArray* summarizeReactCommits(NSArray* rawCommits, double sessionStartSec,
                              NSMutableArray* traceEvents, size_t limit = 25) {
  struct CompAgg {
    uint32_t commits = 0;
    uint32_t renders = 0;
    double totalMs = 0;
    double maxMs = 0;
  };
  std::unordered_map<std::string, CompAgg> byComp;
  const pid_t pid = getpid();
  for (NSDictionary* commit in rawCommits) {
    if (![commit isKindOfClass:NSDictionary.class]) continue;
    if (traceEvents) {
      const double startMs = [commit[@"startMs"] doubleValue];
      const double durationMs = [commit[@"durationMs"] doubleValue];
      const double flushMs = [commit[@"flushMs"] doubleValue];
      const int64_t tsUs = std::max<int64_t>(0, int64_t(std::llround((startMs / 1000.0 - sessionStartSec) * 1e6)));
      const int64_t durUs = std::max<int64_t>(1, int64_t(std::llround(durationMs * 1e3)));
      [traceEvents addObject:@{
        @"name": @"ReactCommit",
        @"cat": @"react",
        @"ph": @"X",
        @"ts": @(tsUs),
        @"dur": @(durUs),
        @"pid": @(pid),
        @"tid": @1,
        @"args": @{
          @"commit": commit[@"commit"] ?: @0,
          @"flushMs": @(flushMs),
          @"interactionAtCommit": commit[@"interactionAtCommit"] ?: @NO,
          @"components": commit[@"components"] ?: @[],
          @"samples": commit[@"samples"] ?: @[],
        },
      }];
    }
    NSArray* comps = [commit[@"components"] isKindOfClass:NSArray.class] ? commit[@"components"] : nil;
    for (NSDictionary* c in comps) {
      if (![c isKindOfClass:NSDictionary.class]) continue;
      NSString* name = strFromObj(c[@"name"]);
      if (!name.length) continue;
      auto& entry = byComp[name.UTF8String];
      entry.commits += 1;
      entry.renders += [c[@"count"] unsignedIntValue] ?: 1;
      const double ms = [c[@"durationMs"] doubleValue];
      entry.totalMs += ms;
      NSNumber* maxMs = nonnegativeNumber(c[@"maxMs"]);
      entry.maxMs = std::max(entry.maxMs, maxMs ? maxMs.doubleValue : ms);
    }
  }
  std::vector<std::pair<std::string, CompAgg>> sorted(byComp.begin(), byComp.end());
  std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
    if (a.second.totalMs != b.second.totalMs) return a.second.totalMs > b.second.totalMs;
    return a.second.renders > b.second.renders;
  });
  const size_t count = std::min(sorted.size(), limit);
  NSMutableArray* result = [NSMutableArray arrayWithCapacity:count];
  for (size_t i = 0; i < count; ++i) {
    const auto& [name, st] = sorted[i];
    [result addObject:@{
      @"name": @(name.c_str()),
      @"commits": @(st.commits),
      @"renders": @(st.renders),
      @"totalMs": @(std::round(st.totalMs * 100.0) / 100.0),
      @"maxMs": @(std::round(st.maxMs * 100.0) / 100.0),
    }];
  }
  return result;
}

void writeJsonAtomic(NSURL* url, id object) {
  NSData* data = [NSJSONSerialization dataWithJSONObject:object options:0 error:nil];
  if (!data) return;
  [NSFileManager.defaultManager createDirectoryAtURL:url.URLByDeletingLastPathComponent
    withIntermediateDirectories:YES attributes:nil error:nil];
  [data writeToURL:url options:NSDataWritingAtomic error:nil];
}

// the default directory outlives app launches, so it keeps only the newest
// sessions; copying an unbounded history off a device outran its copy limit.
void pruneProfilerDirectory(NSURL* dir) {
  constexpr NSUInteger kKeptProfiles = 10;
  NSArray<NSURL*>* entries = [NSFileManager.defaultManager contentsOfDirectoryAtURL:dir
    includingPropertiesForKeys:nil options:0 error:nil];
  NSMutableArray<NSString*>* prefixes = [NSMutableArray array];
  for (NSURL* entry in entries) {
    NSString* name = entry.lastPathComponent;
    if (![name hasPrefix:@"one-profile-"] || ![name hasSuffix:@".summary.json"]) continue;
    [prefixes addObject:[name substringToIndex:name.length - @".summary.json".length]];
  }
  if (prefixes.count <= kKeptProfiles) return;
  [prefixes sortUsingComparator:^NSComparisonResult(NSString* a, NSString* b) {
    return [a compare:b options:NSNumericSearch];
  }];
  NSArray<NSString*>* stale = [prefixes subarrayWithRange:NSMakeRange(0, prefixes.count - kKeptProfiles)];
  for (NSURL* entry in entries) {
    NSString* name = entry.lastPathComponent;
    for (NSString* prefix in stale)
      if ([name hasPrefix:[prefix stringByAppendingString:@"."]]) {
        [NSFileManager.defaultManager removeItemAtURL:entry error:nil];
        break;
      }
  }
}

void writeCommandResult(NSString* commandId, NSDictionary* payload) {
  if (!commandId.length) return;
  NSURL* dir = defaultProfilerDirectory();
  NSURL* file = [dir URLByAppendingPathComponent:[NSString stringWithFormat:@"result-%@.json", commandId]];
  writeJsonAtomic(file, payload);
}

void handleAgentCommand() {
  NSURL* dir = defaultProfilerDirectory();
  NSURL* cmdFile = [dir URLByAppendingPathComponent:@"command.json"];
  NSData* bytes = [NSData dataWithContentsOfURL:cmdFile];
  if (!bytes.length) return;
  id parsed = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
  if (![parsed isKindOfClass:NSDictionary.class]) return;
  NSDictionary* cmd = static_cast<NSDictionary*>(parsed);
  NSString* commandId = strFromObj(cmd[@"id"]);
  NSString* action = strFromObj(cmd[@"action"]);
  if (!action.length) return;
  // remove command file once read so duplicate notifications never replay it
  [NSFileManager.defaultManager removeItemAtURL:cmdFile error:nil];

  if ([action isEqualToString:@"status"]) {
    writeCommandResult(commandId, @{@"ok": @YES, @"snapshot": PeachProfilerSnapshot(YES)});
  } else if ([action isEqualToString:@"overlay"]) {
    NSNumber* vis = cmd[@"visible"];
    const BOOL next = vis ? vis.boolValue : !PeachProfilerIsOverlayVisible();
    PeachProfilerSetOverlayVisible(next, [cmd[@"options"] isKindOfClass:NSDictionary.class] ? cmd[@"options"] : nil);
    writeCommandResult(commandId, @{@"ok": @YES, @"overlayVisible": @(PeachProfilerIsOverlayVisible())});
  } else if ([action isEqualToString:@"start"]) {
    const BOOL started = PeachProfilerStart(cmd);
    writeCommandResult(commandId, @{@"ok": @(started), @"active": @(PeachProfilerIsActive())});
  } else if ([action isEqualToString:@"stop"]) {
    NSDictionary* report = PeachProfilerStop(cmd);
    writeCommandResult(commandId, report ? @{@"ok": @YES, @"report": report} : @{@"ok": @NO, @"error": @"profiler not active"});
  } else if ([action isEqualToString:@"capture"]) {
    NSMutableDictionary* opts = [cmd mutableCopy];
    if (!opts[@"durationMs"]) opts[@"durationMs"] = @5000;
    const BOOL started = PeachProfilerStart(opts);
    if (!started) writeCommandResult(commandId, @{@"ok": @NO, @"error": @"could not start profiler"});
  }
}

void checkLaunchConfig() {
  NSDictionary<NSString*, NSString*>* env = NSProcessInfo.processInfo.environment;
  NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
  const BOOL wantsProfile = [env[@"ONE_PROFILE"] isEqualToString:@"1"] ||
    [env[@"ONE_PROFILE"] isEqualToString:@"true"] || [defaults boolForKey:@"OneProfile"];
  const BOOL wantsOverlay = [env[@"ONE_PROFILE_OVERLAY"] isEqualToString:@"1"] ||
    [env[@"ONE_PROFILE_OVERLAY"] isEqualToString:@"true"] || [defaults boolForKey:@"OneProfileOverlay"];
  if (wantsOverlay) {
    gPendingLaunchOverlay = YES;
    PeachProfilerSetOverlayVisible(YES, nil);
  }
  if (wantsProfile) {
    NSMutableDictionary* opts = [NSMutableDictionary dictionary];
    double durationSec = 0;
    if (env[@"ONE_PROFILE_DURATION"].length) durationSec = env[@"ONE_PROFILE_DURATION"].doubleValue;
    else if ([defaults objectForKey:@"OneProfileDuration"]) durationSec = [defaults doubleForKey:@"OneProfileDuration"];
    if (durationSec > 0 && std::isfinite(durationSec)) opts[@"durationMs"] = @(uint64_t(durationSec * 1000));
    if (env[@"ONE_PROFILE_OUT"].length) opts[@"outputDir"] = env[@"ONE_PROFILE_OUT"];
    if (NSString* mode = env[@"ONE_PROFILE_INTERACTIONS"] ?: [defaults stringForKey:@"OneProfileInteractions"])
      opts[@"interactions"] = mode;
    gPendingLaunchStart = YES;
    gPendingLaunchOptions = opts;
  }
}

// interaction spans (specs/one/profiler.md): each scroll, navigation, tap,
// typed change and sheet transition is measured from its trigger until it
// settles, and a window with none of them reports as idle.
enum class InteractionMode : uint8_t { Auto, Explicit, Off };
constexpr double kIdleWindowSec = 5;
constexpr double kInteractionLimitSec = 20;
constexpr double kSheetCoordinatorWaitSec = 0.25;
constexpr NSUInteger kMaxInteractionSpans = 4096;

struct InteractionStats {
  uint32_t frames = 0, dropped = 0;
  double longestFrameMs = 0, frameMs = 0, busySec = 0, worstTurnSec = 0;
  double phaseSec[static_cast<size_t>(PeachStallPhase::Count)]{};
  int worstPhase = -1;

  void frame(double deltaMs, uint32_t droppedFrames) {
    frames += 1;
    frameMs += deltaMs;
    dropped += droppedFrames;
    longestFrameMs = std::max(longestFrameMs, deltaMs);
  }
  bool turn(double turnSec, const double* phases, size_t count, double caCommitSec) {
    busySec += turnSec;
    double attributed = caCommitSec;
    double worst = caCommitSec;
    int phase = caCommitSec > 0 ? int(PeachStallPhase::CACommit) : -1;
    for (size_t i = 0; i < count; ++i) {
      phaseSec[i] += phases[i];
      attributed += phases[i];
      if (phases[i] > worst) {
        worst = phases[i];
        phase = int(i);
      }
    }
    phaseSec[size_t(PeachStallPhase::CACommit)] += caCommitSec;
    if (std::max(0.0, turnSec - attributed) > worst) phase = -1;
    if (turnSec > worstTurnSec) {
      worstTurnSec = turnSec;
      worstPhase = phase;
      return true;
    }
    return false;
  }
};

enum class InteractionEnd : uint8_t { Open, AfterTurn, NextFrame, Coordinator };

struct Interaction {
  PeachInteractionKind kind;
  peach_node node = 0;
  char route[128]{};
  char target[128]{};
  peach_interaction_source source = PEACH_INTERACTION_SOURCE_NONE;
  bool recorded = true;
  bool momentum = false;
  InteractionEnd end = InteractionEnd::Open;
  bool coordinatorAttached = false;
  uint64_t serial = 0;
  double startSec = 0;
  InteractionStats stats;
  StallRecord worstStall;
};

struct CompletedSpan {
  PeachInteractionKind kind = PeachInteractionKind::Idle;
  char route[128]{};
  char target[128]{};
  peach_interaction_source source = PEACH_INTERACTION_SOURCE_NONE;
  double startSec = 0;
  double endSec = 0;
  InteractionStats stats;
  bool hasStall = false;
  StallRecord worstStall;
};

NSString* interactionKindString(PeachInteractionKind kind) {
  switch (kind) {
    case PeachInteractionKind::Scroll: return @"scroll";
    case PeachInteractionKind::Navigate: return @"navigate";
    case PeachInteractionKind::Tap: return @"tap";
    case PeachInteractionKind::Type: return @"type";
    case PeachInteractionKind::Sheet: return @"sheet";
    case PeachInteractionKind::Idle: return @"idle";
  }
  return @"idle";
}

NSString* interactionSourceString(peach_interaction_source source) {
  switch (source) {
    case PEACH_INTERACTION_SOURCE_ONE_ID: return @"data-one-id";
    case PEACH_INTERACTION_SOURCE_ID: return @"id";
    case PEACH_INTERACTION_SOURCE_TEST_ID: return @"testID";
    default: return @"route";
  }
}

NSDictionary* interactionPhases(const InteractionStats& stats) {
  NSMutableDictionary* phases = [NSMutableDictionary dictionaryWithCapacity:kPhaseCount + 1];
  double attributed = 0;
  for (size_t i = 0; i < kPhaseCount; ++i) {
    attributed += stats.phaseSec[i];
    phases[phaseKeyString(static_cast<PeachStallPhase>(i))] = @(std::round(stats.phaseSec[i] * 100000.0) / 100.0);
  }
  phases[@"otherMs"] = @(std::round(std::max(0.0, stats.busySec - attributed) * 100000.0) / 100.0);
  return phases;
}

NSDictionary* describeSpan(const CompletedSpan& span, double wallOriginMs, bool includeStallStack) {
  const double durationSec = std::max(0.001, span.endSec - span.startSec);
  const auto& stats = span.stats;
  NSMutableDictionary* dict = [@{
    @"kind": interactionKindString(span.kind),
    @"route": span.route[0] ? utf8(span.route) : @"unknown",
    @"startWallMs": @(uint64_t(std::max(0.0, wallOriginMs + span.startSec * 1000.0))),
    @"durationMs": @(std::round(durationSec * 100000.0) / 100.0),
    @"frames": @(stats.frames),
    // a span starts partway through a frame, so its rate comes from the frame intervals it saw
    @"fps": @(stats.frameMs > 0 ? std::round(stats.frames * 10000.0 / stats.frameMs) / 10.0 : 0.0),
    @"droppedFrames": @(stats.dropped),
    @"longestFrameMs": @(std::round(stats.longestFrameMs * 100.0) / 100.0),
    @"mainThreadBusyMs": @(std::round(stats.busySec * 100000.0) / 100.0),
    @"phases": interactionPhases(stats),
  } mutableCopy];
  if (span.target[0]) {
    dict[@"target"] = utf8(span.target);
    dict[@"targetSource"] = interactionSourceString(span.source);
  }
  if (includeStallStack && span.hasStall) {
    dict[@"worstStall"] = describeStall(span.worstStall);
  } else if (stats.worstTurnSec > 0) {
    NSString* worstPhase = stats.worstPhase < 0 ? @"Other" : phaseNameString(static_cast<PeachStallPhase>(stats.worstPhase));
    dict[@"worstStall"] = @{
      @"durationMs": @(std::round(stats.worstTurnSec * 100000.0) / 100.0),
      @"phase": worstPhase,
    };
  }
  return dict;
}

struct InteractionSpans {
  std::vector<CompletedSpan> spans;

  NSArray* describe(double wallOriginMs) const {
    if (spans.empty()) return @[];
    NSMutableArray<NSDictionary*>* result = [NSMutableArray arrayWithCapacity:spans.size()];
    for (const auto& span : spans) [result addObject:describeSpan(span, wallOriginMs, true)];
    return result;
  }
};

InteractionMode gInteractionMode = InteractionMode::Auto;
std::vector<Interaction> gInteractions;
InteractionStats gIdle;
double gIdleStartSec = 0;
double gLastFrameIntervalSec = 1.0 / 60.0;
uint64_t gInteractionSerial = 0;
InteractionSpans gInteractionSpans;
// the overlay shows the latest span whether or not a session records them; kept as POD off-path from CADisplayLink.
CompletedSpan gLastInteractionSpanRecord;
bool gHasLastInteractionSpan = false;

bool gForeground = false;

bool trackingInteractions() {
  return gForeground && (gSession.active || gOverlayVisible) && gInteractionMode != InteractionMode::Off;
}

void appendInteractionSpan(PeachInteractionKind kind, const char* route, const char* target,
                           peach_interaction_source source, double startSec, double endSec,
                           const InteractionStats& stats, const StallRecord* stall = nullptr) {
  CompletedSpan span;
  span.kind = kind;
  strlcpy(span.route, (route && *route) ? route : "unknown", sizeof(span.route));
  if (target && *target) strlcpy(span.target, target, sizeof(span.target));
  span.source = source;
  span.startSec = startSec;
  span.endSec = endSec;
  span.stats = stats;
  if (stall && stall->durationSec > 0) {
    span.hasStall = true;
    span.worstStall = *stall;
  }
  gLastInteractionSpanRecord = span;
  gHasLastInteractionSpan = true;
  if (!gSession.active || gInteractionSpans.spans.size() >= kMaxInteractionSpans) return;
  gInteractionSpans.spans.push_back(std::move(span));
}

void resetIdleWindow(double now) {
  gIdle = InteractionStats{};
  gIdleStartSec = now;
}

void finishInteraction(size_t index, double endSec) {
  Interaction interaction = std::move(gInteractions[index]);
  gInteractions.erase(gInteractions.begin() + index);
  resetIdleWindow(endSec);
  const bool brief = interaction.kind == PeachInteractionKind::Tap || interaction.kind == PeachInteractionKind::Type;
  // a tap or keystroke that presents within one frame did no work worth a span
  if (!interaction.recorded || (brief && endSec - interaction.startSec <= gLastFrameIntervalSec * 1.5)) return;
  appendInteractionSpan(interaction.kind, interaction.route, interaction.target, interaction.source,
                        interaction.startSec, endSec, interaction.stats, &interaction.worstStall);
}

void resetInteractions(NSDictionary* options) {
  NSString* mode = strFromObj(options[@"interactions"]);
  gInteractionMode = [mode isEqualToString:@"off"] ? InteractionMode::Off
    : [mode isEqualToString:@"explicit"] ? InteractionMode::Explicit : InteractionMode::Auto;
  gInteractions.clear();
  gInteractionSpans = {};
  resetIdleWindow(CACurrentMediaTime());
}

InteractionSpans drainInteractionSpans() {
  return std::exchange(gInteractionSpans, {});
}

// keep frames already measured when a capture or gesture is interrupted.
void flushInteractions(double now) {
  while (!gInteractions.empty()) finishInteraction(gInteractions.size() - 1, now);
}

void copyResolvedTarget(peach_core* core, peach_node node, char* out, size_t capacity,
                        peach_interaction_source* source) {
  *source = PEACH_INTERACTION_SOURCE_NONE;
  out[0] = '\0';
  if (!core || !node || capacity == 0) return;
  size_t length = 0;
  *source = peach_interaction_target(core, node, out, capacity - 1, &length);
  if (*source == PEACH_INTERACTION_SOURCE_NONE || *source == PEACH_INTERACTION_SOURCE_IGNORED ||
      length >= capacity) {
    out[0] = '\0';
    return;
  }
  out[length] = '\0';
}

Interaction* openInteraction(PeachInteractionKind kind, peach_node node) {
  for (auto& interaction : gInteractions)
    if (interaction.kind == kind && interaction.node == node) return &interaction;
  return nullptr;
}

Interaction& beginInteraction(PeachInteractionKind kind, peach_core* core, peach_node node, const char* route,
                              const char* role) {
  Interaction interaction{};
  interaction.kind = kind;
  interaction.node = node;
  interaction.startSec = CACurrentMediaTime();
  interaction.serial = ++gInteractionSerial;
  const char* currentRoute = (route && *route) ? route : PeachDiagnosticsCurrentRouteName();
  strlcpy(interaction.route, (currentRoute && *currentRoute) ? currentRoute : "unknown", sizeof(interaction.route));
  copyResolvedTarget(core, node, interaction.target, sizeof(interaction.target), &interaction.source);
  const bool element = kind == PeachInteractionKind::Scroll || kind == PeachInteractionKind::Tap ||
    kind == PeachInteractionKind::Type;
  if (interaction.source == PEACH_INTERACTION_SOURCE_IGNORED) interaction.recorded = false;
  else if (element && gInteractionMode == InteractionMode::Explicit)
    interaction.recorded = interaction.source == PEACH_INTERACTION_SOURCE_ONE_ID;
  if (!interaction.target[0])
    std::snprintf(interaction.target, sizeof(interaction.target), "%s:%s", interaction.route, role);
  gInteractions.push_back(std::move(interaction));
  resetIdleWindow(gInteractions.back().startSec);
  return gInteractions.back();
}

UIViewController* topPresentedController() {
  UIWindow* key = nil;
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if (![scene isKindOfClass:UIWindowScene.class]) continue;
    for (UIWindow* window in static_cast<UIWindowScene*>(scene).windows)
      if (window.isKeyWindow) key = window;
  }
  UIViewController* top = key.rootViewController;
  while (top.presentedViewController) top = top.presentedViewController;
  return top;
}

// a sheet settles when UIKit finishes its transition; one that finds no
// transition in flight changed without animation
void settleSheet(Interaction& interaction, double now) {
  if (interaction.coordinatorAttached) return;
  id<UIViewControllerTransitionCoordinator> coordinator = topPresentedController().transitionCoordinator;
  if (!coordinator) {
    if (now - interaction.startSec >= kSheetCoordinatorWaitSec) interaction.end = InteractionEnd::NextFrame;
    return;
  }
  interaction.coordinatorAttached = true;
  const uint64_t serial = interaction.serial;
  [coordinator animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext>) {
    for (auto& open : gInteractions)
      if (open.serial == serial) open.end = InteractionEnd::NextFrame;
  }];
}

void interactionFrame(double now, double intervalSec, double deltaMs, uint32_t dropped) {
  if (intervalSec > 0) gLastFrameIntervalSec = intervalSec;
  for (size_t i = gInteractions.size(); i-- > 0;) {
    auto& interaction = gInteractions[i];
    interaction.stats.frame(deltaMs, dropped);
    if (interaction.end == InteractionEnd::Coordinator) settleSheet(interaction, now);
    if (interaction.end == InteractionEnd::NextFrame || now - interaction.startSec >= kInteractionLimitSec)
      finishInteraction(i, now);
  }
  if (!gInteractions.empty()) return;
  // input that opened no span, such as a drag that scrolled nothing, still breaks the idle window
  if (!PeachDiagnosticsInteraction(now).idle) {
    resetIdleWindow(now);
    return;
  }
  gIdle.frame(deltaMs, dropped);
  if (now - gIdleStartSec < kIdleWindowSec) return;
  appendInteractionSpan(PeachInteractionKind::Idle, PeachDiagnosticsCurrentRouteName(), nullptr,
                        PEACH_INTERACTION_SOURCE_NONE, gIdleStartSec, now, gIdle);
  resetIdleWindow(now);
}

void interactionTurn(double startSec, double turnSec, const double* phases, size_t count,
                     double caCommitSec, const StallRecord* stall) {
  for (auto& interaction : gInteractions) {
    if (interaction.stats.turn(turnSec, phases, count, caCommitSec) &&
        gSession.active && interaction.recorded && turnSec >= kInteractionPhaseSec) {
      auto& worst = interaction.worstStall;
      if (stall) worst = *stall;
      else {
        recordStall(worst, startSec, turnSec, phases, count, caCommitSec);
        stall = &worst;
      }
    }
    if (interaction.end == InteractionEnd::AfterTurn) interaction.end = InteractionEnd::NextFrame;
  }
  if (gInteractions.empty()) gIdle.turn(turnSec, phases, count, caCommitSec);
}

}  // namespace

void PeachProfilerSetForeground(bool active, double now) {
  if (!active) {
    if (PeachProfilerActive) PeachProfilerRecordInteractionTime(now);
    flushInteractions(now);
  } else {
    resetIdleWindow(now);
    gBudgetAt = now;
    gCommitsThisFrame = 0;
  }
  gForeground = active;
}

void PeachProfilerInit(void) {
  if (gInitialized) return;
  gInitialized = YES;
  NSString* bundleId = NSBundle.mainBundle.bundleIdentifier ?: @"dev.one.app";
  NSString* scopedName = [@"dev.one.profiler.command." stringByAppendingString:bundleId];
  notify_register_dispatch(scopedName.UTF8String, &gDarwinTokenBundle, dispatch_get_main_queue(), ^(int) {
    handleAgentCommand();
  });
  notify_register_dispatch("dev.one.profiler.command", &gDarwinTokenGlobal, dispatch_get_main_queue(), ^(int) {
    handleAgentCommand();
  });
  PeachProfilerInstallOverlay();
  checkLaunchConfig();
}

void PeachProfilerAttachRuntime(JSGlobalContextRef context, peach_core* core, double timeOriginMs) {
  gJSContext = context;
  gJSTimeOriginMs = timeOriginMs;
  gCore = core;
  syncCorePhaseObserver();
  if (gSession.active) {
    if (gSession.trackReact) setJSProfilerFlag(true);
    if (gSession.sampleJs && !gSession.samplingEnabled && gJSContext) {
      peach::JscApiLock lock(gJSContext);
      if (JSContextGroupRef group = JSContextGetGroup(gJSContext)) {
        gSession.samplingEnabled = JSContextGroupEnableSamplingProfiler(group);
      }
    }
  }
  if (gPendingLaunchOverlay) {
    gPendingLaunchOverlay = NO;
    PeachProfilerSetOverlayVisible(YES, nil);
  }
  if (gPendingLaunchStart) {
    NSDictionary* opts = gPendingLaunchOptions;
    gPendingLaunchStart = NO;
    gPendingLaunchOptions = nil;
    PeachProfilerStart(opts);
  }
}

void PeachProfilerDetachRuntime(JSGlobalContextRef context, peach_core* core) {
  if (gCore == core && gCore) {
    peach_core_impl::setCorePhaseObserver(gCore, nullptr, nullptr);
    gCore = nullptr;
  }
  if (gJSContext == context) {
    if (gSession.active && gSession.samplingEnabled && gJSContext) {
      peach::JscApiLock lock(gJSContext);
      if (JSContextGroupRef group = JSContextGetGroup(gJSContext))
        JSContextGroupDisableSamplingProfiler(group);
      gSession.samplingEnabled = false;
    }
    gJSContext = nullptr;
  }
}

BOOL PeachProfilerHandleURL(NSURL* url) {
  if (!url || ![url.host isEqualToString:@"__one_profiler"]) return NO;
  NSURLComponents* comps = [NSURLComponents componentsWithURL:url resolvingAgainstBaseURL:NO];
  NSMutableDictionary* params = [NSMutableDictionary dictionary];
  for (NSURLQueryItem* item in comps.queryItems) {
    if (item.name.length && item.value) params[item.name] = item.value;
  }
  NSString* action = [url.path stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"/"]];
  dispatch_async(dispatch_get_main_queue(), ^{
    if ([action isEqualToString:@"start"] || [action isEqualToString:@"capture"]) {
      NSMutableDictionary* opts = [NSMutableDictionary dictionary];
      if (params[@"duration"]) opts[@"durationMs"] = @(uint64_t([params[@"duration"] doubleValue] * 1000));
      if (params[@"durationMs"]) opts[@"durationMs"] = @([params[@"durationMs"] longLongValue]);
      if (params[@"out"]) opts[@"outputDir"] = params[@"out"];
      if (params[@"id"]) opts[@"id"] = params[@"id"];
      if ([params[@"diagnose"] isEqualToString:@"1"]) opts[@"diagnose"] = @YES;
      if (!PeachProfilerStart(opts) && params[@"id"])
        writeCommandResult(params[@"id"], @{@"ok": @NO, @"error": @"A profile capture is already running."});
    } else if ([action isEqualToString:@"stop"]) {
      PeachProfilerStop(params[@"id"] ? @{@"id": params[@"id"]} : nil);
    } else if ([action isEqualToString:@"overlay"]) {
      NSString* vis = params[@"visible"];
      BOOL next = !PeachProfilerIsOverlayVisible();
      if ([vis isEqualToString:@"1"] || [vis isEqualToString:@"true"]) next = YES;
      else if ([vis isEqualToString:@"0"] || [vis isEqualToString:@"false"]) next = NO;
      PeachProfilerSetOverlayVisible(next, nil);
    }
  });
  return YES;
}

BOOL PeachProfilerIsActive(void) { return gSession.active ? YES : NO; }
BOOL PeachProfilerIsRecordingCapture(void) { return gSession.active && !gSession.telemetry; }

void PeachProfilerRecordInteractionTime(double now) {
  if (!gForeground || now <= gBudgetAt) return;
  const double idleAt = PeachDiagnosticsInteraction(now).idleAt;
  const auto addTime = [&](BudgetWindow& window, double start, double end) {
    const double split = std::clamp(idleAt, start, end);
    window.interaction.wallSec += split - start;
    window.idle.wallSec += end - split;
  };
  if (gSession.active) addTime(gSession.budget, gBudgetAt, now);
  for (double start = std::max(gBudgetAt, std::floor(now) - double(kBudgetSeconds - 1)); start < now;) {
    const int64_t second = int64_t(std::floor(start));
    const double end = std::min(now, double(second + 1));
    addTime(budgetBucket(second), start, end);
    start = end;
  }
  gBudgetAt = now;
}

BOOL PeachProfilerStart(NSDictionary* options) {
  if (!NSThread.isMainThread) {
    __block BOOL started = NO;
    dispatch_sync(dispatch_get_main_queue(), ^{ started = PeachProfilerStart(options); });
    return started;
  }
  const bool telemetry = [options[@"telemetry"] boolValue];
  const bool diagnose = [options[@"diagnose"] boolValue];
  NSDictionary* telemetryOptions = telemetry ? [options copy] : nil;
  if (gSession.active) {
    if (diagnose && !gSession.telemetry) return NO;
    if (!gSession.telemetry || telemetry) return gSession.telemetry == telemetry;
    if (diagnose) telemetryOptions = gSession.telemetryOptions;
    PeachProfilerStop(nil);
  }

  const double startMono = CACurrentMediaTime();
  if (PeachProfilerActive) PeachProfilerRecordInteractionTime(startMono);
  else startBudgetClock(startMono);
  const uint64_t token = gSession.sessionToken + 1;
  gSession = SessionState{};
  gSession.active = true;
  gSession.telemetry = telemetry;
  gSession.diagnose = diagnose;
  gSession.telemetryOptions = telemetryOptions;
  gSession.sessionToken = token;
  // rolling telemetry keeps frame and phase counters without continuous stack sampling unless requested.
  gSession.sampleJs = options[@"sampleJs"] ? [options[@"sampleJs"] boolValue] : !telemetry;
  gSession.trackReact = options[@"react"] ? [options[@"react"] boolValue] : YES;
  gSession.outputDir = strFromObj(options[@"outputDir"]);
  gSession.filePrefix = strFromObj(options[@"prefix"]);
  gSession.commandId = strFromObj(options[@"id"]);
  gSession.startMono = startMono;
  gSession.startWallMs = uint64_t(NSDate.date.timeIntervalSince1970 * 1000.0);
  if (telemetry) startDeviceConditions();
  resetInteractions(options);
  if (!telemetry) {
    gSession.spans.reserve(4096);
    gSession.frames.reserve(512);
    gSession.turns.reserve(1024);
    if ([options[@"completionDeadlines"] boolValue]) {
      if (UIWindow* window = activeWindow()) {
        gSession.completionDeadlines.reserve(512);
        UIUpdateLink* link = [UIUpdateLink updateLinkForView:window];
        [link addActionToPhase:UIUpdateActionPhase.afterCATransactionCommit handler:^(UIUpdateLink*, UIUpdateInfo* info) {
          const double now = CACurrentMediaTime();
          const double deadline = info.completionDeadlineTime;
          if (deadline > 0 && std::isfinite(deadline) && gSession.completionDeadlines.size() < kMaxTurns)
            gSession.completionDeadlines.emplace_back(now, (deadline - now) * 1000);
        }];
        gSession.completionLink = link;
        link.enabled = YES;
      }
    }
  }

  if (gSession.sampleJs && gJSContext) {
    if (JSStringRef traces = takeJSCSamplingTraces(gJSContext)) JSStringRelease(traces);
    peach::JscApiLock lock(gJSContext);
    if (JSContextGroupRef group = JSContextGetGroup(gJSContext)) {
      gSession.samplingEnabled = JSContextGroupEnableSamplingProfiler(group);
    }
  }
  if (gSession.trackReact && gJSContext) {
    if (JSStringRef commits = drainReactCommitsFromJS()) JSStringRelease(commits);
    setJSProfilerFlag(true);
  }

  PeachProfilerActive = true;
  PeachDiagnosticCaptureWork(startMono);
  PeachDiagnosticsEnableProfilerHooks(true, gOverlayVisible || !telemetry);
  syncCorePhaseObserver();
  gStallWatch.start(kWatchStallSec, &PeachStallPhaseAttributed);
  syncBridgeSink();
  if (!telemetry) {
    gNativeSampler.start(1000);
    gNativeSampler.drain();
  }

  const double durationMs = [options[@"durationMs"] isKindOfClass:NSNumber.class]
    ? [options[@"durationMs"] doubleValue] : 0;
  if (!telemetry && durationMs > 0 && std::isfinite(durationMs)) {
    NSString* cmdId = gSession.commandId;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(durationMs * NSEC_PER_MSEC)),
      dispatch_get_main_queue(), ^{
        if (!gSession.active || gSession.sessionToken != token) return;
        NSDictionary* report = PeachProfilerStop(cmdId ? @{@"id": cmdId} : nil);
        if (cmdId.length && report) {
          writeCommandResult(cmdId, @{@"ok": @YES, @"report": report});
        }
      });
  }
  return YES;
}

NSDictionary* PeachProfilerStop(NSDictionary* options) {
  if (!NSThread.isMainThread) {
    __block NSDictionary* report = nil;
    dispatch_sync(dispatch_get_main_queue(), ^{ report = PeachProfilerStop(options); });
    return report;
  }
  if (!gSession.active) return nil;

  const double endMono = CACurrentMediaTime();
  gSession.completionLink.enabled = NO;
  gSession.completionLink = nil;
  // stop sampling before reading JSC traces or snapshotting views so teardown
  // itself never appears in the captured native stacks or stall list.
  gNativeSampler.stop();
  gStallWatch.stop();
  const auto capturedWork = PeachDiagnosticTakeCapturedWork(endMono, false);
  PeachProfilerRecordInteractionTime(endMono);
  if (!gSession.telemetry) censusHostingViews(endMono);
  const double durationSec = std::max(0.001, endMono - gSession.startMono);
  const double durationMs = durationSec * 1000.0;
  const double wallOriginMs = double(gSession.startWallMs) - gSession.startMono * 1000.0;

  NSArray* rawTraces = @[];
  NSMutableDictionary* sourceURLs = [NSMutableDictionary dictionary];
  for (JSStringRef batch : std::exchange(gSession.traceBatches, {})) JSStringRelease(batch);
  if (gSession.sampleJs && gSession.samplingEnabled && gJSContext) {
    if (!gSession.telemetry) {
      if (JSStringRef traces = takeJSCSamplingTraces(gJSContext)) rawTraces = parseJSCSamplingTraces({traces}, sourceURLs);
    }
    peach::JscApiLock lock(gJSContext);
    if (JSContextGroupRef group = JSContextGetGroup(gJSContext)) {
      JSContextGroupDisableSamplingProfiler(group);
    }
    gSession.samplingEnabled = false;
  }
  NSArray* rawReactCommits = capturedReactCommits();
  gSession.reactCommits = nil;
  if (gSession.trackReact) setJSProfilerFlag(false);

  flushInteractions(endMono);
  const InteractionSpans capturedSpans = drainInteractionSpans();
  gSession.active = false;
  if (gSession.telemetry) {
    const std::lock_guard lock(gDeviceConditionsMutex);
    gDeviceConditions.reset();
  }
  const auto nativeStacks = gNativeSampler.drain();
  PeachProfilerActive = gOverlayVisible ? true : false;
  syncBridgeSink();
  PeachDiagnosticsEnableProfilerHooks(PeachProfilerActive, gOverlayVisible);
  syncCorePhaseObserver();

  if (gSession.telemetry) return nil;
  NSArray* workWindows = PeachDiagnosticDescribeCapturedWork(capturedWork.get());
  NSArray* spans = capturedSpans.describe(wallOriginMs);
  BuiltCpuProfile cpu = buildCpuProfile(rawTraces, sourceURLs, gSession.startMono, endMono);

  NSMutableArray* traceEvents = [NSMutableArray arrayWithCapacity:
    gSession.spans.size() + gSession.frames.size() + gSession.turns.size() +
    gSession.hostFrames.size() + cpu.traceSampleEvents.count + 16];
  const pid_t pid = getpid();
  [traceEvents addObject:@{
    @"name": @"thread_name", @"ph": @"M", @"pid": @(pid), @"tid": @1,
    @"args": @{@"name": @"Main / JS Thread"},
  }];
  for (const auto& span : gSession.spans) {
    const int64_t tsUs = std::max<int64_t>(0, int64_t(std::llround((span.startSec - gSession.startMono) * 1e6)));
    const int64_t durUs = std::max<int64_t>(1, int64_t(std::llround(span.durationSec * 1e6)));
    [traceEvents addObject:@{
      @"name": phaseNameString(span.phase),
      @"cat": @"native.phase",
      @"ph": @"X",
      @"ts": @(tsUs),
      @"dur": @(durUs),
      @"pid": @(pid),
      @"tid": @1,
    }];
  }
  for (const auto& turn : gSession.turns) {
    const int64_t tsUs = std::max<int64_t>(0, int64_t(std::llround((turn.startSec - gSession.startMono) * 1e6)));
    const int64_t durUs = std::max<int64_t>(1, int64_t(std::llround(turn.durationSec * 1e6)));
    [traceEvents addObject:@{
      @"name": @"MainRunLoopBusy",
      @"cat": @"runloop",
      @"ph": @"X",
      @"ts": @(tsUs),
      @"dur": @(durUs),
      @"pid": @(pid),
      @"tid": @1,
    }];
    if (turn.caCommitSec > 0.00005) {
      const int64_t caDurUs = std::max<int64_t>(1, int64_t(std::llround(turn.caCommitSec * 1e6)));
      [traceEvents addObject:@{
        @"name": @"CACommit",
        @"cat": @"native.phase",
        @"ph": @"X",
        @"ts": @(tsUs + durUs),
        @"dur": @(caDurUs),
        @"pid": @(pid),
        @"tid": @1,
      }];
    }
  }
  for (const auto& [start, end] : gSession.hostFrames) {
    const int64_t ts = std::llround((start - gSession.startMono) * 1e6);
    const int64_t dur = std::max<int64_t>(1, std::llround((end - start) * 1e6));
    [traceEvents addObject:@{
      @"name": @"HostFrame", @"cat": @"host.frame", @"ph": @"X",
      @"ts": @(ts), @"dur": @(dur), @"pid": @(pid), @"tid": @1,
    }];
  }
  for (const auto& frame : gSession.frames) {
    const int64_t tsUs = std::max<int64_t>(0, int64_t(std::llround((frame.timestampSec - gSession.startMono) * 1e6)));
    [traceEvents addObject:@{
      @"name": frame.dropped ? @"DroppedFrames" : @"Frame",
      @"cat": @"frame",
      @"ph": @"i",
      @"s": @"t",
      @"ts": @(tsUs),
      @"pid": @(pid),
      @"tid": @1,
      @"args": @{
        @"deltaMs": @(std::round(frame.deltaSec * 100000.0) / 100.0),
        @"intervalMs": @(std::round(frame.intervalSec * 100000.0) / 100.0),
        @"dropped": @(frame.dropped),
      },
    }];
  }
  for (const auto& [time, slackMs] : gSession.completionDeadlines) {
    [traceEvents addObject:@{
      @"name": @"CACommitDeadline", @"cat": @"native.phase", @"ph": @"i", @"s": @"t",
      @"ts": @(std::llround((time - gSession.startMono) * 1e6)),
      @"pid": @(pid), @"tid": @1, @"args": @{@"slackMs": @(slackMs)},
    }];
  }
  [traceEvents addObject:@{
    @"name": @"thread_name", @"ph": @"M", @"pid": @(pid), @"tid": @2,
    @"args": @{@"name": @"Interactions"},
  }];
  for (NSDictionary* span in spans) {
    const double startMs = [span[@"startWallMs"] doubleValue] - double(gSession.startWallMs);
    [traceEvents addObject:@{
      @"name": [NSString stringWithFormat:@"%@ %@", span[@"kind"], span[@"target"] ?: span[@"route"]],
      @"cat": @"interaction",
      @"ph": @"X",
      @"ts": @(std::max<int64_t>(0, std::llround(startMs * 1000.0))),
      @"dur": @(std::llround([span[@"durationMs"] doubleValue] * 1000.0)),
      @"pid": @(pid),
      @"tid": @2,
      @"args": span,
    }];
  }
  NSArray* topReactComponents = summarizeReactCommits(rawReactCommits, gSession.startMono, traceEvents);
  [traceEvents addObjectsFromArray:cpu.traceSampleEvents];

  double attributedSec = 0;
  NSMutableDictionary* phases = [NSMutableDictionary dictionary];
  for (size_t i = 0; i < kPhaseCount; ++i) {
    const double ms = gSession.phaseSec[i] * 1000.0;
    attributedSec += gSession.phaseSec[i];
    phases[phaseKeyString(static_cast<PeachStallPhase>(i))] = @(std::round(ms * 100.0) / 100.0);
  }
  const double totalBusyMs = (gSession.totalBusySec + gSession.totalCaCommitSec) * 1000.0;
  const double otherMs = std::max(0.0, totalBusyMs - attributedSec * 1000.0);
  phases[@"otherMs"] = @(std::round(otherMs * 100.0) / 100.0);

  const double jsMs = (gSession.phaseSec[static_cast<size_t>(PeachStallPhase::JavaScriptTask)] +
    gSession.phaseSec[static_cast<size_t>(PeachStallPhase::ReactCommit)]) * 1000.0;
  const double nativeMs = std::max(0.0, totalBusyMs - jsMs);
  const double fps = gSession.frameCount > 0 ? double(gSession.frameCount) / durationSec : 0.0;

  NSURL* dir = gSession.outputDir.length
    ? [NSURL fileURLWithPath:gSession.outputDir isDirectory:YES]
    : defaultProfilerDirectory();
  NSString* prefix = gSession.filePrefix.length
    ? gSession.filePrefix
    : [NSString stringWithFormat:@"one-profile-%llu", gSession.startWallMs];
  NSURL* cpuURL = [dir URLByAppendingPathComponent:[prefix stringByAppendingString:@".cpuprofile"]];
  NSURL* traceURL = [dir URLByAppendingPathComponent:[prefix stringByAppendingString:@".trace.json"]];
  NSURL* summaryURL = [dir URLByAppendingPathComponent:[prefix stringByAppendingString:@".summary.json"]];

  NSString* bundleId = NSBundle.mainBundle.bundleIdentifier ?: @"";
  NSString* build = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"0";
  NSString* uuid = PeachDiagnosticsExecutableUUID() ?: @"";

  NSMutableDictionary* report = [@{
    @"schema": @1,
    @"bundleId": bundleId,
    @"build": build,
    @"executableUUID": uuid,
    @"route": PeachDiagnosticsCurrentRoute() ?: @"unknown",
    @"startWallMs": @(gSession.startWallMs),
    @"durationMs": @(std::round(durationMs * 100.0) / 100.0),
    @"frames": @(gSession.frameCount),
    @"droppedFrames": @(gSession.droppedFrames),
    @"fps": @(std::round(fps * 10.0) / 10.0),
    @"longestFrameMs": @(std::round(gSession.longestFrameMs * 100.0) / 100.0),
    @"mainThreadBusyMs": @(std::round(totalBusyMs * 100.0) / 100.0),
    @"mainThreadBusyPct": @(std::round((totalBusyMs / durationMs) * 1000.0) / 10.0),
    @"jsMs": @(std::round(jsMs * 100.0) / 100.0),
    @"nativeMs": @(std::round(nativeMs * 100.0) / 100.0),
    @"phases": phases,
    @"jsSamples": @(cpu.sampleCount),
    @"jsTiers": cpu.jsTiers ?: @{},
    @"topJsFunctions": cpu.topFunctions ?: @[],
    @"topJsCallers": cpu.topCallers ?: @[],
    @"topInterpretedJsFunctions": cpu.topInterpretedFunctions ?: @[],
    @"reactCommits": @(rawReactCommits.count),
    @"topReactComponents": topReactComponents ?: @[],
    @"turnsOver4ms": @(gSession.turnsOver4ms),
    @"turnsOver8ms": @(gSession.turnsOver8ms),
    @"turnsOver16ms": @(gSession.turnsOver16ms),
    @"otherCauses": describeOtherCauses(gSession.otherSamples),
    @"worstStall": describeStall(gSession.worstStall),
    @"slowBridgeCalls": describeSlowBridgeCalls(slowBridgeCalls()),
    @"slowBridgeTotal": @(gSession.slowBridgeTotal),
    @"budget": describeBudget(gSession.budget),
    @"spans": spans,
    @"workWindows": workWithReactRenders(workWindows, rawReactCommits, gSession.startWallMs - gSession.startMono * 1000),
    @"files": @{
      @"cpuprofile": cpuURL.path ?: @"",
      @"trace": traceURL.path ?: @"",
      @"summary": summaryURL.path ?: @"",
    },
  } mutableCopy];
  [report addEntriesFromDictionary:summarizeNativeStacks(nativeStacks, {30, 50, 15, 16})];

  if (gSession.diagnose) report[@"commitJournal"] = PeachDiagnosticCommitJournal(gSession.startMono, endMono);
  NSDictionary* traceDoc = @{
    @"traceEvents": traceEvents,
    @"displayTimeUnit": @"ms",
    @"metadata": @{
      @"bundleId": bundleId,
      @"build": build,
      @"executableUUID": uuid,
      @"durationMs": @(std::round(durationMs * 100.0) / 100.0),
    },
  };

  if (!gSession.diagnose) {
    if (!gSession.outputDir.length) pruneProfilerDirectory(dir);
    writeJsonAtomic(cpuURL, cpu.cpuProfile);
    writeJsonAtomic(traceURL, traceDoc);
    writeJsonAtomic(summaryURL, report);
  }

  gSession.hostFrames.clear();
  gSession.hostFrames.shrink_to_fit();
  gSession.spans.clear();
  gSession.spans.shrink_to_fit();
  gSession.frames.clear();
  gSession.frames.shrink_to_fit();
  gSession.turns.clear();
  gSession.turns.shrink_to_fit();

  if (NSDictionary* options = gSession.telemetryOptions) PeachProfilerStart(options);
  return report;
}

static void deliverTelemetryResult(void (^complete)(NSString*), NSString* json, int remaining) {
  if (remaining > 0 &&
      (!gInteractions.empty() || !PeachDiagnosticsInteraction(CACurrentMediaTime()).idle)) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      deliverTelemetryResult(complete, json, remaining - 1);
    });
    return;
  }
  complete(json);
}

BOOL PeachProfilerTakeTelemetrySnapshot(void (^complete)(NSString*)) {
  if (!gSession.active || !gSession.telemetry) return NO;
  complete = [complete copy];
  const auto deviceConditions = std::make_shared<DeviceConditionsWindow>(takeDeviceConditions());
  const double now = deviceConditions->endSec;
  const uint64_t wallMs = uint64_t(NSDate.date.timeIntervalSince1970 * 1000.0);
  const double startSec = gSession.startMono;
  PeachProfilerRecordInteractionTime(now);
  const PeachInteractionState interactionState = PeachDiagnosticsInteraction(now);
  const double durationSec = std::max(0.001, now - gSession.startMono);
  auto traceBatches = std::make_shared<std::vector<JSStringRef>>(std::exchange(gSession.traceBatches, {}));
  if (gSession.samplingEnabled)
    if (JSStringRef traces = takeJSCSamplingTraces(gJSContext)) traceBatches->push_back(traces);
  gSession.jsSecSinceTraceDrain = 0;
  JSStringRef commitsJSON = gSession.trackReact ? drainReactCommitsFromJS() : nullptr;
  NSArray* pushedCommits = gSession.reactCommits ?: @[];
  gSession.reactCommits = nil;
  auto nativeStacks = gSession.telemetry
    ? std::make_shared<peach_native_sampler::Stacks>()
    : std::make_shared<peach_native_sampler::Stacks>(gNativeSampler.drain());
  auto capturedWork = PeachDiagnosticTakeCapturedWork(now, true);

  struct TelemetryMainSnapshot {
    char route[128]{};
    uint64_t startWallMs = 0;
    double durationSec = 0;
    uint32_t frameCount = 0;
    uint32_t droppedFrames = 0;
    uint32_t stalledTurns = 0;
    uint32_t turnsOver4ms = 0;
    uint32_t turnsOver8ms = 0;
    uint32_t turnsOver16ms = 0;
    uint32_t slowBridgeTotal = 0;
    double longestFrameMs = 0;
    double longestTurnSec = 0;
    double totalBusySec = 0;
    double totalCaCommitSec = 0;
    double phaseSec[kPhaseCount]{};
    PeachInteractionState interaction{};
    BudgetWindow budget{};
    StallRecord worstStall{};
  };
  TelemetryMainSnapshot mainSnap;
  strlcpy(mainSnap.route, PeachDiagnosticsCurrentRouteName(), sizeof(mainSnap.route));
  mainSnap.startWallMs = gSession.startWallMs;
  mainSnap.durationSec = durationSec;
  mainSnap.frameCount = gSession.frameCount;
  mainSnap.droppedFrames = gSession.droppedFrames;
  mainSnap.stalledTurns = gSession.stalledTurns;
  mainSnap.turnsOver4ms = gSession.turnsOver4ms;
  mainSnap.turnsOver8ms = gSession.turnsOver8ms;
  mainSnap.turnsOver16ms = gSession.turnsOver16ms;
  mainSnap.slowBridgeTotal = gSession.slowBridgeTotal;
  mainSnap.longestFrameMs = gSession.longestFrameMs;
  mainSnap.longestTurnSec = gSession.longestTurnSec;
  mainSnap.totalBusySec = gSession.totalBusySec;
  mainSnap.totalCaCommitSec = gSession.totalCaCommitSec;
  std::memcpy(mainSnap.phaseSec, gSession.phaseSec, sizeof(mainSnap.phaseSec));
  mainSnap.interaction = interactionState;
  mainSnap.budget = gSession.budget;
  mainSnap.worstStall = gSession.worstStall;

  static NSString* cachedUUID = nil;
  static NSString* cachedBuild = nil;
  if (!cachedUUID) cachedUUID = PeachDiagnosticsExecutableUUID() ?: @"";
  if (!cachedBuild) cachedBuild = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"0";
  NSString* uuid = cachedUUID;
  NSString* build = cachedBuild;

  const double wallOriginMs = double(gSession.startWallMs) - gSession.startMono * 1000.0;
  gSession.startMono = now;
  gSession.startWallMs = wallMs;
  gSession.totalBusySec = gSession.totalCaCommitSec = gSession.longestTurnSec = gSession.longestFrameMs = 0;
  gSession.frameCount = gSession.droppedFrames = gSession.stalledTurns = 0;
  std::memset(gSession.phaseSec, 0, sizeof(gSession.phaseSec));
  const auto spans = std::make_shared<InteractionSpans>(drainInteractionSpans());
  const auto bridgeCalls = std::make_shared<std::vector<BridgeRecord>>(slowBridgeCalls());
  const auto otherSamples = std::make_shared<std::vector<OtherSample>>(std::move(gSession.otherSamples));
  resetStallWindow();
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
    NSMutableDictionary* sourceURLs = [NSMutableDictionary dictionary];
    NSArray* traces = parseJSCSamplingTraces(*traceBatches, sourceURLs);
    NSArray* commits = [pushedCommits arrayByAddingObjectsFromArray:parseReactCommits(commitsJSON)];
    NSMutableDictionary* phases = [NSMutableDictionary dictionaryWithCapacity:kPhaseCount + 1];
    double attributedSec = 0;
    for (size_t i = 0; i < kPhaseCount; ++i) {
      attributedSec += mainSnap.phaseSec[i];
      phases[phaseKeyString(static_cast<PeachStallPhase>(i))] =
        @(std::round(mainSnap.phaseSec[i] * 100000.0) / 100.0);
    }
    const double busySec = mainSnap.totalBusySec + mainSnap.totalCaCommitSec;
    phases[@"otherMs"] = @(std::round(std::max(0.0, busySec - attributedSec) * 100000.0) / 100.0);
    const double jsSec = mainSnap.phaseSec[static_cast<size_t>(PeachStallPhase::JavaScriptTask)] +
      mainSnap.phaseSec[static_cast<size_t>(PeachStallPhase::ReactCommit)];
    NSArray* workWindows = PeachDiagnosticDescribeCapturedWork(capturedWork.get());
    const TelemetryJsSummary jsSummary = summarizeSampledFunctions(traces, sourceURLs);
    id worstStall = describeStall(mainSnap.worstStall);
    if (traces.count && mainSnap.worstStall.durationSec > 0) {
      // the worst stall's own js, so a stall in a busy window is not charged to the window's other work
      const double from = mainSnap.worstStall.startSec, to = from + mainSnap.worstStall.durationSec;
      NSArray* inside = [traces objectsAtIndexes:[traces indexesOfObjectsPassingTest:^BOOL(id trace, NSUInteger, BOOL*) {
        id timestamp = [trace isKindOfClass:NSDictionary.class] ? trace[@"timestamp"] : nil;
        return [timestamp isKindOfClass:NSNumber.class] && [timestamp doubleValue] >= from && [timestamp doubleValue] <= to;
      }]];
      NSMutableDictionary* stall = [worstStall mutableCopy];
      stall[@"jsSamples"] = @(inside.count);
      stall[@"topJsFunctions"] = summarizeSampledFunctions(inside, sourceURLs).topFunctions;
      worstStall = stall;
    }
    NSMutableDictionary* report = [@{
      @"executableUUID": uuid,
      @"build": build,
      @"route": mainSnap.route[0] ? utf8(mainSnap.route) : @"unknown",
      @"startWallMs": @(mainSnap.startWallMs),
      @"durationMs": @(std::round(mainSnap.durationSec * 1000.0)),
      @"deviceConditions": describeDeviceConditions(*deviceConditions, startSec),
      @"fps": @(std::round(mainSnap.frameCount / mainSnap.durationSec * 10.0) / 10.0),
      @"droppedFrames": @(mainSnap.droppedFrames),
      @"longestFrameMs": @(std::round(mainSnap.longestFrameMs * 100.0) / 100.0),
      @"stalledTurns": @(mainSnap.stalledTurns),
      @"longestTurnMs": @(std::round(mainSnap.longestTurnSec * 100000.0) / 100.0),
      @"turnsOver4ms": @(mainSnap.turnsOver4ms),
      @"turnsOver8ms": @(mainSnap.turnsOver8ms),
      @"turnsOver16ms": @(mainSnap.turnsOver16ms),
      @"otherCauses": describeOtherCauses(*otherSamples),
      @"slowBridgeTotal": @(mainSnap.slowBridgeTotal),
      @"interaction": describeInteractionState(mainSnap.interaction),
      @"workWindows": workWithReactRenders(workWindows, commits, wallOriginMs),
      @"budget": describeBudget(mainSnap.budget),
      @"jsMs": @(std::round(jsSec * 100000.0) / 100.0),
      @"nativeMs": @(std::round(std::max(0.0, busySec - jsSec) * 100000.0) / 100.0),
      @"phases": phases,
      @"spans": spans->describe(wallOriginMs),
      @"worstStall": worstStall,
      @"slowBridgeCalls": describeSlowBridgeCalls(*bridgeCalls),
      @"jsSamples": @(traces.count),
      @"jsTiers": jsSummary.jsTiers,
      @"reactCommits": @(commits.count),
      @"topJsFunctions": jsSummary.topFunctions,
      @"topInterpretedJsFunctions": jsSummary.topInterpretedFunctions,
      @"topReactComponents": summarizeReactCommits(commits, 0, nil, 5),
    } mutableCopy];
    [report addEntriesFromDictionary:summarizeNativeStacks(*nativeStacks, {10, 16, 3, 8})];
    NSData* jsonData = [NSJSONSerialization isValidJSONObject:report]
      ? [NSJSONSerialization dataWithJSONObject:report options:0 error:nil]
      : nil;
    NSString* json = jsonData
      ? [[NSString alloc] initWithData:jsonData encoding:NSUTF8StringEncoding]
      : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
      deliverTelemetryResult(complete, json, 20);
    });
  });
  return YES;
}

NSDictionary* PeachProfilerSnapshot(BOOL includeReact, BOOL windowGeometry) {
  if (windowGeometry) return windowGeometrySnapshot();
  const double now = CACurrentMediaTime();
  if (PeachProfilerActive) {
    PeachProfilerRecordInteractionTime(now);
    censusHostingViews(now);
  }
  const double windowSec = 1.0;
  const double cutoff = now - windowSec;

  uint32_t frames = 0;
  uint32_t dropped = 0;
  for (size_t i = 0; i < gRolling.frameCount; ++i) {
    const auto& f = gRolling.frames[i];
    if (f.timestampSec >= cutoff) {
      frames += 1;
      dropped += f.dropped;
    }
  }
  const size_t recentCap = std::min<size_t>(gRolling.frameCount, 32);
  NSMutableArray<NSNumber*>* recentFrames = [NSMutableArray arrayWithCapacity:recentCap];
  for (size_t i = 0; i < recentCap; ++i) {
    const size_t idx = (gRolling.frameHead + kRollingWindowCapacity - recentCap + i) % kRollingWindowCapacity;
    [recentFrames addObject:@(std::round(gRolling.frames[idx].deltaMs * 10.0) / 10.0)];
  }

  double busySec = 0;
  double phaseSec[static_cast<size_t>(PeachStallPhase::Count)]{};
  for (size_t i = 0; i < gRolling.turnCount; ++i) {
    const auto& t = gRolling.turns[i];
    if (t.endSec >= cutoff) {
      busySec += t.durationSec;
      for (size_t p = 0; p < static_cast<size_t>(PeachStallPhase::Count); ++p) {
        phaseSec[p] += t.phaseSec[p];
      }
    }
  }

  double jsSec = phaseSec[static_cast<size_t>(PeachStallPhase::JavaScriptTask)] +
    phaseSec[static_cast<size_t>(PeachStallPhase::ReactCommit)];
  double nativeSec = std::max(0.0, busySec - jsSec);

  double attributedSec = 0;
  double worstSec = 0;
  NSString* worstLabel = nil;
  NSMutableDictionary* phases = [NSMutableDictionary dictionary];
  for (size_t p = 0; p < kPhaseCount; ++p) {
    attributedSec += phaseSec[p];
    phases[phaseKeyString(static_cast<PeachStallPhase>(p))] = @(std::round(phaseSec[p] * 100000.0) / 100.0);
    if (phaseSec[p] > worstSec) {
      worstSec = phaseSec[p];
      worstLabel = phaseNameString(static_cast<PeachStallPhase>(p));
    }
  }
  const double otherSec = std::max(0.0, busySec - attributedSec);
  phases[@"otherMs"] = @(std::round(otherSec * 100000.0) / 100.0);
  if (otherSec > worstSec) {
    worstSec = otherSec;
    worstLabel = @"Other native";
  }

  NSString* offender = gRolling.topOffender;
  if (!offender.length && worstLabel.length && worstSec > 0.002) {
    offender = [NSString stringWithFormat:@"%@ (%.1f ms/s)", worstLabel, worstSec * 1000.0];
  }

  NSDictionary* snapshot = @{
    @"active": @(gSession.active),
    @"overlayVisible": @(gOverlayVisible),
    @"fps": @(frames),
    @"droppedFrames": @(dropped),
    @"mainThreadBusyMs": @(std::round(busySec * 100000.0) / 100.0),
    @"mainThreadBusyPct": @(std::min(100.0, std::round(busySec * 1000.0) / 10.0)),
    @"jsMs": @(std::round(jsSec * 100000.0) / 100.0),
    @"nativeMs": @(std::round(nativeSec * 100000.0) / 100.0),
    @"phases": phases,
    @"topOffender": PeachDiagnosticIdleOffender(now) ?: offender ?: @"idle",
    @"route": PeachDiagnosticsCurrentRoute() ?: @"unknown",
    @"recentFrames": recentFrames,
    @"interaction": describeInteraction(now),
    @"budget": describeBudget(recentBudget(now)),
    @"lastSpan": gHasLastInteractionSpan
      ? describeSpan(gLastInteractionSpanRecord, NSDate.date.timeIntervalSince1970 * 1000.0 - now * 1000.0, false)
      : NSNull.null,
  };
  if (!includeReact) return snapshot;
  NSMutableDictionary* report = [snapshot mutableCopy];
  report[@"topReactComponents"] = summarizeReactCommits(capturedReactCommits(), 0, nil);
  return report;
}

BOOL PeachProfilerIsOverlayVisible(void) { return gOverlayVisible; }

void PeachProfilerSetOverlayVisible(BOOL visible, NSDictionary* options) {
  if (!NSThread.isMainThread) {
    dispatch_async(dispatch_get_main_queue(), ^{ PeachProfilerSetOverlayVisible(visible, options); });
    return;
  }
  if (visible && !PeachProfilerActive) {
    startBudgetClock(CACurrentMediaTime());
    resetInteractions(nil);
  }
  gOverlayVisible = visible;
  gOverlayOptions = options;
  PeachProfilerActive = (gSession.active || gOverlayVisible) ? true : false;
  syncBridgeSink();
  PeachDiagnosticsEnableProfilerHooks(PeachProfilerActive, visible || PeachProfilerIsRecordingCapture());
  syncCorePhaseObserver();
  if (gOverlayHandler) gOverlayHandler(visible, options);
}

void PeachProfilerSetOverlayHandler(void (^handler)(BOOL visible, NSDictionary* options)) {
  gOverlayHandler = [handler copy];
  if (gOverlayHandler && gOverlayVisible) gOverlayHandler(YES, gOverlayOptions);
}

void PeachProfilerRecordSpan(PeachStallPhase phase, double startSec, double durationSec) {
  if (!gSession.active || gSession.telemetry || durationSec < 0.00005) return;
  if (gSession.spans.size() < kMaxSpans) {
    gSession.spans.push_back(SpanRecord{startSec, durationSec, phase});
  }
}

void PeachProfilerRecordHostFrame(double startSec, double endSec) {
  if (gSession.active && !gSession.telemetry && startSec >= gSession.startMono &&
      gSession.hostFrames.size() < kMaxFrames)
    gSession.hostFrames.emplace_back(startSec, endSec);
}

void PeachProfilerRecordFrame(double timestampSec, double intervalSec, double deltaSec, uint32_t dropped) {
  const double deltaMs = deltaSec * 1000.0;
  gRolling.frames[gRolling.frameHead] = RollingFrame{timestampSec, deltaMs, dropped};
  gRolling.frameHead = (gRolling.frameHead + 1) % kRollingWindowCapacity;
  if (gRolling.frameCount < kRollingWindowCapacity) gRolling.frameCount += 1;
  const PeachInteractionState state = PeachDiagnosticsInteraction(timestampSec);
  const uint32_t frameCommits = std::exchange(gCommitsThisFrame, 0u);
  recordBudget(timestampSec, [&](BudgetWindow& w) {
    auto& budget = stateBudget(w, state.idle);
    budget.droppedFrames += dropped;
    if (state.scrolling) w.scrollFrameCommits = std::max(w.scrollFrameCommits, frameCommits);
  });

  if (trackingInteractions()) interactionFrame(timestampSec, intervalSec, deltaMs, dropped);
  if (!gSession.active) return;
  gSession.frameCount += 1;
  gSession.droppedFrames += dropped;
  if (deltaMs > gSession.longestFrameMs) gSession.longestFrameMs = deltaMs;
  if (!gSession.telemetry && gSession.frames.size() < kMaxFrames) {
    gSession.frames.push_back(FrameRecord{timestampSec, intervalSec, deltaSec, dropped});
  }
}

void PeachProfilerRecordOverlaySelfTime(double durationSec) {
  if (durationSec > 0) gOverlaySelfSecThisTurn += durationSec;
}

// a drain costs about 0.1 ms per sample on a phone, so telemetry drains after every 20 ms of
// javascript, as its own main queue task rather than inside the turn that ran the javascript.
static void scheduleTraceDrain(double jsSec) {
  constexpr double kTraceBatchJsSec = 0.02;
  gSession.jsSecSinceTraceDrain += jsSec;
  if (!gSession.samplingEnabled || gSession.traceDrainScheduled || gSession.jsSecSinceTraceDrain < kTraceBatchJsSec) return;
  gSession.traceDrainScheduled = true;
  const uint64_t token = gSession.sessionToken;
  dispatch_async(dispatch_get_main_queue(), ^{
    if (gSession.sessionToken != token) return;
    gSession.traceDrainScheduled = false;
    if (!gSession.active || !gSession.samplingEnabled || !gJSContext) return;
    gSession.jsSecSinceTraceDrain = 0;
    if (JSStringRef traces = takeJSCSamplingTraces(gJSContext)) gSession.traceBatches.push_back(traces);
  });
}

// keeps the heaviest unattributed backtraces of the window; classifying them waits for the snapshot.
static void recordOtherSample(double otherSec) {
  if (otherSec < 0.001) return;
  auto& samples = gSession.otherSamples;
  OtherSample sample;
  sample.depth = gStallWatch.takeUnattributed(sample.pcs);
  if (!sample.depth) return;
  sample.seconds = otherSec;
  if (samples.size() < kOtherSampleCapacity) {
    samples.push_back(sample);
    return;
  }
  auto lightest = std::ranges::min_element(samples, {}, &OtherSample::seconds);
  if (lightest->seconds < otherSec) *lightest = sample;
}

// uikit answers applicationState through its scene lifecycle monitor, too slow to ask every turn.
static UIApplicationState currentAppState() {
  static UIApplicationState state = [] {
    const std::pair<NSNotificationName, UIApplicationState> changes[] = {
      {UIApplicationDidBecomeActiveNotification, UIApplicationStateActive},
      {UIApplicationWillResignActiveNotification, UIApplicationStateInactive},
      {UIApplicationDidEnterBackgroundNotification, UIApplicationStateBackground},
      {UIApplicationWillEnterForegroundNotification, UIApplicationStateInactive}};
    for (const auto& [name, next] : changes) {
      const UIApplicationState value = next;
      [NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:nil
                                                  usingBlock:^(NSNotification*) { state = value; }];
    }
    return UIApplication.sharedApplication.applicationState;
  }();
  return state;
}

void PeachProfilerRecordTurn(double startSec, double durationSec, const double* phaseSeconds,
                             size_t phaseCount, double caCommitSec) {
  const double endSec = startSec + durationSec + caCommitSec;
  const double selfSec = gOverlaySelfSecThisTurn;
  gOverlaySelfSecThisTurn = 0;
  // iOS background suspend (_prepareForSuspend) and app-switcher snapshots (FBSSceneSnapshotAction)
  // are system lifecycle work, not interactive foreground stalls.
  const UIApplicationState appState = currentAppState();
  if (appState == UIApplicationStateBackground) return;
  auto& slot = gRolling.turns[gRolling.turnHead];
  slot.endSec = endSec;
  const size_t count = std::min(phaseCount, static_cast<size_t>(PeachStallPhase::Count));
  double attributed = caCommitSec;
  for (size_t i = 0; i < count; ++i) {
    slot.phaseSec[i] = phaseSeconds[i];
    attributed += phaseSeconds[i];
  }
  for (size_t i = count; i < static_cast<size_t>(PeachStallPhase::Count); ++i) slot.phaseSec[i] = 0;
  slot.phaseSec[static_cast<size_t>(PeachStallPhase::CACommit)] += caCommitSec;
  // Exclude the HUD's own refresh cost from rolling display stats so idle screens stay honest.
  slot.durationSec = std::max(attributed, (durationSec + caCommitSec) - selfSec);
  gRolling.turnHead = (gRolling.turnHead + 1) % kRollingWindowCapacity;
  if (gRolling.turnCount < kRollingWindowCapacity) gRolling.turnCount += 1;
  const bool idle = PeachDiagnosticsInteraction(endSec).idle;
  // a runloop turn that started before this session began must not charge pre-session time to it.
  const bool inSession = gSession.active && startSec >= gSession.startMono &&
                         (!gSession.telemetry || appState == UIApplicationStateActive);
  if (!gSession.active || inSession) {
    recordBudget(endSec, [&](BudgetWindow& w) { stateBudget(w, idle).busySec += slot.durationSec; });
  }

  const double turnSec = durationSec + caCommitSec;
  const StallRecord* stall = nullptr;
  if (inSession && turnSec >= kWatchStallSec) {
    ++gSession.turnsOver4ms;
    if (turnSec >= 0.008) ++gSession.turnsOver8ms;
    if (turnSec >= kStallSec) ++gSession.turnsOver16ms;
    recordOtherSample(turnSec - attributed);
  }
  if (inSession && turnSec >= kWatchStallSec && turnSec > gSession.worstStall.durationSec) {
    recordStall(gSession.worstStall, startSec, turnSec, phaseSeconds, count, caCommitSec);
    stall = &gSession.worstStall;
  }
  if (trackingInteractions()) interactionTurn(startSec, turnSec, phaseSeconds, count, caCommitSec, stall);
  // the turn that started the session sampled javascript too, so it counts toward the next drain.
  if (gSession.active && gSession.telemetry)
    scheduleTraceDrain(phaseSeconds[static_cast<size_t>(PeachStallPhase::JavaScriptTask)] +
      phaseSeconds[static_cast<size_t>(PeachStallPhase::ReactCommit)]);
  if (!inSession) return;
  gSession.totalBusySec += durationSec;
  gSession.totalCaCommitSec += caCommitSec;
  for (size_t i = 0; i < count; ++i) gSession.phaseSec[i] += phaseSeconds[i];
  gSession.phaseSec[static_cast<size_t>(PeachStallPhase::CACommit)] += caCommitSec;
  if (gSession.telemetry) {
    gSession.longestTurnSec = std::max(gSession.longestTurnSec, turnSec);
    if (turnSec >= 0.032) gSession.stalledTurns += 1;
  } else if (gSession.turns.size() < kMaxTurns && (durationSec + caCommitSec) >= 0.0002) {
    gSession.turns.push_back(TurnRecord{startSec, durationSec, caCommitSec});
  }
}

void PeachProfilerRecordReactCommit(void) {
  const double now = CACurrentMediaTime();
  const PeachInteractionState state = PeachDiagnosticsInteraction(now);
  if (state.scrolling) ++gCommitsThisFrame;
  recordBudget(now, [&](BudgetWindow& w) { ++stateBudget(w, state.idle).commits; });
}

NSArray* PeachProfilerDescribeStack(const uintptr_t* pcs, uint32_t depth) {
  return describeStack(pcs, depth, true);
}

void PeachProfilerMainBusy(bool busy) {
  gNativeSampler.setBusy(busy);
  gStallWatch.setBusy(busy);
}

void PeachProfilerUpdateTopOffender(NSString* label) {
  gRolling.topOffender = [label copy];
}

void PeachProfilerScroll(peach_core* core, peach_node node, peach_scroll_phase phase) {
  if (!trackingInteractions()) return;
  Interaction* open = openInteraction(PeachInteractionKind::Scroll, node);
  switch (phase) {
    case PEACH_SCROLL_DRAG_BEGAN:
    case PEACH_SCROLL_MOMENTUM_BEGAN: {
      Interaction& scroll = open ? *open : beginInteraction(PeachInteractionKind::Scroll, core, node, nullptr, "scroll");
      scroll.end = InteractionEnd::Open;
      scroll.momentum = phase == PEACH_SCROLL_MOMENTUM_BEGAN;
      break;
    }
    // a release that starts momentum reports it in the same turn and reopens the scroll
    case PEACH_SCROLL_DRAG_ENDED:
      if (open && !open->momentum) open->end = InteractionEnd::AfterTurn;
      break;
    case PEACH_SCROLL_MOMENTUM_ENDED:
    case PEACH_SCROLL_TO_TOP:
      if (open) open->end = InteractionEnd::NextFrame;
      break;
    case PEACH_SCROLL_MOVED:
      break;
  }
}

bool nodeInSubtree(peach_core* core, peach_node node, peach_node ancestor) {
  if (!ancestor) return true;
  if (!node) return false;
  if (node == ancestor) return true;
  if (!core) return false;
  const peach_core_impl::SurfaceScope scope(core, node);
  if (peach_core_impl::nodeSurface(core, node) != peach_core_impl::nodeSurface(core, ancestor)) return false;
  const int ancestorSlot = peach_core_impl::slotOf(core, ancestor);
  int slot = peach_core_impl::slotOf(core, node);
  if (ancestorSlot < 0 || slot < 0) return false;
  auto& table = *core->table;
  while (slot >= 0) {
    if (slot == ancestorSlot) return true;
    slot = table.integers(slot)[peach_scene::kParent];
  }
  return false;
}

void PeachProfilerInput(PeachInteractionKind kind, peach_core* core, peach_node node) {
  if (!trackingInteractions()) return;
  if (kind == PeachInteractionKind::Tap)
    for (const auto& open : gInteractions)
      if (open.kind == PeachInteractionKind::Scroll && open.end == InteractionEnd::Open &&
          nodeInSubtree(core, node, open.node))
        return;
  Interaction* open = openInteraction(kind, node);
  Interaction& input = open ? *open : beginInteraction(kind, core, node, nullptr, kind == PeachInteractionKind::Tap ? "tap" : "input");
  input.end = InteractionEnd::AfterTurn;
}

void PeachProfilerRoute(PeachDiagnosticKind kind, NSString* route) {
  if (!trackingInteractions()) return;
  Interaction* open = nullptr;
  for (auto& interaction : gInteractions)
    if (interaction.kind == PeachInteractionKind::Navigate) open = &interaction;
  switch (kind) {
    // a route set without a native transition settles on the frame after its turn
    case PeachDiagnosticKind::Route:
      if (open || (route.length && strcmp(route.UTF8String ?: "", PeachDiagnosticsCurrentRouteName()) == 0)) return;
      open = &beginInteraction(PeachInteractionKind::Navigate, nullptr, 0, nullptr, "navigate");
      if (route.length) strlcpy(open->target, route.UTF8String ?: "", sizeof(open->target));
      open->end = InteractionEnd::AfterTurn;
      break;
    case PeachDiagnosticKind::TransitionIn:
      // the router's pattern, reported first, names the destination better than the native screen
      if (!open) {
        open = &beginInteraction(PeachInteractionKind::Navigate, nullptr, 0, nullptr, "navigate");
        if (route.length) strlcpy(open->target, route.UTF8String ?: "", sizeof(open->target));
      }
      open->end = InteractionEnd::Open;
      break;
    case PeachDiagnosticKind::TransitionInEnd:
      if (open) open->end = InteractionEnd::NextFrame;
      break;
    default:
      break;
  }
}

void PeachProfilerSheet(peach_node node) {
  if (!trackingInteractions() || openInteraction(PeachInteractionKind::Sheet, node)) return;
  beginInteraction(PeachInteractionKind::Sheet, gCore, node, nullptr, "sheet").end = InteractionEnd::Coordinator;
}
