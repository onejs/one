#ifndef PEACH_CORE_FOCUS_H_
#define PEACH_CORE_FOCUS_H_
#include "peach_core.h"
#include "peach_core_dom_text.h"
#ifdef __cplusplus
extern "C" {
#endif

// one focused node per surface, owned by the core (plans/one/one-v3/keyboard-focus.md).
// clients describe each node with a focus record; the core decides sequential
// order, :focus-visible, modal traps and restoration, and the defaults keys run.
enum {
  // a focusable area: focus() reaches it, and tab_index >= 0 puts it in sequential order
  PEACH_FOCUS_FOCUSABLE = 1,
  // this node and its subtree take no focus and no keys, as the inert attribute
  PEACH_FOCUS_INERT = 2,
  // takes typed input, so it matches :focus-visible however it was focused
  PEACH_FOCUS_TYPED = 4,
  // a key listener on this node; keys on a path without one call no client code
  PEACH_FOCUS_KEYS = 8,
  // an open modal: everything outside the topmost one is inert, and closing it
  // restores the focus it found when it opened
  PEACH_FOCUS_MODAL = 16,
  // Enter activates it on key down, Space on key up, as Chromium activates buttons
  PEACH_FOCUS_ACTIVATE_ENTER = 32,
  PEACH_FOCUS_ACTIVATE_SPACE = 64,
  // a native control that becomes first responder itself, such as a text field;
  // its host reports focus with PEACH_FOCUS_ORIGIN_NATIVE
  PEACH_FOCUS_NATIVE = 128,
  // an open modal dialog or auto popover: a close request reaches the latest one
  PEACH_FOCUS_CLOSABLE = 256,
  // a control, or content the platform shows outside the page as in the
  // keyboard's window: a phone tap inside it leaves focus where it is
  PEACH_FOCUS_PRESS_KEEPS = 512,
};
typedef struct peach_focus_record {
  uint32_t flags;
  int32_t tab_index;
} peach_focus_record;
peach_status peach_txn_set_focus(peach_txn* txn, peach_node node, const peach_focus_record* record);

typedef enum peach_focus_origin {
  PEACH_FOCUS_ORIGIN_SCRIPT = 0,
  PEACH_FOCUS_ORIGIN_POINTER = 1,
  PEACH_FOCUS_ORIGIN_KEYBOARD = 2,
  // a native control's first responder changed
  PEACH_FOCUS_ORIGIN_NATIVE = 3,
  PEACH_FOCUS_ORIGIN_PRESS_DEFAULT = 4,
  PEACH_FOCUS_ORIGIN_PRESS_CANCEL = 5,
} peach_focus_origin;
typedef struct peach_focus_change {
  peach_node previous, next;
  uint32_t visible;
} peach_focus_change;
// focuses a focusable node, or blurs with PEACH_NODE_NONE. a script caller
// dispatches the events the change describes itself; any other origin reaches
// the client's focus callback. previous == next is no change
// with PRESS_DEFAULT or PRESS_CANCEL, node is the drained touch's focus_press
peach_status peach_focus_set(peach_core* core, peach_surface surface, peach_node node,
    peach_focus_origin origin, peach_focus_change* out);
// the focused node, or PEACH_NODE_NONE
peach_node peach_focus_current(peach_core* core, peach_surface surface, uint32_t* visible);
// whether node is a sequential focus stop: focusable, tab_index >= 0 and inside
// the topmost modal. a host whose platform moves focus, as UIKit does, asks it
uint32_t peach_focus_tabbable(peach_core* core, peach_node node);

enum {
  PEACH_KEY_SHIFT = 1, PEACH_KEY_CONTROL = 2, PEACH_KEY_ALT = 4, PEACH_KEY_META = 8,
  PEACH_KEY_CAPS_LOCK = 16,
  PEACH_KEY_HOST_TEXT = 32, // the host editor owns text and selection defaults
};
typedef enum peach_key_phase { PEACH_KEY_DOWN = 0, PEACH_KEY_UP = 1 } peach_key_phase;
// a hardware key as the web's KeyboardEvent names it: key and code are utf-8
typedef struct peach_key_event {
  peach_key_phase phase;
  uint32_t modifiers;
  uint32_t repeat, composing;
  const char* key;
  size_t key_len;
  const char* code;
  size_t code_len;
  double time_ms;
} peach_key_event;
typedef struct peach_focus_client {
  void* user;
  // a focus change the core made itself: sequential navigation, a native
  // field, a pointer press, a modal closing or the focused node going away
  void (*focus)(void* user, const peach_focus_change* change);
  // a key whose target path has a listener; nonzero when the app prevented its default
  uint32_t (*key)(void* user, peach_node target, const peach_key_event* key);
  // Enter or Space activated a node: the client dispatches its click
  void (*activate)(void* user, peach_node target);
  // a close request reached the latest closable node: the client runs its cancel and close
  void (*close)(void* user, peach_node target);
  uint32_t (*text)(void* user, peach_node target, uint32_t before, peach_dom_edit_kind kind,
      const uint16_t* data, size_t length);
  void (*copy)(void* user, const char* utf8, size_t length);
} peach_focus_client;
peach_status peach_focus_set_client(peach_core* core, const peach_focus_client* client);
// the host makes a PEACH_FOCUS_NATIVE node first responder (focused = 1) or
// resigns it (0) when core focus reaches or leaves it from another origin
typedef void (*peach_focus_native_handler)(void* user, peach_node node, uint32_t focused);
peach_status peach_focus_set_native_handler(peach_core* core, peach_focus_native_handler handler, void* user);
// Escape, the Android back button or the VoiceOver escape gesture asking the
// latest closable node to close; handled is 0 when none is open
peach_status peach_input_close_request(peach_core* core, peach_surface surface, uint32_t* handled);
// a key from the host. handled reports whether the app or a core default
// consumed it; the host gives the rest back to the platform. a key during
// composition reaches listeners and runs no default
peach_status peach_input_key(peach_core* core, peach_surface surface, const peach_key_event* key,
    uint32_t* handled);

#ifdef __cplusplus
}
#endif
#endif
