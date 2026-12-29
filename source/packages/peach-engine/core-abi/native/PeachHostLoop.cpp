#include "PeachHostLoop.h"
#include "../../native/animation/animation_clock.h"
#include "../../native/animation/motion_clock.h"
#if !PEACH_HOST_NO_JS
#include "embed.h"
#include "PeachBunScheduler.h"
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_OSX
#include <CoreFoundation/CoreFoundation.h>
#endif
#endif
#endif

#include <algorithm>
#include <atomic>
#include <bit>
#include <dlfcn.h>
#include <iterator>
#include <map>
#include <type_traits>
#include <mutex>
#include <utility>
#include <vector>

namespace peach::host {

namespace {
struct LoopStats {
  uint64_t frames = 0;
  uint64_t dueAppEvents = 0;
  uint64_t dueFrameCallbacks = 0;
  uint64_t dueRequests = 0;
  // the frame body's static names
  std::vector<std::pair<const char*, uint64_t>> dueBy;
};

struct Timer {
  JSObjectRef callback = nullptr;
  std::vector<JSValueRef> args;
  double dueMs = 0;
  double intervalMs = -1;
};

struct IdleCallback {
  JSObjectRef callback;
  double timeoutMs;
};

struct IdleDeadline {
  double (*nowMs)();
  double timeMs;
};
}  // namespace

class Loop {
 public:
  JSGlobalContextRef context = nullptr;
  LoopHost host;
  FrameClock clock;
  double timeOriginMs = 0;
  std::atomic<uint32_t> reasons{0};
  std::atomic<uint64_t> requests[10]{};
  // frame requests by the calling function's address, named when serialized
  std::mutex requestersMutex;
  std::map<const void*, uint64_t> requesters;
  LoopStats stats;
  std::mutex frameScheduleMutex;
  double frameDelay = NAN;
  std::map<uint32_t, JSObjectRef> callbacks;
  uint32_t nextCallback = 0;
  std::map<uint32_t, IdleCallback> idleCallbacks;
  uint32_t nextIdleCallback = 0;
  uint32_t idleReadyThrough = 0;
  double idleDeadlineMs = 0;
  bool appEvents = false;
  // react's turn in the frame under way is still to come
  bool takesUpdates = false;
  bool runtimeTurnDeferred = false;
  AppPhase appPhase = AppPhase::Idle;

  JSStringRef tickName = nullptr;
  bool fixed = false;
  // javascript's clock and timers follow the host's display clock (loopUseHostClock)
  bool hostClock = false;
  double fixedNowMs = 0;
  double fixedStartMs = 0;
  double lastDisplayMs = NAN;
  // NaN while a frame is under way
  double lastFrameEndMs = NAN;
  bool turnDue = false;
  // the frame under way shows a scroll
  bool scrolled = false;
  bool framing = false;
  // the display link's own refresh period when the host reports one
  double displayIntervalMs = NAN;
  peach::animation::MotionClock motion;
#if !PEACH_HOST_NO_JS
  std::shared_ptr<BunScheduler> scheduler;
#endif
  std::map<uint32_t, Timer> timers;
  uint32_t nextTimer = 0;
#if TARGET_OS_OSX && !PEACH_HOST_NO_JS
  CFRunLoopRef runtimeRunLoop = nullptr;
  CFRunLoopSourceRef runtimeSource = nullptr;
  CFRunLoopTimerRef runtimeTimer = nullptr;
#endif

