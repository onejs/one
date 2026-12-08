#pragma once
#include "peach_core_keyboard.h"
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace peach::keyboard {
inline bool packEvent(peach_event& out, peach_surface surface,
                      const peach_keyboard_event* event, double time) {
  if (!event || !std::isfinite(time) || event->phase < PEACH_KEYBOARD_WILL_SHOW ||
      event->phase > PEACH_KEYBOARD_DID_CHANGE_FRAME || !std::isfinite(event->duration_ms) ||
      event->duration_ms < 0 || event->local > 1) return false;
  for (const auto& rect : {event->begin, event->end}) {
    if (!std::isfinite(rect.x) || !std::isfinite(rect.y) || !std::isfinite(rect.width) ||
        !std::isfinite(rect.height) || rect.width < 0 || rect.height < 0) return false;
  }
  out = {PEACH_EVENT_KEYBOARD, surface, PEACH_NODE_NONE, time};
  static_assert(sizeof *event <= sizeof out.data);
  std::memcpy(&out.data, event, sizeof *event);
  return true;
}
}
