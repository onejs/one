#include "PeachJava.h"
#include "../native/JscApiLock.h"
#include "../native/JscHeldValues.h"
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// JavaScript handles to Java objects and classes. Property reads resolve a
// method or field by name through PeachJava.java, so every public SDK member is
// reachable without generated native code.
namespace peach::java {
namespace {
Host host;
jclass peachJava, callbackType, stringType, booleanType, doubleType, numberType, characterType,
    objectArrayType, objectType;
jmethodID typeMethod, kindMethod, callMethod, constructMethod, extendMethod, getMethod, setMethod, callbackInit,
    booleanOf, doubleOf, booleanValue, doubleValue, toStringMethod;
JSClassRef objectClass, typeClass, methodClass;

struct Ref {
  jobject object;
  bool isType;
  // a class resolves on first use, so a module can name classes newer than the device
  jstring name;
};

struct Bound {
  jobject owner;
  bool isType;
  jstring name;
};

// Java and JSC finalize on their own threads; the JavaScript thread releases
// their references on its next call
std::mutex releasedMutex;
std::vector<jobject> releasedRefs;
std::vector<jlong> releasedCallbacks;
std::unordered_map<jlong, JSObjectRef> callbacks;
jlong nextCallback = 1;
int depth = 0;

JNIEnv* env() {
  JNIEnv* result = nullptr;
  host.vm->GetEnv(reinterpret_cast<void**>(&result), JNI_VERSION_1_6);
  return result;
}

void drain(JNIEnv* e, JSContextRef context) {
  std::vector<jobject> refs;
  std::vector<jlong> ids;
  {
    const std::lock_guard lock(releasedMutex);
    refs.swap(releasedRefs);
    ids.swap(releasedCallbacks);
  }
  for (const auto ref : refs) e->DeleteGlobalRef(ref);
  for (const auto id : ids) {
    const auto found = callbacks.find(id);
    if (found == callbacks.end()) continue;
    JSValueUnprotect(context, found->second);
    callbacks.erase(found);
  }
}

void release(jobject ref) {
  const std::lock_guard lock(releasedMutex);
  releasedRefs.push_back(ref);
}

jstring javaString(JNIEnv* e, JSStringRef source) {
  return e->NewString(JSStringGetCharactersPtr(source), static_cast<jsize>(JSStringGetLength(source)));
}

JSValueRef jsString(JNIEnv* e, JSContextRef context, jstring value) {
  const auto chars = e->GetStringChars(value, nullptr);
  const auto source = JSStringCreateWithCharacters(chars, e->GetStringLength(value));
  e->ReleaseStringChars(value, chars);
  const auto result = JSValueMakeString(context, source);
  JSStringRelease(source);
  return result;
}

JSValueRef error(JSContextRef context, const char* message) {
  const auto text = JSStringCreateWithUTF8CString(message);
  const JSValueRef argument = JSValueMakeString(context, text);
  JSStringRelease(text);
  return JSObjectMakeError(context, 1, &argument, nullptr);
}

// a pending Java exception becomes the JavaScript error it throws
bool thrown(JNIEnv* e, JSContextRef context, JSValueRef* exception) {
  if (!e->ExceptionCheck()) return false;
  const auto throwable = e->ExceptionOccurred();
  e->ExceptionClear();
  const auto message = static_cast<jstring>(e->CallObjectMethod(throwable, toStringMethod));
  e->ExceptionClear();
  const JSValueRef argument = message ? jsString(e, context, message) : JSValueMakeUndefined(context);
  if (exception) *exception = JSObjectMakeError(context, 1, &argument, nullptr);
  e->DeleteLocalRef(message);
  e->DeleteLocalRef(throwable);
  return true;
}

JSObjectRef handle(JNIEnv* e, JSContextRef context, jobject object, bool isType) {
  return JSObjectMake(context, isType ? typeClass : objectClass, new Ref{e->NewGlobalRef(object), isType, nullptr});
}

bool resolve(JNIEnv* e, JSContextRef context, Ref* ref, JSValueRef* exception) {
  if (ref->object) return true;
  const auto type = e->CallStaticObjectMethod(peachJava, typeMethod, ref->name);
  if (thrown(e, context, exception)) return false;
  ref->object = e->NewGlobalRef(type);
  e->DeleteLocalRef(type);
  return true;
}

// takes ownership of the local reference
JSValueRef toJS(JNIEnv* e, JSContextRef context, jobject value) {
  if (!value) return JSValueMakeNull(context);
  JSValueRef result;
  if (e->IsInstanceOf(value, stringType)) {
    result = jsString(e, context, static_cast<jstring>(value));
  } else if (e->IsInstanceOf(value, booleanType)) {
    result = JSValueMakeBoolean(context, e->CallBooleanMethod(value, booleanValue));
  } else if (e->IsInstanceOf(value, numberType)) {
    result = JSValueMakeNumber(context, e->CallDoubleMethod(value, doubleValue));
  } else if (e->IsInstanceOf(value, characterType)) {
    const auto text = static_cast<jstring>(e->CallObjectMethod(value, toStringMethod));
    result = jsString(e, context, text);
    e->DeleteLocalRef(text);
  } else if (e->IsInstanceOf(value, objectArrayType)) {
    const auto array = static_cast<jobjectArray>(value);
    const auto length = e->GetArrayLength(array);
    peach::jsc::HeldValues items(context, static_cast<size_t>(length));
    for (jsize i = 0; i < length; i++) items.add(toJS(e, context, e->GetObjectArrayElement(array, i)));
    result = JSObjectMakeArray(context, items.size(), items.data(), nullptr);
  } else {
    result = handle(e, context, value, false);
  }
  e->DeleteLocalRef(value);
  return result;
}

jobject toJava(JNIEnv* e, JSContextRef context, JSValueRef value, JSValueRef* exception) {
  switch (JSValueGetType(context, value)) {
    case kJSTypeUndefined:
    case kJSTypeNull:
      return nullptr;
    case kJSTypeBoolean:
      return e->CallStaticObjectMethod(booleanType, booleanOf, JSValueToBoolean(context, value));
    case kJSTypeNumber:
      return e->CallStaticObjectMethod(doubleType, doubleOf, JSValueToNumber(context, value, nullptr));
    case kJSTypeString: {
      const auto source = JSValueToStringCopy(context, value, exception);
      const auto result = javaString(e, source);
      JSStringRelease(source);
      return result;
    }
    case kJSTypeObject:
      break;
    default:
      *exception = error(context, "Java has no equivalent for this JavaScript value");
      return nullptr;
  }
  const auto object = JSValueToObject(context, value, exception);
  if (JSValueIsObjectOfClass(context, object, objectClass) || JSValueIsObjectOfClass(context, object, typeClass)) {
    const auto ref = static_cast<Ref*>(JSObjectGetPrivate(object));
    return resolve(e, context, ref, exception) ? e->NewLocalRef(ref->object) : nullptr;
  }
  if (JSValueIsArray(context, object)) {
    const auto lengthKey = JSStringCreateWithUTF8CString("length");
    const auto length = static_cast<jsize>(JSValueToNumber(context, JSObjectGetProperty(context, object, lengthKey, nullptr), nullptr));
    JSStringRelease(lengthKey);
    const auto array = e->NewObjectArray(length, objectType, nullptr);
    for (jsize i = 0; i < length; i++) {
      const auto item = toJava(e, context, JSObjectGetPropertyAtIndex(context, object, static_cast<unsigned>(i), nullptr), exception);
      if (*exception) return nullptr;
      e->SetObjectArrayElement(array, i, item);
      e->DeleteLocalRef(item);
    }
    return array;
  }
  // a function or an object of methods implements the Java interface it is passed as
  const auto id = nextCallback++;
  JSValueProtect(context, object);
  callbacks.emplace(id, object);
  return e->NewObject(callbackType, callbackInit, id);
}

jobjectArray arguments(JNIEnv* e, JSContextRef context, size_t count, const JSValueRef* values, JSValueRef* exception) {
  const auto array = e->NewObjectArray(static_cast<jsize>(count), objectType, nullptr);
  for (size_t i = 0; i < count; i++) {
    const auto item = toJava(e, context, values[i], exception);
    if (*exception) return nullptr;
    e->SetObjectArrayElement(array, static_cast<jsize>(i), item);
    e->DeleteLocalRef(item);
  }
  return array;
}

// the owning class for a static member, or the receiver for an instance member
struct Owner {
  jobject type;
  jobject target;
};

Owner owner(jobject object, bool isType) {
  return isType ? Owner{object, nullptr} : Owner{nullptr, object};
}

JSValueRef callMember(JSContextRef context, jobject object, bool isType, jstring name, size_t count,
                      const JSValueRef* values, JSValueRef* exception) {
  const auto e = env();
  drain(e, context);
  const auto array = arguments(e, context, count, values, exception);
  if (*exception) return nullptr;
  const auto [type, target] = owner(object, isType);
  depth++;
  const auto result = e->CallStaticObjectMethod(peachJava, callMethod, type, target, name, array);
  depth--;
  e->DeleteLocalRef(array);
  if (thrown(e, context, exception)) return nullptr;
  return toJS(e, context, result);
}

JSValueRef getProperty(JSContextRef context, JSObjectRef object, JSStringRef property, JSValueRef* exception) {
  const auto ref = static_cast<Ref*>(JSObjectGetPrivate(object));
  const auto e = env();
  if (!resolve(e, context, ref, exception)) return JSValueMakeUndefined(context);
  const auto name = javaString(e, property);
  const auto [type, target] = owner(ref->object, ref->isType);
  const auto kind = e->CallStaticIntMethod(peachJava, kindMethod, type, target, name);
  JSValueRef result = nullptr;
  if (thrown(e, context, exception)) {
    result = JSValueMakeUndefined(context);
  } else if (kind == 1) {
    result = JSObjectMake(context, methodClass, new Bound{e->NewGlobalRef(ref->object), ref->isType,
                                                          static_cast<jstring>(e->NewGlobalRef(name))});
  } else if (kind == 2) {
    const auto value = e->CallStaticObjectMethod(peachJava, getMethod, type, target, name);
    result = thrown(e, context, exception) ? JSValueMakeUndefined(context) : toJS(e, context, value);
  }
  e->DeleteLocalRef(name);
  return result;
}

bool setProperty(JSContextRef context, JSObjectRef object, JSStringRef property, JSValueRef value, JSValueRef* exception) {
  const auto ref = static_cast<Ref*>(JSObjectGetPrivate(object));
  const auto e = env();
  if (!resolve(e, context, ref, exception)) return true;
  const auto name = javaString(e, property);
  const auto [type, target] = owner(ref->object, ref->isType);
  bool handled = false;
  if (e->CallStaticIntMethod(peachJava, kindMethod, type, target, name) == 2) {
    handled = true;
    const auto converted = toJava(e, context, value, exception);
    if (!*exception) {
      e->CallStaticVoidMethod(peachJava, setMethod, type, target, name, converted);
      thrown(e, context, exception);
    }
    e->DeleteLocalRef(converted);
  }
  e->ExceptionClear();
  e->DeleteLocalRef(name);
  return handled;
}

void finalizeRef(JSObjectRef object) {
  const auto ref = static_cast<Ref*>(JSObjectGetPrivate(object));
  if (ref->object) release(ref->object);
  if (ref->name) release(ref->name);
  delete ref;
}

JSValueRef callBound(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count, const JSValueRef* values,
                     JSValueRef* exception) {
  const auto bound = static_cast<Bound*>(JSObjectGetPrivate(function));
  return callMember(context, bound->owner, bound->isType, bound->name, count, values, exception);
}

void finalizeBound(JSObjectRef object) {
  const auto bound = static_cast<Bound*>(JSObjectGetPrivate(object));
  release(bound->owner);
  release(bound->name);
  delete bound;
}

JSObjectRef construct(JSContextRef context, JSObjectRef constructor, size_t count, const JSValueRef* values,
                      JSValueRef* exception) {
  const auto ref = static_cast<Ref*>(JSObjectGetPrivate(constructor));
  const auto e = env();
  drain(e, context);
  if (!resolve(e, context, ref, exception)) return nullptr;
  const auto array = arguments(e, context, count, values, exception);
  if (*exception) return nullptr;
  depth++;
  const auto result = e->CallStaticObjectMethod(peachJava, constructMethod, ref->object, array);
  depth--;
  e->DeleteLocalRef(array);
  if (thrown(e, context, exception)) return nullptr;
  const auto object = handle(e, context, result, false);
  e->DeleteLocalRef(result);
  return object;
}

bool hasInstance(JSContextRef context, JSObjectRef constructor, JSValueRef value, JSValueRef* exception) {
  const auto e = env();
  const auto type = static_cast<Ref*>(JSObjectGetPrivate(constructor));
  if (!JSValueIsObjectOfClass(context, value, objectClass) || !resolve(e, context, type, exception)) return false;
  const auto object = static_cast<Ref*>(JSObjectGetPrivate(JSValueToObject(context, value, nullptr)))->object;
  return e->IsInstanceOf(object, static_cast<jclass>(type->object));
}

JSValueRef typeOf(JSContextRef context, JSObjectRef, JSObjectRef, size_t count, const JSValueRef* values,
                  JSValueRef* exception) {
  const auto e = env();
  drain(e, context);
  if (!count || !JSValueIsString(context, values[0])) {
    *exception = error(context, "a Java class name is required");
    return nullptr;
  }
  const auto source = JSValueToStringCopy(context, values[0], exception);
  const auto name = javaString(e, source);
  JSStringRelease(source);
  const auto result = JSObjectMake(context, typeClass, new Ref{nullptr, true, static_cast<jstring>(e->NewGlobalRef(name))});
  e->DeleteLocalRef(name);
  return result;
}

// extend(type, methods, names, arguments) builds a subclass whose overrides call methods
JSValueRef extend(JSContextRef context, JSObjectRef, JSObjectRef, size_t count, const JSValueRef* values,
                  JSValueRef* exception) {
  const auto e = env();
  drain(e, context);
  if (count < 4 || !JSValueIsObjectOfClass(context, values[0], typeClass) || !JSValueIsObject(context, values[1]) ||
      JSValueIsObjectOfClass(context, values[1], objectClass) || !JSValueIsArray(context, values[2]) ||
      !JSValueIsArray(context, values[3])) {
    *exception = error(context, "extend takes a Java class and an object of methods");
    return nullptr;
  }
  const auto type = static_cast<Ref*>(JSObjectGetPrivate(JSValueToObject(context, values[0], nullptr)));
  if (!resolve(e, context, type, exception)) return nullptr;
  const auto callback = toJava(e, context, values[1], exception);
  const auto names = *exception ? nullptr : toJava(e, context, values[2], exception);
  const auto arguments = *exception ? nullptr : toJava(e, context, values[3], exception);
  JSValueRef result = nullptr;
  if (!*exception) {
    depth++;
    const auto object = e->CallStaticObjectMethod(peachJava, extendMethod, type->object, callback, names, arguments);
    depth--;
    if (!thrown(e, context, exception)) result = toJS(e, context, object);
  }
  e->DeleteLocalRef(callback);
  e->DeleteLocalRef(names);
  e->DeleteLocalRef(arguments);
  return result;
}

JSValueRef activity(JSContextRef context, JSObjectRef, JSObjectRef, size_t, const JSValueRef*, JSValueRef*) {
  const auto object = host.activity(host.user);
  return object ? handle(env(), context, object, false) : JSValueMakeNull(context);
}

jclass global(JNIEnv* e, jobject loader, jmethodID load, const char* name) {
  const auto binary = e->NewStringUTF(name);
  const auto type = e->CallObjectMethod(loader, load, binary);
  e->DeleteLocalRef(binary);
  const auto result = static_cast<jclass>(e->NewGlobalRef(type));
  e->DeleteLocalRef(type);
  return result;
}

jobject invokeCallback(JNIEnv* e, jclass, jlong id, jobject self, jstring method, jobjectArray values) {
  const auto context = host.context;
  const JscApiLock lock(context);
  const auto found = callbacks.find(id);
  if (found == callbacks.end()) return nullptr;
  JSObjectRef function = found->second;
  JSObjectRef receiver = nullptr;
  if (!JSObjectIsFunction(context, function)) {
    const auto chars = e->GetStringChars(method, nullptr);
    const auto key = JSStringCreateWithCharacters(chars, e->GetStringLength(method));
    e->ReleaseStringChars(method, chars);
    const auto member = JSObjectGetProperty(context, function, key, nullptr);
    JSStringRelease(key);
    if (!JSValueIsObject(context, member)) return nullptr;
    receiver = self ? handle(e, context, self, false) : function;
    function = JSValueToObject(context, member, nullptr);
    if (!JSObjectIsFunction(context, function)) return nullptr;
  }
  const auto length = e->GetArrayLength(values);
  peach::jsc::HeldValues items(context, static_cast<size_t>(length));
  for (jsize i = 0; i < length; i++) items.add(toJS(e, context, e->GetObjectArrayElement(values, i)));
  JSValueRef exception = nullptr;
  const auto result = JSObjectCallAsFunction(context, function, receiver, items.size(), items.data(), &exception);
  jobject converted = nullptr;
  if (!exception) converted = toJava(e, context, result, &exception);
  if (exception) host.report(host.user, exception);
  if (!depth) host.turn(host.user);
  return converted;
}

void releaseCallback(JNIEnv*, jclass, jlong id) {
  const std::lock_guard lock(releasedMutex);
  releasedCallbacks.push_back(id);
}

JSClassRef makeClass(JSClassDefinition definition) {
  return JSClassCreate(&definition);
}
} // namespace

void install(JNIEnv* e, const Host& next) {
  host = next;
  if (!peachJava) {
    // the runtime starts inside a call from the app's own classes, so FindClass reaches
    // their loader whether an activity or a headless background job started it
    const auto ownType = e->FindClass("dev/peach/core/PeachJava");
    const auto loaderOf = e->GetMethodID(e->FindClass("java/lang/Class"), "getClassLoader", "()Ljava/lang/ClassLoader;");
    const auto loader = e->CallObjectMethod(ownType, loaderOf);
    const auto load = e->GetMethodID(e->FindClass("java/lang/ClassLoader"), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    peachJava = global(e, loader, load, "dev.peach.core.PeachJava");
    callbackType = global(e, loader, load, "dev.peach.core.PeachJava$Callback");
    stringType = global(e, loader, load, "java.lang.String");
    booleanType = global(e, loader, load, "java.lang.Boolean");
    doubleType = global(e, loader, load, "java.lang.Double");
    numberType = global(e, loader, load, "java.lang.Number");
    characterType = global(e, loader, load, "java.lang.Character");
    objectArrayType = global(e, loader, load, "[Ljava.lang.Object;");
    objectType = global(e, loader, load, "java.lang.Object");
    e->DeleteLocalRef(loader);
    e->DeleteLocalRef(ownType);
    typeMethod = e->GetStaticMethodID(peachJava, "type", "(Ljava/lang/String;)Ljava/lang/Class;");
    kindMethod = e->GetStaticMethodID(peachJava, "kind", "(Ljava/lang/Class;Ljava/lang/Object;Ljava/lang/String;)I");
    callMethod = e->GetStaticMethodID(peachJava, "call",
                                      "(Ljava/lang/Class;Ljava/lang/Object;Ljava/lang/String;[Ljava/lang/Object;)Ljava/lang/Object;");
    constructMethod = e->GetStaticMethodID(peachJava, "construct", "(Ljava/lang/Class;[Ljava/lang/Object;)Ljava/lang/Object;");
    extendMethod = e->GetStaticMethodID(peachJava, "extend",
                                        "(Ljava/lang/Class;Ldev/peach/core/PeachJava$Callback;[Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;");
    getMethod = e->GetStaticMethodID(peachJava, "get", "(Ljava/lang/Class;Ljava/lang/Object;Ljava/lang/String;)Ljava/lang/Object;");
    setMethod = e->GetStaticMethodID(peachJava, "set", "(Ljava/lang/Class;Ljava/lang/Object;Ljava/lang/String;Ljava/lang/Object;)V");
    callbackInit = e->GetMethodID(callbackType, "<init>", "(J)V");
    booleanOf = e->GetStaticMethodID(booleanType, "valueOf", "(Z)Ljava/lang/Boolean;");
    doubleOf = e->GetStaticMethodID(doubleType, "valueOf", "(D)Ljava/lang/Double;");
    booleanValue = e->GetMethodID(booleanType, "booleanValue", "()Z");
    doubleValue = e->GetMethodID(numberType, "doubleValue", "()D");
    toStringMethod = e->GetMethodID(objectType, "toString", "()Ljava/lang/String;");
    const JNINativeMethod natives[] = {
      {const_cast<char*>("invokeCallback"), const_cast<char*>("(JLjava/lang/Object;Ljava/lang/String;[Ljava/lang/Object;)Ljava/lang/Object;"),
       reinterpret_cast<void*>(invokeCallback)},
      {const_cast<char*>("releaseCallback"), const_cast<char*>("(J)V"), reinterpret_cast<void*>(releaseCallback)},
    };
    e->RegisterNatives(peachJava, natives, 2);

    JSClassDefinition object = kJSClassDefinitionEmpty;
    object.className = "JavaObject";
    object.getProperty = getProperty;
    object.setProperty = setProperty;
    object.finalize = finalizeRef;
    objectClass = makeClass(object);
    JSClassDefinition type = object;
    type.className = "JavaClass";
    type.callAsConstructor = construct;
    type.hasInstance = hasInstance;
    typeClass = makeClass(type);
    JSClassDefinition method = kJSClassDefinitionEmpty;
    method.className = "JavaMethod";
    method.callAsFunction = callBound;
    method.finalize = finalizeBound;
    methodClass = makeClass(method);
  }
  const auto context = host.context;
  const auto java = JSObjectMake(context, nullptr, nullptr);
  const auto define = [&](const char* name, JSObjectCallAsFunctionCallback callback) {
    const auto key = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(context, java, key, JSObjectMakeFunctionWithCallback(context, key, callback),
                        kJSPropertyAttributeReadOnly, nullptr);
    JSStringRelease(key);
  };
  define("type", typeOf);
  define("activity", activity);
  define("extend", extend);
  const auto key = JSStringCreateWithUTF8CString("__oneJava");
  JSObjectSetProperty(context, JSContextGetGlobalObject(context), key, java, kJSPropertyAttributeDontEnum, nullptr);
  JSStringRelease(key);
}
} // namespace peach::java
