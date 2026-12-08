#include "wire_contract.h"

namespace peach::services {
namespace {
bool object(const Value& value) { return value.kind == PEACH_SERVICE_OBJECT || value.kind == PEACH_SERVICE_ARRAY; }
bool finite(const Value& value) { return value.kind == PEACH_SERVICE_NUMBER && std::isfinite(value.number); }
}
WireResult clipboardContract(WireContract contract, const Value& value) {
  if (contract == WireContract::ClipboardImage) return {Value(value.kind == PEACH_SERVICE_NULL ||
      (object(value) && value.get("bytes").kind == PEACH_SERVICE_RESOURCE && value.get("bytes").text == "ArrayBuffer" && finite(value.get("scale"))))};
  const char* error = contract == WireContract::ClipboardText ? "Invalid clipboard synchronous reply" :
      contract == WireContract::ClipboardPresence ? "Invalid clipboard presence reply" : "Invalid clipboard image reply";
  const auto& response = contract == WireContract::ClipboardText ? value.get("response") : value;
  if (!object(response) || response.get("ok").kind != PEACH_SERVICE_BOOLEAN) return {{}, error};
  if (!response.get("ok").truthy()) {
    if (response.get("error").kind == PEACH_SERVICE_TEXT) return {response.get("error"), nullptr, true};
    return {{}, error};
  }
  if (contract == WireContract::ClipboardText) {
    const auto& text = response.get(value.get("field").text);
    if (text.kind == PEACH_SERVICE_NULL || text.kind == PEACH_SERVICE_TEXT) return {text};
  } else if (contract == WireContract::ClipboardPresence) {
    const auto& presence = response.get("presence");
    if (object(presence) && presence.get("strings").kind == PEACH_SERVICE_BOOLEAN && presence.get("images").kind == PEACH_SERVICE_BOOLEAN && presence.get("urls").kind == PEACH_SERVICE_BOOLEAN)
      return {record({{"strings", presence.get("strings")}, {"images", presence.get("images")}, {"urls", presence.get("urls")}})};
  } else {
    const auto& image = response.get("image");
    if (image.kind == PEACH_SERVICE_NULL) return {image};
    if (object(image) && image.get("base64").kind == PEACH_SERVICE_TEXT && finite(image.get("scale")))
      return {record({{"base64", image.get("base64")}, {"scale", image.get("scale")}})};
  }
  return {{}, error};
}
}
