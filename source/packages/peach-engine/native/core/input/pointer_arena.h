#ifndef PEACH_CORE_INPUT_POINTER_ARENA_H_
#define PEACH_CORE_INPUT_POINTER_ARENA_H_

// one surface's pointer input over the scene lanes: hit testing through
// scroll offsets and clips, each scroll container's drag and momentum, the
// gesture recognizers attached along the hit path, and touch delivery to the
// nearest node observing touches. the core tells it which slots scroll and
// observe touches and which recognizers each slot carries; it writes scroll
// offsets through `Host::scrolled`.

#include <cstdint>
#include <memory>
#include <map>
#include <set>
#include <span>
#include <tuple>
#include <optional>
#include <unordered_map>
#include <utility>
#include <unordered_set>
#include <vector>

#include "../peach_core.h"
#include "../controls/control.h"
#include "gesture_arena.h"
#include "scroll_gesture.h"
#include "shell_scroll_handoff.h"
#include "touch_action.h"

namespace peach::input {

struct HitStyle { bool self = true, children = true, hidden = false; };

struct Host {
  void* user = nullptr;
  bool (*scrolls)(void* user, int slot) = nullptr;
  bool (*observes_touch)(void* user, int slot) = nullptr;
  // the deepest node under x, y on the surface from root, a nested text span
  // included, or -1; the host owns hit testing, so every tier shares one
  int (*hit)(void* user, int root, double x, double y) = nullptr;
  // a container's offset moved; the core writes the scroll lanes
  // velocities in points per millisecond
  void (*scrolled)(void* user, int slot, double x, double y, double vx, double vy, double time,
                   peach_scroll_source source) = nullptr;
  // a touch phase for the observing slot at x, y on the surface and
  // local_x, local_y in the slot
  void (*touched)(void* user, int slot, peach_touch_phase phase, uint32_t pointer, double x, double y,
                  double local_x, double local_y, double time) = nullptr;
  void (*gesture)(void* user, int slot, const gesture::Event& event) = nullptr;
  void (*gesture_pointers)(void* user, int tag, peach_pointer_phase phase,
      const peach_pointer_point* points, size_t count, double time, bool content_touch) = nullptr;
  peach_status (*nested_scroll)(void* user, int slot, const peach_nested_scroll_event& request,
                                peach_nested_scroll_result& result) = nullptr;
  double (*scroll_extent)(void* user, int slot, bool horizontal) = nullptr;
  bool (*scrolls_both_axes)(void* user, int slot) = nullptr;
  double (*settle_scroll)(void* user, int slot, int axis, double goal, double cross, double start) = nullptr;
  bool (*css_local_point)(void* user, int slot, double& x, double& y) = nullptr;
  bool (*css_scroll_container)(void* user, int slot) = nullptr;
  // a timed scroll reached its offset or was interrupted
  void (*scroll_animation_ended)(void* user, int slot, double time) = nullptr;
  // the slot's own touch-action bits
  uint8_t (*touch_action)(void* user, int slot) = nullptr;
  // whether a finger can scroll this css box, so a box that only clips answers no
  bool (*css_user_scrolls)(void* user, int slot) = nullptr;
  // the observer's moves inside the slop arrive as PEACH_TOUCH_MOVED_IN_SLOP
  bool (*holds_touch_slop)(void* user, int slot) = nullptr;
  const double* (*css_hit_slop)(void* user, int slot) = nullptr;
  // a right-to-left css scroller rests at its right edge, so scrollLeft runs negative toward the start
  bool (*right_to_left)(void* user, int slot) = nullptr;
  // the element whose children the native view at slot holds, or -1
  int (*content_owner)(void* user, int slot) = nullptr;
  // externally owned scroll containers along a contact's path: read down offset and check
  // whether the container consumes drag (dx, dy) from that offset
  bool (*scroll_offset)(void* user, int slot, double& x, double& y) = nullptr;
  bool (*scroll_consumes)(void* user, int slot, double start_x, double start_y, double dx, double dy) = nullptr;
};

// a container's content is its children, the way react native's scroll view
// sizes to its content container
double content_extent(int slot, bool horizontal);
// a peach_scroll_props record as transaction payload bytes, false when a
// value is out of range; decode reads bytes encode wrote
bool encode_scroll_props(const peach_scroll_props& props, std::vector<uint8_t>& out);
scroll::ScrollProps decode_scroll_props(const uint8_t* bytes, size_t length);

// a slot's box on its surface through its ancestors' offsets and scrolls
gesture::Frame scene_frame(int slot);
bool point_in_parent(int slot, double& x, double& y);

class PointerArena {
 public:
  explicit PointerArena(const Host& host);

