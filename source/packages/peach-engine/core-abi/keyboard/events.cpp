#include "../core/core.h"
#include "../../native/core/keyboard_event.h"

extern "C" peach_status peach_keyboard_notify(peach_core* core, const peach_keyboard_event* keyboard, double time_ms) {
  peach_event event{};
  if (!core || !peach::keyboard::packEvent(event, core->active->surface, keyboard, time_ms))
    return PEACH_E_INVALID;
  peach_core_impl::event(core, event);
  return PEACH_OK;
}
