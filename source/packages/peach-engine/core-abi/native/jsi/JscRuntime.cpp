#include "JscRuntime.h"
#include "../BridgeWatch.h"
#include "../JscApiLock.h"
#include <algorithm>
#include <array>
#include <atomic>
#ifndef __APPLE__
#include <unistd.h>
#else
#include <pthread.h>
#endif
#include <memory>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
#include <cstring>
#include <limits>
#include <stdexcept>

namespace peach {
namespace {
static_assert(sizeof(JSChar) == sizeof(uint16_t), "JSChar must be 16-bit");

bool isNonNulAscii(const char* bytes, size_t length) {
  size_t i = 0;
#if defined(__aarch64__)
  const auto* u8 = reinterpret_cast<const uint8_t*>(bytes);
  const uint8x16_t msbMask = vdupq_n_u8(0x80);
  uint8x16_t anyInvalid = vdupq_n_u8(0);
  for (; i + 16 <= length; i += 16) {
    const uint8x16_t v = vld1q_u8(u8 + i);
    anyInvalid = vorrq_u8(anyInvalid, vandq_u8(v, msbMask));
    anyInvalid = vorrq_u8(anyInvalid, vceqzq_u8(v));
  }
  if (vmaxvq_u8(anyInvalid) != 0) return false;
#endif
  for (; i < length; ++i) {
    const uint8_t b = static_cast<uint8_t>(bytes[i]);
    if (b == 0 || b >= 0x80) return false;
  }
  return true;
}

bool decodeUtf8ToUtf16(const char* bytes, size_t length, JSChar* dst, size_t& outLen) {
  const auto* u8 = reinterpret_cast<const uint8_t*>(bytes);
  size_t i = 0, o = 0;
#if defined(__aarch64__)
  const uint8x16_t msb = vdupq_n_u8(0x80);
#endif
  while (i < length) {
#if defined(__aarch64__)
    while (i + 16 <= length) {
      const uint8x16_t v = vld1q_u8(u8 + i);
      if (vmaxvq_u8(vandq_u8(v, msb)) != 0) break;
      vst1q_u16(reinterpret_cast<uint16_t*>(dst + o), vmovl_u8(vget_low_u8(v)));
      vst1q_u16(reinterpret_cast<uint16_t*>(dst + o + 8), vmovl_high_u8(v));
      i += 16;
      o += 16;
    }
#endif
    if (i >= length) break;
    const uint8_t b0 = u8[i];
    if (b0 < 0x80) {
      dst[o++] = b0;
      ++i;
    } else if ((b0 & 0xE0) == 0xC0) {
      if (i + 1 >= length) return false;
      const uint8_t b1 = u8[i + 1];
      if ((b1 & 0xC0) != 0x80) return false;
      const uint32_t cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
      if (cp < 0x80) return false;
      dst[o++] = static_cast<JSChar>(cp);
      i += 2;
    } else if ((b0 & 0xF0) == 0xE0) {
      if (i + 2 >= length) return false;
      const uint8_t b1 = u8[i + 1], b2 = u8[i + 2];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) return false;
      const uint32_t cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
      if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
      dst[o++] = static_cast<JSChar>(cp);
      i += 3;
    } else if ((b0 & 0xF8) == 0xF0) {
      if (i + 3 >= length) return false;
      const uint8_t b1 = u8[i + 1], b2 = u8[i + 2], b3 = u8[i + 3];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) return false;
      const uint32_t cp = ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
      if (cp < 0x10000 || cp > 0x10FFFF) return false;
      const uint32_t adj = cp - 0x10000;
      dst[o++] = static_cast<JSChar>(0xD800 | (adj >> 10));
      dst[o++] = static_cast<JSChar>(0xDC00 | (adj & 0x3FF));
      i += 4;
    } else {
      return false;
    }
  }
  outLen = o;
  return true;
}

size_t utf16ToUtf8Length(const JSChar* chars, size_t start, size_t units) {
  size_t length = 0;
  size_t i = start;
#if defined(__aarch64__)
  const auto* u16 = reinterpret_cast<const uint16_t*>(chars);
  for (; i + 16 < units; i += 16) {
    const auto lo = vld1q_u16(u16 + i);
    const auto hi = vld1q_u16(u16 + i + 8);
    length += 16;
    if (vmaxvq_u16(vorrq_u16(lo, hi)) < 0x80) continue;
    const auto extra = [](uint16x8_t code, uint16x8_t next) {
      // comparisons yield -1. count three bytes per surrogate, less two at each pair start.
      const auto high = vceqq_u16(vshrq_n_u16(code, 10), vdupq_n_u16(0xD800 >> 10));
      const auto low = vceqq_u16(vshrq_n_u16(next, 10), vdupq_n_u16(0xDC00 >> 10));
      const auto bytes = vaddq_u16(vcgeq_u16(code, vdupq_n_u16(0x80)), vcgeq_u16(code, vdupq_n_u16(0x800)));
      return vsubq_u16(vshlq_n_u16(vandq_u16(high, low), 1), bytes);
    };
    length += vaddvq_u16(vaddq_u16(extra(lo, vextq_u16(lo, hi, 1)), extra(hi, vld1q_u16(u16 + i + 9))));
  }
#endif
  while (i < units) {
#if !defined(__aarch64__)
    while (i + 4 <= units) {
      if (((chars[i] | chars[i + 1] | chars[i + 2] | chars[i + 3]) & 0xFF80u) != 0) break;
      length += 4;
      i += 4;
    }
    if (i >= units) break;
#endif
    const uint16_t code = chars[i++];
    if (code < 0x80) {
      length += 1;
    } else if (code < 0x800) {
      length += 2;
    } else if (code >= 0xD800 && code <= 0xDBFF && i < units &&
               chars[i] >= 0xDC00 && chars[i] <= 0xDFFF) {
      length += 4;
      ++i;
    } else {
      length += 3;
    }
  }
  return length;
}

