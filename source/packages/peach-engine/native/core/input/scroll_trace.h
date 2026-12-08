#ifndef PEACH_CORE_INPUT_SCROLL_TRACE_H_
#define PEACH_CORE_INPUT_SCROLL_TRACE_H_
#include "scroll_physics.h"
#include "../trace.h"
namespace peach::scroll {
inline void trace_momentum_begin(const MomentumState& state) {
  if(!peach_trace::on(peach_trace::kScroll))return;
  auto& r=peach_trace::push(peach_trace::kScroll,peach_trace::kMomentumBegin);
  r.i[0]=state.driver.kind==Physics::Kind::android_over_scroller;r.i[1]=state.bouncing;
  r.d[0]=state.offset;r.d[1]=state.velocity;
}
inline void trace_momentum_step(const MomentumStep& step,bool spring) {
  if(!peach_trace::on(peach_trace::kScroll))return;
  auto& r=peach_trace::push(peach_trace::kScroll,peach_trace::kMomentumStep);
  r.i[0]=step.done;r.i[1]=step.clamped;r.i[2]=static_cast<int32_t>(step.absorbed_edge);r.i[3]=spring;
  r.d[0]=step.state.offset;r.d[1]=step.state.velocity;
}
}
#endif
