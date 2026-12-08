#ifndef PEACH_CORE_INPUT_EDGE_EFFECT_H_
#define PEACH_CORE_INPUT_EDGE_EFFECT_H_

// android's EdgeEffect stretch physics (frameworks/base/core/java/android/
// widget/EdgeEffect.java): the pull damping curve, the onAbsorb impulse and
// the underdamped release spring. distances are normalized to the viewport
// and times are seconds, except the clock stamps, which are the caller's.
// the shipping engine calls these through edge_effect_wasm.cpp.

namespace peach::edge_effect {

enum class Edge { top, bottom, left, right };

struct State {
  bool operator==(const State&) const = default;
  Edge edge = Edge::top;
  double progress = 0;
  // post-damp signed overscroll the stretch shader reads
  double overscroll_x = 0, overscroll_y = 0;
  // undamped signed pull; the release spring drives it to zero
  double raw_x = 0, raw_y = 0;
  bool releasing = false;
  double spring_velocity_x = 0, spring_velocity_y = 0, spring_last_time = 0;
};

// a pull of signed_pull pixels past the edge; false when too small to show
bool create_pull(bool horizontal, double signed_pull, double viewport_size, double now, State& out);
// a fling's terminal velocity absorbed at the start or end edge
bool create_absorb(bool end, bool horizontal, double velocity, double viewport_size, double now,
                   State& out);
void begin_release(State& state, double now);
// one release frame; false once the spring has settled
bool advance_release(State& state, double dt_seconds, double now);

}  // namespace peach::edge_effect

#endif  // PEACH_CORE_INPUT_EDGE_EFFECT_H_
