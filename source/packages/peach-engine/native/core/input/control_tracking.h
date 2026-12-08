#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct peach_control_tracking_state {
  bool tracking, inside;
} peach_control_tracking_state;

typedef enum peach_control_action {
  PEACH_CONTROL_DOWN = 1,
  PEACH_CONTROL_DOWN_REPEAT = 2,
  PEACH_CONTROL_DRAG_INSIDE = 4,
  PEACH_CONTROL_DRAG_OUTSIDE = 8,
  PEACH_CONTROL_DRAG_ENTER = 16,
  PEACH_CONTROL_DRAG_EXIT = 32,
  PEACH_CONTROL_UP_INSIDE = 64,
  PEACH_CONTROL_UP_OUTSIDE = 128,
  PEACH_CONTROL_CANCEL = 256,
} peach_control_action;

#ifdef __cplusplus
namespace peach::input {

struct ControlTracking {
  static uint32_t begin(peach_control_tracking_state& state, bool accepted, bool repeated = false) {
    state.tracking = accepted;
    if (!accepted) return 0;
    state.inside = true;
    return PEACH_CONTROL_DOWN | (repeated ? PEACH_CONTROL_DOWN_REPEAT : 0);
  }

  static uint32_t move(peach_control_tracking_state& state, bool accepted, bool inside) {
    const bool previous = state.inside;
    state.tracking = accepted;
    if (!accepted) return 0;
    state.inside = inside;
    return (inside ? PEACH_CONTROL_DRAG_INSIDE : PEACH_CONTROL_DRAG_OUTSIDE) |
           (previous == inside ? 0 : inside ? PEACH_CONTROL_DRAG_ENTER : PEACH_CONTROL_DRAG_EXIT);
  }

  static uint32_t lift(peach_control_tracking_state& state, bool inside) {
    const bool previous = state.inside;
    state.inside = inside;
    return previous == inside ? 0 : inside ? PEACH_CONTROL_DRAG_ENTER : PEACH_CONTROL_DRAG_EXIT;
  }

  static uint32_t end(peach_control_tracking_state& state, bool inside) {
    state.tracking = false;
    state.inside = inside;
    return inside ? PEACH_CONTROL_UP_INSIDE : PEACH_CONTROL_UP_OUTSIDE;
  }

  static uint32_t cancel(peach_control_tracking_state& state, bool outside = false) {
    state.tracking = false;
    if (outside) state.inside = false;
    return PEACH_CONTROL_CANCEL;
  }

  static double unhighlight_delay(bool flashed, double elapsed_ms) {
    return flashed && elapsed_ms < 120 ? 120 - elapsed_ms : 0;
  }
};

}  // namespace peach::input
#endif
