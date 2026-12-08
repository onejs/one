// replays surface-parity.ts's touch scripts through the core abi: a scroll
// node with the scenario's props over one content box, driven by
// peach_input_pointer and peach_core_frame, printing the offset its scroll
// events report after each event. input lines use parity.cpp's G layout; an N
// line nests a vertical scroll node below a header box in the outer one and
// prints both offsets after each event.
#include "surface.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <initializer_list>
#include <string>
#include <vector>

#include "../peach_core_closure.h"
#include "peach_core_closure_fields.h"

namespace {

double num(std::istringstream& in) {
  std::string token;
  in >> token;
  return std::strtod(token.c_str(), nullptr);
}

bool ok(peach_status status) { return status == PEACH_OK; }

peach_device make_device(double platform, double scale, double width, double height) {
  peach_device device{};
  device.personality = platform == 2 ? PEACH_PERSONALITY_ANDROID : PEACH_PERSONALITY_IOS;
  device.width = width;
  device.height = height;
  device.scale = scale;
  return device;
}

bool set_extent(peach_txn* txn, peach_node node, uint32_t field, double value) {
  const peach_closure_style_entry entry{field, 1, {value, 0, 0, 0}};
  return ok(peach_txn_set_style(txn, node, reinterpret_cast<const uint8_t*>(&entry), sizeof entry));
}

// drives the events, printing the offset of each scroll node after each one
bool drive(std::istringstream& in, peach_core* core, peach_surface surface, int events,
           std::initializer_list<peach_node> scrolls, bool horizontal) {
  std::vector<peach_node> nodes(scrolls);
  std::vector<double> offsets(nodes.size(), 0);
  for (int i = 0; i < events; i++) {
    const int type = static_cast<int>(num(in));
    const double x = num(in), y = num(in), t = num(in);
    const peach_status status = type == 4 ? peach_core_frame(core, surface, t)
                                          : peach_input_pointer(core, surface, static_cast<peach_pointer_phase>(type),
                                                                1, x, y, t);
    if (!ok(status)) {
      std::fprintf(stderr, "event %d status %d\n", i, status);
      return false;
    }
    peach_event drained[16];
    for (size_t count; (count = peach_core_drain_events(core, drained, 16));)
      for (size_t at = 0; at < count; at++)
        for (size_t n = 0; n < nodes.size(); n++)
          if (drained[at].type == PEACH_EVENT_SCROLL && drained[at].node == nodes[n])
            offsets[n] = horizontal ? drained[at].data.scroll.x : drained[at].data.scroll.y;
    for (const double offset : offsets) std::printf(" %.17g", offset);
  }
  std::fputc('\n', stdout);
  return true;
}

bool nested(std::istringstream& in) {
  const double platform = num(in), scale = num(in), width = num(in), height = num(in);
  const double top = num(in), inner_height = num(in), inner_content = num(in), outer_content = num(in);
  const int events = static_cast<int>(num(in));
  peach_core* core = nullptr;
  peach_surface surface = 0;
  peach_txn* txn = nullptr;
  peach_node outer = 0, body = 0, header = 0, inner = 0, inner_body = 0, tail = 0;
  const peach_device device = make_device(platform, scale, width, height);
  const peach_closure_style_entry viewport[] = {{PEACH_FIELD_width, 1, {width, 0, 0, 0}},
                                                {PEACH_FIELD_height, 1, {height, 0, 0, 0}}};
  const peach_scroll_props props{};
  if (!ok(peach_core_create(nullptr, &core)) || !ok(peach_surface_create(core, &device, &surface)) ||
      !ok(peach_txn_begin(core, surface, &txn)) || !ok(peach_txn_create(txn, PEACH_NODE_SCROLL, &outer)) ||
      !ok(peach_txn_create(txn, PEACH_NODE_BOX, &body)) || !ok(peach_txn_create(txn, PEACH_NODE_BOX, &header)) ||
      !ok(peach_txn_create(txn, PEACH_NODE_SCROLL, &inner)) ||
      !ok(peach_txn_create(txn, PEACH_NODE_BOX, &inner_body)) || !ok(peach_txn_create(txn, PEACH_NODE_BOX, &tail)) ||
      !ok(peach_txn_insert(txn, outer, body, 0)) || !ok(peach_txn_insert(txn, body, header, 0)) ||
      !ok(peach_txn_insert(txn, body, inner, 0)) || !ok(peach_txn_insert(txn, body, tail, 0)) ||
      !ok(peach_txn_insert(txn, inner, inner_body, 0)) || !ok(peach_txn_set_scroll(txn, outer, &props)) ||
      !ok(peach_txn_set_scroll(txn, inner, &props)) ||
      !ok(peach_txn_observe(txn, outer, PEACH_CLOSURE_SCROLL)) ||
      !ok(peach_txn_observe(txn, inner, PEACH_CLOSURE_SCROLL)) ||
      !ok(peach_txn_set_style(txn, outer, reinterpret_cast<const uint8_t*>(viewport), sizeof viewport)) ||
      !set_extent(txn, header, PEACH_FIELD_height, top) || !set_extent(txn, inner, PEACH_FIELD_height, inner_height) ||
      !set_extent(txn, inner_body, PEACH_FIELD_height, inner_content) ||
      !set_extent(txn, tail, PEACH_FIELD_height, outer_content) || !ok(peach_surface_set_root(core, surface, outer)) ||
      !ok(peach_txn_commit(txn))) {
    std::fputs("nested scene setup failed\n", stderr);
    return false;
  }
  const bool driven = drive(in, core, surface, events, {outer, inner}, false);
  peach_core_destroy(core);
  return driven;
}

bool replay(std::istringstream& in) {
  const auto num = [&in] { return ::num(in); };
  const double platform = num(), scale = num();
  peach_scroll_props props{};
  const bool horizontal = num() != 0;
  if (horizontal) props.flags |= PEACH_SCROLL_HORIZONTAL;
  if (num() == 0) props.flags |= PEACH_SCROLL_NO_BOUNCE;
  const double always = num();
  props.always_bounce = always < 0 ? PEACH_TOGGLE_DEFAULT : always ? PEACH_TOGGLE_ON : PEACH_TOGGLE_OFF;
  if (num() != 0) props.flags |= PEACH_SCROLL_PAGING;
  if (num() != 0) props.flags |= PEACH_SCROLL_DIRECTIONAL_LOCK;
  props.deceleration = static_cast<peach_deceleration>(num());
  props.deceleration_rate = num();
  const double interval = num();
  props.snap_interval = std::isnan(interval) ? 0 : interval;
  const double width = num(), height = num(), content = num();
  num();
  num();
  const int events = static_cast<int>(num());

  peach_core* core = nullptr;
  peach_surface surface = 0;
  peach_txn* txn = nullptr;
  peach_node scroll = 0, body = 0;
  const peach_device device = make_device(platform, scale, width, height);
  const peach_closure_style_entry viewport[] = {{PEACH_FIELD_width, 1, {width, 0, 0, 0}},
                                                {PEACH_FIELD_height, 1, {height, 0, 0, 0}}};
  if (!ok(peach_core_create(nullptr, &core)) || !ok(peach_surface_create(core, &device, &surface)) ||
      !ok(peach_txn_begin(core, surface, &txn)) || !ok(peach_txn_create(txn, PEACH_NODE_SCROLL, &scroll)) ||
      !ok(peach_txn_create(txn, PEACH_NODE_BOX, &body)) || !ok(peach_txn_insert(txn, scroll, body, 0)) ||
      !ok(peach_txn_set_scroll(txn, scroll, &props)) ||
      !ok(peach_txn_observe(txn, scroll, PEACH_CLOSURE_SCROLL)) ||
      !ok(peach_txn_set_style(txn, scroll, reinterpret_cast<const uint8_t*>(viewport), sizeof viewport)) ||
      !set_extent(txn, body, horizontal ? PEACH_FIELD_width : PEACH_FIELD_height, content) ||
      !ok(peach_surface_set_root(core, surface, scroll)) || !ok(peach_txn_commit(txn))) {
    std::fputs("scene setup failed\n", stderr);
    return false;
  }
  const bool driven = drive(in, core, surface, events, {scroll}, horizontal);
  peach_core_destroy(core);
  return driven;
}

}  // namespace

int peach_input_surface_replay() {
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line);
    std::string command;
    in >> command;
    if (command == "G" ? !replay(in) : command != "N" || !nested(in)) return 1;
  }
  return 0;
}
