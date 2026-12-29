#ifndef PEACH_CORE_WIRE_CONTRACT_H_
#define PEACH_CORE_WIRE_CONTRACT_H_
#include "service_value.h"
#include <algorithm>
#include <initializer_list>

namespace peach::services {
inline constexpr double kMaxMetalLibraryBytes = 16.0 * 1024.0 * 1024.0;
inline constexpr size_t kMaxMetalMessageBytes = 64 * 1024 * 1024;
struct MetalReadbackBudget {
  bool binary;
  double raw = 0;
  double message = 4096;
  void add(double bytes) {
    raw += bytes;
    // reserve space for each entry's index and either a byte range or a base64 string.
    message += 64 + (binary ? bytes : std::ceil(bytes / 3) * 4);
  }
  bool fits(double limit = kMaxMetalMessageBytes) const {
    return raw <= limit && message <= kMaxMetalMessageBytes;
  }
};
// ios accepts texture bindings through slot 95. writable texel buffers follow the 31 buffer slots.
inline constexpr unsigned kMetalTextureSlots = 96;
inline constexpr unsigned kMetalBufferBindings = 31 + kMetalTextureSlots;
enum class WireContract { KotlinInput, KotlinFrame, KotlinSemantics, MetalMetadata, SecureItemOperation, SecureItemReply, ClipboardText, ClipboardPresence, ClipboardImageReply, ClipboardImage, MetalDirectOperation, MetalDirectResponse, MetalDimensions, MetalCompiledLibrary, AudioInputProcessing, AudioInputRequest, AudioInputResponse, AudioOutputRequest, AudioOutputResponse, AudioNativeOperation, AudioNativeResponse, MetalShaderLibrary, MetalShaderCompileRequest, MetalShaderEffectFilter, DarwinCreate, DarwinRequest, DarwinClose, DarwinRegistered, BarcodeFormats, BarcodeMask, BarcodePacket, MetalCompilerSource, MetalCompilerWorkgroup, KotlinDeviceInfo, MetalSourceMetadata, MetalSourceResponse, MetalSourceChunk, MetalSourceDigest, MetalTextureFormat, MetalEntrySelection, CoreTextAssetUrl };
struct WireResult {
  Value value;
  const char* error = nullptr;
  // dynamic errors carry their message in value.
  bool dynamicError = false;
  bool rangeError = false;
  bool failed() const { return error || dynamicError; }
};
inline WireResult readKotlinSemantics(const Value& value) {
  if (value.kind != PEACH_SERVICE_ARRAY) return {{}, "Kotlin scene returned invalid semantics"};
  auto result = Value::array();
  for (const auto& node : value.items) {
    const auto& parent = node.get("parent");
    const auto& checked = node.get("checked");
    const auto hasBooleans = [&](std::initializer_list<const char*> names) {
      return std::all_of(names.begin(), names.end(),
          [&](const char* name) { return node.get(name).kind == PEACH_SERVICE_BOOLEAN; });
    };
    if (node.kind != PEACH_SERVICE_OBJECT || node.get("id").kind != PEACH_SERVICE_NUMBER ||
        (parent.kind != PEACH_SERVICE_NULL && parent.kind != PEACH_SERVICE_NUMBER) ||
        node.get("className").kind != PEACH_SERVICE_TEXT ||
        !hasBooleans({"clickable", "focusable", "focused", "enabled", "selected", "visible"}) ||
        (checked.kind != PEACH_SERVICE_NULL && checked.kind != PEACH_SERVICE_BOOLEAN))
      return {{}, "Kotlin scene returned an invalid semantics node"};
    const auto& bounds = node.get("bounds");
    if (!bounds.defined()) return {{}, "Kotlin semantics node has no bounds"};
    if (bounds.kind != PEACH_SERVICE_ARRAY || bounds.items.size() != 4 ||
        !std::all_of(bounds.items.begin(), bounds.items.end(),
            [](const Value& item) { return item.kind == PEACH_SERVICE_NUMBER; }))
      return {{}, "Kotlin scene returned an invalid rect"};
    auto parsed = Value::object();
    for (auto key : {"id", "parent", "className", "clickable", "focusable", "focused", "enabled", "checked", "selected", "visible"})
      parsed.set(key, node.get(key));
    for (auto key : {"role", "text", "contentDescription", "testTag"})
      parsed.set(key, node.get(key).kind == PEACH_SERVICE_TEXT ? node.get(key) : Value::null());
    parsed.set("bounds", bounds);
    result.items.push_back(std::move(parsed));
  }
  return {std::move(result)};
}
WireResult secureItemContract(const Value& arguments, bool reply);
WireResult clipboardContract(WireContract contract, const Value& value);
WireResult barcodeContract(WireContract contract, const Value& value);
WireResult darwinNotify(WireContract contract, const Value& value);
bool metalSourceEntries(const Value& value);
WireResult metalSourcePack(WireContract contract, const Value& value);
bool metalLibraryBytes(const Value& value, double limit);
WireResult metalShaderContract(WireContract contract, const Value& arguments);
WireResult audioContract(WireContract contract, const Value& arguments);
WireResult metalDirectContract(WireContract contract, const Value& value);
inline constexpr char kMalformedMetalMetadata[] = "Metal compiler returned malformed schema-v4 metadata";
bool validMetalReflection(const Value& value, bool requireBindings);
WireResult readMetalMetadata(const Value& value);
WireResult readWireContract(WireContract contract, const Value& value);
}
#endif
