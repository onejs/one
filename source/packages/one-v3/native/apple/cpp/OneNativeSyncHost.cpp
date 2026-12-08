#include "OneNativeSyncHost.h"

#include <memory>
#include <mutex>
#include <unordered_map>

using namespace facebook;

namespace {

class OneNativeSyncStateHost;
void trackLiveHost(int32_t stateId, std::shared_ptr<OneNativeSyncStateHost> host);
void untrackLiveHost(int32_t stateId);

// one bound registry entry, reachable from any runtime holding it. the stored
// listener runs on its own runtime: directly when the writer is already there,
// via the UI or JS scheduler when it is not. a jsi::Function is
// only ever touched on its own runtime's thread.
class OneNativeSyncStateHost
    : public jsi::HostObject,
      public std::enable_shared_from_this<OneNativeSyncStateHost> {
 public:
  OneNativeSyncStateHost(
      int32_t stateId,
      std::optional<OneNativeSyncWorklets> uiRuntime,
      OneNativeSyncScheduler scheduleOnJS)
      : stateId_(stateId),
        uiRuntime_(std::move(uiRuntime)),
        scheduleOnJS_(std::move(scheduleOnJS)) {}

  jsi::Value get(jsi::Runtime &runtime, const jsi::PropNameID &name) override {
    std::string prop = name.utf8(runtime);
    if (prop == "id") {
      return jsi::Value{stateId_};
    }
    if (prop == "get") {
      return jsi::Function::createFromHostFunction(
          runtime,
          name,
          0,
          [self = shared_from_this()](
              jsi::Runtime &rt,
              const jsi::Value &,
              const jsi::Value *,
              size_t) { return OneNativeSyncGet(rt, self->stateId_); });
    }
    if (prop == "set") {
      return jsi::Function::createFromHostFunction(
          runtime,
          name,
          1,
          [self = shared_from_this()](
              jsi::Runtime &rt,
              const jsi::Value &,
              const jsi::Value *args,
              size_t count) {
            if (count < 1) {
              throw jsi::JSError(rt, "OneNativeSyncState.set needs a value");
            }
            OneNativeSyncSet(rt, self->stateId_, args[0]);
            self->notifyChanged(rt);
            return jsi::Value::undefined();
          });
    }
    if (prop == "setOnChange") {
      return jsi::Function::createFromHostFunction(
          runtime,
          name,
          1,
          [self = shared_from_this()](
              jsi::Runtime &rt,
              const jsi::Value &,
              const jsi::Value *args,
              size_t count) {
            if (count < 1 || args[0].isNull() || args[0].isUndefined()) {
              self->onChange_.reset();
              return jsi::Value::undefined();
            }
            if (!args[0].isObject() || !args[0].asObject(rt).isFunction(rt)) {
              throw jsi::JSError(
                  rt, "OneNativeSyncState.onChange must be a function or null");
            }
            bool onUI = self->uiRuntime_ && &rt == self->uiRuntime_->runtime;
            self->onChange_ = Listener{
                &rt, args[0].asObject(rt).asFunction(rt), onUI};
            return jsi::Value::undefined();
          });
    }
    if (prop == "release") {
      return jsi::Function::createFromHostFunction(
          runtime,
          name,
          0,
          [self = shared_from_this()](
              jsi::Runtime &,
              const jsi::Value &,
              const jsi::Value *,
              size_t) {
            self->onChange_.reset();
            untrackLiveHost(self->stateId_);
            OneNativeSyncRelease(self->stateId_);
            return jsi::Value::undefined();
          });
    }
    return jsi::Value::undefined();
  }

  std::vector<jsi::PropNameID> getPropertyNames(jsi::Runtime &rt) override {
    std::vector<jsi::PropNameID> names;
    for (const char *name : {"id", "get", "set", "setOnChange", "release"}) {
      names.push_back(jsi::PropNameID::forAscii(rt, name));
    }
    return names;
  }

 private:
  struct Listener {
    jsi::Runtime *runtime;
    jsi::Function fn;
    bool onUI;
  };

  void notifyChanged(jsi::Runtime &caller) {
    if (!onChange_) {
      return;
    }
    if (&caller == onChange_->runtime) {
      onChange_->fn.call(caller, OneNativeSyncGet(caller, stateId_));
      return;
    }
    notifyExternal();
  }

  int32_t stateId_;
  std::optional<OneNativeSyncWorklets> uiRuntime_;
  OneNativeSyncScheduler scheduleOnJS_;
  std::optional<Listener> onChange_;

 public:
  // external writes have no calling runtime, so the listener always hops to
  // its own runtime instead of running inline.
  void notifyExternal() {
    if (!onChange_) {
      return;
    }
    std::weak_ptr<OneNativeSyncStateHost> weak = weak_from_this();
    const auto &schedule = onChange_->onUI ? uiRuntime_->schedule : scheduleOnJS_;
    schedule([weak](jsi::Runtime &rt) {
      if (auto self = weak.lock(); self && self->onChange_) {
        self->onChange_->fn.call(rt, OneNativeSyncGet(rt, self->stateId_));
      }
    });
  }
};

// live handles by registry id, so writes that bypass every host object (user
// typing) still reach the JSI listener.
std::mutex liveHostsMutex;
std::unordered_map<int32_t, std::weak_ptr<OneNativeSyncStateHost>> liveHosts;

void trackLiveHost(int32_t stateId, std::shared_ptr<OneNativeSyncStateHost> host) {
  std::lock_guard<std::mutex> guard(liveHostsMutex);
  liveHosts[stateId] = std::move(host);
}

void untrackLiveHost(int32_t stateId) {
  std::lock_guard<std::mutex> guard(liveHostsMutex);
  liveHosts.erase(stateId);
}

} // namespace

void OneNativeSyncDidSetExternally(int32_t stateId) {
  std::shared_ptr<OneNativeSyncStateHost> host;
  {
    std::lock_guard<std::mutex> guard(liveHostsMutex);
    auto found = liveHosts.find(stateId);
    if (found != liveHosts.end()) {
      host = found->second.lock();
    }
  }
  if (host) {
    host->notifyExternal();
  }
}

void installOneNativeSyncState(
    jsi::Runtime &runtime,
    OneNativeSyncScheduler scheduleOnJS,
    std::optional<OneNativeSyncWorklets> uiRuntime) {
  auto installOn = [&](jsi::Runtime &rt) {
    jsi::Object factory(rt);
    factory.setProperty(
        rt,
        "create",
        jsi::Function::createFromHostFunction(
            rt,
            jsi::PropNameID::forAscii(rt, "create"),
            1,
            [uiRuntime, scheduleOnJS](
                jsi::Runtime &rt,
                const jsi::Value &,
                const jsi::Value *args,
                size_t count) {
              if (count < 1) {
                throw jsi::JSError(
                    rt, "OneNativeSyncState.create needs an initial value");
              }
              int32_t stateId = OneNativeSyncCreate(rt, args[0]);
              auto host = std::make_shared<OneNativeSyncStateHost>(
                  stateId, uiRuntime, scheduleOnJS);
              trackLiveHost(stateId, host);
              return jsi::Value(
                  rt, jsi::Object::createFromHostObject(rt, host));
            }));
    rt.global().setProperty(rt, "__OneNativeSyncState", std::move(factory));
  };
  installOn(runtime);
  if (uiRuntime) uiRuntime->runSync(installOn);
}
