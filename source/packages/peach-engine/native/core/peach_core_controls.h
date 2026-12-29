// the controls extension of peach_core.h: a platform control (a slider, a
// switch, a picker) is a record on a node. the core owns its value, the touch
// that moves it and the motion after a release; the client commits records
// and drains PEACH_EVENT_CONTROL. a control has no entry point of its own.
#ifndef PEACH_CORE_CONTROLS_H_
#define PEACH_CORE_CONTROLS_H_

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_control_kind {
  PEACH_CONTROL_RIPPLE = 17,
  PEACH_CONTROL_DRAWER = 16,
  PEACH_CONTROL_GLASS_FLEX = 18,
  PEACH_CONTROL_MENU_FLEX = 19,
  PEACH_CONTROL_SLIDER = 1,
  PEACH_CONTROL_SWITCH = 2,
  PEACH_CONTROL_SEGMENTED = 3,
  PEACH_CONTROL_BACK_PANEL = 11,
  PEACH_CONTROL_KEYBOARD = 7,
  PEACH_CONTROL_KEYBOARD_AVOIDANCE = 12,
  PEACH_CONTROL_TEXT_INPUT = 8,
  PEACH_CONTROL_WHEEL = 4,
  PEACH_CONTROL_DATE_PICKER = 9,
  PEACH_CONTROL_DATE_SPINNER = 10,
  PEACH_CONTROL_NUMBER_PICKER = 13,
  PEACH_CONTROL_COLOR_PICKER = 6,
  PEACH_CONTROL_KEYBOARD_CLIENT = 14,
  PEACH_CONTROL_MENU = 42,
  PEACH_CONTROL_BUTTON = 43,
  PEACH_CONTROL_SWIPE_ACTIONS = 44,
  PEACH_CONTROL_PICKER = 45,
  PEACH_CONTROL_GAUGE = 46,
  PEACH_CONTROL_SEARCH_CONTROLLER = 47,
  PEACH_CONTROL_SCROLL_EDGE = 48,
} peach_control_kind;

// event-only families carried by PEACH_EVENT_CONTROL
enum {
  PEACH_CONTROL_NAVIGATION_DRAIN = 0x7f04,
  PEACH_CONTROL_NAVIGATION_SEARCH = 0x7f05,
};

typedef enum peach_navigation_lifecycle_report {
  PEACH_NAVIGATION_WILL_APPEAR = 1,
  PEACH_NAVIGATION_DID_APPEAR = 2,
  PEACH_NAVIGATION_WILL_DISAPPEAR = 3,
  PEACH_NAVIGATION_DID_DISAPPEAR = 4,
  PEACH_NAVIGATION_DID_DETACH = 5,
} peach_navigation_lifecycle_report;

enum {
  PEACH_NAVIGATION_NATIVE_DISMISS = 0x100,
  PEACH_NAVIGATION_ANIMATED_POP = 0x200,
};

typedef enum peach_navigation_search_report {
  PEACH_NAVIGATION_SEARCH_TEXT_CHANGE = 1,
  PEACH_NAVIGATION_SEARCH_SUBMIT = 2,
  PEACH_NAVIGATION_SEARCH_CANCEL = 3,
  PEACH_NAVIGATION_SEARCH_FOCUS = 4,
  PEACH_NAVIGATION_SEARCH_BLUR = 5,
  PEACH_NAVIGATION_SEARCH_OPEN = 6,
  PEACH_NAVIGATION_SEARCH_CLOSE = 7,
} peach_navigation_search_report;

// a touch began moving the control, a sample was tracked (carrying the value
// before it), the value changed, the touch lifted or was cancelled, the
// interaction ended (after any motion the release began), and a committed
// record changed what the control shows
typedef enum peach_control_phase {
  PEACH_CONTROL_BEGAN = 0,
  PEACH_CONTROL_TRACKED = 1,
  PEACH_CONTROL_CHANGED = 2,
  PEACH_CONTROL_RELEASED = 3,
  PEACH_CONTROL_ENDED = 4,
  PEACH_CONTROL_SET = 5,
} peach_control_phase;

// the control's state after the event: a touch holds it, and it advances on
// display ticks. a text event's payload is utf-8 bytes, and one that continues
// is followed by the same control's next piece of that text. bits from
// PEACH_CONTROL_OWN up mean what the kind's header says
typedef enum peach_control_flags {
  PEACH_CONTROL_TOUCHED = 1,
  PEACH_CONTROL_RUNNING = 2,
  PEACH_CONTROL_TEXT = 4,
  PEACH_CONTROL_CONTINUES = 8,
  PEACH_CONTROL_OWN = 256,
} peach_control_flags;

// an accessibility increment or decrement, a press at values[0] points
// along the control, the node's laid out size having changed, which the
// component's layout callback sends until layout runs from the store, and a
// press that activates the control (an accessibility activate, or a tap the
// platform handles without tracking). kinds from PEACH_CONTROL_ACTION_OWN up
// mean what the control's header says
// each slot's control state lane: PEACH_CONTROL_STATE_STRIDE doubles that
// peach_scene_slots_lanes(6) addresses, written by the control and read by
// the client in place. a revision that rises with every write, the control's
// flags, then the values its kind's header lays out in a `State` enum
enum {
  PEACH_CONTROL_STATE_REVISION = 0,
  PEACH_CONTROL_STATE_FLAGS = 1,
  PEACH_CONTROL_STATE_VALUES = 2,
  PEACH_CONTROL_STATE_STRIDE = 16,
};

