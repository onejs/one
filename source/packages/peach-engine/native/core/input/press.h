#ifndef PEACH_CORE_INPUT_PRESS_H_
#define PEACH_CORE_INPUT_PRESS_H_

// one touch's press as react native's pressability runs it. the client
// chooses the press target and its retention region at the down and reports
// the moves it checks retention on (responder ownership and the keyboard are
// its own); the press presses in at once or after its delay, presses out
// leaving the region captured at the down and back in returning, and arms its
// long press timer at each press in. the arena's lift stops its timers; the
// client commits the tap and releases the press

#include <cstdint>
#include <vector>

#include "../peach_core.h"

namespace peach::input::press {

enum Op : int {
  // args: target slot or -1, press-in delay ms, long press delay ms or NaN,
  // the down point, then the retention region as left, right, top, bottom
  // rects
  kBegin = 0,
  // args: 0 to press out, 1 to also drop the target for the rest of the
  // touch, 2 to forget the press without events
  kRelease = 1,
  // args: long press delay ms; arms the timer when none is armed
  kArmLong = 2,
  // the client took the long press; no press in rearms it
  kLongFired = 3,
  // args: x, y; answers State bits, kRetained when the region holds the point,
  // kRepeated once the hold has repeated
  kState = 4,
  // args: x, y; answers 1 for a press in, 2 for a press out, else 0
  kMove = 5,
  // the hold repeats the action from half a second after each press in
  kArmRepeat = 6,
};

enum State : int { kPressed = 1, kRetained = 2, kRepeated = 4 };

struct Route {
  int owner = 0, surface = 0;
  uint64_t interaction = 0;
  bool operator==(const Route&) const = default;
};

struct Emitted {
  Route route;
  int slot;
  peach_press_phase phase;
  uint32_t pointer;
  double x, y, time;
};

double command(int op, uint32_t pointer, const double* args, size_t count, double time,
               std::vector<Emitted>& out, Route route = {});
bool node_pressed(int slot);
bool accept_delayed_tap(uint32_t pointer, Route route);
void deliver_aux_press(const Emitted&);
// `pointer` lifted or cancelled at the device, whatever a view saw of it
void lift(uint32_t pointer);
void retire(int slot);
bool has_any();
void frame(double now, std::vector<Emitted>& out);
void frame_contact(int owner, int surface, uint32_t pointer, double time, std::vector<Emitted>& out);
// the earliest press-in, long press or repeat deadline, NaN when none is armed
double next_deadline();

using RippleFeedbackFn = void (*)(int slot, uint32_t contact, bool pressed, double x, double y);
void set_ripple_feedback_hook(RippleFeedbackFn hook);

}  // namespace peach::input::press

#endif
