// one surface's gesture recognizers and their arbitration: recognizers as
// data attached to nodes, fed the pointers that hit them, deciding
// activation and cancellation through require-to-fail, simultaneous and
// block relations before anything is published. arbitration is the shipping
// arbitrator, native/core/input/gesture_arbitration.cpp. the DOM adapter feeds
// these same kernels through the standalone gesture module.
#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "gesture_arbitration.h"

namespace peach::input::gesture {

// react-native-gesture-handler's numbering, so its adapter is a cast
enum State : int { kPossible = 0, kFailed = 1, kBegan = 2, kCancelled = 3, kActive = 4, kEnded = 5 };
enum class Kind : uint8_t { kTap = 1, kPan = 2, kLongPress = 3, kPinch = 4, kRotation = 5, kFling = 6, kManual = 7, kHover = 8, kNativeView = 9 };
// the highest kind a build recognizes: a core abi build names only the kinds
// its records attach, so the linker drops the rest
#ifndef PEACH_GESTURE_KINDS
#define PEACH_GESTURE_KINDS 9
#endif
enum class Toggle : uint8_t { kDefault = 0, kOn = 1, kOff = 2 };
// a tap fails past the platform touch slop, android's ViewConfiguration 8dp or
// UIKit's 10pt, or held past gesture handler's default tap duration
constexpr double touchSlop(bool android) { return android ? 8 : 10; }
constexpr double kTapMaxDurationMs = 500;
enum class Contract : uint8_t { kGestureHandler, kUIKit };

constexpr double kUnset = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// an unset field (NaN) is the surface personality's default
struct HitSlop {
  double left = kUnset, top = kUnset, right = kUnset, bottom = kUnset, width = kUnset, height = kUnset;
  bool set = false;
};

struct Config {
  Kind kind = Kind::kTap;
  Contract contract = Contract::kGestureHandler;
  bool enabled = true;
  bool cancels_when_outside = false;
  HitSlop hit_slop;
  Toggle cancels_touches_in_view = Toggle::kDefault;
  Toggle delays_touches_began = Toggle::kDefault;
  Toggle delays_touches_ended = Toggle::kDefault;
  // tap
  double taps = kUnset, max_duration_ms = kUnset, max_delay_ms = kUnset, max_dist = kUnset;
  double max_delta_x = kUnset, max_delta_y = kUnset, min_pointers = kUnset;
  // long press; fling shares pointers
  double min_duration_ms = kUnset, long_press_max_dist = kUnset, pointers = kUnset;
  // fling: react-native-gesture-handler's Directions bits
  double direction = kUnset;
  // pan; min_pointers is shared with tap. an offset range bound left unset
  // never crosses
  double max_pointers = kUnset, min_dist = kUnset, min_velocity = kUnset, min_velocity_x = kUnset,
         min_velocity_y = kUnset, activate_after_long_press_ms = kUnset;
  double active_offset_x[2] = {kUnset, kUnset}, active_offset_y[2] = {kUnset, kUnset};
  double fail_offset_x[2] = {kUnset, kUnset}, fail_offset_y[2] = {kUnset, kUnset};
  // android follows the centroid instead of the latest pointer
  bool avg_touches = false;
  bool strict_pan_hysteresis = false;
  // manualActivation: an ios pinch or rotation stays BEGAN until activated
  bool manual_activation = false;
  // native view: shouldActivateOnStart, shouldCancelWhenOutside set false,
  // and a view that is a UIControl, as the gesture-handler button host is
  bool activate_on_start = false, stays_when_outside = false, ui_control = false;
  // disallowInterruption and yieldsToContinuousGestures, which the arbitrator
  // reads for a native view
  bool disallow_interruption = false, yields_to_continuous = false;
  // a tap failing once its touch leaves the platform touch slop
  bool fails_past_touch_slop = false;
  // a DOM tap waits for a delayed native view touch to deliver pointerdown/pointerup first
  bool after_content_touch = false;
  // trackpad wheel/magnify input (pan opts in; pinch defaults true unless disabled)
  bool wheel = false;
  // linear output smoothing window in ms (0 = immediate, 22 = canvas desktop wheel ease)
  double wheel_smoothing_ms = 0;
  // recognizes simultaneously with descendant scroll views under the pointer
  bool simultaneous_with_scroll = false;
  std::vector<int> require_to_fail, simultaneous_with, blocks;
  std::vector<peach::arbitration::Group> groups;
};

struct Touch {
  int id = 0;
  double x = 0, y = 0;
};

struct PointerTarget {
  int pointer = 0;
  std::vector<int> recognizers;
  bool scroll_claimed = false;
};

struct Frame {
  double left = 0, top = 0, width = 0, height = 0;
};

// one pointer change as the recognizers see it: the changed contact and every
// contact still down after it
struct PointerEvent {
  double x = 0, y = 0, time = 0;
  // the pointer's own clock, which a pan's samples read; unset reads the core
  // clock
  double timestamp = kUnset;
  Touch changed;
  std::vector<Touch> touches, changed_touches, previous_touches;
  std::optional<Frame> usable_bounds;
};

enum class Phase : uint8_t { kDown, kMove, kUp, kCancel };

enum class WheelPhase : uint8_t {
  kDelta = 0,
  kEnd = 1,
  kCancel = 2,
  kPinchStart = 3,
  kPinchChange = 4,
  kPinchEnd = 5,
};

struct WheelEvent {
  double x = 0, y = 0;
  // normalized CSS px deltas for kDelta, or raw (scale, rotationDeg) for kPinch*
  double dx = 0, dy = 0;
  double time = 0;
  bool zoom = false;
};

enum class Source : uint8_t { kTouch, kPointer, kWheel };

struct Event {
  int recognizer = 0;
  int state = kPossible, old_state = kPossible;
  int pointers = 0;
  double x = 0, y = 0, absolute_x = 0, absolute_y = 0;
  double duration = kUnset;
  double translation_x = 0, translation_y = 0, velocity_x = 0, velocity_y = 0;
  // a pinch's scale or a rotation's radians, and its focal point or anchor in
  // the node
  double scale = 0, rotation = 0, focal_x = 0, focal_y = 0;
  // the core clock when it was published
  double time = 0;
  // a pan's sample clock at the change
  double timestamp = kUnset;
  // it carries the translation and velocity
  bool motion = false;
  // the hover or native view pointer is inside its view
  bool pointer_inside = false;
  // it reports the last pointer, as an app or api state change and an
  // arbitration cancel do
  bool last_pointer = false;
  // a finger, a mouse or pen, or a trackpad wheel or magnify
  Source source = Source::kTouch;
};

// a surface point in a recognizer's view, as ios locationInView gives it, with
// the view's size and the hit slop the view itself declares
struct Located {
  double x = 0, y = 0, width = 0, height = 0;
  HitSlop slop;
  // the view is a scroll view
  bool scroll = false;
  // a css descendant overflowing the view's own box received the hit
  bool hit_descendant = false;
};

struct PanValues {
  double x = 0, y = 0, velocity_x = 0, velocity_y = 0, start_x = 0, start_y = 0;
};

inline Located locate_in(const Frame& frame, double x, double y) {
  return {x - frame.left, y - frame.top, frame.width, frame.height, {}, false};
}

class Arena {
 public:
  // a surface point in the attached node; false when it has no layout
  using Locate = std::function<bool(int recognizer, double x, double y, Located& out)>;
  using Emit = std::function<void(const Event&)>;
  // the axes of scroll containers under the recognizer's node that consume
  // a drag along (dx, dy), which a pan yields to
  using ScrollAxes = std::function<void(int recognizer, double dx, double dy, bool& vertical, bool& horizontal)>;