  void arm(double delayMs = 0) {
    const std::lock_guard lock(frameScheduleMutex);
    // a positive delay arms a new one-shot timer even when the interval repeats.
    if ((delayMs == 0 && frameDelay == 0) || (std::isnan(frameDelay) && std::isnan(delayMs))) return;
    frameDelay = delayMs;
    if (host.armFrame) host.armFrame(host.user, delayMs);
  }
};

namespace {
#if PEACH_HOST_NO_JS
// a host built without a javascript runtime passes a null context and links no
// javascript engine: the loop drives only its turn hook and frame body
void attach(Loop*) {}
void detach(Loop*) {}
void clearFrameCallbacks(Loop*) {}
void runtimeTurn(Loop*) {}
double nextRuntimeDelay(Loop*) { return INFINITY; }
double nextTimer(Loop*) { return INFINITY; }
void armIdleCallbacks(Loop*, uint32_t, double) {}
void installClock(Loop*) {}
void advance(Loop*, double) {}
void appTurn(Loop*, double, bool) {}
bool rendering(Loop*) { return false; }
void resumeRender(Loop*) {}
#else
// the fixed clock.s Date.now at its start
constexpr double kFixedEpochMs = 1768210860000.0;  // 2026-01-12T09:41:00Z

void runtimeTurn(Loop* loop);

#if TARGET_OS_OSX
// bun has one wake callback per embedded runtime. keep the source alive until
// any concurrent signal is done and never give bun a pointer to a destroyed loop.
std::mutex runtimeWakeMutex;
Loop* runtimeWakeOwner = nullptr;

void signalRuntime(void*) {
  const std::lock_guard lock(runtimeWakeMutex);
  if (!runtimeWakeOwner) return;
  CFRunLoopSourceSignal(runtimeWakeOwner->runtimeSource);
  CFRunLoopWakeUp(runtimeWakeOwner->runtimeRunLoop);
}

void cancelRuntimeTimer(Loop* loop) {
  if (CFRunLoopTimerRef timer = std::exchange(loop->runtimeTimer, nullptr)) {
    CFRunLoopTimerInvalidate(timer);
    CFRelease(timer);
  }
}

void runRuntimeWake(void* user) {
  auto* loop = static_cast<Loop*>(user);
  runtimeTurn(loop);
  if (loop->host.afterRuntimeWake) loop->host.afterRuntimeWake(loop->host.user);
}

void scheduleRuntime(Loop* loop, double delayMs) {
  if (!std::isfinite(delayMs)) {
    cancelRuntimeTimer(loop);
    return;
  }

  const CFAbsoluteTime due = CFAbsoluteTimeGetCurrent() + std::max(0.0, delayMs) / 1000;
  if (loop->runtimeTimer) {
    CFRunLoopTimerSetNextFireDate(loop->runtimeTimer, due);
    return;
  }

  CFRunLoopTimerContext context{};
  context.info = loop;
  loop->runtimeTimer = CFRunLoopTimerCreate(kCFAllocatorDefault, due, 0, 0, 0,
      [](CFRunLoopTimerRef, void* user) {
        cancelRuntimeTimer(static_cast<Loop*>(user));
        runRuntimeWake(user);
      }, &context);
  CFRunLoopAddTimer(loop->runtimeRunLoop, loop->runtimeTimer, kCFRunLoopCommonModes);
}

void attachRuntimeWake(Loop* loop) {
  loop->runtimeRunLoop = CFRunLoopGetCurrent();
  CFRunLoopSourceContext context{};
  context.info = loop;
  context.perform = runRuntimeWake;
  loop->runtimeSource = CFRunLoopSourceCreate(kCFAllocatorDefault, 0, &context);
  CFRunLoopAddSource(loop->runtimeRunLoop, loop->runtimeSource, kCFRunLoopCommonModes);
  {
    const std::lock_guard lock(runtimeWakeMutex);
    runtimeWakeOwner = loop;
  }
  bun_embed_set_wakeup(signalRuntime, nullptr);
}

void detachRuntimeWake(Loop* loop) {
  bun_embed_set_wakeup(nullptr, nullptr);
  {
    const std::lock_guard lock(runtimeWakeMutex);
    runtimeWakeOwner = nullptr;
  }
  cancelRuntimeTimer(loop);
  CFRunLoopSourceInvalidate(loop->runtimeSource);
  CFRelease(loop->runtimeSource);
}
#else
void scheduleRuntime(Loop* loop, double delayMs) {
  if (loop->host.scheduleRuntime) loop->host.scheduleRuntime(loop->host.user, delayMs);
}
#endif

double jsNow(Loop* loop) {
  if (loop->hostClock)
    loop->fixedNowMs = std::max(loop->fixedNowMs, loop->host.displayNowMs() - loop->timeOriginMs);
  return loop->fixedNowMs;
}

double nextTimer(Loop* loop) {
  double next = INFINITY;
  for (const auto& [id, timer] : loop->timers) next = std::min(next, timer.dueMs);
  return next;
}

void advance(Loop* loop, double timeMs);

double nextRuntimeDelay(Loop* loop) {
  if (loop->scheduler && loop->scheduler->hasReady()) return 0;
  double delay = bun_embed_next_timeout();
  if (loop->hostClock) delay = std::min(delay, std::max(0.0, nextTimer(loop) - jsNow(loop)));
  if (loop->idleCallbacks.empty()) return delay;
  if (loop->idleCallbacks.begin()->first <= loop->idleReadyThrough) return 0;
  double deadline = INFINITY;
  for (const auto& [id, idle] : loop->idleCallbacks) deadline = std::min(deadline, idle.timeoutMs);
  return std::min(delay, std::max(0.0, deadline - loop->host.displayNowMs()));
}

void runIdleCallbacks(Loop* loop);

void runtimeTurn(Loop* loop) {
  if (loop->appPhase != AppPhase::Idle) {
    loop->runtimeTurnDeferred = true;
    return;
  }
  loop->runtimeTurnDeferred = false;
  loop->appPhase = AppPhase::Runtime;
  if (!loop->idleCallbacks.empty()) runIdleCallbacks(loop);
  if (loop->hostClock) advance(loop, jsNow(loop));
  bun_embed_tick();
  const bool inFrame = std::exchange(loop->takesUpdates, false);
  // a promise that react's work settles goes on right after it, before anything is drawn, as in a browser
  if (loop->scheduler && loop->scheduler->drainReady(inFrame)) bun_embed_tick();
  loop->appPhase = AppPhase::Idle;
  const bool deferred = std::exchange(loop->runtimeTurnDeferred, false);
  scheduleRuntime(loop, deferred ? 0 : nextRuntimeDelay(loop));
}

void armIdleCallbacks(Loop* loop, uint32_t through, double deadline) {
  if (loop->idleCallbacks.empty() || loop->idleCallbacks.begin()->first > through) return;
  loop->idleReadyThrough = through;
  loop->idleDeadlineMs = deadline;
  scheduleRuntime(loop, 0);
}

void call(Loop* loop, JSObjectRef function, size_t count, const JSValueRef* args) {
  JSValueRef exception = nullptr;
  JSObjectCallAsFunction(loop->context, function, nullptr, count, args, &exception);
  if (exception && loop->host.report) loop->host.report(loop->host.user, exception);
}

void releaseTimer(Loop* loop, Timer& timer) {
  JSValueUnprotect(loop->context, timer.callback);
  for (JSValueRef arg : timer.args) JSValueUnprotect(loop->context, arg);
}

Loop* self(JSObjectRef function) { return static_cast<Loop*>(JSObjectGetPrivate(function)); }

JSObjectRef functionArg(JSContextRef context, size_t count, const JSValueRef args[]) {
  if (!count || !JSValueIsObject(context, args[0])) return nullptr;
  JSObjectRef object = JSValueToObject(context, args[0], nullptr);
  return object && JSObjectIsFunction(context, object) ? object : nullptr;
}

uint32_t idArg(JSContextRef context, size_t count, const JSValueRef args[]) {
  if (!count || !JSValueIsNumber(context, args[0])) return 0;
  const double id = JSValueToNumber(context, args[0], nullptr);
  return id >= 1 && id <= UINT32_MAX && std::trunc(id) == id ? uint32_t(id) : 0;
}

JSObjectRef property(JSContextRef context, JSObjectRef object, const char* name) {
  JSStringRef key = JSStringCreateWithUTF8CString(name);
  JSValueRef value = JSObjectGetProperty(context, object, key, nullptr);
  JSStringRelease(key);
  return JSValueIsObject(context, value) ? JSValueToObject(context, value, nullptr) : nullptr;
}

JSObjectRef makeFunction(JSGlobalContextRef context, JSClassRef klass, void* data) {
  JSObjectRef function = JSObjectMake(context, klass, data);
  // a callable host object has no Function.prototype, so bind, call and apply need it
  if (JSObjectRef constructor = property(context, JSContextGetGlobalObject(context), "Function"))
    if (JSObjectRef prototype = property(context, constructor, "prototype"))
      JSObjectSetPrototype(context, function, prototype);
  return function;
}

void install(JSGlobalContextRef context, JSObjectRef target, const char* name, Loop* loop,
             JSObjectCallAsFunctionCallback callback) {
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.callAsFunction = callback;
  JSClassRef klass = JSClassCreate(&definition);
  JSObjectRef function = makeFunction(context, klass, loop);
  JSClassRelease(klass);
  JSStringRef key = JSStringCreateWithUTF8CString(name);
  JSObjectSetProperty(context, target, key, function, kJSPropertyAttributeNone, nullptr);
  JSStringRelease(key);
}


JSValueRef requestAnimationFrame(JSContextRef context, JSObjectRef function, JSObjectRef,
                                 size_t count, const JSValueRef args[], JSValueRef* exception) {
  Loop* loop = self(function);
  JSObjectRef callback = functionArg(context, count, args);
  if (!loop || !callback) {
    JSStringRef message =
        JSStringCreateWithUTF8CString("requestAnimationFrame needs a function");
    *exception = JSValueMakeString(context, message);
    JSStringRelease(message);
    return JSValueMakeUndefined(context);
  }
  JSValueProtect(context, callback);
  const uint32_t id = ++loop->nextCallback;
  loop->callbacks.emplace(id, callback);
  loopRequestFrame(loop, kFrameAppCallback);
  return JSValueMakeNumber(context, id);
}

JSValueRef cancelAnimationFrame(JSContextRef context, JSObjectRef function, JSObjectRef,
                                size_t count, const JSValueRef args[], JSValueRef*) {
  Loop* loop = self(function);
  const auto found = loop ? loop->callbacks.find(idArg(context, count, args))
                          : decltype(loop->callbacks)::iterator{};
  if (loop && found != loop->callbacks.end()) {
    JSValueUnprotect(context, found->second);
    loop->callbacks.erase(found);
  }
  return JSValueMakeUndefined(context);
}

JSValueRef frameTakesUpdates(JSContextRef context, JSObjectRef function, JSObjectRef, size_t, const JSValueRef[],
                             JSValueRef*) {
  return JSValueMakeBoolean(context, self(function)->takesUpdates);
}

#if TARGET_OS_IOS
JSValueRef requestIdleCallback(JSContextRef context, JSObjectRef function, JSObjectRef,
                               size_t count, const JSValueRef args[], JSValueRef* exception) {
  Loop* loop = self(function);
  JSObjectRef callback = functionArg(context, count, args);
  if (!callback) {
    JSStringRef message = JSStringCreateWithUTF8CString("requestIdleCallback needs a function");
    *exception = JSValueMakeString(context, message);
    JSStringRelease(message);
    return JSValueMakeUndefined(context);
  }
  double timeoutMs = INFINITY;
  if (count > 1 && JSValueIsObject(context, args[1])) {
    JSStringRef key = JSStringCreateWithUTF8CString("timeout");
    JSValueRef value = JSObjectGetProperty(context, JSValueToObject(context, args[1], nullptr),
                                          key, exception);
    JSStringRelease(key);
    if (*exception) return JSValueMakeUndefined(context);
    const double delay = JSValueToNumber(context, value, exception);
    if (*exception) return JSValueMakeUndefined(context);
    if (std::isfinite(delay) && delay > 0) timeoutMs = loop->host.displayNowMs() + delay;
  }
  const auto id = ++loop->nextIdleCallback;
  JSValueProtect(context, callback);
  loop->idleCallbacks.emplace(id, IdleCallback{callback, timeoutMs});
  loopRequestFrame(loop, kFrameAppCallback);
  if (std::isfinite(timeoutMs)) scheduleRuntime(loop, nextRuntimeDelay(loop));
  return JSValueMakeNumber(context, id);
}

JSValueRef cancelIdleCallback(JSContextRef context, JSObjectRef function, JSObjectRef,
                              size_t count, const JSValueRef args[], JSValueRef*) {
  Loop* loop = self(function);
  const auto canceled = loop->idleCallbacks.extract(idArg(context, count, args));
  if (!canceled.empty()) JSValueUnprotect(context, canceled.mapped().callback);
  return JSValueMakeUndefined(context);
}
#endif

// the longest idle period a browser grants while no frame is pending
constexpr double kIdlePeriodMs = 50;

void runIdleCallbacks(Loop* loop) {
  static const JSClassRef remainingClass = [] {
    JSClassDefinition definition = kJSClassDefinitionEmpty;
    definition.finalize = [](JSObjectRef function) {
      delete static_cast<IdleDeadline*>(JSObjectGetPrivate(function));
    };
    definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef,
                                    size_t, const JSValueRef[], JSValueRef*) -> JSValueRef {
      const auto& deadline = *static_cast<IdleDeadline*>(JSObjectGetPrivate(function));
      return JSValueMakeNumber(context, std::max(0.0, deadline.timeMs - deadline.nowMs()));
    };
    return JSClassCreate(&definition);
  }();
  const auto readyThrough = std::exchange(loop->idleReadyThrough, 0);
  const auto maxId = loop->idleCallbacks.rbegin()->first;
  JSGlobalContextRef context = loop->context;
  bool needsFrame = false;
  for (auto next = loop->idleCallbacks.begin();
       next != loop->idleCallbacks.end() && next->first <= maxId;) {
    const uint32_t id = next->first;
    const double now = loop->host.displayNowMs();
    const bool didTimeout = next->second.timeoutMs <= now;
    if (!didTimeout && (id > readyThrough || now >= loop->idleDeadlineMs)) {
      needsFrame |= id <= readyThrough;
      ++next;
      continue;
    }
    const auto callback = loop->idleCallbacks.extract(next).mapped().callback;
    const auto remaining = makeFunction(context, remainingClass, new IdleDeadline{
        loop->host.displayNowMs, didTimeout ? 0 : loop->idleDeadlineMs});
    const auto deadline = JSObjectMake(context, nullptr, nullptr);
    const auto set = [&](const char* name, JSValueRef value) {
      const auto key = JSStringCreateWithUTF8CString(name);
      JSObjectSetProperty(context, deadline, key, value, kJSPropertyAttributeNone, nullptr);
      JSStringRelease(key);
    };
    set("didTimeout", JSValueMakeBoolean(context, didTimeout));
    set("timeRemaining", remaining);
    JSValueRef argument = deadline;
    call(loop, callback, 1, &argument);
    JSValueUnprotect(context, callback);
    next = loop->idleCallbacks.upper_bound(id);
  }
  // a turn that ran after its idle period ended gets a fresh period when no frame is due, as
  // browsers do; requesting a frame instead keeps an idle screen drawing every refresh.
  if (needsFrame && !loopAnimating(loop))
    armIdleCallbacks(loop, readyThrough, loop->host.displayNowMs() + kIdlePeriodMs);
}

JSValueRef fixedNow(JSContextRef context, JSObjectRef function, JSObjectRef, size_t,
                    const JSValueRef[], JSValueRef*) {
  Loop* loop = self(function);
  return JSValueMakeNumber(context, loop ? jsNow(loop) : 0);
}

JSValueRef fixedDateNow(JSContextRef context, JSObjectRef function, JSObjectRef, size_t,
                        const JSValueRef[], JSValueRef*) {
  Loop* loop = self(function);
  if (!loop) return JSValueMakeNumber(context, 0);
  return JSValueMakeNumber(context, std::floor(loop->hostClock
      ? loop->host.dateNowMs()
      : kFixedEpochMs + loop->fixedNowMs - loop->fixedStartMs));
}

JSValueRef addTimer(JSContextRef context, JSObjectRef function, size_t count,
                    const JSValueRef args[], bool repeats) {
  Loop* loop = self(function);
  JSObjectRef callback = functionArg(context, count, args);
  if (!loop || !callback) return JSValueMakeNumber(context, 0);
  double delay = count > 1 && JSValueIsNumber(context, args[1])
                     ? JSValueToNumber(context, args[1], nullptr)
                     : 0;
  if (!std::isfinite(delay) || delay < 0) delay = 0;
  if (repeats) delay = std::max(1.0, delay);
  Timer timer{callback, {}, jsNow(loop) + delay, repeats ? delay : -1};
  JSValueProtect(context, callback);
  for (size_t index = 2; index < count; ++index) {
    JSValueProtect(context, args[index]);
    timer.args.push_back(args[index]);
  }
  const uint32_t id = ++loop->nextTimer;
  loop->timers.emplace(id, std::move(timer));
  // a running app turn reschedules the runtime as it ends
  if (loop->hostClock && loop->appPhase == AppPhase::Idle) scheduleRuntime(loop, nextRuntimeDelay(loop));
  return JSValueMakeNumber(context, id);
}

JSValueRef setTimeout(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
                      const JSValueRef args[], JSValueRef*) {
  return addTimer(context, function, count, args, false);
}

JSValueRef setInterval(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
                       const JSValueRef args[], JSValueRef*) {
  return addTimer(context, function, count, args, true);
}

JSValueRef clearTimer(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
                      const JSValueRef args[], JSValueRef*) {
  Loop* loop = self(function);
  if (!loop) return JSValueMakeUndefined(context);
  const auto found = loop->timers.find(idArg(context, count, args));
  if (found != loop->timers.end()) {
    releaseTimer(loop, found->second);
    loop->timers.erase(found);
  }
  return JSValueMakeUndefined(context);
}

void attach(Loop* loop) {
  JSGlobalContextRef context = loop->context;
  JSGlobalContextRetain(context);
  if (!loop->host.frameworkTurn)
    loop->tickName = JSStringCreateWithUTF8CString("peachTick");
  JSObjectRef global = JSContextGetGlobalObject(context);
  install(context, global, "requestAnimationFrame", loop, requestAnimationFrame);
  install(context, global, "cancelAnimationFrame", loop, cancelAnimationFrame);
  install(context, global, "__peachFrameTakesUpdates", loop, frameTakesUpdates);
#if TARGET_OS_IOS
  install(context, global, "requestIdleCallback", loop, requestIdleCallback);
  install(context, global, "cancelIdleCallback", loop, cancelIdleCallback);
#endif
  loop->scheduler = std::make_shared<BunScheduler>(
      context, BunScheduler::Host{loop,
        [](void* user) {
          auto* owner = static_cast<Loop*>(user);
          return owner->fixed || owner->hostClock ? jsNow(owner) : owner->host.displayNowMs() - owner->timeOriginMs;
        },
        [](void* user) {
          auto* owner = static_cast<Loop*>(user);
          if (owner->appPhase == AppPhase::Idle) scheduleRuntime(owner, 0);
        }}, loop->host.schedulerSliceMs, loop->host.schedulerFrameClock);
  loop->scheduler->install();
#if TARGET_OS_OSX
  attachRuntimeWake(loop);
#elif defined(__APPLE__)
  bun_embed_set_wakeup([](void* user) { scheduleRuntime(static_cast<Loop*>(user), 0); }, loop);
#endif
}

void clearFrameCallbacks(Loop* loop) {
  for (const auto& [id, callback] : loop->callbacks) JSValueUnprotect(loop->context, callback);
  loop->callbacks.clear();
}

void detach(Loop* loop) {
  loop->scheduler->dispose();
#if TARGET_OS_OSX
  detachRuntimeWake(loop);
#elif defined(__APPLE__)
  bun_embed_set_wakeup(nullptr, nullptr);
#endif
  clearFrameCallbacks(loop);
  for (const auto& [id, idle] : loop->idleCallbacks) JSValueUnprotect(loop->context, idle.callback);
  for (auto& [id, timer] : loop->timers) releaseTimer(loop, timer);
  if (loop->tickName) JSStringRelease(loop->tickName);
  JSGlobalContextRelease(loop->context);
}

void installClock(Loop* loop) {
  JSGlobalContextRef context = loop->context;
  JSObjectRef global = JSContextGetGlobalObject(context);
  if (JSObjectRef performance = property(context, global, "performance"))
    install(context, performance, "now", loop, fixedNow);
  if (JSObjectRef date = property(context, global, "Date"))
    install(context, date, "now", loop, fixedDateNow);
  install(context, global, "setTimeout", loop, setTimeout);
  install(context, global, "setInterval", loop, setInterval);
  install(context, global, "clearTimeout", loop, clearTimer);
  install(context, global, "clearInterval", loop, clearTimer);
  loop->scheduler->useLoopTimers(loop->fixed);
}

void advance(Loop* loop, double timeMs) {
  // each due timer at its own time, oldest first; microtasks drain after each
  const auto previous = std::exchange(loop->appPhase, AppPhase::Runtime);
  for (;;) {
    auto due = loop->timers.end();
    for (auto entry = loop->timers.begin(); entry != loop->timers.end(); ++entry)
      if (entry->second.dueMs <= timeMs && (due == loop->timers.end() || entry->second.dueMs < due->second.dueMs))
        due = entry;
    if (due == loop->timers.end()) break;
    loop->fixedNowMs = std::max(loop->fixedNowMs, due->second.dueMs);
    Timer timer = due->second;
    if (timer.intervalMs >= 0) {
      due->second.dueMs += timer.intervalMs;
      JSValueProtect(loop->context, timer.callback);
      for (JSValueRef arg : timer.args) JSValueProtect(loop->context, arg);
    } else {
      loop->timers.erase(due);
    }
    call(loop, timer.callback, timer.args.size(), timer.args.data());
    releaseTimer(loop, timer);
    bun_embed_tick();
  }
  loop->appPhase = previous;
}

// steps 1 to 3 after the host's deliveries: the app's frame callbacks at T,
// the framework's frame turn when the app has work, then the runtime turn
void appTurn(Loop* loop, double timeMs, bool delivered) {
  JSGlobalContextRef context = loop->context;
  // on a fixed clock react's turns are timers, so no frame holds one
  loop->takesUpdates = !loop->fixed;
  // flush timers already due before this frame so timer-driven updates enter this frame's rAF,
  // matching fixed-clock loopAdvance() and browser frame ordering.
  if (!loop->fixed && bun_embed_next_timeout() <= 0) {
    loop->appPhase = AppPhase::Runtime;
    bun_embed_tick();
    loop->appPhase = AppPhase::Idle;
  }
  bool turn = std::exchange(loop->appEvents, false) || delivered;
  if (!loop->callbacks.empty()) {
    turn = true;
    loop->appPhase = AppPhase::FrameCallbacks;
    const uint32_t lastReady = loop->callbacks.rbegin()->first;
    const JSValueRef time = JSValueMakeNumber(context, timeMs - loop->timeOriginMs);
    while (!loop->callbacks.empty() && loop->callbacks.begin()->first <= lastReady) {
      const auto callback = loop->callbacks.extract(loop->callbacks.begin()).mapped();
      call(loop, callback, 1, &time);
      JSValueUnprotect(context, callback);
    }
    loop->appPhase = AppPhase::Idle;
  }
  if (turn) loop->appPhase = AppPhase::Framework;
  if (turn && loop->host.frameworkTurn) {
    loop->host.frameworkTurn(loop->host.user, timeMs);
  } else if (turn) {
    JSValueRef tick =
        JSObjectGetProperty(context, JSContextGetGlobalObject(context), loop->tickName, nullptr);
    if (JSValueIsObject(context, tick)) {
      const JSValueRef time = JSValueMakeNumber(context, timeMs - loop->timeOriginMs);
      call(loop, JSValueToObject(context, tick, nullptr), 1, &time);
    }
  }
  loop->appPhase = AppPhase::Idle;
  runtimeTurn(loop);
}

bool rendering(Loop* loop) { return loop->scheduler && loop->scheduler->continues(); }
void resumeRender(Loop* loop) {
  if (loop->scheduler) loop->scheduler->resume();
}
#endif
}  // namespace

