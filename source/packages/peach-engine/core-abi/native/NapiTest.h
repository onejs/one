#pragma once

#include "NapiCoreCalls.h"
#include "../peach_core_accessibility.h"
#include "../peach_core_mount.h"

namespace peach::napi {

inline napi_value testSnapshot(napi_env env, peach_core* core, peach_surface surface) {
  napi_value result;
  napi_create_array(env, &result);
  if (!surface) return result;

  std::vector<std::pair<peach_node, bool>> nodes;
  peach_mount_read(core, surface, [](void* user, const peach_mount_node* mount) {
    if (mount->opacity > 0)
      static_cast<decltype(nodes)*>(user)->emplace_back(mount->node, mount->kind == PEACH_NODE_TEXT);
  }, &nodes);
  const auto view = [](peach_accessibility_string value) {
    return value.len ? std::string_view(value.utf8, value.len) : std::string_view{};
  };
  static constexpr std::string_view roles[] = {"text", "button", "link", "img", "text",
      "heading", "searchbox", "slider", "switch", "button", "tab", "text", "checkbox",
      "radio", "button", "tablist", "progressbar"};
  uint32_t index = 0;
  for (const auto& [node, isText] : nodes) {
    peach_accessibility_record record{};
    peach_accessibility_read(core, node, &record);
    if (record.flags & (PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED)) continue;
    const auto read = [&](auto property) {
      std::string value(property(core, node, nullptr, 0), '\0');
      if (!value.empty()) property(core, node, value.data(), value.size());
      return value;
    };
    const auto name = read(peach_accessibility_label);
    auto role = view(record.semantic_role);
    if (role.empty()) role = record.role < std::size(roles) ? roles[record.role] : "text";
    const auto id = view(record.identifier);
    if (name.empty() && id.empty() && role == "text") continue;
    peach_rect bounds{};
    if (peach_node_bounding_client_rect(core, node, &bounds) != PEACH_OK ||
        bounds.width <= 0 || bounds.height <= 0) continue;
    const auto content = read(peach_accessibility_text);
    // words that come from the text inside an element have their own entry there
    const bool repeats = view(record.value).empty() && !isText && !content.empty();
    auto value = view(record.value);
    if (value.empty()) value = content.empty() ? std::string_view(name) : std::string_view(content);
    auto item = rect(env, bounds);
    if (!id.empty()) napi_set_named_property(env, item, "id", text(env, id));
    napi_set_named_property(env, item, "role", text(env, role));
    napi_set_named_property(env, item, "name", text(env, name));
    napi_set_named_property(env, item, "text", text(env, repeats ? std::string_view{} : value));
    if (repeats) napi_set_named_property(env, item, "content", text(env, value));
    napi_set_element(env, result, index++, item);
  }
  return result;
}

}  // namespace peach::napi
