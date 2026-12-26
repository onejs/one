#include "PeachNitro.h"
#include "PeachAdaptive.h"
#include "../native/JscApiLock.h"
#include "../native/jsi/JscRuntime.h"
#include "HybridOneLaunchScreenSpec.hpp"
#include <NitroModules/HybridObjectRegistry.hpp>
#include <NitroModules/InstallNitro.hpp>
#include <NitroModules/ThreadUtils.hpp>
#include <android/log.h>
#include <android/looper.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <future>
#include <mutex>
#include <stdexcept>
#include <vector>
#ifdef PEACH_ANDROID_REACT_MODULES
#include <fbjni/fbjni.h>
#include "AndroidCallInvoker.h"
#include <ReactCommon/CallInvokerHolder.h>
#include <ReactCommon/NativeMethodCallInvokerHolder.h>
#include <ReactCommon/TurboModuleBinding.h>
#include <react/jni/JMessageQueueThread.h>
#include <react/jni/JRuntimeExecutor.h>
#include <react/nativemodule/defaults/DefaultTurboModules.h>
#include <react/runtime/BridgelessNativeMethodCallInvoker.h>
namespace {
facebook::jni::global_ref<jobject> moduleInstaller;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_peach_core_OneReactModules_bind(JNIEnv*, jobject installer) {
  moduleInstaller = facebook::jni::make_global(installer);
}
#endif

namespace {
class Dispatcher final : public margelo::nitro::Dispatcher {
  JSGlobalContextRef context_;
  std::function<void()> wake_;
  ALooper* looper_;
  int event_;
  std::mutex mutex_;
  std::vector<std::function<void()>> queue_;

  static int readable(int fd, int, void* data) {
    auto& self = *static_cast<Dispatcher*>(data);
    eventfd_t value;
    TEMP_FAILURE_RETRY(eventfd_read(fd, &value));
    std::vector<std::function<void()>> ready;
    {
      std::lock_guard lock(self.mutex_);
      ready.swap(self.queue_);
    }
    auto runReady = [&] {
      for (auto& callback : ready) {
        try {
          peach::JscApiLock lock(self.context_);
          callback();
        } catch (const std::exception& error) {
          __android_log_write(ANDROID_LOG_ERROR, "One", error.what());
        }
      }
    };
#ifdef PEACH_ANDROID_REACT_MODULES
    // a looper callback has no app frame on the stack, so jni class lookups in
    // native module callbacks would only see the boot class loader.
    facebook::jni::ThreadScope::WithClassLoader(runReady);
#else
    runReady();
#endif
    self.wake_();
    return 1;
  }

public:
  Dispatcher(JSGlobalContextRef context, std::function<void()> wake)
      : context_(context), wake_(std::move(wake)), looper_(ALooper_forThread()) {
    if (!looper_) throw std::runtime_error("Nitro requires Android's main looper");
    event_ = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (event_ < 0) throw std::runtime_error("could not create Nitro dispatch event");
    if (ALooper_addFd(looper_, event_, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, readable, this) != 1) {
      close(event_);
      throw std::runtime_error("could not register Nitro with Android's main looper");
    }
    ALooper_acquire(looper_);
  }

  ~Dispatcher() override {
    ALooper_removeFd(looper_, event_);
    ALooper_release(looper_);
    close(event_);
  }

  void runAsync(std::function<void()>&& callback) override {
    std::lock_guard lock(mutex_);
    queue_.push_back(std::move(callback));
    if (queue_.size() == 1) TEMP_FAILURE_RETRY(eventfd_write(event_, 1));
  }

  void runSync(std::function<void()>&& callback) override {
    if (ALooper_forThread() == looper_) {
      peach::JscApiLock lock(context_);
      callback();
      wake_();
    } else {
      auto task = std::make_shared<std::packaged_task<void()>>(std::move(callback));
      auto completed = task->get_future();
      runAsync([task] { (*task)(); });
      completed.get();
    }
  }
};

#ifndef PEACH_ANDROID_SHARED_NITRO
std::weak_ptr<margelo::nitro::Dispatcher> mainDispatcher;
#endif

class LaunchScreen final : public margelo::nitro::one::HybridOneLaunchScreenSpec {
  std::function<void(bool, bool)> present_;
public:
  explicit LaunchScreen(std::function<void(bool, bool)> present)
      : HybridObject(TAG), present_(std::move(present)) {}

