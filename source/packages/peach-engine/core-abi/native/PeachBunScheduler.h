#pragma once

#include "../../native/frame/frame_policy.h"
#include <JavaScriptCore/JavaScript.h>
#include <cstdlib>
#include <map>
#include <memory>
#include <utility>

namespace peach::host {

class BunScheduler : public std::enable_shared_from_this<BunScheduler> {
 public:
  struct Host {
    void* user;
    double (*now)(void*);
    void (*wake)(void*) = nullptr;
  };

  BunScheduler(JSGlobalContextRef context, const Host& host, double sliceMs,
               runtime::Scheduler::FrameClock frameClock)
      : context(context), host(host), policy(sliceMs, frameClock) {}

  void install() {
    const auto global = JSContextGetGlobalObject(context);
    timer = function(property(global, "setTimeout"));
    cancelTimer = function(property(global, "clearTimeout"));
    microtask = function(property(global, "queueMicrotask"));
    if (!timer || !cancelTimer || !microtask) std::abort();
    JSValueProtect(context, timer);
    JSValueProtect(context, cancelTimer);
    JSValueProtect(context, microtask);
    const auto binding = JSObjectMake(context, nullptr, nullptr);
    set(binding, "unstable_ImmediatePriority", number(1));
    set(binding, "unstable_UserBlockingPriority", number(2));
    set(binding, "unstable_NormalPriority", number(3));
    set(binding, "unstable_LowPriority", number(4));
    set(binding, "unstable_IdlePriority", number(5));
    method(binding, "unstable_scheduleCallback", [](BunScheduler& self, size_t count, const JSValueRef* args) {
      if (count < 2) return JSValueMakeUndefined(self.context);
      const double priority = JSValueToNumber(self.context, args[0], nullptr);
      const auto callback = self.function(args[1]);
      if (!callback) return JSValueMakeUndefined(self.context);
      const auto id = self.schedule(priority >= 1 && priority <= 5 ? int(priority) : 3, callback);
      const auto task = JSObjectMake(self.context, nullptr, nullptr);
      self.set(task, "id", self.number(id));
      return static_cast<JSValueRef>(task);
    });
    method(binding, "unstable_cancelCallback", [](BunScheduler& self, size_t count, const JSValueRef* args) {
      if (count && JSValueIsObject(self.context, args[0])) {
        const auto task = JSValueToObject(self.context, args[0], nullptr);
        const double id = JSValueToNumber(self.context, self.property(task, "id"), nullptr);
        if (id >= 1 && id <= self.policy.latest() && std::trunc(id) == id) {
          self.release(uint32_t(id));
          self.policy.cancel(uint32_t(id));
        }
      }
      return JSValueMakeUndefined(self.context);
    });
    method(binding, "unstable_shouldYield", [](BunScheduler& self, size_t, const JSValueRef*) {
      return JSValueMakeBoolean(self.context, self.shouldYield());
    });
    method(binding, "unstable_requestPaint", [](BunScheduler& self, size_t, const JSValueRef*) {
      return JSValueMakeUndefined(self.context);
    });
    method(binding, "unstable_now", [](BunScheduler& self, size_t, const JSValueRef*) {
      return self.number(self.now());
    });
    method(binding, "unstable_getCurrentPriorityLevel", [](BunScheduler& self, size_t, const JSValueRef*) {
      return self.number(self.policy.level());
    });
    set(global, "nativeRuntimeScheduler", binding);
  }

  // the loop's timer globals replaced bun's; on a fixed clock zero-delay work waits for them too
  void useLoopTimers(bool fixed) {
    fixedTimers = fixed;
    readyGeneration = -1;
    JSValueUnprotect(context, timer);
    JSValueUnprotect(context, cancelTimer);
    const auto global = JSContextGetGlobalObject(context);
    timer = function(property(global, "setTimeout"));
    cancelTimer = function(property(global, "clearTimeout"));
    JSValueProtect(context, timer);
    JSValueProtect(context, cancelTimer);
  }