Loop* loopCreate(JSGlobalContextRef context, const LoopHost& host, FrameClock clock) {
  auto* loop = new Loop();
  loop->context = context;
  loop->host = host;
  loop->clock = clock;
  if (context) {
    attach(loop);
    if (host.displayNowMs) loop->timeOriginMs = timeOrigin(context, host.displayNowMs());
  }
  return loop;
}

double loopTimeOriginMs(Loop* loop) { return loop->timeOriginMs; }

double timeOrigin(JSGlobalContextRef context, double displayNowMs) {
#if PEACH_HOST_NO_JS
  (void)context;
  (void)displayNowMs;
  return 0;
#else
  JSObjectRef performance = property(context, JSContextGetGlobalObject(context), "performance");
  JSObjectRef now = performance ? property(context, performance, "now") : nullptr;
  JSValueRef elapsed = now ? JSObjectCallAsFunction(context, now, performance, 0, nullptr, nullptr) : nullptr;
  return elapsed ? displayNowMs - JSValueToNumber(context, elapsed, nullptr) : 0;
#endif
}

void loopDestroy(Loop* loop) {
  if (!loop) return;
  if (loop->context) detach(loop);
  delete loop;
}

void loopClearFrameCallbacks(Loop* loop) {
  if (loop->context) clearFrameCallbacks(loop);
}

