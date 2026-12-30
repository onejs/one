#include "PeachNitro.h"
#include "PeachDispatcher.h"
#include "jsi/JscRuntime.h"
#include "PeachModuleRegistry.h"
#include <NitroModules/InstallNitro.hpp>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#ifdef __APPLE__
#include <dispatch/dispatch.h>
#else
#include <thread>
#endif

namespace {

using DeferredLoader = void (*)();

struct DeferredLoaderStore {
  std::mutex mutex;
  std::unordered_map<std::string, DeferredLoader> loaders;
  std::unordered_set<std::string> loaded;
};

DeferredLoaderStore& deferredLoaders() {
  static auto* store = new DeferredLoaderStore();
  return *store;
}

struct PrepareCallbacks {
  uint64_t nextId = 1;
  std::unordered_map<uint64_t, facebook::jsi::Function> pending;
};

void dispatchOffMain(std::function<void()> work) {
#ifdef __APPLE__
  auto* box = new std::function<void()>(std::move(work));
  dispatch_async_f(
      dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0),
      box,
      [](void* ctx) {
        auto* fn = static_cast<std::function<void()>*>(ctx);
        (*fn)();
        delete fn;
      });
#else
  std::thread(std::move(work)).detach();
#endif
}

}  // namespace

extern "C" __attribute__((visibility("default"))) void PeachRegisterDeferredHybridLoader(
    const char* name, DeferredLoader load) {
  if (!name || !load) return;
  auto& store = deferredLoaders();
  std::lock_guard lock(store.mutex);
  store.loaders[name] = load;
}

namespace peach {
std::unique_ptr<facebook::jsi::Runtime> createNitroRuntime(
    JSGlobalContextRef context, std::shared_ptr<MainDispatcher> dispatcher) {
  if (!context || !dispatcher) throw std::invalid_argument("Nitro requires a context and dispatcher");
  auto runtime = std::make_unique<JscRuntime>(context, [dispatcher] { dispatcher->wake(); });
  margelo::nitro::install(*runtime, dispatcher);
  installNativeModules(*runtime, std::move(dispatcher));
  auto schedule = nativeRuntimeScheduler(*runtime);
  auto callbacks = std::make_shared<PrepareCallbacks>();
  // returns true if warming off-main (invoking onDone(error?) on the JS thread), or false if already ready.
  runtime->global().setProperty(
      *runtime,
      "__peachPrepareHybridObject",
      facebook::jsi::Function::createFromHostFunction(
          *runtime,
          facebook::jsi::PropNameID::forAscii(*runtime, "__peachPrepareHybridObject"),
          2,
          [schedule = std::move(schedule), callbacks = std::move(callbacks)](
              facebook::jsi::Runtime& rt,
              const facebook::jsi::Value&,
              const facebook::jsi::Value* args,
              size_t count) -> facebook::jsi::Value {
            if (count < 2 || !args[0].isString() || !args[1].isObject() ||
                !args[1].asObject(rt).isFunction(rt)) {
              return facebook::jsi::Value(false);
            }
            const std::string name = args[0].getString(rt).utf8(rt);
            DeferredLoader loader = nullptr;
            {
              auto& store = deferredLoaders();
              std::lock_guard lock(store.mutex);
              if (store.loaded.count(name)) return facebook::jsi::Value(false);
              const auto it = store.loaders.find(name);
              if (it == store.loaders.end()) return facebook::jsi::Value(false);
              loader = it->second;
            }
            const uint64_t id = callbacks->nextId++;
            callbacks->pending.emplace(id, args[1].asObject(rt).asFunction(rt));
            std::weak_ptr<PrepareCallbacks> weakCallbacks = callbacks;
            dispatchOffMain([name, loader, id, schedule, weakCallbacks]() {
              std::string error;
              try {
                loader();
                auto& store = deferredLoaders();
                std::lock_guard lock(store.mutex);
                store.loaded.insert(name);
              } catch (const std::exception& ex) {
                error = ex.what();
              } catch (...) {
                error = "failed to load native service " + name;
              }
              schedule([id, weakCallbacks, error = std::move(error)](facebook::jsi::Runtime& jsRt) {
                auto live = weakCallbacks.lock();
                if (!live) return;
                const auto it = live->pending.find(id);
                if (it == live->pending.end()) return;
                auto fn = std::move(it->second);
                live->pending.erase(it);
                if (error.empty()) {
                  fn.call(jsRt);
                } else {
                  fn.call(jsRt, facebook::jsi::String::createFromUtf8(jsRt, error));
                }
              });
            });
            return facebook::jsi::Value(true);
          }));
  return runtime;
}
}
