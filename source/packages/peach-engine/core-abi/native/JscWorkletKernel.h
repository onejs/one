#pragma once
#include "../../native/animation/kernel_worklet.h"
#include <JavaScriptCore/JavaScript.h>
#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace peach_worklet_jsc {
struct OwnedKeyString {
  JSStringRef ref = nullptr;
  OwnedKeyString() = default;
  explicit OwnedKeyString(JSStringRef r) : ref(r) {}
  OwnedKeyString(const OwnedKeyString&) = delete;
  OwnedKeyString& operator=(const OwnedKeyString&) = delete;
  OwnedKeyString(OwnedKeyString&& o) noexcept : ref(o.ref) { o.ref = nullptr; }
  ~OwnedKeyString() { if (ref) JSStringRelease(ref); }
};
struct TransparentStringHash {
  using is_transparent = void;
  size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
  size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
};
// cache frequent property name JSStringRefs per thread to avoid per-access UTF-8 conversion
inline JSStringRef cachedPropertyKey(const char* key, bool& owned) {
  static constexpr size_t kMaxCachedKeys = 256;
  thread_local std::unordered_map<std::string, OwnedKeyString, TransparentStringHash, std::equal_to<>> cache;
  const std::string_view sv(key);
  if (const auto it = cache.find(sv); it != cache.end()) {
    owned = false;
    return it->second.ref;
  }
  JSStringRef created = JSStringCreateWithUTF8CString(key);
  if (cache.size() < kMaxCachedKeys) {
    cache.emplace(std::string(sv), OwnedKeyString(created));
    owned = false;
    return created;
  }
  owned = true;
  return created;
}
struct Host;
struct Value {
  Host* host;
  JSValueRef ref;
  Value operator[](const char* key) const;
  Value operator[](unsigned key) const;
  Value operator[](int key) const { return (*this)[unsigned(key)]; }
  Value operator[](Value key) const;
  bool operator==(Value other) const;
};
struct Host {
  using Value = peach_worklet_jsc::Value;
  JSContextRef context;
  JSValueRef* exception;
  JSValueRef undefinedRef;
  std::vector<JSValueRef> roots;
  Host(JSContextRef context, JSValueRef* exception)
      : context(context), exception(exception), undefinedRef(JSValueMakeUndefined(context)) {}
  ~Host() { for (auto root : roots) JSValueUnprotect(context, root); }
  Value hold(JSValueRef ref) {
    if (!ref || ref == undefinedRef) return undefined();
    // numbers, booleans, null, and undefined are immediate JSC values that never need GC roots
    if (!JSValueIsNumber(context, ref) && !JSValueIsBoolean(context, ref) &&
        !JSValueIsNull(context, ref) && !JSValueIsUndefined(context, ref)) {
      JSValueProtect(context, ref);
      roots.push_back(ref);
    }
    return {this, ref};
  }
  Value undefined() { return {this, undefinedRef}; }
  Value array() { return *exception ? undefined() : hold(JSObjectMakeArray(context, 0, nullptr, exception)); }
  Value value(Value input) { return input; }
  Value value(double input) { return {this, JSValueMakeNumber(context, input)}; }
  Value value(const char* input) {
    auto string = JSStringCreateWithUTF8CString(input);
    auto result = hold(JSValueMakeString(context, string));
    JSStringRelease(string);
    return result;
  }
  bool isNull(Value input) { return JSValueIsNull(context, input.ref); }
  bool isUndefined(Value input) { return JSValueIsUndefined(context, input.ref); }
  bool isString(Value input) { return JSValueIsString(context, input.ref); }
  double number(Value input) { return *exception ? 0 : JSValueToNumber(context, input.ref, exception); }
  std::string string(Value input) {
    if (*exception) return {};
    auto source = JSValueToStringCopy(context, input.ref, exception);
    if (!source) return {};
    std::string result(JSStringGetMaximumUTF8CStringSize(source), '\0');
    const auto size = JSStringGetUTF8CString(source, result.data(), result.size());
    result.resize(size ? size - 1 : 0);
    JSStringRelease(source);
    return result;
  }
  Value get(Value input, Value key) {
    if (*exception) return undefined();
    auto object = JSValueToObject(context, input.ref, exception);
    if (!object) return undefined();
    return hold(JSObjectGetPropertyForKey(context, object, key.ref, exception));
  }
  Value get(Value input, const char* key) {
    if (*exception) return undefined();
    auto object = JSValueToObject(context, input.ref, exception);
    if (!object) return undefined();
    bool owned = false;
    auto name = cachedPropertyKey(key, owned);
    auto result = JSObjectGetProperty(context, object, name, exception);
    if (owned) JSStringRelease(name);
    return hold(result);
  }
  Value get(Value input, unsigned index) {
    if (index == std::numeric_limits<unsigned>::max()) return get(input, value(double(index)));
    if (*exception) return undefined();
    auto object = JSValueToObject(context, input.ref, exception);
    if (!object) return undefined();
    return hold(JSObjectGetPropertyAtIndex(context, object, index, exception));
  }
  template<class... Args> Value call(Value input, const char* name, Args... args) {
    auto method = get(input, name);
    if (*exception) return undefined();
    auto object = JSValueToObject(context, input.ref, exception);
    auto function = JSValueToObject(context, method.ref, exception);
    if (!function || *exception) return undefined();
    const std::array<JSValueRef, sizeof...(Args)> arguments{value(args).ref...};
    return hold(JSObjectCallAsFunction(context, function, object, arguments.size(), arguments.data(), exception));
  }
};
inline Value Value::operator[](const char* key) const { return host->get(*this, key); }
inline Value Value::operator[](unsigned key) const { return host->get(*this, key); }
inline Value Value::operator[](Value key) const { return host->get(*this, key); }
inline bool Value::operator==(Value other) const { return JSValueIsStrictEqual(host->context, ref, other.ref); }
inline JSValueRef lower(JSContextRef context, const JSValueRef args[], JSValueRef* exception) {
  Host host(context, exception);
  return peach_kernel_worklet::lower(host, host.hold(args[1]), host.hold(args[2]), host.hold(args[3])).ref;
}
}
