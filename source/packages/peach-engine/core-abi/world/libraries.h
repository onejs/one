#pragma once

#include <JavaScriptCore/JavaScript.h>
#include <dlfcn.h>

namespace peach::world::libraries {
// a shared library that stays unloaded until a game first calls its one function
struct Library {
  const char *path, *entry, *global, *missing;
};

template <const Library& library>
JSObjectCallAsFunctionCallback load() {
  static const auto function = [] {
    auto* image = dlopen(library.path, RTLD_NOW | RTLD_LOCAL);
    return image ? reinterpret_cast<JSObjectCallAsFunctionCallback>(dlsym(image, library.entry)) : nullptr;
  }();
  return function;
}

template <const Library& library>
JSValueRef call(JSContextRef ctx, JSObjectRef function, JSObjectRef self, size_t count,
    const JSValueRef args[], JSValueRef* exception) {
  if (auto entry = load<library>()) return entry(ctx, function, self, count, args, exception);
  const auto message = JSStringCreateWithUTF8CString(library.missing);
  const auto value = JSValueMakeString(ctx, message);
  JSStringRelease(message);
  *exception = JSObjectMakeError(ctx, 1, &value, nullptr);
  return JSValueMakeUndefined(ctx);
}

template <const Library& library>
void install(JSContextRef ctx) {
  const auto name = JSStringCreateWithUTF8CString(library.global);
  JSObjectSetProperty(ctx, JSContextGetGlobalObject(ctx), name,
      JSObjectMakeFunctionWithCallback(ctx, name, call<library>),
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(name);
}
}
