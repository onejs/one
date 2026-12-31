#ifndef PEACH_ANIMATION_CLOCK_H_
#define PEACH_ANIMATION_CLOCK_H_

// Native owner for the One Frame Loop, shared atomic FrameRecord (N, T),
// native scalar animation stepping (timing / spring / decay / delay), and
// app frame callback scheduling.
// Replaces engine/animation-timeline.ts, engine/native-animation-timeline.ts,
// engine/frame-clock.ts, engine/native-animation-capture.ts,
// engine/touch/authored-clock-browser.ts, render-worker/host-frame-clock.ts,
// render-worker/resilient-frame-clock.ts, render-worker/tenant-display-clock.ts,
// render-worker/shell-home-publish-clock.ts, and JS rAF tick loops in
// react-native/Animated.ts, react-native/index.ts, and render-worker/worklet-frames.ts.

#include <algorithm>
#include <cstdint>
#include <vector>

#include "frame_record.h"

namespace peach::animation {
struct AppKeyboard {
  uint32_t editorTag : 31;
  uint32_t shown : 1;
  float height;
};
AppKeyboard appKeyboard(uint32_t surface);
void publishAppKeyboard(uint32_t surface, AppKeyboard keyboard);
double takeShellDragStartMs();
void publishShellDragStart(double pointerMs);
}

extern "C" {
// Legacy policy/clock symbols retained for link compatibility while callers
// migrate directly to peach_frame_number() / peach_frame_time_ms().
double peach_frame_policy(int op, double a, double b, double c);
double peach_anim_time(void);
double peach_anim_raw_host(void);
double peach_anim_epoch(void);
double peach_anim_map_host(double host);
double peach_anim_delay_wall(double delay);
double peach_anim_origin(void);
double peach_fp_epoch(void);
double peach_fp_ts(void);
double peach_fp_frame(void);
double peach_fp_input(void);
double peach_fp_ptr(double supplied);
int peach_fp_prio(void);
void peach_fp_upd(void);

// One Frame Loop C ABI (shared across compositor, app worker, shell, Mac host).
void peach_frame_record_bind(void* record_ptr);
// Binds the 10 WAT atomic relays (scripts/frame-record-relay.wat) at table_base+0..9
// against a shared WebAssembly.Memory at byte_offset (0 for dedicated 1-page memory).
// table_base <= 0 unbinds. Returns 1 when bound, 0 when unbound or invalid.
int32_t peach_frame_record_bind_table(int32_t table_base, uint32_t byte_offset);
void* peach_frame_record_ptr(void);
void peach_frame_set_mode(uint32_t mode);
uint32_t peach_frame_mode(void);
void peach_frame_register_producer(uint32_t producer_id, int active);
uint64_t peach_frame_begin_tick(double display_time_ms, double deadline_ms, double interval_ms);
void peach_frame_enter_producer(uint64_t frame_number, double display_time_ms);
// finite deadlines merge into the record, +infinity requests the next display tick.
void peach_frame_answer(uint32_t producer_id, uint64_t frame_number, double next_due_ms);
void peach_frame_app_stage(uint32_t stage);
int peach_frame_producers_ready(uint64_t frame_number);
// waits natively until producer_id answered frame_number (or is unregistered) or timeout_ms passes.
int peach_frame_await_producer(uint32_t producer_id, uint64_t frame_number, double timeout_ms);
// 0 once the app producer answered frame_number (or none is registered), else the
// AppProducerStage it is in, kAppStageNotEntered before it began that frame
uint32_t peach_frame_app_progress(uint64_t frame_number);
uint32_t peach_frame_late_count();
void peach_frame_note_late(uint32_t producer_id, uint64_t expected_frame, uint64_t commit_frame);
void peach_frame_end_present(uint64_t frame_number);
int peach_frame_request(uint32_t reason);
uint32_t peach_frame_has_demand(void);
uint64_t peach_frame_number(void);
double peach_frame_time_ms(void);
double peach_frame_next_due_ms(void);
// luma behind the clock and behind the icons, NaN until sampled
struct peach_status_backdrop { float clock, icons; };
peach_status_backdrop peach_frame_status_backdrop();
void peach_frame_publish_status_backdrop(peach_status_backdrop luminance);
// Coherent seqlock read of (N, T) from the shared FrameRecord.
// Returns 1 when a frame (N > 0) has been published, 0 before frame 1.
int32_t peach_frame_snapshot(uint64_t* out_frame_number, double* out_display_time_ms);
// Returns pointer to static [double(N), T] read coherently via the seqlock.
const double* peach_frame_read_snapshot(void);

// Native app frame callback scheduling (replaces JS rAF queues in worklet-frames & Alert).
// delay_ticks: 0 = next frame, >0 = fire after that many display ticks.
// flags: bit 0 = low priority, bit 1 = self-rearming guest callback.
int32_t peach_frame_request_callback(int32_t callback_id, int32_t delay_ticks, int32_t flags);
int32_t peach_frame_cancel_callback(int32_t handle);
int32_t* peach_frame_callback_buffer(void);
// a nonempty drain opens a callback dispatch scope; a null, zero-length drain closes it.
int32_t peach_frame_drain_callbacks(double display_time_ms, int32_t* out_ids, int32_t max_count);

// Native JS-driven scalar animation stepping (replaces JS rAF loops in Animated.ts).
// kind: 0 = timing, 1 = spring, 2 = decay, 3 = delay.
// flags: bit 0 = overshoot_clamping, bit 1 = background_playback (infinite loop).
double* peach_anim_scalar_buffer(void);
int32_t peach_anim_start_scalar(int32_t kind, double from, double to, double duration_ms,
                                double delay_ms, double velocity, double deceleration,
                                double stiffness, double damping, double mass, double rest_disp,
                                double rest_speed, int32_t flags, const double* easing_lut,
                                int32_t lut_len);
int32_t peach_anim_stop_scalar(int32_t drive_id);
// Writes [drive_id, value, finished_flag] triples into out_triples (3 doubles per entry).
// Returns number of entries written (up to max_entries).
int32_t peach_anim_step_scalars(double display_time_ms, double* out_triples, int32_t max_entries);
int32_t peach_anim_has_active_scalars(void);
}

