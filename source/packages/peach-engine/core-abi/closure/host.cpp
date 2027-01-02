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
#include "../../native/core/accessibility/accessibility_record.h"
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
      std::string_view tag = "div", std::string_view placeholder = {}, peach_node before = PEACH_NODE_NONE) {
    peach_node node;
    check(peach_txn_create(txn, kind, &node) == PEACH_OK);
    if (parent) check(peach_txn_insert(txn, parent, node, before) == PEACH_OK);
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
  // how a rule names the element its state or its place is asked of: by a class, by one in an `:is(:where(.group):active *)`
  // as tailwind writes a group, by an attribute, or not at all, which any element answers. `Inner` names the fields themselves
  // and no element above them, as `.group:is(:active *)` does, and `Either` lets one without the name through,
  // `:is(.group, :not(:focus)):active`
  enum class Named { None, Class, Group, Attribute, Any, Inner, Either };
  // what a rule asks of that element: that it is pressed, its parent's last child, or behind a sibling
  enum class Asked { Pressed, Last, Behind };
  const auto names = [&](peach_node node, Named named) {
    std::string record;
    const auto word = [&](uint32_t value) { record.append(reinterpret_cast<const char*>(&value), sizeof value); };
    const auto text = [&](std::string_view value) { word(value.size()); record += value; };
    const bool attribute = named == Named::Attribute;
    word(4 | 8);  // classes and attributes alone in the css element record
    text(named == Named::None || attribute ? "" : "group");
    word(attribute);
    if (attribute) { text("group"); text(""); }
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    check(peach_txn_css_element(txn, node, reinterpret_cast<const uint8_t*>(record.data()), record.size()) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK && framed());
  };
  // the compiled sheet of `<pseudo> { <property>: <color> }`, a rule of any element, for each entry; `--<name>` is var()'s.
  // with `below` it is a rule of the elements below the one it names, which has to be as `asked`
  struct PseudoRule {
    peach::css::GeneratedPseudo pseudo;
    std::string_view property, color;
    Named below = Named::None;
    Asked asked = Asked::Pressed;
  };
  const auto sheet = [&](peach_css_sheet_op op, uint32_t id, std::initializer_list<PseudoRule> rules) {
    using Words = std::vector<uint32_t>;
    Words atoms, tokens, declarations, blocks, code, selectors, lists, order;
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
      const auto name = atom(rule.property), color = atom(rule.color);
      const uint32_t first = tokens.size() / 5;
      const auto token = [&](peach::css::TokenKind kind, uint32_t text) {
        tokens.insert(tokens.end(), {uint32_t(kind), text, 0, 0, 0});
      };
      const bool variable = rule.color.starts_with("--");
      if (variable) token(peach::css::TokenKind::Function, atom("var"));
      token(peach::css::TokenKind::Ident, color);
      if (variable) token(peach::css::TokenKind::CloseRound, 0);
      declarations.insert(declarations.end(), {variable ? uint32_t(peach::css::Substitution) : 0u, name, first, variable ? 3u : 1u});
      blocks.insert(blocks.end(), {index, 1});
      using peach::css::SelectorOp;
      struct Test { SelectorOp op; uint32_t a = 0, b = 0, c = 0; };
      // writes a selector and answers its number
      const auto selector = [&](std::initializer_list<Test> tests) -> uint32_t {
        const size_t at = selectors.size();
        selectors.resize(at + 16);
        selectors[at] = code.size() / 5;
        selectors[at + 1] = tests.size();
        selectors[at + 6] = 1;
        for (const auto& test : tests) code.insert(code.end(), {uint32_t(test.op), test.a, test.b, test.c, 0});
        return at / 16;
      };
      const auto is = [&](uint32_t inner) {
        lists.push_back(inner);
        return Test{SelectorOp::Logical, uint32_t(lists.size() - 1), 1};
      };
      const auto isNot = [&](uint32_t inner) {
        auto test = is(inner);
        test.c = 1;
        return test;
      };
      const auto either = [&](uint32_t one, uint32_t other) {
        lists.insert(lists.end(), {one, other});
        return Test{SelectorOp::Logical, uint32_t(lists.size() - 2), 2};
      };
      const Test pseudo{SelectorOp::PseudoElement, uint32_t(rule.pseudo)}, above{SelectorOp::Ancestor};
      const Test tested = rule.asked == Asked::Last ? Test{SelectorOp::Edges, 2}
          : rule.asked == Asked::Behind ? Test{SelectorOp::Previous} : Test{SelectorOp::State, peach::css::Active};
      const uint32_t group = rule.below == Named::None || rule.below == Named::Any ? 0 : atom("group");
      const Test grouped{SelectorOp::Class, group};
      const uint32_t own = rule.below == Named::None ? selector({pseudo})
          : rule.below == Named::Any ? selector({pseudo, above, tested})
          : rule.below == Named::Class ? selector({pseudo, above, grouped, tested})
          : rule.below == Named::Either ? selector({pseudo, above,
              either(selector({grouped}), selector({isNot(selector({{SelectorOp::State, peach::css::Focus}}))})), tested})
          : rule.below == Named::Inner ? selector({pseudo, grouped, is(selector({above, tested}))})
          : rule.below == Named::Attribute ? selector({pseudo, above, {SelectorOp::Attribute, group, atom("")}, tested})
          : selector({pseudo, is(selector({above, is(selector({grouped})), tested}))});
      order.insert(order.end(), {own, index, 0, 0, 0, index, 0});
      ++index;
    }
    std::vector<std::pair<uint32_t, Words>> sections{{1, atoms}, {2, tokens}, {3, declarations},
        {4, blocks}, {5, code}, {6, selectors}, {7, lists}, {9, order}};
    // a sheet names no empty section
    std::erase_if(sections, [](const auto& section) { return section.second.empty(); });
    Words words{0x53534350, 1, 0, uint32_t(sections.size())};
    uint32_t offset = (words.size() + sections.size() * 3) * 4;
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
  // a press reaches what is below the element a rule names, and nothing below another
  written(root, "height", "240px");
  check(peach_mount_hit_test(core, surface, 50, 200) == root);
  const auto pressed = [&](bool down) {
    const auto phase = down ? PEACH_POINTER_DOWN : PEACH_POINTER_UP;
    check(peach_input_pointer(core, surface, phase, 1, 50, 200, now) == PEACH_OK && framed());
    return restyled();
  };
  const auto reaches = [&](Named named) {
    names(root, named);
    restyled();
    for (const bool down : {true, false}) {
      const auto reached = pressed(down);
      check(reached && std::ranges::is_permutation(*reached, std::array{itself[0], other[0]}));
      check(placeholder(input) && ((*placeholder(input))[1] > 0.8) == down);
    }
    names(root, Named::None);
    restyled();
  };
  const auto below = [](Named named) { return PseudoRule{GeneratedPseudo::Placeholder, "color", "gold", named}; };
  for (const auto named : {Named::Class, Named::Group, Named::Attribute}) {
    sheet(PEACH_CSS_SHEET_ADD, 3, {below(named)});
    check(!restyled());
    check(pressed(true) == none && pressed(false) == none);
    reaches(named);
    sheet(PEACH_CSS_SHEET_REMOVE, 3, {});
  }
  // rules that differ by the name alone are asked at once, and one that names nothing is asked of each
  sheet(PEACH_CSS_SHEET_ADD, 3, {below(Named::Class), below(Named::Attribute)});
  restyled();
  check(pressed(true) == none && pressed(false) == none);
  reaches(Named::Class);
  reaches(Named::Attribute);
  sheet(PEACH_CSS_SHEET_REPLACE, 3, {below(Named::Class), below(Named::Any)});
  reaches(Named::None);
  sheet(PEACH_CSS_SHEET_REPLACE, 3, {below(Named::Either)});
  reaches(Named::None);
  for (const auto node : {field, input}) names(node, Named::Class);
  sheet(PEACH_CSS_SHEET_REPLACE, 3, {below(Named::Inner)});
  reaches(Named::None);
  for (const auto node : {field, input}) names(node, Named::None);
  // a child that comes takes the last place, or stands before another, which reaches what is below the one a rule names alone
  for (const auto asked : {Asked::Last, Asked::Behind}) for (const auto named : {Named::None, Named::Class}) {
    sheet(PEACH_CSS_SHEET_REPLACE, 3, {{GeneratedPseudo::Placeholder, "color", "gold", Named::Class, asked}});
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    const auto row = cssNode(PEACH_NODE_BOX, root, {{"width", "320px"}, {"height", "10px"}});
    const auto inner = cssNode(PEACH_NODE_BOX, row, {{"width", "320px"}, {"height", "10px"}}, "input", "Name");
    check(peach_txn_commit(txn) == PEACH_OK && framed());
    const std::vector<int> nested{peach_core_impl::slotOf(core, inner)};
    {
      const peach_core_impl::SurfaceScope scope(core, field);
      check(peach_core_impl::cssStyleWatchPlaceholder(core, nested[0]));
    }
    names(row, named);
    restyled();
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    cssNode(PEACH_NODE_BOX, root, {{"width", "320px"}, {"height", "1px"}}, "div", {}, asked == Asked::Behind ? row : PEACH_NODE_NONE);
    check(peach_txn_commit(txn) == PEACH_OK && framed());
    check(restyled() == (named == Named::None ? none : nested));
    names(row, Named::None);
  }
  sheet(PEACH_CSS_SHEET_REMOVE, 3, {});
  sheet(PEACH_CSS_SHEET_REPLACE, 1, {{GeneratedPseudo::Selection, "background-color", "transparent"}});
  check(selected().background == clear);
  generation = peach_css_generation(core);
  sheet(PEACH_CSS_SHEET_REMOVE, 1, {});
  sheet(PEACH_CSS_SHEET_REMOVE, 2, {});
  check(peach_css_generation(core) != generation);
  check(!selected().color && !selected().background && !ruled());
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
    const auto mainStyle = [](std::string_view position) -> Styles {
      return {{"display", "block"}, {"width", "360px"}, {"height", "400px"},
          {"overflow-y", "auto"}, {"padding", "48px 24px"}, {"position", position}};
    };
    const auto main = cssNode(PEACH_NODE_BOX, root, mainStyle("relative"), "main");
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
    const auto nested = cssNode(PEACH_NODE_BOX, main,
        {{"display", "block"}, {"height", "100px"}, {"overflow-y", "auto"}, {"position", "relative"}});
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
    for (const auto position : {"static", "relative"}) {
      check(peach_txn_begin(cullCore, cullSurface, &txn) == PEACH_OK);
      cssStyle(main, mainStyle(position), "main");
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
    // a platform's own scroll view follows a scroll by code
    check(peach_txn_begin(cullCore, cullSurface, &txn) == PEACH_OK);
    const auto list = cssNode(PEACH_NODE_SCROLL, root, {{"width", "360px"}, {"height", "100px"}});
    cssNode(PEACH_NODE_BOX, list, {{"width", "360px"}, {"height", "900px"}});
    check(peach_txn_commit(txn) == PEACH_OK);
    check(peach_core_scroll_to(cullCore, list, 0, 120, 0) == PEACH_OK);
    {
      const peach_core_impl::SurfaceScope scope(cullCore, cullSurface);
      check(cullCore->active->scrollShifts[peach_core_impl::slotOf(cullCore, list)] == 120);
    }
    peach_core_destroy(cullCore);
  }

  // frames in which one box moves ask few of a long list's rows and labels. they still come and go as the list turns,
  // moves and scrolls, whether the scroller paints the labels, the box around the list, once it has a transform, or the
  // root, past a scroller that contains no absolute box
  struct Painted { std::string_view position, still; };
  for (const auto [position, still] : {Painted{"relative", "none"}, Painted{"relative", "rotate(0deg)"}, Painted{"static", "none"}}) {
    peach_core* rowsCore = nullptr;
    check(peach_core_create(nullptr, &rowsCore) == PEACH_OK);
    peach_surface rowsSurface;
    peach_device rowsDevice{};
    rowsDevice.personality = PEACH_PERSONALITY_ANDROID;
    rowsDevice.width = 360; rowsDevice.height = 640; rowsDevice.scale = 2;
    check(peach_surface_create(rowsCore, &rowsDevice, &rowsSurface) == PEACH_OK);
    check(peach_txn_begin(rowsCore, rowsSurface, &txn) == PEACH_OK);
    const auto root = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE,
        {{"display", "block"}, {"width", "360px"}, {"height", "640px"}});
    check(peach_surface_set_root(rowsCore, rowsSurface, root) == PEACH_OK);
    check(peach_scroll_host(rowsCore, rowsSurface, PEACH_SCROLL_HOST_PLATFORM) == PEACH_OK);
    const Styles block = {{"display", "block"}};
    const Styles row = {{"display", "block"}, {"height", "40px"}};
    const Styles label = {{"display", "block"}, {"position", "absolute"}, {"width", "1px"}, {"height", "1px"}};
    const auto main = cssNode(PEACH_NODE_BOX, root,
        {{"display", "block"}, {"height", "400px"}, {"overflow-y", "auto"}, {"position", position}});
    const auto holder = cssNode(PEACH_NODE_BOX, main, {{"display", "block"}, {"transform", still}});
    const auto list = cssNode(PEACH_NODE_BOX, holder, block);
    std::vector<peach_node> rows, labels;
    for (int at = 0; at < 100; ++at) {
      rows.push_back(cssNode(PEACH_NODE_BOX, list, row));
      if (at % 2 == 0) labels.push_back(cssNode(PEACH_NODE_BOX, rows.back(), label, "span"));
    }
    const auto moving = cssNode(PEACH_NODE_BOX, root, label);
    // a card out of sight, whose label it paints past a scroller of its own
    const auto card = cssNode(PEACH_NODE_BOX, root, {{"display", "block"}, {"transform", "translateY(5000px)"}});
    const auto carried = cssNode(PEACH_NODE_BOX,
        cssNode(PEACH_NODE_BOX, cssNode(PEACH_NODE_BOX, card,
            {{"display", "block"}, {"height", "100px"}, {"overflow-y", "auto"}}), {{"display", "block"}, {"height", "200px"}}),
        label, "span");
    // a label that paints a box of its own
    auto painting = label;
    painting.push_back({"z-index", "0"});
    const auto painted = cssNode(PEACH_NODE_BOX, cssNode(PEACH_NODE_BOX, rows[91], painting, "span"), label);
    check(peach_txn_commit(txn) == PEACH_OK);
    double time = 0;
    const auto frame = [&] {
      check(peach_core_frame(rowsCore, rowsSurface, time += 16) == PEACH_OK);
      readViews(rowsCore, rowsSurface);
    };
    frame();
    const auto placed = [&](peach_node node, Styles style, std::string_view transform, std::string_view tag = "div") {
      style.push_back({"transform", transform});
      check(peach_txn_begin(rowsCore, rowsSurface, &txn) == PEACH_OK);
      cssStyle(node, style, tag);
      check(peach_txn_commit(txn) == PEACH_OK);
      frame();
    };
    // a row with a label and the plain one after it
    const auto stand = [&](size_t at, bool seen) {
      check(visited.contains(rows[at]) == seen && visited.contains(labels[at / 2]) == seen);
      check(visited.contains(rows[at + 1]) == seen);
    };
    const auto shows = [&](size_t near, size_t far) {
      stand(near, true);
      stand(far, false);
      for (const auto at : {"1px", "2px", "3px", "4px"}) placed(moving, label, "translateX(" + std::string(at) + ")");
      stand(near, true);
      stand(far, false);
    };
    shows(0, 98);
    // half a turn brings the last rows to the top
    placed(holder, block, "rotate(180deg)");
    shows(98, 0);
    placed(holder, block, still);
    shows(0, 98);
    placed(holder, block, "translateY(-3600px)");
    shows(98, 0);
    placed(list, block, "translateY(3600px)");
    shows(0, 98);
    placed(list, block, "none");
    placed(holder, block, still);
    shows(0, 98);
    // a row, a label, a box in a label and a card come into sight in frames in which nothing else moves
    placed(rows[98], row, "translateY(1px)");
    placed(labels[45], label, "translateY(1px)", "span");
    placed(painted, label, "translateY(1px)");
    shows(0, 98);
    check(!visited.contains(labels[45]) && !visited.contains(painted) && !visited.contains(carried));
    placed(rows[98], row, "translateY(-3800px)");
    check(visited.contains(rows[98]) && visited.contains(labels[49]));
    placed(labels[45], label, "translateY(-3500px)", "span");
    check(visited.contains(labels[45]));
    placed(painted, label, "translateY(-3500px)");
    check(visited.contains(painted));
    placed(card, block, "translateY(-3000px)");
    check(!visited.contains(carried));
    placed(card, block, "translateY(0px)");
    check(visited.contains(carried));
    // labels the root paints stay where they are as the rows scroll
    if (position == "relative") {
      check(peach_scroll_report(rowsCore, rowsSurface, main, PEACH_SCROLL_MOVED, 0, 3600, 0, 0, time, PEACH_SCROLL_USER) == PEACH_OK);
      frame();
      shows(96, 0);
    }
    peach_core_destroy(rowsCore);
  }

  // on an iphone a list that scrolled by less than half its height is asked again once something else changes, though it
  // stands among so many boxes that those which rest are passed over
  {
    peach_core* amongCore = nullptr;
    check(peach_core_create(nullptr, &amongCore) == PEACH_OK);
    peach_surface amongSurface;
    peach_device amongDevice{};
    amongDevice.personality = PEACH_PERSONALITY_IOS;
    amongDevice.width = 360; amongDevice.height = 640; amongDevice.scale = 2;
    check(peach_surface_create(amongCore, &amongDevice, &amongSurface) == PEACH_OK);
    check(peach_txn_begin(amongCore, amongSurface, &txn) == PEACH_OK);
    const auto page = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE, {{"display", "block"}, {"width", "360px"}, {"height", "640px"}});
    check(peach_surface_set_root(amongCore, amongSurface, page) == PEACH_OK);
    check(peach_scroll_host(amongCore, amongSurface, PEACH_SCROLL_HOST_PLATFORM) == PEACH_OK);
    const auto list = cssNode(PEACH_NODE_BOX, page, {{"display", "block"}, {"height", "400px"}, {"overflow-y", "auto"}});
    std::vector<peach_node> rows;
    for (int at = 0; at < 60; ++at)
      rows.push_back(cssNode(PEACH_NODE_BOX, list, {{"display", "block"}, {"height", "45px"}}));
    peach_node growing = PEACH_NODE_NONE;
    for (int at = 0; at < 30; ++at) growing = cssNode(PEACH_NODE_BOX, page, {{"display", "block"}, {"height", "5px"}});
    check(peach_txn_commit(txn) == PEACH_OK);
    double time = 0;
    std::unordered_set<uint32_t> layers;
    const auto frame = [&] {
      check(peach_core_frame(amongCore, amongSurface, time += 16) == PEACH_OK);
      check(peach_layers_read(amongCore, amongSurface, [](void* user, const double* values, size_t count) {
        using Tree = peach_composite::LayerTree;
        auto& found = *static_cast<std::unordered_set<uint32_t>*>(user);
        for (size_t at = 0; at < count; at += 1 + Tree::operands(values, at))
          if (values[at] == peach_composite::kOpCreate) found.insert(uint32_t(values[at + 1]));
      }, &layers) == PEACH_OK);
    };
    const auto grows = [&](std::string_view height) {
      check(peach_txn_begin(amongCore, amongSurface, &txn) == PEACH_OK);
      cssStyle(growing, {{"display", "block"}, {"height", height}});
      check(peach_txn_commit(txn) == PEACH_OK);
      frame();
    };
    const auto comes = [&](int at) { return layers.contains(peach_layers_id(rows[at])); };
    frame();
    grows("6px");
    // the list holds one height of its own past either edge
    check(comes(17) && !comes(18));
    check(peach_scroll_report(amongCore, amongSurface, list, PEACH_SCROLL_MOVED, 0, 180, 0, 0, time, PEACH_SCROLL_USER) == PEACH_OK);
    grows("7px");
    check(comes(21) && !comes(22));
    peach_core_destroy(amongCore);
  }

  // a control's name follows the labels for its id and the elements it refers to as they change, move and leave
  {
    namespace wire = peach::accessibility::wire;
    peach_core* namesCore = nullptr;
    check(peach_core_create(nullptr, &namesCore) == PEACH_OK);
    peach_surface namesSurface;
    check(peach_surface_create(namesCore, &device, &namesSurface) == PEACH_OK);
    struct Element {
      uint32_t html = 0;
      std::string name, id, labelFor, labelledBy;
    };
    // as web/accessibility-record.ts writes it
    const auto describe = [&](peach_node node, const Element& element) {
      constexpr size_t extension = 12, ids = extension + wire::kSemanticBytes / 4;
      std::vector<uint32_t> words(ids + (element.labelledBy.empty() ? 0 : 2));
      std::string text;
      const auto put = [&](size_t at, const std::string& value) {
        words[at] = uint32_t(words.size() * 4 + text.size());
        words[at + 1] = uint32_t(value.size());
        text += value;
      };
      words[0] = wire::kExtended | wire::kSemantic;
      for (const size_t at : {6, 8, 10, 12, 14}) put(at, "");
      put(4, element.name);
      put(extension + 4, element.id);
      words[extension + 19] = element.html << wire::kHtmlLabelShift | (element.labelFor.empty() ? 0 : wire::kHasLabelFor);
      put(extension + 20, "");
      put(extension + 28, element.labelFor);
      if (words.size() > ids) {
        words[extension + wire::kRelationCounts[PEACH_ACCESSIBILITY_LABELLED_BY]] = 1;
        put(ids, element.labelledBy);
      }
      std::string bytes(reinterpret_cast<const char*>(words.data()), words.size() * 4);
      bytes += text;
      check(peach_txn_set_accessibility(txn, node, bytes.data(), bytes.size()) == PEACH_OK);
    };
    const auto named = [&](peach_node node) {
      std::string name(peach_accessibility_label(namesCore, node, nullptr, 0), '\0');
      peach_accessibility_label(namesCore, node, name.data(), name.size());
      return name;
    };
    const auto add = [&](peach_node parent, const Element& element) {
      peach_node node;
      check(peach_txn_create(txn, PEACH_NODE_BOX, &node) == PEACH_OK);
      if (parent) check(peach_txn_insert(txn, parent, node, 0) == PEACH_OK);
      describe(node, element);
      return node;
    };
    const auto commit = [&](auto&& change) {
      check(peach_txn_begin(namesCore, namesSurface, &txn) == PEACH_OK);
      change();
      check(peach_txn_commit(txn) == PEACH_OK);
    };
    constexpr uint32_t kLabel = PEACH_ACCESSIBILITY_HTML_LABEL, kField = PEACH_ACCESSIBILITY_HTML_LABELABLE;
    peach_node page, first, last, field, related, target, sameID, around, wrapped;
    commit([&] {
      page = add(PEACH_NODE_NONE, {});
      check(peach_surface_set_root(namesCore, namesSurface, page) == PEACH_OK);
      first = add(page, {.html = kLabel, .name = "First", .labelFor = "field"});
      last = add(page, {.html = kLabel, .name = "Last", .labelFor = "field"});
      field = add(page, {.html = kField, .id = "field"});
      related = add(page, {.html = kField, .labelledBy = "target"});
      target = add(page, {.name = "Target", .id = "target"});
      sameID = add(page, {.name = "Same", .id = "target"});
      add(page, {.html = kLabel, .name = "Before", .labelFor = "wrapped"});
      around = add(page, {.html = kLabel, .name = "Around"});
      wrapped = add(around, {.html = kField, .id = "wrapped"});
      add(page, {.html = kLabel, .name = "After", .labelFor = "wrapped"});
    });
    check(named(field) == "First Last" && named(related) == "Target");
    check(named(wrapped) == "Before Around After");
    commit([&] { describe(around, {.html = kLabel, .name = "Round"}); });
    check(named(wrapped) == "Before Round After");
    commit([&] { check(peach_txn_insert(txn, page, around, first) == PEACH_OK); });
    check(named(wrapped) == "Round Before After");
    commit([&] { check(peach_txn_insert(txn, page, wrapped, 0) == PEACH_OK); });
    check(named(wrapped) == "Before After");
    commit([&] { describe(first, {.html = kLabel, .name = "First", .labelFor = "another"}); });
    check(named(field) == "Last");
    commit([&] { describe(first, {.html = kLabel, .name = "Second", .labelFor = "field"}); });
    check(named(field) == "Second Last");
    commit([&] { check(peach_txn_insert(txn, page, last, first) == PEACH_OK); });
    check(named(field) == "Last Second");
    commit([&] { check(peach_txn_remove(txn, last) == PEACH_OK); });
    check(named(field) == "Second");
    peach_node other;
    commit([&] {
      describe(target, {.name = "Target", .id = "another"});
      other = add(page, {.html = kField, .labelledBy = "another"});
    });
    check(named(related) == "Same" && named(other) == "Target");
    commit([&] { check(peach_txn_remove(txn, sameID) == PEACH_OK); });
    check(named(related).empty());
    commit([&] { add(page, {.name = "New", .id = "target"}); });
    check(named(related) == "New");
    // more new ids at once than are looked for one by one
    std::vector<std::pair<peach_node, std::string>> many;
    commit([&] {
      for (int index = 0; index < 12; ++index) {
        const auto id = "many-" + std::to_string(index), name = "Name " + std::to_string(index);
        add(page, {.name = name, .id = id});
        add(page, {.html = kLabel, .name = name, .labelFor = "field-" + id});
        many.emplace_back(add(page, {.html = kField, .labelledBy = id}), name);
        many.emplace_back(add(page, {.html = kField, .id = "field-" + id}), name);
      }
    });
    for (const auto& [control, name] : many) check(named(control) == name);
    commit([&] { describe(target, {.name = "Target"}); });
    for (const auto& [control, name] : many) check(named(control) == name);
    check(named(other).empty());
    peach_core_destroy(namesCore);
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
