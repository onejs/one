#include "route.h"
#include <cstring>
#include <vector>

namespace peach_core_impl {

namespace {
void store(DomListens& records, int slot, const DomListen& record) {
  const auto& listen = record.listen;
  if (!listen.react_capture && !listen.react_bubble && !listen.capture && !listen.bubble &&
      !record.parent && !record.owner && !record.flags)
    records.erase(slot);
  else
    records[slot] = record;
}
}  // namespace

// the host sends its own listeners, the route parent and flags; the React
// handlers come from the element record (domListenReact)
bool domListenApply(DomListens& records, int slot, uint32_t flags, const uint8_t* bytes,
    size_t length) {
  DomListen record;
  if (!bytes || length != sizeof record) return false;
  std::memcpy(&record, bytes, sizeof record);
  record.flags = flags;
  const uint32_t own = domOwnListen(records, slot);
  const auto found = records.find(slot);
  record.listen.react_capture = found == records.end() ? 0 : found->second.listen.react_capture;
  record.listen.react_bubble = found == records.end() ? 0 : found->second.listen.react_bubble;
  store(records, slot, record);
  return (record.listen.capture | record.listen.bubble) != own;
}

uint32_t domOwnListen(const DomListens& records, int slot) {
  const auto found = records.find(slot);
  return found == records.end() ? 0 : found->second.listen.capture | found->second.listen.bubble;
}

void domListenReact(DomListens& records, int slot, uint32_t capture, uint32_t bubble) {
  const auto found = records.find(slot);
  DomListen record = found == records.end() ? DomListen{} : found->second;
  record.listen.react_capture = capture;
  record.listen.react_bubble = bubble;
  store(records, slot, record);
}

namespace {
constexpr size_t kMaxDepth = 512;
constexpr size_t kMaxWalk = kMaxDepth * 4;

int routeParent(const DomRouteTree& tree, int slot, const DomListen* record) {
  const int next = record && record->parent ? tree.resolve(record->parent) : -1;
  return next >= 0 ? next : tree.parent(slot);
}

// the enter and leave types of the boundary a crossing sends each element
constexpr uint32_t kBoundaryTypes = 1u << PEACH_DOM_POINTERENTER | 1u << PEACH_DOM_POINTERLEAVE |
    1u << PEACH_DOM_MOUSEENTER | 1u << PEACH_DOM_MOUSELEAVE;

struct PathElement {
  peach_node node;
  // the boundary types no listener hears here: none of its own, no capture above it
  uint32_t unheard;
};

std::vector<PathElement> elementPath(const DomListens& records, const DomRouteTree& tree,
                                     peach_node target) {
  struct Walked {
    peach_node element;
    uint32_t own, capture;
  };
  std::vector<Walked> walked;
  uint32_t above = 0;
  size_t steps = 0;
  for (int slot = tree.resolve(target); slot >= 0 && steps++ < kMaxWalk;) {
    const auto found = records.find(slot);
    const auto* record = found == records.end() ? nullptr : &found->second;
    if (record && (record->flags & PEACH_DOM_LISTEN_OUTER)) {
      above = record->listen.capture;
      break;
    }
    const uint32_t capture = record ? record->listen.capture : 0;
    walked.push_back({tree.element(slot) ? tree.handle(slot) : PEACH_NODE_NONE,
        capture | (record ? record->listen.bubble : 0), capture});
    slot = routeParent(tree, slot, record);
  }
  std::vector<PathElement> path;
  for (size_t index = walked.size(); index-- > 0;) {
    const auto& at = walked[index];
    if (at.element) path.push_back({at.element, kBoundaryTypes & ~(at.own | above)});
    above |= at.capture;
  }
  return {path.rbegin(), path.rend()};
}

size_t boundary(const DomListens& records, const DomRouteTree& tree, peach_node from,
    peach_node to, peach_dom_route_step* out, size_t cap) {
  if (from == to) return 0;
  const auto left = elementPath(records, tree, from);
  const auto entered = elementPath(records, tree, to);
  size_t fromEnd = left.size(), toEnd = entered.size();
  while (fromEnd && toEnd && left[fromEnd - 1].node == entered[toEnd - 1].node) {
    --fromEnd;
    --toEnd;
  }
  const size_t total = fromEnd + toEnd;
  size_t count = 0;
  for (size_t index = 0; index < fromEnd && count < cap; ++index)
    out[count++] = {left[index].node, PEACH_DOM_STEP_LEAVE, left[index].unheard};
  while (toEnd && count < cap) {
    --toEnd;
    out[count++] = {entered[toEnd].node, PEACH_DOM_STEP_ENTER, entered[toEnd].unheard};
  }
  return total;
}
}  // namespace

bool domHears(const DomListens& records, const DomRouteTree& tree, int slot, uint32_t type) {
  if (records.empty()) return false;
  for (size_t steps = 0; slot >= 0 && steps < kMaxWalk; ++steps) {
    const auto found = records.find(slot);
    const auto* record = found == records.end() ? nullptr : &found->second;
    if (record) {
      const auto& listen = record->listen;
      if ((listen.react_capture | listen.react_bubble | listen.capture | listen.bubble) >> type & 1) return true;
    }
    slot = routeParent(tree, slot, record);
  }
  return false;
}

size_t domRoute(const DomListens& records, const DomRouteTree& tree,
    peach_node target, uint32_t type, uint32_t flags, peach_dom_route_step* out, size_t cap,
    peach_node related) {
  if (!out) cap = 0;
  if (flags & PEACH_DOM_ROUTE_BOUNDARY) return boundary(records, tree, target, related, out, cap);
  if (type >= PEACH_DOM_EVENT_COUNT) return 0;
  const int targetSlot = tree.resolve(target);
  if (targetSlot < 0) return 0;
  const uint32_t bit = 1u << type;
  const bool react = flags & PEACH_DOM_ROUTE_REACT;
  const bool bubbles = flags & PEACH_DOM_ROUTE_BUBBLES;
  // React listens for enter and leave on the element itself, so it runs their
  // handlers at the target only
  const bool reactTargetOnly = kBoundaryTypes & bit;
  // the target's ancestors holding a handler for the type, nearest first
  const DomListen* path[kMaxDepth];
  peach_node nodes[kMaxDepth];
  size_t depth = 0;
  const DomListen* targetListen = nullptr;
  const DomListen* outer = nullptr;
  for (int slot = targetSlot, steps = 0; slot >= 0 && steps < int(kMaxWalk); ++steps) {
    const auto found = records.find(slot);
    const DomListen* record = found == records.end() ? nullptr : &found->second;
    if (record && (record->flags & PEACH_DOM_LISTEN_OUTER)) {
      outer = record;
      break;
    }
    if (record) {
      const auto& listen = record->listen;
      if (slot == targetSlot) targetListen = record;
      else if (depth < kMaxDepth &&
          ((listen.react_capture | listen.react_bubble | listen.capture | listen.bubble) & bit)) {
        path[depth] = record;
        nodes[depth++] = tree.handle(slot);
      }
    }
    slot = routeParent(tree, slot, record);
  }
  size_t count = 0;
  const auto emit = [&](peach_node node, peach_dom_step step) {
    if (count < cap) out[count] = {node, uint32_t(step), 0};
    ++count;
  };
  if (outer && (outer->listen.capture & bit)) emit(0, PEACH_DOM_STEP_OUTER_CAPTURE);
  if (react) {
    for (size_t index = depth; index-- > 0;)
      if (path[index]->listen.react_capture & bit) emit(nodes[index], PEACH_DOM_STEP_REACT_CAPTURE);
    if (targetListen && (targetListen->listen.react_capture & bit))
      emit(target, PEACH_DOM_STEP_REACT_CAPTURE);
  }
  for (size_t index = depth; index-- > 0;)
    if (path[index]->listen.capture & bit) emit(nodes[index], PEACH_DOM_STEP_CAPTURE);
  if (targetListen) {
    const auto& listen = targetListen->listen;
    if (react && reactTargetOnly && (listen.react_bubble & bit))
      emit(target, PEACH_DOM_STEP_REACT_TARGET);
    if (listen.capture & bit) emit(target, PEACH_DOM_STEP_TARGET_CAPTURE);
    if (listen.bubble & bit) emit(target, PEACH_DOM_STEP_TARGET_BUBBLE);
  }
  if (bubbles)
    for (size_t index = 0; index < depth; ++index)
      if (path[index]->listen.bubble & bit) emit(nodes[index], PEACH_DOM_STEP_BUBBLE);
  if (react && !reactTargetOnly) {
    if (targetListen && (targetListen->listen.react_bubble & bit))
      emit(target, PEACH_DOM_STEP_REACT_BUBBLE);
    for (size_t index = 0; index < depth; ++index)
      if (path[index]->listen.react_bubble & bit) emit(nodes[index], PEACH_DOM_STEP_REACT_BUBBLE);
  }
  if (bubbles && outer && (outer->listen.bubble & bit)) emit(0, PEACH_DOM_STEP_OUTER_BUBBLE);
  return count;
}

}  // namespace peach_core_impl
