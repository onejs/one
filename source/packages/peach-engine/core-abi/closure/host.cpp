#include "peach_core_closure.h"
#include "peach_core_closure_fields.h"
#include "peach_core_gesture.h"
#include "../input/surface.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <source_location>

#if !defined(PEACH_CORE_GPU)
extern "C" int peach_frame_graphite_submit() { return 0; }
extern "C" int peach_frame_graphite_outstanding() { return 0; }
#endif

#if defined(PEACH_CLOSURE_LOCAL_HOST) && !defined(PEACH_HOST_NO_JS)
#include <emscripten/emscripten.h>

extern "C" double peach_host_invoke(const char* name, const double*, int) {
  if (std::strcmp(name, "peach_host_now") == 0) return emscripten_get_now();
  std::fprintf(stderr, "unexpected core import: %s\n", name);
  std::abort();
}
#endif

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

// the desktop harness: the abi contract, then the input replays the parity scripts drive
#if !defined(__EMSCRIPTEN__) && !TARGET_OS_IPHONE && !defined(__ANDROID__)
#include "../core/core.h"
#include "../peach_core_mount.h"
#include "../../native/core/style/style_entries.h"
#include <string>
#include <string_view>

static void contract() {
  const auto check = [](bool value, std::source_location location = std::source_location::current()) {
    if (!value) { std::fprintf(stderr, "abi contract failed at line %u\n", location.line()); std::exit(1); }
  };
  peach_core* core = nullptr;
  check(peach_core_create(nullptr, &core) == PEACH_OK);
  check(peach_core_extension("closure-v1") == 1);
  check(peach_core_extension("unknown") == 0);
  peach_surface surface;
  peach_device device{};
  device.width = 320; device.height = 240; device.scale = 2;
  const auto created = peach_surface_create(core, &device, &surface);
  if (created != PEACH_OK) std::fprintf(stderr, "surface create status %d\n", created);
  check(created == PEACH_OK);
  peach_txn* txn;
  peach_txn* second;
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  check(peach_txn_begin(core, surface, &second) == PEACH_E_STATE);
  peach_node root, abandoned, child;
  check(peach_txn_create(txn, PEACH_NODE_BOX, &root) == PEACH_OK);
  check(peach_txn_create(txn, PEACH_NODE_BOX, &abandoned) == PEACH_OK);
  check(peach_surface_set_root(core, surface, root) == PEACH_OK);
  check(peach_txn_observe(txn, root, PEACH_CLOSURE_FRAME) == PEACH_OK);
  check(peach_txn_commit(txn) == PEACH_OK);
  peach_rect frame;
  check(peach_node_frame(core, abandoned, &frame) == PEACH_E_STALE_HANDLE);
  check(!peach_core_impl::live(core, -1));
  check(!peach_core_impl::live(core, peach_core_impl::capacity(core)));
  check(!peach_core_impl::live(core, peach_core_impl::slotOf(core, abandoned)));
  check(!peach_core_impl::surfaceOwns(core, -1));
  check(!peach_core_impl::surfaceOwns(core, peach_core_impl::capacity(core)));
  check(peach_core_impl::live(core, peach_core_impl::slotOf(core, root)));
  check(peach_core_impl::surfaceOwns(core, peach_core_impl::slotOf(core, root)));
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  check(peach_txn_create(txn, PEACH_NODE_BOX, &child) == PEACH_OK);
  check(static_cast<uint32_t>(child) == static_cast<uint32_t>(abandoned) && child != abandoned);
  check(peach_txn_insert(txn, root, child, 0) == PEACH_OK);
  check(peach_txn_observe(txn, child, PEACH_CLOSURE_FRAME) == PEACH_OK);
  peach_closure_style_entry entry{PEACH_FIELD_width, 1, {20, 0, 0, 0}};
  check(peach_txn_set_style(txn, child, reinterpret_cast<const uint8_t*>(&entry), sizeof entry) == PEACH_OK);
  check(peach_txn_commit(txn) == PEACH_OK);
  check(peach_node_frame(core, child, &frame) == PEACH_OK && frame.width == 20);
  check(peach_core_frame(core, surface, 0) == PEACH_OK);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  entry.value[0] = 100;
  check(peach_txn_set_style(txn, child, reinterpret_cast<const uint8_t*>(&entry), sizeof entry) == PEACH_OK);
  check(peach_txn_insert(txn, child, root, 0) == PEACH_OK);
  check(peach_txn_commit(txn) == PEACH_E_STATE);
  check(peach_node_frame(core, child, &frame) == PEACH_OK && frame.width == 20);
  peach_txn_abandon(txn);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  entry.field = UINT32_MAX;
  check(peach_txn_set_style(txn, child, reinterpret_cast<const uint8_t*>(&entry), sizeof entry) == PEACH_E_SCHEMA);
  check(peach_txn_set_style(txn, child, reinterpret_cast<const uint8_t*>(&entry), sizeof entry - 1) == PEACH_E_SCHEMA);
  peach_txn_abandon(txn);
  peach_core_destroy(core);
  // touch delivery under a tap: the touch phases the observing root receives
  // as letters, then '+' when the tap ended
  const auto delivered = [&](peach_personality personality, peach_toggle cancels, peach_toggle delays_began,
                             double drag) {
    peach_core* core = nullptr;
    check(peach_core_create(nullptr, &core) == PEACH_OK);
    peach_device device{};
    device.personality = personality;
    device.width = 320; device.height = 240; device.scale = 1;
    peach_surface surface;
    check(peach_surface_create(core, &device, &surface) == PEACH_OK);
    peach_txn* txn;
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    peach_node root, button;
    check(peach_txn_create(txn, PEACH_NODE_BOX, &root) == PEACH_OK);
    check(peach_txn_create(txn, PEACH_NODE_BOX, &button) == PEACH_OK);
    check(peach_surface_set_root(core, surface, root) == PEACH_OK);
    check(peach_txn_insert(txn, root, button, 0) == PEACH_OK);
    const peach_closure_style_entry style[] = {
        {PEACH_FIELD_width, 1, {320, 0, 0, 0}}, {PEACH_FIELD_height, 1, {240, 0, 0, 0}}};
    const peach_closure_style_entry square[] = {
        {PEACH_FIELD_width, 1, {100, 0, 0, 0}}, {PEACH_FIELD_height, 1, {100, 0, 0, 0}}};
    check(peach_txn_set_style(txn, root, reinterpret_cast<const uint8_t*>(style), sizeof style) == PEACH_OK);
    check(peach_txn_set_style(txn, button, reinterpret_cast<const uint8_t*>(square), sizeof square) == PEACH_OK);
    check(peach_txn_observe(txn, root, PEACH_CLOSURE_TOUCH) == PEACH_OK);
    peach_recognizer_desc tap{};
    tap.kind = PEACH_RECOGNIZER_TAP;
    tap.cancels_touches_in_view = cancels;
    tap.delays_touches_began = delays_began;
    tap.tap.set = PEACH_TAP_MAX_DIST;
    tap.tap.max_dist = 10;
    peach_recognizer recognizer;
    check(peach_txn_add_recognizer(txn, button, &tap, &recognizer) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK);
    check(peach_core_frame(core, surface, 0) == PEACH_OK);
    check(peach_input_pointer(core, surface, PEACH_POINTER_DOWN, 1, 50, 50, 10) == PEACH_OK);
    if (drag) check(peach_input_pointer(core, surface, PEACH_POINTER_MOVE, 1, 50 + drag, 50, 20) == PEACH_OK);
    check(peach_input_pointer(core, surface, PEACH_POINTER_UP, 1, 50 + drag, 50, 30) == PEACH_OK);
    check(peach_core_frame(core, surface, 40) == PEACH_OK);
    std::string out;
    peach_event events[32];
    for (size_t count; (count = peach_core_drain_events(core, events, 32));)
      for (size_t index = 0; index < count; ++index) {
        const peach_event& event = events[index];
        if (event.type == PEACH_EVENT_TOUCH) out += "BMECS"[event.data.touch.phase];
        if (event.type == PEACH_EVENT_GESTURE && event.data.gesture.state == PEACH_GESTURE_ENDED &&
            event.data.gesture.recognizer == recognizer)
          out += '+';
      }
    peach_core_destroy(core);
    return out;
  };
  check(delivered(PEACH_PERSONALITY_IOS, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_DEFAULT, 0) == "B+C");
  check(delivered(PEACH_PERSONALITY_ANDROID, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_DEFAULT, 0) == "B+C");
  check(delivered(PEACH_PERSONALITY_IOS, PEACH_TOGGLE_OFF, PEACH_TOGGLE_DEFAULT, 0) == "B+E");
  check(delivered(PEACH_PERSONALITY_IOS, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_ON, 0) == "+");
  check(delivered(PEACH_PERSONALITY_IOS, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_DEFAULT, 40) == "BME");

  device.personality = PEACH_PERSONALITY_IOS;
  check(peach_core_create(nullptr, &core) == PEACH_OK);
  check(peach_surface_create(core, &device, &surface) == PEACH_OK);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  const auto cssNode = [&](peach_node_kind kind, peach_node parent,
      std::initializer_list<std::pair<std::string_view, std::string_view>> declarations) {
    peach_node node;
    check(peach_txn_create(txn, kind, &node) == PEACH_OK);
    if (parent) check(peach_txn_insert(txn, parent, node, PEACH_NODE_NONE) == PEACH_OK);
    std::vector<uint8_t> record;
    const auto word = [&](uint32_t value) {
      const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
      record.insert(record.end(), bytes, bytes + sizeof(value));
    };
    const auto text = [&](std::string_view value) {
      word(value.size());
      record.insert(record.end(), value.begin(), value.end());
    };
    word(1 | 16);  // tag and inline declarations in the css element record
    text("div");
    word(declarations.size());
    for (const auto& [name, value] : declarations) { text(name); word(0); text(value); }
    check(peach_txn_css_element(txn, node, record.data(), record.size()) == PEACH_OK);
    return node;
  };
  root = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE, {{"width", "320px"}, {"height", "240px"}});
  check(peach_surface_set_root(core, surface, root) == PEACH_OK);
  const auto scroll = cssNode(PEACH_NODE_SCROLL, root, {{"width", "320px"}, {"height", "240px"}});
  const auto content = cssNode(PEACH_NODE_BOX, scroll, {{"width", "320px"}, {"height", "480px"}});
  const auto bar = cssNode(PEACH_NODE_BOX, root, {{"position", "absolute"}, {"top", "180px"},
      {"width", "320px"}, {"height", "60px"}, {"z-index", "100"}, {"pointer-events", "none"}});
  const auto tab = cssNode(PEACH_NODE_BOX, bar, {{"width", "120px"}, {"height", "60px"},
      {"pointer-events", "auto"}});
  check(peach_txn_commit(txn) == PEACH_OK);
  check(peach_core_scroll_to(core, scroll, 0, 120, 0) == PEACH_OK);
  check(peach_core_frame(core, surface, 0) == PEACH_OK);
  check(peach_mount_hit_test(core, surface, 40, 200) == tab);
  check(peach_mount_hit_test(core, surface, 200, 200) == content);
  const size_t cssSize = peach_node_computed_style(core, tab, nullptr, 0);
  std::vector<peach_style_entry> style(cssSize / sizeof(peach_style_entry));
  peach_node_computed_style(core, tab, reinterpret_cast<uint8_t*>(style.data()), cssSize);
  bool autoPointer = false;
  for (size_t at = 0; at < style.size(); at += peach_style_store::styleSpan(&style[at], style.size() - at)) {
    if (style[at].field == PEACH_FIELD_pointerEvents)
      autoPointer = style[at].value[0] == PEACH_ENUM_pointerEvents_auto;
  }
  check(autoPointer);
  peach_core_destroy(core);
}

int main(int argc, char** argv) {
  if (argc == 2 && !std::strcmp(argv[1], "--scroll")) return peach_input_surface_replay();
  if (argc == 2 && !std::strcmp(argv[1], "--gestures")) return peach_input_gesture_replay();
  if (argc != 1) return 2;
  contract();
  std::printf("{\"native\":\"passed\"}\n");
}
#endif
