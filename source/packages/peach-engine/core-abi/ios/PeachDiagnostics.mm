#import "PeachDiagnostics.h"
#import "PeachProfiler.h"
#include "../peach_core_accessibility.h"
#include "PeachNativeSampler.h"
#import <Metal/Metal.h>
#import <MetricKit/MetricKit.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#include <os/lock.h>
#include <sys/utsname.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <memory>
#include <utility>
#include <vector>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <iterator>
#include <mach/mach.h>
#include <mach-o/ldsyms.h>
#include <mach-o/loader.h>
#include <objc/objc-exception.h>
#include <pthread.h>
#include <ptrauth.h>
#include <sys/mman.h>
#include <unistd.h>

namespace {
constexpr size_t capacity = 32768;
constexpr uint32_t windowMs = 60000;
constexpr uint32_t navigationReportIntervalMs = 30000;
constexpr double navigationTail = 0.25;
constexpr double interactionFrameWindow = 1.5;
constexpr double slowRunLoopTurn = 0.032;
constexpr uint32_t maxValue = 0xffffff;
constexpr uint32_t signedValueBias = 0x800000;
constexpr uint64_t journalVersion = 2;
constexpr auto relaxed = std::memory_order_relaxed;
constexpr auto acquire = std::memory_order_acquire;
constexpr auto release = std::memory_order_release;
using Kind = PeachDiagnosticKind;

// the hardware model ("iPhone18,4", "iPad8,1"), so phone and lab iPad reports of one build stay apart
NSString* deviceModel() {
  static NSString* const model = [] {
    utsname name{};
    uname(&name);
    return [NSString stringWithUTF8String:name.machine];
  }();
  return model;
}

struct Timeline {
  const uint64_t version = journalVersion;
  const double start = CACurrentMediaTime();
  const uint64_t wallMs = uint64_t(NSDate.date.timeIntervalSince1970 * 1000);
  const uint64_t loadAddress = reinterpret_cast<uint64_t>(&_mh_execute_header);
  const pid_t pid = getpid();
  char build[64]{};
  char uuid[37]{};
  // zero distinguishes the original version 2 header from a recorded inactive state.
  std::atomic<uint8_t> lastLifecycle{0};
  std::atomic<uint64_t> entries[capacity]{};
  std::atomic<uint64_t> head{0};
  char routes[96][128]{};
  std::atomic<uint32_t> routeCount{0};
  std::atomic<uint32_t> currentRoute{0};
};

static_assert(offsetof(Timeline, lastLifecycle) == 137 && offsetof(Timeline, entries) == 144);

uint32_t currentLifecycle() {
  const UIApplicationState state = UIApplication.sharedApplication.applicationState;
  return state == UIApplicationStateActive ? 1 : state == UIApplicationStateBackground ? 3 : 0;
}

struct ExceptionTrace {
  uint32_t count = 0;
  uintptr_t pcs[peach_native_sampler::kMaxFrames]{};
};

struct ExceptionThrow {
  uint64_t thread = 0;
  uint32_t atMs = 0;
  uint16_t nameLength = 0;
  uint16_t reasonLength = 0;
  char name[128]{};
  char reason[1024]{};
  ExceptionTrace trace;
};

struct FatalException {
  std::atomic<uint32_t> state{0};
  uint32_t atMs = 0;
  ExceptionThrow firstThrow;
  ExceptionTrace crashTrace;
};

struct Journal {
  Timeline timeline;
  FatalException fatal;
};

static_assert(std::atomic<uint64_t>::is_always_lock_free);
Timeline* timeline;
FatalException* fatalException;

struct RecentThrow {
  __weak NSException* exception;
  ExceptionThrow firstThrow;
};

std::mutex exceptionLock;
RecentThrow recentThrows[16];
size_t nextThrow;
objc_exception_preprocessor previousPreprocessor;
NSUncaughtExceptionHandler* previousUncaughtHandler;

uint32_t clockMs(double now = CACurrentMediaTime()) {
  return uint32_t(uint64_t(std::max(0.0, (now - timeline->start) * 1000)));
}

void captureExceptionTrace(ExceptionTrace& trace) {
  void* frames[peach_native_sampler::kMaxFrames];
  const int count = backtrace(frames, int(std::size(frames)));
  for (int i = 0; i < count; ++i)
    trace.pcs[i] = peach_native_sampler::stripReturn(reinterpret_cast<uintptr_t>(frames[i]));
  trace.count = std::max(0, count);
}

template <size_t N>
uint16_t copyExceptionString(NSString* string, char (&bytes)[N]) {
  CFStringRef value = (__bridge CFStringRef)string;
  CFIndex length = 0;
  if (value) CFStringGetBytes(value, CFRangeMake(0, CFStringGetLength(value)), kCFStringEncodingUTF8,
    '?', false, reinterpret_cast<UInt8*>(bytes), N, &length);
  return uint16_t(length);
}

ExceptionThrow captureExceptionThrow(NSException* exception) {
  ExceptionThrow result;
  result.atMs = clockMs();
  pthread_threadid_np(nullptr, &result.thread);
  result.nameLength = copyExceptionString(exception.name, result.name);
  result.reasonLength = copyExceptionString(exception.reason, result.reason);
  return result;
}

RecentThrow* findRecentThrow(NSException* exception) {
  for (auto& entry : recentThrows)
    if (entry.exception == exception) return &entry;
  return nullptr;
}

id preprocessException(id exception) {
  objc_exception_preprocessor previous;
  {
    const std::lock_guard<std::mutex> guard(exceptionLock);
    previous = previousPreprocessor;
  }
  id processed = previous(exception);
  if (![processed isKindOfClass:NSException.class]) return processed;
  {
    const std::lock_guard<std::mutex> guard(exceptionLock);
    if (findRecentThrow(processed)) return processed;
  }
  auto firstThrow = captureExceptionThrow(processed);
  captureExceptionTrace(firstThrow.trace);
  const std::lock_guard<std::mutex> guard(exceptionLock);
  if (!findRecentThrow(processed)) {
    auto& entry = recentThrows[nextThrow++ % std::size(recentThrows)];
    entry.exception = processed;
    entry.firstThrow = firstThrow;
  }
  return processed;
}

void recordUncaughtException(NSException* exception) {
  uint32_t empty = 0;
  if (fatalException->state.compare_exchange_strong(empty, 1, relaxed)) {
    fatalException->atMs = clockMs();
    {
      const std::lock_guard<std::mutex> guard(exceptionLock);
      if (const auto* existing = findRecentThrow(exception)) fatalException->firstThrow = existing->firstThrow;
    }
    if (!fatalException->firstThrow.trace.count) {
      auto& firstThrow = fatalException->firstThrow;
      firstThrow = captureExceptionThrow(exception);
      for (NSNumber* address in exception.callStackReturnAddresses) {
        if (firstThrow.trace.count == std::size(firstThrow.trace.pcs)) break;
        firstThrow.trace.pcs[firstThrow.trace.count++] = address.unsignedLongLongValue;
      }
    }
    // foundation calls this on the crashing thread before abort. the signal handler is unchanged.
    captureExceptionTrace(fatalException->crashTrace);
    fatalException->state.store(2, release);
  }
  if (previousUncaughtHandler) previousUncaughtHandler(exception);
}

const Timeline* readTimeline(NSData* data) {
  if (data.length != sizeof(Journal) && data.length != sizeof(Timeline)) return nullptr;
  const auto* source = reinterpret_cast<const Timeline*>(data.bytes);
  return source->version == journalVersion ? source : nullptr;
}

const FatalException* readFatalException(NSData* data) {
  if (data.length != sizeof(Journal)) return nullptr;
  const auto& fatal = reinterpret_cast<const Journal*>(data.bytes)->fatal;
  return fatal.state.load(acquire) == 2 ? &fatal : nullptr;
}

NSArray<NSString*>* exceptionPCs(const ExceptionTrace& trace) {
  const auto count = std::min<size_t>(trace.count, std::size(trace.pcs));
  NSMutableArray<NSString*>* pcs = [NSMutableArray arrayWithCapacity:count];
  for (size_t i = 0; i < count; ++i)
    [pcs addObject:[NSString stringWithFormat:@"0x%llx", uint64_t(trace.pcs[i])]];
  return pcs;
}

NSDictionary* exceptionDetails(const FatalException& fatal, const Timeline& source) {
  const auto& first = fatal.firstThrow;
  NSString* name = [[NSString alloc] initWithBytes:first.name length:std::min<size_t>(first.nameLength, sizeof(first.name))
    encoding:NSUTF8StringEncoding];
  NSString* reason = [[NSString alloc] initWithBytes:first.reason length:std::min<size_t>(first.reasonLength, sizeof(first.reason))
    encoding:NSUTF8StringEncoding];
  return @{
    @"name": name ?: @"", @"reason": reason ?: @"",
    @"threadId": @(first.thread), @"timeMs": @(source.wallMs + first.atMs),
    @"pcs": exceptionPCs(first.trace),
  };
}

NSArray* diagnosticKinds() {
  static NSArray* const names = @[@"", @"frameUs", @"droppedFrames", @"mountUs", @"reactCommitUs",
      @"javascriptTaskUs", @"javascriptError", @"route", @"transitionIn", @"transitionOut",
      @"transitionInEnd", @"transitionOutEnd", @"memoryMiB", @"memoryWarning", @"lifecycle",
      @"keyboard", @"rotation", @"thermal", @"lowPower", @"input", @"displayIntervalUs", @"mainRunLoopBusyUs",
      @"nativeScrollPhase", @"touchPhase", @"touchDeliveryUs", @"scrollStep", @"scrollCommitSlackUs",
      @"tableRangeRequest", @"tableWindowChange", @"tableKeysChange",
      @"reactPass", @"reactPassFlags", @"reactRenderUs", @"reactRenderYields", @"reactUpdateAgeUs", @"reactComponentBytes", @"reactFrameIntervalUs", @"reactFramePhaseUs", @"reactMutationEnd", @"reactMutationUs", @"reactMountBatch", @"reactPassEnd", @"reactPassUs", @"mountBatch",
      @"scrollPresentationTime", @"scrollPresentationGap", @"scrollPresentationLateUs", @"scrollSweepConfiguration",
      @"scrollSweepConfigurationEnd", @"scrollSweepFrame", @"scrollCommitWorkUs"];
  return names;
}

void append(Kind kind, uint32_t value, uint32_t elapsed) {
  const uint64_t index = timeline->head.load(relaxed);
  const uint64_t entry = uint64_t(elapsed) << 32 | uint64_t(kind) << 24 | std::min(value, maxValue);
  timeline->entries[index % capacity].store(entry, relaxed);
  timeline->head.store(index + 1, release);
}

void recordFrame(double timestamp, double interval, double previous, double previousInterval);

NSString* ownExecutableUUID() {
  const auto* header = &_mh_execute_header;
  const auto* command = reinterpret_cast<const load_command*>(header + 1);
  for (uint32_t i = 0; i < header->ncmds; ++i) {
    if (command->cmd == LC_UUID) {
      const auto* uuid = reinterpret_cast<const uuid_command*>(command);
      return [[NSUUID alloc] initWithUUIDBytes:uuid->uuid].UUIDString;
    }
    command = reinterpret_cast<const load_command*>(reinterpret_cast<const char*>(command) + command->cmdsize);
  }
  return @"";
}

NSString* firstFrameUUID(NSArray* frames, NSString* image) {
  for (NSDictionary* frame in frames) {
    if ([frame[@"binaryName"] isEqual:image] && [frame[@"binaryUUID"] isKindOfClass:NSString.class])
      return frame[@"binaryUUID"];
    if (NSString* uuid = firstFrameUUID(frame[@"subFrames"], image)) return uuid;
  }
  return nil;
}
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
@interface PeachDiagnostics : NSObject <NSURLSessionTaskDelegate, MXMetricManagerSubscriber>
#pragma clang diagnostic pop
- (void)start;
- (void)pauseFrameObserver;
- (void)observeFramesFor:(double)seconds;
- (void)capture:(NSString*)reason at:(uint32_t)time hangMs:(uint32_t)hangMs;
- (void)setMetadata:(NSDictionary*)metadata;
- (void)setDestination:(NSString*)url headers:(NSDictionary<NSString*, NSString*>*)headers;
- (void)writeReport:(NSString*)reason at:(uint32_t)time hangMs:(uint32_t)hangMs
    stacks:(NSArray*)stacks source:(const Timeline*)source overrides:(NSDictionary*)overrides;
@end

@interface PeachProfilerDisplayLink : NSObject
- (void)setActive:(BOOL)active continuous:(BOOL)continuous;
- (void)observeInteraction;
- (void)stopObserving;
- (void)syncClock;
- (void)recordTimestamp:(double)timestamp interval:(double)interval;
@end

static PeachProfilerDisplayLink* profilerDisplayLink = nil;

namespace {
PeachDiagnostics* recorder;
std::atomic<double> mainBusySince{0};
// the backtrace each slow run loop turn was in at the threshold, kept for the next report
struct SlowTurn {
  uint32_t atMs = 0;
  uint32_t busyUs = 0;
  uint32_t depth = 0;
  uintptr_t pcs[peach_native_sampler::kMaxFrames]{};
};
constexpr size_t slowTurnCapacity = 16;
peach_native_sampler::StallWatch slowTurnWatch;
std::mutex slowTurnLock;
SlowTurn slowTurns[slowTurnCapacity];
uint64_t slowTurnCount = 0;
std::atomic<bool> foreground{false};
// frames whose interval spans a lifecycle change measure time away, not a hitch.
std::atomic<double> lifecycleChangedAt{0};
std::atomic<uint32_t> pendingHitch{0};
std::atomic<uint32_t> navigationFinishedAt{0};
bool observingFrames = false;
bool mainObserverInstalled = false;
bool caCommitObserverInstalled = false;

constexpr size_t kStallPhaseCount = static_cast<size_t>(PeachStallPhase::Count);
constexpr size_t kStallStackLimit = 16;
double devStallThresholdSeconds = 0.008;
double turnPhaseSeconds[kStallPhaseCount]{};
PeachStallPhase phaseStack[kStallStackLimit]{};
double phaseStartStack[kStallStackLimit]{};
size_t phaseDepth = 0;
double activePhaseStart = 0;
char devCurrentRoute[128] = "unknown";
PeachDevStallStats devStallStats{};

double pendingTurnStart = 0;
double pendingTurnDuration = 0;
double pendingTurnPhases[kStallPhaseCount]{};
double caCommitStart = 0;
bool hasPendingProfilerTurn = false;

constexpr double idleAfterInput = 1.0;
double lastInputAt = 0;
bool touching = false;
bool scrollDragging = false;
bool scrollDecelerating = false;

enum class WorkState { Other, Idle, Scroll, Animation };
struct WorkCost {
  uint32_t count = 0;
  double seconds = 0;
  void add(double duration) { ++count; seconds += duration; }
};
struct WorkDriver : WorkCost {
  peach_node node = 0;
  char name[64]{};
  char property[48]{};
};
struct WorkOperation : WorkCost {
  WorkDriver drivers[3]{};
};
struct WorkWindow {
  WorkState state = WorkState::Other;
  double start = 0;
  double end = 0;
  char route[128]{};
  char target[96]{};
  WorkOperation operations[static_cast<size_t>(PeachWorkKind::Count)]{};
};

// only sealed windows cross from the main thread to the journal's writer.
std::mutex workLock;
std::deque<WorkWindow> recentWork;
std::vector<WorkWindow> capturedWork;
bool collectingCapture = false;
WorkWindow currentWork;
bool workForeground = false;
unsigned declaredAnimations = 0;
bool enteringRoute = false, leavingRoute = false;
double workIdleAt = HUGE_VAL;
WorkState afterInput = WorkState::Idle;
double workWallOriginMs = 0;
double nextIdleReport = 0;
double lastFlaggedWork = 0;
bool reportedBurst = false;
char lastFlaggedRoute[128]{};
char workScrollTarget[96]{};

int workOffender(const WorkWindow& window) {
  const double duration = window.end - window.start;
  if (duration < 1 || window.state == WorkState::Scroll || window.state == WorkState::Other) return -1;
  int winner = -1;
  for (int i = 0; i < static_cast<int>(PeachWorkKind::Count); ++i) {
    if (window.state == WorkState::Animation && i >= static_cast<int>(PeachWorkKind::Tick)) continue;
    const auto& op = window.operations[i];
    if (op.count <= 2 * duration && op.seconds <= 0.005 * duration) continue;
    if (winner < 0 || op.seconds > window.operations[winner].seconds) winner = i;
  }
  return winner;
}

void sealWork(double now) {
  auto& window = currentWork;
  if (window.start && now > window.start && window.state != WorkState::Other) {
    window.end = now;
    {
      const std::lock_guard<std::mutex> guard(workLock);
      while (!recentWork.empty() && (recentWork.size() >= (PeachDiagnosticsEnabled ? 128u : 2u) || recentWork.front().end <= now - 60))
        recentWork.pop_front();
      recentWork.push_back(window);
    }
    if (collectingCapture && capturedWork.size() < 4096) capturedWork.push_back(window);
    if (PeachDiagnosticsEnabled && workOffender(window) >= 0) {
      const bool newBurst = now - lastFlaggedWork >= 5 || strcmp(lastFlaggedRoute, window.route) != 0;
      if (newBurst) reportedBurst = false;
      if (!reportedBurst && now >= nextIdleReport) {
        reportedBurst = true;
        nextIdleReport = now + 60;
        [recorder capture:(window.state == WorkState::Idle ? @"idle-work" : @"animation-work") at:clockMs(now) hangMs:0];
      }
      lastFlaggedWork = now;
      strlcpy(lastFlaggedRoute, window.route, sizeof(lastFlaggedRoute));
    }
  }
  window.start = now;
  for (auto& operation : window.operations) operation = {};
}

// when the app slept between events, keep the empty interval separate from earlier work.
void advanceWork(double now) {
  auto& window = currentWork;
  if (window.state == WorkState::Other && workIdleAt <= now) {
    window.start = workIdleAt;
    window.state = afterInput;
    workIdleAt = HUGE_VAL;
  }
  if (!window.start || window.state == WorkState::Other || now < window.start + 1) return;
  sealWork(window.start + 1);
  if (now >= window.start + 1) sealWork(now);
}

void syncWork(double now, bool split = false) {
  if (!PeachWorkTrackingEnabled) return;
  advanceWork(now);
  const bool eligible = workForeground;
  const bool scrolling = scrollDragging || scrollDecelerating;
  const bool quiet = eligible && !scrolling && !touching && !enteringRoute && !leavingRoute;
  const bool mayIdle = quiet && !declaredAnimations;
  const double idleAt = mayIdle ? std::max(lastInputAt + idleAfterInput, currentWork.start) : HUGE_VAL;
  const WorkState next = eligible && scrolling ? WorkState::Scroll :
    quiet && declaredAnimations && now >= lastInputAt + idleAfterInput ? WorkState::Animation :
    idleAt <= now ? WorkState::Idle : WorkState::Other;
  const char* route = devCurrentRoute;
  const char* target = next == WorkState::Scroll ? workScrollTarget : "";
  if (split || next != currentWork.state || strcmp(currentWork.route, route) != 0 || strcmp(currentWork.target, target) != 0) {
    sealWork(now);
    currentWork.state = next;
    strlcpy(currentWork.route, route, sizeof(currentWork.route));
    strlcpy(currentWork.target, target, sizeof(currentWork.target));
  }
  workIdleAt = next == WorkState::Other && quiet ? lastInputAt + idleAfterInput : HUGE_VAL;
  afterInput = declaredAnimations ? WorkState::Animation : WorkState::Idle;
}

void activateWork(double now) {
  if (!PeachWorkTrackingEnabled) {
    PeachWorkTrackingEnabled = true;
    workWallOriginMs = NSDate.date.timeIntervalSince1970 * 1000 - now * 1000;
    workForeground = UIApplication.sharedApplication.applicationState == UIApplicationStateActive;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    for (NSNotificationName name in @[UIApplicationDidBecomeActiveNotification, UIApplicationWillResignActiveNotification]) {
      [center addObserverForName:name object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* note) {
        const double at = CACurrentMediaTime();
        workForeground = [note.name isEqualToString:UIApplicationDidBecomeActiveNotification];
        // a suspended gesture may never deliver its release.
        if (!workForeground) touching = scrollDragging = scrollDecelerating = enteringRoute = leavingRoute = false;
        lastInputAt = at;
        syncWork(at);
      }];
    }
  }
  syncWork(now);
}

NSArray* describeWork(const WorkWindow* windows, size_t count) {
  static NSArray* const kinds = @[@"commit", @"mount", @"layout", @"tick", @"shader"];
  NSMutableArray* rows = [NSMutableArray arrayWithCapacity:count];
  for (size_t i = 0; i < count; ++i) {
    const auto& window = windows[i];
    NSMutableArray* operations = [NSMutableArray array];
    for (size_t k = 0; k < std::size(window.operations); ++k) {
      const auto& op = window.operations[k];
      if (!op.count) continue;
      NSMutableArray* drivers = [NSMutableArray array];
      for (const auto& source : op.drivers) {
        if (!source.count) break;
        NSMutableDictionary* driver = [@{@"driver": @(source.name) ?: @"unknown", @"count": @(source.count),
                                         @"totalMs": @(source.seconds * 1000)} mutableCopy];
        if (source.node) driver[@"node"] = @(source.node);
        if (*source.property) driver[@"property"] = @(source.property) ?: @"unknown";
        [drivers addObject:driver];
      }
      [operations addObject:@{@"kind": kinds[k], @"count": @(op.count), @"totalMs": @(op.seconds * 1000),
                              @"drivers": drivers}];
    }
    [rows addObject:@{@"kind": window.state == WorkState::Idle ? @"idle" : window.state == WorkState::Scroll ? @"scroll" : @"animation", @"route": @(window.route) ?: @"unknown",
                      @"target": @(window.target) ?: @"", @"startWallMs": @(workWallOriginMs + window.start * 1000),
                      @"durationMs": @((window.end - window.start) * 1000), @"operations": operations}];
  }
  return rows;
}

NSArray* journalWork(double from, double until) {
  std::vector<WorkWindow> covered;
  {
    const std::lock_guard<std::mutex> guard(workLock);
    for (const auto& window : recentWork) {
      if (window.start >= from && window.end <= until) covered.push_back(window);
    }
  }
  return describeWork(covered.data(), covered.size());
}

void noteInput(bool sync = true) {
  const double now = CACurrentMediaTime();
  if (PeachProfilerActive) PeachProfilerRecordInteractionTime(now);
  lastInputAt = now;
  if (sync) syncWork(now);
}

void noteScrollPhase(uint32_t phase) {
  noteInput(false);
  switch (phase) {
    case PEACH_SCROLL_DRAG_BEGAN: scrollDragging = true; break;
    case PEACH_SCROLL_DRAG_ENDED: scrollDragging = false; break;
    case PEACH_SCROLL_MOMENTUM_BEGAN: scrollDecelerating = true; break;
    default: scrollDragging = scrollDecelerating = false; break;
  }
  syncWork(lastInputAt);
}

void resetTurnPhases() {
  for (double& value : turnPhaseSeconds) value = 0;
  phaseDepth = 0;
  activePhaseStart = 0;
}

void flushActivePhase(double now) {
  if (phaseDepth == 0 || !activePhaseStart) return;
  const double delta = std::max(0.0, now - activePhaseStart);
  const size_t idx = static_cast<size_t>(phaseStack[phaseDepth - 1]);
  if (idx < kStallPhaseCount) turnPhaseSeconds[idx] += delta;
  activePhaseStart = now;
}

void observeCACommit(CFRunLoopObserverRef, CFRunLoopActivity, void*) {
  PeachProfilerMainBusy(false);
  if (!hasPendingProfilerTurn) return;
  hasPendingProfilerTurn = false;
  const double now = CACurrentMediaTime();
  const double caSec = caCommitStart ? std::max(0.0, now - caCommitStart) : 0.0;
  caCommitStart = 0;
  PeachProfilerRecordTurn(pendingTurnStart, pendingTurnDuration, pendingTurnPhases, kStallPhaseCount, caSec);
}

void observeMain(CFRunLoopObserverRef, CFRunLoopActivity activity, void*) {
  if (!PeachDiagnosticsEnabled && !PeachProfilerActive && !PeachDevStallEnabled) {
    if (mainBusySince.load(relaxed) != 0) {
      mainBusySince.store(0, relaxed);
      hasPendingProfilerTurn = false;
      caCommitStart = 0;
      slowTurnWatch.setBusy(false);
    }
    return;
  }
  if (activity == kCFRunLoopBeforeWaiting || activity == kCFRunLoopExit) {
    // uikit layout and the core animation commit still run after this observer before waiting.
    if (activity == kCFRunLoopExit || !caCommitObserverInstalled) PeachProfilerMainBusy(false);
    const double start = mainBusySince.exchange(0, relaxed);
    if (!start) return;
    const double now = CACurrentMediaTime();
    const double elapsed = now - start;
    if (PeachDiagnosticsEnabled && elapsed >= slowRunLoopTurn) {
      SlowTurn turn{clockMs(now), uint32_t(std::min(elapsed * 1e6, double(maxValue)))};
      append(Kind::MainRunLoopBusy, turn.busyUs, turn.atMs);
      turn.depth = slowTurnWatch.take(turn.pcs);
      if (turn.depth) {
        const std::lock_guard<std::mutex> guard(slowTurnLock);
        slowTurns[slowTurnCount++ % slowTurnCapacity] = turn;
      }
    }
    slowTurnWatch.setBusy(false);
    if (PeachDevStallEnabled || PeachProfilerActive) {
      flushActivePhase(now);
      if (PeachProfilerActive) {
        if (activity == kCFRunLoopBeforeWaiting && caCommitObserverInstalled) {
          pendingTurnStart = start;
          pendingTurnDuration = elapsed;
          for (size_t i = 0; i < kStallPhaseCount; ++i) pendingTurnPhases[i] = turnPhaseSeconds[i];
          caCommitStart = now;
          hasPendingProfilerTurn = true;
        } else {
          PeachProfilerRecordTurn(start, elapsed, turnPhaseSeconds, kStallPhaseCount, 0.0);
        }
      }
      if (PeachDevStallEnabled && elapsed >= devStallThresholdSeconds) {
        const double ms = elapsed * 1000.0;
        ++devStallStats.turnsOver8ms;
        if (elapsed >= 0.016) ++devStallStats.turnsOver16ms;
        if (ms > devStallStats.maxTurnMs) devStallStats.maxTurnMs = ms;
        devStallStats.totalStallMs += ms;
        double attributed = 0;
        for (size_t i = 0; i < kStallPhaseCount; ++i) {
          const double phaseMs = turnPhaseSeconds[i] * 1000.0;
          devStallStats.phaseMs[i] += phaseMs;
          attributed += phaseMs;
        }
        const double otherMs = std::max(0.0, ms - attributed);
        const char* route = devCurrentRoute;
        if (PeachDiagnosticsEnabled && timeline) {
          const uint32_t routeId = timeline->currentRoute.load(relaxed);
          const uint32_t count = timeline->routeCount.load(acquire);
          if (routeId > 0 && routeId <= count) route = timeline->routes[routeId - 1];
        }
        std::fprintf(stderr,
          "[PeachStall] %.2fms (js=%.2fms react=%.2fms mount=%.2fms md=%.2fms img=%.2fms other=%.2fms route=%s)\n",
          ms,
          turnPhaseSeconds[static_cast<size_t>(PeachStallPhase::JavaScriptTask)] * 1000.0,
          turnPhaseSeconds[static_cast<size_t>(PeachStallPhase::ReactCommit)] * 1000.0,
          turnPhaseSeconds[static_cast<size_t>(PeachStallPhase::Mount)] * 1000.0,
          turnPhaseSeconds[static_cast<size_t>(PeachStallPhase::Markdown)] * 1000.0,
          turnPhaseSeconds[static_cast<size_t>(PeachStallPhase::Image)] * 1000.0,
          otherMs,
          route);
      }
      resetTurnPhases();
    }
  } else if (mainBusySince.load(relaxed) == 0) {
    const double now = CACurrentMediaTime();
    mainBusySince.store(now, relaxed);
    PeachProfilerMainBusy(true);
    slowTurnWatch.setBusy(true);
    if (PeachDevStallEnabled || PeachProfilerActive) resetTurnPhases();
  }
}

NSArray* slowTurnStacks(uint32_t earliest, uint32_t latest) {
  SlowTurn turns[slowTurnCapacity];
  size_t count = 0;
  {
    const std::lock_guard<std::mutex> guard(slowTurnLock);
    for (uint64_t i = slowTurnCount > slowTurnCapacity ? slowTurnCount - slowTurnCapacity : 0; i < slowTurnCount; ++i) {
      const SlowTurn& turn = slowTurns[i % slowTurnCapacity];
      if (turn.atMs >= earliest && turn.atMs <= latest) turns[count++] = turn;
    }
  }
  NSMutableArray* stacks = [NSMutableArray arrayWithCapacity:count];
  for (size_t i = 0; i < count; ++i)
    [stacks addObject:@{@"atMs": @(turns[i].atMs), @"busyMs": @(turns[i].busyUs / 1000),
      @"frames": PeachProfilerDescribeStack(turns[i].pcs, turns[i].depth)}];
  return stacks;
}

void installMainObserverIfNeeded() {
  if (mainObserverInstalled) return;
  mainObserverInstalled = true;
  CFRunLoopObserverContext context{};
  CFRunLoopObserverRef observer = CFRunLoopObserverCreate(kCFAllocatorDefault,
    kCFRunLoopBeforeSources | kCFRunLoopAfterWaiting | kCFRunLoopBeforeWaiting | kCFRunLoopExit,
    true, 0, observeMain, &context);
  CFRunLoopAddObserver(CFRunLoopGetMain(), observer, kCFRunLoopCommonModes);
  CFRelease(observer);
}

void installCACommitObserverIfNeeded() {
  if (caCommitObserverInstalled) return;
  caCommitObserverInstalled = true;
  CFRunLoopObserverContext context{};
  // Core Animation commits at order 2000000 on kCFRunLoopBeforeWaiting; 2100000 runs right after.
  CFRunLoopObserverRef observer = CFRunLoopObserverCreate(kCFAllocatorDefault,
    kCFRunLoopBeforeWaiting, true, 2100000, observeCACommit, &context);
  CFRunLoopAddObserver(CFRunLoopGetMain(), observer, kCFRunLoopCommonModes);
  CFRelease(observer);
}

uint8_t stallPhaseForKind(PeachDiagnosticKind kind) {
  switch (kind) {
    case Kind::Mount: return static_cast<uint8_t>(PeachStallPhase::Mount);
    case Kind::ReactCommit: return static_cast<uint8_t>(PeachStallPhase::ReactCommit);
    case Kind::JavaScriptTask: return static_cast<uint8_t>(PeachStallPhase::JavaScriptTask);
    default: return static_cast<uint8_t>(PeachStallPhase::Count);
  }
}
}

