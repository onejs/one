// replays gesture-parity.ts's scenarios, one per S block, printing every
// published event's fields on one line per scenario: through the gesture
// arena alone when built standalone, else through the core abi as boxes at
// the scenario's frames carrying its recognizers
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

#include "../../native/core/input/gesture_arena.h"

namespace {

using namespace peach::input::gesture;

struct Reader {
  std::istream& in;
  double num() {
    std::string token;
    in >> token;
    return std::strtod(token.c_str(), nullptr);
  }
  int integer() { return static_cast<int>(num()); }
};

struct View {
  int parent = 0;
  Frame frame;
  // 1 scrolls vertically, 2 horizontally
  int scroll = 0;
};

// the pan fields after the long press ones, then a fling's direction and a
// native view's activate on start, stays when outside, control, disallow
// interruption and yields to continuous flags, as gesture-parity.ts writes them
void pan_fields(Reader& r, Config& c) {
  c.max_pointers = r.num();
  c.min_dist = r.num();
  c.min_velocity = r.num();
  c.min_velocity_x = r.num();
  c.min_velocity_y = r.num();
  for (double* range : {c.active_offset_x, c.active_offset_y, c.fail_offset_x, c.fail_offset_y}) {
    range[0] = r.num();
    range[1] = r.num();
  }
  c.activate_after_long_press_ms = r.num();
  c.avg_touches = r.integer() != 0;
  c.manual_activation = r.integer() != 0;
  c.direction = r.num();
  c.activate_on_start = r.integer() != 0;
  c.stays_when_outside = r.integer() != 0;
  c.ui_control = r.integer() != 0;
  c.disallow_interruption = r.integer() != 0;
  c.yields_to_continuous = r.integer() != 0;
}

#if defined(PEACH_GESTURE_REPLAY_MAIN)
void replay(Reader& r) {
  const bool android = r.integer() == 2;
  const int views = r.integer(), recognizers = r.integer(), steps = r.integer();
  std::map<int, View> frames;
  std::map<int, int> attached;
  std::string tag;
  for (int i = 0; i < views; ++i) {
    r.in >> tag;
    const int id = r.integer();
    View view;
    view.parent = r.integer();
    view.frame = {r.num(), r.num(), r.num(), r.num()};
    view.scroll = r.integer();
    frames[id] = view;
  }
  std::ostringstream line;
  line.precision(17);
  peach::arbitration::Arbitrator arbitration;
  Arena arena(
      arbitration,
      [&](int recognizer, double x, double y, Located& out) {
        const auto it = frames.find(attached[recognizer]);
        if (it == frames.end()) return false;
        out = locate_in(it->second.frame, x, y);
        out.scroll = it->second.scroll != 0;
        return true;
      },
      [&](const Event& e) {
        line << e.recognizer << ' ' << e.state << ' ' << e.old_state << ' ' << e.pointers << ' ' << e.x << ' ' << e.y
             << ' ' << e.absolute_x << ' ' << e.absolute_y << ' ' << e.duration << ' ' << e.translation_x << ' '
             << e.translation_y << ' ' << e.velocity_x << ' ' << e.velocity_y << ' ' << e.scale << ' ' << e.rotation << ' '
             << e.focal_x << ' ' << e.focal_y << ' ' << (e.pointer_inside ? 1 : 0) << ' ';
      },
      // scroll views at or under the recognizer's view; every one bounces,
      // so each consumes a drag along its axis
      [&](int recognizer, double, double, bool& vertical, bool& horizontal) {
        for (const auto& [id, view] : frames) {
          bool under = false;
          for (int at = id; at && !under; at = frames[at].parent) under = at == attached[recognizer];
          if (!under) continue;
          vertical |= view.scroll == 1;
          horizontal |= view.scroll == 2;
        }
      });
  arena.set_android(android);
  ConfigGraphs graphs(arena, arbitration);
  for (int i = 0; i < recognizers; ++i) {
    r.in >> tag;
    const int id = r.integer();
    attached[id] = r.integer();
    Config c;
    c.kind = static_cast<Kind>(r.integer());
    c.enabled = r.integer() != 0;
    c.cancels_when_outside = r.integer() != 0;
    c.hit_slop.set = r.integer() != 0;
    c.hit_slop.left = r.num();
    c.hit_slop.top = r.num();
    c.hit_slop.right = r.num();
    c.hit_slop.bottom = r.num();
    c.hit_slop.width = r.num();
    c.hit_slop.height = r.num();
    c.cancels_touches_in_view = static_cast<Toggle>(r.integer());
    c.delays_touches_began = static_cast<Toggle>(r.integer());
    c.delays_touches_ended = static_cast<Toggle>(r.integer());
    c.taps = r.num();
    c.max_duration_ms = r.num();
    c.max_delay_ms = r.num();
    c.max_dist = r.num();
    c.max_delta_x = r.num();
    c.max_delta_y = r.num();
    c.min_pointers = r.num();
    c.min_duration_ms = r.num();
    c.long_press_max_dist = r.num();
    c.pointers = r.num();
    pan_fields(r, c);
    for (auto* list : {&c.require_to_fail, &c.simultaneous_with, &c.blocks}) {
      const int count = r.integer();
      for (int k = 0; k < count; ++k) list->push_back(r.integer());
    }
    graphs.add(id, c);
  }
  for (int i = 0; i < steps; ++i) {
    r.in >> tag;
    const double t = r.num();
    if (tag == "A") {
      arena.advance(t);
      continue;
    }
    if (tag == "T") {
      arena.advance(t);
      const int recognizer = r.integer(), state = r.integer();
      arena.set_state(recognizer, state, r.integer());
      continue;
    }
    const int phase = r.integer();
    PointerEvent event;
    event.time = t;
    event.changed.id = r.integer();
    event.changed.x = event.x = r.num();
    event.changed.y = event.y = r.num();
    event.changed_touches = {event.changed};
    const bool claimed = r.integer() != 0;
    const int contacts = r.integer();
    for (int k = 0; k < contacts; ++k) {
      Touch touch;
      touch.id = r.integer();
      touch.x = r.num();
      touch.y = r.num();
      event.touches.push_back(touch);
    }
    std::vector<int> path(r.integer());
    for (int& id : path) id = r.integer();
    arena.pointer(path, static_cast<Phase>(phase), event, claimed);
  }
  std::printf("%s\n", line.str().c_str());
}
#endif

}  // namespace

