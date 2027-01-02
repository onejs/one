#ifndef PEACH_CORE_H_
#define PEACH_CORE_H_

// the peach core abi (specs/peach/core-abi.md). plain c, handles and structs
// only, so zig, rust, swift and kotlin/native bind it directly. no call here
// throws or unwinds; every failure returns a status.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PEACH_CORE_ABI_MAJOR 0
#define PEACH_CORE_ABI_MINOR 2

typedef enum peach_status {
  PEACH_OK = 0,
  PEACH_E_INVALID = 1,
  PEACH_E_STALE_HANDLE = 2,
  PEACH_E_NO_MEMORY = 3,
  PEACH_E_SCHEMA = 4,
  PEACH_E_STATE = 5,
  PEACH_E_HOST = 6,
} peach_status;

typedef struct peach_core peach_core;
typedef struct peach_txn peach_txn;

// slot in the low 32 bits, generation in the high 32; a released slot's next
// handle carries a new generation, so a stale handle fails instead of
// reaching the new node. slots stop recycling at the generation limit so
// handles stay exact javascript numbers.
typedef uint64_t peach_node;
// a node's gesture recognizer, released with its node; same layout as a node
typedef uint64_t peach_recognizer;
typedef uint32_t peach_surface;
typedef uint32_t peach_resource;

#define PEACH_NODE_NONE ((peach_node)0)
#define PEACH_HANDLE_GENERATIONS (1u << 21)

// a setting that zero leaves to the surface personality
typedef enum peach_toggle {
  PEACH_TOGGLE_DEFAULT = 0,
  PEACH_TOGGLE_ON = 1,
  PEACH_TOGGLE_OFF = 2,
} peach_toggle;

typedef enum peach_node_kind {
  PEACH_NODE_BOX = 0,
  PEACH_NODE_TEXT = 1,
  PEACH_NODE_IMAGE = 2,
  PEACH_NODE_SCROLL = 3,
  PEACH_NODE_LEAF = 4,
  PEACH_NODE_VECTOR = 5,
} peach_node_kind;

typedef enum peach_personality {
  PEACH_PERSONALITY_NONE = 0,
  PEACH_PERSONALITY_IOS = 1,
  PEACH_PERSONALITY_ANDROID = 2,
} peach_personality;

typedef struct peach_rect {
  double x, y, width, height;
} peach_rect;

typedef enum peach_duo_pose_flag {
  PEACH_DUO_PRESENT = 1 << 0,
  PEACH_DUO_COVER = 1 << 1,
  PEACH_DUO_LANDSCAPE_LEFT = 1 << 2,
  PEACH_DUO_HINGE_PARTIAL = 1 << 3,
} peach_duo_pose_flag;

typedef struct peach_device {
  peach_personality personality;
  double width, height, scale;
  double safe_top, safe_right, safe_bottom, safe_left;
  uint32_t dark;
  uint32_t duo_pose;
  // oriented points clockwise from top left.
  double corner_radii[4];
} peach_device;

// what the host provides. the browser shim fills it from javascript; native
// hosts fill it from the os. every callback receives `user`.
typedef struct peach_host_services {
  void* user;
  double (*now_ms)(void* user);
  void (*request_frame)(void* user, peach_surface surface);
  // asynchronous; the host answers with peach_core_resource_ready, or a web
  // host with peach_web_resource (web/peach_core_web.h)
  void (*load_resource)(void* user, peach_resource resource, const char* url, size_t url_len);
  void (*log)(void* user, int level, const char* message, size_t len);
  // where the values and the css animations stand at a time of now_ms's clock, for a host whose display shows a
  // frame's picture sooner after it at one time than at another. null: at that time
  double (*motion_ms)(void* user, double time_ms);
} peach_host_services;

uint32_t peach_core_abi_version(void);  // major << 16 | minor
// an optional capability by name ("controllers", "accessibility"), 0 when absent
uint32_t peach_core_extension(const char* name);

