#pragma once
#include <jsi/jsi.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace margelo::nitro { class Dispatcher; }
namespace facebook::react { class CallInvoker; }
namespace peach {
using NativeRuntimeTask = std::function<void(facebook::jsi::Runtime&)>;
using NativeRuntimeScheduler = std::function<void(NativeRuntimeTask)>;

class NativeModuleProvider {
public:
  virtual ~NativeModuleProvider() = default;
  virtual facebook::jsi::Value get(facebook::jsi::Runtime&, const std::string&) = 0;
  virtual std::vector<std::string> names() = 0;
};
void installNativeModules(facebook::jsi::Runtime&, std::shared_ptr<margelo::nitro::Dispatcher>);
void setNativeModuleProvider(facebook::jsi::Runtime&, std::shared_ptr<NativeModuleProvider>);
std::shared_ptr<NativeModuleProvider> nativeModuleProvider(facebook::jsi::Runtime&);
NativeRuntimeScheduler nativeRuntimeScheduler(facebook::jsi::Runtime&);
std::shared_ptr<facebook::react::CallInvoker> nativeCallInvoker(facebook::jsi::Runtime&);
facebook::jsi::Value nativeModule(facebook::jsi::Runtime&, const std::string&);
void registerNativeModule(facebook::jsi::Runtime&, const std::string&, std::shared_ptr<facebook::jsi::HostObject>);
void installKeyboardObserver(facebook::jsi::Runtime&, std::function<void(int)>);
}
