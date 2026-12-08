#pragma once

#include "../peach_core_css.h"
#include <JavaScriptCore/JavaScript.h>
#include <string>
#include <vector>

inline JSValueRef peachJscDOMSelector(JSContextRef context, peach_core* core, peach_node node,
    size_t count, const JSValueRef* args, JSValueRef* exception) {
  if (count != 4 || JSValueGetTypedArrayType(context, args[3], exception) != kJSTypedArrayTypeUint8Array)
    return JSValueMakeUndefined(context);
  const auto query = static_cast<peach_selector_query>(JSValueToNumber(context, args[2], exception));
  const auto array = JSValueToObject(context, args[3], exception);
  const auto length = JSObjectGetTypedArrayByteLength(context, array, exception);
  const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
  const auto buffer = JSObjectGetTypedArrayBuffer(context, array, exception);
  const auto* bytes = static_cast<const uint8_t*>(JSObjectGetArrayBufferBytesPtr(context, buffer, exception));
  const auto* selector = bytes ? bytes + offset : nullptr;
  std::vector<peach_node> matches(
      peach_css_query_selector(core, node, query, selector, length, nullptr, 0));
  if (!matches.empty())
    peach_css_query_selector(core, node, query, selector, length, matches.data(), matches.size());
  const auto result = JSObjectMakeArray(context, 0, nullptr, exception);
  if (!result) return JSValueMakeUndefined(context);
  for (size_t index = 0; index < matches.size(); ++index) {
    const auto string = JSStringCreateWithUTF8CString(std::to_string(matches[index]).c_str());
    JSObjectSetPropertyAtIndex(context, result, index, JSValueMakeString(context, string), exception);
    JSStringRelease(string);
  }
  return result;
}
