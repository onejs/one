#ifndef PEACH_CONTROLLERS_REFRESH_H_
#define PEACH_CONTROLLERS_REFRESH_H_

namespace peach_refresh {

enum class RefreshingChange { none = 0, release = 1, releaseShellHeld = 2, programmaticHold = 3 };

enum class ShellRefusal { none = 0, noRefreshControl = 1, horizontal = 2, holding = 3 };

// one scroll view's pull-to-refresh: the pull an Android indicator tracks while
// content stays put, the trigger at release and the hold while the app
// refreshes. the onRefresh call, the offset springs and the indicator paint
// stay with the caller.
class Refresh {
 public:
  bool holding() const { return holding_; }
  double pullDistance() const { return pull_; }

  // a drag step: content at its start edge pulled by `edgeDelta`, or pushed
  // back by a positive `scrollDelta`
  void pull(double edgeDelta, double scrollDelta);
  void resetPull() { pull_ = 0; }
  // the pull an indicator progress relayed from another worker stands for
  void syncPullProgress(double progress);
  // the indicator progress of a tracked pull, 0 when none is tracked
  double trackedPullProgress(bool tracks) const;
  // the indicator progress a scroll view shows at this offset
  double progress(double offset, double minOffset, double threshold, bool holdsContent, bool tracksIdle) const;

  // whether a lift at this offset reaches the refresh threshold
  bool releaseReaches(double offset, double minOffset, double threshold, bool holdsContent) const;
  // whether a lift ends a tracked pull past the threshold
  bool trackedPullTriggers(bool tracks) const;
  // holds the content for the refresh a pull started
  void hold(double holdOffset);
  // why a pull the shell relayed cannot start a refresh
  ShellRefusal shellRefusal(bool hasRefreshControl, bool horizontal) const;
  // holds for a refresh the shell presents
  void holdForShell(double holdOffset);
  // the app's refreshing prop changed or was reapplied
  RefreshingChange syncRefreshing(bool refreshing, bool canStart, double holdOffset);

  // the shell's hold while `refreshing` relays from the app
  void beginRelayHold();
  // a frame of the relayed hold; whether it ends
  bool tickRelayHold(bool refreshing);
  void endHold() { holding_ = false; }

 private:
  bool holding_ = false, heldByShell_ = false, lastRefreshing_ = false, sawActive_ = false;
  double pull_ = 0, holdTicks_ = 0;
};

}  // namespace peach_refresh

#endif
