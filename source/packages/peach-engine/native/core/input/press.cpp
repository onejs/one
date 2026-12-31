#include "press.h"

#include <algorithm>
#include <cmath>

namespace peach::input::press {
namespace {

struct Rect {
  double left, right, top, bottom;
};

struct Press {
  Route route;
  uint32_t pointer = 0;
  int slot = -1;
  std::vector<Rect> region;
  double x = 0, y = 0, long_delay = NAN;
  bool retained = true, pressed = false, long_fired = false, lifted = false;
  double press_in_at = NAN, long_at = NAN, repeat_at = NAN;
  bool repeats = false, repeated = false;
  int repeat_count = 0;
};

std::vector<Press> presses;
RippleFeedbackFn rippleFeedbackHook = nullptr;

inline void rippleFeedback(int slot, uint32_t contact, bool pressed, double x, double y) {
  if (rippleFeedbackHook) rippleFeedbackHook(slot, contact, pressed, x, y);
}

bool contains(const Press& press, double x, double y) {
  return std::any_of(press.region.begin(), press.region.end(),
                     [&](const Rect& r) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; });
}

void emit(const Press& press, peach_press_phase phase, double time, std::vector<Emitted>& out) {
  if (phase == PEACH_PRESS_IN || phase == PEACH_PRESS_OUT)
    rippleFeedback(press.slot, press.pointer, phase == PEACH_PRESS_IN, press.x, press.y);
  out.push_back({press.route, press.slot, phase, press.pointer, press.x, press.y, time});
}

// ios 27.1 holds: five slow repeats, fifteen quicker, then the fastest
constexpr double kSlowRepeat = 500, kQuickRepeat = 100, kFastRepeat = 50;

void arm_repeat(Press& press, double time) {
  press.repeat_count = 0;
  press.repeat_at = time + kSlowRepeat;
}

void press_in(Press& press, double time, std::vector<Emitted>& out) {
  press.press_in_at = NAN;
  press.pressed = true;
  emit(press, PEACH_PRESS_IN, time, out);
  if (!press.long_fired && std::isfinite(press.long_delay)) press.long_at = time + press.long_delay;
  if (press.repeats) arm_repeat(press, time);
}

void release(Press& press, double time, std::vector<Emitted>& out) {
  press.press_in_at = NAN;
  press.long_at = NAN;
  press.repeat_at = NAN;
  if (!press.pressed) return;
  press.pressed = false;
  emit(press, PEACH_PRESS_OUT, time, out);
}

Press* find(uint32_t pointer) {
  const auto found = std::find_if(presses.begin(), presses.end(), [&](const Press& p) { return p.pointer == pointer; });
  return found == presses.end() ? nullptr : &*found;
}

void forget(uint32_t pointer) {
  std::erase_if(presses, [&](const Press& p) { return p.pointer == pointer; });
}

}  // namespace

