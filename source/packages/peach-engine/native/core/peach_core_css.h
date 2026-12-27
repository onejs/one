#pragma once

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_css_sheet_op {
  PEACH_CSS_SHEET_ADD = 1,
  PEACH_CSS_SHEET_REPLACE,
  PEACH_CSS_SHEET_REMOVE,
  PEACH_CSS_SHEET_ENABLE,
  PEACH_CSS_SHEET_DISABLE,
  PEACH_CSS_SHEET_APPEND,
  // adds a sheet whose every class names one rule that is the same in each sheet that has it
  PEACH_CSS_SHEET_ADD_COMPLETE,
} peach_css_sheet_op;

typedef uint32_t (*peach_css_platform_color_fn)(const char*, size_t, uint32_t dark,
    uint32_t traits, double rgba[4]);
enum {
  PEACH_CSS_COLOR_HIGH_CONTRAST = 1u << 0,
  PEACH_CSS_COLOR_ELEVATED = 1u << 1,
};
void peach_css_platform_colors(peach_core*, peach_css_platform_color_fn, uint32_t traits);
// resolves an -apple-system-* text style keyword at a text size the host defines, such as
// ios's content size category, into its point size and css weight; zero for an unknown keyword
typedef uint32_t (*peach_css_platform_font_fn)(const char*, size_t, uint32_t text_size, double size_weight[2]);
void peach_css_platform_fonts(peach_core*, peach_css_platform_font_fn, uint32_t text_size);
// navigator.virtualKeyboard.overlaysContent: while set, env(keyboard-inset-*) follow the keyboard frame
void peach_css_keyboard_overlays_content(peach_core*, peach_surface, uint32_t overlays);
// the window controls overlay: env(titlebar-area-*) follow this strip beside the window's
// buttons, in css pixels; an empty rect leaves them undefined
void peach_css_titlebar_area(peach_core*, peach_surface, const peach_rect* area);
void peach_css_set_reduced_motion(peach_core*, uint32_t enabled);
// what the host does with an element's tap, which decides the elements that
// take one (dom/element_state.h); set before a surface mounts elements
typedef enum peach_dom_capability {
  // a tap on a link follows it
  PEACH_DOM_OPENS_LINKS = 1,
  // a checkbox input draws as a native control that takes its own taps
  PEACH_DOM_NATIVE_CHECKBOX = 2,
  // checkbox and radio inputs draw as android's 32 dp controls, and the page hears their taps
  PEACH_DOM_ANDROID_CHECKABLES = 4,
  // a checkbox input draws as uikit's switch, which has one size
  PEACH_DOM_UIKIT_SWITCH = 8,
  // a button the page gives no background or border draws as uikit's button
  PEACH_DOM_UIKIT_BUTTON = 16,
  // and as android's material button
  PEACH_DOM_ANDROID_BUTTON = 32,
} peach_dom_capability;
void peach_css_set_dom_capabilities(peach_core*, uint32_t capabilities);

// element facts are little-endian records. the leading flags word distinguishes
// an absent attributes or inline list from an empty replacement list.
// class definitions bind an id to the exact class string for this transaction.
peach_status peach_txn_css_element(peach_txn*, peach_node, const uint8_t*, size_t);
peach_status peach_txn_css_sheet(peach_txn*, peach_css_sheet_op, uint32_t id,
    int32_t position, const uint8_t*, size_t);
size_t peach_node_computed_style(peach_core*, peach_node, uint8_t*, size_t);
typedef struct peach_css_text_style {
  double font_size;
  double color[4];
  double caret[4];
  double placeholder[4];
  uint32_t has_caret;
  uint32_t has_placeholder;
} peach_css_text_style;
uint32_t peach_node_css_text_style(peach_core*, peach_node, peach_css_text_style*);
// which parts of its range input a page draws, 0 where both are the platform's: the track with appearance: none on the
// input, the thumb with it on ::-webkit-slider-thumb too. the thumb's values are its width, height, horizontal and
// vertical corner radius, border width, its color and border color as argb, and the opacity of the whole
#define PEACH_SLIDER_TRACK 1u
#define PEACH_SLIDER_THUMB 2u
#define PEACH_SLIDER_THUMB_VALUES 8
uint32_t peach_node_slider_parts(peach_core*, peach_node, double values[PEACH_SLIDER_THUMB_VALUES]);
typedef struct peach_css_class_text_style {
  double font_size;
  double font_weight;
  double color[4];
  uint32_t has_font_size;
  uint32_t has_font_weight;
  uint32_t has_color;
  uint32_t font_family_size;
  char font_family[256];
} peach_css_class_text_style;
#ifndef __EMSCRIPTEN__
// evaluates a virtual child with (tag, classes) inheriting from parent through the live CSS cascade
uint32_t peach_node_css_class_text_style(peach_core*, peach_node parent,
    const char* tag, size_t tag_size, const char* classes, size_t classes_size,
    peach_css_class_text_style* out);