bool loopHasFrameCallbacks(Loop* loop) { return !loop->callbacks.empty(); }
AppPhase loopAppPhase(const Loop* loop) { return loop->appPhase; }

bool loopAnimating(Loop* loop) {
  if (loop->reasons.load() || !loop->callbacks.empty()) return true;
  const std::lock_guard lock(loop->frameScheduleMutex);
  return loop->frameDelay == 0;
}

bool loopNextFrame(Loop* loop, runtime::FrameDeadline& frame) {
  const double interval = loop->displayIntervalMs;
  const bool underWay = std::isnan(loop->lastFrameEndMs), scrolled = underWay && loop->scrolled;
  if (!(interval > 0) || (!scrolled && !loopAnimating(loop))) return false;
  // however little time a page leaves, react gets one whole turn after each of its frames
  if (!underWay && std::exchange(loop->turnDue, false)) return false;
  const double now = loop->host.displayNowMs();
  // the display gives the next frame at the first refresh after the last one's work
  const double worked = underWay ? 0 : loop->lastFrameEndMs - loop->lastDisplayMs;
  double next = loop->lastDisplayMs + std::max(1.0, std::ceil(worked / interval)) * interval;
  // a late frame still comes within a refresh, or the display gives none
  const bool late = next <= now && now < next + interval;
  // new work can enter the frame under way, except one that shows a scroll, whose new rows are still out of view.
  // a render that began before it goes on once it is out
  if (late || scrolled || (underWay && rendering(loop))) next = now + 1;
  // a timer between frames can use the commit margin until the next display callback is due.
  frame = {now / 1000, next / 1000, interval / 1000, !underWay && !late};
  return true;
}