@implementation PeachDiagnostics {
  dispatch_queue_t _queue;
  dispatch_source_t _timer;
  NSURL* _outbox;
  NSURL* _previousJournal;
  NSURLSession* _session;
  NSURL* _destination;
  NSDictionary<NSString*, NSString*>* _headers;
  thread_t _mainThread;
  uintptr_t _stackTop;
  uintptr_t _stackBottom;
  NSMutableArray* _hangSamples;
  NSDictionary* _metadataOptions;
  NSDictionary* _appMetadata;
  uint32_t _hangObservedMs;
  BOOL _uploading;
  double _retryAt;
  double _memoryAt;
  double _reportedBusySince;
  CADisplayLink* _frameObserver;
  double _frameObserverUntil;
  double _previousFrameTimestamp;
  double _previousDisplayInterval;
  uint32_t _startupReportAt;
  uint32_t _nextNavigationReportAt;
}

- (void)start {
  NSURL* support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
    inDomains:NSUserDomainMask].firstObject;
  _outbox = [support URLByAppendingPathComponent:@"OneDiagnostics" isDirectory:YES];
  [NSFileManager.defaultManager createDirectoryAtURL:support withIntermediateDirectories:YES
    attributes:@{NSFileProtectionKey: NSFileProtectionCompleteUntilFirstUserAuthentication} error:nullptr];
  NSURL* journal = [support URLByAppendingPathComponent:@"OneDiagnostics.timeline"];
  NSURL* previous = [support URLByAppendingPathComponent:@"OneDiagnostics.previous"];
  if (support && rename(journal.fileSystemRepresentation, previous.fileSystemRepresentation) == 0)
    _previousJournal = previous;
  if (support) {
    const int file = open(journal.fileSystemRepresentation, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (file >= 0) {
      if (ftruncate(file, sizeof(Journal)) == 0) {
        void* bytes = mmap(nullptr, sizeof(Journal), PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
        if (bytes != MAP_FAILED) {
          auto* journal = new (bytes) Journal;
          timeline = &journal->timeline;
          fatalException = &journal->fatal;
        }
      }
      close(file);
    }
  }
  if (!timeline) timeline = new Timeline;
  NSString* build = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"0";
  strlcpy(timeline->build, build.UTF8String, sizeof(timeline->build));
  strlcpy(timeline->uuid, ownExecutableUUID().UTF8String, sizeof(timeline->uuid));
  if (fatalException) {
    {
      const std::lock_guard<std::mutex> guard(exceptionLock);
      previousPreprocessor = objc_setExceptionPreprocessor(preprocessException);
    }
    previousUncaughtHandler = NSGetUncaughtExceptionHandler();
    NSSetUncaughtExceptionHandler(recordUncaughtException);
  }
  PeachDiagnosticsEnabled = true;
  _mainThread = mach_thread_self();
  _stackTop = uintptr_t(pthread_get_stackaddr_np(pthread_self()));
  _stackBottom = _stackTop - pthread_get_stacksize_np(pthread_self());
  id metadataOptions = [NSBundle.mainBundle objectForInfoDictionaryKey:@"OneV3DiagnosticsMetadata"];
  if ([metadataOptions isKindOfClass:NSDictionary.class]) _metadataOptions = metadataOptions;
  _queue = dispatch_queue_create("one.ios.diagnostics", DISPATCH_QUEUE_SERIAL_WITH_AUTORELEASE_POOL);
  NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
  for (NSNotificationName name in @[
    UIApplicationDidBecomeActiveNotification, UIApplicationWillResignActiveNotification,
    UIApplicationDidEnterBackgroundNotification, UIApplicationWillEnterForegroundNotification,
    UIApplicationDidReceiveMemoryWarningNotification, UIKeyboardWillShowNotification,
    UIKeyboardWillHideNotification, NSProcessInfoThermalStateDidChangeNotification,
    NSProcessInfoPowerStateDidChangeNotification,
  ]) [center addObserver:self selector:@selector(notified:) name:name object:nil];

  const uint32_t lifecycle = currentLifecycle();
  foreground.store(lifecycle == 1, relaxed);
  PeachDiagnosticEvent(Kind::Lifecycle, lifecycle);
  PeachDiagnosticEvent(Kind::Thermal, uint32_t(NSProcessInfo.processInfo.thermalState));
  PeachDiagnosticEvent(Kind::LowPower, NSProcessInfo.processInfo.lowPowerModeEnabled);
  installMainObserverIfNeeded();
  slowTurnWatch.start(slowRunLoopTurn);

  id delay = [NSBundle.mainBundle objectForInfoDictionaryKey:@"OneV3DiagnosticsStartupDelayMs"];
  const double startupDelay = [delay isKindOfClass:NSNumber.class] ? [delay doubleValue] : 0;
  if (startupDelay > 0 && startupDelay <= windowMs) _startupReportAt = clockMs() + uint32_t(startupDelay);

  _timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, _queue);
  dispatch_source_set_timer(_timer, DISPATCH_TIME_NOW, NSEC_PER_SEC / 4, NSEC_PER_SEC / 20);
  dispatch_source_set_event_handler(_timer, ^{ [self checkHealth]; });
  dispatch_activate(_timer);
  // only diagnostic builds use metrickit; linking it would load it on every launch.
  dispatch_async(_queue, ^{
    NSData* previous = [self previousTimeline];
    const Timeline* source = readTimeline(previous);
    if (const FatalException* fatal = source ? readFatalException(previous) : nullptr) {
      [self writeReport:@"native-crash" at:fatal->atMs hangMs:0 stacks:@[] source:source overrides:@{
        @"signal": @(SIGABRT), @"pid": @(source->pid), @"objcException": exceptionDetails(*fatal, *source),
        @"crashPCs": exceptionPCs(fatal->crashTrace),
      }];
    }
    dlopen("/System/Library/Frameworks/MetricKit.framework/MetricKit", RTLD_NOW);
    // metrickit's swift replacement requires ios 27.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    MXMetricManager* manager = (MXMetricManager*)[NSClassFromString(@"MXMetricManager") sharedManager];
    [manager addSubscriber:self];
#pragma clang diagnostic pop
  });

  if (_startupReportAt) {
    [self observeFramesFor:startupDelay / 1000];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(startupDelay * NSEC_PER_MSEC)), _queue, ^{
      [self writeReport:@"startup" at:clockMs() hangMs:0 stacks:@[] source:timeline overrides:nil];
    });
  }
}

