#include "animation_clock.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <vector>

#include "../core/host_now.h"
#include "spring.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

namespace peach::animation {

namespace {

struct PendingFrameCallback {
  FrameCallbackId id = 0;
  FrameCallbackFn fn = nullptr;
  void* user = nullptr;
  bool low_priority = false;
};

constexpr int32_t kAppCallbackLowPriority = 1;
constexpr int32_t kAppCallbackSelfRearming = 2;

struct PendingAppCallback {
  int32_t handle = 0;
  int32_t callback_id = 0;
  int32_t remaining_ticks = 0;
  int32_t flags = 0;
};

struct ScalarDrive {
  int32_t id = 0;
  int32_t kind = kScalarTiming;
  double from = 0.0;
  double to = 0.0;
  double duration_ms = 500.0;
  double delay_ms = 0.0;
  double started_at = NAN;
  double phase_started_at = NAN;
  double velocity = 0.0;
  double deceleration = 0.998;
  double last_value = 0.0;
  bool background_playback = false;
  bool stopped = false;
  double stiffness = NAN, damping = NAN, mass = NAN;
  bool delay_done = false;
  bool sampled = false;
  peach_spring::Resolved spring{};
  peach_spring::Clock spring_clock{};
  std::vector<double> easing_lut;
};

struct RecordedFrameSample {
  double host_ms = 0.0;
  double epoch_ms = 0.0;
};

using FrLoadI32 = int32_t (*)(int32_t);
using FrStoreI32 = void (*)(int32_t, int32_t);
using FrOrI32 = int32_t (*)(int32_t, int32_t);
using FrAndI32 = int32_t (*)(int32_t, int32_t);
using FrAddI32 = int32_t (*)(int32_t, int32_t);
using FrLoadI64 = int64_t (*)(int32_t);
using FrStoreI64 = void (*)(int32_t, int64_t);
using FrCmpxchgI64 = int64_t (*)(int32_t, int64_t, int64_t);
using FrNotify = int32_t (*)(int32_t, int32_t);
using FrWait = int32_t (*)(int32_t, int32_t, int64_t);

struct FrameRecordTableRelay {
  int32_t table_base = 0;
  uint32_t byte_offset = 0;
  FrLoadI32 load_i32 = nullptr;
  FrStoreI32 store_i32 = nullptr;
  FrOrI32 or_i32 = nullptr;
  FrAndI32 and_i32 = nullptr;
  FrAddI32 add_i32 = nullptr;
  FrLoadI64 load_i64 = nullptr;
  FrStoreI64 store_i64 = nullptr;
  FrCmpxchgI64 cmpxchg_i64 = nullptr;
  FrNotify notify = nullptr;
  FrWait wait = nullptr;
  bool bound() const { return table_base > 0 && load_i32 != nullptr; }
};

template <typename Fn>
Fn tableSlotFn(int32_t index) {
  return reinterpret_cast<Fn>(static_cast<uintptr_t>(index));
}

struct ClockRuntimeState {
  FrameRecord local_record{};
  std::atomic<uint64_t> local_status_backdrop{0};
  std::atomic<uint64_t> local_keyboard_shown[2]{};
  std::atomic<uint64_t> local_ui_input{0};
  std::atomic<uint64_t> local_shell_drag_start{0};
  FrameRecord* bound_record = nullptr;
  FrameRecordTableRelay table_relay{};
  DisplayClockMemory display_clock{};
  double time_origin_ms = 0.0;
  double rate = 1.0;
  bool deterministic = false;
  bool headless_host_clock = false;
  double authored_time_ms = NAN;
  bool authored_active = false;
  double last_shell_home_publish_ms = -1e15;
  bool capture_active = false;
  std::vector<RecordedFrameSample> capture_samples;

  FrameCallbackId next_callback_id = 1;
  uint64_t dispatched_frames = 0;
  std::vector<PendingFrameCallback> callbacks;

  int32_t next_app_cb_handle = 1;
  std::vector<PendingAppCallback> app_callbacks;

  int32_t next_scalar_id = 1;
  size_t scalar_cursor = 0;
  std::vector<ScalarDrive> scalars;
  std::vector<ScalarDrive> scalars_scratch;

  FrameRecord& record() { return bound_record ? *bound_record : local_record; }
  const FrameRecord& record() const { return bound_record ? *bound_record : local_record; }

  int32_t fieldOffset(size_t offset) const {
    return static_cast<int32_t>(table_relay.byte_offset + offset);
  }