  // arbitration is its owner's, which installs the relation graphs
  Arena(peach::arbitration::Arbitrator& arbitration, Locate locate, Emit emit, ScrollAxes scroll_axes = nullptr);
  ~Arena();
  Arena(const Arena&) = delete;
  Arena& operator=(const Arena&) = delete;

  void set_android(bool android);
  // arbitration callbacks for events and recognizers that are not the
  // arena's, which a host feeding its own recognizers to the same arbitrator
  // receives
  void set_host(peach::arbitration::Callbacks* host) { host_ = host; }
  // adding an attached recognizer again keeps its state and restarts its
  // progress, as a reattached gesture-handler recognizer does
  void add(int recognizer, const Config& config);
  void update(int recognizer, const Config& config);
  void remove(int recognizer);
  void reset();
  int state(int recognizer) const;
  // the state last published, which arbitration may hold behind state()
  int visible(int recognizer) const;
  bool target_actions(int recognizer) const;
  void pointer_order(std::vector<int>& tags) const;
  void track(int tag, const std::vector<int>& pointers);
  const Config* config(int recognizer) const;
  double pinch_scale(int recognizer) const;
  double transform_velocity(int recognizer) const;
  void set_pinch_scale(int recognizer, double scale);
  double rotation(int recognizer) const;
  void set_rotation(int recognizer, double rotation);
  PanValues pan_values(int recognizer) const;
  void set_pan_translation(int recognizer, double x, double y);
  std::optional<std::pair<double, double>> tap_location(int recognizer) const;