  void set_device(peach_personality personality, double scale);
  // a slot left the tree; its scroll state and recognizers go with it
  void retire(int slot);
  void stop_scroll(int slot);
  void set_props(int slot, const scroll::ScrollProps& props);
  void apply_content_offsets(double time);
  const scroll::ScrollProps& props(int slot) const;
  scroll::Range scroll_range(int slot, bool horizontal, double extraTrailingInset = 0) const;
  int tracked_scroll() const { return claimed_; }
  // the primary down stopped a decelerating container, which makes it no tap
  bool stopped_scroll() const { return stopped_; }
  // content above a scroll node's offset changed extent by delta (scroll_gesture.h shift)
  void shift(int slot, double delta, double time);
  void scroll_to(int slot, double x, double y, bool allow_overflow, double time,
                 peach_scroll_source source = PEACH_SCROLL_PROGRAMMATIC);
  // a timed scroll to a clamped offset on UIKit's setContentOffset:animated:
  // curve; the offset first moves on the frame after the one that starts it
  void animate_scroll(int slot, double x, double y);
  // recognizer tags are the core's, unique for the core's lifetime
  void add_recognizer(int slot, int tag, const gesture::Config& config);
  void update_recognizer(int tag, const gesture::Config& config);
  void remove_recognizer(int tag);
  void begin_recognizer_batch() { graphs_.begin_batch(); }
  void end_recognizer_batch() { graphs_.end_batch(); }
  void set_recognizer_state(int tag, int state, int pointers);
  bool has_simultaneous_scroll_recognizer(int slot) const;
  void cancel_recognizer_touches(int tag);
  void cancel_scroll_touches(int slot, double time, std::optional<uint32_t> pointer = std::nullopt);
  bool allows_scroll_pan(int slot, uint8_t direction, bool can_scroll) const;
  bool recognizers_simultaneous(int a, int b) const { return arbitration_.allows_simultaneous(a, b); }
  // the hover stream, as gesture handler's host feeds it: hover recognizers on
  // the hit path get down entering, move staying and up leaving; an exit
  // leaves them all
  void hover(int root, bool exit, uint32_t id, double x, double y, double time,
             std::optional<int> hit = std::nullopt);
  bool wants_wheel() const { return recognizers_.wants_wheel(); }
  bool wheel(int root, gesture::WheelPhase phase, const gesture::WheelEvent& event);
  void reset();
  enum ControlPanPhase { kControlDown, kControlMove, kControlEnd, kControlCancel, kControlTouchEnd };
  bool control_pan(int owner, int surface, uint32_t pointer, ControlPanPhase phase, int pan,
                   controls::Touch sample, double delivery_time);
  void clear_control_pans(int owner, int surface);
  ShellScrollHandoff& shell_scroll_handoff() { return shell_scroll_handoff_; }
  // PEACH_E_STATE for a down of a pointer already down. the first pointer
  // down drives the scroll containers under it; every pointer feeds the
  // recognizers on its own hit path and its own touch stream
  peach_status pointers(int root, peach_pointer_phase phase, const peach_pointer_point* points,
                        size_t count, double time, const int* hits = nullptr, bool native_view_touches = false,
                        const uint8_t* delays_content_touches = nullptr,
                        gesture::Source source = gesture::Source::kTouch);
  bool view_touch(uint32_t pointer, peach_touch_phase phase, double x, double y, double time);
  int tap_target(int hit) const;
  // one display tick: recognizer timers, then every decelerating container
  peach_status frame(double now);
  bool frame_of(int slot, gesture::Frame& frame) const;
  bool retains(int slot) const;
  void retained_slots(std::vector<int>& slots) const;
  bool has_active_drag(uint32_t pointer) const { return inspect_drag(pointer, nullptr); }
  // whether a page gesture must leave this pan to the content: a recognizer is dragging, or the
  // touch began where touch-action leaves the pan to the page's own pointer handlers
  bool owns_pan(uint32_t pointer, uint8_t direction) const;
  // a touch that lands on this node starts no tap, here or on the nodes around it
  void set_owns_tap(int slot, bool owns) {
    if (owns) own_taps_.insert(slot);
    else if (!own_taps_.empty()) own_taps_.erase(slot);
  }
  const std::vector<int>* tracked_pointers(int tag) const { return arbitration_.tracked_pointers(tag); }
  bool track_pending_back_pans(uint32_t pointer, bool leftward, std::vector<int>& tags) const {
    return inspect_drag(pointer, &tags, leftward);
  }
  bool pans_failed(std::span<const int> tags) const;
  bool native_gesture_blocked(int slot) const;
  bool scrolling(int slot) const {
    if (timed_.contains(slot) || animating_.contains(slot)) return true;
    const auto found = gestures_.find(slot);
    return found != gestures_.end() && found->second.dragging();
  }
  double next_frame(double now) const;

