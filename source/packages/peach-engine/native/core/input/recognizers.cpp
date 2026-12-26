#include "recognizers.h"
#include "../peach_core_dom_route.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

namespace peach::recognizers {
namespace {

void freeSlot(CoreState& coreState, Table& table, uint32_t index) {
  table.slots[index] = {};
  ++coreState.revision;
  table.free.push_back(index);
}

peach_status readDesc(const Table& table, const peach_recognizer_desc* desc, Change& out) {
  using peach::input::gesture::Kind;
  using peach::input::gesture::Toggle;
  if (!desc || desc->kind < PEACH_RECOGNIZER_TAP || desc->kind > PEACH_RECOGNIZER_NATIVE_VIEW ||
      (desc->flags & ~8191u) || desc->cancels_touches_in_view > PEACH_TOGGLE_OFF ||
      desc->delays_touches_began > PEACH_TOGGLE_OFF ||
      desc->delays_touches_ended > PEACH_TOGGLE_OFF)
    return PEACH_E_INVALID;
  auto& c = out.config;
  c.kind = static_cast<Kind>(desc->kind);
  c.enabled = !(desc->flags & PEACH_RECOGNIZER_DISABLED);
  c.cancels_when_outside = desc->flags & PEACH_RECOGNIZER_CANCELS_WHEN_OUTSIDE;
  c.avg_touches = desc->flags & PEACH_RECOGNIZER_AVG_TOUCHES;
  c.manual_activation = desc->flags & PEACH_RECOGNIZER_MANUAL_ACTIVATION;
  c.activate_on_start = desc->flags & PEACH_RECOGNIZER_ACTIVATE_ON_START;
  c.stays_when_outside = desc->flags & PEACH_RECOGNIZER_STAYS_WHEN_OUTSIDE;
  c.ui_control = desc->flags & PEACH_RECOGNIZER_UI_CONTROL;
  c.disallow_interruption = desc->flags & PEACH_RECOGNIZER_DISALLOW_INTERRUPTION;
  c.yields_to_continuous = desc->flags & PEACH_RECOGNIZER_YIELDS_TO_CONTINUOUS;
  c.fails_past_touch_slop = desc->flags & PEACH_RECOGNIZER_FAILS_PAST_TOUCH_SLOP;
  c.wheel = desc->flags & PEACH_RECOGNIZER_WHEEL;
  c.simultaneous_with_scroll = desc->flags & PEACH_RECOGNIZER_SIMULTANEOUS_WITH_SCROLL;
  if (!std::isfinite(desc->wheel_smoothing_ms) || desc->wheel_smoothing_ms < 0)
    return PEACH_E_INVALID;
  c.wheel_smoothing_ms = desc->wheel_smoothing_ms;
  c.cancels_touches_in_view = static_cast<Toggle>(desc->cancels_touches_in_view);
  c.delays_touches_began = static_cast<Toggle>(desc->delays_touches_began);
  c.delays_touches_ended = static_cast<Toggle>(desc->delays_touches_ended);
  if (desc->flags & PEACH_RECOGNIZER_HIT_SLOP) {
    const auto& s = desc->hit_slop;
    for (const double value : {s.left, s.top, s.right, s.bottom, s.width, s.height})
      if (std::isinf(value)) return PEACH_E_INVALID;
    c.hit_slop = {s.left, s.top, s.right, s.bottom, s.width, s.height, true};
  }
  const auto distance = [](double value) { return std::isfinite(value) && value >= 0; };
  const auto& tap = desc->tap;
  if ((tap.set & ~127u) || ((tap.set & PEACH_TAP_TAPS) && tap.taps < 1) ||
      ((tap.set & PEACH_TAP_MIN_POINTERS) && tap.min_pointers < 1))
    return PEACH_E_INVALID;
  const std::pair<uint32_t, double> tapFields[] = {
      {PEACH_TAP_MAX_DURATION, tap.max_duration_ms},
      {PEACH_TAP_MAX_DELAY, tap.max_delay_ms},
      {PEACH_TAP_MAX_DIST, tap.max_dist},
      {PEACH_TAP_MAX_DELTA_X, tap.max_delta_x},
      {PEACH_TAP_MAX_DELTA_Y, tap.max_delta_y}};
  for (const auto& [bit, value] : tapFields)
    if ((tap.set & bit) && !distance(value)) return PEACH_E_INVALID;
  const auto pick = [](uint32_t set, uint32_t bit, double value) {
    return set & bit ? value : NAN;
  };
  c.taps = pick(tap.set, PEACH_TAP_TAPS, tap.taps);
  c.min_pointers = pick(tap.set, PEACH_TAP_MIN_POINTERS, tap.min_pointers);
  c.max_duration_ms = pick(tap.set, PEACH_TAP_MAX_DURATION, tap.max_duration_ms);
  c.max_delay_ms = pick(tap.set, PEACH_TAP_MAX_DELAY, tap.max_delay_ms);
  c.max_dist = pick(tap.set, PEACH_TAP_MAX_DIST, tap.max_dist);
  c.max_delta_x = pick(tap.set, PEACH_TAP_MAX_DELTA_X, tap.max_delta_x);
  c.max_delta_y = pick(tap.set, PEACH_TAP_MAX_DELTA_Y, tap.max_delta_y);
  const auto& press = desc->long_press;
  if ((press.set & ~7u) || ((press.set & PEACH_LONG_PRESS_POINTERS) && press.pointers < 1) ||
      ((press.set & PEACH_LONG_PRESS_MIN_DURATION) && !distance(press.min_duration_ms)) ||
      ((press.set & PEACH_LONG_PRESS_MAX_DIST) && !distance(press.max_dist)))
    return PEACH_E_INVALID;
  c.pointers = pick(press.set, PEACH_LONG_PRESS_POINTERS, press.pointers);
  c.min_duration_ms = pick(press.set, PEACH_LONG_PRESS_MIN_DURATION, press.min_duration_ms);
  c.long_press_max_dist = pick(press.set, PEACH_LONG_PRESS_MAX_DIST, press.max_dist);
  const auto& pan = desc->pan;
  if ((pan.set & ~2047u) || ((pan.set & PEACH_PAN_MIN_POINTERS) && pan.min_pointers < 1) ||
      ((pan.set & PEACH_PAN_MAX_POINTERS) && pan.max_pointers < 1))
    return PEACH_E_INVALID;
  const std::pair<uint32_t, double> panFields[] = {
      {PEACH_PAN_MIN_DIST, pan.min_dist},
      {PEACH_PAN_MIN_VELOCITY, pan.min_velocity},
      {PEACH_PAN_MIN_VELOCITY_X, pan.min_velocity_x},
      {PEACH_PAN_MIN_VELOCITY_Y, pan.min_velocity_y},
      {PEACH_PAN_ACTIVATE_AFTER_LONG_PRESS, pan.activate_after_long_press_ms}};
  for (const auto& [bit, value] : panFields)
    if ((pan.set & bit) && !std::isfinite(value)) return PEACH_E_INVALID;
  const std::tuple<uint32_t, const double*, double*> ranges[] = {
      {PEACH_PAN_ACTIVE_OFFSET_X, pan.active_offset_x, c.active_offset_x},
      {PEACH_PAN_ACTIVE_OFFSET_Y, pan.active_offset_y, c.active_offset_y},
      {PEACH_PAN_FAIL_OFFSET_X, pan.fail_offset_x, c.fail_offset_x},
      {PEACH_PAN_FAIL_OFFSET_Y, pan.fail_offset_y, c.fail_offset_y}};
  for (const auto& [bit, from, into] : ranges) {
    if (!(pan.set & bit)) continue;
    if (std::isnan(from[0]) || std::isnan(from[1])) return PEACH_E_INVALID;
    into[0] = from[0];
    into[1] = from[1];
  }
  if (desc->kind == PEACH_RECOGNIZER_PAN)
    c.min_pointers = pick(pan.set, PEACH_PAN_MIN_POINTERS, pan.min_pointers);
  c.max_pointers = pick(pan.set, PEACH_PAN_MAX_POINTERS, pan.max_pointers);
  c.min_dist = pick(pan.set, PEACH_PAN_MIN_DIST, pan.min_dist);
  c.min_velocity = pick(pan.set, PEACH_PAN_MIN_VELOCITY, pan.min_velocity);
  c.min_velocity_x = pick(pan.set, PEACH_PAN_MIN_VELOCITY_X, pan.min_velocity_x);
  c.min_velocity_y = pick(pan.set, PEACH_PAN_MIN_VELOCITY_Y, pan.min_velocity_y);
  c.activate_after_long_press_ms =
      pick(pan.set, PEACH_PAN_ACTIVATE_AFTER_LONG_PRESS, pan.activate_after_long_press_ms);
  const auto& fling = desc->fling;
  if ((fling.set & ~3u) || ((fling.set & PEACH_FLING_POINTERS) && fling.pointers < 1) ||
      ((fling.set & PEACH_FLING_DIRECTION) && (fling.direction < 1 || fling.direction > 15)))
    return PEACH_E_INVALID;
  if (desc->kind == PEACH_RECOGNIZER_FLING)
    c.pointers = pick(fling.set, PEACH_FLING_POINTERS, fling.pointers);
  c.direction = pick(fling.set, PEACH_FLING_DIRECTION, fling.direction);
  const std::tuple<const peach_recognizer*, size_t, std::vector<peach_recognizer>*> relations[] = {
      {desc->require_to_fail, desc->require_to_fail_count, &out.requireToFail},
      {desc->simultaneous_with, desc->simultaneous_with_count, &out.simultaneousWith},
      {desc->blocks, desc->blocks_count, &out.blocks}};
  for (const auto& [list, count, into] : relations) {
    if (count && !list) return PEACH_E_INVALID;
    for (size_t index = 0; index < count; ++index) {
      if (findIndex(table, list[index]) < 0) return PEACH_E_STALE_HANDLE;
      into->push_back(list[index]);
    }
  }
  if (desc->group_count && !desc->groups) return PEACH_E_INVALID;
  for (size_t index = 0; index < desc->group_count; ++index) {
    const auto& source = desc->groups[index];
    if (source.kind < PEACH_GESTURE_RACE || source.kind > PEACH_GESTURE_SIMULTANEOUS ||
        !source.member_count || !source.members)
      return PEACH_E_INVALID;
    Change::Group group{source.kind, {}};
    std::vector<peach_recognizer> seen;
    for (size_t branch = 0; branch < source.member_count; ++branch) {
      const auto& member = source.members[branch];
      if (!member.recognizer_count || !member.recognizers) return PEACH_E_INVALID;
      auto& handles = group.members.emplace_back();
      for (size_t item = 0; item < member.recognizer_count; ++item) {
        const auto handle = member.recognizers[item];
        if (findIndex(table, handle) < 0) return PEACH_E_STALE_HANDLE;
        if (std::find(seen.begin(), seen.end(), handle) != seen.end()) return PEACH_E_INVALID;
        handles.push_back(handle);
        seen.push_back(handle);
      }
    }
    out.groups.push_back(std::move(group));
  }
  return PEACH_OK;
}

void relate(CoreState& coreState, Table& table, Host& host, const Change& change) {
  auto config = change.config;
  const std::pair<const std::vector<peach_recognizer>*, std::vector<int>*> lists[] = {
      {&change.requireToFail, &config.require_to_fail},
      {&change.simultaneousWith, &config.simultaneous_with},
      {&change.blocks, &config.blocks}};
  for (const auto& [handles, tags] : lists)
    for (const peach_recognizer handle : *handles) {
      const int64_t index = findIndex(table, handle);
      if (index >= 0 && table.slots[index].state == Recognizer::State::live)
        tags->push_back(table.slots[index].tag);
    }
  for (const auto& source : change.groups) {
    auto& group = config.groups.emplace_back();
    group.kind = static_cast<peach::arbitration::GroupKind>(source.kind);
    for (const auto& handles : source.members) {
      auto& tags = group.members.emplace_back();
      for (const auto handle : handles) {
        const auto index = findIndex(table, handle);
        if (index >= 0 && table.slots[index].state == Recognizer::State::live)
          tags.push_back(table.slots[index].tag);
      }
    }
  }
  table.slots[change.index].config = config;
  ++coreState.revision;
  host.input().update_recognizer(table.slots[change.index].tag, config);
}

peach_status stageChange(Table& table, TxnState& txnState, peach_core_scene::Table& sceneTable,
                         peach_core_scene::Txn& sceneTxn, uint32_t payloadType,
                         peach_recognizer handle, Change change) {
  const int64_t index = findIndex(table, handle);
  if (index < 0) return PEACH_E_STALE_HANDLE;
  const auto& slot = table.slots[index];
  change.node = slot.state == Recognizer::State::live ? sceneTable.handle(slot.node) : 0;
  for (const auto& pending : txnState.changes)
    if (!change.node && pending.op == Change::Op::add && pending.index == index)
      change.node = pending.node;
  change.index = static_cast<uint32_t>(index);
  const auto status = sceneTxn.payload(payloadType, change.node,
                                       static_cast<uint32_t>(txnState.changes.size()), nullptr, 0);
  if (status == PEACH_OK) txnState.changes.push_back(std::move(change));
  return status;
}

}  // namespace

peach_recognizer handleOf(const Table& table, uint32_t index) {
  return (static_cast<peach_recognizer>(table.slots[index].generation) << 32) | index;
}

int64_t findIndex(const Table& table, peach_recognizer handle) {
  const uint64_t index = handle & 0xffffffffu;
  if (index >= table.slots.size()) return -1;
  const auto& slot = table.slots[index];
  return slot.state != Recognizer::State::free && slot.generation == (handle >> 32)
             ? static_cast<int64_t>(index)
             : -1;
}

// leaves a free slot at the back of the free list with room for its next generation
static bool reserve(CoreState& coreState, Table& table) {
  auto& generations = coreState.generations;
  auto& free = table.free;
  auto& slots = table.slots;
  const auto exhausted = [&](size_t index) {
    return index < generations.size() && generations[index] == PEACH_HANDLE_GENERATIONS - 1;
  };
  while (!free.empty() && exhausted(free.back())) free.pop_back();
  if (free.empty()) {
    while (exhausted(slots.size())) slots.emplace_back();
    if (slots.size() > UINT32_MAX) return false;
    free.push_back(static_cast<uint32_t>(slots.size()));
    slots.emplace_back();
  }
  if (free.back() >= generations.size()) generations.resize(size_t(free.back()) + 1);
  return true;
}

peach_status stageAdd(CoreState& coreState, Table& table, TxnState& txnState,
                      peach_core_scene::Txn& sceneTxn, uint32_t payloadType, int nodeSlot,
                      peach_node node, const peach_recognizer_desc* desc, peach_recognizer* out) {
  if (!out) return PEACH_E_INVALID;
  if (nodeSlot < 0) return PEACH_E_STALE_HANDLE;
  Change change{Change::Op::add};
  if (const auto status = readDesc(table, desc, change); status != PEACH_OK) return status;
  auto& generations = coreState.generations;
  auto& free = table.free;
  auto& slots = table.slots;
  if (!reserve(coreState, table)) return PEACH_E_NO_MEMORY;
  change.index = free.back();
  change.node = node;
  const auto status = sceneTxn.payload(payloadType, node,
                                       static_cast<uint32_t>(txnState.changes.size()), nullptr, 0);
  if (status != PEACH_OK) return status;
  free.pop_back();
  auto& slot = slots[change.index];
  slot.generation = ++generations[change.index];
  slot.state = Recognizer::State::speculative;
  slot.kind = desc->kind;
  txnState.created.push_back(change.index);
  *out = handleOf(table, change.index);
  txnState.changes.push_back(std::move(change));
  return PEACH_OK;
}

peach_status stageSet(Table& table, TxnState& txnState, peach_core_scene::Table& sceneTable,
                      peach_core_scene::Txn& sceneTxn, uint32_t payloadType,
                      peach_recognizer handle, const peach_recognizer_desc* desc) {
  const int64_t index = findIndex(table, handle);
  if (index < 0) return PEACH_E_STALE_HANDLE;
  if (!desc || desc->kind != table.slots[index].kind) return PEACH_E_INVALID;
  Change change{Change::Op::set};
  if (const auto status = readDesc(table, desc, change); status != PEACH_OK) return status;
  return stageChange(table, txnState, sceneTable, sceneTxn, payloadType, handle, std::move(change));
}

peach_status stageRemove(Table& table, TxnState& txnState, peach_core_scene::Table& sceneTable,
                         peach_core_scene::Txn& sceneTxn, uint32_t payloadType,
                         peach_recognizer handle) {
  return stageChange(table, txnState, sceneTable, sceneTxn, payloadType, handle,
                     Change{Change::Op::remove});
}

void apply(CoreState& coreState, Table& table, TxnState& txnState, Host& host, int slot,
           uint32_t changeIndex) {
  auto& change = txnState.changes[changeIndex];
  auto& recognizer = table.slots[change.index];
  change.applied = true;
  if (change.op == Change::Op::add) {
    recognizer.state = Recognizer::State::live;
    recognizer.node = slot;
    recognizer.tag = coreState.nextTag++;
    auto& owned = table.byNode[slot];
    owned.insert(std::ranges::lower_bound(owned, change.index), change.index);
    ++coreState.revision;
    host.input().add_recognizer(slot, recognizer.tag, change.config);
  } else if (change.op == Change::Op::remove) {
    host.input().remove_recognizer(recognizer.tag);
    if (const auto found = table.byNode.find(recognizer.node); found != table.byNode.end()) {
      auto& owned = found->second;
      owned.erase(std::ranges::lower_bound(owned, change.index));
      if (owned.empty()) table.byNode.erase(found);
    }
    freeSlot(coreState, table, change.index);
  }
}

void committed(CoreState& coreState, Table& table, TxnState& txnState, Host& host) {
  for (const auto& change : txnState.changes)
    if (change.applied && change.op != Change::Op::remove &&
        table.slots[change.index].state == Recognizer::State::live)
      relate(coreState, table, host, change);
  for (const uint32_t index : txnState.created)
    if (table.slots[index].state == Recognizer::State::speculative)
      freeSlot(coreState, table, index);
}

void abandoned(CoreState& coreState, Table& table, TxnState& txnState) {
  for (const uint32_t index : txnState.created) freeSlot(coreState, table, index);
}

void retireNode(CoreState& coreState, Table& table, int slot) {
  if (auto owned = table.byNode.extract(slot))
    for (const uint32_t index : owned.mapped()) freeSlot(coreState, table, index);
}

bool pressable(const Table& table, int slot) {
  const auto owned = table.byNode.find(slot);
  return owned != table.byNode.end() &&
      std::ranges::any_of(owned->second, [&](uint32_t index) {
        const auto kind = table.slots[index].kind;
        return kind == PEACH_RECOGNIZER_TAP || kind == PEACH_RECOGNIZER_LONG_PRESS ||
            kind == PEACH_RECOGNIZER_NATIVE_VIEW;
      });
}

void domGestures(CoreState& coreState, Table& table, peach::input::PointerArena& input, int slot,
                 bool tap, bool hold) {
  using peach::input::gesture::Kind;
  using peach::input::gesture::Toggle;
  const auto sync = [&](bool wanted, peach_recognizer_kind kind) {
    auto owned = table.byNode.find(slot);
    const auto at = owned == table.byNode.end() ? std::vector<uint32_t>::iterator{}
        : std::ranges::find_if(owned->second, [&](uint32_t index) {
            return table.slots[index].dom && table.slots[index].kind == kind;
          });
    const bool present = owned != table.byNode.end() && at != owned->second.end();
    if (wanted == present) return;
    if (!wanted) {
      const uint32_t index = *at;
      input.remove_recognizer(table.slots[index].tag);
      owned->second.erase(at);
      if (owned->second.empty()) table.byNode.erase(owned);
      freeSlot(coreState, table, index);
      return;
    }
    if (!reserve(coreState, table)) return;
    const uint32_t index = table.free.back();
    table.free.pop_back();
    auto& recognizer = table.slots[index];
    recognizer.generation = ++coreState.generations[index];
    recognizer.state = Recognizer::State::live;
    recognizer.kind = kind;
    recognizer.node = slot;
    recognizer.tag = coreState.nextTag++;
    recognizer.dom = true;
    auto& config = recognizer.config;
    config.kind = static_cast<Kind>(kind);
    config.cancels_touches_in_view = Toggle::kOff;
    // a touch that leaves the slop is no longer a click, but a press held any length still is
    config.fails_past_touch_slop = kind == PEACH_RECOGNIZER_TAP;
    config.after_content_touch = kind == PEACH_RECOGNIZER_TAP;
    if (kind == PEACH_RECOGNIZER_TAP) config.max_duration_ms = peach::input::gesture::kInfinity;
    auto& nodeOwned = table.byNode[slot];
    nodeOwned.insert(std::ranges::lower_bound(nodeOwned, index), index);
    ++coreState.revision;
    input.add_recognizer(slot, recognizer.tag, config);
  };
  sync(tap, PEACH_RECOGNIZER_TAP);
  sync(hold, PEACH_RECOGNIZER_LONG_PRESS);
}

void reset(CoreState& coreState, Table& table, peach::input::Responder& responder) {
  responder.clear();
  table.byNode.clear();
  for (uint32_t index = 0; index < table.slots.size(); ++index)
    if (table.slots[index].state != Recognizer::State::free) freeSlot(coreState, table, index);
}

void onEvent(const CoreState& coreState, Table& table, Host& host, int slot,
             const peach::input::gesture::Event& gesture) {
  const auto found = std::find_if(table.slots.begin(), table.slots.end(), [&](const auto& r) {
    return r.state == Recognizer::State::live && r.tag == gesture.recognizer;
  });
  if (found == table.slots.end()) return;
  peach_event value{PEACH_EVENT_GESTURE, host.surface(), host.table().handle(slot), gesture.time};
  auto& out = value.data.gesture;
  out.recognizer = !found->dom ? handleOf(table, static_cast<uint32_t>(found - table.slots.begin()))
      : found->kind == PEACH_RECOGNIZER_TAP ? PEACH_RECOGNIZER_DOM_TAP
      : PEACH_RECOGNIZER_DOM_LONG_PRESS;
  out.state = static_cast<uint32_t>(gesture.state);
  out.old_state = static_cast<uint32_t>(gesture.old_state);
  out.pointers = static_cast<uint32_t>(gesture.pointers);
  const uint32_t source = gesture.wheel ? PEACH_GESTURE_SOURCE_WHEEL
      : found->kind == PEACH_RECOGNIZER_HOVER ? PEACH_GESTURE_SOURCE_POINTER
                                              : PEACH_GESTURE_SOURCE_TOUCH;
  out.pointer_inside = (gesture.pointer_inside ? PEACH_GESTURE_POINTER_INSIDE : 0u) |
                       (source << PEACH_GESTURE_SOURCE_SHIFT);
  out.x = gesture.x;
  out.y = gesture.y;
  out.surface_x = gesture.absolute_x;
  out.surface_y = gesture.absolute_y;
  out.duration_ms = gesture.duration;
  out.translation_x = gesture.translation_x;
  out.translation_y = gesture.translation_y;
  out.velocity_x = gesture.velocity_x;
  out.velocity_y = gesture.velocity_y;
  out.scale = gesture.scale;
  out.rotation = gesture.rotation;
  out.focal_x = gesture.focal_x;
  out.focal_y = gesture.focal_y;
  if (found->dom) {
    host.emitEvent(value);
    return;
  }
  const bool transition = out.state != out.old_state;
  const bool compatibility = !found->valueBinding;
  const auto outputs = found->values;
  bool updates = found->updates;
  if (updates && out.state == PEACH_GESTURE_ACTIVE) {
    const double* x = outputs.change_x;
    const double* y = outputs.change_y;
    if (std::isfinite(x[0]) || std::isfinite(x[1]) || std::isfinite(y[0]) || std::isfinite(y[1])) {
      const uint8_t zone = uint8_t(out.translation_x <= x[0]) |
                           (uint8_t(out.translation_x >= x[1]) << 1) |
                           (uint8_t(out.translation_y <= y[0]) << 2) |
                           (uint8_t(out.translation_y >= y[1]) << 3);
      updates = zone != std::exchange(found->changeZone, zone);
    }
  }
  if (transition) found->tracking = out.state == PEACH_GESTURE_BEGAN;
  const auto& gestureHost = coreState.gestureHost;
  if (gestureHost.event &&
      !gestureHost.event(gestureHost.user, out.recognizer, &out, gesture.time, compatibility))
    return;
  if (!compatibility) {
    host.valuesGestureSet(outputs.state, out.state);
    if (out.state == PEACH_GESTURE_ACTIVE || out.old_state == PEACH_GESTURE_ACTIVE) {
      host.valuesGestureSet(outputs.velocity_x, out.velocity_x);
      host.valuesGestureSet(outputs.velocity_y, out.velocity_y);
    }
    if (out.state == PEACH_GESTURE_ACTIVE) {
      host.valuesGestureSet(outputs.translation_x, out.translation_x);
      host.valuesGestureSet(outputs.translation_y, out.translation_y);
      host.valuesGestureSet(outputs.scale, out.scale);
      host.valuesGestureSet(outputs.rotation, out.rotation);
      host.valuesGestureSet(outputs.focal_x, out.focal_x);
      host.valuesGestureSet(outputs.focal_y, out.focal_y);
    }
  }
  if (compatibility || transition || updates) host.emitEvent(value);
}

void onPointers(const CoreState& coreState, const Table& table, Host& host, int tag,
                peach_pointer_phase phase, const peach_pointer_point* points, size_t count,
                double time, bool contentTouch) {
  const auto& gestureHost = coreState.gestureHost;
  if (!gestureHost.pointer) return;
  for (uint32_t index = 0; index < table.slots.size(); ++index) {
    const auto& recognizer = table.slots[index];
    if (recognizer.state == Recognizer::State::live && recognizer.tag == tag) {
      if (!recognizer.observePointers || (recognizer.observePointers == 2 && !recognizer.tracking))
        return;
      peach::input::gesture::Frame frame;
      if (!host.input().frame_of(recognizer.node, frame)) return;
      std::vector<peach_gesture_pointer> located;
      for (size_t point = 0; point < count; ++point)
        located.push_back({points[point].pointer, points[point].stationary,
                           points[point].x - frame.left, points[point].y - frame.top,
                           points[point].x, points[point].y});
      gestureHost.pointer(gestureHost.user, handleOf(table, index), phase, located.data(),
                          located.size(), time, contentTouch);
      return;
    }
  }
}

peach_status bindGestureValues(Table& table, Host& host, bool inTransaction,
                               peach_recognizer handle, const peach_gesture_values* values,
                               uint32_t updates) {
  const auto index = findIndex(table, handle);
  if (index < 0) return PEACH_E_STALE_HANDLE;
  auto& recognizer = table.slots[index];
  if (recognizer.state != Recognizer::State::live || inTransaction) return PEACH_E_STATE;
  if (!values || updates > 1) return PEACH_E_INVALID;
  if (std::isinf(values->change_x[0]) || std::isinf(values->change_x[1]) ||
      std::isinf(values->change_y[0]) || std::isinf(values->change_y[1]))
    return PEACH_E_INVALID;
  for (const auto id : {values->translation_x, values->translation_y, values->velocity_x,
                        values->velocity_y, values->scale, values->rotation, values->focal_x,
                        values->focal_y, values->state})
    if (id && !host.valuesAcceptGesture(id)) return PEACH_E_SCHEMA;
  recognizer.values = *values;
  recognizer.valueBinding = true;
  recognizer.updates = updates;
  return PEACH_OK;
}

peach_status observePointers(Table& table, peach_recognizer handle, uint32_t observe) {
  const auto index = findIndex(table, handle);
  if (observe > 2) return PEACH_E_INVALID;
  if (index < 0) return observe ? PEACH_E_STALE_HANDLE : PEACH_OK;
  table.slots[index].observePointers = static_cast<uint8_t>(observe);
  return PEACH_OK;
}

size_t readInfo(const Table& table, const peach_core_scene::Table& sceneTable,
                peach_recognizer_info* out, size_t capacity) {
  size_t count = 0;
  for (uint32_t index = 0; index < table.slots.size(); ++index) {
    const auto& r = table.slots[index];
    if (r.state != Recognizer::State::live) continue;
    if (out && count < capacity) {
      const auto& c = r.config;
      const uint32_t flags = (c.enabled ? 0 : PEACH_RECOGNIZER_DISABLED) |
                             (c.manual_activation ? PEACH_RECOGNIZER_MANUAL_ACTIVATION : 0) |
                             (c.simultaneous_with_scroll ? PEACH_RECOGNIZER_SIMULTANEOUS_WITH_SCROLL : 0);
      out[count] = {handleOf(table, index), sceneTable.handle(r.node), r.kind, flags,
                    static_cast<peach_toggle>(c.cancels_touches_in_view),
                    static_cast<peach_toggle>(c.delays_touches_began),
                    static_cast<peach_toggle>(c.delays_touches_ended)};
    }
    ++count;
  }
  return count;
}

int simultaneous(const Table& table, const peach::input::PointerArena& input,
                 peach_recognizer a, peach_recognizer b) {
  const auto first = findIndex(table, a), second = findIndex(table, b);
  return first >= 0 && second >= 0 &&
         input.recognizers_simultaneous(table.slots[first].tag, table.slots[second].tag);
}

peach_status cancelTouches(Table& table, peach::input::PointerArena& input, bool inTransaction,
                           peach_recognizer handle) {
  if (inTransaction) return PEACH_E_STATE;
  const auto index = findIndex(table, handle);
  if (index < 0) return PEACH_E_STALE_HANDLE;
  input.cancel_recognizer_touches(table.slots[index].tag);
  return PEACH_OK;
}

peach_status setState(const CoreState& coreState, Table& table,
                      peach::input::PointerArena& input, bool inTransaction,
                      peach_recognizer handle, peach_gesture_state state, int32_t pointers) {
  if (inTransaction || state < PEACH_GESTURE_POSSIBLE || state > PEACH_GESTURE_ENDED)
    return PEACH_E_INVALID;
  const auto index = findIndex(table, handle);
  if (index < 0) return PEACH_E_STALE_HANDLE;
  const auto& recognizer = table.slots[index];
  const auto& host = coreState.gestureHost;
  if (state == PEACH_GESTURE_ACTIVE && recognizer.kind == PEACH_RECOGNIZER_PAN &&
      recognizer.config.manual_activation && host.can_activate_pan) {
    const auto* tracked = input.tracked_pointers(recognizer.tag);
    if (tracked && !host.can_activate_pan(host.user, handle, tracked->data(), tracked->size()))
      state = PEACH_GESTURE_FAILED;
  }
  input.set_recognizer_state(recognizer.tag, state, pointers);
  return PEACH_OK;
}

peach_status negotiateResponder(peach::input::Responder& responder, bool inTransaction,
                                peach_node target, uint32_t phase,
                                const std::function<peach_node(peach_node)>& parent,
                                peach_responder_invoke invoke, void* user, peach_node* out) {
  if (!parent || !invoke || !out || phase > 1 || inTransaction) return PEACH_E_INVALID;
  struct Adapter final : peach::input::Responder::Host {
    using Node = peach::input::Responder::Node;
    const std::function<Node(Node)>* parentCallback;
    peach_responder_invoke invokeCallback;
    void* user;
    Node parent(Node node) override { return (*parentCallback)(node); }
    void prepare(const std::vector<Node>&, peach::input::Responder::Phase) override {}
    void prepare_raw(const std::vector<Node>&, std::vector<uint8_t>&) override {}
    int invoke(Node node, peach::input::Responder::Action action,
               peach::input::Responder::Phase phase) override {
      return invokeCallback(user, node, static_cast<uint32_t>(action),
                            static_cast<uint32_t>(phase));
    }
  } adapter;
  adapter.parentCallback = &parent;
  adapter.invokeCallback = invoke;
  adapter.user = user;
  *out = responder.negotiate(target, static_cast<peach::input::Responder::Phase>(phase), adapter);
  return PEACH_OK;
}

}  // namespace peach::recognizers
