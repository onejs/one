#include "wire_contract.h"
#include <string_view>
#include "../../composite/metal_texture_format.h"

namespace peach::services {
namespace {
bool cascadeAssetUrl(const Value& request) {
  const auto& protocol = request[0u].text;
  if (protocol != "http:" && protocol != "https:") return false;
  const std::string_view path = request[1u].text;
  const auto ends = [](std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
  };
  const auto& emoji = request[3u].text;
  if (!emoji.empty() && ends(request[1u].text + request[2u].text, emoji)) return true;
  for (const auto& file : request[4u].items)
    if (ends(path, "/fonts/" + file.text)) return true;
  constexpr std::string_view folder = "/fonts/lang/cascade/", extension = ".woff2";
  if (!ends(path, extension) || path.size() < folder.size() + 64 + extension.size()) return false;
  const size_t start = path.size() - extension.size() - 64;
  const auto directory = path.substr(0, start);
  if (!ends(directory, folder) && !ends(directory, "/fonts/lang/cascade/display/")) return false;
  const auto digest = path.substr(start, 64);
  return std::all_of(digest.begin(), digest.end(), [](char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
  });
}
bool fields(const Value& value, peach_service_value_kind kind, std::initializer_list<const char*> names) {
  return std::all_of(names.begin(), names.end(), [&](const char* name) { return value.get(name).kind == kind; });
}
Value copy(const Value& value, std::initializer_list<const char*> names) {
  auto result = Value::object();
  for (const auto name : names) result.set(name, value.get(name));
  return result;
}
WireResult rect(const Value& value) {
  if (!value.defined()) return {Value::null()};
  if (value.kind != PEACH_SERVICE_ARRAY || value.items.size() != 4 ||
      !std::all_of(value.items.begin(), value.items.end(), [](const Value& item) { return item.kind == PEACH_SERVICE_NUMBER; }))
    return {{}, "Kotlin scene returned an invalid rect"};
  return {value};
}
WireResult input(const Value& value) {
  if (value.kind != PEACH_SERVICE_OBJECT ||
      !fields(value, PEACH_SERVICE_NUMBER, {"token", "keyboardRequest", "selectionStart", "selectionEnd"}) ||
      !fields(value, PEACH_SERVICE_BOOLEAN, {"keyboard", "singleLine", "enterInsertsNewline", "autoCorrect"}) ||
      !fields(value, PEACH_SERVICE_TEXT, {"value", "keyboardType", "imeAction", "capitalization"}))
    return {{}, "Kotlin scene returned an invalid input session"};
  auto result = copy(value, {"token", "keyboard", "keyboardRequest", "value", "selectionStart", "selectionEnd", "singleLine", "enterInsertsNewline", "keyboardType", "imeAction", "capitalization", "autoCorrect"});
  for (auto key : {"field", "caret"}) {
    auto bounds = rect(value.get(key));
    if (bounds.error) return bounds;
    result.set(key, std::move(bounds.value));
  }
  return {std::move(result)};
}
WireResult frame(const Value& value) {
  const auto& events = value.get("events");
  if (value.kind != PEACH_SERVICE_OBJECT || !fields(value, PEACH_SERVICE_NUMBER, {"width", "height"}) ||
      value.get("layout").kind != PEACH_SERVICE_BOOLEAN || events.kind != PEACH_SERVICE_ARRAY)
    return {{}, "Kotlin scene returned an invalid frame report"};
  auto hostEvents = Value::array();
  for (const auto& event : events.items) {
    if (event.kind != PEACH_SERVICE_OBJECT || !fields(event, PEACH_SERVICE_TEXT, {"name", "args"}))
      return {{}, "Kotlin scene returned an invalid host event"};
    hostEvents.items.push_back(copy(event, {"name", "args"}));
  }
  auto result = copy(value, {"width", "height", "layout"});
  result.set("events", std::move(hostEvents));
  const auto& session = value.get("input");
  if (session.defined() && session.kind != PEACH_SERVICE_NULL) {
    auto parsed = input(session);
    if (parsed.error) return parsed;
    result.set("input", std::move(parsed.value));
  } else result.set("input", session);
  return {std::move(result)};
}
WireResult semantics(const Value& value) {
  if (value.kind != PEACH_SERVICE_ARRAY) return {{}, "Kotlin scene returned invalid semantics"};
  auto result = Value::array();
  for (const auto& node : value.items) {
    const auto& parent = node.get("parent");
    const auto& checked = node.get("checked");
    if (node.kind != PEACH_SERVICE_OBJECT || node.get("id").kind != PEACH_SERVICE_NUMBER ||
        (parent.kind != PEACH_SERVICE_NULL && parent.kind != PEACH_SERVICE_NUMBER) ||
        node.get("className").kind != PEACH_SERVICE_TEXT ||
        !fields(node, PEACH_SERVICE_BOOLEAN, {"clickable", "focusable", "focused", "enabled", "selected", "visible"}) ||
        (checked.kind != PEACH_SERVICE_NULL && checked.kind != PEACH_SERVICE_BOOLEAN))
      return {{}, "Kotlin scene returned an invalid semantics node"};
    auto bounds = rect(node.get("bounds"));
    if (bounds.error) return bounds;
    if (bounds.value.kind == PEACH_SERVICE_NULL) return {{}, "Kotlin semantics node has no bounds"};
    auto parsed = copy(node, {"id", "parent", "className", "clickable", "focusable", "focused", "enabled", "checked", "selected", "visible"});
    for (auto key : {"role", "text", "contentDescription", "testTag"})
      parsed.set(key, node.get(key).kind == PEACH_SERVICE_TEXT ? node.get(key) : Value::null());
    parsed.set("bounds", std::move(bounds.value));
    result.items.push_back(std::move(parsed));
  }
  return {std::move(result)};
}
}
WireResult readWireContract(WireContract contract, const Value& value) {
  switch (contract) {
    case WireContract::CoreTextAssetUrl: return {Value(cascadeAssetUrl(value))};
    case WireContract::MetalTextureFormat:
      return {Value(static_cast<double>(peach_composite::metal_effect::metalTextureFormatCode(value.text)))};
    case WireContract::BarcodeFormats:
    case WireContract::BarcodeMask:
    case WireContract::BarcodePacket: return barcodeContract(contract, value);
    case WireContract::DarwinCreate:
    case WireContract::DarwinRequest:
    case WireContract::DarwinClose:
    case WireContract::DarwinRegistered: return darwinNotify(contract, value);
    case WireContract::SecureItemOperation: return secureItemContract(value, false);
    case WireContract::SecureItemReply: return secureItemContract(value, true);
    case WireContract::ClipboardText:
    case WireContract::ClipboardPresence:
    case WireContract::ClipboardImageReply:
    case WireContract::ClipboardImage: return clipboardContract(contract, value);
    case WireContract::MetalEntrySelection:
    case WireContract::MetalCompilerSource:
    case WireContract::MetalCompilerWorkgroup:
    case WireContract::MetalShaderLibrary:
    case WireContract::MetalShaderCompileRequest:
    case WireContract::MetalShaderEffectFilter: return metalShaderContract(contract, value);
    case WireContract::MetalSourceMetadata:
    case WireContract::MetalSourceResponse:
    case WireContract::MetalSourceChunk:
    case WireContract::MetalSourceDigest: return {{}, "Unknown native wire contract"};
    case WireContract::AudioInputProcessing:
    case WireContract::AudioInputRequest:
    case WireContract::AudioInputResponse:
    case WireContract::AudioOutputRequest:
    case WireContract::AudioOutputResponse:
    case WireContract::AudioNativeOperation:
    case WireContract::AudioNativeResponse: return audioContract(contract, value);
    case WireContract::MetalDirectOperation:
    case WireContract::MetalDirectResponse:
    case WireContract::MetalDimensions:
    case WireContract::MetalCompiledLibrary: return metalDirectContract(contract, value);
    case WireContract::MetalMetadata: return readMetalMetadata(value);
    case WireContract::KotlinDeviceInfo: {
      const auto& api = value.get("apiLevel");
      if (value.get("platform").text != "android" || api.kind != PEACH_SERVICE_NUMBER ||
          !std::isfinite(api.number) || std::floor(api.number) != api.number || api.number <= 0 || api.number > 0x7fffffff)
        return {{}, "the Peach Android device did not publish Kotlin Build values"};
      return {api};
    }
    case WireContract::KotlinInput: return input(value);
    case WireContract::KotlinFrame: return frame(value);
    case WireContract::KotlinSemantics: return semantics(value);
  }
  return {{}, "unknown wire contract"};
}
}
