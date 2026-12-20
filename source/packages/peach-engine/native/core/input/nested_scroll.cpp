#include "nested_scroll.h"

#include <algorithm>
#include <cmath>

namespace peach::input {
static_assert(sizeof(peach_nested_scroll_event) == 72);
static_assert(sizeof(peach_nested_scroll_result) == 40);
namespace {

peach_nested_scroll_event event_for(uint32_t phase, peach_node target, peach_node parent,
                                    peach_node child, uint32_t type, uint32_t axes) {
  peach_nested_scroll_event event{};
  event.phase = phase;
  event.target = target;
  event.parent = parent;
  event.child = child;
  event.input_type = type;
  event.axes = axes;
  return event;
}

bool valid_reply(const peach_nested_scroll_result& result) {
  return result.handled <= 1 && std::isfinite(result.consumed_x) && std::isfinite(result.consumed_y);
}

}  // namespace

NestedScrolling::Session* NestedScrolling::session(peach_node target, uint32_t type) {
  for (auto& entry : sessions_)
    if (entry.target == target && entry.type == type) return &entry;
  return nullptr;
}

void NestedScrolling::stop(const Session& captured, Host& host) {
  const Session stopped = captured;
  std::erase_if(sessions_, [&](const Session& entry) {
    return entry.target == stopped.target && entry.type == stopped.type;
  });
  peach_nested_scroll_result ignored{};
  host.invoke(event_for(PEACH_NESTED_STOP, stopped.target, stopped.parent, stopped.child,
                        stopped.type, stopped.axes), ignored);
}

void NestedScrolling::retire(peach_node node, Host& host) {
  ++closing_;
  for (;;) {
    const auto found = std::find_if(sessions_.begin(), sessions_.end(), [&](const Session& entry) {
      return entry.target == node || entry.parent == node || entry.child == node;
    });
    if (found == sessions_.end()) break;
    stop(*found, host);
  }
  --closing_;
}

void NestedScrolling::clear(Host& host) {
  ++closing_;
  while (!sessions_.empty()) stop(sessions_.back(), host);
  --closing_;
}

peach_status NestedScrolling::dispatch(const peach_nested_scroll_event& request,
                                       peach_nested_scroll_result& result, Host& host) {
  result = {};
  if (!request.target || request.input_type > PEACH_NESTED_NON_TOUCH || request.axes > 3 ||
      request.phase > PEACH_NESTED_FLING || request.phase == PEACH_NESTED_ACCEPTED ||
      request.fling_consumed > 1 || !std::isfinite(request.delta_x) || !std::isfinite(request.delta_y) ||
      !std::isfinite(request.consumed_x) || !std::isfinite(request.consumed_y)) return PEACH_E_INVALID;
  const bool fling = request.phase == PEACH_NESTED_PRE_FLING || request.phase == PEACH_NESTED_FLING;
  if (fling && request.input_type != PEACH_NESTED_TOUCH) return PEACH_E_INVALID;
  Session* current = session(request.target, request.input_type);
  if (request.phase == PEACH_NESTED_START) {
    if (closing_) return PEACH_E_STATE;
    if (current) { result.handled = 1; return PEACH_OK; }
    peach_node child = request.target;
    int steps = 0;
    for (peach_node parent = host.parent(child); parent && steps < 512;
         child = parent, parent = host.parent(parent), ++steps) {
      auto event = event_for(PEACH_NESTED_START, request.target, parent, child, request.input_type, request.axes);
      peach_nested_scroll_result reply{};
      host.invoke(event, reply);
      if (!valid_reply(reply)) return PEACH_E_HOST;
      if (!reply.handled) continue;
      sessions_.push_back({request.target, parent, child, request.input_type, request.axes});
      event.phase = PEACH_NESTED_ACCEPTED;
      host.invoke(event, reply);
      result.handled = 1;
      return PEACH_OK;
    }
    return PEACH_OK;
  }
  if (!current) return PEACH_OK;
  const Session captured = *current;
  if (request.phase == PEACH_NESTED_STOP) {
    stop(captured, host);
    result.handled = 1;
    return PEACH_OK;
  }
  if (!fling && request.delta_x == 0 && request.delta_y == 0 &&
      (request.phase != PEACH_NESTED_SCROLL || (request.consumed_x == 0 && request.consumed_y == 0)))
    return PEACH_OK;
  auto event = request;
  event.parent = captured.parent;
  event.child = captured.child;
  event.axes = captured.axes;
  const Point before = host.origin(request.target);
  host.invoke(event, result);
  if (!valid_reply(result)) { result = {}; return PEACH_E_HOST; }
  if (fling) {
    result.consumed_x = result.consumed_y = 0;
    result.offset_x = result.offset_y = 0;
  } else {
    result.handled = request.phase == PEACH_NESTED_SCROLL || result.consumed_x != 0 || result.consumed_y != 0;
    const Point after = host.origin(request.target);
    const double ox = after.x - before.x, oy = after.y - before.y;
    result.offset_x = std::isfinite(ox) ? ox : 0;
    result.offset_y = std::isfinite(oy) ? oy : 0;
  }
  return PEACH_OK;
}

}  // namespace peach::input