  void preventAutoHide() override { present_(true, false); }
  void hide(bool fade) override { present_(false, fade); }
};
}

#ifndef PEACH_ANDROID_SHARED_NITRO
namespace margelo::nitro {
std::string ThreadUtils::getThreadName() {
  char name[16]{};
  pthread_getname_np(pthread_self(), name, sizeof(name));
  return name;
}

void ThreadUtils::setThreadName(const std::string& name) {
  pthread_setname_np(pthread_self(), name.substr(0, 15).c_str());
}

bool ThreadUtils::isUIThread() { return gettid() == getpid(); }

std::shared_ptr<Dispatcher> ThreadUtils::createUIThreadDispatcher() {
  auto dispatcher = mainDispatcher.lock();
  if (!dispatcher) throw std::logic_error("Android's Nitro dispatcher is unavailable");
  return dispatcher;
}
}
#endif

namespace {
std::unique_ptr<facebook::jsi::Runtime> installed;

void* install(JSGlobalContextRef context, void* host, void (*wake)(void*),
    void (*splash)(void*, bool, bool), double width, double height, bool hasHingeSensor,
    float hingeAngle) {
  try {
    auto runtime = std::make_unique<peach::JscRuntime>(context);
    auto dispatcher = std::make_shared<Dispatcher>(context, [host, wake] { wake(host); });
    margelo::nitro::install(*runtime, dispatcher);
#ifndef PEACH_ANDROID_SHARED_NITRO
    mainDispatcher = dispatcher;
#endif
    margelo::nitro::HybridObjectRegistry::registerHybridObjectConstructor("OneLaunchScreen",
        [host, splash] {
          return std::make_shared<LaunchScreen>(
              [host, splash](bool hold, bool fade) { splash(host, hold, fade); });
        });
    peach::registerAndroidAdaptive(context, width, height, hasHingeSensor, hingeAngle);
    installed = std::move(runtime);
#ifdef PEACH_ANDROID_REACT_MODULES
    using namespace facebook::react;
    auto invoker = std::make_shared<peach::AndroidCallInvoker>(*installed);
    if (moduleInstaller) {
      auto installer = std::move(moduleInstaller);
      auto type = installer->getClass();
      auto getQueue = type->getMethod<JavaMessageQueueThread::javaobject()>("nativeQueue");
      auto queue = std::make_shared<JMessageQueueThread>(getQueue(installer));
      auto nativeCalls = NativeMethodCallInvokerHolder::newObjectCxxArgs(
          std::make_shared<BridgelessNativeMethodCallInvoker>(queue));
      auto jsCalls = CallInvokerHolder::newObjectCxxArgs(invoker);
      auto executor = JRuntimeExecutor::newObjectCxxArgs(
          [invoker, looper = ALooper_forThread()](CallFunc&& action) {
            // the manager installs its bindings before the app runs its first import.
            if (ALooper_forThread() == looper) invoker->invokeSync(std::move(action));
            else invoker->invokeAsync(std::move(action));
          });
      auto bind = type->getMethod<void(jlong, JRuntimeExecutor::javaobject,
          CallInvokerHolder::javaobject, NativeMethodCallInvokerHolder::javaobject)>("install");
      bind(installer, reinterpret_cast<jlong>(installed.get()), executor.get(),
          jsCalls.get(), nativeCalls.get());
    } else {
      // expo's manager already provides flags. avoid loading modules that need fabric.
      TurboModuleBinding::install(*installed,
          [invoker, flags = std::shared_ptr<TurboModule>{}](facebook::jsi::Runtime&,
              const std::string& name) mutable -> std::shared_ptr<TurboModule> {
            if (name != "NativeReactNativeFeatureFlagsCxx") return nullptr;
            if (!flags) flags = DefaultTurboModules::getTurboModule(name, invoker);
            return flags;
          });
    }
#endif
    return installed.get();
  } catch (const std::exception& error) {
    __android_log_write(ANDROID_LOG_ERROR, "One", error.what());
    return nullptr;
  }
}

constexpr peach_android_nitro hooks{install, peach::updateAndroidAdaptiveWindow,
    peach::updateAndroidAdaptiveHinge};

[[gnu::constructor]] void registerNitro() { peach_android_set_nitro(&hooks); }
}
