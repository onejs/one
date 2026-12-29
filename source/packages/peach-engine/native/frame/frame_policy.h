#ifndef PEACH_SHELL_FRAME_POLICY_H_
#define PEACH_SHELL_FRAME_POLICY_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace peach::runtime {
struct FrameDeadline {
  double nowSec = 0, targetSec = 0, intervalSec = 0;
  bool committed = false;
};

class Scheduler {
public:
  using FrameClock = bool (*)(FrameDeadline&);
private:
  struct Task { uint32_t id; double expires; int priority; bool live = true; bool continued = false; };
  struct Scope { uint32_t task; int priority; double deadline; double expires; };
  std::vector<Task> heap;
  std::vector<Scope> scopes;
  uint32_t next = 1, current = 0;
  int priority = 3, generation = 0;
  bool active = false;
  const double sliceMs;
  const FrameClock frameClock;
  double sliceDeadline = INFINITY;
  double deadline = INFINITY;
  double expires = INFINITY;
  double frameDelay = 0;

  static bool precedes(const Task& a, const Task& b) {
    return a.expires < b.expires || (a.expires == b.expires && a.id < b.id);
  }
  void pop() {
    const auto last = heap.back();
    heap.pop_back();
    if (heap.empty()) return;
    size_t at = 0;
    while (at * 2 + 1 < heap.size()) {
      auto child = at * 2 + 1;
      if (child + 1 < heap.size() && precedes(heap[child + 1], heap[child])) ++child;
      if (!precedes(heap[child], last)) break;
      heap[at] = heap[child];
      at = child;
    }
    heap[at] = last;
  }
public:
  explicit Scheduler(double sliceMs = 16, FrameClock frameClock = nullptr)
      : sliceMs(sliceMs), frameClock(frameClock) {}

  uint32_t schedule(int level, double now) {
    static constexpr double timeouts[] = {0, 0, 250, 5000, 10000, 300000};
    const Task task{next++, now + timeouts[level], level};
    auto at = heap.size();
    heap.push_back(task);
    while (at > 0) {
      const auto parent = (at - 1) / 2;
      if (!precedes(task, heap[parent])) break;
      heap[at] = heap[parent];
      at = parent;
    }
    heap[at] = task;
    return task.id;
  }
  void cancel(uint32_t id) {
    for (auto& task : heap) if (task.id == id) { task.live = false; return; }
  }
  uint32_t select() {
    while (!heap.empty() && !heap.front().live) pop();
    return heap.empty() ? 0 : heap.front().id;
  }
  uint32_t latest() const { return next - 1; }
  // the next task has had a turn already
  bool continues() { return select() && heap.front().continued; }
  bool pending(uint32_t id) const {
    for (const auto& task : heap) if (task.id <= id && task.live) return true;
    return false;
  }
  int arm() {
    if (active) return -1;
    active = true;
    return generation;
  }
  int restart() {
    if (!select()) return -1;
    ++generation;
    active = true;
    return generation;
  }
  double begin(int expected, double sliceStart, bool mayDefer = false) {
    if (expected != generation) return -1;
    frameDelay = 0;
    if (!std::isnan(sliceStart)) {
      double budgetMs = sliceMs;
      FrameDeadline frame;
      if (frameClock && frameClock(frame) && frame.targetSec > 0 && frame.intervalSec > 0) {
        auto [now, target, interval, committed] = frame;
        if (target <= now) {
          const double elapsed = now - target;
          if (elapsed < interval * 3.0) {
            target += std::ceil((elapsed + 1e-6) / interval) * interval;
          } else {
            target = 0;
          }
        }
        if (target > now) {
          constexpr double kCommitMarginMs = 1.5;
          const double untilRefreshMs = (target - now) * 1000.0;
          const double remainingMs = untilRefreshMs - (committed ? 0 : kCommitMarginMs);
          budgetMs = remainingMs <= 0.5 ? 0.0 : std::min(sliceMs, remainingMs);
          if (mayDefer && budgetMs == 0) frameDelay = untilRefreshMs;
        }
      }
      sliceDeadline = sliceStart + budgetMs;
    }
    const auto id = select();
    if (!id) return 0;
    // the guest rearms after the display deadline without consuming a task.
    if (frameDelay > 0 && heap.front().priority >= 3 && heap.front().expires > sliceStart)
      return -2;
    scopes.push_back({current, priority, deadline, expires});
    current = id;
    priority = heap.front().priority;
    deadline = sliceDeadline;
    expires = heap.front().expires;
    heap.front().live = false;
    return id;
  }
  double delayToFrame() const { return frameDelay; }
  bool expired(double now) const { return expires <= now; }
  // of the running task's turn
  double remaining(double now) const { return deadline - now; }
  bool end(uint32_t id, bool continuation) {
    if (scopes.empty()) return false;
    bool queued = false;
    for (auto& task : heap) if (task.id == id) { task.live = task.continued = continuation; queued = true; break; }
    const auto scope = scopes.back();
    scopes.pop_back();
    current = scope.task;
    priority = scope.priority;
    deadline = scope.deadline;
    expires = scope.expires;
    return queued;
  }
  int after(int expected, double now) {
    if (expected != generation) return -1;
    if (!select()) { active = false; return 0; }
    return now < sliceDeadline ? 1 : 2;
  }
  int finish(int expected, int callback, double now) {
    const bool removed = (callback & 1) && !end(current, callback & 2);
    // the low bit asks the guest to drop a continuation the queue had pruned.
    return (after(expected, now) + 1) * 2 + removed;
  }
  bool yield(double now) const {
    if (now >= deadline) return true;
    const Task running{current, expires, priority, false};
    for (const auto& task : heap)
      if (task.live && task.id != current && precedes(task, running)) return true;
    return false;
  }
  int level() const { return priority; }
};