peach_status peach_core_create(const peach_host_services* services, peach_core** out);
void peach_core_destroy(peach_core* core);
// the last failure's message, truncated to cap; returns the full length
size_t peach_core_last_error(peach_core* core, char* buffer, size_t cap);

peach_status peach_surface_create(peach_core* core, const peach_device* device, peach_surface* out);
peach_status peach_surface_set_device(peach_core* core, peach_surface surface, const peach_device* device);
peach_status peach_surface_set_root(peach_core* core, peach_surface surface, peach_node root);
void peach_surface_destroy(peach_core* core, peach_surface surface);

// a node live from creation until a transaction releases it: made outside any
// transaction and never reaped, for a client that creates nodes as it renders
// and keeps some unparented across commits
peach_status peach_node_create(peach_core* core, peach_surface surface, peach_node_kind kind,
                               peach_node* out);

// a transaction is one surface's batch of mutations, applied whole at commit.
// nodes created in it are speculative until the commit adopts them; a node
// still unparented and unreferenced at commit is released.
peach_status peach_txn_begin(peach_core* core, peach_surface surface, peach_txn** out);
peach_status peach_txn_create(peach_txn* txn, peach_node_kind kind, peach_node* out);
// room for `count` creates, so a large commit grows the node table once
peach_status peach_txn_reserve(peach_txn* txn, size_t count);
// before = PEACH_NODE_NONE appends
peach_status peach_txn_insert(peach_txn* txn, peach_node parent, peach_node child, peach_node before);
peach_status peach_txn_remove(peach_txn* txn, peach_node child);
// a released node leaves its parent and orphans its children, which stay
// alive unparented, so a client may release in any order
peach_status peach_txn_release(peach_txn* txn, peach_node node);

// a command buffer: one call stages many commands. an insert follows
// `sibling` (PEACH_NODE_NONE for the first child) and a remove names the
// sibling the child followed, so a client that tracks siblings links in
// constant time; a release needs neither
typedef enum peach_command_op {
  PEACH_COMMAND_INSERT_AFTER = 0,
  PEACH_COMMAND_REMOVE_AFTER = 1,
  PEACH_COMMAND_RELEASE = 2,
} peach_command_op;

typedef struct peach_command {
  uint32_t op;  // peach_command_op
  uint32_t reserved;
  peach_node node, parent, sibling;
} peach_command;

// stages commands in order; a failing command stops there and returns its
// status, leaving the earlier ones staged
peach_status peach_txn_apply(peach_txn* txn, const peach_command* commands, size_t count);
// a style record: a run of entries in the schema peach_core_style_schema names,
// each a field (its key's FNV-1a hash), a unit and up to four values. only
// the fields present change; unset returns one to its default.
typedef enum peach_style_unit {
  // a number, an enum ordinal, or a color's rgba channels for both schemes
  PEACH_STYLE_NUMBER = 0,
  PEACH_STYLE_POINT = 1,
  PEACH_STYLE_PERCENT = 2,
  PEACH_STYLE_AUTO = 3,
  PEACH_STYLE_UNSET = 4,
  // a color's rgba channels in the dark scheme, after its number entry
  PEACH_STYLE_DARK = 5,
  // value[0] UTF-8 bytes, held by the entry-sized words that follow it
  PEACH_STYLE_TEXT = 6,
  // value[0] float64s, held by the entry-sized words that follow it
  PEACH_STYLE_NUMBERS = 7,
  // value[0] items, the whole entries that follow it
  PEACH_STYLE_LIST = 8,
  // value[0] is the packed native ARGB color
  PEACH_STYLE_ARGB = 9,
} peach_style_unit;

typedef struct peach_style_entry {
  uint32_t field;
  uint32_t unit;  // peach_style_unit
  double value[4];
} peach_style_entry;

