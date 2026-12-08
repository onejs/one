#include "../peach_core_keyboard.h"
#include "../core/core.h"
#include "../core/css.h"
#include "../value/values.h"
#include <cmath>

extern "C" peach_status peach_keyboard_update(peach_core* core, const peach_rect* frame, double progress) {
  if (!core || !frame || !std::isfinite(frame->x) || !std::isfinite(frame->y) ||
      !std::isfinite(frame->width) || !std::isfinite(frame->height) || frame->width < 0 || frame->height < 0 ||
      !std::isfinite(progress) || progress < 0 || progress > 1) return PEACH_E_INVALID;
  // a hidden keyboard has an empty bounding rect, as navigator.virtualKeyboard reports it
  const std::array<double, 4> keyboard = frame->height > 0
      ? std::array{frame->x, frame->y, frame->width, frame->height} : std::array<double, 4>{};
  if (core->keyboard != keyboard) {
    core->keyboard = keyboard;
#ifndef PEACH_NO_CSS_CASCADE
    for (const auto& [id, surface] : core->surfaces) {
      if (!surface->keyboardOverlaysContent || !surface->cssStyle) continue;
      const peach_core_impl::SurfaceScope scope(core, id);
      peach_core_impl::cssStyleRefresh(core);
    }
#endif
  }
  const double fields[] = {frame->x, frame->y, frame->width, frame->height, progress, double(frame->height > 0)};
  return peach_core_impl::valuesPlatformSet(core, PEACH_VALUE_KEYBOARD_X, fields);
}
