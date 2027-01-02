#ifndef PEACH_CORE_INPUT_SCROLL_PHYSICS_H_
#define PEACH_CORE_INPUT_SCROLL_PHYSICS_H_

// scroll momentum, release velocity and drag admission. the shipping engine
// calls these through scroll_physics_wasm.cpp. units are points,
// milliseconds and points per second, offsets signed as content offsets.

#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

#include "../peach_core.h"

namespace peach::scroll {

struct Range {
  double min = 0, max = 0;
  bool draggingOutward(double offset, double delta) const {
    return (delta > 0 && offset <= min) || (delta < 0 && offset >= max);
  }
};

enum class Edge { none, start, end };

// react native's decelerationRate prop as the personality reads it
struct DecelerationRateProp {
  enum class Kind { unset, normal, fast, number } kind = Kind::unset;
  double value = 0;
};

struct Physics {
  enum class Kind { ios_exponential, android_over_scroller } kind = Kind::ios_exponential;
  // the ios deceleration rate, or the android OverScroller friction
  double value = 0.998;
};

struct Driver {
  Physics::Kind kind = Physics::Kind::ios_exponential;
  double deceleration_rate = 0.998;
  double fast_scroll_multiplier = 1;
  double start_offset = 0, elapsed_ms = 0, duration_ms = 0, distance = 0;
};

struct PagingSettle {
  double target = 0;
  int direction = 0;
  Range range;
};

struct MomentumState {
  double offset = 0, velocity = 0;
  bool bouncing = false;
  Driver driver;
  std::optional<double> snap_target, snap_omega;
  double release_pan_velocity = 0;
  std::optional<PagingSettle> paging;
};

struct MomentumStep {
  MomentumState state;
  bool done = false, clamped = false;
  Edge absorbed_edge = Edge::none;
  double absorbed_velocity = 0;
};

enum class SnapAlignment { start, center, end, css };

struct CollapseBand {
  double start = 0, end = 0;
  // a stop between the two, where a search field is closed and the large title still open
  std::optional<double> middle = std::nullopt;
  CollapseBand around(double offset) const {
    return !middle ? *this : offset < *middle ? CollapseBand{start, *middle} : CollapseBand{*middle, end};
  }
  bool contains(double offset) const { return offset > start && offset < end && offset != middle; }
};

struct MomentumConfig {
  double min = 0, max = 0;
  bool allows_overscroll = true, paging_enabled = false;
  double page_size = 0, page_start_page = 0, bounds_width = 0, pixel_scale = 1;
  std::optional<double> snap_to_interval;
  SnapAlignment snap_to_alignment = SnapAlignment::start;
  std::vector<double> snap_to_offsets;
  bool snap_to_start = true, snap_to_end = true;
  bool disable_interval_momentum = false, view_aligned_snap = false;
  std::optional<CollapseBand> collapse_band;
};

// a swift page that shrinks with the keyboard is laid out at its final height first, where the app places
// it, then drawn still too tall to scroll that far. ios brings it there as it gets short enough, and keeps
// a page that grows back at its end.
struct ModelOffset {
  struct Rest { double target, shown, end; };
  std::optional<Rest> rest;
  std::optional<Rest> growing;  // the final layout cut the page's offset to its new end
  uint64_t grew = 0;            // the layout pass that did. only the pass after it draws that page
  bool moved = false;  // the final layout placed the page
  // the offset for a layout that found the page at `before` and left it at `offset`
  double settle(double before, double offset, double max, double scale, bool final_layout, bool last, uint64_t pass = 0);
};

struct AndroidFling {
  double distance = 0, duration_ms = 0;
};

AndroidFling android_over_scroller_fling(double velocity, double friction);

// one same-axis scroll view of an android nested chain, innermost first
struct NestedScrollOffset {
  double offset = 0, min = 0, max = 0;
};
// android nested scrolling keeps one drag or fling trajectory: each scroll
// view consumes what it can of the distance and passes the rest to its
// parent. offsets update in place; the remainder is what reaches EdgeEffect.
double consume_nested_delta(std::vector<NestedScrollOffset>& chain, double delta);

MomentumState create_momentum(double offset, double velocity, Physics physics,
                              double release_pan_velocity = 0, bool bouncing = false,
                              double fast_scroll_multiplier = 1);
MomentumState rebase_momentum(const MomentumState& state, double offset, bool preserve_target = false);
double projected_offset(const MomentumState& state);
bool ios_delegate_moves_target(const MomentumState& state, double target, Range range);
MomentumState reaim_ios_momentum(const MomentumState& state, double target);
bool needs_settle(const MomentumConfig& config, double offset);
MomentumStep advance_spring(const MomentumState& state, double dt_ms, double target,
                            double stiffness = 120, double damping = 20);
MomentumStep advance_momentum(const MomentumState& state, double dt_ms, const MomentumConfig& config);
// consume the display time due from momentum_frame_duration
MomentumStep advance_momentum_frames(const MomentumState& state, double dt_ms, const MomentumConfig& config);
// the offset a run comes to rest at, reported as react native's
// targetContentOffset; nullopt when it does not rest within 30 s
std::optional<double> resting_offset(const MomentumState& state, const MomentumConfig& config);

double round_to_ios_pixel(double value, double scale);
double ios_rubber_band(double overscroll, double dimension, double coefficient = 0.55, double decoration = 0);
double inverse_ios_rubber_band(double displayed, double dimension, double coefficient = 0.55,
                               double decoration = 0);

enum class TimedCurve { ios_set_content_offset, ios_status_bar_scroll_to_top };
double sample_timed_scroll(double from, double target, double duration_ms, double elapsed_ms, TimedCurve curve);

struct TimedScroll {
  double from = 0, target = 0, duration_ms = 0, elapsed_ms = 0;
  TimedCurve curve = TimedCurve::ios_set_content_offset;
};

struct MomentumPlan {
  double period = 0;
  bool rests = false;
  std::vector<MomentumStep> steps;
  std::vector<double> offsets;
};

MomentumPlan plan_momentum(MomentumState state, const MomentumConfig& config, double period,
                           std::optional<TimedScroll> timed);

struct VelocitySample {
  double delta = 0, dt = 0, timestamp = 0;
};

struct ReleaseVelocity {
  double velocity = 0, pan_velocity = 0;
};

void push_velocity_sample(std::vector<VelocitySample>& samples, VelocitySample sample);
// uikit's pan recognizer blends the previous move's segment velocity with the
// current one; a sheet uses it directly, and uiscrollview weights its release
// separately
double combine_ios_pan_segments(std::optional<double> previous, double current);
// the share of a release left after the pointer rests this long before lifting
double idle_velocity_scale(double idle_ms);
double latest_ios_pan_velocity(const std::vector<VelocitySample>& samples);

struct FastScroll {
  int count = 0;
  double multiplier = 1, start_multiplier = 1;
  double last_flick_at = -1.0 / 0.0;
  double direction = 0;
};

void begin_fast_scroll(FastScroll& fast, bool catches_deceleration, double now);
void update_fast_scroll(FastScroll& fast, double velocity, double distance);
double release_fast_scroll(FastScroll& fast, double velocity, double now, bool paging, bool out_of_bounds);

enum class DirectionalLock { none, horizontal, vertical };
DirectionalLock select_directional_lock(double dx, double dy, bool horizontal_available, bool vertical_available,
                                        DirectionalLock selected);

enum class Admission { pending, reject, begin };

class ScrollPersonality;

// a scroll view under a touch that no scroll view has claimed yet, as the
// shell's pan arbitration sees it; offset, min and max run along its axis
struct DragCandidate {
  bool scroll_enabled = true, horizontal = false, axis_flipped = false;
  // maximumZoomScale above minimumZoomScale; zoom_pan once zoomed in past the
  // minimum with content to pan
  bool zoomable = false, zoom_pan = false, span_x = false, span_y = false;
  bool has_origin = false, origin_moved = false;
  double origin_x = 0, origin_y = 0;
  // the offset when the touch landed, NaN when unknown
  double offset = 0, min = 0, max = 0;
  // the index of the scroll ancestor among the candidates, -1 for none
  int parent = -1;
};
// the candidate a move claims, or -1 while the touch stays a tap. a move
// outside a candidate's axis moves its slop origin where the platform does.
int pick_drag_candidate(const ScrollPersonality& scroll, std::vector<DragCandidate>& candidates, double x, double y);

// how one platform scrolls: slop, admission, release and momentum. a surface
// takes the one its peach_device.personality names; the members match the
// engine's PlatformPersonality scroll entry.
class ScrollPersonality {
 public:
  explicit ScrollPersonality(peach_personality platform) : platform_(platform) {}
  peach_personality platform() const { return platform_; }
  bool android() const { return platform_ == PEACH_PERSONALITY_ANDROID; }