peach_status peach_txn_set_style(peach_txn* txn, peach_node node, const uint8_t* record, size_t len);
peach_status peach_txn_set_text(peach_txn* txn, peach_node node, const char* utf8, size_t len);
// an image by url. the same url returns the same resource and adds a
// reference; release drops only the client's reference, and the core keeps a
// resource alive while a committed node still shows it
peach_status peach_resource_create(peach_core* core, const char* url, size_t len, peach_resource* out);
void peach_resource_release(peach_core* core, peach_resource resource);
// a resource's load state and its decoded size in pixels, 0 until loaded
typedef enum peach_resource_state {
  PEACH_RESOURCE_IDLE = 0,
  PEACH_RESOURCE_LOADING = 1,
  PEACH_RESOURCE_LOADED = 2,
  PEACH_RESOURCE_FAILED = 3,
} peach_resource_state;
typedef struct peach_resource_info {
  uint32_t state;  // peach_resource_state
  double width, height;
} peach_resource_info;
peach_status peach_resource_read(peach_core* core, peach_resource resource, peach_resource_info* out);
peach_status peach_txn_set_image(peach_txn* txn, peach_node node, peach_resource resource);

// a scroll node's ScrollView props. a zeroed record is react native's
// defaults, which a scroll node has until it is given one.
typedef enum peach_scroll_flag {
  PEACH_SCROLL_HORIZONTAL = 1,
  PEACH_SCROLL_NO_BOUNCE = 2,
  PEACH_SCROLL_PAGING = 4,
  PEACH_SCROLL_DIRECTIONAL_LOCK = 8,
  PEACH_SCROLL_NO_SNAP_TO_START = 16,
  PEACH_SCROLL_NO_SNAP_TO_END = 32,
  PEACH_SCROLL_DISABLE_INTERVAL_MOMENTUM = 64,
  // scrollEnabled={false}: touches pass to the containers around it
  PEACH_SCROLL_DISABLED = 128,
  PEACH_SCROLL_NESTED = 256,
  PEACH_SCROLL_CSS_SNAP = 512,
  PEACH_SCROLL_CONTENT_OFFSET = 1024,
  PEACH_SCROLL_NO_HORIZONTAL_INDICATOR = 2048,
  PEACH_SCROLL_NO_VERTICAL_INDICATOR = 4096,
} peach_scroll_flag;

typedef enum peach_deceleration {
  PEACH_DECELERATION_DEFAULT = 0,
  PEACH_DECELERATION_NORMAL = 1,
  PEACH_DECELERATION_FAST = 2,
  // deceleration_rate holds the number
  PEACH_DECELERATION_RATE = 3,
} peach_deceleration;

typedef enum peach_snap_alignment {
  PEACH_SNAP_START = 0,
  PEACH_SNAP_CENTER = 1,
  PEACH_SNAP_END = 2,
} peach_snap_alignment;

typedef struct peach_scroll_props {
  uint32_t flags;
  // alwaysBounceVertical or alwaysBounceHorizontal along the scroll axis
  peach_toggle always_bounce;
  peach_deceleration deceleration;
  double deceleration_rate;
  // snapToInterval, 0 for none
  double snap_interval;
  peach_snap_alignment snap_alignment;
  // snapToOffsets, copied at the call. CSS_SNAP uses 17 doubles instead:
  // axes, mandatory, x/y alignment, stop, then TRBL padding, fractions and margin.
  // an empty CSS_SNAP buffer removes the declarations.
  const double* snap_offsets;
  size_t snap_offset_count;
  // resolved content and safe-area insets; only the ios personality applies them
  double adjusted_inset_top, adjusted_inset_left, adjusted_inset_bottom, adjusted_inset_right;
  double content_offset_x, content_offset_y;
  double refresh_base_top_inset, refresh_progress_view_offset;
} peach_scroll_props;

peach_status peach_txn_set_scroll(peach_txn* txn, peach_node node, const peach_scroll_props* props);
peach_status peach_core_scroll_to(peach_core* core, peach_node node, double x, double y, uint32_t allow_overflow);
// a timed scroll the core runs over its frames, ending with a momentum ended scroll event
peach_status peach_core_animate_scroll(peach_core* core, peach_node node, double x, double y);