- (void)observeFramesFor:(double)seconds {
  if (!PeachDiagnosticsEnabled) return;
  _frameObserverUntil = std::max(_frameObserverUntil, CACurrentMediaTime() + seconds);
  if (!_frameObserver) {
    _frameObserver = [CADisplayLink displayLinkWithTarget:self selector:@selector(observeFrame:)];
    // a link without a range is called at 60 Hz on a 120 Hz phone and cannot see a missed refresh.
    _frameObserver.preferredFrameRateRange = CAFrameRateRangeMake(80, 120, 120);
    [_frameObserver addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
  }
  if (observingFrames) return;
  _previousFrameTimestamp = 0;
  _previousDisplayInterval = 0;
  observingFrames = true;
  _frameObserver.paused = NO;
  [profilerDisplayLink syncClock];
}

- (void)pauseFrameObserver {
  _frameObserver.paused = YES;
  _frameObserverUntil = 0;
  observingFrames = false;
  [profilerDisplayLink syncClock];
}

- (void)observeFrame:(CADisplayLink*)link {
  const double timestamp = link.timestamp;
  const double target = link.targetTimestamp;
  const double interval = target - timestamp;
  PeachDiagnosticNoteFrameDeadline(target, interval);
  [profilerDisplayLink recordTimestamp:timestamp interval:interval];
  if (foreground.load(relaxed)) {
    recordFrame(timestamp, interval, _previousFrameTimestamp, _previousDisplayInterval);
    _previousFrameTimestamp = timestamp;
    _previousDisplayInterval = interval;
  }
  const double now = CACurrentMediaTime();
  if (now >= _frameObserverUntil && PeachDiagnosticsInteraction(now).idle) [self pauseFrameObserver];
}

- (NSData*)previousTimeline {
  return _previousJournal ? [NSData dataWithContentsOfURL:_previousJournal
    options:NSDataReadingMappedIfSafe error:nullptr] : nil;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
- (void)didReceiveMetricPayloads:(NSArray<MXMetricPayload*>*)payloads {
  dispatch_async(_queue, ^{
    for (MXMetricPayload* payload in payloads) {
      NSMeasurement<NSUnit*>* ratio = payload.animationMetrics.scrollHitchTimeRatio;
      if (!ratio || !std::isfinite(ratio.doubleValue)) continue;
      const uint64_t from = uint64_t(payload.timeStampBegin.timeIntervalSince1970 * 1000);
      const uint64_t until = uint64_t(payload.timeStampEnd.timeIntervalSince1970 * 1000);
      [self writeReport:@"metric-kit-scroll-hitch" at:0 hangMs:0 stacks:@[] source:nullptr overrides:@{
        @"build": @"unknown", @"timeMs": @(until),
        @"metricKitWindowStartMs": @(from), @"metricKitWindowEndMs": @(until),
        @"metricKitLatestApplicationVersion": payload.latestApplicationVersion,
        @"metricKitIncludesMultipleApplicationVersions": @(payload.includesMultipleApplicationVersions),
        @"scrollHitchTimeRatio": @(ratio.doubleValue), @"scrollHitchTimeRatioUnit": ratio.unit.symbol,
      }];
    }
  });
}

- (void)didReceiveDiagnosticPayloads:(NSArray<MXDiagnosticPayload*>*)payloads {
  dispatch_async(_queue, ^{
    NSData* previous = [self previousTimeline];
    const auto* journal = readTimeline(previous);
    const uint64_t head = journal ? journal->head.load(relaxed) : 0;
    const uint32_t last = head ? uint32_t(journal->entries[(head - 1) % capacity].load(relaxed) >> 32) : 0;
    NSString* image = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleExecutable"];
    for (MXDiagnosticPayload* payload in payloads) {
      const uint64_t from = uint64_t(payload.timeStampBegin.timeIntervalSince1970 * 1000);
      const uint64_t until = uint64_t(payload.timeStampEnd.timeIntervalSince1970 * 1000);
      for (MXCrashDiagnostic* crash in payload.crashDiagnostics) {
        NSData* data = crash.callStackTree.JSONRepresentation;
        NSDictionary* tree = data.length > 0 && data.length <= 384 * 1024
          ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
        if (![tree isKindOfClass:NSDictionary.class]) tree = @{};
        NSString* build = crash.metaData.applicationBuildVersion ?: @"0";
        NSString* uuid = nil;
        for (NSDictionary* callStack in tree[@"callStackTree"][@"callStacks"]) {
          uuid = firstFrameUUID(callStack[@"callStackRootFrames"], image);
          if (uuid) break;
        }
        const bool matches = head && crash.metaData.pid == journal->pid &&
          [build isEqualToString:@(journal->build)] &&
          (!uuid || [uuid caseInsensitiveCompare:@(journal->uuid)] == NSOrderedSame) &&
          until >= journal->wallMs && from <= journal->wallMs + last + windowMs;
        const FatalException* fatal = matches && crash.signal.intValue == SIGABRT ? readFatalException(previous) : nullptr;
        const uint32_t at = fatal ? fatal->atMs : last;
        NSMutableDictionary* overrides = [@{
          @"build": build, @"timeMs": @(matches ? journal->wallMs + at : until),
          @"metricKitWindowStartMs": @(from), @"metricKitWindowEndMs": @(until),
          @"executableUUID": uuid ?: (matches ? @(journal->uuid) : @""),
          @"crashStackTree": tree, @"signal": crash.signal ?: @0,
          @"exceptionType": crash.exceptionType ?: @0, @"pid": @(crash.metaData.pid),
          @"exceptionCode": crash.exceptionCode ?: @0, @"terminationReason": crash.terminationReason ?: @"",
          @"virtualMemoryRegionInfo": crash.virtualMemoryRegionInfo ?: @"",
        } mutableCopy];
        if (fatal) overrides[@"objcException"] = exceptionDetails(*fatal, *journal);
        [self writeReport:@"native-crash" at:matches ? at : 0 hangMs:0 stacks:@[]
          source:matches ? journal : nullptr overrides:overrides];
      }
    }
  });
}

#pragma clang diagnostic pop

- (void)notified:(NSNotification*)notification {
  if (!NSThread.isMainThread) {
    dispatch_async(dispatch_get_main_queue(), ^{ [self notified:notification]; });
    return;
  }
  NSString* name = notification.name;
  if ([name isEqualToString:UIApplicationDidReceiveMemoryWarningNotification]) {
    PeachDiagnosticEvent(Kind::MemoryWarning);
    [self capture:@"memory-warning" at:clockMs() hangMs:0];
  } else if ([name isEqualToString:UIKeyboardWillShowNotification] || [name isEqualToString:UIKeyboardWillHideNotification]) {
    PeachDiagnosticEvent(Kind::Keyboard, [name isEqualToString:UIKeyboardWillShowNotification]);
  } else if ([name isEqualToString:NSProcessInfoThermalStateDidChangeNotification]) {
    PeachDiagnosticEvent(Kind::Thermal, uint32_t(NSProcessInfo.processInfo.thermalState));
  } else if ([name isEqualToString:NSProcessInfoPowerStateDidChangeNotification]) {
    PeachDiagnosticEvent(Kind::LowPower, NSProcessInfo.processInfo.lowPowerModeEnabled);
  } else {
    const bool active = [name isEqualToString:UIApplicationDidBecomeActiveNotification];
    foreground.store(active, relaxed);
    lifecycleChangedAt.store(CACurrentMediaTime(), relaxed);
    if (active) {
      mainBusySince.store(CACurrentMediaTime(), relaxed);
      const uint32_t now = clockMs();
      if (now < _startupReportAt) [self observeFramesFor:double(_startupReportAt - now) / 1000];
    } else if (observingFrames) {
      [self pauseFrameObserver];
    }
    PeachDiagnosticEvent(Kind::Lifecycle, active ? 1 :
      [name isEqualToString:UIApplicationWillResignActiveNotification] ? 2 :
      [name isEqualToString:UIApplicationDidEnterBackgroundNotification] ? 3 : 4);
    if (active) dispatch_async(_queue, ^{ [self upload]; });
  }
}

- (void)checkHealth {
  if (!PeachDiagnosticsEnabled) return;
  if (const uint32_t hitch = pendingHitch.exchange(0, relaxed))
    [self writeReport:@"frame-hitch-burst" at:hitch hangMs:0 stacks:@[] source:timeline overrides:nil];
  uint32_t finished = navigationFinishedAt.load(acquire);
  const uint32_t reportAt = clockMs();
  if (finished > _startupReportAt && reportAt >= _nextNavigationReportAt &&
      reportAt - finished >= navigationTail * 1000 &&
      navigationFinishedAt.compare_exchange_strong(finished, 0, relaxed)) {
    _nextNavigationReportAt = reportAt + navigationReportIntervalMs;
    [self writeReport:@"navigation" at:reportAt hangMs:0 stacks:@[] source:timeline overrides:nil];
  }
  if (!foreground.load(relaxed)) {
    if (_hangSamples) [self finishHang];
    return;
  }
  const double now = CACurrentMediaTime();
  const double busy = mainBusySince.load(relaxed);
  if (_hangSamples && busy != _reportedBusySince) [self finishHang];
  if (busy && now - busy >= 0.4 && (busy != _reportedBusySince || _hangSamples)) {
    if (!_hangSamples) {
      _reportedBusySince = busy;
      _hangSamples = [NSMutableArray arrayWithCapacity:3];
    }
    _hangObservedMs = uint32_t((now - busy) * 1000);
    [_hangSamples addObject:@{@"atMs": @(clockMs(now)), @"pcs": [self mainThreadStack]}];
    if (_hangSamples.count == 3) [self finishHang];
  }
  if (now >= _memoryAt) {
    _memoryAt = now + 5;
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
      const uint32_t mib = uint32_t(info.phys_footprint >> 20);
      dispatch_async(dispatch_get_main_queue(), ^{ PeachDiagnosticEvent(Kind::MemoryMiB, mib); });
    }
  }
  if (_retryAt && now >= _retryAt) [self upload];
}

- (NSArray<NSString*>*)mainThreadStack {
  arm_thread_state64_t state{};
  mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
  if (thread_get_state(_mainThread, ARM_THREAD_STATE64,
      reinterpret_cast<thread_state_t>(&state), &count) != KERN_SUCCESS) return @[];
  NSMutableArray<NSString*>* result = [NSMutableArray arrayWithCapacity:16];
  [result addObject:[NSString stringWithFormat:@"0x%llx", uint64_t(arm_thread_state64_get_pc(state))]];
  uintptr_t fp = arm_thread_state64_get_fp(state);
  while (result.count < 16 && fp >= _stackBottom && fp <= _stackTop - 16 && !(fp & 15)) {
    uintptr_t frame[2]{};
    vm_size_t copied = 0;
    if (vm_read_overwrite(mach_task_self(), fp, sizeof(frame),
        vm_address_t(frame), &copied) != KERN_SUCCESS || copied != sizeof(frame) || !frame[1]) break;
    const auto pc = uint64_t(ptrauth_strip(reinterpret_cast<void*>(frame[1]), ptrauth_key_return_address));
    [result addObject:[NSString stringWithFormat:@"0x%llx", pc]];
    if (frame[0] <= fp) break;
    fp = frame[0];
  }
  return result;
}

- (void)finishHang {
  NSArray* stacks = _hangSamples;
  _hangSamples = nil;
  [self writeReport:@"main-thread-hang" at:clockMs(_reportedBusySince) hangMs:_hangObservedMs
    stacks:stacks source:timeline overrides:nil];
}

- (void)capture:(NSString*)reason at:(uint32_t)time hangMs:(uint32_t)hangMs {
  if (!PeachDiagnosticsEnabled) return;
  dispatch_async(_queue, ^{ [self writeReport:reason at:time hangMs:hangMs stacks:@[]
    source:timeline overrides:nil]; });
}

- (void)setMetadata:(NSDictionary*)metadata {
  if (!metadata || !_metadataOptions.count) return;
  dispatch_async(_queue, ^{
    NSMutableDictionary* accepted = [NSMutableDictionary dictionary];
    for (NSString* key in self->_metadataOptions) {
      id options = self->_metadataOptions[key];
      id value = metadata[key];
      if ([options isKindOfClass:NSArray.class] && [value isKindOfClass:NSString.class] &&
          [options containsObject:value]) accepted[key] = value;
    }
    self->_appMetadata = accepted;
  });
}

- (void)writeReport:(NSString*)reason at:(uint32_t)time hangMs:(uint32_t)hangMs
    stacks:(NSArray*)stacks source:(const Timeline*)source overrides:(NSDictionary*)overrides {
  if (!_outbox || !PeachDiagnosticsEnabled) return;
  const bool workOnly = [reason isEqualToString:@"idle-work"] || [reason isEqualToString:@"animation-work"];
  const uint32_t lengthMs = workOnly ? 5000 : windowMs;
  const uint32_t earliest = time > lengthMs ? time - lengthMs : 0;
  const uint32_t lastKnownRoute = source ? source->currentRoute.load(relaxed) : 0;
  const uint64_t end = source ? source->head.load(acquire) : 0;
  const uint64_t first = end > capacity ? end - capacity : 0;
  const uint32_t routeCount = source
    ? std::min(source->routeCount.load(acquire), uint32_t(std::size(source->routes))) : 0;
  NSMutableArray* routes = [NSMutableArray arrayWithCapacity:routeCount];
  for (uint32_t i = 0; i < routeCount; ++i) [routes addObject:@(source->routes[i])];
  const uint64_t launchTime = source ? source->wallMs : 0;
  NSNumber* stampedAt = overrides[@"timeMs"] ?: @(launchTime + time);
  NSString* build = overrides[@"build"] ?: @(source->build);
  NSString* name = [NSString stringWithFormat:@"one-ios-%@-%@-%@.json", build, stampedAt,
    NSUUID.UUID.UUIDString.lowercaseString];
  NSData* deviceJSON = [NSJSONSerialization dataWithJSONObject:
    @{@"id": @"one-v3-ios", @"platform": @"ios", @"appVersion": build} options:0 error:nullptr];
  NSData* eventJSON = [NSJSONSerialization dataWithJSONObject:
    @{@"name": name, @"tsMs": stampedAt} options:0 error:nullptr];
  if (!deviceJSON.length || !eventJSON.length) return;
  NSMutableData* body = [NSMutableData dataWithBytes:"{\"device\":" length:10];
  [body appendData:deviceJSON];
  [body appendBytes:",\"events\":[" length:11];
  [body appendBytes:eventJSON.bytes length:eventJSON.length - 1];
  [body appendBytes:",\"details\":{\"events\":[" length:22];
  uint32_t longest = 0;
  uint32_t dropped = 0;
  uint32_t screen = 0;
  uint32_t routeAtCapture = 0;
  bool sawRoute = false;
  bool comma = false;
  for (uint64_t i = workOnly ? end : first; i < end; ++i) {
    const uint64_t entry = source->entries[i % capacity].load(relaxed);
    const uint32_t elapsed = uint32_t(entry >> 32);
    const uint32_t kind = uint32_t(entry >> 24) & 255;
    const uint32_t value = uint32_t(entry) & maxValue;
    if (kind == uint32_t(Kind::Route)) {
      sawRoute = true;
      if (elapsed <= time) routeAtCapture = value;
      if (elapsed < earliest) screen = value;
    }
    if (elapsed < earliest || elapsed > time) continue;
    if (kind == uint32_t(Kind::Frame)) longest = std::max(longest, value);
    if (kind == uint32_t(Kind::DroppedFrames)) dropped += value;
    char row[48];
    const int length = snprintf(row, sizeof(row), "%s[%u,%u,%u]", comma ? "," : "", elapsed, kind, value);
    [body appendBytes:row length:size_t(length)];
    comma = true;
  }
  if (!sawRoute) screen = routeAtCapture = lastKnownRoute;
  const uint64_t endAfter = source ? source->head.load(acquire) : 0;
  NSMutableDictionary* metadata = [@{
    @"schema": @1, @"reason": reason, @"build": build, @"deviceModel": deviceModel(), @"executableUUID": source ? @(source->uuid) : @"",
    @"executableLoadAddress": source ? [NSString stringWithFormat:@"0x%llx", source->loadAddress] : @"",
    @"mainThreadStacks": stacks.count || source != timeline ? stacks : slowTurnStacks(earliest, time),
    @"launchTimeMs": @(launchTime), @"timeMs": stampedAt, @"windowStartMs": @(earliest),
    @"windowEndMs": @(time),
    @"initialRoute": @(screen), @"routeAtCapture": @(routeAtCapture <= routeCount ? routeAtCapture : 0),
    @"routes": routes, @"longestFrameUs": @(longest),
    @"droppedFrames": @(dropped), @"hangMs": @(hangMs),
    @"bufferWrappedDuringSnapshot": @(endAfter > first + capacity),
    @"kinds": diagnosticKinds(),
  } mutableCopy];
  if (overrides) [metadata addEntriesFromDictionary:overrides];
  if (source && source == timeline) {
    metadata[@"workWindows"] = journalWork(source->start + earliest / 1000.0, source->start + (time + 1.0) / 1000.0);
    for (NSString* key in _appMetadata) {
      if (!metadata[key] && ![key isEqualToString:@"events"]) metadata[key] = _appMetadata[key];
    }
  }
  NSData* header = [NSJSONSerialization dataWithJSONObject:metadata options:0 error:nullptr];
  if (!header.length) return;
  [body appendBytes:"]," length:2];
  [body appendBytes:static_cast<const char*>(header.bytes) + 1 length:header.length - 1];
  [body appendBytes:"}]}" length:3];
  NSFileManager* files = NSFileManager.defaultManager;
  if (![files createDirectoryAtURL:_outbox withIntermediateDirectories:YES
    attributes:@{NSFileProtectionKey: NSFileProtectionCompleteUntilFirstUserAuthentication} error:nullptr]) return;
  NSURL* file = [_outbox URLByAppendingPathComponent:name];
  if (![body writeToURL:file options:NSDataWritingAtomic error:nullptr]) return;
  NSArray<NSURL*>* pending = [self pendingReports];
  for (NSUInteger i = 0; i + 16 < pending.count; ++i)
    [files removeItemAtURL:pending[i] error:nullptr];
  [self upload];
}

- (NSArray<NSURL*>*)pendingReports {
  NSArray<NSURL*>* files = [NSFileManager.defaultManager contentsOfDirectoryAtURL:_outbox
    includingPropertiesForKeys:nil options:NSDirectoryEnumerationSkipsHiddenFiles error:nullptr];
  return [files sortedArrayUsingComparator:^NSComparisonResult(NSURL* left, NSURL* right) {
    return [left.lastPathComponent compare:right.lastPathComponent options:NSNumericSearch];
  }];
}

- (void)setDestination:(NSString*)url headers:(NSDictionary<NSString*, NSString*>*)headers {
  dispatch_async(_queue, ^{
    NSURL* destination = [NSURL URLWithString:url];
    if (!destination.host.length) destination = nil;
    if (destination != self->_destination && ![destination isEqual:self->_destination]) self->_retryAt = 0;
    if (![headers isEqualToDictionary:self->_headers]) self->_retryAt = 0;
    self->_destination = destination;
    self->_headers = headers;
    [self upload];
  });
}

- (void)upload {
  if (!_destination || _uploading || CACurrentMediaTime() < _retryAt) return;
  _retryAt = 0;
  NSURL* file = [self pendingReports].firstObject;
  if (!file) return;
  if (!_session) {
    NSURLSessionConfiguration* configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    configuration.timeoutIntervalForResource = 15;
    _session = [NSURLSession sessionWithConfiguration:configuration delegate:self delegateQueue:nil];
  }
  _uploading = YES;
  NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:_destination];
  request.HTTPMethod = @"POST";
  request.allHTTPHeaderFields = _headers;
  [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
  [[_session uploadTaskWithRequest:request fromFile:file
    completionHandler:^(NSData*, NSURLResponse* response, NSError* error) {
      dispatch_async(self->_queue, ^{
        self->_uploading = NO;
        NSInteger status = [response isKindOfClass:NSHTTPURLResponse.class]
          ? static_cast<NSHTTPURLResponse*>(response).statusCode : 0;
        if (!error && status >= 200 && status < 300) {
          [NSFileManager.defaultManager removeItemAtURL:file error:nullptr];
          [self upload];
        } else {
          self->_retryAt = CACurrentMediaTime() + 30;
        }
      });
    }] resume];
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response newRequest:(NSURLRequest*)request
    completionHandler:(void (^)(NSURLRequest*))completion {
  completion(nil);
}
@end

std::atomic_bool PeachDiagnosticsEnabled{false};
bool PeachWorkTrackingEnabled = false;
bool PeachDevStallEnabled = false;
bool PeachProfilerActive = false;

@implementation PeachProfilerDisplayLink {
  CADisplayLink* _link;
  double _prevTs;
  double _prevInterval;
  double _observeUntil;
  BOOL _active;
  BOOL _continuous;
  BOOL _observing;
}
- (void)setActive:(BOOL)active continuous:(BOOL)continuous {
  _active = active;
  _continuous = continuous;
  if (active) [self observeInteraction];
  else [self stopObserving];
}
- (void)syncClock {
  if (!_observing || observingFrames) {
    _link.paused = YES;
    return;
  }
  if (!_link) {
    _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
    _link.preferredFrameRateRange = CAFrameRateRangeMake(80, 120, 120);
    [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
  }
  _link.paused = NO;
}
- (void)stopObserving {
  _observing = NO;
  [self syncClock];
}
- (void)observeInteraction {
  if (!_active || (_continuous && _observing)) return;
  _observeUntil = CACurrentMediaTime() + idleAfterInput;
  if (_observing) return;
  _prevTs = 0;
  _prevInterval = 0;
  _observing = YES;
  [self syncClock];
}
- (void)tick:(CADisplayLink*)link {
  if (observingFrames) return;
  const double ts = link.timestamp;
  const double target = link.targetTimestamp;
  const double interval = target - ts;
  PeachDiagnosticNoteFrameDeadline(target, interval);
  [self recordTimestamp:ts interval:interval];
}
- (void)recordTimestamp:(double)ts interval:(double)interval {
  if (!_observing || ts <= _prevTs) return;
  if (!_continuous) {
    const double now = CACurrentMediaTime();
    if (now >= _observeUntil && PeachDiagnosticsInteraction(now).idle) {
      [self stopObserving];
      return;
    }
  }
  if (_prevTs > 0) {
    const double delta = ts - _prevTs;
    const bool cadenceChanged = std::abs(interval - _prevInterval) > 0.002;
    uint32_t dropped = 0;
    if (interval > 0 && !cadenceChanged && delta >= 1.5 * interval) {
      dropped = uint32_t(std::min(std::round(delta / interval) - 1, double(maxValue)));
    }
    PeachProfilerRecordFrame(ts, interval, delta, dropped);
  }
  _prevTs = ts;
  _prevInterval = interval;
}
@end

void PeachDiagnosticsEnableProfilerHooks(bool enabled, bool continuousFrames) {
  if (enabled) {
    // drop any stale turn timestamp left over from when the observer was inactive.
    if (!PeachDiagnosticsEnabled && !PeachDevStallEnabled) {
      mainBusySince.store(0, relaxed);
      hasPendingProfilerTurn = false;
      caCommitStart = 0;
    }
    activateWork(CACurrentMediaTime());
    installMainObserverIfNeeded();
    installCACommitObserverIfNeeded();
    if (!profilerDisplayLink) profilerDisplayLink = [PeachProfilerDisplayLink new];
    [profilerDisplayLink setActive:YES continuous:continuousFrames];
  } else {
    if (!PeachDiagnosticsEnabled && !PeachDevStallEnabled) {
      mainBusySince.store(0, relaxed);
      slowTurnWatch.setBusy(false);
    }
    hasPendingProfilerTurn = false;
    caCommitStart = 0;
    [profilerDisplayLink setActive:NO continuous:NO];
    syncWork(CACurrentMediaTime());
  }
}

NSString* PeachDiagnosticsExecutableUUID() {
  static NSString* cached = nil;
  if (!cached) cached = ownExecutableUUID();
  return cached;
}

const char* PeachDiagnosticsCurrentRouteName() {
  if (PeachDiagnosticsEnabled && timeline) {
    const uint32_t routeId = timeline->currentRoute.load(relaxed);
    const uint32_t count = timeline->routeCount.load(acquire);
    if (routeId > 0 && routeId <= count) return timeline->routes[routeId - 1];
  }
  return devCurrentRoute;
}

NSString* PeachDiagnosticsCurrentRoute() { return @(PeachDiagnosticsCurrentRouteName()); }

static std::atomic<double> latestFrameTargetSec{0};
static std::atomic<double> latestFrameIntervalSec{0};

void PeachDiagnosticNoteFrameDeadline(double targetSec, double intervalSec) {
  if (!(targetSec > 0) || intervalSec < 0.004 || intervalSec > 0.05) return;
  const double previous = latestFrameTargetSec.load(relaxed);
  if (targetSec >= previous) {
    latestFrameTargetSec.store(targetSec, relaxed);
    latestFrameIntervalSec.store(intervalSec, relaxed);
  }
}

bool PeachDiagnosticFrameDeadline(double* targetSec, double* intervalSec) {
  const double target = latestFrameTargetSec.load(relaxed);
  const double interval = latestFrameIntervalSec.load(relaxed);
  if (!(target > 0) || !(interval > 0)) return false;
  if (targetSec) *targetSec = target;
  if (intervalSec) *intervalSec = interval;
  return true;
}

void PeachDiagnosticReactFramePhase(double now) {
  double target, interval;
  if (!PeachDiagnosticFrameDeadline(&target, &interval)) return;
  const double since = now - (target - interval);
  if (since < 0 || (now > target && !PeachDiagnosticsInteraction(now).scrolling)) return;
  const auto at = clockMs(now);
  append(Kind::ReactFrameIntervalUs, uint32_t(interval * 1e6), at);
  append(Kind::ReactFramePhaseUs, uint32_t(std::min(since * 1e6, double(maxValue))), at);
}

NSDictionary* PeachDiagnosticCommitJournal(double from, double until) {
  if (!PeachDiagnosticsEnabled || !timeline) return nil;
  const uint32_t earliest = clockMs(from), latest = clockMs(until);
  const uint64_t end = timeline->head.load(acquire);
  NSMutableArray* events = [NSMutableArray array];
  for (uint64_t i = end > capacity ? end - capacity : 0; i < end; ++i) {
    const uint64_t entry = timeline->entries[i % capacity].load(relaxed);
    const uint32_t ms = uint32_t(entry >> 32), kind = uint32_t(entry >> 24) & 255;
    if (ms >= earliest && ms <= latest && ((kind >= uint32_t(Kind::ReactPass) && kind <= uint32_t(Kind::MountBatch)) ||
        kind == uint32_t(Kind::Mount) || kind == uint32_t(Kind::NativeScrollPhase) ||
        kind == uint32_t(Kind::ScrollCommitSlack))) {
      [events addObject:@[@(ms), @(kind), @(entry & maxValue)]];
    }
  }
  return @{@"launchTimeMs": @(timeline->wallMs), @"timeMs": @(timeline->wallMs + latest),
    @"kinds": diagnosticKinds(), @"events": events};
}

uint32_t PeachDiagnosticNextMountBatch() {
  static uint32_t last = 0;
  return last = last % maxValue + 1;
}

PeachInteractionState PeachDiagnosticsInteraction(double now) {
  const double since = lastInputAt ? std::max(0.0, now - lastInputAt) : -1;
  const bool scrolling = scrollDragging || scrollDecelerating;
  const double idleAt = touching || scrolling ? HUGE_VAL : (lastInputAt ? lastInputAt + idleAfterInput : 0);
  return {now >= idleAt, touching, scrolling, since, idleAt};
}

#if !TARGET_OS_SIMULATOR
@interface PeachScrollPresentationProbe : NSObject
- (instancetype)initWithWindow:(UIWindow*)window;
- (void)markUpdate:(UIUpdateInfo*)update;
- (void)measureFor:(double)milliseconds complete:(void (^)(NSDictionary*))complete;
- (void)stop;
@end

static __weak UIWindow* scrollPresentationWindow;
static PeachScrollPresentationProbe* scrollPresentationProbe;

static void stopScrollPresentationProbe() {
  [scrollPresentationProbe stop];
  scrollPresentationProbe = nil;
  scrollPresentationWindow = nil;
}

static PeachScrollPresentationProbe* scrollPresentationProbeForWindow(UIWindow* window) {
  if (scrollPresentationWindow != window) {
    stopScrollPresentationProbe();
    scrollPresentationWindow = window;
    scrollPresentationProbe = [[PeachScrollPresentationProbe alloc] initWithWindow:window];
  }
  return scrollPresentationProbe;
}
#endif

void PeachStartDiagnostics() {
  activateWork(CACurrentMediaTime());
  PeachProfilerInit();
  static bool devChecked = false;
  if (!devChecked) {
    devChecked = true;
    bool enableDev = false;
    double thresholdMs = 8.0;
    if (const char* env = std::getenv("PEACH_DEV_STALL_MS")) {
      const double parsed = std::strtod(env, nullptr);
      if (parsed > 0 && std::isfinite(parsed)) {
        enableDev = true;
        thresholdMs = parsed;
      }
    } else {
      id bundleURL = [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"];
      id explicitFlag = [NSBundle.mainBundle objectForInfoDictionaryKey:@"OneV3DevStallWarning"];
#if DEBUG
      enableDev = ![explicitFlag isEqual:@NO];
#else
      enableDev = bundleURL != nil || [explicitFlag isEqual:@YES];
#endif
    }
    if (enableDev) {
      devStallThresholdSeconds = thresholdMs / 1000.0;
      PeachDevStallEnabled = true;
      installMainObserverIfNeeded();
    }
  }
  if (recorder || ![[NSBundle.mainBundle objectForInfoDictionaryKey:@"OneV3InternalDiagnostics"] isEqual:@YES])
    return;
  recorder = [PeachDiagnostics new];
  [recorder start];
}

void PeachDiagnosticWork(PeachWorkKind kind, double endSec, double durationSec, const char* driver,
                         peach_node node, const char* property) {
  if (!PeachWorkTrackingEnabled || !pthread_main_np()) return;
  advanceWork(endSec);
  if (currentWork.state == WorkState::Other) return;
  auto& op = currentWork.operations[static_cast<unsigned>(kind)];
  op.add(durationSec);
  if (!driver) return;
  for (auto& source : op.drivers) {
    if (!source.count) {
      source.node = node;
      strlcpy(source.name, driver, sizeof(source.name));
      if (property) strlcpy(source.property, property, sizeof(source.property));
    } else if (source.node != node || strncmp(source.name, driver, sizeof(source.name) - 1) ||
               strncmp(source.property, property ?: "", sizeof(source.property) - 1)) continue;
    source.add(durationSec);
    return;
  }
}

void PeachDiagnosticAnimation(bool begin) {
  if (begin) ++declaredAnimations;
  else if (declaredAnimations) --declaredAnimations;
  if (PeachWorkTrackingEnabled) syncWork(CACurrentMediaTime());
}

void PeachDiagnosticCaptureWork(double now) {
  activateWork(now);
  syncWork(now, true);
  collectingCapture = true;
  capturedWork.clear();
}

struct PeachCapturedWork {
  std::vector<WorkWindow> windows;
};

std::shared_ptr<PeachCapturedWork> PeachDiagnosticTakeCapturedWork(double now, bool continueCapture) {
  syncWork(now, true);
  collectingCapture = continueCapture;
  auto captured = std::make_shared<PeachCapturedWork>();
  captured->windows = std::exchange(capturedWork, {});
  return captured;
}

NSArray* PeachDiagnosticDescribeCapturedWork(const PeachCapturedWork* captured) {
  if (!captured || captured->windows.empty()) return @[];
  return describeWork(captured->windows.data(), captured->windows.size());
}

NSString* PeachDiagnosticIdleOffender(double now) {
  advanceWork(now);
  if (currentWork.state != WorkState::Idle && currentWork.state != WorkState::Animation) return nil;
  const std::lock_guard<std::mutex> guard(workLock);
  if (recentWork.empty()) return nil;
  const auto& window = recentWork.back();
  if (window.state != currentWork.state || window.end < now - 2 || strcmp(currentWork.route, window.route) != 0) return nil;
  const int kind = workOffender(window);
  if (kind < 0) return nil;
  const auto& op = window.operations[kind];
  NSArray* names = @[@"commits", @"mounts", @"layouts", @"ticks", @"uniform writes"];
  return [NSString stringWithFormat:@"%@ · %.0f %@/s",
    window.state == WorkState::Idle ? @"Idle" : @"Animation", op.count / (window.end - window.start), names[kind]];
}

void PeachDiagnosticEvent(PeachDiagnosticKind kind, uint32_t value) {
  if (kind == Kind::Lifecycle && timeline) timeline->lastLifecycle.store(uint8_t(value + 1), relaxed);
  if (kind == Kind::MemoryMiB) syncWork(CACurrentMediaTime());
  if (kind == Kind::Input) {
    noteInput();
    [profilerDisplayLink observeInteraction];
  }
  if (!PeachDiagnosticsEnabled) return;
  append(kind, value, clockMs());
}

void PeachDiagnosticScroll(peach_core* core, peach_node node, peach_scroll_phase phase) {
  if (PeachWorkTrackingEnabled && (phase == PEACH_SCROLL_DRAG_BEGAN || phase == PEACH_SCROLL_MOMENTUM_BEGAN)) {
    size_t length = 0;
    const auto source = peach_interaction_target(core, node, workScrollTarget, sizeof(workScrollTarget)-1, &length);
    if (source == PEACH_INTERACTION_SOURCE_NONE || source == PEACH_INTERACTION_SOURCE_IGNORED || length >= sizeof(workScrollTarget))
      workScrollTarget[0] = 0;
    else workScrollTarget[length] = 0;
  }
  noteScrollPhase(phase);
  [profilerDisplayLink observeInteraction];
  if (PeachProfilerActive) PeachProfilerScroll(core, node, phase);
  if (!PeachDiagnosticsEnabled) return;
  append(Kind::NativeScrollPhase, phase, clockMs());
  [recorder observeFramesFor:interactionFrameWindow];
#if !TARGET_OS_SIMULATOR
  if (scrollPresentationProbe && !scrollDragging && !scrollDecelerating) {
    __weak PeachScrollPresentationProbe* ending = scrollPresentationProbe;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      if (ending == scrollPresentationProbe && !scrollDragging && !scrollDecelerating)
        stopScrollPresentationProbe();
    });
  }
#endif
}

#if !TARGET_OS_SIMULATOR
namespace {
struct ScrollPresentationReceipt {
  double submitted;
  double expected;
  std::atomic<double> presented{-1};
};
constexpr size_t presentationReceipts = 16;
// a layer holds three drawables and a presented one stays out for about three refreshes, so one layer misses frames
constexpr size_t presentationLanes = 4;
enum class PresentationGap : uint32_t { Drawable = 1, Receipt, Update };
}

@implementation PeachScrollPresentationProbe {
  CAMetalLayer* _layers[presentationLanes];
  id<MTLCommandQueue> _commandQueue;
  dispatch_queue_t _producer;
  UIUpdateLink* _link;
  os_unfair_lock _readyLock;
  id<CAMetalDrawable> _ready[presentationLanes];
  BOOL _preparationComplete[presentationLanes];
  BOOL _preparing[presentationLanes];
  BOOL _light[presentationLanes];
  size_t _lane;
  BOOL _marked;
  double _modelTime;
  double _measurementEnd;
  size_t _submitted;
  std::vector<double> _presented;
  std::deque<std::shared_ptr<ScrollPresentationReceipt>> _pending;
}

- (instancetype)initWithWindow:(UIWindow*)window {
  if (!(self = [super init])) return nil;
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  _commandQueue = [device newCommandQueue];
  if (!_commandQueue) return nil;
  _producer = dispatch_queue_create("one.scroll-presentation", DISPATCH_QUEUE_SERIAL);
  for (size_t lane = 0; lane < presentationLanes; ++lane) {
    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.name = @"peach.scroll-presentation";
    layer.device = device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.opaque = YES;
    // composited so it is presented, faint so it is not seen
    layer.opacity = 0.02;
    layer.presentsWithTransaction = YES;
    layer.drawableSize = CGSizeMake(6, 6);
    layer.frame = CGRectMake(1 + 3 * CGFloat(lane), CGRectGetHeight(window.bounds) - 24, 2, 2);
    [window.layer addSublayer:layer];
    _layers[lane] = layer;
  }
  _link = [UIUpdateLink updateLinkForView:window];
  __weak PeachScrollPresentationProbe* weakSelf = self;
  [_link addActionToPhase:UIUpdateActionPhase.beforeCATransactionCommit handler:^(
      UIUpdateLink* link, UIUpdateInfo* info) {
    PeachScrollPresentationProbe* probe = weakSelf;
    if (!probe || !probe->_measurementEnd || CACurrentMediaTime() >= probe->_measurementEnd) link.enabled = NO;
    [probe presentInUpdate:info];
  }];
  for (size_t lane = 0; lane < presentationLanes; ++lane) [self prepareDrawable:lane];
  return self;
}

- (void)prepareDrawable:(size_t)lane {
  if (_preparing[lane]) return;
  _preparing[lane] = YES;
  _light[lane] = !_light[lane];
  const BOOL light = _light[lane];
  dispatch_async(_producer, ^{
    @autoreleasepool {
      id<CAMetalDrawable> drawable = [self->_layers[lane] nextDrawable];
      id<MTLCommandBuffer> command = drawable ? [self->_commandQueue commandBuffer] : nil;
      if (command) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = drawable.texture;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(light, light, light, 1);
        id<MTLRenderCommandEncoder> encoder = [command renderCommandEncoderWithDescriptor:pass];
        if (encoder) {
          [encoder endEncoding];
          [command commit];
          // bind only the asynchronous presentation to the UIKit transaction.
          [command waitUntilScheduled];
          if (command.status == MTLCommandBufferStatusError) drawable = nil;
        } else drawable = nil;
      } else drawable = nil;
      os_unfair_lock_lock(&self->_readyLock);
      self->_ready[lane] = drawable;
      self->_preparationComplete[lane] = YES;
      os_unfair_lock_unlock(&self->_readyLock);
    }
  });
}

- (void)drainAt:(double)now stopping:(BOOL)stopping {
  while (!_pending.empty()) {
    const auto& receipt = _pending.front();
    const double time = receipt->presented.load(acquire);
    if (time < 0 && !stopping && now - receipt->submitted < 0.1) break;
    if (_measurementEnd) {
      if (time > 0 && std::isfinite(time)) _presented.push_back(time);
    } else if (time > 0 && std::isfinite(time)) {
      const auto elapsed = uint64_t(std::max(0.0, std::round((time - timeline->start) * 1e6)));
      append(Kind::ScrollPresentationTime, uint32_t(elapsed % 1000), uint32_t(elapsed / 1000));
      // how far past the time UIKit planned for this update the frame reached glass, at the update that made it
      const double late = std::clamp(std::round((time - receipt->expected) * 1e6), -double(signedValueBias - 1), double(signedValueBias - 1));
      append(Kind::ScrollPresentationLateUs, uint32_t(int32_t(late) + int32_t(signedValueBias)), clockMs(receipt->submitted));
    } else append(Kind::ScrollPresentationGap, uint32_t(PresentationGap::Receipt), clockMs(receipt->submitted));
    _pending.pop_front();
  }
}

- (void)markUpdate:(UIUpdateInfo*)update {
  if (_marked && _modelTime != update.modelTime)
    append(Kind::ScrollPresentationGap, uint32_t(PresentationGap::Update), clockMs());
  _modelTime = update.modelTime;
  _marked = YES;
  _link.enabled = YES;
}

- (void)presentInUpdate:(UIUpdateInfo*)info {
  const double now = CACurrentMediaTime();
  if (_measurementEnd ? now >= _measurementEnd : !_marked) return;
  _marked = NO;
  [self drainAt:now stopping:NO];
  if (!_measurementEnd && _modelTime != info.modelTime) {
    append(Kind::ScrollPresentationGap, uint32_t(PresentationGap::Update), clockMs(now));
    return;
  }
  const size_t lane = _lane;
  _lane = (lane + 1) % presentationLanes;
  id<CAMetalDrawable> drawable = nil;
  if (_pending.size() < presentationReceipts && os_unfair_lock_trylock(&_readyLock)) {
    if (_preparationComplete[lane]) {
      drawable = _ready[lane];
      _ready[lane] = nil;
      _preparationComplete[lane] = NO;
      _preparing[lane] = NO;
    }
    os_unfair_lock_unlock(&_readyLock);
  }
  if (drawable) {
    const auto receipt = std::make_shared<ScrollPresentationReceipt>();
    receipt->submitted = now;
    receipt->expected = info.estimatedPresentationTime;
    _pending.push_back(receipt);
    if (_measurementEnd) ++_submitted;
    [drawable addPresentedHandler:^(id<MTLDrawable> displayed) {
      receipt->presented.store(displayed.presentedTime, release);
    }];
    [drawable present];
  } else if (!_measurementEnd) append(Kind::ScrollPresentationGap, uint32_t(PresentationGap::Drawable), clockMs(now));
  [self prepareDrawable:lane];
}

- (void)measureFor:(double)milliseconds complete:(void (^)(NSDictionary*))complete {
  const double startedAtMs = NSDate.date.timeIntervalSince1970 * 1000;
  _measurementEnd = CACurrentMediaTime() + milliseconds / 1000;
  _link.enabled = YES;
  // allow already submitted drawables to reach the display before removing their layers.
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t((milliseconds + 100) * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
    [self stop];
    auto& times = self->_presented;
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    double longest = 0;
    for (size_t i = 1; i < times.size(); ++i) longest = std::max(longest, times[i] - times[i - 1]);
    complete(@{@"startedAtMs": @(startedAtMs), @"submitted": @(self->_submitted), @"frames": @(times.size()),
      @"durationMs": times.size() > 1 ? @((times.back() - times.front()) * 1000) : NSNull.null,
      @"longestIntervalMs": times.size() > 1 ? @(longest * 1000) : NSNull.null});
  });
}

