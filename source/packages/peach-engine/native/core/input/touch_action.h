#ifndef PEACH_CORE_INPUT_TOUCH_ACTION_H_
#define PEACH_CORE_INPUT_TOUCH_ACTION_H_

#include <cmath>
#include <cstdint>

// the touch-action bits a touch may start; pan-left lets a finger moving right
// scroll, as Chromium reads the gesture's first delta
namespace peach::input::touch_action {
constexpr uint8_t kPanLeft = 1, kPanRight = 2, kPanUp = 4, kPanDown = 8, kPinchZoom = 16;
constexpr uint8_t kPanX = kPanLeft | kPanRight, kPanY = kPanUp | kPanDown, kPan = kPanX | kPanY;
constexpr uint8_t kAuto = kPan | kPinchZoom;

inline uint8_t pan_direction(double dx, double dy) {
  return std::abs(dx) > std::abs(dy)
      ? (dx > 0 ? kPanLeft : kPanRight)
      : (dy > 0 ? kPanUp : kPanDown);
}
}  // namespace peach::input::touch_action

#endif  // PEACH_CORE_INPUT_TOUCH_ACTION_H_