void encodeUtf16AsUtf8(const JSChar* chars, size_t start, size_t units, char* out) {
  size_t i = start;
#if defined(__aarch64__)
  const auto* u16 = reinterpret_cast<const uint16_t*>(chars);
  const uint16x8_t highMask = vdupq_n_u16(0xFF80);
#endif
  while (i < units) {
#if defined(__aarch64__)
    while (i + 16 <= units) {
      const uint16x8_t lo = vld1q_u16(u16 + i);
      const uint16x8_t hi = vld1q_u16(u16 + i + 8);
      if (vmaxvq_u16(vandq_u16(vorrq_u16(lo, hi), highMask)) != 0) break;
      vst1q_u8(reinterpret_cast<uint8_t*>(out), vcombine_u8(vmovn_u16(lo), vmovn_u16(hi)));
      out += 16;
      i += 16;
    }
#else
    while (i + 4 <= units) {
      const uint16_t c0 = chars[i];
      const uint16_t c1 = chars[i + 1];
      const uint16_t c2 = chars[i + 2];
      const uint16_t c3 = chars[i + 3];
      if (((c0 | c1 | c2 | c3) & 0xFF80u) != 0) break;
      out[0] = static_cast<char>(c0);
      out[1] = static_cast<char>(c1);
      out[2] = static_cast<char>(c2);
      out[3] = static_cast<char>(c3);
      out += 4;
      i += 4;
    }
#endif
    if (i >= units) break;
    uint32_t cp = chars[i++];
    if (cp < 0x80) {
      *out++ = static_cast<char>(cp);
      while (i < units && chars[i] < 0x80) *out++ = static_cast<char>(chars[i++]);
    } else if (cp < 0x800) {
      *out++ = static_cast<char>(0xC0 | (cp >> 6));
      *out++ = static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp >= 0xD800 && cp <= 0xDBFF && i < units &&
               chars[i] >= 0xDC00 && chars[i] <= 0xDFFF) {
      cp = 0x10000 + (((cp - 0xD800) << 10) | (chars[i++] - 0xDC00));
      *out++ = static_cast<char>(0xF0 | (cp >> 18));
      *out++ = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      *out++ = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      *out++ = static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      *out++ = static_cast<char>(0xE0 | (cp >> 12));
      *out++ = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      *out++ = static_cast<char>(0x80 | (cp & 0x3F));
    }
  }
}
}
struct JscRuntime::Context {
  explicit Context(JSGlobalContextRef ref) : ref(JSGlobalContextRetain(ref)) {}
  ~Context() { JSGlobalContextRelease(ref); }
  JSGlobalContextRef ref;
  JscRuntime* runtime = nullptr;
  std::unordered_set<Native*> natives;
};
struct JscRuntime::Value : PointerValue {
  Value(std::shared_ptr<Context> context, JSValueRef ref) : context(std::move(context)), ref(ref) {
    JSValueProtect(this->context->ref, ref);
  }
  Value* retain() noexcept {
    owners.fetch_add(1, std::memory_order_relaxed);
    return this;
  }
  void invalidate() noexcept override {
    if (owners.fetch_sub(1, std::memory_order_acq_rel) != 1) return;
    JSValueUnprotect(context->ref, ref);
    delete this;
  }
  std::shared_ptr<Context> context;
  JSValueRef ref;
  std::atomic_uint owners{1};
};
struct JscRuntime::Native {
  std::weak_ptr<Context> context;
  JSObjectRef object = nullptr;
  std::shared_ptr<jsi::NativeState> state;
  std::shared_ptr<jsi::HostObject> host;
  jsi::HostFunctionType function;
  std::string name;
  unsigned parameterCount = 0;
  ~Native() { if (auto owner = context.lock()) owner->natives.erase(this); }
};
struct JscRuntime::Prepared : jsi::PreparedJavaScript {
  std::shared_ptr<const jsi::Buffer> source;
  std::string url;
};