class PlaybackWork {
  bool frame = false;
  bool render = false;
  bool joined = false;

 public:
  int call(int operation, int value) {
    switch (operation) {
      case 0: return frame || render;
      case 1: {
        const int previous = int(frame) | (int(render) << 1);
        frame = value; render = render && frame;
        return previous;
      }
      case 2: frame = value & 1; render = value & 2; return 0;
      case 3: joined |= !(frame || render); return 0;
      case 4: joined = false; return frame || render;
      case 5: { const bool previous = render; render = value && !joined; return previous; }
      case 6: render = value; return 0;
      default: return 0;
    }
  }
};

class Clock {
  std::optional<double> deliveryEpoch, dispatchedTime;
  struct Dispatch { std::optional<double> time; int priority; };
  std::vector<std::optional<double>> deliveries;
  std::vector<Dispatch> dispatches;
  int priority = 0;
  bool stepped = false;

  void publish(int slot, std::optional<double> value) {
    published[slot] = value.has_value();
    if (value) published[slot + 1] = *value;
  }
  void publishInputSource() {
    if (dispatchedTime) published[6] = *dispatchedTime;
    published[4] = dispatchedTime ? 6 : stepped ? 5 : 0;
  }
public:
  // the host frame ingress writes only the raw step and its epoch.
  double published[7] = {};
  void epoch(double value, bool present) {
    publish(2, present ? std::optional<double>(value) : std::nullopt);
  }
  void pushDelivery(double value, bool present) {
    deliveries.push_back(deliveryEpoch);
    deliveryEpoch = present ? std::optional<double>(value) : std::nullopt;
    publish(0, deliveryEpoch);
  }
  void popDelivery() {
    deliveryEpoch = deliveries.back();
    deliveries.pop_back();
    publish(0, deliveryEpoch);
  }
  int touchPriority() const { return priority; }
  void pushDispatched(double value, int phase = 0) {
    dispatches.push_back({dispatchedTime, priority});
    dispatchedTime = value;
    if (phase > 0) priority = phase == 2 ? 2 : 1;
    publishInputSource();
  }
  void popDispatched() {
    dispatchedTime = dispatches.back().time;
    priority = dispatches.back().priority;
    dispatches.pop_back();
    publishInputSource();
  }
  void beginSteppedFrames() {
    published[2] = 1;
    stepped = true;
    publishInputSource();
  }
  void clear() {
    stepped = false;
    publishInputSource();
  }
  double pointerTime(double supplied) const {
    const int input = int(published[4]);
    return std::isfinite(supplied) ? supplied : input ? published[input] : NAN;
  }
};
}  // namespace peach::runtime

#endif