typedef enum peach_nested_scroll_phase {
  PEACH_NESTED_START = 0,
  PEACH_NESTED_ACCEPTED = 1,
  PEACH_NESTED_PRE_SCROLL = 2,
  PEACH_NESTED_SCROLL = 3,
  PEACH_NESTED_STOP = 4,
  PEACH_NESTED_PRE_FLING = 5,
  PEACH_NESTED_FLING = 6,
} peach_nested_scroll_phase;
typedef enum peach_nested_scroll_type {
  PEACH_NESTED_TOUCH = 0,
  PEACH_NESTED_NON_TOUCH = 1,
} peach_nested_scroll_type;
typedef struct peach_nested_scroll_event {
  peach_node target, parent, child;
  uint32_t phase, input_type, axes, fling_consumed;
  // positive values move content forward; fling phases carry points per second
  double delta_x, delta_y, consumed_x, consumed_y;
} peach_nested_scroll_event;
typedef struct peach_nested_scroll_result {
  uint32_t handled, reserved;
  double consumed_x, consumed_y, offset_x, offset_y;
} peach_nested_scroll_result;
typedef void (*peach_nested_scroll_handler)(void* user, const peach_nested_scroll_event* event,
                                            peach_nested_scroll_result* result);
// replacing the handler stops its captured sessions before installing the new one
peach_status peach_core_set_nested_scroll_handler(peach_core* core, peach_nested_scroll_handler handler, void* user);
// axes: horizontal 1, vertical 2. parent and child are filled by the core;
// accepted is a callback phase only. scroll's delta is the child's remainder.
peach_status peach_core_nested_scroll(peach_core* core, const peach_nested_scroll_event* request,
                                      peach_nested_scroll_result* result);

// observation bits: frame 1 (also permits peach_node_frame), touch 2, scroll 4
peach_status peach_txn_observe(peach_txn* txn, peach_node node, uint32_t observe);
peach_status peach_txn_commit(peach_txn* txn);
void peach_txn_abandon(peach_txn* txn);

// the schema id the core reads style records in, and its field table
uint32_t peach_core_style_schema(peach_core* core);

// waits for the surface's pending layout, then reads an observed node's frame
peach_status peach_node_frame(peach_core* core, peach_node node, peach_rect* out);
int peach_node_content_size(peach_core* core, peach_node node, double out[2]);
// a scroll container's offset; 0 for any other node

// what the web's element geometry readers report, in points. a node outside
// the rendered tree reads zeros and no offset parent.
typedef struct peach_element_geometry {
  // the border box's bounds on the surface through every ancestor's transform
  // and scroll offset, as getBoundingClientRect
  peach_rect client_rect;
  // the border box from the offset parent's padding edge, without transforms
  // or scroll offsets; the parent is the client root when nothing nearer
  // contains positioned descendants, and none for a fixed node
  peach_rect offset_rect;
  // the content box inside the border box, as ResizeObserver reports it
  peach_rect content_box;
  peach_node offset_parent;
  // the padding box; left and top are the border widths
  double client_left, client_top, client_width, client_height;
  double scroll_left, scroll_top, scroll_width, scroll_height;
} peach_element_geometry;
peach_status peach_node_bounding_client_rect(peach_core* core, peach_node node, peach_rect* out);
peach_status peach_node_read_geometry(peach_core* core, peach_node node, peach_element_geometry* out);
size_t peach_node_client_rects(peach_core* core, peach_node node, peach_rect* out, size_t capacity);

typedef enum peach_scroll_align {
  PEACH_SCROLL_ALIGN_START = 0,
  PEACH_SCROLL_ALIGN_CENTER = 1,
  PEACH_SCROLL_ALIGN_END = 2,
  PEACH_SCROLL_ALIGN_NEAREST = 3,
} peach_scroll_align;
typedef struct peach_scroll_target {
  peach_node node;
  double x, y;
} peach_scroll_target;
// cssom view's scrollIntoView without scrolling: the offset each scroll
// container around the node takes, innermost first, block along y and inline
// along x. returns how many containers there are; at most cap are written.
size_t peach_node_scroll_into_view(peach_core* core, peach_node node, peach_scroll_align block,
                                   peach_scroll_align inline_align, peach_scroll_target* out, size_t cap);

