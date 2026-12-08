#ifndef PEACH_CORE_GESTURE_H_
#define PEACH_CORE_GESTURE_H_

// the gesture extension (specs/peach/core-abi.md): recognizers are data
// attached to nodes. the core feeds each the pointers that hit its node and
// decides activation and cancellation through the relations below before it
// publishes a PEACH_EVENT_GESTURE. an update carries its state as both state
// and old_state. a pinch reports scale and a rotation radians (clockwise
// positive), each with its focal point in the node as focal_x, focal_y and its
// scalar velocity per second as velocity_x; x, y and the surface position
// stay 0, as gesture-handler reports neither.

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_recognizer_kind {
  PEACH_RECOGNIZER_TAP = 1,
  PEACH_RECOGNIZER_PAN = 2,
  PEACH_RECOGNIZER_LONG_PRESS = 3,
  PEACH_RECOGNIZER_PINCH = 4,
  PEACH_RECOGNIZER_ROTATION = 5,
  PEACH_RECOGNIZER_FLING = 6,
  // begins on a touch inside its view and moves on only through
  // peach_core_set_recognizer_state
  PEACH_RECOGNIZER_MANUAL = 7,
  // fed only by peach_input_hover
  PEACH_RECOGNIZER_HOVER = 8,
  PEACH_RECOGNIZER_NATIVE_VIEW = 9,
} peach_recognizer_kind;

// react-native-gesture-handler's state numbers
typedef enum peach_gesture_state {
  PEACH_GESTURE_POSSIBLE = 0,
  PEACH_GESTURE_FAILED = 1,
  PEACH_GESTURE_BEGAN = 2,
  PEACH_GESTURE_CANCELLED = 3,
  PEACH_GESTURE_ACTIVE = 4,
  PEACH_GESTURE_ENDED = 5,
} peach_gesture_state;

typedef enum peach_recognizer_flag {
  PEACH_RECOGNIZER_DISABLED = 1,
  // shouldCancelWhenOutside: leaving the node's area fails or cancels it
  PEACH_RECOGNIZER_CANCELS_WHEN_OUTSIDE = 2,
  // hit_slop replaces the node's bounds as the area the recognizer accepts
  PEACH_RECOGNIZER_HIT_SLOP = 4,
  // avgTouches: an android pan follows the centroid, not the latest pointer
  PEACH_RECOGNIZER_AVG_TOUCHES = 8,
  // manualActivation: an ios pinch or rotation waits in BEGAN
  PEACH_RECOGNIZER_MANUAL_ACTIVATION = 16,
  // native view: shouldActivateOnStart, shouldCancelWhenOutside=false,
  // UIControl target actions, disallowInterruption, yieldsToContinuousGestures
  PEACH_RECOGNIZER_ACTIVATE_ON_START = 32,
  PEACH_RECOGNIZER_STAYS_WHEN_OUTSIDE = 64,
  PEACH_RECOGNIZER_UI_CONTROL = 128,
  PEACH_RECOGNIZER_DISALLOW_INTERRUPTION = 256,
  PEACH_RECOGNIZER_YIELDS_TO_CONTINUOUS = 512,
  // a tap that fails once its touch leaves the platform's touch slop, as a
  // browser's click does
  PEACH_RECOGNIZER_FAILS_PAST_TOUCH_SLOP = 1024,
  // trackpad wheel pan (opt-in) or trackpad pinch/magnify
  PEACH_RECOGNIZER_WHEEL = 2048,
  // recognizes simultaneously with descendant scroll views under the pointer
  PEACH_RECOGNIZER_SIMULTANEOUS_WITH_SCROLL = 4096,
} peach_recognizer_flag;

// react-native-gesture-handler's hitSlop: insets outward from each side, and
// a width or height anchored to the side given; NaN leaves a field unset
typedef struct peach_hit_slop {
  double left, top, right, bottom, width, height;
} peach_hit_slop;

// each field takes effect only with its bit in the record's set mask; the
// rest are the surface personality's defaults
typedef enum peach_tap_field {
  PEACH_TAP_TAPS = 1,
  PEACH_TAP_MAX_DURATION = 2,
  PEACH_TAP_MAX_DELAY = 4,
  PEACH_TAP_MAX_DIST = 8,
  PEACH_TAP_MAX_DELTA_X = 16,
  PEACH_TAP_MAX_DELTA_Y = 32,
  PEACH_TAP_MIN_POINTERS = 64,
} peach_tap_field;

typedef struct peach_tap_config {
  uint32_t set;
  uint32_t taps, min_pointers;
  double max_duration_ms, max_delay_ms, max_dist, max_delta_x, max_delta_y;
} peach_tap_config;

