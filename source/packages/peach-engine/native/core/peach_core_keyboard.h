#ifndef PEACH_CORE_KEYBOARD_H_
#define PEACH_CORE_KEYBOARD_H_
#include "peach_core.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum peach_keyboard_phase {
  PEACH_KEYBOARD_WILL_SHOW = 0, PEACH_KEYBOARD_DID_SHOW = 1,
  PEACH_KEYBOARD_WILL_HIDE = 2, PEACH_KEYBOARD_DID_HIDE = 3,
  PEACH_KEYBOARD_WILL_CHANGE_FRAME = 4, PEACH_KEYBOARD_DID_CHANGE_FRAME = 5,
} peach_keyboard_phase;
typedef struct peach_keyboard_event {
  peach_rect begin, end;
  double duration_ms;
  peach_keyboard_phase phase;
  uint32_t curve, local;
} peach_keyboard_event;
static inline peach_keyboard_event peach_event_keyboard(const peach_event* event) {
  peach_keyboard_event keyboard;
  __builtin_memcpy(&keyboard, &event->data, sizeof keyboard);
  return keyboard;
}

// the visible keyboard rectangle in surface points; progress is zero hidden and one shown.
peach_status peach_keyboard_update(peach_core* core, const peach_rect* frame, double progress);
peach_status peach_keyboard_notify(peach_core* core, const peach_keyboard_event* event, double time_ms);

#ifdef __cplusplus
}
#endif
#endif