void loopRequestFrame(Loop* loop, uint32_t reason) {
  {
    const std::lock_guard lock(loop->requestersMutex);
    ++loop->requesters[__builtin_return_address(0)];
  }
  if (!reason) reason = kFrameExternal;
  for (uint32_t bits = reason; bits; bits &= bits - 1) {
    const auto bit = static_cast<uint32_t>(std::countr_zero(bits));
    if (bit < std::size(loop->requests)) loop->requests[bit].fetch_add(1, std::memory_order_relaxed);
  }
  if (!loop->reasons.fetch_or(reason)) loop->arm();
}

std::string loopStatsJson(Loop* loop) {
  static constexpr const char* kReasons[] = {"input", "animation", "scroll", "commit", "layout",
                                             "paint", nullptr, "appCallback", "transition", "external"};
  static_assert(std::size(kReasons) == std::extent_v<decltype(Loop::requests)>);
  const LoopStats& stats = loop->stats;
  const auto field = [](std::string& out, const char* name, uint64_t value) {
    if (out.back() != '{') out += ',';
    out += '"';
    out += name;
    out += "\":" + std::to_string(value);
  };
  std::string json = "{";
  field(json, "frames", stats.frames);
  json += ",\"requests\":{";
  for (size_t bit = 0; bit < std::size(kReasons); bit++)
    if (const uint64_t count = loop->requests[bit].load(std::memory_order_relaxed); kReasons[bit] && count)
      field(json, kReasons[bit], count);
  json += "},\"due\":{";
  field(json, "appEvents", stats.dueAppEvents);
  field(json, "frameCallbacks", stats.dueFrameCallbacks);
  field(json, "requests", stats.dueRequests);
  for (const auto& [name, count] : stats.dueBy) field(json, name, count);
  json += "},\"requesters\":{";
  std::map<std::string, uint64_t> named;
  {
    const std::lock_guard lock(loop->requestersMutex);
    for (const auto& [address, count] : loop->requesters) {
      Dl_info info{};
      named[dladdr(address, &info) && info.dli_sname ? info.dli_sname : "unknown"] += count;
    }
  }
  for (const auto& [name, count] : named) field(json, name.c_str(), count);
  return json + "}}";
}