double command(int op, uint32_t pointer, const double* args, size_t count, double time,
               std::vector<Emitted>& out, Route route) {
  if (op == kBegin) {
    if (count < 5 || (count - 5) % 4) return -1;
    forget(pointer);
    Press& press = presses.emplace_back();
    press.pointer = pointer;
    press.route = route;
    press.slot = static_cast<int>(args[0]);
    press.long_delay = args[2];
    press.x = args[3];
    press.y = args[4];
    for (size_t i = 5; i < count; i += 4) press.region.push_back({args[i], args[i + 1], args[i + 2], args[i + 3]});
    press.retained = contains(press, press.x, press.y);
    if (press.slot < 0) return 0;
    if (args[1] > 0) press.press_in_at = time + args[1];
    else press_in(press, time, out);
    return 0;
  }
  Press* press = find(pointer);
  if (!press || (route.owner && route != press->route)) return op == kState ? 0 : -1;
  if (op == kRelease) {
    const int mode = count ? static_cast<int>(args[0]) : 0;
    if (mode == 2) {
      if (press->pressed)
        rippleFeedback(press->slot, press->pointer, false, press->x, press->y);
      forget(pointer);
      return 0;
    }
    release(*press, time, out);
    if (mode == 1) press->slot = -1;
    if (press->lifted) forget(pointer);
  } else if (op == kArmLong) {
    if (!count) return -1;
    if (std::isnan(press->long_at) && !press->long_fired) press->long_at = time + args[0];
  } else if (op == kArmRepeat) {
    press->repeats = true;
    if (press->pressed) arm_repeat(*press, time);
  } else if (op == kLongFired) {
    press->long_fired = true;
  } else if (op == kState) {
    if (count < 2) return -1;
    return (press->pressed ? kPressed : 0) | (press->slot >= 0 && contains(*press, args[0], args[1]) ? kRetained : 0) |
        (press->repeated ? kRepeated : 0);
  } else if (op == kMove) {
    if (count < 2) return -1;
    press->x = args[0];
    press->y = args[1];
    if (press->slot < 0) return 0;
    const bool retained = contains(*press, press->x, press->y);
    if (retained == press->retained) return 0;
    press->retained = retained;
    if (!std::isnan(press->press_in_at)) return 0;
    if (retained) press_in(*press, time, out);
    else if (press->pressed) release(*press, time, out);
    else return 0;
    return retained ? 1 : 2;
  } else {
    return -1;
  }
  return 0;
}

bool node_pressed(int slot) {
  return slot >= 0 && std::any_of(presses.begin(), presses.end(),
      [slot](const Press& press) { return press.slot == slot && press.pressed; });
}

bool accept_delayed_tap(uint32_t pointer, Route route) {
  auto* press = find(pointer);
  if (!press || press->route != route || !std::isfinite(press->press_in_at)) return false;
  press->press_in_at = NAN;
  rippleFeedback(press->slot, pointer, true, press->x, press->y);
  rippleFeedback(press->slot, pointer, false, press->x, press->y);
  return true;
}

void set_ripple_feedback_hook(RippleFeedbackFn hook) { rippleFeedbackHook = hook; }

void lift(uint32_t pointer) {
  Press* press = find(pointer);
  if (!press) return;
  // a dropped target has nothing left to commit; otherwise the lift is the
  // client's to commit, its release the last op, and nothing fires after it
  if (press->slot < 0) {
    forget(pointer);
    return;
  }
  press->lifted = true;
}

void retire(int slot) {
  for (Press& press : presses)
    if (press.slot == slot) {
      press.slot = -1;
      press.pressed = false;
      press.press_in_at = NAN;
      press.long_at = NAN;
      press.repeat_at = NAN;
    }
}
bool has_any() { return !presses.empty(); }

static void advance_press(Press& press, double now, std::vector<Emitted>& out) {
  if (press.lifted) return;
  if (press.press_in_at <= now) {
    press.press_in_at = NAN;
    if (press.retained) press_in(press, now, out);
  }
  if (press.long_at <= now) {
    press.long_at = NAN;
    emit(press, PEACH_PRESS_LONG, now, out);
  }
  if (press.repeat_at <= now) {
    press.repeated = true;
    const int count = ++press.repeat_count;
    press.repeat_at = now + (count < 5 ? kSlowRepeat : count < 20 ? kQuickRepeat : kFastRepeat);
    emit(press, PEACH_PRESS_REPEAT, now, out);
  }
}

void frame(double now, std::vector<Emitted>& out) {
  for (Press& press : presses) advance_press(press, now, out);
}

void frame_contact(int owner, int surface, uint32_t pointer, double time, std::vector<Emitted>& out) {
  auto* press = find(pointer);
  if (press && press->route.owner == owner && press->route.surface == surface)
    advance_press(*press, time, out);
}

double next_deadline() {
  double next = NAN;
  for (const Press& press : presses) {
    if (press.lifted) continue;
    for (const double at : {press.press_in_at, press.long_at, press.repeat_at})
      if (!std::isnan(at) && !(at >= next)) next = at;
  }
  return next;
}

}  // namespace peach::input::press