  uint32_t frLoadU32(size_t offset, const std::atomic<uint32_t>& direct) const {
    if (table_relay.bound()) {
      return static_cast<uint32_t>(table_relay.load_i32(fieldOffset(offset)));
    }
    return direct.load(std::memory_order_acquire);
  }
  void frStoreU32(size_t offset, std::atomic<uint32_t>& direct, uint32_t value) {
    if (table_relay.bound()) {
      table_relay.store_i32(fieldOffset(offset), static_cast<int32_t>(value));
      return;
    }
    direct.store(value, std::memory_order_release);
  }
  uint32_t frOrU32(size_t offset, std::atomic<uint32_t>& direct, uint32_t bits) {
    if (table_relay.bound()) {
      return static_cast<uint32_t>(table_relay.or_i32(fieldOffset(offset), static_cast<int32_t>(bits)));
    }
    return direct.fetch_or(bits, std::memory_order_acq_rel);
  }
  uint32_t frAndU32(size_t offset, std::atomic<uint32_t>& direct, uint32_t bits) {
    if (table_relay.bound()) {
      return static_cast<uint32_t>(table_relay.and_i32(fieldOffset(offset), static_cast<int32_t>(bits)));
    }
    return direct.fetch_and(bits, std::memory_order_acq_rel);
  }
  uint32_t frAddU32(size_t offset, std::atomic<uint32_t>& direct, uint32_t delta) {
    if (table_relay.bound()) {
      return static_cast<uint32_t>(table_relay.add_i32(fieldOffset(offset), static_cast<int32_t>(delta)));
    }
    return direct.fetch_add(delta, std::memory_order_acq_rel);
  }
  uint64_t frLoadU64(size_t offset, const std::atomic<uint64_t>& direct) const {
    if (table_relay.bound()) {
      return static_cast<uint64_t>(table_relay.load_i64(fieldOffset(offset)));
    }
    return direct.load(std::memory_order_acquire);
  }
  void frStoreU64(size_t offset, std::atomic<uint64_t>& direct, uint64_t value) {
    if (table_relay.bound()) {
      table_relay.store_i64(fieldOffset(offset), static_cast<int64_t>(value));
      return;
    }
    direct.store(value, std::memory_order_release);
  }
  uint64_t frAddU64(size_t offset, std::atomic<uint64_t>& direct, uint64_t delta) {
    if (!table_relay.bound()) {
      return direct.fetch_add(delta, std::memory_order_acq_rel);
    }
    const int32_t off = fieldOffset(offset);
    int64_t cur = table_relay.load_i64(off);
    for (;;) {
      const int64_t next = static_cast<int64_t>(static_cast<uint64_t>(cur) + delta);
      const int64_t prev = table_relay.cmpxchg_i64(off, cur, next);
      if (prev == cur) return static_cast<uint64_t>(cur);
      cur = prev;
    }
  }
  void frMergeNextDue(uint64_t frame_number, double candidate_ms) {
    if (!std::isfinite(candidate_ms)) return;
    if (!table_relay.bound()) {
      record().mergeNextDueMs(candidate_ms);
      return;
    }
    const int32_t off = fieldOffset(offsetof(FrameRecord, next_due_bits));
    int64_t cur_bits = table_relay.load_i64(off);
    const int64_t next_bits = static_cast<int64_t>(FrameRecord::doubleToBits(candidate_ms));
    for (;;) {
      const double cur = FrameRecord::bitsToDouble(static_cast<uint64_t>(cur_bits));
      if (std::isfinite(cur) && cur <= candidate_ms) return;
      const int64_t prev = table_relay.cmpxchg_i64(off, cur_bits, next_bits);
      if (prev == cur_bits) {
        // after present the display can be asleep on demand_wake instead of ack_wake.
        auto& rec = record();
        if (frLoadU64(offsetof(FrameRecord, present_number), rec.present_number) >= frame_number)
          frSignal(offsetof(FrameRecord, demand_wake), rec.demand_wake);
        return;
      }
      cur_bits = prev;
    }
  }
  void frSignal(size_t offset, std::atomic<uint32_t>& wake) {
    frAddU32(offset, wake, 1u);
    if (table_relay.bound() && table_relay.notify) {
      table_relay.notify(fieldOffset(offset), -1);
    }
  }
  // blocks this thread while the i32 at offset still holds expected, for at most timeout_ms
  void frWait(size_t offset, uint32_t expected, double timeout_ms) const {
    if (table_relay.bound() && table_relay.wait)
      table_relay.wait(fieldOffset(offset), static_cast<int32_t>(expected),
                       static_cast<int64_t>(timeout_ms * 1e6));
  }
  bool frReadSnapshot(uint64_t& out_n, double& out_t) const {
    const auto& rec = record();
    for (;;) {
      const uint32_t seq1 = frLoadU32(offsetof(FrameRecord, publish_seq), rec.publish_seq);
      if ((seq1 & 1u) != 0u) continue;
      const uint64_t n = frLoadU64(offsetof(FrameRecord, frame_number), rec.frame_number);
      const uint64_t t_bits =
          frLoadU64(offsetof(FrameRecord, display_time_bits), rec.display_time_bits);
      const uint32_t seq2 = frLoadU32(offsetof(FrameRecord, publish_seq), rec.publish_seq);
      if (seq1 == seq2) {
        out_n = n;
        out_t = FrameRecord::bitsToDouble(t_bits);
        return n > 0u;
      }
    }
  }
};

thread_local unsigned appCallbackDepth = 0;

ClockRuntimeState& clockState() {
  static ClockRuntimeState state;
  return state;
}

double activeFrameTimeOrFallback() {
  if (peach::hasActiveFrameClock()) return peach::currentFrameTimeMs();
  uint64_t n = 0;
  double t = NAN;
  if (clockState().frReadSnapshot(n, t) && std::isfinite(t)) return t;
  return peach_anim_time();
}

double sampleEasingLut(const std::vector<double>& lut, double progress) {
  if (lut.size() < 2) return progress;
  if (progress <= 0.0) return lut.front();
  if (progress >= 1.0) return lut.back();
  const double scaled = progress * static_cast<double>(lut.size() - 1);
  const size_t lo = static_cast<size_t>(scaled);
  const size_t hi = std::min(lo + 1, lut.size() - 1);
  const double frac = scaled - static_cast<double>(lo);
  return lut[lo] + (lut[hi] - lut[lo]) * frac;
}

}  // namespace

void configureAnimationClock(double host_time_origin, double rate) {
  auto& state = clockState();
  state.time_origin_ms = host_time_origin;
  if (std::isfinite(rate) && rate > 0.0) state.rate = rate;
  peach_frame_policy(81, 0, host_time_origin, 0.0);
  if (std::isfinite(rate) && rate > 0.0 && rate != 1.0) {
    peach_frame_policy(81, 5, rate, 0.0);
  }
}

void bindDisplayClockMemory(DisplayClockMemory memory) { clockState().display_clock = memory; }

bool boundFrameSnapshot(uint64_t& frame_number, double& display_time_ms) {
  auto& state = clockState();
  return (state.bound_record || state.table_relay.bound()) &&
      state.frReadSnapshot(frame_number, display_time_ms);
}

void setHeadlessHostClock(bool active) { clockState().headless_host_clock = active; }
bool headlessHostClock() { return clockState().headless_host_clock; }

bool zeroMotion() {
  const auto& state = clockState();
  // headless-frame-presentation.ts owns the spare word beside the guest clock wake.
  constexpr size_t offset = kFrameRecordBytes + 20;
  return state.table_relay.bound() && state.table_relay.load_i32(state.fieldOffset(offset)) &&
      peach_frame_mode() == kFrameModeRealtime;
}

void setLockstepClock(bool active, double epoch_ms) {
  auto& state = clockState();
  state.deterministic = active;
  state.record().mode.store(active ? kFrameModeDeterministic : kFrameModeRealtime,
                            std::memory_order_release);
  if (active && std::isfinite(epoch_ms)) {
    const uint64_t n = std::max<uint64_t>(1, state.record().frame_number.load(std::memory_order_acquire));
    peach::setFrameClock(n, epoch_ms);
  }
  peach_frame_policy(47, 1.0, active ? epoch_ms : NAN, 0.0);
}

void setSteppedFrameClock(bool stepped, double host_ms) {
  auto& state = clockState();
  state.deterministic = stepped;
  state.record().mode.store(stepped ? kFrameModeDeterministic : kFrameModeRealtime,
                            std::memory_order_release);
  if (stepped && std::isfinite(host_ms)) {
    const uint64_t n = std::max<uint64_t>(1, state.record().frame_number.load(std::memory_order_acquire));
    peach::setFrameClock(n, host_ms);
  }
  peach_frame_policy(81, 6, host_ms, stepped ? 1.0 : 0.0);
}

double animationTimeMs() { return activeFrameTimeOrFallback(); }
bool deliveringAppFrameCallbacks() { return appCallbackDepth != 0; }

double animationEpochMs() { return activeFrameTimeOrFallback(); }

double rawHostTimeMs() { return activeFrameTimeOrFallback(); }

double frameTimeMs() { return activeFrameTimeOrFallback(); }

double frameIntervalMs() {
  const auto& state = clockState();
  const auto& record = state.record();
  return FrameRecord::bitsToDouble(state.frLoadU64(offsetof(FrameRecord, interval_bits), record.interval_bits));
}

void mergeFrameNextDueMs(double candidate_ms) {
  auto& state = clockState();
  state.frMergeNextDue(peach_frame_number(), candidate_ms);
}

uint64_t beginCompositorTick(double display_time_ms, double interval_ms,
                             double producer_next_due_ms) {
  auto& state = clockState();
  auto& rec = state.record();
  const uint32_t odd_seq =
      state.frAddU32(offsetof(FrameRecord, publish_seq), rec.publish_seq, 1u) + 1u;
  const uint64_t next_n =
      state.frAddU64(offsetof(FrameRecord, frame_number), rec.frame_number, 1u) + 1u;
  const bool det = state.frLoadU32(offsetof(FrameRecord, mode), rec.mode) ==
                   kFrameModeDeterministic;
  state.frStoreU64(offsetof(FrameRecord, display_time_bits), rec.display_time_bits,
                   FrameRecord::doubleToBits(display_time_ms));
  if (std::isfinite(interval_ms) && interval_ms > 0.0) {
    state.frStoreU64(offsetof(FrameRecord, interval_bits), rec.interval_bits,
                     FrameRecord::doubleToBits(interval_ms));
  }
  state.frStoreU64(offsetof(FrameRecord, next_due_bits), rec.next_due_bits,
                   FrameRecord::doubleToBits(producer_next_due_ms));
  state.frAndU32(offsetof(FrameRecord, demand_reasons), rec.demand_reasons,
                 ~kDemandCompositorMotion);
  state.frStoreU32(offsetof(FrameRecord, publish_seq), rec.publish_seq, odd_seq + 1u);
  peach::setFrameClock(next_n, display_time_ms, det ? 0.0 : interval_ms);
  return next_n;
}

uint32_t frameTickWake() {
  const auto& state = clockState();
  return state.frLoadU32(offsetof(FrameRecord, tick_wake), state.record().tick_wake);
}

void awaitCoalescedInput(bool (*has_input)(void*), void* ctx) {
  const auto& state = clockState();
  if (!state.table_relay.bound() || !state.table_relay.wait ||
      peach_frame_mode() != kFrameModeRealtime)
    return;
  // page_input writes the pointer ring before incrementing demand_wake; sampling
  // demand_wake before checking has_input closes the race and survives unrelated
  // demand wakes (such as tenant react commits) without dropping a drag frame.
  constexpr auto wake = offsetof(FrameRecord, demand_wake);
  using Clock = std::chrono::steady_clock;
  const auto until = Clock::now() + std::chrono::duration<double, std::milli>(0.5);
  for (;;) {
    const uint32_t seen = state.frLoadU32(wake, state.record().demand_wake);
    if (has_input(ctx)) return;
    const double left = std::chrono::duration<double, std::milli>(until - Clock::now()).count();
    if (left <= 0.0) return;
    state.frWait(wake, seen, left);
  }
}

double frameTimeOriginMs(double host_origin_ms) {
  const auto& state = clockState();
  if (!state.table_relay.bound()) return host_origin_ms;
  // the browser display clock stores its origin after the guest clock trailer. a stepped
  // capture continues from its display time.
  constexpr size_t displayOriginOffset = kFrameRecordBytes + 56;
  const double origin = FrameRecord::bitsToDouble(
      state.table_relay.load_i64(state.fieldOffset(displayOriginOffset)));
  return origin > 0.0 ? origin : host_origin_ms;
}

double pageEventFrameTimeMs(double page_time_ms, double page_origin_ms) {
  // a stepped event already carries the display time
  if (page_origin_ms == 0.0 || peach_frame_mode() != kFrameModeRealtime) return page_time_ms;
  return page_time_ms + (page_origin_ms - frameTimeOriginMs(page_origin_ms));
}

double inputEventTimeMs() { return activeFrameTimeOrFallback(); }

double pointerEventTimeMs(double supplied_ms) {
  return std::isfinite(supplied_ms) ? supplied_ms : activeFrameTimeOrFallback();
}

double animationTimeOriginMs() {
  const double origin = clockState().time_origin_ms;
  return frameTimeOriginMs(origin > 0.0 ? origin : peach_anim_origin());
}

double mapHostToAnimationTimeMs(double host_ms) {
  return std::isfinite(host_ms) ? host_ms : activeFrameTimeOrFallback();
}

double delayToWallMs(double delay_ms) {
  const double r = clockState().rate;
  return r > 0.0 ? delay_ms / r : delay_ms;
}

int touchPriorityClass() { return peach_fp_prio(); }

FrameCallbackId requestAnimationFrameNative(FrameCallbackFn fn, void* user, bool low_priority) {
  if (!fn) return 0;
  auto& state = clockState();
  const FrameCallbackId id = state.next_callback_id++;
  state.callbacks.push_back(PendingFrameCallback{id, fn, user, low_priority});
  peach_frame_request(kDemandAnimation);
  return id;
}

bool cancelAnimationFrameNative(FrameCallbackId id) {
  if (!id) return false;
  auto& callbacks = clockState().callbacks;
  const auto it = std::find_if(callbacks.begin(), callbacks.end(),
                               [id](const PendingFrameCallback& cb) { return cb.id == id; });
  if (it == callbacks.end()) return false;
  callbacks.erase(it);
  return true;
}

bool hasPendingAnimationFrames(bool blocking_only, bool allow_playback) {
  const auto& state = clockState();
  if (!blocking_only) {
    return !state.callbacks.empty() || !state.app_callbacks.empty() || !state.scalars.empty();
  }
  if (std::any_of(state.callbacks.begin(), state.callbacks.end(),
                  [](const PendingFrameCallback& cb) { return !cb.low_priority; })) {
    return true;
  }
  const int32_t non_blocking = kAppCallbackLowPriority |
      (allow_playback ? kAppCallbackSelfRearming : 0);
  if (std::any_of(state.app_callbacks.begin(), state.app_callbacks.end(),
                  [non_blocking](const PendingAppCallback& cb) {
                    return (cb.flags & non_blocking) == 0;
                  })) {
    return true;
  }
  return std::any_of(state.scalars.begin(), state.scalars.end(),
                     [](const ScalarDrive& d) { return !d.background_playback; });
}

bool hasPendingAppCallbacks() { return !clockState().app_callbacks.empty(); }

uint32_t owedFrameDemand() {
  const auto& state = clockState();
  if (!state.bound_record && !state.table_relay.bound()) return kDemandNone;
  constexpr uint32_t kRepeating =
      kDemandAnimation | kDemandAppCallback | kDemandScroll | kDemandCompositorMotion;
  return state.frLoadU32(offsetof(FrameRecord, demand_reasons), state.record().demand_reasons) &
         ~kRepeating;
}

int stepAnimationFrames(double now_ms) {
  auto& state = clockState();
  if (state.callbacks.empty()) return 0;
  std::vector<PendingFrameCallback> batch;
  batch.swap(state.callbacks);
  state.dispatched_frames++;
  if (state.capture_active) {
    state.capture_samples.push_back(RecordedFrameSample{now_ms, now_ms});
  }
  int ran = 0;
  for (const auto& cb : batch) {
    if (cb.fn) {
      cb.fn(cb.user, now_ms);
      ran++;
    }
  }
  peach_fp_upd();
  return ran;
}

FrameClockStats animationFrameClockStats() {
  const auto& state = clockState();
  FrameClockStats stats{};
  stats.pending_total = static_cast<uint32_t>(state.callbacks.size() + state.app_callbacks.size() +
                                              state.scalars.size());
  for (const auto& cb : state.callbacks) {
    if (!cb.low_priority) stats.pending_blocking++;
  }
  for (const auto& cb : state.app_callbacks) {
    if ((cb.flags & kAppCallbackLowPriority) == 0) stats.pending_blocking++;
  }
  for (const auto& d : state.scalars) {
    if (!d.background_playback) stats.pending_blocking++;
  }
  stats.dispatched_frames = state.dispatched_frames;
  stats.lockstep_active = state.deterministic;
  stats.capture_active = state.capture_active;
  return stats;
}

void beginAuthoredInteraction(double host_ms) {
  auto& state = clockState();
  state.authored_active = true;
  state.authored_time_ms = host_ms;
}

void endAuthoredInteraction() {
  auto& state = clockState();
  state.authored_active = false;
  state.authored_time_ms = NAN;
}

double authoredInteractionTimeMs() {
  const auto& state = clockState();
  if (state.authored_active && std::isfinite(state.authored_time_ms)) {
    return state.authored_time_ms;
  }
  return activeFrameTimeOrFallback();
}

void markShellHomePublish(double now_ms) { clockState().last_shell_home_publish_ms = now_ms; }

double msSinceShellHomePublish(double now_ms) {
  const double delta = now_ms - clockState().last_shell_home_publish_ms;
  return delta > 0.0 ? delta : 0.0;
}

void startProducerFrameCapture() {
  auto& state = clockState();
  state.capture_active = true;
  state.capture_samples.clear();
}

void stopProducerFrameCapture() { clockState().capture_active = false; }

bool isProducerFrameCaptureActive() { return clockState().capture_active; }

void recordProducerFrameSample(double host_ms, double animation_epoch_ms) {
  auto& state = clockState();
  if (!state.capture_active) return;
  state.capture_samples.push_back(RecordedFrameSample{host_ms, animation_epoch_ms});
}

void resetAnimationClockState() {
  auto& state = clockState();
  state.display_clock = {};
  state.deterministic = false;
  state.authored_active = false;
  state.authored_time_ms = NAN;
  state.last_shell_home_publish_ms = -1e15;
  state.capture_active = false;
  state.capture_samples.clear();
  state.callbacks.clear();
  state.app_callbacks.clear();
  state.scalars.clear();
  peach::clearFrameClock();
}

std::vector<ScalarDriveView> scalarDriveViews() {
  std::vector<ScalarDriveView> views;
  for (const auto& d : clockState().scalars) {
    if (d.stopped) continue;
    views.push_back({d.id, d.kind, d.from, d.to, d.duration_ms, d.started_at, d.last_value,
                     d.velocity, d.stiffness, d.damping, d.mass, d.background_playback});
  }
  return views;
}

bool stopScalarDrive(int32_t id) {
  for (auto& d : clockState().scalars) {
    if (d.id != id || d.stopped) continue;
    d.stopped = true;
    peach_frame_request(kDemandAnimation);
    return true;
  }
  return false;
}

}  // namespace peach::animation

