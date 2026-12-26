#pragma once

#include "../core/calls.h"
#include "../../native/core/utf.h"

#include <JavaScriptCore/JavaScript.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// the javascriptcore side of the core call table (specs/peach/core-abi/core-calls.md):
// a host's __peachCall hands every op the core answers to callCore and keeps the rest
namespace peach::jsc {

using CoreValue = peach::services::Value;

inline peach_resource resourceId(JSContextRef context, JSValueRef value) {
  return value && JSValueIsNumber(context, value)
      ? core_calls::handleFromNumber<peach_resource>(JSValueToNumber(context, value, nullptr)) : 0;
}

inline std::optional<core_calls::ScrollCommand> scrollCommand(
    JSContextRef context, std::string_view op, const auto& number, JSValueRef* exception) {
  auto command = core_calls::scrollCommand(op, number);
  if (command && !*exception && (!std::isfinite(command->x) || !std::isfinite(command->y))) {
    const auto message = JSStringCreateWithUTF8CString("scrollTo requires finite offsets");
    *exception = JSValueMakeString(context, message);
    JSStringRelease(message);
  }
  return command;
}

struct HeldFunction {
  JSContextRef context;
  JSObjectRef function;
};
inline void releaseFunction(void* held) {
  auto* function = static_cast<HeldFunction*>(held);
  JSValueUnprotect(function->context, function->function);
  delete function;
}
inline JSObjectRef heldFunction(const CoreValue& value) {
  return value.kind == PEACH_SERVICE_RESOURCE && value.resource && value.resource->release == releaseFunction
      ? static_cast<HeldFunction*>(value.resource->user)->function : nullptr;
}

inline std::string utf8(JSStringRef string) {
  return peach::utf8(std::u16string_view(reinterpret_cast<const char16_t*>(JSStringGetCharactersPtr(string)),
                                         JSStringGetLength(string)));
}

inline const char* typedArrayName(JSTypedArrayType type) {
  switch (type) {
    case kJSTypedArrayTypeInt8Array: return "Int8Array";
    case kJSTypedArrayTypeInt16Array: return "Int16Array";
    case kJSTypedArrayTypeInt32Array: return "Int32Array";
    case kJSTypedArrayTypeUint8Array: return "Uint8Array";
    case kJSTypedArrayTypeUint8ClampedArray: return "Uint8ClampedArray";
    case kJSTypedArrayTypeUint16Array: return "Uint16Array";
    case kJSTypedArrayTypeUint32Array: return "Uint32Array";
    case kJSTypedArrayTypeFloat32Array: return "Float32Array";
    case kJSTypedArrayTypeFloat64Array: return "Float64Array";
    case kJSTypedArrayTypeArrayBuffer: return "ArrayBuffer";
    default: return "";
  }
}

// a javascript argument as the core reads it: typed arrays are lent for the call, functions held
inline CoreValue coreValue(JSContextRef context, JSValueRef value, JSValueRef* exception, int depth = 0) {
  switch (JSValueGetType(context, value)) {
    case kJSTypeUndefined: return {};
    case kJSTypeNull: return CoreValue::null();
    case kJSTypeBoolean: return JSValueToBoolean(context, value);
    case kJSTypeNumber: return JSValueToNumber(context, value, exception);
    case kJSTypeString: {
      const auto string = JSValueToStringCopy(context, value, exception);
      if (!string) return {};
      CoreValue result(utf8(string));
      JSStringRelease(string);
      return result;
    }
    case kJSTypeObject: break;
    default: return {};
  }
  const auto object = JSValueToObject(context, value, exception);
  if (!object || depth > 24) return {};
  if (JSObjectIsFunction(context, object)) {
    JSValueProtect(context, object);
    CoreValue result(PEACH_SERVICE_RESOURCE);
    result.text = "function";
    result.resource = std::shared_ptr<peach_service_resource>(
        new peach_service_resource{new HeldFunction{context, object}, releaseFunction});
    return result;
  }
  if (const auto type = JSValueGetTypedArrayType(context, object, exception); type != kJSTypedArrayTypeNone) {
    if (type == kJSTypedArrayTypeArrayBuffer)
      return peach::value::lent("ArrayBuffer",
                                static_cast<uint8_t*>(JSObjectGetArrayBufferBytesPtr(context, object, exception)),
                                JSObjectGetArrayBufferByteLength(context, object, exception));
    auto* data = static_cast<uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, object, exception));
    const size_t offset = JSObjectGetTypedArrayByteOffset(context, object, exception);
    const size_t length = JSObjectGetTypedArrayByteLength(context, object, exception);
    return peach::value::lent(typedArrayName(type), data ? data + offset : nullptr, data ? length : 0);
  }
  const auto names = JSObjectCopyPropertyNames(context, object);
  const size_t count = JSPropertyNameArrayGetCount(names);
  const bool array = JSValueIsArray(context, object);
  CoreValue result = array ? CoreValue::array() : CoreValue::object();
  for (size_t index = 0; index < count && !*exception; ++index) {
    const auto name = JSPropertyNameArrayGetNameAtIndex(names, index);
    auto item = coreValue(context, JSObjectGetProperty(context, object, name, exception), exception, depth + 1);
    if (array) result.items.push_back(std::move(item));
    else result.set(utf8(name), std::move(item));
  }
  JSPropertyNameArrayRelease(names);
  return result;
}