// an intersection observer registration: the core checks it every frame and
// when a native scroll view scrolls, and queues PEACH_EVENT_INTERSECTION with
// the registration id and measured geometry when its threshold index or intersecting
// state changes. root 0 is the viewport. margins are top, right, bottom, left;
// bit i of percent_sides makes margin i a percentage of the root's size.
// thresholds ascend within [0, 1].
peach_status peach_core_observe_intersection(peach_core* core, uint32_t id, peach_node target, peach_node root,
                                             const double margins[4], uint32_t percent_sides,
                                             const double* thresholds, size_t threshold_count);
peach_status peach_core_unobserve_intersection(peach_core* core, uint32_t id);
// the registration's reported client rects on the surface
typedef struct peach_intersection {
  peach_rect bounds, intersection, root;
  double ratio;
  uint32_t intersecting;
} peach_intersection;
typedef struct peach_intersection_event {
  uint32_t id;
  peach_intersection geometry;
} peach_intersection_event;
peach_status peach_core_read_intersection(peach_core* core, uint32_t id, peach_intersection* out);

typedef enum peach_pointer_phase {
  PEACH_POINTER_DOWN = 0,
  PEACH_POINTER_MOVE = 1,
  PEACH_POINTER_UP = 2,
  PEACH_POINTER_CANCEL = 3,
} peach_pointer_phase;

typedef struct peach_pointer_point {
  uint32_t pointer;
  uint32_t stationary;
  double x, y;
} peach_pointer_point;

// one host sample: positions change together before recognition or touch delivery
peach_status peach_input_pointers(peach_core* core, peach_surface surface, peach_pointer_phase phase,
                                  const peach_pointer_point* points, size_t count, double time_ms);
peach_status peach_input_pointer(peach_core* core, peach_surface surface, peach_pointer_phase phase,
                                 uint32_t pointer, double x, double y, double time_ms);

typedef enum peach_event_type {
  PEACH_EVENT_TOUCH = 0,
  PEACH_EVENT_FRAME_CHANGED = 1,
  PEACH_EVENT_SCROLL = 2,
  PEACH_EVENT_RESOURCE_FAILED = 3,
  PEACH_EVENT_RESOURCE_LOADED = 4,
  PEACH_EVENT_GESTURE = 5,
  PEACH_EVENT_LIST_RANGE = 6,
  PEACH_EVENT_TEXT_FAILED = 7,
  PEACH_EVENT_ACCESSIBILITY_ACTION = 8,
  PEACH_EVENT_KEYBOARD = 9,
  PEACH_EVENT_CONTROL = 10,
  PEACH_EVENT_PRESS = 11,
  PEACH_EVENT_MENU_CONTACT = 12,
  PEACH_EVENT_APP_STATE = 13,
  PEACH_EVENT_INTERSECTION = 14,
  PEACH_EVENT_WHEEL = 15,
  PEACH_EVENT_TEXT_SELECT = 16,
  PEACH_EVENT_CSS_ANIMATION_FINISHED = 18,
  PEACH_EVENT_RESIZE = 19,
  PEACH_EVENT_TEXT_LINK = 20,
  PEACH_EVENT_LIST_PROJECTION = 21,
  PEACH_EVENT_CONTEXT_MENU = 22,
  PEACH_EVENT_VALUES_CHANGED = 23,
  PEACH_EVENT_CSS_MOTION = 24,
  PEACH_EVENT_CONTROL_STYLE = 25,
} peach_event_type;

// web/dom-route-record.ts lists the event types in this order
typedef enum peach_css_motion_kind {
  PEACH_CSS_ANIMATION_START = 0,
  PEACH_CSS_ANIMATION_ITERATION,
  PEACH_CSS_ANIMATION_END,
  PEACH_CSS_ANIMATION_CANCEL,
  PEACH_CSS_TRANSITION_RUN,
  PEACH_CSS_TRANSITION_START,
  PEACH_CSS_TRANSITION_END,
  PEACH_CSS_TRANSITION_CANCEL,
} peach_css_motion_kind;