typedef enum peach_long_press_field {
  PEACH_LONG_PRESS_MIN_DURATION = 1,
  PEACH_LONG_PRESS_MAX_DIST = 2,
  PEACH_LONG_PRESS_POINTERS = 4,
} peach_long_press_field;

typedef struct peach_long_press_config {
  uint32_t set;
  uint32_t pointers;
  double min_duration_ms, max_dist;
} peach_long_press_config;

typedef enum peach_pan_field {
  PEACH_PAN_MIN_POINTERS = 1,
  PEACH_PAN_MAX_POINTERS = 2,
  PEACH_PAN_MIN_DIST = 4,
  PEACH_PAN_MIN_VELOCITY = 8,
  PEACH_PAN_MIN_VELOCITY_X = 16,
  PEACH_PAN_MIN_VELOCITY_Y = 32,
  PEACH_PAN_ACTIVE_OFFSET_X = 64,
  PEACH_PAN_ACTIVE_OFFSET_Y = 128,
  PEACH_PAN_FAIL_OFFSET_X = 256,
  PEACH_PAN_FAIL_OFFSET_Y = 512,
  PEACH_PAN_ACTIVATE_AFTER_LONG_PRESS = 1024,
} peach_pan_field;

// an offset range is {start, end} in points from the down; an infinite side
// is unbounded, as react-native-gesture-handler's unset start or end
typedef struct peach_pan_config {
  uint32_t set;
  uint32_t min_pointers, max_pointers;
  double min_dist, min_velocity, min_velocity_x, min_velocity_y;
  double active_offset_x[2], active_offset_y[2], fail_offset_x[2], fail_offset_y[2];
  double activate_after_long_press_ms;
} peach_pan_config;

typedef enum peach_fling_field {
  PEACH_FLING_POINTERS = 1,
  PEACH_FLING_DIRECTION = 2,
} peach_fling_field;

// react-native-gesture-handler's Directions bits; a diagonal sets two
typedef enum peach_fling_direction {
  PEACH_FLING_RIGHT = 1,
  PEACH_FLING_LEFT = 2,
  PEACH_FLING_UP = 4,
  PEACH_FLING_DOWN = 8,
} peach_fling_direction;

// the pointers a fling needs and the directions it recognizes; unset is one
// pointer swiping right
typedef struct peach_fling_config {
  uint32_t set;
  uint32_t pointers, direction;
} peach_fling_config;

typedef enum peach_gesture_group_kind {
  PEACH_GESTURE_RACE = 1,
  PEACH_GESTURE_EXCLUSIVE = 2,
  PEACH_GESTURE_SIMULTANEOUS = 3,
} peach_gesture_group_kind;

typedef struct peach_gesture_group_member {
  const peach_recognizer* recognizers;
  size_t recognizer_count;
} peach_gesture_group_member;

typedef struct peach_gesture_group {
  peach_gesture_group_kind kind;
  const peach_gesture_group_member* members;
  size_t member_count;
} peach_gesture_group;

typedef struct peach_recognizer_desc {
  peach_recognizer_kind kind;
  uint32_t flags;
  peach_hit_slop hit_slop;
  // control touch delivery to the nodes observing touches under it, as
  // UIGestureRecognizer's properties: cancelsTouchesInView,
  // delaysTouchesBegan and delaysTouchesEnded
  peach_toggle cancels_touches_in_view, delays_touches_began, delays_touches_ended;
  peach_tap_config tap;
  peach_long_press_config long_press;
  // requireToFail: activates only once these fail
  const peach_recognizer* require_to_fail;
  size_t require_to_fail_count;
  // simultaneousWith: either side naming the other lets both be active
  const peach_recognizer* simultaneous_with;
  size_t simultaneous_with_count;
  // block: these wait for this one to fail
  const peach_recognizer* blocks;
  size_t blocks_count;
  peach_pan_config pan;
  peach_fling_config fling;
  // composition branches retain their native group semantics
  const peach_gesture_group* groups;
  size_t group_count;
  // native linear ease window in ms for wheel/trackpad updates (0 = immediate)
  double wheel_smoothing_ms;
} peach_recognizer_desc;

peach_status peach_txn_add_recognizer(peach_txn* txn, peach_node node, const peach_recognizer_desc* desc,
                                      peach_recognizer* out);
// replaces a recognizer's record; its kind stays
peach_status peach_txn_set_recognizer(peach_txn* txn, peach_recognizer recognizer,
                                      const peach_recognizer_desc* desc);