typedef enum peach_control_action_kind {
  PEACH_CONTROL_INCREMENT = 1,
  PEACH_CONTROL_DECREMENT = 2,
  PEACH_CONTROL_SEEK = 3,
  PEACH_CONTROL_RESIZED = 4,
  PEACH_CONTROL_ACTIVATE = 5,
  PEACH_CONTROL_RETIRE = 6,
  PEACH_CONTROL_ACTION_OWN = 256,
} peach_control_action_kind;

// stateless personality policy over an authored record: switch spring takes
// kind and target and returns six spring fields; switch metrics takes density,
// then ascending resource rows (dpi, thumb, padding, inset, track height), and
// returns width and height in points. an eased gradient takes four bezier
// coordinates, extra stops per transition, then (position, r, g, b, alpha)
// stops; returns that layout, with rounded rgb and unquantized alpha.
// segmented geometry takes count, width, height, selection, pixel scale, thumb
// inset, label inset, label margin, default symbol width and symbol count,
// then selected/inactive label widths and symbol widths. returns intrinsic
// width, thumb width/height, then (cell width, centre, label width, label margin,
// symbol margin) per segment. accessory selection takes visible, minimum
// height, extender count, registration count, then their measured heights;
// returns kind (0 none, 1 extender, 2 accessory), index, height, measured height.
// lift delay takes now, hang deadline, current lift, threshold and optionally
// nine native motion spring fields, returning the release delay. progress
// width takes progress and indeterminate and returns a percentage.
// slider geometry takes width/height, thumb width/height, track height, held,
// ios, position, model position, model lift, grow width/height, tick size/offset,
// tick settled, scale, hit size and tick positions. returns top, left, grab
// right/top/bottom, centre, model centre, lens width/height, tick row top,
// percentage and (left, top) per tick. switch lens geometry takes flags, left,
// model left, press, model press, rtl, centre shift and returns centre/model
// centre, width/height. segmented lens sampling takes time, reduce motion,
// carrying, hang deadline, thumb width/height, grow width/height, current
// centre, three graph end epochs, model target and optionally nine spring
// fields; returns centre, width/height, settle epoch, model centre.
// markdown takes utf-16 units and returns
// count followed by (style, start, length), including plain gaps: styles
// 0 plain, 1 bold, 2 italic, 3 code, 4 link, 5 syntax.
// no query creates an owned lifetime.
typedef enum peach_control_query_kind {
  PEACH_CONTROL_QUERY_SWITCH_SPRING = 0,
  PEACH_CONTROL_QUERY_ANDROID_SWITCH_METRICS = 1,
  PEACH_CONTROL_QUERY_EASED_GRADIENT = 2,
  PEACH_CONTROL_QUERY_SEGMENTED_GEOMETRY = 3,
  PEACH_CONTROL_QUERY_INPUT_ACCESSORY = 4,
  PEACH_CONTROL_QUERY_SEGMENTED_LIFT_DELAY = 5,
  PEACH_CONTROL_QUERY_PROGRESS_WIDTH = 6,
  PEACH_CONTROL_QUERY_SLIDER_GEOMETRY = 7,
  PEACH_CONTROL_QUERY_SWITCH_LENS_GEOMETRY = 8,
  PEACH_CONTROL_QUERY_SEGMENTED_LENS_SAMPLE = 9,
  PEACH_CONTROL_QUERY_TEXT_INPUT_MARKDOWN = 11,
  // input: length/cursor -> caret; length/has range/start/end -> active/start/end;
  // length/start/end -> rounded ordered range; propRecord -> the existing control record.
  PEACH_CONTROL_QUERY_INPUT_CARET = 12,
  PEACH_CONTROL_QUERY_INPUT_ACTIVE_SELECTION = 13,
  PEACH_CONTROL_QUERY_INPUT_CLAMP_SELECTION = 14,
  PEACH_CONTROL_QUERY_INPUT_PROPS = 15,
  // scroll record layouts belong to input/scroll_geometry.h; geometry returns
  // overlaps, automatic edges, resolved edges, changed, adjustment flags,
  // inherited adjustment flags, indicator flags/edges/changed/automatic,
  // resting flag/x/y, collapse start/end, and any adjusted edge.
  PEACH_CONTROL_QUERY_SCROLL_INSET = 16,
  PEACH_CONTROL_QUERY_SCROLL_GEOMETRY = 17,
  PEACH_CONTROL_QUERY_SCROLL_FRAME = 18,
  PEACH_CONTROL_QUERY_SCROLL_INSET_DELTA = 19,
} peach_control_query_kind;
peach_status peach_control_query(uint32_t kind, const double* record, size_t fields,
                                 double* out, size_t capacity);

// the node's control and its configuration, `fields` doubles laid out as the
// kind's header documents and utf-8 text the kind may document (a controlled
// string such as a text input's value); applied at once, with or without an
// open transaction, so its reports drain before the call returns. zero fields
// removes the control, and releasing the node releases it
peach_status peach_control_set(peach_core* core, peach_node node, uint32_t kind,
                               const double* record, size_t fields, const char* text,
                               size_t text_length);

// what reaches a control other than a touch: `count` doubles and utf-8 text,
// each laid out as the action's kind documents. retire takes the expected
// control kind and releases it after reporting any final state
peach_status peach_control_action(peach_core* core, peach_node node, uint32_t action,
                                  const double* values, size_t count, const char* text,
                                  size_t text_length);

// advances every running control to time_ms and returns whether one still
// runs. display_ms is the frame callback time on the animation clock.
int peach_controls_frame(peach_core* core, double time_ms, double display_ms);

// the time, on that clock, of the commit, action or touch that follows. the engine
// supplies it until the core reads peach_host.now_ms
void peach_controls_clock(peach_core* core, double time_ms);

#ifdef __cplusplus
}
#endif

#endif
