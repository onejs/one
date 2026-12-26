#pragma once

#include <JavaScriptCore/JavaScript.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <new>

// capture the intrinsic before app code runs, without compiling a script in the aot host
inline JSObjectRef peachCommitBufferGuard(JSContextRef context) {
  const auto get = [&](JSObjectRef object, const char* key) -> JSObjectRef {
    if (!object) return nullptr;
    const auto name = JSStringCreateWithUTF8CString(key);
    const auto value = JSObjectGetProperty(context, object, name, nullptr);
    JSStringRelease(name);
    return value ? JSValueToObject(context, value, nullptr) : nullptr;
  };
  const auto global = JSContextGetGlobalObject(context);
  const auto descriptor = get(get(global, "Object"), "getOwnPropertyDescriptor");
  const auto prototype = get(get(global, "ArrayBuffer"), "prototype");
  if (!descriptor || !prototype) return nullptr;
  const auto name = JSStringCreateWithUTF8CString("byteLength");
  const JSValueRef args[]{prototype, JSValueMakeString(context, name)};
  JSStringRelease(name);
  const auto property = JSObjectCallAsFunction(context, descriptor, nullptr, 2, args, nullptr);
  const auto getter = property ? get(JSValueToObject(context, property, nullptr), "get") : nullptr;
  if (!getter) return nullptr;
  const JSValueRef guard[]{prototype, getter};
  return JSObjectMakeArray(context, 2, guard, nullptr);
}

namespace peach::jsc {

struct CommitInput {
  const uint32_t* words;
  const uint8_t* bytes;
  size_t length, byteLength, commandOffset;

  uint32_t smallWords[256];
  uint8_t smallBytes[2048];
  std::unique_ptr<uint32_t[]> snapshot;

  bool read(JSContextRef context, const JSValueRef* args, JSObjectRef guard, JSValueRef* exception) {
    if (JSValueGetTypedArrayType(context, args[0], exception) != kJSTypedArrayTypeUint32Array ||
        JSValueGetTypedArrayType(context, args[1], exception) != kJSTypedArrayTypeUint8Array) return false;
    const auto commands = JSValueToObject(context, args[0], exception);
    const auto payload = JSValueToObject(context, args[1], exception);
    length = JSObjectGetTypedArrayLength(context, commands, exception);
    byteLength = JSObjectGetTypedArrayByteLength(context, payload, exception);
    commandOffset = JSObjectGetTypedArrayByteOffset(context, commands, exception);
    const auto payloadOffset = JSObjectGetTypedArrayByteOffset(context, payload, exception);
    // copying short commits on the stack costs less than checking both buffers
    const bool small = length <= std::size(smallWords) && byteLength <= std::size(smallBytes);
    if (!small) {
      // the vm lock only excludes writers to ordinary buffers. a different
      // prototype lets us copy without throwing, but a match still needs the
      // intrinsic byteLength check since a shared buffer can change prototype.
      const auto prototype = JSObjectGetPropertyAtIndex(context, guard, 0, nullptr);
      const auto getter = JSValueToObject(context, JSObjectGetPropertyAtIndex(context, guard, 1, nullptr), nullptr);
      const auto ordinary = [&](JSObjectRef view) {
        const auto buffer = JSObjectGetTypedArrayBuffer(context, view, nullptr);
        return buffer && JSObjectGetPrototype(context, buffer) == prototype &&
               JSObjectCallAsFunction(context, getter, buffer, 0, nullptr, nullptr);
      };
      if (!ordinary(commands) || !ordinary(payload)) {
        snapshot.reset(new (std::nothrow) uint32_t[length + (byteLength + 3) / 4]);
        if (!snapshot) return false;
      }
    }
    const auto* rows = length
        ? static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, commands, exception)) : nullptr;
    if (*exception || (length && !rows)) return false;
    words = rows ? reinterpret_cast<const uint32_t*>(rows + commandOffset) : nullptr;
    if (small || snapshot) {
      auto* copy = small ? smallWords : snapshot.get();
      if (length) std::memcpy(copy, words, length * sizeof(uint32_t));
      words = copy;
    }
    const auto* data = byteLength
        ? static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, payload, exception)) : nullptr;
    if (*exception || (byteLength && !data)) return false;
    bytes = data ? data + payloadOffset : nullptr;
    if (small || snapshot) {
      auto* copy = small ? smallBytes : reinterpret_cast<uint8_t*>(snapshot.get() + length);
      if (byteLength) std::memcpy(copy, bytes, byteLength);
      bytes = copy;
    }
    return true;
  }
};

struct CommitResult {
  std::unique_ptr<uint32_t, decltype(&std::free)> data{nullptr, &std::free};
  size_t bytes = 0;
  uint32_t* allocate(size_t count) {
    bytes = count * sizeof(uint32_t);
    data.reset(static_cast<uint32_t*>(std::malloc(bytes)));
    return data.get();
  }
  JSObjectRef release(JSContextRef context, JSValueRef* exception) {
    return JSObjectMakeTypedArrayWithBytesNoCopy(context, kJSTypedArrayTypeUint32Array, data.release(), bytes,
        [](void* memory, void*) { std::free(memory); }, nullptr, exception);
  }
};

}  // namespace peach::jsc