JscRuntime::JscRuntime(JSGlobalContextRef context, std::function<void()> runTasks)
  : context_(std::make_shared<Context>(context)), runTasks_(std::move(runTasks)) {
#ifndef __APPLE__
  if (gettid() != getpid()) throw std::logic_error("the native JSI runtime requires the main thread");
#else
  if (!pthread_main_np()) throw std::logic_error("the native JSI runtime requires the main thread");
#endif
  context_->runtime = this;
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.finalize = finalize;
  nativeClass_ = JSClassCreate(&definition);
  definition.className = "NativeHostObject";
  definition.getProperty = getHost;
  definition.setProperty = setHost;
  definition.getPropertyNames = namesHost;
  objectClass_ = JSClassCreate(&definition);
  definition = kJSClassDefinitionEmpty;
  definition.className = "NativeHostFunction";
  definition.finalize = finalize;
  definition.callAsFunction = callHost;
  functionClass_ = JSClassCreate(&definition);
  const auto root = [&](JSValueRef value) {
    JSValueProtect(context, value);
    return object(value);
  };
  const auto global = JSContextGetGlobalObject(context);
  JSValueRef error = nullptr;
  const auto weakMap = object(property(global, string("WeakMap", 7)));
  const auto states = JSObjectCallAsConstructor(context, weakMap, 0, nullptr, &error);
  check(error);
  states_ = root(states);
  weakRef_ = root(property(global, string("WeakRef", 7)));
  const auto function = object(property(global, string("Function", 8)));
  const auto functionPrototype = object(property(function, string("prototype", 9)));
  functionCall_ = root(property(functionPrototype, string("call", 4)));
  const auto promise = object(property(global, string("Promise", 7)));
  promise_ = root(invoke(object(property(promise, string("resolve", 7))), promise, {}));
  enqueue_ = root(property(promise_, string("then", 4)));
  bigInt_ = root(property(global, string("BigInt", 6)));
  arrayLength_ = JSStringCreateWithUTF8CString("length");
  functionName_ = JSStringCreateWithUTF8CString("name");
  stateGet_ = JSStringCreateWithUTF8CString("get");
  stateSet_ = JSStringCreateWithUTF8CString("set");
  weakDeref_ = JSStringCreateWithUTF8CString("deref");
}
JscRuntime::~JscRuntime() {
  std::vector<Native*> natives(context_->natives.begin(), context_->natives.end());
  for (auto* item : natives) JSValueProtect(context_->ref, item->object);
  for (auto* item : natives) item->state.reset();
  for (auto* item : natives) { item->function = {}; item->host.reset(); }
  context_->runtime = nullptr;
  for (auto* item : natives) JSValueUnprotect(context_->ref, item->object);
  for (auto item : {states_, weakRef_, functionCall_, promise_, enqueue_, bigInt_}) JSValueUnprotect(context_->ref, item);
  for (auto name : {arrayLength_, functionName_, stateGet_, stateSet_, weakDeref_}) JSStringRelease(name);
  JSClassRelease(nativeClass_);
  JSClassRelease(objectClass_);
  JSClassRelease(functionClass_);
}
JscRuntime::Value* JscRuntime::protect(JSValueRef ref) const { return new Value(context_, ref); }
JSValueRef JscRuntime::ref(const jsi::Pointer& pointer) const {
  return static_cast<const Value*>(getPointerValue(pointer))->ref;
}
JSObjectRef JscRuntime::object(const jsi::Object& target) const { return const_cast<JSObjectRef>(ref(target)); }
JSObjectRef JscRuntime::object(JSValueRef ref) const {
  JSValueRef error = nullptr;
  JSObjectRef result = JSValueToObject(context_->ref, ref, &error);
  check(error);
  return result;
}
JSValueRef JscRuntime::ref(const jsi::Value& value) const {
  auto context = context_->ref;
  if (value.isUndefined()) return JSValueMakeUndefined(context);
  if (value.isNull()) return JSValueMakeNull(context);
  if (value.isBool()) return JSValueMakeBoolean(context, value.getBool());
  if (value.isNumber()) return JSValueMakeNumber(context, value.getNumber());
  return static_cast<const Value*>(getPointerValue(value))->ref;
}
jsi::Value JscRuntime::value(JSValueRef value) {
  auto context = context_->ref;
  switch (JSValueGetType(context, value)) {
    case kJSTypeUndefined: return jsi::Value::undefined();
    case kJSTypeNull: return jsi::Value::null();
    case kJSTypeBoolean: return jsi::Value(JSValueToBoolean(context, value));
    case kJSTypeNumber: return jsi::Value(JSValueToNumber(context, value, nullptr));
    case kJSTypeString: return make<jsi::String>(protect(value));
    case kJSTypeSymbol: return make<jsi::Symbol>(protect(value));
    case kJSTypeBigInt: return make<jsi::BigInt>(protect(value));
    case kJSTypeObject: break;
  }
  return make<jsi::Object>(protect(value));
}
void JscRuntime::check(JSValueRef error) const {
  if (error) throw jsi::JSError(*const_cast<JscRuntime*>(this), const_cast<JscRuntime*>(this)->value(error));
}
JSStringRef JscRuntime::copyString(const char* bytes, size_t length) const {
  const bridge_watch::Conversion conversion("jsi.fromUtf8", length);
  if (length == 0) return JSStringCreateWithCharacters(nullptr, 0);
  if (isNonNulAscii(bytes, length)) {
    if (length < 1024) {
      char stackBuffer[1024];
      std::memcpy(stackBuffer, bytes, length);
      stackBuffer[length] = '\0';
      return JSStringCreateWithUTF8CString(stackBuffer);
    }
    const std::string copy(bytes, length);
    return JSStringCreateWithUTF8CString(copy.c_str());
  }
  JSChar stackBuf[1024];
  std::unique_ptr<JSChar[]> heapBuf;
  JSChar* dst = stackBuf;
  if (length > std::size(stackBuf)) {
    heapBuf.reset(new JSChar[length]);
    dst = heapBuf.get();
  }
  size_t units = 0;
  if (!decodeUtf8ToUtf16(bytes, length, dst, units))
    throw std::invalid_argument("invalid UTF-8 string");
  return JSStringCreateWithCharacters(dst, units);
}
JSValueRef JscRuntime::string(const char* bytes, size_t length) const {
  const auto text = copyString(bytes, length);
  JSValueRef result = JSValueMakeString(context_->ref, text);
  JSStringRelease(text);
  return result;
}
jsi::Value JscRuntime::createValueFromJsonUtf8(const uint8_t* bytes, size_t length) {
  const auto text = copyString(reinterpret_cast<const char*>(bytes), length);
  const auto parsed = JSValueMakeFromJSONString(context_->ref, text);
  JSStringRelease(text);
  if (parsed) return value(parsed);
  // the c api returns no exception; preserve the parser's syntax error details.
  return jsi::Runtime::createValueFromJsonUtf8(bytes, length);
}
std::string JscRuntime::string(JSValueRef value) const {
  bridge_watch::Conversion conversion("jsi.toUtf8");
  JSValueRef error = nullptr;
  JSStringRef text = JSValueToStringCopy(context_->ref, value, &error);
  check(error);
  if (!text) return {};
  struct StringGuard {
    JSStringRef ref;
    ~StringGuard() { JSStringRelease(ref); }
  } guard{text};
  const JSChar* chars = JSStringGetCharactersPtr(text);
  const size_t units = JSStringGetLength(text);
  conversion.setBytes(units);
  if (chars) {
    if (units == 0) return {};
    std::string result(units, '\0');
    char* dst = result.data();
    size_t i = 0;
#if defined(__aarch64__)
    const auto* u16 = reinterpret_cast<const uint16_t*>(chars);
    const uint16x8_t highMask = vdupq_n_u16(0xFF80);
    while (i + 16 <= units) {
      const uint16x8_t lo = vld1q_u16(u16 + i);
      const uint16x8_t hi = vld1q_u16(u16 + i + 8);
      if (vmaxvq_u16(vandq_u16(vorrq_u16(lo, hi), highMask)) != 0) break;
      vst1q_u8(reinterpret_cast<uint8_t*>(dst + i), vcombine_u8(vmovn_u16(lo), vmovn_u16(hi)));
      i += 16;
    }
#else
    while (i + 4 <= units) {
      const uint16_t c0 = chars[i];
      const uint16_t c1 = chars[i + 1];
      const uint16_t c2 = chars[i + 2];
      const uint16_t c3 = chars[i + 3];
      if (((c0 | c1 | c2 | c3) & 0xFF80u) != 0) break;
      dst[i] = static_cast<char>(c0);
      dst[i + 1] = static_cast<char>(c1);
      dst[i + 2] = static_cast<char>(c2);
      dst[i + 3] = static_cast<char>(c3);
      i += 4;
    }
#endif
    while (i < units && chars[i] < 0x80) {
      dst[i] = static_cast<char>(chars[i]);
      ++i;
    }
    if (i == units) return result;
    std::string expanded(i + utf16ToUtf8Length(chars, i, units), '\0');
    conversion.setBytes(expanded.size());
    if (i > 0) std::memcpy(expanded.data(), result.data(), i);
    result = std::move(expanded);
    encodeUtf16AsUtf8(chars, i, units, result.data() + i);
    return result;
  }
  std::string result(JSStringGetMaximumUTF8CStringSize(text), '\0');
  auto size = JSStringGetUTF8CString(text, result.data(), result.size());
  result.resize(size ? size - 1 : 0);
  conversion.setBytes(result.size());
  result.shrink_to_fit();
  return result;
}
JSValueRef JscRuntime::property(JSObjectRef target, JSValueRef name) const {
  JSValueRef error = nullptr;
  auto result = JSObjectGetPropertyForKey(context_->ref, target, name, &error);
  check(error);
  return result;
}
JSValueRef JscRuntime::property(JSObjectRef target, JSStringRef name) const {
  JSValueRef error = nullptr;
  auto result = JSObjectGetProperty(context_->ref, target, name, &error);
  check(error);
  return result;
}
JSValueRef JscRuntime::invoke(JSObjectRef function, JSObjectRef receiver, std::initializer_list<JSValueRef> args) const {
  JSValueRef error = nullptr;
  auto result = JSObjectCallAsFunction(context_->ref, function, receiver, args.size(), args.begin(), &error);
  check(error);
  return result;
}
jsi::Value JscRuntime::evaluateJavaScript(const std::shared_ptr<const jsi::Buffer>& source, const std::string& url) {
  JSStringRef script = JSValueToStringCopy(context_->ref,
    string(reinterpret_cast<const char*>(source->data()), source->size()), nullptr);
  JSStringRef name = JSStringCreateWithUTF8CString(url.c_str());
  JSValueRef error = nullptr;
  auto result = JSEvaluateScript(context_->ref, script, nullptr, name, 1, &error);
  JSStringRelease(name);
  JSStringRelease(script);
  check(error);
  return value(result);
}
std::shared_ptr<const jsi::PreparedJavaScript> JscRuntime::prepareJavaScript(
    const std::shared_ptr<const jsi::Buffer>& source, std::string url) {
  auto prepared = std::make_shared<Prepared>();
  prepared->source = source; prepared->url = std::move(url);
  return prepared;
}
jsi::Value JscRuntime::evaluatePreparedJavaScript(const std::shared_ptr<const jsi::PreparedJavaScript>& prepared) {
  auto source = std::dynamic_pointer_cast<const Prepared>(prepared);
  if (!source) throw std::invalid_argument("prepared script belongs to another runtime");
  return evaluateJavaScript(source->source, source->url);
}
void JscRuntime::queueMicrotask(const jsi::Function& function) { invoke(enqueue_, promise_, {ref(function)}); }
bool JscRuntime::drainMicrotasks(int) { return true; }
jsi::Object JscRuntime::global() { return make<jsi::Object>(protect(JSContextGetGlobalObject(context_->ref))); }
std::string JscRuntime::description() { return "Peach JavaScriptCore"; }
bool JscRuntime::isInspectable() { return JSGlobalContextIsInspectable(context_->ref); }
jsi::ICast* JscRuntime::castInterface(const jsi::UUID& uuid) {
  if (uuid == IJavaScriptCore::uuid) return static_cast<IJavaScriptCore*>(this);
  return jsi::Runtime::castInterface(uuid);
}
JSGlobalContextRef JscRuntime::globalContext() { return context_->ref; }
void JscRuntime::runTasks() { if (runTasks_) runTasks_(); }

