#ifndef PEACH_ANIMATION_FRAME_RECORD_H_
#define PEACH_ANIMATION_FRAME_RECORD_H_

// Shared 128-byte atomic frame record for the One Frame Loop.
// Written solely by the display tick owner (compositor worker rAF in browser,
// CVDisplayLink on macOS, or deterministic driver in capture/replay/tests).
// Read by every producer (app worker, shell worker, widgets), animation,
// gesture, layout, and paint step in frame N.
//
// Cache line 0 (bytes 0..63): written by tick owner on tick N.
// Cache line 1 (bytes 64..127): written by producers and demand requesters.

#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace peach::animation {

inline constexpr uint32_t kFrameRecordMagic = 0x5046524Du;  // 'PFRM'
inline constexpr uint32_t kFrameRecordVersion = 1u;
inline constexpr uint32_t kFrameRecordBytes = 128u;

enum FrameMode : uint32_t {
  kFrameModeRealtime = 0u,       // deadline applies; late commits show in N+1
  kFrameModeDeterministic = 1u,  // no deadline; compositor waits for every producer to answer N
};

enum FrameDemandReason : uint32_t {
  kDemandNone = 0u,
  kDemandInput = 1u << 0,
  kDemandAnimation = 1u << 1,
  kDemandScroll = 1u << 2,
  kDemandReactCommit = 1u << 3,
  kDemandLayout = 1u << 4,
  kDemandPaint = 1u << 5,
  kDemandShellChrome = 1u << 6,
  kDemandAppCallback = 1u << 7,
  kDemandTransition = 1u << 8,
  kDemandExternal = 1u << 9,
  kDemandLaunchZoom = 1u << 10,
  kDemandCompositorMotion = 1u << 11,
};

enum FrameProducerId : uint32_t {
  kProducerApp = 0u,
  kProducerShell = 1u,
  kProducerWidget = 2u,
  kProducerUi = 3u,
  kMaxFrameProducers = 4u,
};

// where the app producer is inside its tick, so a reader on another worker can name the
// stage of a frame it never answered (FrameRecord::app_stage holds frame << 8 | stage)
enum AppProducerStage : uint32_t {
  kAppStageInput = 1u,
  kAppStageControllers = 2u,
  kAppStageDrivers = 3u,
  kAppStageScroll = 4u,
  kAppStageDisplayFrames = 5u,
  kAppStageHostStep = 6u,
  kAppStageLayout = 7u,
  kAppStageOneFrames = 8u,
  kAppStageAnswered = 9u,
  kAppStageNotEntered = 255u,
};

struct alignas(64) FrameRecord {
  // Cache line 0 (bytes 0..63): tick owner writes, all workers read.
  std::atomic<uint32_t> magic{kFrameRecordMagic};
  std::atomic<uint32_t> version{kFrameRecordVersion};
  std::atomic<uint32_t> mode{kFrameModeRealtime};
  std::atomic<uint32_t> registered_mask{0u};
  std::atomic<uint64_t> frame_number{0u};
  std::atomic<uint64_t> display_time_bits{0u};
  std::atomic<uint64_t> deadline_bits{0u};
  std::atomic<uint64_t> interval_bits{0u};
  std::atomic<uint32_t> tick_wake{0u};
  // Even-odd seqlock sequence guarding coherent (frame_number, display_time_bits) snapshots.
  std::atomic<uint32_t> publish_seq{0u};
  std::atomic<uint64_t> present_number{0u};

  // Cache line 1 (bytes 64..127): producers & demand requesters write, tick owner reads.
  std::atomic<uint32_t> demand_reasons{kDemandNone};
  std::atomic<uint32_t> demand_wake{0u};
  std::atomic<uint32_t> ack_wake{0u};
  std::atomic<uint32_t> late_count{0u};
  std::atomic<uint64_t> answered[kMaxFrameProducers]{};
  std::atomic<uint64_t> next_due_bits{0x7ff8000000000000ULL};  // quiet NaN
  std::atomic<uint64_t> app_stage{0u};

  static uint64_t doubleToBits(double v) noexcept { return std::bit_cast<uint64_t>(v); }
  static double bitsToDouble(uint64_t bits) noexcept { return std::bit_cast<double>(bits); }

  double loadDisplayTimeMs() const noexcept {
    return bitsToDouble(display_time_bits.load(std::memory_order_acquire));
  }
  double loadDeadlineMs() const noexcept {
    return bitsToDouble(deadline_bits.load(std::memory_order_acquire));
  }
  double loadIntervalMs() const noexcept {
    return bitsToDouble(interval_bits.load(std::memory_order_acquire));
  }
  double loadNextDueMs() const noexcept {
    return bitsToDouble(next_due_bits.load(std::memory_order_acquire));
  }

  void storeNextDueMs(double due_ms) noexcept {
    next_due_bits.store(doubleToBits(due_ms), std::memory_order_release);
  }

  void mergeNextDueMs(double candidate_ms) noexcept {
    if (!std::isfinite(candidate_ms)) return;
    uint64_t cur_bits = next_due_bits.load(std::memory_order_acquire);
    for (;;) {
      const double cur = bitsToDouble(cur_bits);
      if (std::isfinite(cur) && cur <= candidate_ms) return;
      const uint64_t next_bits = doubleToBits(candidate_ms);
      if (next_due_bits.compare_exchange_weak(cur_bits, next_bits, std::memory_order_acq_rel,
                                              std::memory_order_acquire)) {
        return;
      }
    }
  }
};

static_assert(sizeof(FrameRecord) == kFrameRecordBytes, "FrameRecord must be 128 bytes");

// what follows the record in its shared page. the guest and display clocks occupy bytes 128
// through 191 (guest-clock.ts). a host that copies the page between processes copies
// kFramePageBytes of it, so a new field goes before that and moves it (wire.js FRAME_PAGE_WORDS).
inline constexpr size_t kStatusBackdropOffset = kFrameRecordBytes + 64;
inline constexpr size_t kKeyboardShownOffset = kStatusBackdropOffset + sizeof(uint64_t);
inline constexpr size_t kUiInputOffset = kKeyboardShownOffset + 2 * sizeof(uint64_t);
// the five-word paired display header starts at 224. its targets start at index
// one (byte 272), leaving the baseline word at 264 for the shell pan.
inline constexpr size_t kShellDragStartOffset = kUiInputOffset + 6 * sizeof(uint64_t);
static_assert(kShellDragStartOffset == 264);
inline constexpr size_t kFramePageBytes = kShellDragStartOffset + sizeof(uint64_t);
static_assert(offsetof(FrameRecord, frame_number) == 16);
static_assert(offsetof(FrameRecord, display_time_bits) == 24);
static_assert(offsetof(FrameRecord, deadline_bits) == 32);
static_assert(offsetof(FrameRecord, interval_bits) == 40);
static_assert(offsetof(FrameRecord, tick_wake) == 48);
static_assert(offsetof(FrameRecord, publish_seq) == 52);
static_assert(offsetof(FrameRecord, present_number) == 56);
static_assert(offsetof(FrameRecord, demand_reasons) == 64);
static_assert(offsetof(FrameRecord, demand_wake) == 68);
static_assert(offsetof(FrameRecord, ack_wake) == 72);
static_assert(offsetof(FrameRecord, late_count) == 76);
static_assert(offsetof(FrameRecord, answered) == 80);
static_assert(offsetof(FrameRecord, next_due_bits) == 112);

}  // namespace peach::animation

#endif  // PEACH_ANIMATION_FRAME_RECORD_H_