#endif
uint32_t peach_node_css_color(peach_core*, peach_node, const char*, size_t, double rgba[4]);
// moves when a computed style, the style sheets or the platform palette changes;
// both reads above return what they returned before while it stands still
uint64_t peach_css_generation(peach_core*);
// canvas bitmap dimensions in pixels, independent of its css box
peach_status peach_node_canvas_size(peach_core*, peach_node, uint32_t* width, uint32_t* height);
// draws an SkPicture, clipped to its bounds, as the node's content; null clears it
peach_status peach_node_set_picture(peach_core*, peach_node, const void* picture);
// one longhand's computed value as getComputedStyle serializes it, in utf8;
// returns its length, 0 for a property the serializer does not cover
size_t peach_node_computed_value(peach_core*, peach_node, const char* property, size_t property_size,
    char* out, size_t capacity);
// how the host draws a button behind its content: 0 when the page draws it
typedef enum peach_system_button {
  PEACH_SYSTEM_BUTTON = 1,
  PEACH_SYSTEM_BUTTON_PRESSED = 2,
  PEACH_SYSTEM_BUTTON_DISABLED = 4,
  PEACH_SYSTEM_BUTTON_MATERIAL = 8,
} peach_system_button;
uint32_t peach_node_system_button(peach_core*, peach_node);
typedef enum peach_selector_query {
  PEACH_SELECTOR_MATCHES, PEACH_SELECTOR_CLOSEST, PEACH_SELECTOR_FIRST, PEACH_SELECTOR_ALL,
} peach_selector_query;
size_t peach_css_query_selector(peach_core*, peach_node, peach_selector_query,
    const uint8_t*, size_t, peach_node*, size_t);
typedef enum peach_animation_command {
  PEACH_ANIMATION_READ, PEACH_ANIMATION_PAUSE, PEACH_ANIMATION_PLAY, PEACH_ANIMATION_CANCEL,
  PEACH_ANIMATION_SEEK, PEACH_ANIMATION_RATE, PEACH_ANIMATION_FINISH,
} peach_animation_command;
uint32_t peach_css_animate(peach_core*, peach_node, const uint8_t*, size_t, const char*, size_t,
    double duration, double delay, double iterations, uint32_t direction, uint32_t fill);
// returns idle, running, paused or finished; values are current time and playback rate
uint32_t peach_css_animation(peach_core*, peach_node, uint32_t id, peach_animation_command,
    double value, double out[2]);

// output triples are a number that stays the effect's own while it runs, its end time and the milliseconds left of it,
// or -1 while paused.
size_t peach_node_css_animation_times(peach_core*, peach_node, double*, size_t);
uint32_t peach_css_mask_supports(const char* property, size_t property_size, const char* value, size_t value_size);
// sets and clears the pseudo-class bits only the client knows, such as :popover-open and :modal
// evaluates one media query list in the CSS query wire (one media program) against
// the environment @media rules see; matches is 1 when the list applies
peach_status peach_css_media_match(peach_core*, const uint8_t* query, size_t size, uint32_t* matches);
peach_status peach_css_state(peach_core*, peach_surface, peach_node, uint32_t set, uint32_t clear);
// the pseudo-class bits the node matches now, derived and client-set together,
// such as :disabled through a disabled fieldset
peach_status peach_css_read_state(peach_core*, peach_node, uint32_t* out);

typedef enum peach_css_view_transition_stage {
  PEACH_CSS_TRANSITION_CAPTURE_OLD = 1,
  PEACH_CSS_TRANSITION_CAPTURE_NEW,
  PEACH_CSS_TRANSITION_SKIP,
} peach_css_view_transition_stage;
// returns the capture or transition result, or zero if the document cannot animate
double peach_css_view_transition(peach_core*, peach_surface, peach_css_view_transition_stage);

#ifdef __cplusplus
}
#endif
