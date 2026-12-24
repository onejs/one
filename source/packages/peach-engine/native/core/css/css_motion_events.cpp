#include "css_motion_events.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "css_host.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace peach_core_impl {

bool CssMotionEvents::step(CssHost& host, int slot, Element& element, double time) {
  auto& before = element.motions;
  const size_t first = events_.size();
  const auto add = [&](const Tracked& motion, peach_css_motion_kind kind, double elapsed) {
    events_.push_back({slot, kind, motion.name, elapsed, motion.start + motion.delay + elapsed});
  };
  std::vector<Tracked> after;
  after.reserve(current_.size());
  for (const auto& motion : current_) {
    const auto known = std::ranges::find_if(before, [&](const Tracked& tracked) {
      return tracked.transition == motion.transition && tracked.name == motion.name &&
          (!motion.transition || tracked.start == motion.start);
    });
    auto& next = after.emplace_back(Tracked{std::string(motion.name), motion.start, motion.delay,
        motion.duration, motion.iterations, motion.transition, Phase::Before, 0});
    const double total = motion.iterations == 0 || motion.duration == 0 ? 0 : motion.duration * motion.iterations;
    const double local = motion.pause.value_or(time) - motion.start - motion.delay;
    next.phase = local < 0 ? Phase::Before : local < total ? Phase::Active : Phase::After;
    if (next.phase == Phase::Active) next.iteration = std::floor(local / motion.duration);
    const bool seen = known != before.end();
    const auto was = seen ? known->phase : Phase::Before;
    const double iteration = seen ? known->iteration : 0;
    if (seen) before.erase(known);
    else if (motion.transition)
      add(next, PEACH_CSS_TRANSITION_RUN, std::clamp(-motion.delay, 0.0, total));
    if (next.phase != Phase::Before && was != Phase::Active && (was == Phase::Before || next.phase == Phase::Active))
      add(next, motion.transition ? PEACH_CSS_TRANSITION_START : PEACH_CSS_ANIMATION_START,
          std::clamp(-motion.delay, 0.0, total));
    else if (was == Phase::Active && next.phase == Phase::Active && next.iteration != iteration)
      add(next, PEACH_CSS_ANIMATION_ITERATION, next.iteration * motion.duration);
    if (next.phase == Phase::After && was != Phase::After)
      add(next, motion.transition ? PEACH_CSS_TRANSITION_END : PEACH_CSS_ANIMATION_END, total);
  }
  // a transition leaves its element's list as it ends, an animation only when its style drops it
  for (const auto& gone : before) {
    if (gone.phase == Phase::After) continue;
    const double local = time - gone.start - gone.delay;
    if (gone.transition && local >= gone.duration) {
      if (gone.phase == Phase::Before) add(gone, PEACH_CSS_TRANSITION_START, 0);
      add(gone, PEACH_CSS_TRANSITION_END, gone.duration);
    } else {
      add(gone, gone.transition ? PEACH_CSS_TRANSITION_CANCEL : PEACH_CSS_ANIMATION_CANCEL,
          std::max(0.0, local));
    }
  }
  before = std::move(after);
  const bool pending = std::ranges::any_of(before, [](const Tracked& motion) { return motion.phase != Phase::After; });
  // the walk to every listener above runs only when an answer is needed, not once a frame
  if (std::exchange(element.fresh, false) || events_.size() > first) element.heard = host.hearsMotion(slot);
  if (!element.heard) events_.erase(events_.begin() + first, events_.end());
  waiting_ |= pending && element.heard;
  return !before.empty();
}

void CssMotionEvents::send(CssHost& host) {
  std::ranges::stable_sort(events_, {}, &Event::scheduled);
  for (const auto& event : events_) host.motionEvent(event.slot, event.kind, event.name, event.elapsed / 1000);
  events_.clear();
}

}  // namespace peach_core_impl
#endif