  bool hasReady() const { return !disposed && readyGeneration >= 0; }

  bool drainReady() {
    if (!hasReady()) return false;
    const int generation = std::exchange(readyGeneration, -1);
    return run(generation, now());
  }

  void dispose() {
    disposed = true;
    readyGeneration = -1;
    clearDeferred();
    for (const auto& [id, callback] : callbacks) JSValueUnprotect(context, callback);
    callbacks.clear();
    JSValueUnprotect(context, timer);
    JSValueUnprotect(context, cancelTimer);
    JSValueUnprotect(context, microtask);
  }

 private:
  using Method = JSValueRef (*)(BunScheduler&, size_t, const JSValueRef*);
  struct Binding {
    std::weak_ptr<BunScheduler> scheduler;
    Method method;
  };
  struct Wake {
    std::weak_ptr<BunScheduler> scheduler;
    int generation;
    bool continuation;
    bool deferred;
  };

  JSGlobalContextRef context;
  Host host;
  runtime::Scheduler policy;
  std::map<uint32_t, JSObjectRef> callbacks;
  JSObjectRef timer = nullptr;
  JSObjectRef cancelTimer = nullptr;
  JSObjectRef microtask = nullptr;
  JSValueRef deferred = nullptr;
  int deferredGeneration = 0;
  int readyGeneration = -1;
  bool fixedTimers = false;
  unsigned depth = 0;
  unsigned yieldChecks = 0;
  bool queueChanged = false;
  bool yielded = false;
  bool disposed = false;

  double now() const { return host.now(host.user); }
  JSValueRef number(double value) const { return JSValueMakeNumber(context, value); }

  JSValueRef property(JSObjectRef object, const char* name) const {
    const auto key = JSStringCreateWithUTF8CString(name);
    const auto value = JSObjectGetProperty(context, object, key, nullptr);
    JSStringRelease(key);
    return value;
  }
  void set(JSObjectRef object, const char* name, JSValueRef value) const {
    const auto key = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(context, object, key, value, kJSPropertyAttributeNone, nullptr);
    JSStringRelease(key);
  }
  JSObjectRef function(JSValueRef value) const {
    if (!value || !JSValueIsObject(context, value)) return nullptr;
    const auto object = JSValueToObject(context, value, nullptr);
    return JSObjectIsFunction(context, object) ? object : nullptr;
  }
  void method(JSObjectRef target, const char* name, Method callback) {
    static const auto klass = [] {
      auto def = kJSClassDefinitionEmpty;
      def.finalize = [](JSObjectRef value) { delete static_cast<Binding*>(JSObjectGetPrivate(value)); };
      def.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef,
                              size_t count, const JSValueRef* args, JSValueRef*) -> JSValueRef {
        const auto& binding = *static_cast<Binding*>(JSObjectGetPrivate(function));
        if (auto state = binding.scheduler.lock(); state && !state->disposed)
          return binding.method(*state, count, args);
        return JSValueMakeUndefined(context);
      };
      return JSClassCreate(&def);
    }();
    const auto object = JSObjectMake(context, klass, new Binding{weak_from_this(), callback});
    const auto constructor = function(property(JSContextGetGlobalObject(context), "Function"));
    if (constructor) JSObjectSetPrototype(context, object, property(constructor, "prototype"));
    set(target, name, object);
  }
  void release(uint32_t id) {
    const auto entry = callbacks.extract(id);
    if (!entry.empty()) JSValueUnprotect(context, entry.mapped());
  }

