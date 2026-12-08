#include "wire_contract.h"

namespace peach::services {
namespace {
bool object(const Value& value) { return value.kind == PEACH_SERVICE_OBJECT || value.kind == PEACH_SERVICE_ARRAY; }
bool text(const Value& value) { return value.kind == PEACH_SERVICE_TEXT; }
bool nullableText(const Value& value) { return text(value) || value.kind == PEACH_SERVICE_NULL; }
bool namespaceValid(const Value& value, const Value& names) {
  return text(value) && std::any_of(names.items.begin(), names.items.end(), [&](const Value& name) { return name.same(value); });
}
}
WireResult secureItemContract(const Value& arguments, bool reply) {
  const auto& value = arguments.get("payload");
  const auto& names = arguments.get("namespaces");
  const auto validNamespace = [&](const Value& name) { return namespaceValid(name, names); };
  if (!reply) {
    if (!object(value) || !text(value.get("type"))) return {Value(false)};
    const auto& type = value.get("type").text;
    if (type == "list" || type == "hydrate" || type == "flush") return {Value(true)};
    if (type == "clear") {
      const auto& selected = value.get("namespaces");
      return {Value(!selected.defined() || (selected.kind == PEACH_SERVICE_ARRAY && std::all_of(selected.items.begin(), selected.items.end(), validNamespace)))};
    }
    return {Value(validNamespace(value.get("namespace")) && text(value.get("key")) &&
        (type == "read" || (type == "write" && nullableText(value.get("value")))))};
  }
  if (object(value)) {
    const auto& kind = value.get("kind");
    if (text(kind)) {
      if (kind.text == "done") return {record({{"kind", kind}})};
      if (kind.text == "error" && text(value.get("error"))) return {record({{"kind", kind}, {"error", value.get("error")}})};
      if (kind.text == "value" && nullableText(value.get("value"))) return {record({{"kind", kind}, {"value", value.get("value")}})};
      if (kind.text == "items" && value.get("items").kind == PEACH_SERVICE_ARRAY &&
          std::all_of(value.get("items").items.begin(), value.get("items").items.end(), [&](const Value& item) {
            return object(item) && validNamespace(item.get("namespace")) && text(item.get("key")) && text(item.get("value"));
          })) return {record({{"kind", kind}, {"items", value.get("items")}})};
    }
  }
  return {{}, "invalid secure item host reply"};
}
}