- (void)stop {
  _link.enabled = NO;
  [self drainAt:CACurrentMediaTime() stopping:YES];
  for (CAMetalLayer* layer : _layers) [layer removeFromSuperlayer];
}
@end

static void markScrollPresentation(UIWindow* window, UIUpdateInfo* update) {
  if (!window || !update) {
    append(Kind::ScrollPresentationGap, uint32_t(PresentationGap::Update), clockMs());
    return;
  }
  [scrollPresentationProbeForWindow(window) markUpdate:update];
}
#endif

bool PeachMeasurePresentationMarker(UIWindow* window, double milliseconds, void (^complete)(NSDictionary*)) {
#if !TARGET_OS_SIMULATOR
  if (!PeachProfilerActive || !window || !(milliseconds > 0 && milliseconds <= 1000)) return false;
  PeachScrollPresentationProbe* probe = [[PeachScrollPresentationProbe alloc] initWithWindow:window];
  if (!probe) return false;
  [probe measureFor:milliseconds complete:complete];
  return true;
#else
  return false;
#endif
}

@interface PeachScrollCommitObserver : NSObject
- (void)markUpdate:(UIUpdateInfo*)update inWindow:(UIWindow*)window;
@end

@implementation PeachScrollCommitObserver {
  UIUpdateLink* _link;
  double _scrollModelTime;
  double _updateModelTime;
  double _updateStart;
}

