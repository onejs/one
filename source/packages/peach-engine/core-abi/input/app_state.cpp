#include "../core/core.h"
#include <cmath>

extern "C" peach_status peach_core_app_state(peach_core* core, peach_app_state state, double time_ms) {
  if (!core || !std::isfinite(time_ms) || state < PEACH_APP_ACTIVE || state > PEACH_APP_BACKGROUND)
    return PEACH_E_INVALID;
  if (core->appState == state) return PEACH_OK;
  core->appState = state;
  const uint32_t value = state;
  for (const auto& [id, surface] : core->surfaces) {
    peach_event event{PEACH_EVENT_APP_STATE, id, PEACH_NODE_NONE, time_ms};
    __builtin_memcpy(&event.data, &value, sizeof value);
    peach_core_impl::event(core, event);
  }
  return PEACH_OK;
}
