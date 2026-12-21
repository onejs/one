#include "refresh.h"

#include <cmath>

namespace peach_refresh {

namespace {

// javascript's Math, which the typescript this replaces used
double jsMin(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}
double jsMax(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}

// SwipeRefreshLayout's trigger distance, which a tracked pull's progress counts
constexpr double kTrackedPullThreshold = 60;
// frames the shell holds before the relayed `refreshing` first reads true
constexpr double kRelayGraceFrames = 20;
constexpr double kMaxProgress = 1.5;

}  // namespace

void Refresh::pull(double edgeDelta, double scrollDelta) {
  if (std::isfinite(edgeDelta) && edgeDelta < 0) {
    pull_ += -edgeDelta;
  } else if (std::isfinite(scrollDelta) && scrollDelta > 0) {
    pull_ = jsMax(0, pull_ - scrollDelta);
  }
}

void Refresh::syncPullProgress(double progress) {
  pull_ = std::isfinite(progress) ? jsMax(0, progress) * kTrackedPullThreshold : 0;
}

double Refresh::trackedPullProgress(bool tracks) const {
  return tracks ? jsMin(kMaxProgress, pull_ / kTrackedPullThreshold) : 0;
}

double Refresh::progress(double offset, double minOffset, double threshold, bool holdsContent,
                         bool tracksIdle) const {
  if (holding_) return 1;
  if (holdsContent && !tracksIdle) return 0;
  if (pull_ > 0) return jsMin(kMaxProgress, pull_ / kTrackedPullThreshold);
  if (!std::isfinite(threshold) || threshold <= 0) return 0;
  return jsMin(kMaxProgress, jsMax(0, minOffset - offset) / threshold);
}

bool Refresh::releaseReaches(double offset, double minOffset, double threshold, bool holdsContent) const {
  return holdsContent ? offset < minOffset - threshold || pull_ > threshold : offset <= minOffset - threshold;
}

bool Refresh::trackedPullTriggers(bool tracks) const { return tracks && pull_ > kTrackedPullThreshold; }

void Refresh::hold(double holdOffset) {
  holding_ = true;
  pull_ = std::isfinite(holdOffset) ? holdOffset : 0;
  lastRefreshing_ = true;
}

ShellRefusal Refresh::shellRefusal(bool hasRefreshControl, bool horizontal) const {
  return !hasRefreshControl ? ShellRefusal::noRefreshControl
         : horizontal       ? ShellRefusal::horizontal
         : holding_         ? ShellRefusal::holding
                            : ShellRefusal::none;
}

void Refresh::holdForShell(double holdOffset) {
  hold(holdOffset);
  heldByShell_ = true;
}

RefreshingChange Refresh::syncRefreshing(bool refreshing, bool canStart, double holdOffset) {
  RefreshingChange change = RefreshingChange::none;
  if (lastRefreshing_ && !refreshing && holding_) {
    holding_ = false;
    pull_ = 0;
    change = heldByShell_ ? RefreshingChange::releaseShellHeld : RefreshingChange::release;
    heldByShell_ = false;
  } else if (!lastRefreshing_ && refreshing && !holding_ && canStart) {
    holding_ = true;
    pull_ = holdOffset;
    change = RefreshingChange::programmaticHold;
  }
  lastRefreshing_ = refreshing;
  return change;
}

void Refresh::beginRelayHold() {
  sawActive_ = false;
  holdTicks_ = 0;
  holding_ = true;
}

bool Refresh::tickRelayHold(bool refreshing) {
  holdTicks_++;
  if (refreshing) sawActive_ = true;
  const bool finished = sawActive_ && !refreshing;
  const bool neverStarted = !sawActive_ && holdTicks_ > kRelayGraceFrames;
  if (!finished && !neverStarted) return false;
  holding_ = false;
  return true;
}

}  // namespace peach_refresh