- (void)markUpdate:(UIUpdateInfo*)update inWindow:(UIWindow*)window {
  if (!_link) {
    _link = [UIUpdateLink updateLinkForView:window];
    __weak PeachScrollCommitObserver* weakSelf = self;
    [_link addActionToPhase:UIUpdateActionPhase.beforeEventDispatch handler:^(UIUpdateLink*, UIUpdateInfo* info) {
      PeachScrollCommitObserver* observer = weakSelf;
      if (!observer) return;
      observer->_updateStart = CACurrentMediaTime();
      observer->_updateModelTime = info.modelTime;
    }];
    [_link addActionToPhase:UIUpdateActionPhase.afterCATransactionCommit handler:^(UIUpdateLink* link, UIUpdateInfo* info) {
      const double now = CACurrentMediaTime();
      PeachScrollCommitObserver* observer = weakSelf;
      if (!PeachDiagnosticsEnabled || !observer || observer->_scrollModelTime != info.modelTime) {
        link.enabled = NO;
        return;
      }
      const double slackUs = (info.completionDeadlineTime - now) * 1e6;
      if (info.completionDeadlineTime > 0 && std::isfinite(slackUs)) {
        const double encoded = std::clamp(std::round(slackUs) + signedValueBias, 0.0, double(maxValue));
        append(Kind::ScrollCommitSlack, uint32_t(encoded), clockMs(now));
      }
      if (observer->_updateModelTime == info.modelTime)
        append(Kind::ScrollCommitWorkUs, uint32_t(std::min(std::round((now - observer->_updateStart) * 1e6), double(maxValue))), clockMs(now));
    }];
  }
  _scrollModelTime = update.modelTime;
  if (!_link.enabled) _link.enabled = YES;
}
@end

