#include "scroll_gesture.h"
#include "scroll_drag.h"

#include <algorithm>
#include <cmath>

namespace peach::scroll {
namespace {

double jround(double value) {
  const double whole = std::floor(value);
  return value - whole >= 0.5 ? whole + 1 : whole;
}

}  // namespace

void ScrollGesture::configure(const ScrollProps& props, const ScrollGeometry& geometry) {
  props_ = props;
  geometry_ = geometry;
}

void ScrollGesture::synchronize_offset(double value) {
  set_offset(value);
  if (momentum_) momentum_ = rebase_momentum(*momentum_, offset_);
  virtual_offset_ = virtual_from_displayed(offset_);
}

void ScrollGesture::shift_automatic_inset(double delta) {
  if (props_.horizontal) return;
  synchronize_offset(offset_ - delta);
  drag_start_offset_ -= delta;
}

bool ScrollGesture::has_refresh() const {
  return !props_.horizontal && props_.refresh_present && props_.refresh_enabled;
}

bool ScrollGesture::tracks_pull() const { return personality_.android() && has_refresh(); }

double ScrollGesture::refresh_threshold() const {
  return refresh_trigger_threshold(personality_, geometry_.viewport_height, props_.refresh_has_title,
                                   props_.refresh_title_font_size, geometry_.pixel_scale);
}

double ScrollGesture::refresh_hold() const {
  return refresh_hold_offset(personality_, props_.refresh_has_title, props_.refresh_title_font_size,
                             geometry_.pixel_scale);
}

double ScrollGesture::refresh_decoration() const {
  return !personality_.android() && !props_.horizontal && props_.refresh_decoration_present && !props_.refreshing
      ? refresh_hold() : 0;
}

double ScrollGesture::refresh_progress() const {
  return refresh_.progress(offset_, geometry_.min, refresh_threshold(), personality_.android(), tracks_pull());
}

unsigned ScrollGesture::take_refresh_requests() {
  const unsigned requests = refresh_requests_;
  refresh_requests_ = 0;
  return requests;
}

void ScrollGesture::sync_refresh(double now) {
  const auto change = refresh_.syncRefreshing(props_.refreshing, has_refresh() && offset_ >= geometry_.min,
                                             refresh_hold());
  if (change == peach_refresh::RefreshingChange::release) {
    velocity_ = 0;
    bouncing_ = true;
    start_animation(now, 0);
  } else if (change == peach_refresh::RefreshingChange::programmaticHold) {
    velocity_ = 0;
    bouncing_ = false;
    virtual_offset_ = personality_.android() ? 0 : geometry_.min - refresh_hold();
    set_offset(virtual_offset_);
  }
}

void ScrollGesture::scroll_to(double offset, bool allow_overflow) {
  stop_animation();
  set_position(offset, allow_overflow);
  velocity_ = 0;
  fast_scroll_ = {};
}

void ScrollGesture::rebase(double offset) { set_position(offset, false); }

void ScrollGesture::set_position(double offset, bool allow_overflow) {
  const double previous = offset_;
  set_offset(allow_overflow && personality_.platform() == PEACH_PERSONALITY_IOS
      ? offset : std::max(geometry_.min, std::min(offset, geometry_.max)));
  virtual_offset_ = virtual_from_displayed(offset_);
  drag_start_offset_ += offset_ - previous;
  if (momentum_) momentum_ = rebase_momentum(*momentum_, offset_);
}

double ScrollGesture::virtual_from_displayed(double displayed) const {
  return virtual_offset(displayed, {geometry_.min, geometry_.max}, dimension(), true, 0.55, refresh_decoration());
}

MomentumConfig ScrollGesture::momentum_config() const {
  MomentumConfig config;
  config.min = geometry_.min;
  config.max = geometry_.max;
  config.allows_overscroll = allows_overscroll_;
  config.paging_enabled = props_.paging_enabled;
  config.page_size = dimension();
  config.page_start_page = page_start_page_;
  config.bounds_width = geometry_.viewport_width;
  config.pixel_scale = geometry_.pixel_scale;
  config.snap_to_interval = props_.snap_to_interval;
  config.snap_to_alignment = props_.snap_to_alignment;
  config.snap_to_offsets = props_.snap_to_offsets;
  config.snap_to_start = props_.snap_to_start;
  config.snap_to_end = props_.snap_to_end;
  config.disable_interval_momentum = props_.disable_interval_momentum;
  return config;
}

void ScrollGesture::stop_animation() {
  animating_ = false;
  bouncing_ = false;
  momentum_.reset();
}

void ScrollGesture::update_edge(double pull, double now) {
  if (!edge_effect(personality_, props_.overscroll_mode, geometry_.content_size, dimension())) {
    pull_accum_ = 0;
    edge_.reset();
    return;
  }
  edge_effect::State state;
  if (edge_effect::create_pull(props_.horizontal, pull, dimension(), now, state)) edge_ = state;
  else edge_.reset();
}

void ScrollGesture::release_edge(double now) {
  pull_accum_ = 0;
  if (edge_) edge_effect::begin_release(*edge_, now);
}

bool ScrollGesture::tick_edge(double dt, double now) {
  if (!edge_ || !edge_->releasing) return false;
  if (edge_effect::advance_release(*edge_, dt / 1000, now)) return true;
  edge_.reset();
  return false;
}

void ScrollGesture::touch_down(double time) {
  begin_fast_scroll(fast_scroll_,
                    animating_ && momentum_ && offset_ >= geometry_.min && offset_ <= geometry_.max, time);
}

void ScrollGesture::begin(double x, double y, double time) {
  stop_animation();
  axis_flipped_ = props_.axis_flipped;
  if (axis_flipped_) (props_.horizontal ? x : y) *= -1;
  active_ = true;
  drag_ = false;
  translation_.begin();
  last_drag_update_.reset();
  lock_ = DirectionalLock::none;
  start_x_ = slop_x_ = last_x_ = x;
  start_y_ = slop_y_ = last_y_ = y;
  last_time_ = time;
  samples_.clear();
  refresh_.resetPull();
  pull_accum_ = 0;
  edge_.reset();
  velocity_ = 0;
  release_pan_velocity_ = 0;
  fast_scroll_multiplier_ = 1;
  const bool always = props_.always_bounce.value_or(!props_.horizontal);
  allows_overscroll_ =
      personality_.rubber_band() && props_.bounces && (always || geometry_.max > geometry_.min);
  const double current = std::isfinite(offset_) ? offset_ : 0;
  virtual_offset_ = virtual_from_displayed(current);
  drag_start_offset_ = current;
  if (props_.paging_enabled) {
    const double page = dimension();
    page_start_page_ = page > 0 ? jround(current / page) : 0;
  }
}

bool ScrollGesture::move(double x, double y, double time, double now, bool yield_at_edge) {
  if (!active_) return false;
  if (axis_flipped_) (props_.horizontal ? x : y) *= -1;
  PanState pan{start_x_, start_y_, slop_x_, slop_y_, last_x_, last_y_, drag_ || translation_.waiting(), lock_};
  const PanConfig config{props_.horizontal, false, props_.horizontal, !props_.horizontal,
                         props_.directional_lock_enabled,
                         (!allows_overscroll_ && personality_.rubber_band() && !has_refresh()) ||
                             (yield_at_edge && personality_.edge_yields_to_ancestor()),
                         offset_, geometry_.min, geometry_.max};
  const PanMove move = admit_pan(personality_, pan, config, x, y);
  lock_ = pan.lock;
  if (move.origin_moved) {
    slop_x_ = last_x_ = pan.slop_x;
    slop_y_ = last_y_ = pan.slop_y;
    last_time_ = time;
  }
  if (!move.handled) return false;
  x = move.x;
  y = move.y;

  const double dt = std::fmax(1, time - last_time_);
  const double pointerDelta = props_.horizontal ? x - last_x_ : y - last_y_;
  push_velocity_sample(samples_, {pointerDelta, dt, time});
  last_x_ = x;
  last_y_ = y;
  last_time_ = time;
  last_drag_update_ = now;

  const double scroll_delta = translation_.step(personality_, pointerDelta, move.slop, move.began);
  if (translation_.waiting()) return true;
  drag_ = true;
  if (!allows_overscroll_ && tracks_pull())
    refresh_.pull(offset_ <= geometry_.min ? scroll_delta : 0, scroll_delta);
  const DragStep next = advance_drag(virtual_offset_, scroll_delta,
                                     pull_accum_, {geometry_.min, geometry_.max}, dimension(), allows_overscroll_,
                                     0.55, refresh_decoration());
  virtual_offset_ = next.raw;
  pull_accum_ = next.pull;
  if (!allows_overscroll_) update_edge(next.pull, now);
  set_offset(next.offset);
  update_fast_scroll(fast_scroll_, latest_ios_pan_velocity(samples_), offset_ - drag_start_offset_);
  return true;
}

bool ScrollGesture::end(double time, double now) {
  if (!active_) return false;
  active_ = false;
  const bool wasDrag = drag_;
  drag_ = false;
  const double initialStepMs = personality_.momentum_release_step(last_drag_update_, now);
  if (!wasDrag) {
    settle_after_touch(now, 0);
    return false;
  }
  const bool overscrolled = offset_ < geometry_.min || offset_ > geometry_.max;
  const ReleaseVelocity release = personality_.release_velocity(samples_, time, overscrolled);
  velocity_ = release.velocity;
  release_pan_velocity_ = release.pan_velocity;
  fast_scroll_multiplier_ =
      release_fast_scroll(fast_scroll_, velocity_, time, props_.paging_enabled, overscrolled);
  if (has_refresh() && refresh_.releaseReaches(offset_, geometry_.min, refresh_threshold(), personality_.android())) {
    refresh_.hold(refresh_hold());
    velocity_ = 0;
    bouncing_ = true;
    start_animation(now, 0);
    refresh_requests_++;
    return true;
  }
  refresh_.resetPull();
  release_edge(now);
  if (!personality_.android() && velocity_ == 0) {
    settle_after_touch(now, initialStepMs);
    return true;
  }
  bouncing_ = overscrolled && !personality_.android();
  start_animation(now, initialStepMs);
  return true;
}

void ScrollGesture::cancel(double now) {
  if (!active_ && !drag_) return;
  active_ = false;
  drag_ = false;
  samples_.clear();
  refresh_.resetPull();
  pull_accum_ = 0;
  edge_.reset();
  stop_animation();
  settle_after_touch(now, 0);
}

void ScrollGesture::shift(double delta) {
  offset_ += delta;
  virtual_offset_ += delta;
  drag_start_offset_ += delta;
  if (!momentum_) return;
  momentum_->offset += delta;
  momentum_->driver.start_offset += delta;
  if (momentum_->snap_target) *momentum_->snap_target += delta;
  if (momentum_->paging) {
    momentum_->paging->target += delta;
    momentum_->paging->range.min += delta;
    momentum_->paging->range.max += delta;
  }
}

void ScrollGesture::settle_after_touch(double now, double initial_step_ms) {
  if (animating_ || !needs_settle(momentum_config(), offset_)) return;
  velocity_ = 0;
  bouncing_ = offset_ < geometry_.min || offset_ > geometry_.max;
  start_animation(now, initial_step_ms);
}

void ScrollGesture::start_animation(double now, double initial_step_ms) {
  momentum_ = create_momentum(offset_, velocity_, personality_.momentum_physics(props_.deceleration_rate),
                              release_pan_velocity_, bouncing_, fast_scroll_multiplier_);
  release_pan_velocity_ = 0;
  fast_scroll_multiplier_ = 1;
  animating_ = true;
  last_tick_ = now - initial_step_ms;
  momentum_lag_ = 0;
  if (initial_step_ms > 0) frame(now);
}

bool ScrollGesture::frame(double now) {
  if (!animating_) return false;
  const bool edge = bouncing_ && !props_.paging_enabled && !refresh_.holding();
  const double dt = personality_.momentum_frame_duration(now - last_tick_, momentum_lag_, edge);
  last_tick_ = now;
  if (dt <= 0) return true;
  const MomentumStep next = refresh_.holding() && offset_ < geometry_.min
      ? advance_spring(*momentum_, dt, geometry_.min - refresh_hold())
      : advance_momentum_frames(*momentum_, dt, momentum_config());
  set_offset(next.state.offset);
  velocity_ = next.state.velocity;
  bouncing_ = next.state.bouncing;
  momentum_ = next.state;
  if (next.absorbed_edge != Edge::none && next.absorbed_velocity > 0 &&
      edge_effect(personality_, props_.overscroll_mode, geometry_.content_size, dimension())) {
    edge_effect::State state;
    if (edge_effect::create_absorb(next.absorbed_edge == Edge::end, props_.horizontal,
                                   next.absorbed_velocity, dimension(), now, state)) {
      pull_accum_ = 0;
      edge_ = state;
    }
  }
  const bool edge_active = tick_edge(dt, now);
  virtual_offset_ = virtual_from_displayed(std::isfinite(offset_) ? offset_ : 0);
  if (next.done && !edge_active) {
    animating_ = false;
    synchronize_offset(std::fmax(geometry_.min, std::fmin(geometry_.max, offset_)));
  }
  return animating_;
}

}  // namespace peach::scroll