int loopRunEntry(Loop* loop, JSValueRef* exception) {
#if PEACH_HOST_NO_JS
  (void)loop;
  (void)exception;
  return 0;
#else
  if (!loop || !loop->context) return bun_embed_run_entry(exception);
  loop->appPhase = AppPhase::Runtime;
  const int status = bun_embed_run_entry(exception);
  loop->appPhase = AppPhase::Idle;
  const bool deferred = std::exchange(loop->runtimeTurnDeferred, false);
  if (status == 0 && !(exception && *exception)) {
    if (deferred || (loop->scheduler && loop->scheduler->hasReady())) runtimeTurn(loop);
    else scheduleRuntime(loop, nextRuntimeDelay(loop));
  }
  return status;
#endif
}

void loopRuntimeTurn(Loop* loop) {
  if (loop->context) runtimeTurn(loop);
}

double loopNextRuntimeDelay(Loop* loop) {
  return loop->context ? nextRuntimeDelay(loop) : INFINITY;
}

void loopUseFixedClock(Loop* loop, double startMs) {
  if (loop->fixed) return;
  loop->fixed = true;
  loop->timeOriginMs = 0;
  loop->fixedNowMs = loop->fixedStartMs = startMs;
  loop->clock.setMode(peach::animation::kFrameModeDeterministic);
  if (loop->context) installClock(loop);
}