 private:
  bool inspect_drag(uint32_t pointer, std::vector<int>* pending, bool leftward = false) const;
  struct Hit {
    // the hit node, then its ancestors
    std::vector<int> path;
    // scroll containers under the point, innermost first
    std::vector<int> scrolls;
  };
  enum class ScrollClaim { kNone, kNative, kCss };
  struct ScrollStart {
    int slot = -1;
    double x = 0, y = 0;
  };
  // a pointer that is down and the hit path captured at its down
  struct Contact {
    uint32_t id = 0;
    double x = 0, y = 0;
    std::vector<int> path;
    std::vector<ScrollStart> scroll_starts;
    uint8_t touch_action = touch_action::kAuto;
    ScrollClaim scroll_claim = ScrollClaim::kNone;
    int scroll_claim_slot = -1;
    bool delays_content_touches = false;
  };
  struct Held {
    peach_touch_phase phase;
    double x, y, time;
  };
  struct HeldGesture {
    int slot;
    gesture::Event event;
  };
  // one touch as its observing node receives it, under the recognizers on
  // its hit path
  struct Stream {
    uint32_t pointer = 0;
    gesture::Source source = gesture::Source::kTouch;
    int observer = -1;
    std::vector<int> recognizers;
    std::vector<int> undecided, recognized;
    std::vector<Held> held;
    // live while its pointer is down; a done stream delivers nothing more
    bool live = false, began = false, done = false, native_view_touches = false, scrolled = false;
    bool delays_content_touches = false;
    // a slop-holding observer's touch, still inside the slop around start
    bool in_slop = false;
    double x = 0, y = 0, start_x = 0, start_y = 0;
    std::vector<int> content_recognizers;
    std::vector<HeldGesture> after_touch;
  };
  struct NestedScroll {
    scroll::ScrollGesture motion{scroll::ScrollPersonality(PEACH_PERSONALITY_ANDROID)};
    std::vector<int> slots;
    std::vector<scroll::NestedScrollOffset> offsets;
    double last_offset = 0;
    bool protocol = false, non_touch = false, live = true;
  };
  Hit hit_path(int root, int hit, double x, double y) const;
  uint8_t effective_touch_action(const std::vector<int>& path) const;
  bool css_scroll_container(int slot) const;
  void scroll_axes(int slot, bool& vertical, bool& horizontal) const;
  void pan_scroll_axes(int tag, double dx, double dy, bool& vertical, bool& horizontal) const;
  scroll::ScrollGesture& gesture(int slot);
  void settle_scroll(int slot, scroll::ScrollGesture& gesture);
  double extent(int slot, bool horizontal) const;
  void configure(int slot);
  void publish(int slot, double time, peach_scroll_source source = PEACH_SCROLL_USER);
  bool begin_nested(int slot, double initial_offset, double x, double y, double time);
  void configure_nested(NestedScroll& nested);
  void publish_nested(NestedScroll& nested, double time);
  peach_nested_scroll_result dispatch_nested(int slot, uint32_t phase, uint32_t type,
                                              double delta = 0, double consumed = 0,
                                              bool fling_consumed = false);
  void erase_nested(size_t index);
  bool stop_nested(int slot);
  // touches feed every recognizer on the path but hover ones, the hover stream only those
  std::vector<int> recognizers_on(const std::vector<int>& path, bool hover = false) const;
  std::unordered_set<int> own_taps_;
  int owner(int tag) const;
  void feed(gesture::Phase phase, const std::vector<Contact>& changed, double time,
            ScrollClaim claim = ScrollClaim::kNone, int claim_slot = -1);
  bool simultaneous_with_scroll(int tag, int scroll_slot) const;
  bool follows_content_touch(int tag) const;
  void feed_content_touch(const Stream& stream, peach_touch_phase phase, double x, double y, double time);
  void emitted(gesture::Event event);
  bool cancels(int tag) const;
  bool delays_began(int tag) const;
  bool delays_ended(int tag) const;
  void deliver(Stream& stream, peach_touch_phase phase, double x, double y, double time);
  void touch(Stream& stream, peach_touch_phase phase, double x, double y, double time);
  void cancel_touch(Stream& stream, double time);
  void settle(double time);
  Stream* stream(uint32_t pointer);

