#pragma once

#include "../peach_core_dom_route.h"
#include "../peach_core_dom_text.h"
#include <JavaScriptCore/JavaScript.h>
#include <span>
#include <vector>

inline std::span<uint8_t> peachJscTextBytes(JSContextRef context, JSValueRef value, JSValueRef* exception) {
  if (JSValueGetTypedArrayType(context, value, exception) != kJSTypedArrayTypeUint8Array) return {};
  const auto array = JSValueToObject(context, value, exception);
  const size_t length = JSObjectGetTypedArrayByteLength(context, array, exception);
  const size_t offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
  const auto buffer = JSObjectGetTypedArrayBuffer(context, array, exception);
  auto* data = static_cast<uint8_t*>(JSObjectGetArrayBufferBytesPtr(context, buffer, exception));
  return data ? std::span<uint8_t>(data + offset, length) : std::span<uint8_t>();
}

inline size_t peachJscDOMText(JSContextRef context, peach_core* core, peach_node node,
    size_t count, const JSValueRef* args, JSValueRef* exception) {
  if (count != 5) return 0;
  const auto command = static_cast<peach_dom_text_command>(JSValueToNumber(context, args[2], exception));
  const auto input = peachJscTextBytes(context, args[3], exception);
  const std::vector<uint8_t> request(input.begin(), input.end());
  const auto reply = peachJscTextBytes(context, args[4], exception);
  return peach_dom_text(core, node, command, request.data(), request.size(), reply.data(), reply.size());
}

// domRoute(target, type, flags, out, related): the steps fill `out`; returns their count
inline size_t peachJscDOMRoute(JSContextRef context, peach_core* core, peach_node target,
    size_t count, const JSValueRef* args, JSValueRef* exception) {
  if (count < 5) return 0;
  const auto related = count > 5 ? static_cast<peach_node>(JSValueToNumber(context, args[5], exception)) : PEACH_NODE_NONE;
  const auto type = static_cast<uint32_t>(JSValueToNumber(context, args[2], exception));
  const auto flags = static_cast<uint32_t>(JSValueToNumber(context, args[3], exception));
  const auto out = peachJscTextBytes(context, args[4], exception);
  return peach_dom_route(core, target, type, flags, reinterpret_cast<peach_dom_route_step*>(out.data()),
      out.size() / sizeof(peach_dom_route_step), related);
}

inline size_t peachJscSelection(JSContextRef context, peach_core* core, peach_surface surface,
    size_t count, const JSValueRef* args, JSValueRef* exception) {
  if (count != 4) return 0;
  const auto command = static_cast<uint32_t>(JSValueToNumber(context, args[1], exception));
  const auto input = peachJscTextBytes(context, args[2], exception);
  const std::vector<uint8_t> request(input.begin(), input.end());
  const auto reply = peachJscTextBytes(context, args[3], exception);
  return peach_selection_io(core, surface, command, request.data(), request.size(), reply.data(), reply.size());
}