void loopUseHostClock(Loop* loop) {
  if (loop->hostClock || !loop->context) return;
  loop->hostClock = true;
  loop->fixedNowMs = loop->host.displayNowMs() - loop->timeOriginMs;
  installClock(loop);
}

double loopNextTimer(Loop* loop) { return nextTimer(loop) + loop->timeOriginMs; }

void loopAdvance(Loop* loop, double timeMs) {
  if (!loop->fixed && !loop->hostClock) return;
  advance(loop, timeMs - loop->timeOriginMs);
  loop->fixedNowMs = std::max(loop->fixedNowMs, timeMs - loop->timeOriginMs);
}

double loopMotionTime(const Loop* loop, double timeMs) { return loop->motion.at(timeMs); }

void loopFrame(Loop* loop, double displayTimeMs, double refreshIntervalMs, double shownMs) {
  constexpr uint32_t kAppReasons = kFrameInput | kFrameAppCallback | kFrameExternal;
  // what a frame does can move a native scroll view, which asks for the frame that is already under way
  if (loop->framing) return;
  const struct Framing {
    bool& under;
    explicit Framing(bool& flag) : under(flag) { under = true; }
    ~Framing() { under = false; }
  } framing(loop->framing);
  const uint32_t reasons = loop->reasons.exchange(0);
  loop->scrolled = reasons & kFrameScroll;
  // frame N at T in the shared record; native readers in this frame see T
  const double previous = std::exchange(loop->lastDisplayMs, displayTimeMs);
  loop->lastFrameEndMs = NAN;
  loop->motion.frame(displayTimeMs, shownMs);
  if (std::isfinite(refreshIntervalMs) && refreshIntervalMs > 0)
    loop->displayIntervalMs = refreshIntervalMs;
  const double intervalMs = loop->displayIntervalMs > 0
                                ? loop->displayIntervalMs
                                : (previous < displayTimeMs ? displayTimeMs - previous : 1000.0 / 60.0);
  const uint64_t frame = loop->clock.begin(
      displayTimeMs, loop->fixed ? 0.0 : displayTimeMs + intervalMs * 0.85, intervalMs);
  loopAdvance(loop, displayTimeMs);
  // 1. the host's deliveries, then (with javascript) the app's frame callbacks,
  // the framework's frame turn and the runtime turn
  const uint32_t idleThrough = loop->nextIdleCallback;
  const bool delivered = !loop->host.turn || loop->host.turn(loop->host.user, displayTimeMs);
  // a scroll the host's turn stepped is shown by this frame too
  if (loop->reasons.load() & kFrameScroll) loop->scrolled = true;
  if (loop->context)
    appTurn(loop, displayTimeMs, delivered || (reasons & (kFrameInput | kFrameExternal)) != 0);
  // 4. the frame body; it serves every native reason raised so far, so only
  // the app's own requests carry into the next frame
  loop->reasons.fetch_and(kAppReasons);
  const FrameResult result =
      loop->host.frame ? loop->host.frame(loop->host.user, displayTimeMs) : FrameResult{};
  loop->appEvents = result.appEvents;
  loop->clock.answer(peach::animation::kProducerApp, frame, result.nextDueMs);
  loop->clock.end(frame);
  loop->clock.clear();
  // an idle request made during this frame waits for the next present.
  armIdleCallbacks(loop, idleThrough, displayTimeMs);
  ++loop->stats.frames;
  if (result.appEvents) ++loop->stats.dueAppEvents;
  if (!loop->callbacks.empty()) ++loop->stats.dueFrameCallbacks;
  if (loop->reasons.load()) ++loop->stats.dueRequests;
  if (result.dueBy && !std::isnan(result.nextDueMs)) {
    auto& dueBy = loop->stats.dueBy;
    const auto found = std::find_if(dueBy.begin(), dueBy.end(),
                                    [&](const auto& entry) { return entry.first == result.dueBy; });
    if (found != dueBy.end()) ++found->second;
    else dueBy.emplace_back(result.dueBy, 1);
  }
  // 5. the idle decision
  double delay = NAN;
  if (result.status >= 0) {
    if (result.nextDueMs == INFINITY || result.appEvents || !loop->callbacks.empty()) delay = 0;
    else if (std::isfinite(result.nextDueMs)) {
      // the platform timer starts after the frame's work, on the live display clock.
      const double now = loop->fixed || !loop->host.displayNowMs
                             ? displayTimeMs
                             : std::max(displayTimeMs, loop->host.displayNowMs());
      delay = std::max(0., result.nextDueMs - now);
    }
  }
  loop->arm(loop->reasons.load() ? 0 : delay);
  // a request racing the idle or deadline decision keeps its immediate frame
  if (loop->reasons.load()) loop->arm();
  if (!loopAnimating(loop)) loop->motion.rest();
  if (loop->host.displayNowMs) loop->lastFrameEndMs = loop->host.displayNowMs();
  loop->turnDue = true;
  resumeRender(loop);
}

}  // namespace peach::host