  double touch_slop(double primary_delta) const;
  Admission drag_admission(double primary_delta, double cross_delta) const;
  bool drag_matches_axis(double primary_delta, double cross_delta) const;
  double drag_delta(double pointer_delta, double slop, bool began_drag) const;
  // ios moves the slop origin to a move that fills the slop outside the cone
  bool rejected_move_moves_slop_origin() const { return !android(); }
  bool directional_lock() const { return !android(); }
  bool rubber_band() const { return !android(); }
  // ios leaves a drag past an edge to a same-axis scroll ancestor
  bool edge_yields_to_ancestor() const { return !android(); }
  bool fast_scroll() const { return !android(); }
  double deceleration_rate(DecelerationRateProp prop) const;
  Physics momentum_physics(DecelerationRateProp prop) const;
  // a sheet's ios pan converts its velocity by sheet_pan_scale and keeps it as
  // the release, without the scroll view's weighting
  ReleaseVelocity release_velocity(const std::vector<VelocitySample>& samples, double release_timestamp,
                                   bool overscrolled, std::optional<double> sheet_pan_scale = std::nullopt) const;
  // time due for advance_momentum_frames. ios coasts in whole periods and keeps
  // the rest of the host's elapsed time in `lag_ms` for the next update; android takes it all
  double display_elapsed(double elapsed_ms) const;
  double momentum_frame_duration(double elapsed_ms, double& lag_ms, bool edge = false) const;
  double momentum_release_step(std::optional<double> previous_update_ms, double release_ms) const;
  double applied_offset(double value, double scale) const;

 private:
  peach_personality platform_;
};

// UIWindow._systemGestureRecognitionIsPossible as the sample being dispatched carries it.
// the system releases the window gate on its own schedule per stroke (specs/peach/engine/
// scroll-pan-input.md), so only input that recorded it sets this; the ring consumer writes
// it before each sample dispatches.
inline bool system_gestures_possible = false;

class PanTranslation {
 public:
  // a pan handed off already begun (a sheet handing its drag to a scroll view) is past the gate
  void begin(bool gated = true) {
    needs_origin_ = false;
    held_ = false;
    gated_ = gated;
  }
  // keep sampling velocity after slop, but defer begin-drag until the window releases the pan.
  bool waiting() const { return held_; }
  double step(const ScrollPersonality& scroll, double pointer_delta, double slop, bool began);

 private:
  bool needs_origin_ = false;
  bool held_ = false;
  bool gated_ = true;
};

}  // namespace peach::scroll

const peach::scroll::MomentumPlan& peach_scroll_momentum_plan(int handle);

#endif