#define CLONE(name) JscRuntime::PointerValue* JscRuntime::name(const PointerValue* pointer) { \
  return const_cast<Value*>(static_cast<const Value*>(pointer))->retain(); }
CLONE(cloneSymbol)
CLONE(cloneBigInt)
CLONE(cloneString)
CLONE(cloneObject)
CLONE(clonePropNameID)
#undef CLONE
jsi::PropNameID JscRuntime::createPropNameIDFromAscii(const char* bytes, size_t length) {
  return make<jsi::PropNameID>(protect(string(bytes, length)));
}
jsi::PropNameID JscRuntime::createPropNameIDFromUtf8(const uint8_t* bytes, size_t length) {
  return createPropNameIDFromAscii(reinterpret_cast<const char*>(bytes), length);
}
jsi::PropNameID JscRuntime::createPropNameIDFromString(const jsi::String& text) {
  return make<jsi::PropNameID>(cloneString(getPointerValue(text)));
}
jsi::PropNameID JscRuntime::createPropNameIDFromSymbol(const jsi::Symbol& symbol) {
  return make<jsi::PropNameID>(cloneSymbol(getPointerValue(symbol)));
}
std::string JscRuntime::utf8(const jsi::PropNameID& name) { return string(ref(name)); }
bool JscRuntime::compare(const jsi::PropNameID& left, const jsi::PropNameID& right) {
  return JSValueIsStrictEqual(context_->ref, ref(left), ref(right));
}
std::string JscRuntime::symbolToString(const jsi::Symbol& symbol) {
  auto ctor = object(property(JSContextGetGlobalObject(context_->ref), string("String", 6)));
  return string(invoke(ctor, nullptr, {ref(symbol)}));
}
jsi::BigInt JscRuntime::createBigIntFromInt64(int64_t integer) {
  auto text = std::to_string(integer);
  return make<jsi::BigInt>(protect(invoke(bigInt_, nullptr, {string(text.data(), text.size())})));
}
jsi::BigInt JscRuntime::createBigIntFromUint64(uint64_t integer) {
  auto text = std::to_string(integer);
  return make<jsi::BigInt>(protect(invoke(bigInt_, nullptr, {string(text.data(), text.size())})));
}
bool JscRuntime::bigintIsInt64(const jsi::BigInt& integer) {
  JSValueRef error = nullptr;
  auto result = JSValueToInt64(context_->ref, ref(integer), &error);
  check(error);
  auto roundtrip = createBigIntFromInt64(result);
  return strictEquals(integer, roundtrip);
}
bool JscRuntime::bigintIsUint64(const jsi::BigInt& integer) {
  auto roundtrip = createBigIntFromUint64(truncate(integer));
  return strictEquals(integer, roundtrip);
}
uint64_t JscRuntime::truncate(const jsi::BigInt& integer) {
  JSValueRef error = nullptr;
  auto result = JSValueToUInt64(context_->ref, ref(integer), &error);
  check(error); return result;
}
jsi::String JscRuntime::bigintToString(const jsi::BigInt& integer, int radix) {
  auto receiver = object(ref(integer));
  return value(invoke(object(property(receiver, string("toString", 8))), receiver,
    {JSValueMakeNumber(context_->ref, radix)})).getString(*this);
}
jsi::String JscRuntime::createStringFromAscii(const char* bytes, size_t length) {
  return make<jsi::String>(protect(string(bytes, length)));
}
jsi::String JscRuntime::createStringFromUtf8(const uint8_t* bytes, size_t length) {
  return createStringFromAscii(reinterpret_cast<const char*>(bytes), length);
}
std::string JscRuntime::utf8(const jsi::String& text) { return string(ref(text)); }
jsi::Object JscRuntime::createObject() { return make<jsi::Object>(protect(JSObjectMake(context_->ref, nullptr, nullptr))); }
JSObjectRef JscRuntime::native(Native* data, JSClassRef klass) {
  data->context = context_;
  data->object = JSObjectMake(context_->ref, klass, data);
  context_->natives.insert(data);
  return data->object;
}
jsi::Object JscRuntime::createObject(std::shared_ptr<jsi::HostObject> host) {
  auto data = new Native;
  data->host = std::move(host);
  return make<jsi::Object>(protect(native(data, objectClass_)));
}
std::shared_ptr<jsi::HostObject> JscRuntime::getHostObject(const jsi::Object& target) {
  return static_cast<Native*>(JSObjectGetPrivate(object(target)))->host;
}
jsi::HostFunctionType& JscRuntime::getHostFunction(const jsi::Function& function) {
  return static_cast<Native*>(JSObjectGetPrivate(object(function)))->function;
}
JscRuntime::Native* JscRuntime::attachment(JSObjectRef target) const {
  auto found = invoke(object(property(states_, stateGet_)), states_, {target});
  return JSValueIsUndefined(context_->ref, found) ? nullptr : static_cast<Native*>(JSObjectGetPrivate(object(found)));
}
bool JscRuntime::hasNativeState(const jsi::Object& target) {
  auto data = attachment(object(target));
  return data && data->state != nullptr;
}
std::shared_ptr<jsi::NativeState> JscRuntime::getNativeState(const jsi::Object& target) {
  auto data = attachment(object(target));
  return data ? data->state : nullptr;
}
void JscRuntime::setNativeState(const jsi::Object& target, std::shared_ptr<jsi::NativeState> state) {
  auto data = attachment(object(target));
  if (data) { data->state = std::move(state); return; }
  if (!state) return;
  data = new Native;
  data->state = std::move(state);
  auto holder = make<jsi::Object>(protect(native(data, nativeClass_)));
  invoke(object(property(states_, stateSet_)), states_, {object(target), ref(holder)});
}
jsi::Value JscRuntime::getProperty(const jsi::Object& target, const jsi::PropNameID& name) { return value(property(object(target), ref(name))); }
jsi::Value JscRuntime::getProperty(const jsi::Object& target, const jsi::String& name) { return value(property(object(target), ref(name))); }
#define PROPERTY(type) \
bool JscRuntime::hasProperty(const jsi::Object& target, const type& name) { \
  JSValueRef error = nullptr; \
  bool result = JSObjectHasPropertyForKey(context_->ref, object(target), ref(name), &error); \
  check(error); return result; \
} \
void JscRuntime::setPropertyValue(const jsi::Object& target, const type& name, const jsi::Value& value) { \
  JSValueRef error = nullptr; \
  JSObjectSetPropertyForKey(context_->ref, object(target), ref(name), ref(value), kJSPropertyAttributeNone, &error); \
  check(error); \
}
PROPERTY(jsi::PropNameID)
PROPERTY(jsi::String)
#undef PROPERTY
bool JscRuntime::isArray(const jsi::Object& target) const { return JSValueIsArray(context_->ref, ref(target)); }
bool JscRuntime::isArrayBuffer(const jsi::Object& target) const {
  JSValueRef error = nullptr;
  auto type = JSValueGetTypedArrayType(context_->ref, ref(target), &error);
  check(error); return type == kJSTypedArrayTypeArrayBuffer;
}
bool JscRuntime::isFunction(const jsi::Object& target) const { return JSObjectIsFunction(context_->ref, object(target)); }
bool JscRuntime::isHostObject(const jsi::Object& target) const { return JSValueIsObjectOfClass(context_->ref, ref(target), objectClass_); }
bool JscRuntime::isHostFunction(const jsi::Function& target) const { return JSValueIsObjectOfClass(context_->ref, ref(target), functionClass_); }
jsi::Array JscRuntime::getPropertyNames(const jsi::Object& target) {
  auto names = JSObjectCopyPropertyNames(context_->ref, object(target));
  const auto count = JSPropertyNameArrayGetCount(names);
  auto result = createArray(count);
  for (size_t index = 0; index < count; ++index)
    setValueAtIndexImpl(result, index, value(JSValueMakeString(context_->ref, JSPropertyNameArrayGetNameAtIndex(names, index))));
  JSPropertyNameArrayRelease(names);
  return result;
}
jsi::WeakObject JscRuntime::createWeakObject(const jsi::Object& target) {
  JSValueRef error = nullptr;
  JSValueRef argument = ref(target);
  auto weak = JSObjectCallAsConstructor(context_->ref, weakRef_, 1, &argument, &error);
  check(error); return make<jsi::WeakObject>(protect(weak));
}
jsi::Value JscRuntime::lockWeakObject(const jsi::WeakObject& weak) {
  auto target = const_cast<JSObjectRef>(ref(weak));
  return value(invoke(object(property(target, weakDeref_)), target, {}));
}
jsi::Array JscRuntime::createArray(size_t length) {
  JSValueRef error = nullptr;
  const auto array = JSObjectMakeArray(context_->ref, 0, nullptr, &error);
  check(error);
  auto result = make<jsi::Array>(protect(array));
  if (length) {
    JSObjectSetProperty(context_->ref, array, arrayLength_, JSValueMakeNumber(context_->ref, length),
                        kJSPropertyAttributeNone, &error);
    check(error);
  }
  return result;
}
jsi::ArrayBuffer JscRuntime::createArrayBuffer(std::shared_ptr<jsi::MutableBuffer> buffer) {
  JscApiLock lock(context_->ref);
  auto owner = new std::shared_ptr<jsi::MutableBuffer>(std::move(buffer));
  JSValueRef error = nullptr;
  auto result = JSObjectMakeArrayBufferWithBytesNoCopy(context_->ref, (*owner)->data(), (*owner)->size(),
    [](void*, void* owner) { delete static_cast<std::shared_ptr<jsi::MutableBuffer>*>(owner); }, owner, &error);
  check(error); return make<jsi::ArrayBuffer>(protect(result));
}
size_t JscRuntime::size(const jsi::Array& array) {
  return value(property(object(array), arrayLength_)).getNumber();
}
size_t JscRuntime::size(const jsi::ArrayBuffer& buffer) {
  JSValueRef error = nullptr;
  auto result = JSObjectGetArrayBufferByteLength(context_->ref, object(buffer), &error);
  check(error); return result;
}
uint8_t* JscRuntime::data(const jsi::ArrayBuffer& buffer) {
  JSValueRef error = nullptr;
  auto result = JSObjectGetArrayBufferBytesPtr(context_->ref, object(buffer), &error);
  check(error); return static_cast<uint8_t*>(result);
}
jsi::Value JscRuntime::getValueAtIndex(const jsi::Array& array, size_t index) {
  JSValueRef error = nullptr;
  const auto result = index < std::numeric_limits<unsigned>::max()
      ? JSObjectGetPropertyAtIndex(context_->ref, object(array), static_cast<unsigned>(index), &error)
      : JSObjectGetPropertyForKey(context_->ref, object(array), JSValueMakeNumber(context_->ref, index), &error);
  check(error); return value(result);
}
void JscRuntime::setValueAtIndexImpl(const jsi::Array& array, size_t index, const jsi::Value& value) {
  JSValueRef error = nullptr;
  if (index < std::numeric_limits<unsigned>::max())
    JSObjectSetPropertyAtIndex(context_->ref, object(array), static_cast<unsigned>(index), ref(value), &error);
  else
    JSObjectSetPropertyForKey(context_->ref, object(array), JSValueMakeNumber(context_->ref, index), ref(value), kJSPropertyAttributeNone, &error);
  check(error);
}
jsi::Function JscRuntime::createFunctionFromHostFunction(const jsi::PropNameID& name, unsigned count, jsi::HostFunctionType function) {
  auto data = new Native;
  data->function = std::move(function);
  data->name = utf8(name);
  data->parameterCount = count;
  auto result = make<jsi::Function>(protect(native(data, functionClass_)));
  auto functionPrototype = global().getPropertyAsObject(*this, "Function").getProperty(*this, "prototype");
  const auto context = context_->ref;
  const auto target = object(result);
  // define the own properties before they can inherit read-only names.
  JSObjectSetPrototype(context, target, JSValueMakeNull(context));
  constexpr JSPropertyAttributes attributes = kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontEnum;
  JSValueRef error = nullptr;
  JSObjectSetProperty(context, target, functionName_, ref(name), attributes, &error);
  check(error);
  JSObjectSetProperty(context, target, arrayLength_, JSValueMakeNumber(context, count), attributes, &error);
  check(error);
  JSObjectSetPrototype(context, target, ref(functionPrototype));
  return result;
}
jsi::Value JscRuntime::call(const jsi::Function& function, const jsi::Value& receiver, const jsi::Value* args, size_t count) {
  JSValueRef local[9];
  std::vector<JSValueRef> overflow;
  JSValueRef* arguments = local;
  if (count >= std::size(local)) {
    if (count >= overflow.max_size()) throw std::length_error("too many JavaScript arguments");
    overflow.resize(count + 1);
    arguments = overflow.data();
  }
  arguments[0] = ref(receiver);
  for (size_t index = 0; index < count; ++index) arguments[index + 1] = ref(args[index]);
  // the builtin preserves primitive and undefined receivers for strict functions.
  JSValueRef error = nullptr;
  auto result = JSObjectCallAsFunction(context_->ref, functionCall_, object(function), count + 1, arguments, &error);
  check(error);
  return value(result);
}
jsi::Value JscRuntime::callAsConstructor(const jsi::Function& function, const jsi::Value* args, size_t count) {
  JSValueRef local[8];
  std::vector<JSValueRef> overflow;
  auto* arguments = local;
  if (count > std::size(local)) {
    overflow.resize(count);
    arguments = overflow.data();
  }
  for (size_t index = 0; index < count; ++index) arguments[index] = ref(args[index]);
  JSValueRef error = nullptr;
  auto result = JSObjectCallAsConstructor(context_->ref, object(function), count, arguments, &error);
  check(error); return value(result);
}
#define EQUALS(type) bool JscRuntime::strictEquals(const type& left, const type& right) const { \
  return JSValueIsStrictEqual(context_->ref, ref(left), ref(right)); }
