#pragma once

#include "../gpu/webgpu_host_jsc.h"
#include "input-jsc.h"
#include <array>
#include <cmath>

namespace peach::world::jsc {

// reads a javascript value as player-records.h parses it
struct Object {
  JSContextRef context;
  JSValueRef value;
  JSValueRef* exception;

  Object get(const char* property) const {
    if (*exception || !value || !JSValueIsObject(context, value)) return {context, nullptr, exception};
    auto key = JSStringCreateWithUTF8CString(property);
    const auto result = JSObjectGetProperty(context, JSValueToObject(context, value, nullptr), key, exception);
    JSStringRelease(key);
    return {context, result, exception};
  }

  Object at(size_t index) const {
    if (*exception || !value || !JSValueIsObject(context, value)) return {context, nullptr, exception};
    const auto result = JSObjectGetPropertyAtIndex(context, JSValueToObject(context, value, nullptr), uint32_t(index), exception);
    return {context, result, exception};
  }

  uint32_t count() const {
    return value && JSValueIsArray(context, value) ? get("length").number() : 0;
  }

  uint32_t number() const {
    double out;
    return value && integer(context, value, UINT32_MAX, out) ? uint32_t(out) : 0;
  }

  float scalar() const {
    return value && JSValueIsNumber(context, value) ? float(JSValueToNumber(context, value, exception)) : NAN;
  }

  bool boolean() const {
    return value && JSValueToBoolean(context, value);
  }

  bool absent() const { return !value || JSValueIsUndefined(context, value) || JSValueIsNull(context, value); }

  template<typename T>
  bool gpu(T& out, bool optional = false) const {
    if (optional && absent()) return true;
    decltype(out.Get()) handle = nullptr;
    if (!PeachWebGPUReadHandle(context, value, &handle)) return false;
    out = T(handle);
    return true;
  }

  template<typename T, size_t count>
  bool typed(JSTypedArrayType type, std::array<T, count>& out) const {
    return value && readArray(context, value, type, out, exception);
  }
};

}
