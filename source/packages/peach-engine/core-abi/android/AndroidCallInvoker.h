#pragma once

#include <NitroModules/Dispatcher.hpp>
#include <ReactCommon/CallInvoker.h>
#include <memory>

namespace peach {
class AndroidCallInvoker final : public facebook::react::CallInvoker {
  facebook::jsi::Runtime& runtime_;
  std::shared_ptr<margelo::nitro::Dispatcher> dispatcher_;

public:
  explicit AndroidCallInvoker(facebook::jsi::Runtime& runtime)
      : runtime_(runtime),
        dispatcher_(margelo::nitro::Dispatcher::getRuntimeGlobalDispatcher(runtime)) {}

  void invokeAsync(facebook::react::CallFunc&& callback) noexcept override {
    dispatcher_->runAsync([runtime = &runtime_, callback = std::move(callback)] {
      callback(*runtime);
    });
  }

  void invokeSync(facebook::react::CallFunc&& callback) override {
    dispatcher_->runSync([runtime = &runtime_, callback = std::move(callback)] {
      callback(*runtime);
    });
  }
};
}
