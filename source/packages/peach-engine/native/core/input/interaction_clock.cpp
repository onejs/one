#include "interaction_clock.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace peach::input {
namespace { constexpr double missing = std::numeric_limits<double>::quiet_NaN(); }

double InteractionClock::grid(double ms) { return std::floor(ms * 1024 + 0.5) / 1024; }
double InteractionClock::guest_now(double host_now) const {
  return anchor_ ? *anchor_ + advanced_ : host_now - frozen_duration_;
}
double InteractionClock::remaining(const Timer& timer) const {
  const double elapsed = frame_ && timer.frame ? (frame_->index - *timer.frame) * frame_->duration : 0;
  return timer.frozen_due.value_or(0) - timer.manual - elapsed;
}

bool InteractionClock::advance(double delta, double cadence, double frame, double duration, double step) {
  if (!freezes_ || !anchor_ || (std::isnan(cadence) && !(delta > 0))) return false;
  bool manual = std::isnan(cadence);
  if (!manual) {
    if (!frame_ || frame_->cadence != cadence) {
      for (auto& [id, timer] : timers_) {
        if (!timer.frozen_due) continue;
        timer.frozen_due = remaining(timer);
        timer.manual = 0;
        timer.frame = frame;
      }
      delta = step;
      manual = true;
    } else delta = (frame - frame_->index) * duration;
    frame_ = {cadence, frame, duration};
  }
  if (!(delta > 0)) return false;
  if (manual) for (auto& [id, timer] : timers_) if (timer.frozen_due) timer.manual += delta;
  if (read_) *read_ += delta;
  advanced_ += delta;
  if (interactions_) authored_ = std::max(authored_.value_or(guest_now(0)), guest_now(0));
  return true;
}

double InteractionClock::call(Operation op, double host_now, double a, double b, double c, double d, double e) {
  switch (op) {
    case kRead: {
      const double now = std::max(active_timer_.value_or(authored_.value_or(guest_now(host_now))),
                                  read_.value_or(-std::numeric_limits<double>::infinity()));
      read_ = now + (!active_timer_ && callbacks_ > 0 ? 0.01 : 0);
      return now;
    }
    case kEnter:
      if (!interactions_++) authored_ = guest_now(host_now);
      break;
    case kLeave:
      if (--interactions_ == 0) {
        if (authored_) {
          const double elapsed = grid(std::max(0.0, guest_now(host_now) - *authored_));
          frozen_duration_ += elapsed;
          if (anchor_ && elapsed > 0) {
            *anchor_ -= elapsed;
            for (auto& [id, timer] : timers_) if (timer.frozen_due) *timer.frozen_due += elapsed;
          }
        }
        authored_.reset();
      }
      break;
    case kCallback: callbacks_ += int(a); break;
    case kFreeze:
      if (++freezes_ == 1) {
        anchor_ = grid(guest_now(host_now));
        advanced_ = 0;
        frame_.reset();
        for (auto& [id, timer] : timers_) {
          if (timer.interval) timer.due = authored_.value_or(*anchor_) + timer.delay;
          timer.frozen_due = timer.due - *anchor_;
          timer.manual = 0;
          timer.frame.reset();
        }
      }
      return freezes_ == 1;
    case kUnfreeze:
      if (--freezes_ > 0 || !anchor_) return 0;
      {
        const double paused = guest_now(host_now);
        anchor_.reset();
        frozen_duration_ = host_now - paused;
        for (auto& [id, timer] : timers_) {
          if (!timer.frozen_due) continue;
          timer.due = paused + remaining(timer);
          timer.frozen_due.reset();
          timer.frame.reset();
        }
      }
      return 1;
    case kFrozen: return freezes_ > 0;
    case kAdvance: return advance(a, b, c, d, e);
    case kSchedule: {
      const double delay = a ? std::max(1.0, b) : b;
      const double at = active_timer_.value_or(authored_.value_or(guest_now(host_now)));
      const int id = next_timer_--;
      timers_.emplace(id, Timer{a != 0, at + delay, delay,
        anchor_ ? std::optional<double>(at - guest_now(host_now) + delay) : std::nullopt,
        frame_ ? std::optional<double>(frame_->index) : std::nullopt, 0});
      return id;
    }
    case kClear: timers_.erase(int(a)); break;
    case kDue: { const auto it = timers_.find(int(a)); return it == timers_.end() ? missing : it->second.due; }
    case kKind: { const auto it = timers_.find(int(a)); return it == timers_.end() ? -1 : it->second.interval; }
    case kDelay: {
      const auto it = timers_.find(int(a));
      return it == timers_.end() ? missing : std::max(0.0, it->second.due - (interactions_ ? authored_.value_or(guest_now(host_now)) : guest_now(host_now)));
    }
    case kNext: {
      int found = 0;
      double earliest = 0;
      // handles descend; reverse traversal preserves insertion order at a tie.
      for (auto it = timers_.rbegin(); it != timers_.rend(); ++it) {
        const auto& [id, timer] = *it;
        if (id <= b || (c && !timer.frozen_due)) continue;
        const double due = c ? remaining(timer) : timer.due;
        if (due <= a && (!found || due < earliest)) { found = id; earliest = due; }
      }
      return found;
    }
    case kBeginTimer: {
      const auto it = timers_.find(int(a));
      if (it == timers_.end() || it->second.due != b) return 0;
      timer_stack_.push_back(active_timer_);
      if (c) active_timer_ = guest_now(host_now);
      auto& timer = it->second;
      if (timer.interval) {
        timer.due = active_timer_.value_or(b) + timer.delay;
        if (anchor_) {
          timer.frozen_due = timer.delay;
          timer.manual = 0;
          timer.frame = frame_ ? std::optional<double>(frame_->index) : std::nullopt;
        }
      } else timers_.erase(it);
      if (interactions_) {
        authored_ = std::max(authored_.value_or(b), b);
        active_timer_ = authored_;
      }
      return 1;
    }
    case kEndTimer:
      active_timer_ = timer_stack_.back();
      timer_stack_.pop_back();
      break;
    case kBarrier: return next_timer_;
    case kInteracting: return interactions_ > 0;
  }
  return 0;
}