  Host host_;
  ShellScrollHandoff shell_scroll_handoff_;
  struct ControlPan {
    int slot;
    peach_node handle;
    uint32_t kind;
    controls::Touch last;
    bool ended = false;
  };
  std::map<std::tuple<int, int, uint32_t>, ControlPan> control_pans_;
  peach_personality personality_ = PEACH_PERSONALITY_IOS;
  double scale_ = 1;
  std::unordered_map<int, scroll::ScrollGesture> gestures_;
  std::set<int> animating_;
  struct TimedScroll { double from_x, from_y, x, y, start; };
  std::map<int, TimedScroll> timed_;
  int advancing_timed_slot_ = -1;
  bool advancing_timed_interrupted_ = false;
  bool advancing_timed_step_ = false;
  void end_timed(int slot, double time);
  std::unordered_map<int, scroll::ScrollProps> props_;
  std::set<int> pending_content_offsets_;
  peach::arbitration::Arbitrator arbitration_;
  gesture::Arena recognizers_;
  gesture::ConfigGraphs graphs_{recognizers_, arbitration_};
  // each slot's recognizer tags
  std::unordered_map<int, std::vector<int>> attached_;
  std::unordered_map<int, int> recognizer_slots_;
  double time_ = 0;
  // in down order
  std::vector<Contact> contacts_;
  // the pointer whose drag the scroll containers in chain_ follow
  bool down_ = false;
  uint32_t pointer_ = 0;
  std::vector<int> chain_;
  int claimed_ = -1;
  double down_x_ = 0, down_y_ = 0, down_time_ = 0;
  std::vector<std::shared_ptr<NestedScroll>> nested_;
  int active_nested_ = -1;
  int protocol_target_ = -1;
  peach_status nested_status_ = PEACH_OK;
  // the down stopped a decelerating container, which takes the touch as a
  // scroll drag would
  bool stopped_ = false;
  std::vector<Stream> streams_;
};

}  // namespace peach::input

#endif
