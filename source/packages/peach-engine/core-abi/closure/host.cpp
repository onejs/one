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
#include "../peach_core_mount.h"
#include "../../native/core/style/cascade/document.h"
#include "../../native/core/style/cascade/rule_set.h"
#include "../../native/core/style/style_entries.h"
#include "../peach_core_css.h"
#include <bit>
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
  using Styles = std::vector<std::pair<std::string_view, std::string_view>>;
  const auto cssStyle = [&](peach_node node, const Styles& declarations, std::string_view tag = "div",
                            std::string_view placeholder = {}) {
    std::vector<uint8_t> record;
    const auto word = [&](uint32_t value) {
      const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
      record.insert(record.end(), bytes, bytes + sizeof(value));
    };
    const auto text = [&](std::string_view value) {
      word(value.size());
      record.insert(record.end(), value.begin(), value.end());
    };
    // tag, attributes and inline declarations in the css element record
    word(placeholder.empty() ? 1 | 16 : 1 | 8 | 16);
    text(tag);
    if (!placeholder.empty()) { word(1); text("placeholder"); text(placeholder); }
    word(declarations.size());
    for (const auto& [name, value] : declarations) { text(name); word(0); text(value); }
    check(peach_txn_css_element(txn, node, record.data(), record.size()) == PEACH_OK);
  };
  const auto cssNode = [&](peach_node_kind kind, peach_node parent, const Styles& declarations,
                           std::string_view placeholder = {}) {
    peach_node node;
    check(peach_txn_create(txn, kind, &node) == PEACH_OK);
    if (parent) check(peach_txn_insert(txn, parent, node, PEACH_NODE_NONE) == PEACH_OK);
    cssStyle(node, declarations, placeholder.empty() ? "div" : kind == PEACH_NODE_LEAF ? "textarea" : "input",
        placeholder);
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
  // a content width on a column's item
  lays({{0, {{"display", "flex"}, {"flex-direction", "column"}, {"width", "200px"}}, {0, 0, 200, 40}},
        {1, {{"width", "max-content"}}, {0, 0, 90, 10}, {"30px", "60px"}},
        {1, {{"width", "min-content"}}, {0, 10, 60, 20}, {"30px", "60px"}},
        {1, {{"width", "fit-content"}}, {0, 30, 90, 10}, {"30px", "60px"}}});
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

  // a field the platform draws takes the page's ::selection and ::placeholder, and nothing without a rule
  check(peach_core_create(nullptr, &core) == PEACH_OK);
  check(peach_surface_create(core, &device, &surface) == PEACH_OK);
  check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
  root = cssNode(PEACH_NODE_BOX, PEACH_NODE_NONE, {{"width", "320px"}, {"height", "240px"}});
  check(peach_surface_set_root(core, surface, root) == PEACH_OK);
  const auto field = cssNode(PEACH_NODE_LEAF, root, {{"width", "320px"}, {"height", "40px"}}, "Name");
  // an input is a box whose placeholder the core draws, except where the platform draws the field
  const auto input = cssNode(PEACH_NODE_BOX, root, {{"width", "320px"}, {"height", "40px"}}, "Name");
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
  const auto written = [&](peach_node node, const Styles& declarations) {
    std::string record;
    const auto word = [&](uint32_t value) { record.append(reinterpret_cast<const char*>(&value), sizeof value); };
    const auto text = [&](std::string_view value) { word(value.size()); record += value; };
    word(16);  // inline declarations alone in the css element record
    word(declarations.size());
    for (const auto& [name, value] : declarations) { text(name); word(0); text(value); }
    check(peach_txn_begin(core, surface, &txn) == PEACH_OK);
    check(peach_txn_css_element(txn, node, reinterpret_cast<const uint8_t*>(record.data()), record.size()) == PEACH_OK);
    check(peach_txn_commit(txn) == PEACH_OK && framed());
  };
  // the compiled sheet of `<pseudo> { <property>: <value> }`, a rule of any element, for each entry. `--<name>` is var()'s,
  // and `cqw` that many of the unit
  struct PseudoRule { peach::css::GeneratedPseudo pseudo; std::string_view property, value; double cqw = 0; };
  const auto sheet = [&](peach_css_sheet_op op, uint32_t id, std::initializer_list<PseudoRule> rules) {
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
      const auto name = atom(rule.property), value = atom(rule.value);
      const uint32_t first = tokens.size() / 5;
      const auto token = [&](peach::css::TokenKind kind, uint32_t text) {
        tokens.insert(tokens.end(), {uint32_t(kind), text, 0, 0, 0});
      };
      const bool variable = rule.value.starts_with("--");
      if (variable) token(peach::css::TokenKind::Function, atom("var"));
      if (rule.cqw) {
        const auto bits = std::bit_cast<uint64_t>(rule.cqw);
        tokens.insert(tokens.end(), {uint32_t(peach::css::TokenKind::Dimension), value, uint32_t(bits), uint32_t(bits >> 32), 0});
      } else token(peach::css::TokenKind::Ident, value);
      if (variable) token(peach::css::TokenKind::CloseRound, 0);
      declarations.insert(declarations.end(), {variable ? uint32_t(peach::css::Substitution) : 0u, name, first, variable ? 3u : 1u});
      blocks.insert(blocks.end(), {index, 1});
      code.insert(code.end(), {uint32_t(peach::css::SelectorOp::PseudoElement), uint32_t(rule.pseudo), 0, 0, 0});
      const size_t selector = selectors.size();
      selectors.resize(selector + 16);
      selectors[selector] = index;
      selectors[selector + 1] = selectors[selector + 6] = 1;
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
  written(root, {{"height", "200px"}});
  check(restyled() == none);
  written(field, {{"height", "50px"}});
  check(restyled() == itself);
  written(input, {{"height", "50px"}});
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
  written(root, {{"--tone", "gold"}});
  check(restyled() == none);
  sheet(PEACH_CSS_SHEET_REPLACE, 2, {{GeneratedPseudo::Placeholder, "color", "--tone"}});
  check(!restyled());
  check(peach_node_css_text_style(core, field, &textStyle) && textStyle.has_placeholder && textStyle.placeholder[1] > 0.8);
  check(placeholder(input) && (*placeholder(input))[1] > 0.8);
  written(field, {{"height", "40px"}});
  check(restyled() == itself);
  written(root, {{"--tone", "red"}});
  check(!restyled());
  check(peach_node_css_text_style(core, field, &textStyle) && textStyle.has_placeholder && textStyle.placeholder[1] == 0);
  // and a container's size only where the rule reads one, once for each size
  written(root, {{"container-type", "inline-size"}, {"width", "300px"}});
  sheet(PEACH_CSS_SHEET_REPLACE, 2, {{GeneratedPseudo::Placeholder, "color", "red"},
      {GeneratedPseudo::Placeholder, "font-size", "cqw", 10}});
  check(framed() && !restyled());
  check(placeholder(field) == ink && placeholder(input) == ink && restyled() == none);
  check(framed() && restyled() == none);
  written(root, {{"container-type", "inline-size"}, {"width", "200px"}});
  check(!restyled());
  check(placeholder(field) == ink && restyled() == none);
  sheet(PEACH_CSS_SHEET_REPLACE, 1, {{GeneratedPseudo::Selection, "background-color", "transparent"}});
  check(selected().background == clear);
  generation = peach_css_generation(core);
  sheet(PEACH_CSS_SHEET_REMOVE, 1, {});
  sheet(PEACH_CSS_SHEET_REMOVE, 2, {});
  check(peach_css_generation(core) != generation);
  check(!selected().color && !selected().background && !ruled());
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
