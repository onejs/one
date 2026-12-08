#include "PeachModuleRegistry.h"
#include "FontMeasurement.h"
#include <NitroModules/Dispatcher.hpp>
#if !PEACH_NO_REACT_CALL_INVOKER
#include <ReactCommon/CallInvoker.h>
#endif
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace peach {
namespace {
namespace jsi = facebook::jsi;
class KeyboardObserver final : public jsi::HostObject {
  std::function<void(int)> listenersChanged_;
public:
  explicit KeyboardObserver(std::function<void(int)> listenersChanged)
    : listenersChanged_(std::move(listenersChanged)) {}
  jsi::Value get(jsi::Runtime& runtime, const jsi::PropNameID& property) override {
    const auto name = property.utf8(runtime);
    const bool add = name == "addListener";
    if (!add && name != "removeListeners") return jsi::Value::undefined();
    return jsi::Function::createFromHostFunction(runtime, property, 1,
      [change = listenersChanged_, add](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
        if (count != 1 || (add ? !args[0].isString() : !args[0].isNumber()))
          throw jsi::JSError(runtime, "invalid keyboard listener argument");
        const double listeners = add ? 1 : args[0].getNumber();
        if (!std::isfinite(listeners) || listeners < 0 || std::floor(listeners) != listeners || listeners > INT32_MAX)
          throw jsi::JSError(runtime, "keyboard listener count must be a nonnegative integer");
        change(int(add ? listeners : -listeners));
        return jsi::Value::undefined();
      });
  }
  std::vector<jsi::PropNameID> getPropertyNames(jsi::Runtime& runtime) override {
    std::vector<jsi::PropNameID> names;
    names.push_back(jsi::PropNameID::forAscii(runtime, "addListener"));
    names.push_back(jsi::PropNameID::forAscii(runtime, "removeListeners"));
    return names;
  }
};

struct Registry final : jsi::HostObject {
  jsi::Runtime* runtime;
  std::shared_ptr<NativeModuleProvider> provider;
  std::shared_ptr<margelo::nitro::Dispatcher> dispatcher;
#if !PEACH_NO_REACT_CALL_INVOKER
  std::shared_ptr<facebook::react::CallInvoker> invoker;
#endif
  std::unordered_map<std::string, jsi::Object> modules;
  Registry(jsi::Runtime& runtime, std::shared_ptr<margelo::nitro::Dispatcher> dispatcher)
    : runtime(&runtime), dispatcher(std::move(dispatcher)) {}
  ~Registry() override { runtime = nullptr; provider.reset(); modules.clear(); }
  jsi::Value get(jsi::Runtime& runtime, const jsi::PropNameID& property) override {
    const auto name = property.utf8(runtime);
    if (auto found = modules.find(name); found != modules.end()) return jsi::Value(runtime, found->second);
    if (name == "PeachFontMetrics") {
      jsi::Object font(runtime);
      font.setProperty(runtime, "measure", jsi::Function::createFromHostFunction(runtime,
          jsi::PropNameID::forAscii(runtime, "measure"), 5,
          [](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t count) {
            return measureFont(rt, args, count);
          }));
      auto inserted = modules.emplace(name, std::move(font));
      return jsi::Value(runtime, inserted.first->second);
    }
    if (!provider) return jsi::Value::undefined();
    auto value = provider->get(runtime, name);
    if (value.isObject()) modules.emplace(name, value.getObject(runtime));
    return value;
  }
  // a host prelude registers the modules it implements in JavaScript
  void set(jsi::Runtime& runtime, const jsi::PropNameID& property, const jsi::Value& value) override {
    modules.insert_or_assign(property.utf8(runtime), value.asObject(runtime));
  }
  std::vector<jsi::PropNameID> getPropertyNames(jsi::Runtime& runtime) override {
    std::unordered_set<std::string> names{"PeachFontMetrics"};
    for (const auto& [name, object] : modules) names.insert(name);
    if (provider) for (const auto& name : provider->names()) names.insert(name);
    std::vector<jsi::PropNameID> result;
    for (const auto& name : names) result.push_back(jsi::PropNameID::forUtf8(runtime, name));
    return result;
  }
};
#if !PEACH_NO_REACT_CALL_INVOKER
class NativeCallInvoker final : public facebook::react::CallInvoker {
  std::weak_ptr<Registry> owner_;
  std::shared_ptr<margelo::nitro::Dispatcher> dispatcher_;
public:
  NativeCallInvoker(std::shared_ptr<Registry> owner, std::shared_ptr<margelo::nitro::Dispatcher> dispatcher)
    : owner_(owner), dispatcher_(std::move(dispatcher)) {}
  void invokeAsync(facebook::react::CallFunc&& function) noexcept override {
    dispatcher_->runAsync([weak = owner_, function = std::move(function)] {
      if (auto owner = weak.lock(); owner && owner->runtime) function(*owner->runtime);
    });
  }
  void invokeSync(facebook::react::CallFunc&& function) override {
    dispatcher_->runSync([weak = owner_, function = std::move(function)] {
      if (auto owner = weak.lock(); owner && owner->runtime) function(*owner->runtime);
    });
  }
};
#endif
std::shared_ptr<Registry> registry(jsi::Runtime& runtime) {
  return runtime.global().getPropertyAsObject(runtime, "nativeModuleProxy").getHostObject<Registry>(runtime);
}
}
void installNativeModules(jsi::Runtime& runtime, std::shared_ptr<margelo::nitro::Dispatcher> dispatcher) {
  auto owner = std::make_shared<Registry>(runtime, std::move(dispatcher));
#if !PEACH_NO_REACT_CALL_INVOKER
  owner->invoker = std::make_shared<NativeCallInvoker>(owner, owner->dispatcher);
#endif
  runtime.global().setProperty(runtime, "nativeModuleProxy", jsi::Object::createFromHostObject(runtime, owner));
}
void setNativeModuleProvider(jsi::Runtime& runtime, std::shared_ptr<NativeModuleProvider> provider) {
  registry(runtime)->provider = std::move(provider);
}
std::shared_ptr<NativeModuleProvider> nativeModuleProvider(jsi::Runtime& runtime) { return registry(runtime)->provider; }
NativeRuntimeScheduler nativeRuntimeScheduler(jsi::Runtime& runtime) {
  const auto owner = registry(runtime);
  return [weak = std::weak_ptr<Registry>(owner), dispatcher = owner->dispatcher](NativeRuntimeTask task) {
    dispatcher->runAsync([weak, task = std::move(task)] {
      if (const auto owner = weak.lock(); owner && owner->runtime) task(*owner->runtime);
    });
  };
}
#if !PEACH_NO_REACT_CALL_INVOKER
std::shared_ptr<facebook::react::CallInvoker> nativeCallInvoker(jsi::Runtime& runtime) { return registry(runtime)->invoker; }
#endif
jsi::Value nativeModule(jsi::Runtime& runtime, const std::string& name) {
  return registry(runtime)->get(runtime, jsi::PropNameID::forUtf8(runtime, name));
}
void registerNativeModule(jsi::Runtime& runtime, const std::string& name, std::shared_ptr<jsi::HostObject> module) {
  registry(runtime)->modules.emplace(name, jsi::Object::createFromHostObject(runtime, std::move(module)));
}
void installKeyboardObserver(jsi::Runtime& runtime, std::function<void(int)> listenersChanged) {
  registerNativeModule(runtime, "KeyboardObserver", std::make_shared<KeyboardObserver>(std::move(listenersChanged)));
}
}
