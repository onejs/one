#pragma once

#include "one/IJavaScriptCore.hpp"
#include <JavaScriptCore/JavaScript.h>
#include <functional>
#include <initializer_list>
#include <jsi/jsi.h>
#include <unordered_set>

namespace peach {
namespace jsi = facebook::jsi;

class JscRuntime final : public jsi::Runtime, public margelo::nitro::one::IJavaScriptCore {
 public:
  explicit JscRuntime(JSGlobalContextRef context, std::function<void()> runTasks = {});
  ~JscRuntime() override;
  jsi::Value evaluateJavaScript(const std::shared_ptr<const jsi::Buffer>&, const std::string&) override;
  std::shared_ptr<const jsi::PreparedJavaScript> prepareJavaScript(
      const std::shared_ptr<const jsi::Buffer>&, std::string) override;
  jsi::Value evaluatePreparedJavaScript(const std::shared_ptr<const jsi::PreparedJavaScript>&) override;
  void queueMicrotask(const jsi::Function&) override;
  bool drainMicrotasks(int) override;
  jsi::Object global() override;
  std::string description() override;
  bool isInspectable() override;
  jsi::ICast* castInterface(const jsi::UUID&) override;
  JSGlobalContextRef globalContext() override;
  void runTasks() override;
  jsi::Value value(JSValueRef);
  JSValueRef ref(const jsi::Value&) const;

 protected:
  PointerValue* cloneSymbol(const PointerValue*) override;
  PointerValue* cloneBigInt(const PointerValue*) override;
  PointerValue* cloneString(const PointerValue*) override;
  PointerValue* cloneObject(const PointerValue*) override;
  PointerValue* clonePropNameID(const PointerValue*) override;
  jsi::PropNameID createPropNameIDFromAscii(const char*, size_t) override;
  jsi::PropNameID createPropNameIDFromUtf8(const uint8_t*, size_t) override;
  jsi::PropNameID createPropNameIDFromString(const jsi::String&) override;
  jsi::PropNameID createPropNameIDFromSymbol(const jsi::Symbol&) override;
  std::string utf8(const jsi::PropNameID&) override;
  bool compare(const jsi::PropNameID&, const jsi::PropNameID&) override;
  std::string symbolToString(const jsi::Symbol&) override;
  jsi::BigInt createBigIntFromInt64(int64_t) override;
  jsi::BigInt createBigIntFromUint64(uint64_t) override;
  bool bigintIsInt64(const jsi::BigInt&) override;
  bool bigintIsUint64(const jsi::BigInt&) override;
  uint64_t truncate(const jsi::BigInt&) override;
  jsi::String bigintToString(const jsi::BigInt&, int) override;
  jsi::String createStringFromAscii(const char*, size_t) override;
  jsi::String createStringFromUtf8(const uint8_t*, size_t) override;
  jsi::Value createValueFromJsonUtf8(const uint8_t*, size_t) override;
  std::string utf8(const jsi::String&) override;
  jsi::Object createObject() override;
  jsi::Object createObject(std::shared_ptr<jsi::HostObject>) override;
  std::shared_ptr<jsi::HostObject> getHostObject(const jsi::Object&) override;
  jsi::HostFunctionType& getHostFunction(const jsi::Function&) override;
  bool hasNativeState(const jsi::Object&) override;
  std::shared_ptr<jsi::NativeState> getNativeState(const jsi::Object&) override;
  void setNativeState(const jsi::Object&, std::shared_ptr<jsi::NativeState>) override;
  jsi::Value getProperty(const jsi::Object&, const jsi::PropNameID&) override;
  jsi::Value getProperty(const jsi::Object&, const jsi::String&) override;
  bool hasProperty(const jsi::Object&, const jsi::PropNameID&) override;
  bool hasProperty(const jsi::Object&, const jsi::String&) override;
  void setPropertyValue(const jsi::Object&, const jsi::PropNameID&, const jsi::Value&) override;
  void setPropertyValue(const jsi::Object&, const jsi::String&, const jsi::Value&) override;
  bool isArray(const jsi::Object&) const override;
  bool isArrayBuffer(const jsi::Object&) const override;
  bool isFunction(const jsi::Object&) const override;
  bool isHostObject(const jsi::Object&) const override;
  bool isHostFunction(const jsi::Function&) const override;
  jsi::Array getPropertyNames(const jsi::Object&) override;
  jsi::WeakObject createWeakObject(const jsi::Object&) override;
  jsi::Value lockWeakObject(const jsi::WeakObject&) override;
  jsi::Array createArray(size_t) override;
  jsi::ArrayBuffer createArrayBuffer(std::shared_ptr<jsi::MutableBuffer>) override;
  size_t size(const jsi::Array&) override;
  size_t size(const jsi::ArrayBuffer&) override;
  uint8_t* data(const jsi::ArrayBuffer&) override;
  jsi::Value getValueAtIndex(const jsi::Array&, size_t) override;
  void setValueAtIndexImpl(const jsi::Array&, size_t, const jsi::Value&) override;
  jsi::Function createFunctionFromHostFunction(const jsi::PropNameID&, unsigned, jsi::HostFunctionType) override;
  jsi::Value call(const jsi::Function&, const jsi::Value&, const jsi::Value*, size_t) override;
  jsi::Value callAsConstructor(const jsi::Function&, const jsi::Value*, size_t) override;
  bool strictEquals(const jsi::Symbol&, const jsi::Symbol&) const override;
  bool strictEquals(const jsi::BigInt&, const jsi::BigInt&) const override;
  bool strictEquals(const jsi::String&, const jsi::String&) const override;
  bool strictEquals(const jsi::Object&, const jsi::Object&) const override;
  bool instanceOf(const jsi::Object&, const jsi::Function&) override;
  void setExternalMemoryPressure(const jsi::Object&, size_t) override;