inline JSValueRef jsValue(JSContextRef context, const CoreValue& value, JSValueRef* exception) {
  switch (value.kind) {
    case PEACH_SERVICE_NULL: return JSValueMakeNull(context);
    case PEACH_SERVICE_BOOLEAN: return JSValueMakeBoolean(context, value.truthy());
    case PEACH_SERVICE_NUMBER: return JSValueMakeNumber(context, value.number);
    case PEACH_SERVICE_TEXT: {
      const auto characters = peach::utf16(value.text);
      const auto string =
          JSStringCreateWithCharacters(reinterpret_cast<const JSChar*>(characters.data()), characters.size());
      const auto result = JSValueMakeString(context, string);
      JSStringRelease(string);
      return result;
    }
    case PEACH_SERVICE_ARRAY:
    case PEACH_SERVICE_OBJECT: {
      const bool array = value.kind == PEACH_SERVICE_ARRAY;
      const auto object = array ? JSObjectMakeArray(context, 0, nullptr, exception)
                                : JSObjectMake(context, nullptr, nullptr);
      if (!object) return JSValueMakeUndefined(context);
      JSValueProtect(context, object);
      for (size_t index = 0; index < value.items.size() && !*exception; ++index) {
        const auto item = jsValue(context, value.items[index], exception);
        if (array) {
          JSObjectSetPropertyAtIndex(context, object, index, item, exception);
        } else {
          const auto name = JSStringCreateWithUTF8CString(value.keys[index].c_str());
          JSObjectSetProperty(context, object, name, item, kJSPropertyAttributeNone, exception);
          JSStringRelease(name);
        }
      }
      JSValueUnprotect(context, object);
      return object;
    }
    case PEACH_SERVICE_RESOURCE: {
      if (const auto function = heldFunction(value)) return function;
      const auto* bytes = peach::value::bytesOf(value);
      if (!bytes) return JSValueMakeUndefined(context);
      const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeUint8Array, bytes->size(), exception);
      if (array && !bytes->empty())
        if (auto* storage = JSObjectGetTypedArrayBytesPtr(context, array, exception))
          std::memcpy(storage, bytes->data(), bytes->size());
      return array ? JSValueRef(array) : JSValueMakeUndefined(context);
    }
    default: return JSValueMakeUndefined(context);
  }
}

// answers one core call from javascript arguments; a failure throws the core's detail
inline JSValueRef callCore(JSContextRef context, peach_core* core, peach_surface surface, uint32_t op,
                           std::string_view name, size_t count, const JSValueRef* args, JSValueRef* exception) {
  std::vector<CoreValue> values;
  values.reserve(count);
  for (size_t index = 0; index < count && !*exception; ++index)
    values.push_back(coreValue(context, args[index], exception));
  if (*exception) return JSValueMakeUndefined(context);
  CoreValue result;
  const auto status = peach::core_calls::call(core, surface, op, values, result);
  if (status == PEACH_OK) return jsValue(context, result, exception);
  char detail[256]{};
  if (const auto refused = peach::core_calls::refused(); !refused.empty())
    std::snprintf(detail, sizeof detail, "%.*s", int(refused.size()), refused.data());
  else peach_core_last_error(core, detail, sizeof detail);
  const auto message = std::string(name) + " failed with status " + std::to_string(status) + ": " + detail;
  const auto string = JSStringCreateWithUTF8CString(message.c_str());
  const JSValueRef text = JSValueMakeString(context, string);
  JSStringRelease(string);
  *exception = JSObjectMakeError(context, 1, &text, nullptr);
  return JSValueMakeUndefined(context);
}

// calls a function the app handed the core; false when it threw into `exception`
inline bool invokeHeld(JSContextRef context, const CoreValue& function, std::span<const CoreValue> args,
                       CoreValue& result, JSValueRef* exception) {
  const auto callable = heldFunction(function);
  if (!callable) return false;
  std::vector<JSValueRef> values;
  values.reserve(args.size());
  for (const auto& arg : args) values.push_back(jsValue(context, arg, exception));
  if (*exception) return false;
  const auto reply = JSObjectCallAsFunction(context, callable, nullptr, values.size(), values.data(), exception);
  if (*exception || !reply) return false;
  result = coreValue(context, reply, exception);
  return !*exception;
}

}  // namespace peach::jsc
