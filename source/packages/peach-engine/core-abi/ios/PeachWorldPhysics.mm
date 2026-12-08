#include <JavaScriptCore/JavaScript.h>

#if PEACH_NATIVE_GAME_PHYSICS

#include <dlfcn.h>

namespace {
JSValueRef create(JSContextRef ctx, JSObjectRef function, JSObjectRef self, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  static const auto factory = [] {
    auto* image = dlopen("@rpath/OnePhysics.framework/OnePhysics", RTLD_NOW | RTLD_LOCAL);
    return image ? reinterpret_cast<JSObjectCallAsFunctionCallback>(
        dlsym(image, "one_game_create_physics")) : nullptr;
  }();
  if (factory) return factory(ctx, function, self, count, args, exception);
  const auto message = JSStringCreateWithUTF8CString("one/game/physics could not load OnePhysics.framework");
  const auto value = JSValueMakeString(ctx, message);
  JSStringRelease(message);
  *exception = JSObjectMakeError(ctx, 1, &value, nullptr);
  return JSValueMakeUndefined(ctx);
}
}

void PeachInstallWorldPhysics(JSContextRef ctx) {
  const auto name = JSStringCreateWithUTF8CString("__peachCreatePhysics");
  JSObjectSetProperty(ctx, JSContextGetGlobalObject(ctx), name,
      JSObjectMakeFunctionWithCallback(ctx, name, create),
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(name);
}

#else

void PeachInstallWorldPhysics(JSContextRef) {}

#endif
