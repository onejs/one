#ifndef PEACH_CORE_INPUT_SCROLL_GESTURE_H_
#define PEACH_CORE_INPUT_SCROLL_GESTURE_H_

// one scroll container's touch drag and momentum along its axis: the core's
// side of the engine's ScrollHandler begin, move, end and frame tick. pointer
// times are event timestamps; `now` is the animation clock the frame tick
// reads. both are milliseconds.

#include <optional>
#include <vector>

#include "scroll_physics.h"
#include "scroll_personality_rest.h"
#include "edge_effect.h"
#include "refresh.h"

namespace peach::scroll {

struct ScrollProps {
  bool horizontal = false;
  bool axis_flipped = false;
  bool bounces = true;
  // alwaysBounceHorizontal or alwaysBounceVertical along the axis; unset
  // follows react native's default of bouncing vertically
  std::optional<bool> always_bounce;
  bool paging_enabled = false;
  bool directional_lock_enabled = false;
  DecelerationRateProp deceleration_rate;
  std::optional<double> snap_to_interval;
  SnapAlignment snap_to_alignment = SnapAlignment::start;
  std::vector<double> snap_to_offsets;
  bool snap_to_start = true, snap_to_end = true, disable_interval_momentum = false;
  bool scroll_enabled = true;
  bool nested_scroll_enabled = false;
  OverScrollMode overscroll_mode = OverScrollMode::automatic;
  bool refresh_present = false, refresh_enabled = false, refreshing = false;
  bool refresh_has_title = false, refresh_decoration_present = false;
  double refresh_title_font_size = 12;
  double adjusted_inset_top = 0, adjusted_inset_left = 0, adjusted_inset_bottom = 0, adjusted_inset_right = 0;
  std::optional<std::pair<double, double>> content_offset;
};

struct ScrollGeometry {
  double viewport_width = 0, viewport_height = 0;
  // the content extent along the axis
  double content_size = 0;
  double min = 0, max = 0;
  double pixel_scale = 1;
};

class ScrollGesture {
 public:
  explicit ScrollGesture(ScrollPersonality personality) : personality_(personality) {}

  void configure(const ScrollProps& props, const ScrollGeometry& geometry);
  void scroll_to(double offset, bool allow_overflow);
  void rebase(double offset);
  double offset() const { return offset_; }
  double drag_start_offset() const { return drag_start_offset_; }
  bool dragging() const { return drag_; }
  bool animating() const { return animating_; }
  double velocity() const { return velocity_; }
  void synchronize_offset(double value);
  void shift_automatic_inset(double delta);
  void sync_refresh(double now);
  bool refresh_holding() const { return refresh_.holding(); }
  double refresh_progress() const;
  unsigned take_refresh_requests();
  const std::optional<edge_effect::State>& edge_state() const { return edge_; }

  // a touch lands on the container, before begin stops a running deceleration
  void touch_down(double time);
  void begin(double x, double y, double time);
  // true once the move scrolls the content
  // yield_at_edge: a same-axis scroll ancestor could take the drag
  bool move(double x, double y, double time, double now, bool yield_at_edge = false);
  // true when the touch was a drag
  bool end(double time, double now);
  // a cancelled touch stops the drag, then settles off any resting position
  void cancel(double now);
  // content above the offset changed extent by delta: the offset follows, so
  // the content in view holds still through a drag or momentum
  void shift(double delta);
  // one display frame; true while momentum still runs
  bool frame(double now);

 private:
  void set_position(double offset, bool allow_overflow);
  void set_offset(double value) { offset_ = personality_.applied_offset(value, geometry_.pixel_scale); }
  double dimension() const { return props_.horizontal ? geometry_.viewport_width : geometry_.viewport_height; }
  double virtual_from_displayed(double displayed) const;
  MomentumConfig momentum_config() const;
  bool has_refresh() const;
  bool tracks_pull() const;
  double refresh_threshold() const;
  double refresh_hold() const;
  double refresh_decoration() const;
  void update_edge(double pull, double now);
  void release_edge(double now);
  bool tick_edge(double dt, double now);
  void stop_animation();
  void start_animation(double now, double initial_step_ms);
  void settle_after_touch(double now, double initial_step_ms);

  ScrollPersonality personality_;
  ScrollProps props_;
  ScrollGeometry geometry_;
  double offset_ = 0, virtual_offset_ = 0, drag_start_offset_ = 0;
  bool active_ = false, drag_ = false, allows_overscroll_ = true, axis_flipped_ = false;
  PanTranslation translation_;
  DirectionalLock lock_ = DirectionalLock::none;
  double start_x_ = 0, start_y_ = 0, slop_x_ = 0, slop_y_ = 0, last_x_ = 0, last_y_ = 0, last_time_ = 0;
  std::optional<double> last_drag_update_;
  std::vector<VelocitySample> samples_;
  double velocity_ = 0, release_pan_velocity_ = 0, fast_scroll_multiplier_ = 1;
  bool bouncing_ = false, animating_ = false;
  double page_start_page_ = 0, last_tick_ = 0, momentum_lag_ = 0;
  FastScroll fast_scroll_;
  peach_refresh::Refresh refresh_;
  unsigned refresh_requests_ = 0;
  double pull_accum_ = 0;
  std::optional<edge_effect::State> edge_;
  std::optional<MomentumState> momentum_;
};

}  // namespace peach::scroll

#endif