EQUALS(jsi::Symbol)
EQUALS(jsi::BigInt)
EQUALS(jsi::String)
EQUALS(jsi::Object)
#undef EQUALS
bool JscRuntime::instanceOf(const jsi::Object& target, const jsi::Function& function) {
  JSValueRef error = nullptr;
  bool result = JSValueIsInstanceOfConstructor(context_->ref, ref(target), object(function), &error);
  check(error); return result;
}
void JscRuntime::setExternalMemoryPressure(const jsi::Object&, size_t) {}

void JscRuntime::finalize(JSObjectRef object) { delete static_cast<Native*>(JSObjectGetPrivate(object)); }
void JscRuntime::translate(JSContextRef context, Native* native, JSValueRef* exception) {
  try { throw; }
  catch (const jsi::JSError& error) {
    if (auto owner = native->context.lock(); owner && owner->runtime) {
      *exception = owner->runtime->ref(error.value()); return;
    }
  } catch (const std::exception& error) {
    JSStringRef text = JSStringCreateWithUTF8CString(error.what());
    JSValueRef message = JSValueMakeString(context, text);
    JSStringRelease(text);
    *exception = JSObjectMakeError(context, 1, &message, nullptr);
    return;
  }
  JSStringRef text = JSStringCreateWithUTF8CString("native invocation failed");
  JSValueRef message = JSValueMakeString(context, text);
  JSStringRelease(text);
  *exception = JSObjectMakeError(context, 1, &message, nullptr);
}
JSValueRef JscRuntime::callHost(JSContextRef context, JSObjectRef function, JSObjectRef receiver,
    size_t count, const JSValueRef args[], JSValueRef* exception) {
  auto native = static_cast<Native*>(JSObjectGetPrivate(function));
  const bridge_watch::Scope crossing("jsi.host", native->name.data(), native->name.size());
  try {
    auto owner = native->context.lock();
    if (!owner || !owner->runtime) throw std::runtime_error("the native runtime has closed");
    auto& runtime = *owner->runtime;
    const auto slots = std::max(count, static_cast<size_t>(native->parameterCount));
    // native argument converters can inspect declared slots even when the caller omitted them.
    std::array<jsi::Value, 4> local;
    std::vector<jsi::Value> overflow;
    auto* values = local.data();
    if (slots > local.size()) {
      overflow.resize(slots);
      values = overflow.data();
    }
    for (size_t index = 0; index < count; ++index) values[index] = runtime.value(args[index]);
    return runtime.ref(native->function(runtime, runtime.value(receiver), values, count));
  } catch (...) { translate(context, native, exception); return JSValueMakeUndefined(context); }
}
JSValueRef JscRuntime::getHost(JSContextRef context, JSObjectRef object, JSStringRef name, JSValueRef* exception) {
  auto native = static_cast<Native*>(JSObjectGetPrivate(object));
  try {
    auto owner = native->context.lock();
    if (!owner || !owner->runtime) throw std::runtime_error("the native runtime has closed");
    auto& runtime = *owner->runtime;
    auto key = make<jsi::PropNameID>(runtime.protect(JSValueMakeString(context, name)));
    return runtime.ref(native->host->get(runtime, key));
  } catch (...) { translate(context, native, exception); return JSValueMakeUndefined(context); }
}
bool JscRuntime::setHost(JSContextRef context, JSObjectRef object, JSStringRef name, JSValueRef value, JSValueRef* exception) {
  auto native = static_cast<Native*>(JSObjectGetPrivate(object));
  try {
    auto owner = native->context.lock();
    if (!owner || !owner->runtime) throw std::runtime_error("the native runtime has closed");
    auto& runtime = *owner->runtime;
    auto key = make<jsi::PropNameID>(runtime.protect(JSValueMakeString(context, name)));
    native->host->set(runtime, key, runtime.value(value));
    return true;
  } catch (...) { translate(context, native, exception); return false; }
}
void JscRuntime::namesHost(JSContextRef context, JSObjectRef object, JSPropertyNameAccumulatorRef names) {
  auto native = static_cast<Native*>(JSObjectGetPrivate(object));
  auto owner = native->context.lock();
  if (!owner || !owner->runtime) return;
  for (auto& key : native->host->getPropertyNames(*owner->runtime)) {
    JSStringRef text = JSValueToStringCopy(context, owner->runtime->ref(key), nullptr);
    JSPropertyNameAccumulatorAddName(names, text);
    JSStringRelease(text);
  }
}
}
