#include "physics.h"

#include <JavaScriptCore/JavaScript.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace peach::physics;

namespace {
JSValueRef error(JSContextRef ctx, JSValueRef* exception, const char* text) {
  const auto message = JSStringCreateWithUTF8CString(text);
  const auto arg = JSValueMakeString(ctx, message);
  JSStringRelease(message);
  *exception = JSObjectMakeError(ctx, 1, &arg, nullptr);
  return JSValueMakeUndefined(ctx);
}

bool integer(JSContextRef ctx, JSValueRef value, double limit, uint32_t& out) {
  if (!JSValueIsNumber(ctx, value)) return false;
  const auto number = JSValueToNumber(ctx, value, nullptr);
  if (!(number >= 0 && number <= limit && std::trunc(number) == number)) return false;
  out = uint32_t(number);
  return true;
}

bool words(JSContextRef ctx, JSValueRef value, bool floats, size_t length, void*& out) {
  const auto type = floats ? kJSTypedArrayTypeFloat32Array : kJSTypedArrayTypeUint32Array;
  if (JSValueGetTypedArrayType(ctx, value, nullptr) != type) return false;
  const auto array = JSValueToObject(ctx, value, nullptr);
  if (JSObjectGetTypedArrayLength(ctx, array, nullptr) < length) return false;
  const auto offset = JSObjectGetTypedArrayByteOffset(ctx, array, nullptr);
  auto* bytes = static_cast<char*>(JSObjectGetTypedArrayBytesPtr(ctx, array, nullptr));
  out = bytes ? bytes + offset : nullptr;
  return out || !length;
}

JSValueRef buffer(JSContextRef ctx, JSValueRef* exception, const void* data, size_t size) {
  auto* memory = std::malloc(size ? size : 1);
  if (!memory) return error(ctx, exception, "one/game/physics could not allocate records");
  if (size) std::memcpy(memory, data, size);
  return JSObjectMakeArrayBufferWithBytesNoCopy(ctx, memory, size,
      [](void* bytes, void*) { std::free(bytes); }, nullptr, exception);
}

JSValueRef call(JSContextRef ctx, JSObjectRef function, JSObjectRef, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  auto* world = static_cast<OnePhysics*>(JSObjectGetPrivate(function));
  uint32_t op = 0;
  if (count && integer(ctx, args[0], 2, op)) {
    switch (op) {
      case 0: {
        uint32_t extent = 0, epoch = 0;
        if (count != 4 + columnCount || !integer(ctx, args[1], entityLimit, extent) ||
            !JSValueIsNumber(ctx, args[2]) || !integer(ctx, args[3], UINT32_MAX, epoch)) break;
        const auto dt = float(JSValueToNumber(ctx, args[2], nullptr));
        void* columns[columnCount];
        for (uint32_t i = 0; i < columnCount; ++i) {
          const bool floats = i != entities && i != masks && i != motion && i != shape &&
              i != transformChanged && i != velocityChanged;
          if (!words(ctx, args[i + 4], floats, size_t(extent) * widths[i], columns[i]))
            return error(ctx, exception, "one/game/physics invalid World column");
        }
        return JSValueMakeNumber(ctx, one_physics_step(world, extent, dt, epoch, columns));
      }
      case 1: {
        void* ray;
        if (count != 2 || !words(ctx, args[1], true, sizeof(Ray) / sizeof(float), ray)) break;
        Hit hit{};
        if (!one_physics_raycast(world, static_cast<const Ray*>(ray), &hit))
          return JSValueMakeUndefined(ctx);
        return buffer(ctx, exception, &hit, sizeof(hit));
      }
      case 2:
        if (count == 1)
          return buffer(ctx, exception, one_physics_contacts(world),
              size_t(one_physics_contact_count(world)) * sizeof(Contact));
        break;
    }
  }
  return error(ctx, exception, "one/game/physics invalid native call");
}
}

extern "C" __attribute__((visibility("default"))) JSValueRef one_game_create_physics(
    JSContextRef ctx, JSObjectRef, JSObjectRef, size_t count, const JSValueRef args[],
    JSValueRef* exception) {
  void *gravity, *components;
  if (count != 2 || !words(ctx, args[0], true, 3, gravity) ||
      !words(ctx, args[1], false, componentCount, components))
    return error(ctx, exception, "one/game/physics invalid World configuration");
  auto* world = one_physics_create(static_cast<const float*>(gravity),
      static_cast<const uint32_t*>(components));
  if (!world) return error(ctx, exception, "one/game/physics invalid World configuration");
  static const auto klass = [] {
    auto definition = kJSClassDefinitionEmpty;
    definition.callAsFunction = call;
    definition.finalize = [](JSObjectRef object) {
      one_physics_destroy(static_cast<OnePhysics*>(JSObjectGetPrivate(object)));
    };
    return JSClassCreate(&definition);
  }();
  return JSObjectMake(ctx, klass, world);
}
