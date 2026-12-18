#pragma once

#include <map>
#include <optional>
#include <set>
#include <vector>

namespace peach::input {

class InteractionClock {
 public:
  enum Operation {
    kRead = 0, kEnter = 1, kLeave = 2, kCallback = 3, kFreeze = 4, kUnfreeze = 5,
    kFrozen = 6, kAdvance = 7, kSchedule = 8, kClear = 9, kDue = 10, kKind = 11,
    kDelay = 12, kNext = 13, kBeginTimer = 14, kEndTimer = 15, kBarrier = 16, kInteracting = 17,
    kDeliver = 18, kArm = 19, kWaitStep = 20,
  };
  enum HostAction { kHostNow, kHostArm, kHostStop, kHostInvoke, kHostDidNotYield, kHostRelease };
  class Host {
   public:
    virtual double timer(HostAction action, int id = 0, double a = 0, double b = 0,
                         double c = 0) = 0;
  };
  double run(Host& host, Operation op, double now, double a, double b, double c, double d, double e);
  int deliver_start(Host& host, double now, int id, double due, double barrier, double out[4]);
  int deliver_next(Host& host, double now, int id, double due, double barrier, double out[4]);
  int advance_start(double delta, double cadence, double frame, double duration, double step,
                    double out[4]);
  int advance_next(Host& host, double now, double barrier, double out[4]);
  int invoke_finish(Host& host, double now, int invoked_id, bool interval, int rearm_id,
                    double barrier);

 private:
  void arm(Host& host, int id, double barrier = 0);
  bool invoke(Host& host, int id, double due, bool frozen);
  void deliver(Host& host, int id, double due, double barrier);
  double call(Operation op, double host_now, double a = 0, double b = 0, double c = 0,
              double d = 0, double e = 0);

  struct Timer {
    bool interval;
    double due, delay;
    std::optional<double> frozen_due, frame;
    double manual = 0;
  };
  struct Frame { double cadence, index, duration; };
  double guest_now(double host_now) const;
  double remaining(const Timer& timer) const;
  bool advance(double delta, double cadence, double frame, double duration, double step);
  static double grid(double ms);
  std::map<int, Timer> timers_;
  int next_timer_ = -1, interactions_ = 0, callbacks_ = 0, freezes_ = 0;
  std::optional<double> authored_, active_timer_, read_, anchor_;
  std::optional<Frame> frame_;
  std::vector<std::optional<double>> timer_stack_;
  double advanced_ = 0, frozen_duration_ = 0;
};

class AuthoredClock final : private InteractionClock::Host {
 public:
  struct Request { double now, a, b, c, d, e; };
  enum Command {
    kWall = 21, kFreezeToken, kUnfreezeToken, kSchedule, kClear, kRetire,
    kWaitStep, kDispose, kCreateEvaluation, kUseEvaluation,
    kDeliverStart = 31, kAdvanceStart = 32, kAdvanceNext = 33, kInvokeFinish = 34,
    kDeliverNext = 35, kOutPtr = 36, kDisplayLink = 37, kZoomElapsed = 38,
  };

  AuthoredClock(InteractionClock::Host& host, double now, double wall)
      : host_(host), monotonic_origin_(now), wall_origin_(wall) {}
  double run(int op, const Request& request, double* step_out = nullptr);

 private:
  double timer(InteractionClock::HostAction action, int timer, double a, double b, double c) override;
  void clear(int timer, double now);

  InteractionClock::Host& host_;
  const double monotonic_origin_, wall_origin_;
  bool disposed_ = false;
  unsigned next_freeze_ = 0, next_evaluation_ = 0, evaluation_ = 0;
  InteractionClock clock_;
  std::set<unsigned> freezes_, leases_;
  std::map<int, unsigned> timer_evaluations_;
};

}  // namespace peach::input
