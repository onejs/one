#pragma once

#include "peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// the DOM event types the core routes; each names one bit of a listen mask.
// web/dom-route-record.ts lists them in this order.
typedef enum peach_dom_event {
  PEACH_DOM_POINTERDOWN = 0,
  PEACH_DOM_POINTERMOVE,
  PEACH_DOM_POINTERUP,
  PEACH_DOM_POINTERCANCEL,
  PEACH_DOM_POINTEROVER,
  PEACH_DOM_POINTEROUT,
  PEACH_DOM_POINTERENTER,
  PEACH_DOM_POINTERLEAVE,
  PEACH_DOM_GOTPOINTERCAPTURE,
  PEACH_DOM_LOSTPOINTERCAPTURE,
  PEACH_DOM_TOUCHSTART,
  PEACH_DOM_TOUCHMOVE,
  PEACH_DOM_TOUCHEND,
  PEACH_DOM_TOUCHCANCEL,
  PEACH_DOM_MOUSEDOWN,
  PEACH_DOM_MOUSEUP,
  PEACH_DOM_MOUSEMOVE,
  PEACH_DOM_MOUSEOVER,
  PEACH_DOM_MOUSEOUT,
  PEACH_DOM_MOUSEENTER,
  PEACH_DOM_MOUSELEAVE,
  PEACH_DOM_CLICK,
  PEACH_DOM_DBLCLICK,
  PEACH_DOM_CONTEXTMENU,
  PEACH_DOM_WHEEL,
  // every animation and transition event: the core only asks whether one is heard
  PEACH_DOM_MOTION,
  PEACH_DOM_EVENT_COUNT,
} peach_dom_event;

// which handlers a node holds, one bit per peach_dom_event: React's capture
// and bubble props and the element's own capture and bubble listeners
typedef struct peach_dom_listen {
  uint32_t react_capture;
  uint32_t react_bubble;
  uint32_t capture;
  uint32_t bubble;
} peach_dom_listen;

// the gesture events of the core's own tap and long press on an element that
// takes one (dom/element_state.h); generation 0 never names a recognizer
#define PEACH_RECOGNIZER_DOM_TAP ((peach_recognizer)1)
#define PEACH_RECOGNIZER_DOM_LONG_PRESS ((peach_recognizer)2)

enum {
  // the node stands for the window and document above the element tree
  PEACH_DOM_LISTEN_OUTER = 1,
  // the Skia-free core has no cascade to identify HTML nodes or :disabled.
  PEACH_DOM_LISTEN_ELEMENT = 2,
  PEACH_DOM_LISTEN_DISABLED = 4,
  PEACH_DOM_LISTEN_FLAGS = 7,
};

// where one handler runs. React runs its handlers from listeners on its root,
// so its capture handlers run before the element's capture listeners and its
// bubble handlers after the element's bubble listeners; the window and
// document wrap both.
typedef enum peach_dom_step {
  PEACH_DOM_STEP_OUTER_CAPTURE = 0,
  PEACH_DOM_STEP_REACT_CAPTURE = 1,
  PEACH_DOM_STEP_CAPTURE = 2,
  // React's handler for a type it listens for on the element itself
  PEACH_DOM_STEP_REACT_TARGET = 3,
  PEACH_DOM_STEP_TARGET_CAPTURE = 4,
  PEACH_DOM_STEP_TARGET_BUBBLE = 5,
  PEACH_DOM_STEP_BUBBLE = 6,
  PEACH_DOM_STEP_REACT_BUBBLE = 7,
  PEACH_DOM_STEP_OUTER_BUBBLE = 8,
  PEACH_DOM_STEP_LEAVE = 9,
  PEACH_DOM_STEP_ENTER = 10,
} peach_dom_step;

typedef struct peach_dom_route_step {
  peach_node node;
  uint32_t step;
  // a boundary step: the enter and leave types no listener hears at the node
  uint32_t unheard;
} peach_dom_route_step;

enum {
  PEACH_DOM_ROUTE_BUBBLES = 1,
  PEACH_DOM_ROUTE_REACT = 2,
  PEACH_DOM_ROUTE_BOUNDARY = 4,
};

// the handlers an event of `type` at `target` runs, in dispatch order. writes
// up to `cap` steps and returns how many there are. a boundary route instead
// returns the elements left and entered from `target` to `related`.
size_t peach_dom_route(peach_core* core, peach_node target, uint32_t type, uint32_t flags,
    peach_dom_route_step* out, size_t cap, peach_node related);

#ifdef __cplusplus
}
#endif
