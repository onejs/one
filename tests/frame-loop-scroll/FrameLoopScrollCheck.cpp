#include "PeachHostLoop.h"

#include <cstdio>

using namespace peach::host;

namespace {
constexpr double kRefreshMs = 8;
constexpr double kStartMs = 1000;

struct Host {
  Loop* loop = nullptr;
  uint32_t turnAsks = 0;
  uint32_t bodyAsks = 0;
  double turnLeavesMs = NAN;
  double bodyLeavesMs = NAN;
};

double nowMs = kStartMs;

// how long react may render from now, NaN where no frame waits for it
double leavesMs(Loop* loop) {
  double nowSec = 0, targetSec = 0, intervalSec = 0;
  return loopNextFrame(loop, &nowSec, &targetSec, &intervalSec) ? (targetSec - nowSec) * 1000 : NAN;
}

bool turn(void* user, double) {
  auto& host = *static_cast<Host*>(user);
  host.turnLeavesMs = leavesMs(host.loop);
  if (host.turnAsks) loopRequestFrame(host.loop, host.turnAsks);
  return false;
}

FrameResult body(void* user, double) {
  auto& host = *static_cast<Host*>(user);
  if (host.bodyAsks) loopRequestFrame(host.loop, host.bodyAsks);
  host.bodyLeavesMs = leavesMs(host.loop);
  return {};
}

int failed = 0;

void check(double leaves, double expected, const char* what) {
  const bool holds = std::abs(leaves - expected) < 0.001;
  std::printf("%s %s: %.3f ms, expected %.3f\n", holds ? "ok  " : "FAIL", what, leaves, expected);
  if (!holds) ++failed;
}

void frame(Host& host, uint32_t before, uint32_t inTurn, uint32_t inBody) {
  if (before) loopRequestFrame(host.loop, before);
  host.turnAsks = inTurn;
  host.bodyAsks = inBody;
  loopFrame(host.loop, nowMs, kRefreshMs);
  nowMs += kRefreshMs;
}
}  // namespace

int main() {
  Host host;
  LoopHost hooks;
  hooks.user = &host;
  hooks.displayNowMs = [] { return nowMs; };
  hooks.turn = turn;
  hooks.frame = body;
  const FrameClock clock{[](uint32_t) {}, [](double, double, double) -> uint64_t { return 1; },
                         [](uint32_t, uint64_t, double) {}, [](uint64_t) {}, [] {}};
  host.loop = loopCreate(nullptr, hooks, clock);

  frame(host, kFramePaint, 0, kFramePaint);
  check(host.bodyLeavesMs, kRefreshMs, "a frame that shows no scroll leaves react its refresh");

  frame(host, kFrameScroll, 0, 0);
  check(host.bodyLeavesMs, 1, "one a scroll asked for leaves it a moment");

  frame(host, kFramePaint, kFrameScroll, 0);
  check(host.bodyLeavesMs, 1, "one whose own turn steps a scroll leaves it a moment");

  frame(host, kFramePaint, 0, kFramePaint);
  check(host.bodyLeavesMs, kRefreshMs, "the frame after the last step leaves it its refresh");

  frame(host, kFrameScroll, 0, 0);
  check(host.turnLeavesMs, 1, "a scroll that asked for the frame counts from the turn on");

  loopDestroy(host.loop);
  return failed ? 1 : 0;
}