peach_status peach_txn_remove_recognizer(peach_txn* txn, peach_recognizer recognizer);
// react-native-gesture-handler's setGestureState, as a manual recognizer or a
// pan with PEACH_RECOGNIZER_MANUAL_ACTIVATION takes it: only the allowed
// transitions apply, outside any open transaction. pointers below zero report
// the recognizer's own count
peach_status peach_core_set_recognizer_state(peach_core* core, peach_recognizer recognizer,
                                             peach_gesture_state state, int32_t pointers);

typedef struct peach_gesture_pointer {
  uint32_t pointer, stationary;
  double x, y, surface_x, surface_y;
} peach_gesture_pointer;

typedef struct peach_gesture_host {
  void* user;
  int (*event)(void* user, peach_recognizer recognizer, const peach_gesture_event* event,
                  double time_ms, uint32_t compatibility_event);
  void (*pointer)(void* user, peach_recognizer recognizer, peach_pointer_phase phase,
                  const peach_gesture_pointer* points, size_t count, double time_ms, uint32_t content_touch);
  int (*can_activate_pan)(void* user, peach_recognizer recognizer, const int* pointers, size_t count);
} peach_gesture_host;

typedef struct peach_recognizer_info {
  peach_recognizer recognizer;
  peach_node node;
  peach_recognizer_kind kind;
  uint32_t flags;
  peach_toggle cancels_touches_in_view, delays_touches_began, delays_touches_ended;
} peach_recognizer_info;

peach_status peach_core_set_gesture_host(peach_core* core, const peach_gesture_host* host);
// 0 disables pointer observation, 1 observes all batches, 2 observes while tracking.
peach_status peach_core_observe_gesture_pointers(peach_core* core, peach_recognizer recognizer,
    uint32_t observe);
size_t peach_core_recognizers(peach_core* core, peach_recognizer_info* out, size_t capacity);
// changes whenever the recognizers peach_core_recognizers lists can differ
uint64_t peach_core_recognizer_revision(const peach_core* core);
int peach_core_recognizers_simultaneous(peach_core* core, peach_recognizer a, peach_recognizer b);
peach_status peach_core_cancel_recognizer_touches(peach_core* core, peach_recognizer recognizer);

typedef int (*peach_responder_invoke)(void* user, peach_node node, uint32_t action, uint32_t phase);
peach_status peach_core_negotiate_responder(peach_core* core, peach_node target, uint32_t phase,
    peach_responder_invoke invoke, void* user, peach_node* out);
peach_node peach_core_current_responder(peach_core* core);
void peach_core_clear_responder(peach_core* core);

// a pointer moving with nothing pressed, its own stream beside touches: a
// hover recognizer on its hit path enters as began then active, updates while
// it stays and ends as the pointer leaves it or the surface
typedef enum peach_hover_phase {
  PEACH_HOVER_MOVE = 0,
  PEACH_HOVER_EXIT = 1,
} peach_hover_phase;
peach_status peach_input_hover(peach_core* core, peach_surface surface, peach_hover_phase phase,
                               uint32_t pointer, double x, double y, double time);
// 1 when a press at the last hover target would start a text selection, so a desktop pointer shows a text cursor
uint32_t peach_input_hover_text(peach_core* core, peach_surface surface);

typedef enum peach_wheel_result {
  // nothing in the core moved: a host that scrolls with its own views scrolls now
  PEACH_WHEEL_PASSED = 0,
  // the core scrolled one of its own scrollers
  PEACH_WHEEL_SCROLLED = 1,
  // a blocking observer is on the hit path: nothing scrolls until
  // peach_input_wheel_resolve answers the id in *held
  PEACH_WHEEL_HELD = 2,
  PEACH_WHEEL_PREVENTED = 3,
} peach_wheel_result;
// *held input flag for trackpad pinch/magnify through peach_input_wheel
// (low 2 bits: 0 start, 1 change, 2 end, 3 delta-based ctrl+wheel pinch)
#define PEACH_WHEEL_MAGNIFY_FLAG 0x80000000u
#define PEACH_WHEEL_PINCH_DELTA_FLAG (PEACH_WHEEL_MAGNIFY_FLAG | 3u)
// wheel or trackpad scroll input of dx, dy points at a surface point, reported
// before anything scrolls. the nearest node on the hit path observing wheel
// gets a PEACH_EVENT_WHEEL
peach_wheel_result peach_input_wheel(peach_core* core, peach_surface surface, double x, double y,
                                     double dx, double dy, double time, uint32_t* held);
// the client's answer to a held wheel, which scrolls unless prevented
peach_wheel_result peach_input_wheel_resolve(peach_core* core, peach_surface surface, uint32_t held,
                                             int prevented);

#ifdef __cplusplus
}
#endif

#endif