void InteractionClock::arm(Host& host, int id, double barrier) {
  if (freezes_ || !timers_.count(id)) return;
  const double delay = barrier ? 0 : call(kDelay, host.timer(kHostNow), id);
  host.timer(kHostArm, id, delay, timers_.at(id).due, barrier);
}

bool InteractionClock::invoke(Host& host, int id, double due, bool frozen) {
  const double now = host.timer(kHostNow);
  const bool interval = call(kKind, now, id) == 1;
  if (!call(kBeginTimer, now, id, due, frozen)) return true;
  host.timer(kHostStop, id);
  const bool returned = host.timer(kHostInvoke, id, interval);
  call(kEndTimer, now);
  if (interval) arm(host, id);
  return returned;
}

void InteractionClock::deliver(Host& host, int id, double due, double barrier) {
  const auto timer = timers_.find(id);
  if (timer == timers_.end() || timer->second.due != due || freezes_) return;
  host.timer(kHostStop, id);
  if (!interactions_) {
    invoke(host, id, due, false);
    return;
  }
  if (!barrier) barrier = next_timer_;
  for (int turns = 0; turns < 10000; ++turns) {
    const int next = int(call(kNext, 0, due, barrier, false));
    if (!next) return;
    const auto selected = timers_.at(next);
    if (!invoke(host, next, selected.due, false)) return;
    if (!selected.interval) {
      arm(host, id, barrier);
      return;
    }
    if (freezes_) return;
  }
  host.timer(kHostDidNotYield, 0, false);
}

double InteractionClock::run(Host& host, Operation op, double now, double a, double b, double c,
                             double d, double e) {
  switch (op) {
    case kDeliver: deliver(host, int(a), b, c); return 0;
    case kArm: arm(host, int(a)); return 0;
    case kClear:
      if (timers_.erase(int(a))) host.timer(kHostStop, int(a));
      return 0;
    case kFreeze:
      if (call(kFreeze, now))
        for (const auto& [id, timer] : timers_) host.timer(kHostStop, id);
      return 0;
    case kUnfreeze:
      if (call(kUnfreeze, now))
        for (auto it = timers_.rbegin(); it != timers_.rend(); ++it) arm(host, it->first);
      return 0;
    case kAdvance:
      if (!advance(a, b, c, d, e)) return 0;
      {
        const int barrier = next_timer_;
        for (int turns = 0; turns < 10000; ++turns) {
          const int id = int(call(kNext, 0, 0, barrier, true));
          if (!id || !invoke(host, id, timers_.at(id).due, true)) return 0;
        }
        host.timer(kHostDidNotYield, 0, true);
      }
      return 0;
    case kWaitStep: return std::min(16.0, a);
    default: return call(op, now, a, b, c, d, e);
  }
}

int InteractionClock::deliver_start(Host& host, double now, int id, double due, double barrier,
                                    double out[4]) {
  const auto timer = timers_.find(id);
  if (timer == timers_.end() || timer->second.due != due || freezes_) return 0;
  host.timer(kHostStop, id);
  if (!interactions_) {
    const bool interval = timer->second.interval;
    if (!call(kBeginTimer, now, id, due, false)) return 0;
    out[0] = id;
    out[1] = interval ? 1.0 : 0.0;
    out[2] = 0.0;
    out[3] = 0.0;
    return 1;
  }
  if (!barrier) barrier = next_timer_;
  return deliver_next(host, now, id, due, barrier, out);
}

int InteractionClock::deliver_next(Host& host, double now, int id, double due, double barrier,
                                   double out[4]) {
  const int next = int(call(kNext, 0, due, barrier, false));
  if (!next) return 0;
  const auto selected = timers_.at(next);
  if (!call(kBeginTimer, now, next, selected.due, false)) return 0;
  host.timer(kHostStop, next);
  out[0] = next;
  out[1] = selected.interval ? 1.0 : 0.0;
  out[2] = barrier;
  out[3] = !selected.interval ? double(id) : 0.0;
  return 1;
}

