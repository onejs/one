#pragma once

// as much of JavaScriptCore's C API as the host loop and its scheduler use, for functions written in C++
#include <cmath>
#include <cstddef>
#include <deque>
#include <map>
#include <string>

struct OpaqueJSValue;
struct OpaqueJSContext {
  OpaqueJSValue* global;
};
struct OpaqueJSString {
  std::string text;
};
using JSContextRef = const OpaqueJSContext*;
using JSGlobalContextRef = OpaqueJSContext*;
using JSStringRef = OpaqueJSString*;
using JSValueRef = const OpaqueJSValue*;
using JSObjectRef = OpaqueJSValue*;
using JSObjectFinalizeCallback = void (*)(JSObjectRef);
using JSObjectCallAsFunctionCallback = JSValueRef (*)(JSContextRef, JSObjectRef function, JSObjectRef self, size_t count,
    const JSValueRef arguments[], JSValueRef* exception);

struct JSClassDefinition {
  JSObjectFinalizeCallback finalize = nullptr;
  JSObjectCallAsFunctionCallback callAsFunction = nullptr;
};
struct OpaqueJSClass {
  JSClassDefinition definition;
};
using JSClassRef = OpaqueJSClass*;

struct OpaqueJSValue {
  double number = NAN;
  bool object = false;
  JSClassRef type = nullptr;
  void* data = nullptr;
  std::map<std::string, JSValueRef> properties;

  ~OpaqueJSValue() {
    if (type && type->definition.finalize) type->definition.finalize(this);
  }
};

inline constexpr JSClassDefinition kJSClassDefinitionEmpty{};
enum { kJSPropertyAttributeNone = 0 };

namespace javascript {
inline std::deque<OpaqueJSClass> classes;
// every value lives until the test clears them
inline std::deque<OpaqueJSValue> values;
inline const OpaqueJSValue undefined;
}  // namespace javascript

inline JSStringRef JSStringCreateWithUTF8CString(const char* text) { return new OpaqueJSString{text}; }
inline void JSStringRelease(JSStringRef string) { delete string; }

inline JSValueRef JSValueMakeUndefined(JSContextRef) { return &javascript::undefined; }
inline JSValueRef JSValueMakeNumber(JSContextRef, double number) {
  auto& value = javascript::values.emplace_back();
  value.number = number;
  return &value;
}
inline JSValueRef JSValueMakeBoolean(JSContextRef context, bool value) { return JSValueMakeNumber(context, value); }
inline JSValueRef JSValueMakeString(JSContextRef, JSStringRef) { return &javascript::undefined; }
inline double JSValueToNumber(JSContextRef, JSValueRef value, JSValueRef*) { return value->number; }
inline bool JSValueIsNumber(JSContextRef, JSValueRef value) { return !std::isnan(value->number); }
inline bool JSValueIsObject(JSContextRef, JSValueRef value) { return value->object; }
inline JSObjectRef JSValueToObject(JSContextRef, JSValueRef value, JSValueRef*) { return const_cast<JSObjectRef>(value); }
inline void JSValueProtect(JSContextRef, JSValueRef) {}
inline void JSValueUnprotect(JSContextRef, JSValueRef) {}

inline JSClassRef JSClassCreate(const JSClassDefinition* definition) {
  return &javascript::classes.emplace_back(OpaqueJSClass{*definition});
}
inline void JSClassRelease(JSClassRef) {}
inline JSObjectRef JSObjectMake(JSContextRef, JSClassRef type, void* data) {
  auto& value = javascript::values.emplace_back();
  value.object = true;
  value.type = type;
  value.data = data;
  return &value;
}
inline JSObjectRef JSObjectMakeFunctionWithCallback(JSContextRef context, JSStringRef, JSObjectCallAsFunctionCallback call) {
  const JSClassDefinition definition{nullptr, call};
  return JSObjectMake(context, JSClassCreate(&definition), nullptr);
}
inline void* JSObjectGetPrivate(JSObjectRef object) { return object->data; }
inline bool JSObjectIsFunction(JSContextRef, JSObjectRef object) { return object->type && object->type->definition.callAsFunction; }
inline void JSObjectSetPrototype(JSContextRef, JSObjectRef, JSValueRef) {}
inline JSValueRef JSObjectGetProperty(JSContextRef, JSObjectRef object, JSStringRef name, JSValueRef*) {
  const auto property = object->properties.find(name->text);
  return property == object->properties.end() ? &javascript::undefined : property->second;
}
inline void JSObjectSetProperty(JSContextRef, JSObjectRef object, JSStringRef name, JSValueRef value, unsigned, JSValueRef*) {
  object->properties[name->text] = value;
}
inline JSValueRef JSObjectCallAsFunction(JSContextRef context, JSObjectRef function, JSObjectRef self, size_t count,
    const JSValueRef arguments[], JSValueRef* exception) {
  return function->type->definition.callAsFunction(context, function, self, count, arguments, exception);
}

inline JSObjectRef JSContextGetGlobalObject(JSContextRef context) { return context->global; }
inline JSGlobalContextRef JSGlobalContextRetain(JSGlobalContextRef context) { return context; }
inline void JSGlobalContextRelease(JSGlobalContextRef) {}
