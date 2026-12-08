#pragma once

#include "interaction.h"
#include "jsc.h"
#include <algorithm>
#include <cstring>
#include <utility>

namespace peach::world::jsc {

inline bool readLabels(JSContextRef context, JSValueRef input, Interaction& interaction, JSValueRef* exception) {
  if (!JSValueIsArray(context, input)) return false;
  auto array = JSValueToObject(context, input, exception);
  auto lengthKey = JSStringCreateWithUTF8CString("length");
  const auto lengthValue = JSObjectGetProperty(context, array, lengthKey, exception);
  JSStringRelease(lengthKey);
  double length;
  if (*exception || !integer(context, lengthValue, UINT32_MAX, length)) return false;
  std::map<uint32_t, std::string> labels;
  for (uint32_t i = 0; i < length; ++i) {
    const auto inputRow = JSObjectGetPropertyAtIndex(context, array, i, exception);
    if (*exception || !JSValueIsArray(context, inputRow)) return false;
    const auto row = JSValueToObject(context, inputRow, exception);
    const auto id = JSObjectGetPropertyAtIndex(context, row, 0, exception);
    const auto label = JSObjectGetPropertyAtIndex(context, row, 1, exception);
    double entity;
    if (*exception || !integer(context, id, UINT32_MAX, entity) || !JSValueIsString(context, label)) return false;
    const auto string = JSValueToStringCopy(context, label, exception);
    if (!string) return false;
    std::string utf8(JSStringGetMaximumUTF8CStringSize(string), '\0');
    utf8.resize(JSStringGetUTF8CString(string, utf8.data(), utf8.size()) - 1);
    JSStringRelease(string);
    if (!utf8.empty()) labels.emplace(uint32_t(entity), std::move(utf8));
  }
  interaction.labels(std::move(labels));
  return true;
}

inline JSValueRef drainPointers(JSContextRef context, Interaction& interaction, JSValueRef* exception) {
  const auto values = interaction.drain();
  const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeFloat64Array, values.size(), exception);
  if (!values.empty() && array)
    std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception), values.data(), values.size() * sizeof(double));
  return array;
}

}