int InteractionClock::advance_start(double delta, double cadence, double frame, double duration,
                                    double step, double out[4]) {
  if (!advance(delta, cadence, frame, duration, step)) return 0;
  out[0] = next_timer_;
  out[1] = 0.0;
  out[2] = 0.0;
  out[3] = 0.0;
  return 1;
}

int InteractionClock::advance_next(Host& host, double now, double barrier, double out[4]) {
  const int id = int(call(kNext, 0, 0, barrier, true));
  if (!id) return 0;
  const auto selected = timers_.at(id);
  if (!call(kBeginTimer, now, id, selected.due, true)) return 0;
  host.timer(kHostStop, id);
  out[0] = id;
  out[1] = selected.interval ? 1.0 : 0.0;
  out[2] = barrier;
  out[3] = 0.0;
  return 1;
}

int InteractionClock::invoke_finish(Host& host, double now, int invoked_id, bool interval,
                                    int rearm_id, double barrier) {
  call(kEndTimer, now);
  if (interval) arm(host, invoked_id);
  if (rearm_id && !interval) {
    arm(host, rearm_id, barrier);
    return 0;
  }
  return freezes_ ? 0 : 1;
}

double AuthoredClock::timer(InteractionClock::HostAction action, int timer,
                            double a, double b, double c) {
  if (disposed_) return 0;
  if (action == InteractionClock::kHostInvoke && !a) timer_evaluations_.erase(timer);
  return host_.timer(action, timer, a, b, c);
}

void AuthoredClock::clear(int timer, double now) {
  clock_.run(*this, InteractionClock::kClear, now, timer, 0, 0, 0, 0);
  host_.timer(InteractionClock::kHostRelease, timer);
}

double AuthoredClock::run(int op, const Request& request, double* step_out) {
  if (disposed_) return op == kWaitStep ? -1 : 0;
  const auto [now, a, b, c, d, e] = request;
  using Op = InteractionClock::Operation;
  const auto run = [&](Op operation, double first = 0, double second = 0) {
    return clock_.run(*this, operation, now, first, second, 0, 0, 0);
  };
  double scratch[4]{};
  double* out = step_out ? step_out : scratch;
  switch (op) {
    case kDeliverStart: {
      const int status = clock_.deliver_start(*this, now, int(a), b, c, out);
      if (status == 1 && out[1] == 0.0) timer_evaluations_.erase(int(out[0]));
      return status;
    }
    case kDeliverNext: {
      const int status = clock_.deliver_next(*this, now, int(a), b, c, out);
      if (status == 1 && out[1] == 0.0) timer_evaluations_.erase(int(out[0]));
      return status;
    }
    case kAdvanceStart:
      return clock_.advance_start(a, b, c, d, e, out);
    case kAdvanceNext: {
      const int status = clock_.advance_next(*this, now, a, out);
      if (status == 1 && out[1] == 0.0) timer_evaluations_.erase(int(out[0]));
      return status;
    }
    case kInvokeFinish:
      return clock_.invoke_finish(*this, now, int(a), b != 0.0, int(c), d);
    case kWall:
      return std::floor(wall_origin_ + (run(Op::kRead) - monotonic_origin_));
    case kFreezeToken: {
      const unsigned token = ++next_freeze_;
      freezes_.insert(token);
      run(Op::kFreeze);
      return token;
    }
    case kUnfreezeToken:
      if (freezes_.erase(unsigned(a))) run(Op::kUnfreeze);
      return 0;
    case kSchedule: {
      const int timer = int(run(Op::kSchedule, a, std::max(0.0, b)));
      timer_evaluations_.emplace(timer, evaluation_);
      return timer;
    }
    case kClear:
      if (!timer_evaluations_.erase(int(a))) return 0;
      clear(int(a), now);
      return 1;
    case kRetire: {
      const unsigned lease = a;
      if (!leases_.erase(lease)) return 0;
      if (evaluation_ == lease) evaluation_ = 0;
      for (auto at = timer_evaluations_.begin(); at != timer_evaluations_.end();) {
        if (at->second != lease) { ++at; continue; }
        const int timer = at->first;
        at = timer_evaluations_.erase(at);
        clear(timer, now);
      }
      return 0;
    }
    case kWaitStep: {
      if (!(a > 0)) return -1;
      const double step = run(Op::kWaitStep, a);
      run(Op::kAdvance, step, NAN);
      return a - step;
    }
    case kDispose:
      disposed_ = true;
      for (const auto& [timer, lease] : timer_evaluations_)
        host_.timer(InteractionClock::kHostStop, timer);
      timer_evaluations_.clear();
      return 0;
    case kCreateEvaluation:
      evaluation_ = ++next_evaluation_;
      leases_.insert(evaluation_);
      return evaluation_;
    case kUseEvaluation:
      if (leases_.count(unsigned(a))) evaluation_ = unsigned(a);
      return 0;
    default:
      return clock_.run(*this, Op(op), now, a, b, c, d, e);
  }
}

}  // namespace peach::input
