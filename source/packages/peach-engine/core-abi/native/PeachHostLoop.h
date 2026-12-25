#pragma once

// the one host loop. every core host (ios, macos, macos/duo, android, linux,
// windows) drives its frame and its embedded bun runtime through this file and
// supplies the platform wake sources, nothing else of the loop:
//   - one display callback (CADisplayLink, Choreographer, a gtk tick), running
//     on demand, that calls loopFrame with the display timestamp
//   - one runtime wake on hosts where the loop cannot schedule the platform run loop itself
// a host never calls bun_embed_tick, a javascript frame global or the core's
// frame entry itself, and owns no second display callback: scroll
// deceleration, text and control motion step inside the frame body at the
// tick's time.
//
// one frame, in the same order on every host:
//   1. the host's own deliveries to the app (turn), then the app's frame
//      callbacks (requestAnimationFrame) at T
//   2. the framework's frame turn (peachTick), only when the app has work:
//      callbacks ran, the host's turn reported events, or the last frame left
//      events for it
//   3. the runtime turn: bun's tasks and microtasks drain, then react renders
//      the updates made since the frame began, and the microtasks that leaves
//   4. the frame body steps the core to T, then mounts or presents
//   5. the idle decision: the display callback disarms when nothing is due
//
// T is the display time the platform's callback reported, in ms; nothing in a
// frame reads the wall clock. a capture or replay host supplies T itself and
// runs the same loop on a fixed clock (loopUseFixedClock), so one replay gives
// the same frames on every machine. the frame number and the shared frame
// record (native/animation/frame_record.h) arrive inside this file's
// implementation; a host does not change for them.

#include "PeachHostFrameClock.h"

#include <JavaScriptCore/JavaScript.h>
#include <cmath>
#include <cstdint>
#include <string>