void PeachDiagnosticScrollStep(UIView* view, double points) {
  if (!PeachDiagnosticsEnabled || points == 0) return;
  const double tenths = std::clamp(std::round(points * 10), -double(signedValueBias - 1), double(signedValueBias - 1));
  append(Kind::ScrollStep, uint32_t(int32_t(tenths) + int32_t(signedValueBias)), clockMs());
  UIWindow* window = view.window;
  UIUpdateInfo* update = [UIUpdateInfo currentUpdateInfoForView:view];
#if !TARGET_OS_SIMULATOR
  if (scrollDragging || scrollDecelerating)
    markScrollPresentation(window, update);
#endif
  if (!window || !update) return;
  // main-thread fast path avoids libobjc's global AssociationsManager lock at 120 Hz.
  static __weak UIWindow* cachedWindow = nil;
  static PeachScrollCommitObserver* cachedObserver = nil;
  static NSMapTable<UIWindow*, PeachScrollCommitObserver*>* extraObservers = nil;
  PeachScrollCommitObserver* observer = nil;
  if (cachedWindow == window && cachedObserver) {
    observer = cachedObserver;
  } else if (!cachedWindow) {
    observer = [PeachScrollCommitObserver new];
    cachedWindow = window;
    cachedObserver = observer;
  } else {
    if (!extraObservers) extraObservers = [NSMapTable weakToStrongObjectsMapTable];
    observer = [extraObservers objectForKey:window];
    if (!observer) {
      observer = [PeachScrollCommitObserver new];
      [extraObservers setObject:observer forKey:window];
    }
  }
  [observer markUpdate:update inWindow:window];
}

