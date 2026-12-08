#ifndef PEACH_CORE_TRACE_H_
#define PEACH_CORE_TRACE_H_

// native debug traces: one ring of fixed records per module, written only
// for the channels javascript enabled, so a disabled site costs one mask
// test. javascript decodes the records by channel and kind (see
// src/engine/native-trace.ts) and reads them through `peach debug recent`.
// the ring has no platform dependency; the host installs the clock.

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace peach_trace {

enum Channel : uint32_t {
  kTxn = 1u << 0,
  kDrive = 1u << 1,
  kKernel = 1u << 2,
  kScroll = 1u << 3,
  kWalk = 1u << 4,
  kArena = 1u << 5,
};

struct Record {
  double t;
  uint32_t seq;
  uint16_t channel;
  uint16_t kind;
  int32_t i[8];
  double d[2];
};
static_assert(sizeof(Record) == 64, "javascript decodes 64 byte records");

// txn kinds. a refusal's first integer is its Refusal
enum TxnKind : uint16_t { kCommit = 1, kLink = 2, kUnlink = 3, kRelease = 4, kRefused = 5 };

// drive kinds: a drive's creation, each step, its drop, and each presentation
// entry the step moved
enum DriveKind : uint16_t { kDriveCreate = 1, kDriveStep = 2, kDriveDrop = 3, kEntry = 4 };

// kernel kinds: an expression program's run, and an entry value's kernel
enum KernelKind : uint16_t { kProgramRun = 1, kGraphRun = 2 };

// scroll kinds: a drag claim, each candidate it weighed with the outcome, a
// momentum run's start and each step
enum ScrollKind : uint16_t { kClaim = 1, kCandidate = 2, kMomentumBegin = 3, kMomentumStep = 4 };
// arena kinds: a recognizer's state change, the arbitrator's decision on
// it, a cancellation, and a competitor a winner cancels
enum ArenaKind : uint16_t { kTransition = 1, kDecision = 2, kCancel = 3, kLost = 4 };
// what the arbitrator did with a recognizer's event
enum ArenaDecision : int32_t {
  kUngraphed = 1,
  kBeganShown = 2,
  kSuppressed = 3,
  kBuffered = 4,
  kWaiterTerminal = 5,
  kBlockerWon = 6,
  kAwaitsBlocker = 7,
  kWon = 8,
  kShown = 9,
};

// walk kinds: one paint walk's summary
enum WalkKind : uint16_t { kWalkRun = 1 };

// a drag candidate's outcome in a claim
enum CandidateOutcome : int32_t {
  kDisabled = 1,
  kNoOrigin = 2,
  kWithinTapSlop = 3,
  kAdmissionPending = 4,
  kOffAxis = 5,
  kYieldsAtEdge = 6,
  kClaimed = 7,
};

// why a core transaction refused, one per check, so a refusal names the
// broken invariant rather than its status
enum Refusal : int32_t {
  kStaleHandle = 1,
  kOtherSurface = 2,
  kNodeGone = 3,
  kParentGone = 5,
  kParentLeaf = 6,
  kSiblingNotChild = 7,
  kCycle = 8,
  kRootInvalid = 9,
  kOrphaned = 10,
  kBadKind = 11,
  kPayloadTooLarge = 12,
};

constexpr size_t kCapacity = 8192;

inline uint32_t mask = 0;
inline double (*clock)() = nullptr;
inline std::vector<Record> ring;
inline uint32_t written = 0;
// the last refusal, kept whether or not a channel is on, so an error can name
// its cause; only the failure path writes it
inline Record refusal{};

// a build with no client that sets the mask compiles every channel off
#ifndef PEACH_CORE_TRACE
#define PEACH_CORE_TRACE 1
#endif
inline bool on(Channel channel) { return PEACH_CORE_TRACE && (mask & channel) != 0; }

inline void setMask(uint32_t next) {
  mask = next;
  if (next && ring.empty()) ring.resize(kCapacity);
}

inline Record& push(Channel channel, uint16_t kind) {
  Record& record = ring[written % kCapacity];
  record = Record{};
  record.t = clock ? clock() : 0;
  record.seq = written++;
  record.channel = static_cast<uint16_t>(__builtin_ctz(channel));
  record.kind = kind;
  return record;
}

}  // namespace peach_trace

#endif
