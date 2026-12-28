#include "peach_core_closure.h"
#include "peach_core_closure_fields.h"
#include "peach_core_gesture.h"
#include "../input/surface.h"
#include <array>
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
#include "../core/css.h"
#include "../mount/stream.h"
#include "../peach_core_layers.h"
#include "../peach_core_mount.h"
#include "../../native/core/peach_core_scroll.h"
#include "../../native/composite/layer_tree.h"
#include "../../native/core/style/cascade/document.h"
#include <unordered_set>
#include "../../native/core/style/cascade/rule_set.h"
#include "../../native/core/style/style_entries.h"
#include "../../native/paint/border_image.h"
#include "../../native/paint/gradient_paint.h"
#include "../peach_core_css.h"
#include <algorithm>
#include <bit>
#include <ranges>
#include <string>
#include <string_view>
#if defined(__linux__)
#include <fstream>
#endif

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
  using Styles = std::vector<std::pair<std::string_view, std::string_view>>;
  std::vector<uint8_t> cssRecord;
  const auto cssStyle = [&](peach_node node, const Styles& declarations,
      std::string_view tag = "div", std::string_view placeholder = {}) {
    cssRecord.clear();
    const auto word = [&](uint32_t value) {
      const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
      cssRecord.insert(cssRecord.end(), bytes, bytes + sizeof(value));
    };
    const auto text = [&](std::string_view value) {
      word(value.size());
      cssRecord.insert(cssRecord.end(), value.begin(), value.end());
    };
    // tag, attributes and inline declarations in the css element record
    word(placeholder.empty() ? 1 | 16 : 1 | 8 | 16);
    text(tag);
    if (!placeholder.empty()) { word(1); text("placeholder"); text(placeholder); }
    word(declarations.size());
    for (const auto& [name, value] : declarations) { text(name); word(0); text(value); }
    check(peach_txn_css_element(txn, node, cssRecord.data(), cssRecord.size()) == PEACH_OK);
  };
  const auto cssNode = [&](peach_node_kind kind, peach_node parent, const Styles& declarations,
      std::string_view tag = "div", std::string_view placeholder = {}) {
    peach_node node;
    check(peach_txn_create(txn, kind, &node) == PEACH_OK);
    if (parent) check(peach_txn_insert(txn, parent, node, PEACH_NODE_NONE) == PEACH_OK);
    cssStyle(node, declarations, tag, placeholder);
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

  // the width a box's content gives it: each box's place in its parent and its size, as Chromium, Firefox and
  // WebKit lay the page out. a word is a float 10 px high
  struct Box {
    size_t depth;
    Styles style;
    std::array<double, 4> frame;
    std::vector<std::string_view> words = {};
  };
  check(peach_core_create(nullptr, &core) == PEACH_OK);
  check(peach_surface_create(core, &device, &surface) == PEACH_OK);
  const auto stand = [&](const std::vector<peach_node>& nodes, const std::vector<Box>& boxes,
                         std::source_location location = std::source_location::current()) {
    check(peach_txn_commit(txn) == PEACH_OK);
    check(peach_core_frame(core, surface, 0) == PEACH_OK);
    for (size_t at = 0; at < nodes.size(); ++at) {
      peach_rect laid;
      check(peach_node_frame(core, nodes[at], &laid) == PEACH_OK);
      check(std::array<double, 4>{laid.x, laid.y, laid.width, laid.height} == boxes[at].frame, location);
    }
  };
  const auto lays = [&](const std::vector<Box>& boxes,
                        std::source_location location = std::source_location::current()) {
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    std::vector<peach_node> path, nodes;
    for (const auto& box : boxes) {
      path.resize(box.depth);
      auto style = box.style;
      if (!box.words.empty()) style.push_back({"display", "flow-root"});
      path.push_back(cssNode(PEACH_NODE_BOX, box.depth ? path.back() : PEACH_NODE_NONE, style));
      check(peach_txn_observe(txn, path.back(), PEACH_CLOSURE_FRAME) == PEACH_OK);
      for (const auto word : box.words)
        cssNode(PEACH_NODE_BOX, path.back(), {{"float", "left"}, {"width", word}, {"height", "10px"}});
      nodes.push_back(path.back());
    }
    check(peach_surface_set_root(core, surface, nodes.front()) == PEACH_OK);
    stand(nodes, boxes, location);
    return nodes;
  };
  // a column gives its items a definite width but gets its own height from them
  const auto intrinsic = lays({
      {0, {{"display", "flex"}, {"flex-direction", "column"}, {"width", "200px"}}, {0, 0, 200, 50}},
      {1, {{"width", "max-content"}}, {0, 0, 90, 10}, {"30px", "60px"}},
      {1, {{"width", "min-content"}}, {0, 10, 60, 20}, {"30px", "60px"}},
      {1, {{"width", "fit-content"}}, {0, 30, 90, 10}, {"30px", "60px"}},
      {1, {{"align-self", "flex-start"}, {"min-width", "50%"}, {"box-sizing", "border-box"},
           {"padding-inline", "10%"}, {"flex", "0 0 100%"}}, {0, 40, 100, 10}, {"20px"}}});
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  cssStyle(intrinsic.front(), {{"display", "flex"}, {"flex-direction", "column"}, {"width", "100px"}});
  stand(intrinsic, {{0, {}, {0, 0, 100, 50}}, {1, {}, {0, 0, 90, 10}}, {1, {}, {0, 10, 60, 20}},
                    {1, {}, {0, 30, 90, 10}}, {1, {}, {0, 40, 50, 10}}});
  // a row whose items do not shrink below their min-width
  lays({{0, {{"display", "flex"}, {"width", "100px"}}, {0, 0, 100, 10}},
        {1, {{"display", "flex"}}, {0, 0, 160, 10}},
        {2, {{"min-width", "80px"}, {"height", "10px"}, {"flex-shrink", "0"}}, {0, 0, 80, 10}},
        {2, {{"min-width", "80px"}, {"height", "10px"}, {"flex-shrink", "0"}}, {80, 0, 80, 10}}});
  // a min-width that the content gives
  lays({{0, {{"display", "flex"}, {"width", "60px"}}, {0, 0, 60, 10}},
        {1, {{"min-width", "max-content"}}, {0, 0, 90, 10}, {"30px", "60px"}},
        {1, {{"width", "20px"}, {"height", "10px"}, {"flex-shrink", "0"}}, {90, 0, 20, 10}}});
  // a row that wraps breaks where its items' content stops fitting
  lays({{0, {{"display", "flex"}, {"flex-wrap", "wrap"}, {"width", "100px"}}, {0, 0, 100, 20}},
        {1, {{"flex", "1 1 0"}}, {0, 0, 100, 10}, {"70px"}},
        {1, {{"flex", "1 1 0"}}, {0, 10, 100, 10}, {"70px"}}});
  // and where the base size of its one flexible item does
  lays({{0, {{"display", "flex"}, {"flex-wrap", "wrap"}, {"width", "100px"}}, {0, 0, 100, 20}},
        {1, {{"flex", "1 1 80px"}, {"min-width", "0"}}, {0, 0, 100, 10}, {"10px"}},
        {1, {{"width", "40px"}, {"height", "10px"}, {"flex-shrink", "0"}}, {0, 10, 40, 10}}});
  // an item of a row that wraps takes no height from it
  lays({{0, {{"display", "flex"}, {"flex-wrap", "wrap"}, {"width", "100px"}, {"height", "40px"}}, {0, 0, 100, 40}},
        {1, {{"display", "block"}}, {0, 0, 0, 40}},
        {2, {{"height", "100%"}, {"aspect-ratio", "1"}}, {0, 0, 40, 40}}});
  // a row that wraps is no narrower than its widest item, whatever the others take
  lays({{0, {{"display", "flex"}, {"width", "100px"}}, {0, 0, 100, 20}},
        {1, {{"display", "flex"}, {"flex-wrap", "wrap"}}, {0, 0, 100, 20}},
        {2, {{"width", "40px"}, {"height", "10px"}}, {0, 0, 40, 10}},
        {2, {{"width", "40px"}, {"height", "10px"}}, {40, 0, 40, 10}},
        {2, {{"width", "40px"}, {"height", "10px"}}, {0, 10, 40, 10}}});
  // a row that takes what fits is no wider than the room, what stands beside its text counted
  lays({{0, {{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}, {"width", "100px"}},
         {0, 0, 100, 30}},
        {1, {{"display", "flex"}, {"width", "fit-content"}}, {0, 0, 100, 30}},
        {2, {{"width", "20px"}, {"height", "10px"}, {"flex-shrink", "0"}}, {0, 0, 20, 10}},
        {2, {}, {20, 0, 80, 30}, {"50px", "50px", "50px"}}});
  // a flex box in a block
  lays({{0, {{"display", "block"}, {"position", "relative"}, {"width", "100px"}}, {0, 0, 100, 20}},
        {1, {{"display", "flex"}, {"width", "min-content"}}, {0, 0, 50, 20}},
        {2, {}, {0, 0, 50, 20}, {"50px", "30px"}},
        {1, {{"display", "flex"}, {"position", "absolute"}}, {0, 20, 100, 20}},
        {2, {}, {0, 0, 100, 20}, {"50px", "50px", "50px"}}});
  // and in a grid, whose column takes its least width
  lays({{0, {{"display", "grid"}, {"grid-template-columns", "1fr"}, {"width", "100px"}}, {0, 0, 100, 20}},
        {1, {{"display", "flex"}}, {0, 0, 100, 20}},
        {2, {}, {0, 0, 100, 20}, {"50px", "50px", "50px"}}});
  // a content width on a grid's item
  lays({{0, {{"display", "grid"}, {"grid-template-columns", "min-content 1fr"}, {"width", "100px"}}, {0, 0, 100, 10}},
        {1, {{"min-width", "max-content"}}, {0, 0, 60, 10}, {"30px", "30px"}},
        {1, {{"height", "10px"}}, {60, 0, 40, 10}}});
  // an absolute box is as wide as its containing block lets it be, not its flex container
  lays({{0, {{"display", "block"}, {"position", "relative"}, {"width", "100px"}}, {0, 0, 100, 10}},
        {1, {{"display", "flex"}, {"width", "60px"}}, {0, 0, 60, 10}},
        {2, {{"position", "absolute"}}, {0, 0, 90, 10}, {"50px", "40px"}},
        {2, {{"width", "10px"}, {"height", "10px"}}, {0, 0, 10, 10}}});
  // in a column and where it is centered, no wider than its flex container
  lays({{0, {{"display", "block"}, {"position", "relative"}, {"width", "100px"}}, {0, 0, 100, 0}},
        {1, {{"display", "flex"}, {"flex-direction", "column"}}, {0, 0, 100, 0}},
        {2, {{"position", "absolute"}}, {0, 0, 100, 20}, {"50px", "50px", "50px"}},
        {1, {{"display", "flex"}, {"justify-content", "center"}}, {0, 0, 100, 0}},
        {2, {{"position", "absolute"}}, {0, 0, 100, 20}, {"50px", "50px", "50px"}}});
  // an item takes the room its row gains, also where that is less than its margin
  const auto row = lays({{0, {{"display", "flex"}, {"width", "100px"}}, {0, 0, 100, 20}},
                         {1, {{"margin-right", "10px"}}, {0, 0, 90, 20}, {"50px", "50px"}}});
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  cssStyle(row.front(), {{"display", "flex"}, {"width", "104px"}});
  stand(row, {{0, {}, {0, 0, 104, 20}}, {1, {}, {0, 0, 94, 20}}});
  // a least height that the content gives is that of the width the box has now
  const auto narrowed = lays({{0, {{"display", "flex"}, {"position", "relative"}, {"width", "200px"}}, {0, 0, 200, 0}},
                              {1, {{"position", "absolute"}, {"min-height", "min-content"}, {"width", "60px"}},
                               {0, 0, 60, 20}, {"50px", "50px"}}});
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  cssStyle(narrowed.back(), {{"position", "absolute"}, {"min-height", "min-content"}});
  stand(narrowed, {{0, {}, {0, 0, 200, 0}}, {1, {}, {0, 0, 100, 10}}});
  peach_core_destroy(core);

  // an img must not replace the sized border or mask raster of the same svg
  peach_resource drawing = 0;
  peach_host_services services{};
  services.user = &drawing;
  services.load_resource = [](void* user, peach_resource resource, const char*, size_t) {
    *static_cast<peach_resource*>(user) = resource;
  };
  check(peach_core_create(&services, &core) == PEACH_OK);
  check(peach_surface_create(core, &device, &surface) == PEACH_OK);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  root = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE, {{"width", "320px"}, {"height", "240px"}});
  check(peach_surface_set_root(core, surface, root) == PEACH_OK);
  const auto bordered = cssNode(PEACH_NODE_BOX, root, {{"width", "100px"}, {"height", "100px"},
      {"border", "10px solid black"}, {"border-image", "url(drawing.svg) 10"}});
  const auto masked = cssNode(PEACH_NODE_BOX, root, {{"width", "100px"}, {"height", "100px"},
      {"mask-image", "url(drawing.svg)"}});
  check(peach_txn_commit(txn) == PEACH_OK);
  const std::string_view svg =
      R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20"><rect width="20" height="20"/></svg>)";
  check(drawing && peach_core_resource_ready(core, drawing, reinterpret_cast<const uint8_t*>(svg.data()),
      svg.size()) == PEACH_OK);
  const auto border = peach_paint::cssBorderImagePosition(peach_core_impl::slotOf(core, bordered));
  check(border != peach_paint::cssBorderImages.end() && border->slot == peach_core_impl::slotOf(core, bordered));
  const double widths[] = {10, 10, 10, 10};
  peach_paint::resolveBorderImage(*border, 100, 100, widths, device.scale);
  const auto raster = border->image;
  check(raster && raster->width() == 20 * device.scale);
  const auto& mask = peach_style_store::gradientMaskPainter(peach_core_impl::slotOf(core, masked));
  check(mask && mask->images.size() == 1);
  const auto cut = mask->images[0];
  check(cut && cut->width() == 20);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  const auto picture = cssNode(PEACH_NODE_IMAGE, root, {{"width", "100px"}, {"height", "100px"}});
  check(peach_txn_set_image(txn, picture, drawing) == PEACH_OK);
  check(peach_txn_commit(txn) == PEACH_OK);
  peach_core_impl::settleLayout(core);
  check(border->image == raster && mask->images[0] == cut);
  peach_core_destroy(core);

  // a field the platform draws takes the page's ::selection and ::placeholder, and nothing without a rule
  check(peach_core_create(nullptr, &core) == PEACH_OK);
  check(peach_surface_create(core, &device, &surface) == PEACH_OK);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  root = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE, {{"width", "320px"}, {"height", "240px"}});
  check(peach_surface_set_root(core, surface, root) == PEACH_OK);
  const auto field = cssNode(PEACH_NODE_LEAF, root, {{"width", "320px"}, {"height", "40px"}}, "textarea", "Name");
  // an input is a box whose placeholder the core draws, except where the platform draws the field
  const auto input = cssNode(PEACH_NODE_BOX, root, {{"width", "320px"}, {"height", "40px"}}, "input", "Name");
  check(peach_txn_commit(txn) == PEACH_OK);
  double now = 0;
  const auto framed = [&] { return peach_mount_frame(core, surface, now += 16) == PEACH_OK; };
  const auto selected = [&] {
    const peach_core_impl::SurfaceScope scope(core, field);
    return peach_core_impl::cssStyleFieldSelection(core, peach_core_impl::slotOf(core, field));
  };
  const auto placeholder = [&](peach_node node) {
    const peach_core_impl::SurfaceScope scope(core, node);
    return peach_core_impl::cssStyleFieldPlaceholder(core, peach_core_impl::slotOf(core, node));
  };
  const auto pseudoRevision = [&] {
    const peach_core_impl::SurfaceScope scope(core, field);
    return peach_core_impl::cssStylePseudoRevision(core);
  };
  const auto ruled = [&] {
    const peach_core_impl::SurfaceScope scope(core, field);
    return peach_core_impl::cssStyleHasPlaceholderRules(core);
  };
  // the fields to read again, nothing where each is
  const auto restyled = [&] {
    const peach_core_impl::SurfaceScope scope(core, field);
    return peach_core_impl::cssStyleTakeRestyledPlaceholders(core);
  };
  const auto written = [&](peach_node node, std::string_view name, std::string_view value) {
    std::string record;
    const auto word = [&](uint32_t value) { record.append(reinterpret_cast<const char*>(&value), sizeof value); };
    const auto text = [&](std::string_view value) { word(value.size()); record += value; };
    word(16);  // inline declarations alone in the css element record
    word(1);
    text(name); word(0); text(value);
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    check(peach_txn_css_element(txn, node, reinterpret_cast<const uint8_t*>(record.data()), record.size()) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK && framed());
  };
  // the compiled sheet of `<pseudo> { <property>: <value> }`, a rule of any element, for each entry; the value is words
  // and lengths in px, and `--<name>` is var()'s
  // `unmatched` is a rule of the tag a slider's part comes with, as a core without the parts reads it
  // `state` is what the element has to be in, as `:active`
  struct PseudoRule {
    peach::css::GeneratedPseudo pseudo;
    std::string_view property, value;
    bool unmatched = false;
    uint32_t state = 0;
  };
  const auto sheet = [&](peach_css_sheet_op op, uint32_t id, const std::vector<PseudoRule>& rules) {
    using Words = std::vector<uint32_t>;
    Words atoms, tokens, declarations, blocks, code, selectors, order;
    uint32_t atomCount = 0;
    const auto atom = [&](std::string_view value) {
      atoms.push_back(value.size());
      const size_t at = atoms.size();
      atoms.resize(at + (value.size() + 3) / 4);
      std::memcpy(atoms.data() + at, value.data(), value.size());
      return ++atomCount;
    };
    uint32_t index = 0;
    for (const auto& rule : rules) {
      const auto name = atom(rule.property);
      const uint32_t first = tokens.size() / 5;
      const auto token = [&](peach::css::TokenKind kind, uint32_t text, double number = 0) {
        const auto bits = std::bit_cast<uint64_t>(number);
        tokens.insert(tokens.end(), {uint32_t(kind), text, uint32_t(bits), uint32_t(bits >> 32), 0});
      };
      const bool variable = rule.value.starts_with("--");
      if (variable) token(peach::css::TokenKind::Function, atom("var"));
      for (const auto part : std::views::split(rule.value, ' ')) {
        const std::string_view word(part.begin(), part.end());
        if (word.ends_with("px")) token(peach::css::TokenKind::Dimension, atom("px"), std::atof(word.data()));
        else token(peach::css::TokenKind::Ident, atom(word));
      }
      if (variable) token(peach::css::TokenKind::CloseRound, 0);
      declarations.insert(declarations.end(), {variable ? uint32_t(peach::css::Substitution) : 0u, name, first,
          uint32_t(tokens.size() / 5) - first});
      blocks.insert(blocks.end(), {index, 1});
      const bool part = peach::css::isSliderPart(rule.pseudo);
      const size_t selector = selectors.size();
      selectors.resize(selector + 16);
      selectors[selector] = code.size() / 5;
      selectors[selector + 6] = 1;
      code.insert(code.end(), {uint32_t(peach::css::SelectorOp::PseudoElement),
          uint32_t(part ? peach::css::GeneratedPseudo::Before : rule.pseudo), part ? uint32_t(rule.pseudo) : 0u, 0, 0});
      if (part || rule.unmatched)
        code.insert(code.end(), {uint32_t(peach::css::SelectorOp::Tag), atom("-webkit-slider"), 0, 0, 0});
      if (rule.state) {
        code.insert(code.end(), {uint32_t(peach::css::SelectorOp::State), rule.state, 0, 0, 0});
        selectors[selector + 2] = uint32_t(peach::css::SelectorOp::State);
        selectors[selector + 3] = rule.state;
        selectors[selector + 5] = 1;
      }
      selectors[selector + 1] = code.size() / 5 - selectors[selector];
      order.insert(order.end(), {index, index, 0, 0, 0, index, 0});
      ++index;
    }
    const std::pair<uint32_t, const Words&> sections[] = {{1, atoms}, {2, tokens}, {3, declarations},
        {4, blocks}, {5, code}, {6, selectors}, {9, order}};
    Words words{0x53534350, 1, 0, uint32_t(std::size(sections))};
    uint32_t offset = (words.size() + std::size(sections) * 3) * 4;
    for (const auto& [kind, content] : sections) {
      words.insert(words.end(), {kind, offset, uint32_t(content.size() * 4)});
      offset += content.size() * 4;
    }
    for (const auto& [kind, content] : sections) words.insert(words.end(), content.begin(), content.end());
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    const bool removes = op == PEACH_CSS_SHEET_REMOVE;
    check(peach_txn_css_sheet(txn, op, id, 0, removes ? nullptr : reinterpret_cast<const uint8_t*>(words.data()),
        removes ? 0 : words.size() * 4) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK && framed());
  };
  const std::array red{1.0f, 0.0f, 0.0f, 1.0f}, clear{0.0f, 0.0f, 0.0f, 0.0f};
  peach_css_text_style textStyle;
  check(framed());
  check(!selected().color && !selected().background && !ruled());
  check(peach_node_css_text_style(core, field, &textStyle) && !textStyle.has_placeholder);
  check(!placeholder(field) && !placeholder(input));
  auto generation = peach_css_generation(core);
  using peach::css::GeneratedPseudo;
  sheet(PEACH_CSS_SHEET_ADD, 1, {{GeneratedPseudo::Selection, "background-color", "red"}});
  check(peach_css_generation(core) != generation);
  check(selected().background == red && !selected().color && !ruled());
  sheet(PEACH_CSS_SHEET_ADD, 2, {{GeneratedPseudo::Selection, "color", "red"},
      {GeneratedPseudo::Placeholder, "color", "red"}});
  check(selected().background == red && selected().color == red && ruled());
  check(peach_node_css_text_style(core, field, &textStyle) && textStyle.has_placeholder &&
      textStyle.placeholder[0] == 1 && textStyle.placeholder[1] == 0);
  const peach::css::Color ink{1, 0, 0, 1};
  check(placeholder(field) == ink && placeholder(input) == ink);
  const std::vector<int> none, itself{peach_core_impl::slotOf(core, field)}, other{peach_core_impl::slotOf(core, input)};
  {
    const peach_core_impl::SurfaceScope scope(core, field);
    check(peach_core_impl::cssStyleWatchPlaceholder(core, itself[0]) &&
        peach_core_impl::cssStyleWatchPlaceholder(core, other[0]));
  }
  // the new sheet reaches each field, a restyle its own alone
  check(!restyled() && restyled() == none);
  written(root, "height", "200px");
  check(restyled() == none);
  written(field, "height", "50px");
  check(restyled() == itself);
  written(input, "height", "50px");
  check(restyled() == other);
  // a restyle that leaves the element's own style as it was is told of too
  const auto revision = pseudoRevision();
  check(framed() && pseudoRevision() == revision);
  check(peach_css_state(core, surface, field, 0, peach::css::PlaceholderShown) == PEACH_OK && framed());
  check(pseudoRevision() != revision);
  check(restyled() == itself && placeholder(field) == ink);
  check(peach_css_state(core, surface, field, peach::css::PlaceholderShown, 0) == PEACH_OK && framed());
  check(restyled() == itself);
  // a variable reaches the fields only where the rule reads one
  written(root, "--tone", "gold");
  check(restyled() == none);
  sheet(PEACH_CSS_SHEET_REPLACE, 2, {{GeneratedPseudo::Placeholder, "color", "--tone"}});
  check(!restyled());
  check(peach_node_css_text_style(core, field, &textStyle) && textStyle.has_placeholder && textStyle.placeholder[1] > 0.8);
  check(placeholder(input) && (*placeholder(input))[1] > 0.8);
  written(field, "height", "40px");
  check(restyled() == itself && placeholder(field));
  written(root, "--tone", "red");
  const auto tinted = restyled();
  check(tinted && std::ranges::is_permutation(*tinted, std::array{itself[0], other[0]}));
  check(peach_node_css_text_style(core, field, &textStyle) && textStyle.has_placeholder && textStyle.placeholder[1] == 0);
  sheet(PEACH_CSS_SHEET_REPLACE, 1, {{GeneratedPseudo::Selection, "background-color", "transparent"}});
  check(selected().background == clear);
  generation = peach_css_generation(core);
  sheet(PEACH_CSS_SHEET_REMOVE, 1, {});
  sheet(PEACH_CSS_SHEET_REMOVE, 2, {});
  check(peach_css_generation(core) != generation);
  check(!selected().color && !selected().background && !ruled());

  // a range input draws the page's track and thumb, and tells its control to hide the platform's thumb
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  const auto range = cssNode(PEACH_NODE_BOX, root, {{"position", "absolute"}, {"top", "100px"}, {"left", "10px"},
      {"width", "100px"}, {"height", "20px"}}, "input");
  {
    std::string record;
    const auto word = [&](uint32_t value) { record.append(reinterpret_cast<const char*>(&value), sizeof value); };
    const auto text = [&](std::string_view value) { word(value.size()); record += value; };
    word(8);  // attributes alone in the css element record
    word(2);
    text("type"); text("range");
    text("value"); text("25");
    check(peach_txn_css_element(txn, range, reinterpret_cast<const uint8_t*>(record.data()), record.size()) == PEACH_OK);
  }
  check(peach_txn_commit(txn) == PEACH_OK && framed());
  const auto ownThumb = [&] {
    std::vector<peach_style_entry> style(peach_node_computed_style(core, range, nullptr, 0) / sizeof(peach_style_entry));
    peach_node_computed_style(core, range, reinterpret_cast<uint8_t*>(style.data()), style.size() * sizeof(peach_style_entry));
    for (size_t at = 0; at < style.size(); at += peach_style_store::styleSpan(&style[at], style.size() - at))
      if (style[at].field == PEACH_FIELD_appearance) return style[at].value[1] == PEACH_ENUM_appearance_none;
    return false;
  };
  // the control is told to read its style again
  const auto told = [&] {
    bool found = false;
    peach_event events[32];
    for (size_t count; (count = peach_core_drain_events(core, events, 32));)
      for (size_t index = 0; index < count; ++index)
        found |= events[index].type == PEACH_EVENT_CONTROL_STYLE && events[index].node == range;
    return found;
  };
  const auto childOf = [&](int slot) { return slot < 0 ? -1 : core->table->integers(slot)[peach_scene::kFirstChild]; };
  using Rect = std::array<double, 4>;
  const auto boxOf = [&](int slot) {
    const auto* values = core->table->doubles(slot);
    return Rect{values[peach_scene::kX], values[peach_scene::kY], values[peach_scene::kWidth], values[peach_scene::kHeight]};
  };
  const auto trackSlot = [&] { return childOf(peach_core_impl::slotOf(core, range)); };
  const auto trackBox = [&] { return boxOf(trackSlot()); };
  // behind the text every generated box has
  const auto thumbBox = [&] { return boxOf(core->table->integers(childOf(trackSlot()))[peach_scene::kNextSibling]); };
  const auto position = [&](double value) {
    peach_slider_thumb thumb;
    check(peach_core_slider_position(core, range, value, &thumb) == PEACH_OK && framed());
    return thumb;
  };
  const auto parts = [&](peach_css_sheet_op op, const Styles& thumb, const Styles& track = {}) {
    std::vector<PseudoRule> rules;
    for (const auto& [property, value] : thumb) rules.push_back({GeneratedPseudo::SliderThumb, property, value});
    for (const auto& [property, value] : track) rules.push_back({GeneratedPseudo::SliderTrack, property, value});
    sheet(op, 1, rules);
  };
  told();
  check(trackSlot() < 0 && !ownThumb() && !position(0.25).width);
  parts(PEACH_CSS_SHEET_ADD, {{"appearance", "none"}, {"width", "20px"}, {"height", "30px"}}, {{"height", "8px"}});
  // an input that keeps its own appearance shows neither
  check(!ownThumb() && !trackBox()[2]);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  cssStyle(range, {{"position", "absolute"}, {"top", "100px"}, {"left", "10px"}, {"width", "100px"},
      {"height", "20px"}, {"appearance", "none"}}, "input");
  check(peach_txn_commit(txn) == PEACH_OK && framed());
  check(told() && ownThumb());
  // the track is centered in the input, and the thumb starts at its top, a quarter of the way
  check((trackBox() == Rect{0, 6, 100, 8}) && (thumbBox() == Rect{20, 0, 20, 30}));
  // the control moves it, and learns its width
  const auto end = position(1);
  check(end.width == 20 && !end.right_to_left && (thumbBox() == Rect{80, 0, 20, 30}));
  position(0.5);
  check((thumbBox() == Rect{40, 0, 20, 30}));
  written(root, "direction", "rtl");
  check(position(0.25).right_to_left && (thumbBox() == Rect{60, 0, 20, 30}));
  written(root, "direction", "ltr");
  // a ::before takes no place beside them
  sheet(PEACH_CSS_SHEET_ADD, 2, {{GeneratedPseudo::Before, "content", "none"}});
  check((trackBox() == Rect{0, 6, 100, 8}) && core->table->integers(trackSlot())[peach_scene::kNextSibling] < 0);
  sheet(PEACH_CSS_SHEET_REMOVE, 2, {});
  check(!told());
  // a thumb that keeps its appearance is the platform's
  parts(PEACH_CSS_SHEET_REPLACE, {{"width", "20px"}}, {{"height", "8px"}});
  check(told() && !ownThumb() && trackBox()[3] == 8);
  parts(PEACH_CSS_SHEET_REPLACE, {{"appearance", "--thumb"}});
  check(!told() && !ownThumb());
  written(root, "--thumb", "none");
  check(told() && ownThumb());
  // a part follows its input's states
  sheet(PEACH_CSS_SHEET_REPLACE, 1, {{GeneratedPseudo::SliderThumb, "appearance", "none"},
      {GeneratedPseudo::SliderThumb, "width", "20px"},
      {GeneratedPseudo::SliderThumb, "width", "30px", false, peach::css::Hover},
      {GeneratedPseudo::SliderThumb, "width", "40px", false, peach::css::Active}});
  check(thumbBox()[2] == 20);
  const auto pointed = [&](int slot, bool active) {
    {
      const peach_core_impl::SurfaceScope scope(core, range);
      peach_core_impl::cssStylePointer(core, slot, active);
      peach_core_impl::cssStyleRefresh(core);
    }
    check(framed());
    return thumbBox()[2];
  };
  check(pointed(peach_core_impl::slotOf(core, range), false) == 30);
  check(pointed(peach_core_impl::slotOf(core, range), true) == 40);
  check(pointed(-1, true) == 30 && pointed(-1, false) == 20);
  // a ::before that waited for the parts to go takes their place
  sheet(PEACH_CSS_SHEET_ADD, 2, {{GeneratedPseudo::Before, "content", "none"}});
  sheet(PEACH_CSS_SHEET_REMOVE, 1, {});
  check(told() && !ownThumb());
  check(trackSlot() >= 0 && core->table->integers(childOf(trackSlot()))[peach_scene::kNextSibling] < 0);
  sheet(PEACH_CSS_SHEET_REMOVE, 2, {});
  check(trackSlot() < 0);
  sheet(PEACH_CSS_SHEET_ADD, 1, {{GeneratedPseudo::Before, "content", "none", true}});
  check(trackSlot() < 0);
  sheet(PEACH_CSS_SHEET_REPLACE, 1, {{GeneratedPseudo::Before, "content", "none"}});
  check(trackSlot() >= 0);
  // and gives it up to parts that come later
  sheet(PEACH_CSS_SHEET_ADD, 2, {{GeneratedPseudo::SliderTrack, "height", "8px"}});
  check(trackBox()[3] == 8 && core->table->integers(trackSlot())[peach_scene::kNextSibling] < 0);
  // or takes it back behind a marker
  written(range, "display", "list-item");
  sheet(PEACH_CSS_SHEET_REMOVE, 2, {});
  const int behindMarker = core->table->integers(trackSlot())[peach_scene::kNextSibling];
  check(behindMarker >= 0 && core->table->integers(childOf(behindMarker))[peach_scene::kNextSibling] < 0 &&
      core->table->integers(behindMarker)[peach_scene::kNextSibling] < 0);
  peach_core_destroy(core);

  // the linux host supplies the surface fonts before its first text frame
  const auto textHost = [&](peach_core* host) {
#if defined(__linux__)
    static const auto font = [] {
      std::ifstream file("packages/peach-conformance/src/assets/fonts/Figtree-Regular.ttf", std::ios::binary);
      return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
    }();
    check(peach_closure_font(host, 0, font.data(), font.size()) == PEACH_OK);
#endif
  };

  // css overflow-wrap and word-break on inline text (core text on apple, skparagraph elsewhere)
  {
    peach_core* wrapCore = nullptr;
    check(peach_core_create(nullptr, &wrapCore) == PEACH_OK);
    peach_surface wrapSurface;
    peach_device wrapDevice{};
    wrapDevice.personality = PEACH_PERSONALITY_IOS;
    wrapDevice.width = 320; wrapDevice.height = 480; wrapDevice.scale = 2;
    check(peach_surface_create(wrapCore, &wrapDevice, &wrapSurface) == PEACH_OK);
    textHost(wrapCore);
    const auto textNode = [&](peach_node parent, std::string_view value) {
      const auto leaf = cssNode(PEACH_NODE_TEXT, parent, {}, "#text");
      check(peach_txn_set_text(txn, leaf, value.data(), value.size()) == PEACH_OK);
    };
    const auto measureInline = [&](const Styles& containerStyle, const Styles& boxStyle, auto contents) {
      check(peach_txn_begin(wrapCore, wrapSurface, &txn) == PEACH_OK);
      const auto wrapRoot = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE, containerStyle);
      check(peach_surface_set_root(wrapCore, wrapSurface, wrapRoot) == PEACH_OK);
      const auto box = cssNode(PEACH_NODE_BOX, wrapRoot, boxStyle);
      contents(box);
      check(peach_txn_observe(txn, box, PEACH_CLOSURE_FRAME) == PEACH_OK);
      check(peach_txn_commit(txn) == PEACH_OK);
      check(peach_core_frame(wrapCore, wrapSurface, 0) == PEACH_OK);
      peach_rect rect{};
      check(peach_node_frame(wrapCore, box, &rect) == PEACH_OK);
      return rect;
    };
    const auto measureText = [&](const Styles& containerStyle, const Styles& boxStyle, std::string_view value) {
      return measureInline(containerStyle, boxStyle, [&](peach_node box) { textNode(box, value); });
    };
    const std::string_view invite =
        "team-machine://join#http%3A%2F%2F127.0.0.1%3A17993%2Fpair%2F0123456789abcdef0123456789abcdef";
    const Styles flexCol = {{"display", "flex"}, {"flex-direction", "column"}, {"width", "240px"}};
    const auto anywhere = measureText(flexCol, {{"display", "block"}, {"font-size", "14px"}, {"line-height", "20px"},
        {"padding", "9px 12px"}, {"overflow-wrap", "anywhere"}}, invite);
    const auto breakWord = measureText(flexCol, {{"display", "block"}, {"font-size", "14px"}, {"line-height", "20px"},
        {"padding", "9px 12px"}, {"overflow-wrap", "break-word"}}, invite);
    const auto normal = measureText(flexCol, {{"display", "block"}, {"font-size", "14px"}, {"line-height", "20px"},
        {"padding", "9px 12px"}, {"overflow-wrap", "normal"}}, invite);
    check(anywhere.width == 240 && anywhere.height >= 78);
    check(breakWord.width == 240 && breakWord.height >= 78);
    check(normal.height < anywhere.height);
    // overflow-wrap: anywhere lowers min-content width to a single cluster; break-word keeps the word width
    const Styles wide = {{"display", "block"}, {"width", "400px"}};
    const auto minAnywhere = measureText(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}, {"overflow-wrap", "anywhere"}}, invite);
    const auto minBreakWord = measureText(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}, {"overflow-wrap", "break-word"}}, invite);
    const auto minBreakWordIndent = measureText(wide, {{"width", "min-content"}, {"text-indent", "4px"},
        {"font-size", "14px"}, {"line-height", "20px"}, {"overflow-wrap", "break-word"}}, "00000000");
    const auto minAnywhereIndent = measureText(wide, {{"width", "min-content"}, {"text-indent", "4px"},
        {"font-size", "14px"}, {"line-height", "20px"}, {"overflow-wrap", "anywhere"}}, "00000000");
    check(minAnywhere.width > 0 && minAnywhere.width < 40);
    check(minBreakWord.width > 200);
    check(minBreakWordIndent.width > minAnywhereIndent.width * 2);
    // pure-ascii simple path: single long token wraps, ordinary words stay single-line
    const std::string_view token = "abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz";
    const auto asciiWrapped = measureText({{"display", "block"}, {"width", "100px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"overflow-wrap", "anywhere"}}, token);
    const auto asciiNormal = measureText({{"display", "block"}, {"width", "100px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"overflow-wrap", "normal"}}, token);
    const auto asciiShort = measureText({{"display", "block"}, {"width", "200px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"overflow-wrap", "anywhere"}}, "hello world");
    const auto asciiMin = measureText(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}, {"overflow-wrap", "anywhere"}}, token);
    check(asciiWrapped.height >= 60 && asciiNormal.height == 20 && asciiShort.height == 20);
    check(asciiMin.width > 0 && asciiMin.width < 40);
    // word-break: break-all breaks inside words without deferring, keep-all keeps cjk unbroken
    const auto breakAll = measureText({{"display", "block"}, {"width", "100px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"word-break", "break-all"}}, "hi abcdefghijklmnop");
    const auto breakAllMin = measureText(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}, {"word-break", "break-all"}}, "XXXXXXXX");
    const auto breakAllDeferred = measureText({{"display", "block"}, {"width", "100px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"overflow-wrap", "anywhere"}}, "hi abcdefghijklmnop");
    check(breakAll.height == 40 && breakAllDeferred.height == 60);
    check(breakAllMin.width > 0 && breakAllMin.width < 25);
    // mixed nowrap + anywhere min-content keeps nowrap interior spaces unbroken
    const auto mixedMin = measureInline(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}}, [&](peach_node box) {
      const auto left = cssNode(PEACH_NODE_BOX, box, {{"display", "inline"}, {"white-space", "nowrap"}}, "span");
      const auto right = cssNode(PEACH_NODE_BOX, box, {{"display", "inline"}, {"overflow-wrap", "anywhere"}}, "span");
      textNode(left, "AAAA BBBB");
      textNode(right, "xy");
    });
    const auto singleWord = measureText(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}}, "AAAA");
    check(mixedMin.width > singleWord.width * 1.8);
    const auto cjkNormal = measureText(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}}, "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88");
    const auto cjkKeepAll = measureText(wide, {{"width", "min-content"}, {"font-size", "14px"},
        {"line-height", "20px"}, {"word-break", "keep-all"}},
        "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88");
    check(cjkNormal.width > 0 && cjkKeepAll.width > cjkNormal.width * 3);
    // tiny width never loops and keeps multi-codepoint emoji clusters intact
    const auto tiny = measureText({{"display", "block"}, {"width", "1px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"overflow-wrap", "anywhere"}},
        "\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7\xe2\x80\x8d\xf0\x9f\x91\xa6"
        "\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7\xe2\x80\x8d\xf0\x9f\x91\xa6");
    check(tiny.height == 40);
    // pre-wrap + word-break: break-all keeps hard line breaks attached to the preceding line
    const auto preBreakAll = measureText({{"display", "block"}, {"width", "1px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"white-space", "pre-wrap"},
         {"word-break", "break-all"}}, "A\nB");
    check(preBreakAll.height == 40);
    // white-space: nowrap suppresses overflow-wrap and word-break
    const auto noWrap = measureText({{"display", "block"}, {"width", "100px"}},
        {{"font-size", "14px"}, {"line-height", "20px"}, {"white-space", "nowrap"},
         {"overflow-wrap", "anywhere"}, {"word-break", "break-all"}}, token);
    check(noWrap.height == 20);
    peach_core_destroy(wrapCore);
  }

  std::unordered_set<peach_node> visited;
  const auto readViews = [&](peach_core* host, peach_surface surface) {
    visited.clear();
    const auto noopPeers = [](void*, const peach_layer_peer*, size_t) {};
    check(peach_layers_read(host, surface, nullptr, nullptr, noopPeers) == PEACH_OK);
    struct WalkState { peach_core* core; std::unordered_set<peach_node>* visited; } walkState{host, &visited};
    const auto visitNode = [](void* user, const peach_mount_node* node) {
      static_cast<WalkState*>(user)->visited->insert(node->node);
    };
    const auto skipNode = [](void* user, int slot, const peach_damage::Damage& sight) {
      auto* c = static_cast<WalkState*>(user)->core;
      return peach_core_impl::layersNodeFar(c, slot) || !peach_core_impl::layersInSight(c, slot, sight);
    };
    check(peach_core_impl::readMount(host, surface, visitNode, &walkState, false, false, nullptr, skipNode) == PEACH_OK);
  };

  // a fixed bar escapes its scroller. an absolute label can paint above it but stays clipped.
  {
    peach_core* cullCore = nullptr;
    check(peach_core_create(nullptr, &cullCore) == PEACH_OK);
    peach_surface cullSurface;
    peach_device cullDevice{};
    cullDevice.personality = PEACH_PERSONALITY_ANDROID;
    cullDevice.width = 360; cullDevice.height = 640; cullDevice.scale = 2;
    check(peach_surface_create(cullCore, &cullDevice, &cullSurface) == PEACH_OK);
    textHost(cullCore);
    check(peach_txn_begin(cullCore, cullSurface, &txn) == PEACH_OK);
    const Styles card = {{"display", "block"}, {"height", "48px"}, {"position", "relative"}};
    const Styles zero = {{"display", "block"}, {"height", "0px"}};
    const auto root = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE,
        {{"display", "block"}, {"width", "360px"}, {"height", "640px"}});
    check(peach_surface_set_root(cullCore, cullSurface, root) == PEACH_OK);
    check(peach_scroll_host(cullCore, cullSurface, PEACH_SCROLL_HOST_PLATFORM) == PEACH_OK);
    const Styles mainStyle = {{"display", "block"}, {"width", "360px"}, {"height", "400px"},
        {"overflow-y", "auto"}, {"padding", "48px 24px"}};
    const auto main = cssNode(PEACH_NODE_BOX, root, mainStyle, "main");
    const auto teal = cssNode(PEACH_NODE_BOX, main, card);
    const auto contentsDiv = cssNode(PEACH_NODE_BOX, main, {{"display", "contents"}});
    const auto purple = cssNode(PEACH_NODE_BOX, contentsDiv, card);
    const auto zeroDiv = cssNode(PEACH_NODE_BOX, main, zero);
    const auto zeroCard = cssNode(PEACH_NODE_BOX, zeroDiv, card);
    const Styles row = {{"display", "block"}, {"height", "40px"}};
    const Styles label = {{"display", "block"}, {"position", "absolute"}, {"width", "1px"}, {"height", "1px"}};
    const auto nearRow = cssNode(PEACH_NODE_BOX, main, row);
    const auto nearLabel = cssNode(PEACH_NODE_BOX, nearRow, label, "span");
    // a label painted in a box that is itself painted past two scrollers
    const auto nested = cssNode(PEACH_NODE_BOX, main, {{"display", "block"}, {"height", "100px"}, {"overflow-y", "auto"}});
    cssNode(PEACH_NODE_BOX, nested, {{"display", "block"}, {"height", "600px"}});
    const auto carrier = cssNode(PEACH_NODE_BOX, nested, {{"display", "block"}, {"position", "absolute"},
        {"opacity", "0.9"}, {"width", "40px"}, {"height", "20px"}});
    const auto carriedLabel = cssNode(PEACH_NODE_BOX,
        cssNode(PEACH_NODE_BOX, carrier, {{"display", "block"}}), label, "span");
    cssNode(PEACH_NODE_BOX, nested, {{"display", "block"}, {"height", "200px"}});
    cssNode(PEACH_NODE_BOX, main, {{"display", "block"}, {"height", "3000px"}}, "p");
    const auto footer = cssNode(PEACH_NODE_BOX, main, {{"display", "block"}, {"height", "40px"}}, "footer");
    const auto farInner = cssNode(PEACH_NODE_BOX, footer, {{"display", "block"}, {"height", "20px"}});
    const auto fixedBar = cssNode(PEACH_NODE_BOX, footer, {{"display", "block"}, {"position", "fixed"},
        {"bottom", "24px"}, {"left", "24px"}, {"right", "24px"}, {"height", "48px"}});
    const auto farWrap = cssNode(PEACH_NODE_BOX, main, zero);
    const auto farCard = cssNode(PEACH_NODE_BOX, farWrap, card);
    const auto farRow = cssNode(PEACH_NODE_BOX, main, row);
    const auto farLabel = cssNode(PEACH_NODE_BOX, farRow, label, "span");
    const auto fixedText = cssNode(PEACH_NODE_TEXT, fixedBar, {}, "#text");
    check(peach_txn_set_text(txn, fixedText, "Fixed bar", 9) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK);
    check(peach_core_frame(cullCore, cullSurface, 0) == PEACH_OK);
    const auto walk = [&] { readViews(cullCore, cullSurface); };
    walk();
    check(visited.contains(teal));
    check(visited.contains(purple));
    check(visited.contains(zeroCard));
    check(visited.contains(fixedBar));
    check(visited.contains(fixedText));
    check(!visited.contains(farInner));
    check(!visited.contains(farWrap));
    check(!visited.contains(farCard));
    check(visited.contains(nearRow) && visited.contains(nearLabel));
    check(!visited.contains(farRow));
    {
      const peach_core_impl::SurfaceScope scope(cullCore, cullSurface);
      check(!peach_core_impl::layersOutOfSight(cullCore, peach_core_impl::slotOf(cullCore, purple)));
      check(!peach_core_impl::layersOutOfSight(cullCore, peach_core_impl::slotOf(cullCore, fixedBar)));
      check(!peach_core_impl::layersOutOfSight(cullCore, peach_core_impl::slotOf(cullCore, fixedText)));
      check(peach_core_impl::layersOutOfSight(cullCore, peach_core_impl::slotOf(cullCore, farCard)));
    }
    const auto scrollTo = [&](peach_node scroller, double y, double time) {
      check(peach_scroll_report(cullCore, cullSurface, scroller, PEACH_SCROLL_MOVED, 0, y, 0, 0, time,
          PEACH_SCROLL_USER) == PEACH_OK);
      walk();
    };
    check(!visited.contains(carrier) && !visited.contains(carriedLabel));
    scrollTo(nested, 600, 1);
    check(visited.contains(carrier) && visited.contains(carriedLabel));
    scrollTo(nested, 0, 2);
    check(!visited.contains(carrier) && !visited.contains(carriedLabel));
    double frameTime = 3;
    for (const bool positioned : {true, false}) {
      check(peach_txn_begin(cullCore, cullSurface, &txn) == PEACH_OK);
      Styles style = mainStyle;
      if (positioned) style.emplace_back("position", "relative");
      cssStyle(main, style, "main");
      check(peach_txn_commit(txn) == PEACH_OK);
      check(peach_core_frame(cullCore, cullSurface, frameTime++) == PEACH_OK);
      walk();
      check(visited.contains(nearRow) && visited.contains(nearLabel) && visited.contains(purple));
      check(!visited.contains(farRow) && !visited.contains(farInner));
    }
    // the labelled rows trade places without dropping the fixed bar
    scrollTo(main, 3000, 5);
    check(visited.contains(farRow) && visited.contains(farLabel) && visited.contains(farInner));
    check(!visited.contains(nearRow) && visited.contains(fixedBar));
    scrollTo(main, 0, 6);
    check(visited.contains(fixedBar) && visited.contains(nearRow) && visited.contains(nearLabel));
    check(!visited.contains(farInner) && !visited.contains(farRow));
    // a row that moves is judged where it comes to
    check(peach_txn_begin(cullCore, cullSurface, &txn) == PEACH_OK);
    check(peach_txn_insert(txn, main, farRow, teal) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK);
    check(peach_core_frame(cullCore, cullSurface, 7) == PEACH_OK);
    walk();
    check(visited.contains(farRow) && visited.contains(farLabel) && !visited.contains(farInner));
    // removing the fixed bar lets the far footer return to culled state
    check(peach_txn_begin(cullCore, cullSurface, &txn) == PEACH_OK);
    check(peach_txn_remove(txn, fixedBar) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK);
    check(peach_core_frame(cullCore, cullSurface, 16) == PEACH_OK);
    walk();
    check(!visited.contains(footer));
    check(visited.contains(purple));
    peach_core_destroy(cullCore);
  }

  // mounted rows must include the focus and both tab neighbors of each kind
  for (const bool readsLayers : {true, false}) {
    using Fact = peach_core_impl::LayerPlatformFact;
    size_t frames = 0;
    peach_host_services services{};
    services.user = &frames;
    services.request_frame = [](void* user, peach_surface) { ++*static_cast<size_t*>(user); };
    peach_core* listCore = nullptr;
    check(peach_core_create(&services, &listCore) == PEACH_OK);
    peach_surface listSurface;
    peach_device listDevice{};
    listDevice.personality = PEACH_PERSONALITY_IOS;
    listDevice.width = 360; listDevice.height = 640; listDevice.scale = 2;
    check(peach_surface_create(listCore, &listDevice, &listSurface) == PEACH_OK);
    check(peach_txn_begin(listCore, listSurface, &txn) == PEACH_OK);
    const auto page = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE, {{"display", "block"}, {"width", "360px"}, {"height", "640px"}});
    check(peach_surface_set_root(listCore, listSurface, page) == PEACH_OK);
    const auto list = cssNode(PEACH_NODE_BOX, page, {{"display", "block"}, {"height", "400px"}, {"overflow-y", "auto"}});
    std::vector<peach_node> rows, controls;
    for (int at = 0; at < 60; ++at) {
      rows.push_back(cssNode(PEACH_NODE_BOX, list, {{"display", "block"}, {"height", "40px"}}));
      controls.push_back(cssNode(PEACH_NODE_BOX, rows.back(), {{"display", "block"}, {"height", "20px"}}, "button"));
      const peach_focus_record record{PEACH_FOCUS_FOCUSABLE, 0};
      check(peach_txn_set_focus(txn, controls.back(), &record) == PEACH_OK);
    }
    check(peach_txn_commit(txn) == PEACH_OK);
    double time = 0;
    std::unordered_set<uint32_t> layers;
    const auto readLayers = [&] {
      check(peach_layers_read(listCore, listSurface, [](void* user, const double* values, size_t count) {
        using Tree = peach_composite::LayerTree;
        auto& found = *static_cast<std::unordered_set<uint32_t>*>(user);
        for (size_t at = 0; at < count; at += 1 + Tree::operands(values, at)) {
          if (values[at] == peach_composite::kOpCreate) found.insert(uint32_t(values[at + 1]));
          if (values[at] == peach_composite::kOpDestroy) found.erase(uint32_t(values[at + 1]));
        }
      }, &layers) == PEACH_OK);
    };
    const auto present = [&](peach_node node) {
      return readsLayers ? layers.contains(peach_layers_id(node)) : visited.contains(node);
    };
    const auto mounted = [&] {
      check(peach_core_frame(listCore, listSurface, time += 16) == PEACH_OK);
      if (readsLayers) readLayers();
      else readViews(listCore, listSurface);
      std::vector<int> far;
      for (int at = 0; at < 60; ++at) {
        const bool stands = present(controls[at]);
        check(present(rows[at]) == stands);
        if (at >= 25 && stands) far.push_back(at);
      }
      check(present(controls[0]));
      return far;
    };
    const auto focus = [&](int at) {
      const size_t before = frames;
      check(peach_focus_set(listCore, listSurface, controls[at], PEACH_FOCUS_ORIGIN_NATIVE, nullptr) == PEACH_OK);
      return frames - before;
    };
    check(mounted().empty());
    // a page that holds no such control is asked for no frame
    check(focus(0) == 0);
    for (const auto node : controls) peach_core_impl::layersSetPlatformFact(listCore, node, Fact::attachment, true);
    check(mounted().size() == 35);
    for (int at = 0; at < 60; ++at) {
      peach_core_impl::layersSetPlatformFact(listCore, controls[at], Fact::framed, true);
      peach_core_impl::layersSetPlatformFact(listCore, controls[at], at % 10 ? Fact::control : Fact::field, true);
    }
    // from the first the last of each kind comes before
    check(mounted() == std::vector{50, 59});
    check(peach_txn_begin(listCore, listSurface, &txn) == PEACH_OK);
    const peach_focus_record priority{PEACH_FOCUS_FOCUSABLE, 1};
    check(peach_txn_set_focus(txn, controls[48], &priority) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK);
    check(mounted() == std::vector{48, 50});
    check(focus(35) == 1);
    check(mounted() == std::vector{30, 34, 35, 36, 40});
    // one that is gone or takes no focus is passed
    check(peach_txn_begin(listCore, listSurface, &txn) == PEACH_OK);
    const peach_focus_record passed{PEACH_FOCUS_FOCUSABLE, -1};
    check(peach_txn_set_focus(txn, controls[36], &passed) == PEACH_OK);
    cssStyle(controls[34], {{"display", "none"}}, "button");
    check(peach_txn_commit(txn) == PEACH_OK);
    check(mounted() == std::vector{30, 33, 35, 37, 40});
    const auto restyle = [&](bool gone) {
      check(peach_txn_begin(listCore, listSurface, &txn) == PEACH_OK);
      cssStyle(rows[33], {{"display", gone ? "none" : "block"}, {"height", "40px"}});
      cssStyle(controls[37], {{"display", "block"}, {"height", "20px"}, {"visibility", gone ? "hidden" : "visible"}}, "button");
      peach_core_impl::CssInlineElementRecord record;
      record.begin("button", {}, {{gone ? "disabled" : "type", ""}});
      record.text("display", "block");
      record.text("height", "20px");
      const auto bytes = record.finish();
      check(peach_txn_css_element(txn, controls[40], bytes.data(), bytes.size()) == PEACH_OK);
      check(peach_txn_commit(txn) == PEACH_OK);
    };
    restyle(true);
    check(mounted() == std::vector{30, 32, 35, 38, 50});
    check(peach_txn_begin(listCore, listSurface, &txn) == PEACH_OK);
    cssStyle(rows[36], {{"display", "block"}, {"height", "40px"}, {"opacity", "0.5"}});
    check(peach_txn_commit(txn) == PEACH_OK);
    check(mounted() == std::vector{30, 32, 35, 38, 50});
    restyle(false);
    check(mounted() == std::vector{30, 33, 35, 37, 40});
    // blur and refocus within one frame
    check(peach_focus_set(listCore, listSurface, PEACH_NODE_NONE, PEACH_FOCUS_ORIGIN_NATIVE, nullptr) == PEACH_OK);
    restyle(true);
    focus(35);
    check(mounted() == std::vector{30, 32, 35, 38, 50});
    for (const auto node : controls) for (const auto fact : {Fact::field, Fact::control, Fact::framed, Fact::attachment})
      peach_core_impl::layersSetPlatformFact(listCore, node, fact, false);
    check(mounted().empty());
    peach_core_destroy(listCore);
  }
}

int main(int argc, char** argv) {
  if (argc == 2 && !std::strcmp(argv[1], "--scroll")) return peach_input_surface_replay();
  if (argc == 2 && !std::strcmp(argv[1], "--gestures")) return peach_input_gesture_replay();
  if (argc != 1) return 2;
  contract();
  std::printf("{\"native\":\"passed\"}\n");
}
#endif