namespace peach::host {

// why a frame is wanted, in FrameDemandReason's bits
enum FrameReason : uint32_t {
  kFrameInput = 1u << 0,
  kFrameAnimation = 1u << 1,
  kFrameScroll = 1u << 2,
  kFrameCommit = 1u << 3,
  kFrameLayout = 1u << 4,
  kFramePaint = 1u << 5,
  kFrameAppCallback = 1u << 7,
  kFrameTransition = 1u << 8,
  kFrameExternal = 1u << 9,
};

struct FrameResult {
  // <0 refuses the frame
  int status = 0;
  // when the core next needs a frame: NaN idle, +inf every frame, else host ms
  double nextDueMs = NAN;
  // the frame left events for the app's next frame turn
  bool appEvents = false;
  // what in the frame body wants the next frame, a static name
  const char* dueBy = nullptr;
};

// what a host supplies. turn, frame and report run on the app thread; the two
// wake hooks are called from any thread
struct LoopHost {
  void* user = nullptr;
  // the platform display clock loopFrame's times are read on, in ms. with a
  // context the loop moves every time it hands javascript onto Bun's
  // performance.now timeline (loopTimeOriginMs)
  double (*displayNowMs)() = nullptr;
  // Date.now on a host clock (loopUseHostClock), in ms since the epoch
  double (*dateNowMs)() = nullptr;
  double schedulerSliceMs = 16;
  bool (*schedulerFrameClock)(double* nowSec, double* targetSec, double* intervalSec) = nullptr;
  // schedules the display callback after delayMs; NaN disarms it
  void (*armFrame)(void* user, double delayMs) = nullptr;
  // for non-mac hosts: calls loopRuntimeTurn on the app thread after delayMs; +inf cancels
  void (*scheduleRuntime)(void* user, double delayMs) = nullptr;
  // macOS work after a standalone runtime wake, on the app thread
  void (*afterRuntimeWake)(void* user) = nullptr;
  // step 1. the host's own deliveries to the app (scene notifications, guest
  // events) and the gate of step 2: true when the app has events to drain this
  // frame. null runs the frame turn every frame
  bool (*turn)(void* user, double timeMs) = nullptr;
  // step 2. deliver the framework's events after app frame callbacks
  void (*frameworkTurn)(void* user, double timeMs) = nullptr;
  // step 4. a mount host runs peach_mount_frame and its platform mount update;
  // a paint host runs producerFrame and presenterFrame
  FrameResult (*frame)(void* user, double timeMs) = nullptr;
  // an exception thrown by a frame callback, a timer or the frame turn
  void (*report)(void* user, JSValueRef exception) = nullptr;
};

class Loop;

enum class AppPhase { Idle, FrameCallbacks, Framework, Runtime };

// context is the host's bun context (createBunContext), or null for a host
// that runs no javascript. installs requestAnimationFrame and
// cancelAnimationFrame over the loop's own queue. On macOS it also installs
// the Bun wake source and timer in the current run loop's common modes.
// split hosts supply the frame record from the library that owns the core.
Loop* loopCreate(JSGlobalContextRef context, const LoopHost& host, FrameClock clock = {
    peach_frame_set_mode, peach_frame_begin_tick, peach_frame_answer, peach_frame_end_present,
    peach::clearFrameClock});
void loopDestroy(Loop* loop);
void loopClearFrameCallbacks(Loop* loop);
// true while app frame callbacks wait for the next frame. app thread
bool loopHasFrameCallbacks(Loop* loop);
AppPhase loopAppPhase(const Loop* loop);
// true while the next display tick has work: a frame request, an app frame callback or a frame
// due every tick. a parked loop or one waiting only on a later timer is still. app thread
bool loopAnimating(Loop* loop);
// a schedulerFrameClock for a host that gives loopFrame its display's refresh interval: the time of the next frame, a
// moment from now while react waits for one that is late or under way. false while react need not end its turn for one.
// app thread
bool loopNextFrame(Loop* loop, double* nowSec, double* targetSec, double* intervalSec);

// the display link may supply its refresh interval, which remains valid across missed ticks, and when the display is to
// show the frame's picture
void loopFrame(Loop* loop, double displayTimeMs, double refreshIntervalMs = 0, double shownMs = NAN);
// the peach_host_services.motion_ms of a host that gives loopFrame the time its picture is to be shown at. app thread
double loopMotionTime(const Loop* loop, double timeMs);
// runs bun_embed_run_entry inside AppPhase::Runtime so callbacks during boot cannot re-enter bun_embed_tick
int loopRunEntry(Loop* loop, JSValueRef* exception);
// from the runtime wake: drains bun and reschedules its next timeout.
// a running app turn drains its own tasks without re-entering bun.
void loopRuntimeTurn(Loop* loop);
double loopNextRuntimeDelay(Loop* loop);
// the only way a frame starts; any thread
void loopRequestFrame(Loop* loop, uint32_t reason);
// what has kept the loop running since it was created, as json: frames, frame
// requests by reason and by requesting function, and after each frame what kept the
// next one due. app thread
std::string loopStatsJson(Loop* loop);

// the display clock time at which Bun's performance.now() reads 0: a host
// subtracts it from a display time before handing that time to javascript
// (frame callbacks, idle deadlines, event times). 0 on a fixed clock, whose
// performance.now reads the supplied time itself
double timeOrigin(JSGlobalContextRef context, double displayNowMs);
double loopTimeOriginMs(Loop* loop);

// a capture or replay host's clock: from startMs on, performance.now,
// Date.now and the timer globals read and fire on the times the host supplies
// instead of the wall clock. call once, before the app's entry runs
void loopUseFixedClock(Loop* loop, double startMs);
// a live host whose clock a stepped capture can hold: from now on,
// performance.now and the timer globals read and fire on displayNowMs and
// Date.now reads dateNowMs, so a held clock holds javascript's time with the
// frames'. call once, before the app's entry runs
void loopUseHostClock(Loop* loop);
// moves the fixed or host clock to timeMs, firing each timer due by then in
// order. loopFrame does this itself at its T
void loopAdvance(Loop* loop, double timeMs);
// the fixed or host clock's next timer, +inf when none
double loopNextTimer(Loop* loop);

}  // namespace peach::host