 private:
  struct Context;
  struct Value;
  struct Native;
  struct Prepared;
  std::shared_ptr<Context> context_;
  std::function<void()> runTasks_;
  JSObjectRef states_;
  JSObjectRef weakRef_;
  JSObjectRef functionCall_;
  JSObjectRef promise_;
  JSObjectRef enqueue_;
  JSObjectRef bigInt_;
  JSStringRef arrayLength_;
  JSStringRef functionName_;
  JSStringRef stateGet_;
  JSStringRef stateSet_;
  JSStringRef weakDeref_;
  JSClassRef nativeClass_;
  JSClassRef objectClass_;
  JSClassRef functionClass_;
  Value* protect(JSValueRef) const;
  JSValueRef ref(const jsi::Pointer&) const;
  JSObjectRef object(const jsi::Object&) const;
  JSObjectRef object(JSValueRef) const;
  std::string string(JSValueRef) const;
  JSValueRef string(const char*, size_t) const;
  JSStringRef copyString(const char*, size_t) const;
  JSValueRef property(JSObjectRef, JSValueRef) const;
  JSValueRef property(JSObjectRef, JSStringRef) const;
  JSValueRef invoke(JSObjectRef, JSObjectRef, std::initializer_list<JSValueRef>) const;
  void check(JSValueRef) const;
  Native* attachment(JSObjectRef) const;
  JSObjectRef native(Native*, JSClassRef);
  static JSValueRef callHost(JSContextRef, JSObjectRef, JSObjectRef, size_t, const JSValueRef[], JSValueRef*);
  static JSValueRef getHost(JSContextRef, JSObjectRef, JSStringRef, JSValueRef*);
  static bool setHost(JSContextRef, JSObjectRef, JSStringRef, JSValueRef, JSValueRef*);
  static void namesHost(JSContextRef, JSObjectRef, JSPropertyNameAccumulatorRef);
  static void finalize(JSObjectRef);
  static void translate(JSContextRef, Native*, JSValueRef*);
};
}