  // recognizers attached along the hit path, the hit node's first. once a
  // scroll container on the path has claimed the drag, its tap and long press
  // recognizers are cancelled and see nothing more of that touch, as uikit
  // cancels touch observers when a scroll view begins scrolling
  void pointer(const std::vector<int>& path, Phase phase, const PointerEvent& event, bool scroll_claimed = false,
               const std::vector<PointerTarget>& targets = {});
  // one pointer change to one recognizer, for a host that already chose the
  // recognizers and the touches each tracks
  void feed(int recognizer, Phase phase, const PointerEvent& event);
  void hover(int pointer, const std::vector<int>& path, double x, double y, double time);
  // trackpad wheel pan and pinch/magnify routed through the shared arena; returns true if consumed
  bool wants_wheel() const;
  bool wheel(const std::vector<int>& path, WheelPhase phase, const WheelEvent& event);
  void end_wheel(bool success, double now, bool snap_to_target = true);
  // fires the timers due by now in deadline order; now is the caller's clock, which may step back
  void advance(double now, bool advance_wheel = true);
  // the earliest timer deadline, NaN when none is armed
  double next_deadline() const;
  // react-native-gesture-handler setGestureState; manual_pointers, when not
  // -1, is the touch count an app's state manager reports
  void set_state(int recognizer, int state, int manual_pointers = -1);
  // GestureHandler.cancel: an in-flight recognizer runs its cleanup and
  // cancels
  void cancel(int recognizer);
  // a settled recognizer is possible again for a new pointer
  void reset_for_pointer(int recognizer);
  // the activations through set_state
  int activations(int recognizer) const;
  // the cleanup runs of the recognizers with timers to clear
  int cleanups(int recognizer) const;
  // whether the pan stood down for a scroll container under it this touch
  bool yielded(int recognizer) const;
  // runs an arbitration call whose callbacks reach these recognizers
  void arbitrate(const std::function<void(peach::arbitration::Callbacks&)>& run);

 private:
  struct Recognizer;

  Recognizer* find(int tag);
  const Recognizer* find(int tag) const;
  bool local(const Recognizer& r, double x, double y, double& lx, double& ly) const;
  bool contains(const Recognizer& r, const PointerEvent& event) const;
  bool fail_or_cancel_outside(Recognizer& r, const PointerEvent& event);
  struct Motion {
    double translation_x = 0, translation_y = 0, velocity_x = 0, velocity_y = 0;
  };
  void transition(Recognizer& r, int state, int pointers, double x, double y, double duration, int old_state = -1,
                  const Motion* motion = nullptr, bool last_pointer = false);
  void emit_state(Event event);
  void schedule(Recognizer& r, int timer, double at);
  void clear_timer(Recognizer& r, int timer);
  void cleanup(Recognizer& r);
  void dispatch(Recognizer& r, Phase phase, const PointerEvent& event);
  bool filter_input(Recognizer& r, Phase phase, PointerEvent& event);
  bool control_interrupted(const Recognizer& r) const;
  bool target_actions(const Recognizer& r) const;
  void cancel_controls();