extern "C" {

EMSCRIPTEN_KEEPALIVE void peach_frame_record_bind(void* record_ptr) {
  auto& state = peach::animation::clockState();
  if (!record_ptr) {
    state.bound_record = nullptr;
    return;
  }
  auto* rec = reinterpret_cast<peach::animation::FrameRecord*>(record_ptr);
  if (rec->magic.load(std::memory_order_acquire) != peach::animation::kFrameRecordMagic) {
    rec->magic.store(peach::animation::kFrameRecordMagic, std::memory_order_release);
    rec->version.store(peach::animation::kFrameRecordVersion, std::memory_order_release);
    rec->storeNextDueMs(NAN);
  }
  state.bound_record = rec;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_frame_record_bind_table(int32_t table_base,
                                                           uint32_t byte_offset) {
  auto& state = peach::animation::clockState();
  if (table_base <= 0) {
    state.table_relay = {};
    return 0;
  }
  if ((byte_offset & 7u) != 0u) return 0;
  state.table_relay.table_base = table_base;
  state.table_relay.byte_offset = byte_offset;
  state.table_relay.load_i32 = peach::animation::tableSlotFn<peach::animation::FrLoadI32>(table_base + 0);
  state.table_relay.store_i32 = peach::animation::tableSlotFn<peach::animation::FrStoreI32>(table_base + 1);
  state.table_relay.or_i32 = peach::animation::tableSlotFn<peach::animation::FrOrI32>(table_base + 2);
  state.table_relay.and_i32 = peach::animation::tableSlotFn<peach::animation::FrAndI32>(table_base + 3);
  state.table_relay.add_i32 = peach::animation::tableSlotFn<peach::animation::FrAddI32>(table_base + 4);
  state.table_relay.load_i64 = peach::animation::tableSlotFn<peach::animation::FrLoadI64>(table_base + 5);
  state.table_relay.store_i64 = peach::animation::tableSlotFn<peach::animation::FrStoreI64>(table_base + 6);
  state.table_relay.cmpxchg_i64 =
      peach::animation::tableSlotFn<peach::animation::FrCmpxchgI64>(table_base + 7);
  state.table_relay.notify = peach::animation::tableSlotFn<peach::animation::FrNotify>(table_base + 8);
  state.table_relay.wait = peach::animation::tableSlotFn<peach::animation::FrWait>(table_base + 9);
  auto& rec = state.record();
  if (state.frLoadU32(offsetof(peach::animation::FrameRecord, magic), rec.magic) !=
      peach::animation::kFrameRecordMagic) {
    state.frStoreU32(offsetof(peach::animation::FrameRecord, magic), rec.magic,
                     peach::animation::kFrameRecordMagic);
    state.frStoreU32(offsetof(peach::animation::FrameRecord, version), rec.version,
                     peach::animation::kFrameRecordVersion);
    state.frStoreU64(offsetof(peach::animation::FrameRecord, next_due_bits), rec.next_due_bits,
                     peach::animation::FrameRecord::doubleToBits(NAN));
  }
  return 1;
}

EMSCRIPTEN_KEEPALIVE void* peach_frame_record_ptr(void) {
  return &peach::animation::clockState().record();
}

EMSCRIPTEN_KEEPALIVE void peach_frame_set_mode(uint32_t mode) {
  auto& state = peach::animation::clockState();
  auto& rec = state.record();
  const uint32_t normalized = mode == peach::animation::kFrameModeDeterministic
                                  ? peach::animation::kFrameModeDeterministic
                                  : peach::animation::kFrameModeRealtime;
  state.deterministic = normalized == peach::animation::kFrameModeDeterministic;
  state.frStoreU32(offsetof(peach::animation::FrameRecord, mode), rec.mode, normalized);
}

EMSCRIPTEN_KEEPALIVE uint32_t peach_frame_mode(void) {
  const auto& state = peach::animation::clockState();
  return state.frLoadU32(offsetof(peach::animation::FrameRecord, mode), state.record().mode);
}

EMSCRIPTEN_KEEPALIVE void peach_frame_register_producer(uint32_t producer_id, int active) {
  if (producer_id >= peach::animation::kMaxFrameProducers) return;
  auto& state = peach::animation::clockState();
  auto& rec = state.record();
  const uint32_t bit = 1u << producer_id;
  if (active) {
    // a producer joins from the next frame: the frame in flight began without it
    // and its relay wakes only on the next begin
    state.frStoreU64(offsetof(peach::animation::FrameRecord, answered) + producer_id * sizeof(uint64_t),
                     rec.answered[producer_id],
                     state.frLoadU64(offsetof(peach::animation::FrameRecord, frame_number),
                                     rec.frame_number));
    state.frOrU32(offsetof(peach::animation::FrameRecord, registered_mask), rec.registered_mask,
                  bit);
  } else {
    state.frAndU32(offsetof(peach::animation::FrameRecord, registered_mask), rec.registered_mask,
                   ~bit);
    peach::animation::signalProducerProgress();
  }
}

EMSCRIPTEN_KEEPALIVE uint64_t peach_frame_begin_tick(double display_time_ms, double deadline_ms,
                                                     double interval_ms) {
  using peach::animation::FrameRecord;
  auto& state = peach::animation::clockState();
  auto& rec = state.record();
  const uint32_t odd_seq =
      state.frAddU32(offsetof(FrameRecord, publish_seq), rec.publish_seq, 1u) + 1u;
  const uint64_t next_n =
      state.frAddU64(offsetof(FrameRecord, frame_number), rec.frame_number, 1u) + 1u;
  const bool det = state.frLoadU32(offsetof(FrameRecord, mode), rec.mode) ==
                   peach::animation::kFrameModeDeterministic;
  const double effective_deadline = det ? std::numeric_limits<double>::infinity() : deadline_ms;
  state.frStoreU64(offsetof(FrameRecord, display_time_bits), rec.display_time_bits,
                   FrameRecord::doubleToBits(display_time_ms));
  state.frStoreU64(offsetof(FrameRecord, deadline_bits), rec.deadline_bits,
                   FrameRecord::doubleToBits(effective_deadline));
  if (std::isfinite(interval_ms) && interval_ms > 0.0) {
    state.frStoreU64(offsetof(FrameRecord, interval_bits), rec.interval_bits,
                     FrameRecord::doubleToBits(interval_ms));
  }
  state.frStoreU64(offsetof(FrameRecord, next_due_bits), rec.next_due_bits,
                   FrameRecord::doubleToBits(NAN));
  state.frStoreU32(offsetof(FrameRecord, demand_reasons), rec.demand_reasons,
                   peach::animation::kDemandNone);
  state.frStoreU32(offsetof(FrameRecord, publish_seq), rec.publish_seq, odd_seq + 1u);
  peach::setFrameClock(next_n, display_time_ms, det ? 0.0 : interval_ms);
  state.frSignal(offsetof(FrameRecord, tick_wake), rec.tick_wake);
  return next_n;
}

EMSCRIPTEN_KEEPALIVE void peach_frame_enter_producer(uint64_t frame_number, double display_time_ms) {
  const double refresh_interval_ms = peach_frame_mode() == peach::animation::kFrameModeRealtime
                                         ? peach::animation::frameIntervalMs()
                                         : 0.0;
  if (frame_number == 0u) {
    uint64_t n = 0;
    double t = display_time_ms;
    if (peach::animation::clockState().frReadSnapshot(n, t)) {
      peach::setFrameClock(n, t, refresh_interval_ms);
      return;
    }
  }
  const uint64_t n = frame_number > 0 ? frame_number : 1u;
  peach::setFrameClock(n, display_time_ms, refresh_interval_ms);
}

EMSCRIPTEN_KEEPALIVE void peach_frame_answer(uint32_t producer_id, uint64_t frame_number,
                                             double next_due_ms) {
  using peach::animation::FrameRecord;
  if (producer_id >= peach::animation::kMaxFrameProducers) return;
  auto& state = peach::animation::clockState();
  auto& rec = state.record();
  if (next_due_ms == std::numeric_limits<double>::infinity())
    peach_frame_request(peach::animation::kDemandAnimation);
  else
    state.frMergeNextDue(frame_number, next_due_ms);
  state.frStoreU64(offsetof(FrameRecord, answered) + producer_id * sizeof(uint64_t),
                   rec.answered[producer_id], frame_number);
  peach::animation::signalProducerProgress();
}

peach_status_backdrop peach_frame_status_backdrop() {
  auto& state = peach::animation::clockState();
  const auto bits = state.frLoadU64(peach::animation::kStatusBackdropOffset, state.local_status_backdrop);
  if (!bits) return {NAN, NAN};
  const auto value = std::bit_cast<peach_status_backdrop>(bits);
  return {value.clock - 1, value.icons - 1};
}

void peach_frame_publish_status_backdrop(peach_status_backdrop luminance) {
  auto& state = peach::animation::clockState();
  const uint64_t bits = std::isfinite(luminance.clock) && std::isfinite(luminance.icons)
      ? std::bit_cast<uint64_t>(peach_status_backdrop{1 + luminance.clock, 1 + luminance.icons}) : 0;
  if (bits == state.frLoadU64(peach::animation::kStatusBackdropOffset, state.local_status_backdrop)) return;
  state.frStoreU64(peach::animation::kStatusBackdropOffset, state.local_status_backdrop, bits);
  peach_frame_request(peach::animation::kDemandShellChrome);
}

}  // extern "C"

// the editor and tray travel in one atomic word with the app surface.
peach::animation::AppKeyboard peach::animation::appKeyboard(uint32_t surface) {
  if (surface < 1 || surface > 2) return {};
  auto& state = peach::animation::clockState();
  return std::bit_cast<AppKeyboard>(state.frLoadU64(kKeyboardShownOffset + (surface - 1) * 8,
                         state.local_keyboard_shown[surface - 1]));
}

void peach::animation::publishAppKeyboard(uint32_t surface, AppKeyboard keyboard) {
  if (surface < 1 || surface > 2) return;
  auto& state = peach::animation::clockState();
  state.frStoreU64(kKeyboardShownOffset + (surface - 1) * 8, state.local_keyboard_shown[surface - 1],
                   std::bit_cast<uint64_t>(keyboard));
}

double peach::animation::takeShellDragStartMs() {
  auto& state = clockState();
  const auto& relay = state.table_relay;
  if (!relay.bound()) return FrameRecord::bitsToDouble(state.local_shell_drag_start.exchange(0));
  const int32_t offset = state.fieldOffset(kShellDragStartOffset);
  const int64_t start = relay.load_i64(offset);
  // leave a newer gesture arriving during the read for the next frame.
  if (start) relay.cmpxchg_i64(offset, start, 0);
  return FrameRecord::bitsToDouble(start);
}

void peach::animation::publishShellDragStart(double pointerMs) {
  auto& state = clockState();
  state.frStoreU64(kShellDragStartOffset, state.local_shell_drag_start, FrameRecord::doubleToBits(pointerMs));
}

extern "C" {

void peach_frame_app_stage(uint32_t stage) {
  using peach::animation::FrameRecord;
  auto& state = peach::animation::clockState();
  state.frStoreU64(offsetof(FrameRecord, app_stage), state.record().app_stage,
                   peach::currentFrameNumber() << 8 | stage);
}

int peach_frame_producers_ready(uint64_t frame_number) {
  using peach::animation::FrameRecord;
  const auto& state = peach::animation::clockState();
  const auto& rec = state.record();
  const uint32_t mask =
      state.frLoadU32(offsetof(FrameRecord, registered_mask), rec.registered_mask);
  for (uint32_t p = 0; p < peach::animation::kMaxFrameProducers; ++p) {
    if ((mask & (1u << p)) == 0u) continue;
    const uint64_t ans = state.frLoadU64(
        offsetof(FrameRecord, answered) + p * sizeof(uint64_t), rec.answered[p]);
    if (ans < frame_number) return 0;
  }
  return 1;
}

static int awaitProducer(uint32_t producer_id, uint64_t frame_number, double timeout_ms,
                         bool inputOnly) {
  using peach::animation::FrameRecord;
  if (producer_id >= peach::animation::kMaxFrameProducers || frame_number == 0u) return 1;
  const auto& state = peach::animation::clockState();
  const auto& rec = state.record();
  const uint32_t bit = 1u << producer_id;
  using Clock = std::chrono::steady_clock;
  const auto until = Clock::now() + std::chrono::duration<double, std::milli>(timeout_ms);
  for (;;) {
    const uint32_t seen = state.frLoadU32(offsetof(FrameRecord, ack_wake), rec.ack_wake);
    if ((state.frLoadU32(offsetof(FrameRecord, registered_mask), rec.registered_mask) & bit) == 0u)
      return 1;
    if (state.frLoadU64(offsetof(FrameRecord, frame_number), rec.frame_number) < frame_number)
      return 1;
    if (state.frLoadU64(offsetof(FrameRecord, answered) + producer_id * sizeof(uint64_t),
                        rec.answered[producer_id]) >= frame_number)
      return 1;
    if (inputOnly && state.frLoadU64(peach::animation::kUiInputOffset, state.local_ui_input) == frame_number)
      return 1;
    const double left = std::chrono::duration<double, std::milli>(until - Clock::now()).count();
    if (left <= 0.0) return 0;
    state.frWait(offsetof(FrameRecord, ack_wake), seen, left);
  }
}

int peach_frame_await_producer(uint32_t producer_id, uint64_t frame_number, double timeout_ms) {
  return awaitProducer(producer_id, frame_number, timeout_ms, false);
}

uint32_t peach_frame_app_progress(uint64_t frame_number) {
  using peach::animation::FrameRecord;
  using peach::animation::kProducerApp;
  const auto& state = peach::animation::clockState();
  const auto& rec = state.record();
  const uint32_t mask =
      state.frLoadU32(offsetof(FrameRecord, registered_mask), rec.registered_mask);
  if ((mask & (1u << kProducerApp)) == 0u) return 0u;
  if (state.frLoadU64(offsetof(FrameRecord, answered) + kProducerApp * sizeof(uint64_t),
                      rec.answered[kProducerApp]) >= frame_number)
    return 0u;
  const uint64_t word = state.frLoadU64(offsetof(FrameRecord, app_stage), rec.app_stage);
  return (word >> 8) == frame_number ? static_cast<uint32_t>(word & 0xffu)
                                     : peach::animation::kAppStageNotEntered;
}

uint32_t peach_frame_late_count() {
  using peach::animation::FrameRecord;
  const auto& state = peach::animation::clockState();
  return state.frLoadU32(offsetof(FrameRecord, late_count), state.record().late_count);
}

EMSCRIPTEN_KEEPALIVE void peach_frame_note_late(uint32_t, uint64_t, uint64_t) {
  using peach::animation::FrameRecord;
  auto& state = peach::animation::clockState();
  state.frAddU32(offsetof(FrameRecord, late_count), state.record().late_count, 1u);
}

EMSCRIPTEN_KEEPALIVE void peach_frame_end_present(uint64_t frame_number) {
  using peach::animation::FrameRecord;
  auto& state = peach::animation::clockState();
  state.frStoreU64(offsetof(FrameRecord, present_number), state.record().present_number,
                   frame_number);
}

EMSCRIPTEN_KEEPALIVE int peach_frame_request(uint32_t reason) {
  using peach::animation::FrameRecord;
  if (reason == peach::animation::kDemandNone) return 0;
  auto& state = peach::animation::clockState();
  auto& rec = state.record();
  const uint32_t prev =
      state.frOrU32(offsetof(FrameRecord, demand_reasons), rec.demand_reasons, reason);
  if (prev == peach::animation::kDemandNone) {
    state.frSignal(offsetof(FrameRecord, demand_wake), rec.demand_wake);
    return 1;
  }
  return 0;
}

EMSCRIPTEN_KEEPALIVE uint32_t peach_frame_has_demand(void) {
  using peach::animation::FrameRecord;
  const auto& state = peach::animation::clockState();
  return state.frLoadU32(offsetof(FrameRecord, demand_reasons), state.record().demand_reasons);
}

EMSCRIPTEN_KEEPALIVE uint64_t peach_frame_number(void) {
  using peach::animation::FrameRecord;
  if (peach::hasActiveFrameClock()) return peach::currentFrameNumber();
  const auto& state = peach::animation::clockState();
  return state.frLoadU64(offsetof(FrameRecord, frame_number), state.record().frame_number);
}

EMSCRIPTEN_KEEPALIVE double peach_frame_time_ms(void) {
  return peach::animation::activeFrameTimeOrFallback();
}

EMSCRIPTEN_KEEPALIVE double peach_frame_next_due_ms(void) {
  using peach::animation::FrameRecord;
  const auto& state = peach::animation::clockState();
  return FrameRecord::bitsToDouble(
      state.frLoadU64(offsetof(FrameRecord, next_due_bits), state.record().next_due_bits));
}

EMSCRIPTEN_KEEPALIVE int32_t peach_frame_snapshot(uint64_t* out_frame_number,
                                                  double* out_display_time_ms) {
  uint64_t n = 0;
  double t = NAN;
  const bool valid = peach::animation::clockState().frReadSnapshot(n, t);
  if (out_frame_number) *out_frame_number = n;
  if (out_display_time_ms) *out_display_time_ms = t;
  return valid ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE const double* peach_frame_read_snapshot(void) {
  static double out[2] = {0.0, NAN};
  uint64_t n = 0;
  double t = NAN;
  peach::animation::clockState().frReadSnapshot(n, t);
  out[0] = static_cast<double>(n);
  out[1] = t;
  return out;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_frame_request_callback(int32_t callback_id, int32_t delay_ticks,
                                                        int32_t flags) {
  if (callback_id <= 0) return 0;
  auto& state = peach::animation::clockState();
  const int32_t handle = state.next_app_cb_handle++;
  state.app_callbacks.push_back(peach::animation::PendingAppCallback{
      handle, callback_id, std::max<int32_t>(0, delay_ticks), flags});
  peach_frame_request(peach::animation::kDemandAppCallback);
  return handle;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_frame_cancel_callback(int32_t handle) {
  if (handle <= 0) return 0;
  auto& list = peach::animation::clockState().app_callbacks;
  const auto it = std::find_if(list.begin(), list.end(),
                               [handle](const auto& cb) { return cb.handle == handle; });
  if (it == list.end()) return 0;
  list.erase(it);
  return 1;
}

EMSCRIPTEN_KEEPALIVE int32_t* peach_frame_callback_buffer(void) {
  static int32_t buffer[256];
  return buffer;
}

EMSCRIPTEN_KEEPALIVE double* peach_anim_scalar_buffer(void) {
  // [0..767]: step output triples (id, value, finished); [768..1023]: start_scalar easing LUT.
  static double buffer[256 * 3 + 256];
  return buffer;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_frame_drain_callbacks(double, int32_t* out_ids,
                                                       int32_t max_count) {
  if (!out_ids && max_count == 0) {
    auto& depth = peach::animation::appCallbackDepth;
    if (depth != 0) --depth;
    return 0;
  }
  auto& list = peach::animation::clockState().app_callbacks;
  int32_t written = 0;
  size_t retained = 0;
  for (size_t i = 0; i < list.size(); ++i) {
    auto& entry = list[i];
    if (entry.remaining_ticks > 0) --entry.remaining_ticks;
    if (entry.remaining_ticks == 0 && out_ids && written < max_count) {
      out_ids[written++] = entry.callback_id;
    } else {
      if (retained != i) list[retained] = entry;
      ++retained;
    }
  }
  list.resize(retained);
  if (retained != 0) peach_frame_request(peach::animation::kDemandAppCallback);
  if (written > 0) ++peach::animation::appCallbackDepth;
  return written;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_anim_start_scalar(int32_t kind, double from, double to,
                                                   double duration_ms, double delay_ms,
                                                   double velocity, double deceleration,
                                                   double stiffness, double damping, double mass,
                                                   double rest_disp, double rest_speed,
                                                   int32_t flags, const double* easing_lut,
                                                   int32_t lut_len) {
  auto& state = peach::animation::clockState();
  peach::animation::ScalarDrive drive{};
  drive.id = state.next_scalar_id++;
  drive.kind = kind;
  drive.from = from;
  drive.to = to;
  drive.duration_ms = std::isfinite(duration_ms) ? std::max(0.0, duration_ms) : 500.0;
  drive.delay_ms = std::isfinite(delay_ms) ? std::max(0.0, delay_ms) : 0.0;
  drive.delay_done = drive.delay_ms <= 0.0;
  drive.velocity = std::isfinite(velocity) ? velocity : 0.0;
  drive.deceleration =
      (std::isfinite(deceleration) && deceleration > 0.0 && deceleration < 1.0) ? deceleration
                                                                              : 0.998;
  drive.last_value = from;
  drive.background_playback = (flags & 2) != 0;
  if (kind == peach::animation::kScalarSpring) {
    drive.stiffness = stiffness;
    drive.damping = damping;
    drive.mass = mass;
    peach_spring::Input in{};
    in.stiffness = stiffness;
    in.damping = damping;
    in.mass = mass;
    in.bounciness = NAN;
    in.speed = NAN;
    in.tension = NAN;
    in.friction = NAN;
    in.velocity = drive.velocity;
    in.overshootClamping = (flags & 1) ? 1.0 : 0.0;
    in.restDisplacementThreshold = rest_disp;
    in.restSpeedThreshold = rest_speed;
    in.restVelocityThreshold = NAN;
    in.uikitRestEpsilon = NAN;
    in.animationKitScalarEpsilon = NAN;
    drive.spring = peach_spring::resolve(in);
    drive.spring_clock = {0.0, NAN, drive.spring.initialVelocity};
  }
  if (easing_lut && lut_len >= 2) {
    const int32_t capped = std::min<int32_t>(lut_len, 256);
    drive.easing_lut.assign(easing_lut, easing_lut + capped);
  }
  const int32_t id = drive.id;
  state.scalars.push_back(std::move(drive));
  peach_frame_request(peach::animation::kDemandAnimation);
  return id;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_anim_stop_scalar(int32_t drive_id) {
  if (drive_id <= 0) return 0;
  auto& scalars = peach::animation::clockState().scalars;
  const auto it = std::find_if(scalars.begin(), scalars.end(),
                               [drive_id](const auto& d) { return d.id == drive_id; });
  if (it == scalars.end()) return 0;
  scalars.erase(it);
  return 1;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_anim_step_scalars(double display_time_ms, double* out_triples,
                                                   int32_t max_entries) {
  auto& state = peach::animation::clockState();
  auto& scalars = state.scalars;
  if (scalars.empty() || !out_triples || max_entries <= 0) return 0;
  const size_t n = scalars.size();
  const size_t start = state.scalar_cursor % n;
  auto& kept = state.scalars_scratch;
  kept.clear();
  if (kept.capacity() < n) kept.reserve(n);
  int32_t written = 0;
  bool has_unserved = false;
  size_t first_unserved = 0;

  for (size_t k = 0; k < n; ++k) {
    auto& d = scalars[(start + k) % n];
    if (written >= max_entries) {
      if (!has_unserved) {
        has_unserved = true;
        first_unserved = kept.size();
      }
      kept.push_back(std::move(d));
      continue;
    }
    if (d.stopped) {
      out_triples[written * 3 + 0] = static_cast<double>(d.id);
      out_triples[written * 3 + 1] = d.last_value;
      out_triples[written * 3 + 2] = 2.0;
      written++;
      continue;
    }
    if (std::isnan(d.started_at)) {
      d.started_at = display_time_ms;
      if (d.delay_done) d.phase_started_at = display_time_ms;
    }
    if (!d.delay_done) {
      if (display_time_ms - d.started_at < d.delay_ms) {
        kept.push_back(std::move(d));
        continue;
      }
      d.delay_done = true;
      d.phase_started_at = display_time_ms;
      if (d.kind == peach::animation::kScalarDelay) {
        out_triples[written * 3 + 0] = static_cast<double>(d.id);
        out_triples[written * 3 + 1] = 0.0;
        out_triples[written * 3 + 2] = 1.0;
        written++;
        continue;
      }
    }

    double next = d.to;
    bool finished = false;
    if (d.kind == peach::animation::kScalarDelay) {
      finished = (display_time_ms - d.started_at) >= d.delay_ms;
      if (!finished) {
        kept.push_back(std::move(d));
        continue;
      }
      next = 0.0;
    } else if (d.kind == peach::animation::kScalarTiming) {
      if (d.duration_ms <= 0.0) {
        next = d.to;
        finished = true;
      } else {
        const double progress = std::clamp((display_time_ms - d.phase_started_at) / d.duration_ms,
                                           0.0, 1.0);
        const double eased = peach::animation::sampleEasingLut(d.easing_lut, progress);
        next = d.from + eased * (d.to - d.from);
        finished = progress >= 1.0;
      }
    } else if (d.kind == peach::animation::kScalarSpring) {
      const auto sample = peach_spring::step(d.spring, d.spring.initialVelocity, d.from, d.to,
                                             d.spring_clock, display_time_ms);
      const bool unstable = !std::isfinite(sample.value);
      next = unstable ? d.to : sample.value;
      finished = sample.done || unstable;
      if (finished) next = d.to;
    } else if (d.kind == peach::animation::kScalarDecay) {
      const double elapsed = std::max(0.0, display_time_ms - d.phase_started_at);
      const double friction = 1.0 - d.deceleration;
      next = d.from + (d.velocity / friction) * (1.0 - std::exp(-friction * elapsed));
      finished = !std::isfinite(next) || std::abs(d.velocity) == 0.0 ||
                 (d.sampled && elapsed > 0.0 && std::abs(d.last_value - next) < 0.1);
      if (!std::isfinite(next)) next = d.last_value;
      d.sampled = true;
    }
    d.last_value = next;
    out_triples[written * 3 + 0] = static_cast<double>(d.id);
    out_triples[written * 3 + 1] = next;
    out_triples[written * 3 + 2] = finished ? 1.0 : 0.0;
    written++;
    if (!finished) kept.push_back(std::move(d));
  }

  scalars.swap(kept);
  state.scalar_cursor = scalars.empty() ? 0 : (has_unserved ? first_unserved : 0);
  if (!scalars.empty()) {
    peach_frame_request(peach::animation::kDemandAnimation);
  }
  return written;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_anim_has_active_scalars(void) {
  const auto& state = peach::animation::clockState();
  return (!state.scalars.empty() || !state.app_callbacks.empty()) ? 1 : 0;
}

}  // extern "C"

namespace peach::animation {
void awaitUiInput(uint64_t frameNumber) {
  const bool realtime = peach_frame_mode() == kFrameModeRealtime;
  awaitProducer(kProducerUi, frameNumber, realtime ? 4.0 : 5000.0, realtime);
}

void releaseUiInput(uint64_t frameNumber) {
  auto& state = clockState();
  state.frStoreU64(kUiInputOffset, state.local_ui_input, frameNumber);
  signalProducerProgress();
}

void signalProducerProgress() {
  auto& state = clockState();
  state.frSignal(offsetof(FrameRecord, ack_wake), state.record().ack_wake);
}
}  // namespace peach::animation
