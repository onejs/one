#include <JavaScriptCore/JavaScript.h>

#if PEACH_NATIVE_GAME_PHYSICS

#import "PeachLaunchScreen.h"
#include <dlfcn.h>

namespace {
JSObjectCallAsFunctionCallback physicsFactory() {
  static const auto factory = [] {
    auto* image = dlopen("@rpath/OnePhysics.framework/OnePhysics", RTLD_NOW | RTLD_LOCAL);
    return image ? reinterpret_cast<JSObjectCallAsFunctionCallback>(
        dlsym(image, "one_game_create_physics")) : nullptr;
  }();
  return factory;
}

JSValueRef create(JSContextRef ctx, JSObjectRef function, JSObjectRef self, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  if (auto factory = physicsFactory()) return factory(ctx, function, self, count, args, exception);
  const auto message = JSStringCreateWithUTF8CString("one/game/physics could not load OnePhysics.framework");
  const auto value = JSValueMakeString(ctx, message);
  JSStringRelease(message);
  *exception = JSObjectMakeError(ctx, 1, &value, nullptr);
  return JSValueMakeUndefined(ctx);
}
}

void PeachInstallWorldPhysics(JSContextRef ctx) {
  // resolve the deferred image after first paint without touching the JS context.
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    OneLaunchScreenAfterRelease(^{
      dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        physicsFactory();
      });
    });
  });
  const auto name = JSStringCreateWithUTF8CString("__peachCreatePhysics");
  JSObjectSetProperty(ctx, JSContextGetGlobalObject(ctx), name,
      JSObjectMakeFunctionWithCallback(ctx, name, create),
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(name);
}

#else

void PeachInstallWorldPhysics(JSContextRef) {}

#endif
