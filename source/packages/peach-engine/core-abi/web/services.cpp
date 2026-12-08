#include "peach_core_web.h"
#include <cstring>
#include "../core/bridge-commit.h"
#include "../peach_core_image.h"
#include "../peach_core_gesture.h"
#include "../peach_core_focus.h"
#include "../../native/core/css/css_platform_fonts.h"

extern "C" __attribute__((import_module("env"), import_name("peach_web_load_resource"))) void
peach_web_load_resource(peach_resource resource, const char* url, size_t len);
extern "C" __attribute__((import_module("env"), import_name("peach_web_request_frame"))) void
peach_web_request_frame(peach_surface surface);
extern "C" __attribute__((import_module("env"), import_name("peach_web_nested_scroll"))) void
peach_web_nested_scroll(const peach_nested_scroll_event* event, peach_nested_scroll_result* result);
extern "C" __attribute__((import_module("env"), import_name("peach_web_responder_invoke"))) int
peach_web_responder_invoke(double node, uint32_t action, uint32_t phase);
extern "C" __attribute__((import_module("env"), import_name("peach_web_gesture_pointer"))) void
peach_web_gesture_pointer(peach_recognizer handle, peach_pointer_phase phase,
    const peach_gesture_pointer* points, size_t count, uint32_t content_touch);
extern "C" __attribute__((import_module("env"), import_name("peach_web_focus"))) void
peach_web_focus(const peach_focus_change* change);
extern "C" __attribute__((import_module("env"), import_name("peach_web_key"))) uint32_t
peach_web_key(peach_node target, const peach_key_event* key);
extern "C" __attribute__((import_module("env"), import_name("peach_web_activate"))) void
peach_web_activate(peach_node target);
extern "C" __attribute__((import_module("env"), import_name("peach_web_close"))) void
peach_web_close(peach_node target);
extern "C" __attribute__((import_module("env"), import_name("peach_web_text"))) uint32_t
peach_web_text(peach_node target, uint32_t before, peach_dom_edit_kind kind, const uint16_t* data, size_t length);

namespace {
void focusChanged(void*, const peach_focus_change* change) { peach_web_focus(change); }
uint32_t key(void*, peach_node target, const peach_key_event* event) { return peach_web_key(target, event); }
void activate(void*, peach_node target) { peach_web_activate(target); }
void close(void*, peach_node target) { peach_web_close(target); }
uint32_t text(void*, peach_node target, uint32_t before, peach_dom_edit_kind kind, const uint16_t* data, size_t length) {
  return peach_web_text(target, before, kind, data, length);
}
struct PlatformColor {
  char keyword[48];
  size_t length;
  double rgba[8];
};
PlatformColor platformColors[48];
size_t platformColorCount = 0;
size_t platformColorIndex(const char* keyword, size_t length) {
  size_t i = 0;
  while (i < platformColorCount &&
      (platformColors[i].length != length || memcmp(platformColors[i].keyword, keyword, length) != 0))
    ++i;
  return i;
}
uint32_t platformColor(const char* keyword, size_t length, uint32_t dark, uint32_t, double rgba[4]) {
  size_t i = platformColorIndex(keyword, length);
  if (i == platformColorCount) return 0;
  memcpy(rgba, platformColors[i].rgba + (dark ? 4 : 0), 4 * sizeof(double));
  return 1;
}
void load(void*, peach_resource resource, const char* url, size_t len) { peach_web_load_resource(resource, url, len); }
void requestFrame(void*, peach_surface surface) { peach_web_request_frame(surface); }
void nested(void*, const peach_nested_scroll_event* event, peach_nested_scroll_result* result) {
  peach_web_nested_scroll(event, result);
}
const peach_host_services services{nullptr, nullptr, requestFrame, load, nullptr};
int invoke(void*, peach_node node, uint32_t action, uint32_t phase) { return peach_web_responder_invoke(double(node), action, phase); }
}  // namespace

extern "C" const peach_host_services* peach_web_services() { return &services; }
extern "C" peach_status peach_web_negotiate_responder(peach_core* core, peach_node target, uint32_t phase, peach_node* out) {
  return peach_core_negotiate_responder(core, target, phase, invoke, nullptr, out);
}
extern "C" peach_status peach_web_set_nested_scroll_handler(peach_core* core, uint32_t enabled) {
  if (enabled > 1) return PEACH_E_INVALID;
  return peach_core_set_nested_scroll_handler(core, enabled ? nested : nullptr, nullptr);
}
extern "C" peach_status peach_web_set_focus_client(peach_core* core, uint32_t enabled) {
  if (enabled > 1) return PEACH_E_INVALID;
  const peach_focus_client client{nullptr, focusChanged, key, activate, close, text, nullptr};
  return peach_focus_set_client(core, enabled ? &client : nullptr);
}
extern "C" peach_status peach_web_install_gesture_pointer_client(peach_core* core) {
  const peach_gesture_host host{nullptr, nullptr,
      [](void*, peach_recognizer handle, peach_pointer_phase phase, const peach_gesture_pointer* points,
         size_t count, double, uint32_t content_touch) {
        peach_web_gesture_pointer(handle, phase, points, count, content_touch);
      }};
  return peach_core_set_gesture_host(core, &host);
}
extern "C" peach_status peach_web_set_platform_color(peach_core* core, const uint8_t* record, size_t length) {
  constexpr size_t rgba = sizeof(PlatformColor::rgba);
  if (!core || !record || length <= rgba || length - rgba > sizeof(PlatformColor::keyword)) return PEACH_E_INVALID;
  const char* keyword = reinterpret_cast<const char*>(record + rgba);
  size_t keywordLength = length - rgba;
  size_t i = platformColorIndex(keyword, keywordLength);
  if (i == sizeof(platformColors) / sizeof(platformColors[0])) return PEACH_E_INVALID;
  PlatformColor& color = platformColors[i];
  memcpy(color.keyword, keyword, keywordLength);
  color.length = keywordLength;
  memcpy(color.rgba, record, rgba);
  if (i == platformColorCount) ++platformColorCount;
  peach_css_platform_colors(core, platformColor, 0);
  return PEACH_OK;
}
extern "C" peach_status peach_web_set_platform_font(peach_core* core, const uint8_t* record, size_t length) {
  return peach::css::platform::setFont(core, record, length);
}
extern "C" peach_status peach_web_set_text_size(peach_core* core, uint32_t textSize) {
  return peach::css::platform::setTextSize(core, textSize);
}
extern "C" peach_status peach_web_resource(peach_core* core, peach_resource resource, uint32_t width,
    uint32_t height, const uint8_t* rgba, size_t len) {
  return core ? peach_core_resource_decoded(core, resource, width, height, rgba, len) : PEACH_E_INVALID;
}

extern "C" peach_status peach_web_apply_commit(peach_core* core, peach_surface surface,
    const uint32_t* commands, size_t length, const uint8_t* payload, size_t byteLength,
    uint32_t* out, size_t capacity) {
  return peach::applyBridgeCommit(core, surface, commands, length, payload, byteLength,
                                 peach::commit::FixedResult{out, capacity}, true);
}