void PeachDiagnosticTouch(PeachDiagnosticTouchPhase phase, double timestamp) {
  noteInput(false);
  touching = phase == PeachDiagnosticTouchPhase::Down || phase == PeachDiagnosticTouchPhase::FirstMove;
  syncWork(lastInputAt);
  [profilerDisplayLink observeInteraction];
  if (!PeachDiagnosticsEnabled) return;
  const double now = lastInputAt;
  const uint32_t delivered = clockMs(now);
  const double lag = std::max(0.0, now - timestamp);
  append(Kind::TouchPhase, uint32_t(phase), delivered);
  append(Kind::TouchDelivery, uint32_t(std::min(lag * 1e6, double(maxValue))), delivered);
  if (phase == PeachDiagnosticTouchPhase::Down || phase == PeachDiagnosticTouchPhase::FirstMove)
    [recorder observeFramesFor:interactionFrameWindow];
}

void PeachDiagnosticRoute(PeachDiagnosticKind kind, NSString* name) {
  if (PeachProfilerActive) {
    if (kind != Kind::Route || (name.length && strcmp(name.UTF8String ?: "", PeachDiagnosticsCurrentRouteName()) != 0))
      [profilerDisplayLink observeInteraction];
    PeachProfilerRoute(kind, name);
  }
  if (kind == Kind::Route && name.length) {
    if (const char* text = name.UTF8String)
      strlcpy(devCurrentRoute, text, sizeof(devCurrentRoute));
  }
  if (kind == Kind::TransitionIn || kind == Kind::TransitionInEnd) enteringRoute = kind == Kind::TransitionIn;
  if (kind == Kind::TransitionOut || kind == Kind::TransitionOutEnd) leavingRoute = kind == Kind::TransitionOut;
  if (PeachWorkTrackingEnabled) syncWork(CACurrentMediaTime());
  if (!PeachDiagnosticsEnabled || !name.length || name.length >= sizeof(timeline->routes[0])) return;
  const char* text = name.UTF8String;
  if (!text || strlen(text) >= sizeof(timeline->routes[0])) return;
  uint32_t count = timeline->routeCount.load(relaxed);
  uint32_t i = 0;
  for (; i < count; ++i)
    if (strcmp(timeline->routes[i], text) == 0) break;
  if (i == count) {
    if (i == std::size(timeline->routes)) return;
    strlcpy(timeline->routes[i], text, sizeof(timeline->routes[i]));
    timeline->routeCount.store(count + 1, release);
  }
  if (kind == Kind::Route) {
    if (timeline->currentRoute.load(relaxed) == i + 1) return;
    timeline->currentRoute.store(i + 1, relaxed);
  }
  const uint32_t now = clockMs();
  append(kind, i + 1, now);
  if (kind == Kind::TransitionIn || kind == Kind::TransitionOut) {
    [recorder observeFramesFor:interactionFrameWindow];
  } else if (kind == Kind::TransitionInEnd || kind == Kind::TransitionOutEnd) {
    [recorder observeFramesFor:navigationTail];
    navigationFinishedAt.store(now, release);
  }
}