// the animation's or property's name as `length` utf-8 bytes, and seconds of play
typedef struct peach_css_motion_event {
  double elapsed;
  uint32_t kind, length;
  char name[112];
} peach_css_motion_event;

typedef enum peach_touch_phase {
  PEACH_TOUCH_BEGAN = 0,
  PEACH_TOUCH_MOVED = 1,
  PEACH_TOUCH_ENDED = 2,
  PEACH_TOUCH_CANCELLED = 3,
  // a CSS scroller took the touch: as on the web, its moves and end keep
  // arriving after this, and only its pointer is cancelled
  PEACH_TOUCH_SCROLLED = 4,
  // a move that has not left the platform touch slop, sent in place of moved
  // to an observer holding the slop: a browser moves the pointer and holds
  // back touchmove
  PEACH_TOUCH_MOVED_IN_SLOP = 5,
} peach_touch_phase;

// a touch phase at the nearest node on the hit path observing touches: x, y
// in the node, surface_x, surface_y on the surface
typedef struct peach_touch_event {
  double x, y, surface_x, surface_y;
  peach_touch_phase phase;
  uint32_t pointer;
  // the focus default of a desktop mousedown or a phone tap, awaiting the
  // client's verdict, or zero
  uint32_t focus_press;
  uint32_t modifiers;
  // what a desktop press landed on, inside a popup's own window too
  peach_node hit;
} peach_touch_event;

// wheel input (peach_input_wheel) at the hit DOM element. held names the
// scroll waiting on this event.s
// peach_input_wheel_resolve, 0 when nothing waits
typedef struct peach_wheel_event {
  double surface_x, surface_y, dx, dy;
  uint32_t held;
  double offset_x, offset_y;
  double min_x, max_x, min_y, max_y;
  double width, height;
  double reply_id;
  double target_node;
  double target_allocation;
} peach_wheel_event;

// a press phase (native/core/input/press.h), carried as a peach_touch_event
// whose phase is one of these at the point on the surface
typedef enum peach_press_phase {
  PEACH_PRESS_IN = 0,
  PEACH_PRESS_OUT = 1,
  PEACH_PRESS_LONG = 2,
  // a held press that repeats its action
  PEACH_PRESS_REPEAT = 3,
} peach_press_phase;

// what a scroll event reports: the offset moved, or a drag or momentum began
// or ended, or a native scroll to top completed
typedef enum peach_scroll_phase {
  PEACH_SCROLL_MOVED = 0,
  PEACH_SCROLL_DRAG_BEGAN = 1,
  PEACH_SCROLL_DRAG_ENDED = 2,
  PEACH_SCROLL_MOMENTUM_BEGAN = 3,
  PEACH_SCROLL_MOMENTUM_ENDED = 4,
  PEACH_SCROLL_TO_TOP = 5,
} peach_scroll_phase;

// a scroll node's offset and momentum velocity in points per second: the
// lift's velocity at release, 0 while a finger drags
typedef enum peach_scroll_source {
  PEACH_SCROLL_PROGRAMMATIC = 0,
  PEACH_SCROLL_USER = 1,
  PEACH_SCROLL_LAYOUT = 2,
} peach_scroll_source;

typedef struct peach_scroll_event {
  double x, y, velocity_x, velocity_y;
  peach_scroll_phase phase;
  peach_scroll_source source : 8;
  uint32_t following_end : 1;
  uint32_t : 23;
  double inset_top, inset_bottom, inset_left, inset_right;
  double viewport_w, viewport_h;
  double content_w, content_h;
  double target_x, target_y;
  double zoom;
} peach_scroll_event;

// once per committed image node showing the resource: its intrinsic size,
// react native's onLoad source size, or 0 when it failed
typedef struct peach_resource_event {
  peach_resource resource;
  double width, height;
} peach_resource_event;

