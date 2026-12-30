#pragma once

#include "world.h"
#include <JavaScriptCore/JavaScript.h>
#include <array>
#include <cmath>
#include <cstring>

namespace peach::world::jsc {

inline JSValueRef failure(JSContextRef context, JSValueRef* exception, peach_status status) {
  auto message = JSStringCreateWithUTF8CString("world-v1 call failed");
  const JSValueRef arguments[] = {JSValueMakeString(context, message)};
  JSStringRelease(message);
  auto error = JSObjectMakeError(context, 1, arguments, nullptr);
  auto key = JSStringCreateWithUTF8CString("status");
  JSObjectSetProperty(context, error, key, JSValueMakeNumber(context, status), kJSPropertyAttributeNone, nullptr);
  JSStringRelease(key);
  *exception = error;
  return JSValueMakeUndefined(context);
}

inline bool integer(JSContextRef context, JSValueRef value, double max, double& out) {
  if (!JSValueIsNumber(context, value)) return false;
  out = JSValueToNumber(context, value, nullptr);
  return out >= 0 && out <= max && std::trunc(out) == out;
}

template<typename T, size_t size>
bool readArray(JSContextRef context, JSValueRef value, JSTypedArrayType type,
    std::array<T, size>& out, JSValueRef* exception) {
  if (JSValueGetTypedArrayType(context, value, exception) != type) return false;
  auto array = JSValueToObject(context, value, exception);
  if (*exception || JSObjectGetTypedArrayLength(context, array, exception) != size) return false;
  const size_t offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
  const auto* data = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
  if (*exception || !data) return false;
  std::memcpy(out.data(), data + offset, size * sizeof(T));
  return true;
}

enum Op : uint32_t { addColumn, column, grow, commit, loadAnimation, stepAnimation, prepareFeature };

inline JSValueRef call(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  auto* world = static_cast<peach_world*>(JSObjectGetPrivate(function));
  double rawOp, value;
  if (!world || !count || !integer(context, args[0], Op::prepareFeature, rawOp))
    return failure(context, exception, PEACH_E_INVALID);
  const auto op = static_cast<Op>(rawOp);
  if (count < 2) return failure(context, exception, PEACH_E_INVALID);
  if (op == Op::stepAnimation && JSValueIsNumber(context, args[1]))
    value = JSValueToNumber(context, args[1], nullptr);
  else if (!integer(context, args[1], op == Op::commit ? 9007199254740991.0 : UINT32_MAX, value))
    return failure(context, exception, PEACH_E_INVALID);
  peach_status status = PEACH_E_INVALID;
  switch (op) {
    case Op::prepareFeature:
      if (count == 2 && value <= 4) return JSValueMakeUndefined(context);
      break;
    case Op::addColumn: {
      double field, stride, flags;
      if (count != 5 || !integer(context, args[2], UINT32_MAX, field) ||
          !integer(context, args[3], UINT32_MAX, stride) ||
          !integer(context, args[4], PEACH_WORLD_RENDER, flags))
        return failure(context, exception, PEACH_E_INVALID);
      const peach_world_column layout{uint32_t(value), uint32_t(field), uint32_t(stride), uint32_t(flags)};
      uint32_t index = 0;
      status = peach_world_add_column(world, &layout, &index);
      if (status == PEACH_OK) return JSValueMakeNumber(context, index);
      break;
    }
    case Op::column: {
      auto* buffer = peach_world_retain_column(world, uint32_t(value));
      if (!buffer) return failure(context, exception, PEACH_E_INVALID);
      return JSObjectMakeArrayBufferWithBytesNoCopy(context, peach_world_buffer_data(buffer),
          peach_world_buffer_size(buffer), [](void*, void* data) {
            peach_world_release_buffer(static_cast<peach_world_buffer*>(data));
          }, buffer, exception);
    }
    case Op::grow:
      status = peach_world_grow(world, uint32_t(value));
      break;
    case Op::commit:
    case Op::loadAnimation:
    case Op::stepAnimation: {
      if (count != 3 || JSValueGetTypedArrayType(context, args[2], exception) != kJSTypedArrayTypeUint32Array)
        return *exception ? JSValueMakeUndefined(context) : failure(context, exception, PEACH_E_INVALID);
      auto array = JSValueToObject(context, args[2], exception);
      if (*exception) return JSValueMakeUndefined(context);
      const auto length = JSObjectGetTypedArrayLength(context, array, exception);
      const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
      auto* bytes = static_cast<uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
      if (*exception) return JSValueMakeUndefined(context);
      if (length && !bytes) return failure(context, exception, PEACH_E_INVALID);
      auto* words = length ? reinterpret_cast<uint32_t*>(bytes + offset) : nullptr;
      if (op == Op::loadAnimation) status = animationAsset(world, uint32_t(value), {words, length});
      else if (op == Op::stepAnimation) status = animate(world, float(value), {words, length});
      else if (length % 3 == 0) status = peach_world_commit_tick(world, uint64_t(value), words, length / 3);
      break;
    }
  }
  return status == PEACH_OK ? JSValueMakeUndefined(context) : failure(context, exception, status);
}

inline JSClassRef worldClass() {
  static const auto klass = [] {
    auto definition = kJSClassDefinitionEmpty;
    definition.callAsFunction = call;
    definition.finalize = [](JSObjectRef object) { peach_world_destroy(static_cast<peach_world*>(JSObjectGetPrivate(object))); };
    return JSClassCreate(&definition);
  }();
  return klass;
}

inline peach_world* unwrap(JSContextRef context, JSValueRef value) {
  if (!JSValueIsObjectOfClass(context, value, worldClass())) return nullptr;
  return static_cast<peach_world*>(JSObjectGetPrivate(JSValueToObject(context, value, nullptr)));
}

inline JSValueRef create(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  auto* core = static_cast<peach_core*>(JSObjectGetPrivate(function));
  double capacity;
  if (!core || count != 1 || !integer(context, args[0], UINT32_MAX, capacity))
    return failure(context, exception, PEACH_E_INVALID);
  peach_world* world = nullptr;
  const auto status = peach_world_create(core, PEACH_NODE_NONE, nullptr, 0, uint32_t(capacity), &world);
  if (status != PEACH_OK) return failure(context, exception, status);
  auto object = JSObjectMake(context, worldClass(), world);
  auto key = JSStringCreateWithUTF8CString("index16");
  JSObjectSetProperty(context, object, key, JSValueMakeBoolean(context, true),
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, exception);
  JSStringRelease(key);
  return object;
}

inline JSObjectRef install(JSContextRef context, peach_core* core) {
  auto definition = kJSClassDefinitionEmpty;
  definition.callAsFunction = create;
  const auto klass = JSClassCreate(&definition);
  auto function = JSObjectMake(context, klass, core);
  JSClassRelease(klass);
  auto name = JSStringCreateWithUTF8CString("__peachCreateWorld");
  JSObjectSetProperty(context, JSContextGetGlobalObject(context), name, function,
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(name);
  return function;
}

}