#if !defined(PEACH_GESTURE_REPLAY_MAIN)
#include "../peach_core_closure.h"
#include "../peach_core_gesture.h"
#include "peach_core_closure_fields.h"
#include "surface.h"

namespace {

struct Proposed {
  int tag = 0, view = 0;
  peach_recognizer_desc desc{};
  std::vector<int> relations[3];
};

bool core_replay(Reader& r) {
  const bool android = r.integer() == 2;
  const int views = r.integer(), recognizers = r.integer(), steps = r.integer();
  std::string tag;
  std::map<int, View> frames;
  std::vector<int> order;
  for (int i = 0; i < views; ++i) {
    r.in >> tag;
    const int id = r.integer();
    View view;
    view.parent = r.integer();
    view.frame = {r.num(), r.num(), r.num(), r.num()};
    view.scroll = r.integer();
    frames[id] = view;
    order.push_back(id);
  }
  std::vector<Proposed> proposed(recognizers);
  for (Proposed& p : proposed) {
    r.in >> tag;
    p.tag = r.integer();
    p.view = r.integer();
    auto& d = p.desc;
    d.kind = static_cast<peach_recognizer_kind>(r.integer());
    if (r.integer() == 0) d.flags |= PEACH_RECOGNIZER_DISABLED;
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_CANCELS_WHEN_OUTSIDE;
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_HIT_SLOP;
    d.hit_slop = {r.num(), r.num(), r.num(), r.num(), r.num(), r.num()};
    d.cancels_touches_in_view = static_cast<peach_toggle>(r.integer());
    d.delays_touches_began = static_cast<peach_toggle>(r.integer());
    d.delays_touches_ended = static_cast<peach_toggle>(r.integer());
    const auto field = [&](uint32_t& set, uint32_t bit, auto& into) {
      const double value = r.num();
      if (std::isnan(value)) return;
      set |= bit;
      into = static_cast<std::remove_reference_t<decltype(into)>>(value);
    };
    field(d.tap.set, PEACH_TAP_TAPS, d.tap.taps);
    field(d.tap.set, PEACH_TAP_MAX_DURATION, d.tap.max_duration_ms);
    field(d.tap.set, PEACH_TAP_MAX_DELAY, d.tap.max_delay_ms);
    field(d.tap.set, PEACH_TAP_MAX_DIST, d.tap.max_dist);
    field(d.tap.set, PEACH_TAP_MAX_DELTA_X, d.tap.max_delta_x);
    field(d.tap.set, PEACH_TAP_MAX_DELTA_Y, d.tap.max_delta_y);
    field(d.tap.set, PEACH_TAP_MIN_POINTERS, d.tap.min_pointers);
    field(d.long_press.set, PEACH_LONG_PRESS_MIN_DURATION, d.long_press.min_duration_ms);
    field(d.long_press.set, PEACH_LONG_PRESS_MAX_DIST, d.long_press.max_dist);
    field(d.long_press.set, PEACH_LONG_PRESS_POINTERS, d.long_press.pointers);
    auto& pan = d.pan;
    field(pan.set, PEACH_PAN_MAX_POINTERS, pan.max_pointers);
    field(pan.set, PEACH_PAN_MIN_DIST, pan.min_dist);
    field(pan.set, PEACH_PAN_MIN_VELOCITY, pan.min_velocity);
    field(pan.set, PEACH_PAN_MIN_VELOCITY_X, pan.min_velocity_x);
    field(pan.set, PEACH_PAN_MIN_VELOCITY_Y, pan.min_velocity_y);
    const uint32_t offsets[] = {PEACH_PAN_ACTIVE_OFFSET_X, PEACH_PAN_ACTIVE_OFFSET_Y, PEACH_PAN_FAIL_OFFSET_X,
                                PEACH_PAN_FAIL_OFFSET_Y};
    double* ranges[] = {pan.active_offset_x, pan.active_offset_y, pan.fail_offset_x, pan.fail_offset_y};
    for (int k = 0; k < 4; ++k)
      for (int side = 0; side < 2; ++side) {
        const double value = r.num();
        ranges[k][side] = std::isnan(value) ? (side ? INFINITY : -INFINITY) : value;
        if (!std::isnan(value)) pan.set |= offsets[k];
      }
    field(pan.set, PEACH_PAN_ACTIVATE_AFTER_LONG_PRESS, pan.activate_after_long_press_ms);
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_AVG_TOUCHES;
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_MANUAL_ACTIVATION;
    field(d.fling.set, PEACH_FLING_DIRECTION, d.fling.direction);
    if (d.kind == PEACH_RECOGNIZER_FLING && (d.long_press.set & PEACH_LONG_PRESS_POINTERS)) {
      d.fling.set |= PEACH_FLING_POINTERS;
      d.fling.pointers = d.long_press.pointers;
    }
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_ACTIVATE_ON_START;
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_STAYS_WHEN_OUTSIDE;
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_UI_CONTROL;
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_DISALLOW_INTERRUPTION;
    if (r.integer() != 0) d.flags |= PEACH_RECOGNIZER_YIELDS_TO_CONTINUOUS;
    if (d.kind == PEACH_RECOGNIZER_PAN && (d.tap.set & PEACH_TAP_MIN_POINTERS)) {
      d.tap.set &= ~PEACH_TAP_MIN_POINTERS;
      pan.set |= PEACH_PAN_MIN_POINTERS;
      pan.min_pointers = d.tap.min_pointers;
    }
    for (auto& list : p.relations) {
      const int count = r.integer();
      for (int k = 0; k < count; ++k) list.push_back(r.integer());
    }
  }

  const auto ok = [](peach_status status) {
    if (status != PEACH_OK) std::fprintf(stderr, "gesture replay status %d\n", status);
    return status == PEACH_OK;
  };
  const View& screen = frames[order.front()];
  peach_device device{};
  device.personality = android ? PEACH_PERSONALITY_ANDROID : PEACH_PERSONALITY_IOS;
  device.width = screen.frame.width;
  device.height = screen.frame.height;
  device.scale = 1;
  peach_core* core = nullptr;
  peach_surface surface = 0;
  peach_txn* txn = nullptr;
  if (!ok(peach_core_create(nullptr, &core)) || !ok(peach_surface_create(core, &device, &surface)) ||
      !ok(peach_txn_begin(core, surface, &txn)))
    return false;
  std::map<int, peach_node> nodes;
  for (const int id : order) {
    const View& view = frames[id];
    const Frame parent = view.parent ? frames[view.parent].frame : Frame{};
    const peach_closure_style_entry style[] = {
        {PEACH_FIELD_position, 0, {PEACH_ENUM_position_absolute, 0, 0, 0}},
        {PEACH_FIELD_left, 1, {view.frame.left - parent.left, 0, 0, 0}},
        {PEACH_FIELD_top, 1, {view.frame.top - parent.top, 0, 0, 0}},
        {PEACH_FIELD_width, 1, {view.frame.width, 0, 0, 0}},
        {PEACH_FIELD_height, 1, {view.frame.height, 0, 0, 0}}};
    if (!ok(peach_txn_create(txn, view.scroll ? PEACH_NODE_SCROLL : PEACH_NODE_BOX, &nodes[id])) ||
        !ok(peach_txn_set_style(txn, nodes[id], reinterpret_cast<const uint8_t*>(style), sizeof style)))
      return false;
    peach_scroll_props scroll{};
    if (view.scroll == 2) scroll.flags = PEACH_SCROLL_HORIZONTAL;
    if (view.scroll && !ok(peach_txn_set_scroll(txn, nodes[id], &scroll))) return false;
    if (view.parent ? !ok(peach_txn_insert(txn, nodes[view.parent], nodes[id], 0))
                    : !ok(peach_surface_set_root(core, surface, nodes[id])))
      return false;
  }
  // every recognizer first, then each takes its relations by handle
  std::map<int, peach_recognizer> handles;
  for (Proposed& p : proposed)
    if (!ok(peach_txn_add_recognizer(txn, nodes[p.view], &p.desc, &handles[p.tag]))) return false;
  for (Proposed& p : proposed) {
    std::vector<peach_recognizer> lists[3];
    for (int k = 0; k < 3; ++k)
      for (const int other : p.relations[k]) lists[k].push_back(handles[other]);
    p.desc.require_to_fail = lists[0].data();
    p.desc.require_to_fail_count = lists[0].size();
    p.desc.simultaneous_with = lists[1].data();
    p.desc.simultaneous_with_count = lists[1].size();
    p.desc.blocks = lists[2].data();
    p.desc.blocks_count = lists[2].size();
    if (!ok(peach_txn_set_recognizer(txn, handles[p.tag], &p.desc))) return false;
  }
  if (!ok(peach_txn_commit(txn))) return false;
  std::map<peach_recognizer, int> tags;
  for (const auto& [id, handle] : handles) tags[handle] = id;

  std::ostringstream line;
  line.precision(17);
  const auto drain = [&] {
    peach_event events[64];
    for (size_t count; (count = peach_core_drain_events(core, events, 64));)
      for (size_t k = 0; k < count; ++k) {
        if (events[k].type != PEACH_EVENT_GESTURE) continue;
        const peach_gesture_event& e = events[k].data.gesture;
        line << tags[e.recognizer] << ' ' << e.state << ' ' << e.old_state << ' ' << e.pointers << ' ' << e.x << ' '
             << e.y << ' ' << e.surface_x << ' ' << e.surface_y << ' ' << e.duration_ms << ' ' << e.translation_x << ' '
             << e.translation_y << ' ' << e.velocity_x << ' ' << e.velocity_y << ' ' << e.scale << ' ' << e.rotation << ' '
             << e.focal_x << ' ' << e.focal_y << ' ' << (e.pointer_inside & PEACH_GESTURE_POINTER_INSIDE) << ' ';
      }
  };
  drain();
  for (int i = 0; i < steps; ++i) {
    r.in >> tag;
    const double t = r.num();
    if (tag == "A") {
      if (!ok(peach_core_frame(core, surface, t))) return false;
      drain();
      continue;
    }
    if (tag == "T") {
      const int id = r.integer(), state = r.integer(), pointers = r.integer();
      if (!ok(peach_core_frame(core, surface, t)) ||
          !ok(peach_core_set_recognizer_state(core, handles[id], static_cast<peach_gesture_state>(state), pointers)))
        return false;
      drain();
      continue;
    }
    const int phase = r.integer(), id = r.integer();
    const double x = r.num(), y = r.num();
    r.integer();
    for (int k = r.integer() * 3; k > 0; --k) r.num();
    for (int k = r.integer(); k > 0; --k) r.num();
    if (!ok(peach_input_pointer(core, surface, static_cast<peach_pointer_phase>(phase), id, x, y, t))) return false;
    drain();
  }
  std::printf("%s\n", line.str().c_str());
  peach_core_destroy(core);
  return true;
}

}  // namespace

int peach_input_gesture_replay() {
  Reader reader{std::cin};
  std::string tag;
  while (std::cin >> tag)
    if (tag != "S" || !core_replay(reader)) return 1;
  return 0;
}
#endif

#if defined(PEACH_GESTURE_REPLAY_MAIN)
int main() {
  Reader reader{std::cin};
  std::string tag;
  while (std::cin >> tag) {
    if (tag != "S") return 2;
    replay(reader);
  }
  return 0;
}
#endif