// a recognizer's published transition (peach_core_gesture.h): its new and
// previous peach_gesture_state, its pointer count, its point in the node and
// on the surface, a pan's translation and velocity in points per second, how
// long a long press has been held, and a pinch or rotation's scale, rotation
// in radians and focal point
// pointer_inside bit 0: pointer inside bounds; bits 1..2: input source; bits 3..6: key modifiers
#define PEACH_GESTURE_POINTER_INSIDE 1u
#define PEACH_GESTURE_SOURCE_SHIFT 1u
#define PEACH_GESTURE_MODIFIERS_SHIFT 3u
#define PEACH_GESTURE_SOURCE_TOUCH 0u
#define PEACH_GESTURE_SOURCE_POINTER 1u
#define PEACH_GESTURE_SOURCE_WHEEL 2u

typedef struct peach_gesture_event {
  peach_recognizer recognizer;
  union { uint32_t state, pan_flags; };
  uint32_t old_state, pointers, pointer_inside;
  double x, y, surface_x, surface_y;
  double translation_x, translation_y, velocity_x, velocity_y;
  double duration_ms;
  double scale, rotation;
  // a hover has no focal point and reports what it is over
  union { double focal_x; peach_node hover_hit; };
  double focal_y;
} peach_gesture_event;

// a control's report (peach_core_controls.h): its peach_control_kind, the
// peach_control_phase, its peach_control_flags after it, the kind's own code
// for what the payload holds, and `count` doubles or, with
// PEACH_CONTROL_TEXT, `count` utf-8 bytes
typedef struct peach_control_event {
  uint32_t kind, phase, flags;
  uint16_t report, count;
  union {
    double values[14];
    char text[112];
  } payload;
} peach_control_event;

typedef struct peach_menu_contact_event {
  int32_t controller;
  uint32_t generation;
} peach_menu_contact_event;

// a frame change for an app node (surface subkind 0 layout, 1 text layout).
// the first four words keep peach_rect's layout (layout: x, y, width, height;
// text layout: revision, line count, text id, 0). the commit's handler id and
// authored tag let delivery reach the app callback with no lookup into native;
// layout also carries the node's absolute origin in its surface.
typedef struct peach_layout_event {
  double x, y, width, height;
  double absolute_x, absolute_y;
  uint32_t handler_id;
  int32_t tag;
} peach_layout_event;

// the payload is the member its type names; a frame change carries the node's
// new frame
typedef struct peach_event {
  peach_event_type type;
  peach_surface surface;
  peach_node node;
  double time_ms;
  union {
    peach_touch_event touch;
    peach_wheel_event wheel;
    peach_rect frame;
    peach_layout_event layout;
    peach_scroll_event scroll;
    peach_resource_event resource;
    peach_gesture_event gesture;
    peach_control_event control;
    peach_menu_contact_event menu_contact;
    peach_intersection_event intersection;
    uint32_t animation_id;
    peach_css_motion_event css_motion;
    struct { uint32_t change, run, settled; } list_projection;
    struct { double x, y; } context_menu;
  } data;
} peach_event;

typedef enum peach_app_state {
  PEACH_APP_ACTIVE = 0,
  PEACH_APP_INACTIVE = 1,
  PEACH_APP_BACKGROUND = 2,
} peach_app_state;

// the host reports the app moving between foreground and background; the core
// queues a PEACH_EVENT_APP_STATE event whose data starts with the state as a uint32
peach_status peach_core_app_state(peach_core* core, peach_app_state state, double time_ms);

// copies up to cap pending events, oldest first; returns how many
size_t peach_core_drain_events(peach_core* core, peach_event* out, size_t cap);
// the same for one surface's events, leaving every other surface's queued
size_t peach_core_drain_surface_events(peach_core* core, peach_surface surface, peach_event* out, size_t cap);
size_t peach_core_pending_events(peach_core* core);

peach_status peach_core_resource_ready(peach_core* core, peach_resource resource, const uint8_t* bytes,
                                       size_t len);

// one display tick: animation, owed layout, layer transactions to the render
// owner and composition into the host's target for the surface
peach_status peach_core_frame(peach_core* core, peach_surface surface, double time_ms);

#ifdef __cplusplus
}
#endif

#endif