  JSValueRef call(JSObjectRef callback, size_t count, const JSValueRef* args,
                  JSValueRef* exception = nullptr) {
    return JSObjectCallAsFunction(context, callback, nullptr, count, args, exception);
  }
  void postError(JSValueRef error) {
    const auto raise = JSObjectMakeFunctionWithCallback(context, nullptr,
        [](JSContextRef context, JSObjectRef, JSObjectRef, size_t count,
           const JSValueRef* args, JSValueRef* exception) {
          if (count) *exception = args[0];
          return JSValueMakeUndefined(context);
        });
    const JSValueRef arguments[] = {raise, number(0), error};
    call(timer, 3, arguments);
  }
  void clearDeferred() {
    if (!deferred) return;
    const auto pending = std::exchange(deferred, nullptr);
    call(cancelTimer, 1, &pending);
    JSValueUnprotect(context, pending);
  }
  void post(int generation, double delay = 0, bool continuation = false) {
    if (generation < 0) return;
    static const auto klass = [] {
      auto def = kJSClassDefinitionEmpty;
      def.finalize = [](JSObjectRef value) { delete static_cast<Wake*>(JSObjectGetPrivate(value)); };
      def.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef,
                              size_t, const JSValueRef*, JSValueRef*) -> JSValueRef {
        const auto& wake = *static_cast<Wake*>(JSObjectGetPrivate(function));
        if (auto state = wake.scheduler.lock(); state && !state->disposed) {
          if (wake.deferred && state->deferred) {
            JSValueUnprotect(context, state->deferred);
            state->deferred = nullptr;
          }
          state->run(wake.generation, wake.continuation ? NAN : state->now());
        }
        return JSValueMakeUndefined(context);
      };
      return JSClassCreate(&def);
    }();
    if (!continuation && delay <= 0 && !fixedTimers && host.wake) {
      clearDeferred();
      readyGeneration = generation;
      host.wake(host.user);
      return;
    }
    const auto wake = JSObjectMake(context, klass, new Wake{weak_from_this(), generation, continuation, delay > 0});
    if (continuation) {
      const JSValueRef argument = wake;
      call(microtask, 1, &argument);
      return;
    }
    clearDeferred();
    readyGeneration = -1;
    const JSValueRef arguments[] = {wake, number(delay)};
    const auto token = call(timer, 2, arguments);
    if (delay > 0 && token) {
      deferred = token;
      deferredGeneration = generation;
      JSValueProtect(context, token);
    }
  }
  uint32_t schedule(int priority, JSObjectRef callback) {
    const auto id = policy.schedule(priority, now());
    JSValueProtect(context, callback);
    callbacks.emplace(id, callback);
    queueChanged = true;
    post(priority <= 2 && deferred ? deferredGeneration : policy.arm());
    return id;
  }
  bool shouldYield() {
    if (!depth) return policy.yield(now());
    if (yielded) return true;
    // react asks at every fiber; read the clock immediately after new work arrives.
    if (!queueChanged && (++yieldChecks & 1) != 0) return false;
    queueChanged = false;
    return yielded = policy.yield(now());
  }
  bool run(int generation, double sliceStart) {
    const auto id = policy.begin(generation, sliceStart, true);
    if (id == -2) {
      post(generation, policy.delayToFrame());
      return false;
    }
    if (id < 0) return false;
    int completion;
    if (id) {
      const auto task = callbacks.extract(uint32_t(id));
      auto callback = task.mapped();
      const auto wasYielded = std::exchange(yielded, false);
      ++depth;
      yieldChecks = 0;
      queueChanged = false;
      const JSValueRef expired = JSValueMakeBoolean(context, policy.expired(now()));
      JSValueRef exception = nullptr;
      const auto continuation = function(call(callback, 1, &expired, &exception));
      if (continuation && !disposed) {
        JSValueProtect(context, continuation);
        callbacks.emplace(uint32_t(id), continuation);
      }
      JSValueUnprotect(context, callback);
      if (disposed) return false;
      if (exception) postError(exception);
      --depth;
      yielded = wasYielded;
      completion = policy.finish(generation, continuation ? 3 : 1, now());
      if (completion & 1) release(uint32_t(id));
    } else {
      completion = policy.finish(generation, 0, now());
    }
    const auto next = (completion >> 1) - 1;
    if (next == 1) {
      post(generation, 0, true);
      return true;
    }
    if (next == 2) post(generation);
    return false;
  }
};

}  // namespace peach::host