  void tap_down(Recognizer& r, const PointerEvent& event);
  void tap_move(Recognizer& r, const PointerEvent& event);
  void tap_up(Recognizer& r, const PointerEvent& event);
  void tap_fire(Recognizer& r, int timer);
  bool uikit_tap(Recognizer& r, Phase phase, const PointerEvent& event);
  void uikit_timed(Recognizer& r, Phase phase, const PointerEvent& event);
  void uikit_timed_fire(Recognizer& r, int timer);
  void long_press_down(Recognizer& r, const PointerEvent& event);
  void long_press_move(Recognizer& r, const PointerEvent& event);
  void long_press_up(Recognizer& r, const PointerEvent& event);
  void long_press_fire(Recognizer& r);
  struct PanSample;
  PanSample pan_sample(Recognizer& r, const PointerEvent& event, bool velocity);
  void pan_velocity(Recognizer& r, double x, double y, double t);
  bool pan_custom_criteria(const Recognizer& r) const;
  bool pan_should_activate(const Recognizer& r, double dx, double dy) const;
  bool pan_yields(const Recognizer& r, double dx, double dy) const;
  void pan_update(Recognizer& r, double x, double y, int pointers);
  void pan_down(Recognizer& r, const PointerEvent& event);
  void uikit_pan(Recognizer& r, Phase phase, const PointerEvent& event);
  void pan_move(Recognizer& r, const PointerEvent& event);
  void pan_up(Recognizer& r, const PointerEvent& event);
  void pan_fire(Recognizer& r);
  void pan_state(Recognizer& r, int state);
  void fling_down(Recognizer& r, const PointerEvent& event);
  void fling_move(Recognizer& r, const PointerEvent& event);
  void fling_up(Recognizer& r, const PointerEvent& event);
  void fling_fire(Recognizer& r);
  void manual(Recognizer& r, Phase phase, const PointerEvent& event);
  void hover(Recognizer& r, Phase phase, const PointerEvent& event);
  void native_view(Recognizer& r, Phase phase, const PointerEvent& event);
  void native_view_update(Recognizer& r, const PointerEvent& event, int pointers, bool inside);
  void native_control(Recognizer& r, Phase phase, const PointerEvent& event);
  void native_control_active(Recognizer& r, const PointerEvent& event, int pointers, bool inside);
  void two_touch(Recognizer& r, const PointerEvent& event, Phase phase);
  void uikit_two_touch(Recognizer& r, const PointerEvent& event, Phase phase);
  void two_touch_values(const Recognizer& r, Event& event) const;
  void two_touch_emit(Recognizer& r, int state, int old_state, int pointers, bool update);
  void emit_update(const Event& event);
  void wheel_fire(Recognizer& r);
  void tick_wheel(double now);
  void finish_wheel(int& active_tag, bool success, double now, bool snap_to_target = true);
  void emit_wheel(Recognizer& r, int state, int old_state, double vx, double vy, bool update);

  // arbitration: events wait in events_ under ids while the arbitrator
  // holds them, and it publishes or cancels them through a Relay
  class Relay;
  void track(int tag, const std::vector<Touch>& touches);
  void handle(const Event& event);
  void emit_visible(const Event& event);
  void cancel_native(const Event& event, bool visible);

  Locate locate_;
  Emit emit_;
  ScrollAxes scroll_axes_;
  bool android_ = false;
  double now_ = 0;
  uint64_t timer_sequence_ = 0;
  peach::arbitration::Arbitrator& arbitration_;
  peach::arbitration::Callbacks* host_ = nullptr;
  struct Recognizers;
  std::unique_ptr<Recognizers> recognizers_;
  // native control arbitration walks registration order.
  std::vector<Recognizer*> order_;
  std::vector<Recognizer*> armed_timers_;
  std::map<int, std::vector<int>> hovers_;
  int wheel_pan_tag_ = 0, wheel_pinch_tag_ = 0;
  bool wheel_safari_ = false;
  // the arena's events take negative ids, so a host's own events can share
  // the arbitrator under positive ones
  std::map<int, Event> events_;
  std::vector<int> live_;
  int next_event_ = 0, depth_ = 0;
};

// the core abi's recognizer declarations share a graph, including composition
// groups; gesture-handler hosts send their own graphs per detector
class ConfigGraphs {
 public:
  ConfigGraphs(Arena& arena, peach::arbitration::Arbitrator& arbitration) : arena_(arena), arbitration_(arbitration) {}
  void add(int recognizer, const Config& config);
  void update(int recognizer, const Config& config);
  void remove(int recognizer);
  void reset();
  void begin_batch();
  void end_batch();

 private:
  void relate(int tag);

  Arena& arena_;
  peach::arbitration::Arbitrator& arbitration_;
  bool batching_ = false;
  std::set<int> dirty_relations_;
};

}  // namespace peach::input::gesture