void PeachDiagnosticFrame(double timestamp, double interval, double previous, double previousInterval) {
  if (PeachDiagnosticsEnabled && !observingFrames) recordFrame(timestamp, interval, previous, previousInterval);
}

namespace {
void recordFrame(double timestamp, double interval, double previous, double previousInterval) {
  if (timestamp <= previous) return;
  const uint32_t now = clockMs();
  const bool cadenceChanged = std::abs(interval - previousInterval) > 0.002;
  if (interval > 0 && cadenceChanged)
    append(Kind::DisplayInterval, uint32_t(std::min(interval * 1e6, double(maxValue))), now);
  if (previous <= 0 || previous < lifecycleChangedAt.load(relaxed)) return;
  const double seconds = timestamp - previous;
  append(Kind::Frame, uint32_t(std::min(seconds * 1e6, double(maxValue))), now);
  if (interval <= 0 || cadenceChanged || seconds < 1.5 * interval) return;
  const uint32_t dropped = uint32_t(std::min(std::round(seconds / interval) - 1, double(maxValue)));
  append(Kind::DroppedFrames, dropped, now);
  static uint32_t burstAt = 0;
  static uint32_t earliestReport = 0;
  static uint32_t burstMisses = 0;
  if (now - burstAt >= 2000) { burstAt = now; burstMisses = 0; }
  burstMisses += dropped;
  if (burstMisses >= 4 && now >= earliestReport && foreground.load(relaxed)) {
    earliestReport = now + windowMs;
    pendingHitch.store(now, relaxed);
  }
}
}

bool PeachMarkDiagnosticMoment() {
  if (!PeachDiagnosticsEnabled) return false;
  [recorder capture:@"manual" at:clockMs() hangMs:0];
  return true;
}

void PeachSetDiagnosticMetadata(NSDictionary* metadata) {
  [recorder setMetadata:metadata];
}

void PeachSetDiagnosticsDestination(NSString* url, NSDictionary<NSString*, NSString*>* headers) {
  [recorder setDestination:url headers:headers];
}

void PeachDevStallPushPhase(PeachStallPhase phase) {
  if (!(PeachDevStallEnabled || PeachProfilerActive) || !pthread_main_np()) return;
  const double now = CACurrentMediaTime();
  flushActivePhase(now);
  if (phaseDepth < kStallStackLimit) {
    phaseStack[phaseDepth] = phase;
    phaseStartStack[phaseDepth] = now;
    ++phaseDepth;
    activePhaseStart = now;
  }
}

void PeachDevStallPopPhase(PeachStallPhase phase) {
  if (!(PeachDevStallEnabled || PeachProfilerActive) || !pthread_main_np() || phaseDepth == 0) return;
  const double now = CACurrentMediaTime();
  flushActivePhase(now);
  for (size_t i = phaseDepth; i > 0; --i) {
    if (phaseStack[i - 1] == phase) {
      if (PeachProfilerActive) {
        const double started = phaseStartStack[i - 1];
        if (started > 0 && now > started) PeachProfilerRecordSpan(phase, started, now - started);
      }
      for (size_t j = i; j < phaseDepth; ++j) {
        phaseStack[j - 1] = phaseStack[j];
        phaseStartStack[j - 1] = phaseStartStack[j];
      }
      --phaseDepth;
      break;
    }
  }
  activePhaseStart = phaseDepth ? now : 0;
}

bool PeachDevStallGetStats(PeachDevStallStats* out) {
  if (!PeachDevStallEnabled || !out) return false;
  *out = devStallStats;
  return true;
}

void PeachDevStallResetStats() {
  if (!PeachDevStallEnabled) return;
  devStallStats = {};
  resetTurnPhases();
}

void PeachDiagnosticSpan::enterStallPhase() {
  stallPhase_ = stallPhaseForKind(kind_);
  if (stallPhase_ < kStallPhaseCount) PeachDevStallPushPhase(static_cast<PeachStallPhase>(stallPhase_));
}

void PeachDiagnosticSpan::finishDiagnostic() {
  const double now = CACurrentMediaTime();
  const double elapsed = now - start_;
  if (kind_ == Kind::Mount && PeachWorkTrackingEnabled)
    PeachDiagnosticWork(PeachWorkKind::Mount, now, elapsed, driver_, node_, property_);
  if (PeachDiagnosticsEnabled && elapsed >= minimum_) {
    const auto at = clockMs(now);
    if (mountBatch_) append(Kind::MountBatch, mountBatch_, at);
    append(kind_, uint32_t(std::min(elapsed * 1e6, double(maxValue))), at);
  }
}