namespace peach::animation {

using FrameCallbackId = uint64_t;
using FrameCallbackFn = void (*)(void* user, double now_ms);

struct DisplayClockMemory {
  double* words = nullptr;
  uint32_t word_count = 0;
};

struct FrameClockStats {
  uint32_t pending_total = 0;
  uint32_t pending_blocking = 0;
  uint64_t dispatched_frames = 0;
  bool lockstep_active = false;
  bool capture_active = false;
};

// Clock configuration and shared frame record access.
void configureAnimationClock(double host_time_origin, double rate = 1.0);
void bindDisplayClockMemory(DisplayClockMemory memory);
bool boundFrameSnapshot(uint64_t& frame_number, double& display_time_ms);
void setHeadlessHostClock(bool active);
bool headlessHostClock();
bool zeroMotion();
void setLockstepClock(bool active, double epoch_ms);
void setSteppedFrameClock(bool stepped, double host_ms);

// Direct per-frame clock queries (read active FrameRecord T, zero wall-clock reads on frame path).
double animationTimeMs();
bool deliveringAppFrameCallbacks();
double animationEpochMs();
double rawHostTimeMs();
double frameTimeMs();
double frameIntervalMs();
void mergeFrameNextDueMs(double candidate_ms);
uint64_t beginCompositorTick(double display_time_ms, double interval_ms, double producer_next_due_ms);
uint32_t frameTickWake();
inline bool displayLinkPaused = false;
struct DisplayFrame { double published, timestamp; };
inline std::vector<DisplayFrame> displayFrames;
inline double presentationTime(double epoch) {
  if (displayFrames.empty() || epoch > displayFrames.back().published + 1e-3) return epoch;
  const auto next = std::upper_bound(displayFrames.begin(), displayFrames.end(), epoch,
      [](double time, const DisplayFrame& frame) { return time + 1e-3 < frame.published; });
  return next == displayFrames.begin()
      ? std::min(epoch, displayFrames.front().timestamp)
      : (next - 1)->timestamp;
}
void awaitCoalescedInput(bool (*has_input)(void*), void* ctx);
void awaitUiInput(uint64_t frameNumber);
void releaseUiInput(uint64_t frameNumber);
void signalProducerProgress();
double frameTimeOriginMs(double host_origin_ms);
double pageEventFrameTimeMs(double page_time_ms, double page_origin_ms);
double inputEventTimeMs();
double pointerEventTimeMs(double supplied_ms);
double animationTimeOriginMs();
double mapHostToAnimationTimeMs(double host_ms);
double delayToWallMs(double delay_ms);
int touchPriorityClass();

// FIFO-preserving native display frame callback queue.
FrameCallbackId requestAnimationFrameNative(FrameCallbackFn fn, void* user,
                                            bool low_priority = false);
bool cancelAnimationFrameNative(FrameCallbackId id);
bool hasPendingAnimationFrames(bool blocking_only = false, bool allow_playback = false);
bool hasPendingAppCallbacks();
// the shared record's one-shot demand that no display tick has begun yet: a frame
// is owed. animation, app callbacks and scroll repeat every frame while they run,
// so the animation readiness fields own them; 0 without a shared record
uint32_t owedFrameDemand();
int stepAnimationFrames(double now_ms);
FrameClockStats animationFrameClockStats();

// Authored interaction clock state.
void beginAuthoredInteraction(double host_ms);
void endAuthoredInteraction();
double authoredInteractionTimeMs();

// Shell home publish quiet-window clock.
void markShellHomePublish(double now_ms);
double msSinceShellHomePublish(double now_ms);

// Producer frame capture / deterministic replay control.
void startProducerFrameCapture();
void stopProducerFrameCapture();
bool isProducerFrameCaptureActive();
void recordProducerFrameSample(double host_ms, double animation_epoch_ms);
void resetAnimationClockState();

enum ScalarDriveKind : int32_t {
  kScalarTiming = 0,
  kScalarSpring = 1,
  kScalarDecay = 2,
  kScalarDelay = 3,
};

// a live Animated scalar drive as the animation inventory reports it
struct ScalarDriveView {
  int32_t id = 0, kind = 0;
  double from = 0, to = 0, duration_ms = 0, started_at = 0, value = 0, velocity = 0;
  double stiffness = 0, damping = 0, mass = 0;
  bool loop = false;
};
std::vector<ScalarDriveView> scalarDriveViews();
// ends a drive whose next step reports it stopped rather than finished
bool stopScalarDrive(int32_t id);

}  // namespace peach::animation

#endif  // PEACH_ANIMATION_CLOCK_H_
