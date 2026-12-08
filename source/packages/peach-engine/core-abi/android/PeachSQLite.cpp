#include "PeachSQLite.h"
#include "OPSqlite.hpp"
#include <NitroModules/Dispatcher.hpp>

namespace {
namespace jsi = facebook::jsi;
namespace react = facebook::react;

class SQLiteInvoker final : public react::CallInvoker {
  jsi::Runtime& runtime_;
  std::shared_ptr<margelo::nitro::Dispatcher> dispatcher_;

public:
  explicit SQLiteInvoker(jsi::Runtime& runtime)
      : runtime_(runtime),
        dispatcher_(margelo::nitro::Dispatcher::getRuntimeGlobalDispatcher(runtime)) {}

  void invokeAsync(react::CallFunc&& callback) noexcept override {
    dispatcher_->runAsync([runtime = &runtime_, callback = std::move(callback)] {
      callback(*runtime);
    });
  }

  void invokeSync(react::CallFunc&& callback) override {
    dispatcher_->runSync([runtime = &runtime_, callback = std::move(callback)] {
      callback(*runtime);
    });
  }
};
}

namespace peach {
void installAndroidSQLite(jsi::Runtime& runtime, std::array<std::string, 3> paths) {
  opsqlite::install(runtime, std::make_shared<SQLiteInvoker>(runtime), paths[0].c_str(), "libsqlite_vec");
  jsi::Object module(runtime);
  module.setProperty(runtime, "getConstants", jsi::Function::createFromHostFunction(runtime,
      jsi::PropNameID::forAscii(runtime, "getConstants"), 0,
      [paths = std::move(paths)](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value*, size_t) {
        const std::array names{"ANDROID_DATABASE_PATH", "ANDROID_FILES_PATH", "ANDROID_EXTERNAL_FILES_PATH"};
        jsi::Object result(runtime);
        for (size_t index = 0; index < paths.size(); index++) {
          result.setProperty(runtime, names[index], paths[index].empty()
              ? jsi::Value::null()
              : jsi::Value(jsi::String::createFromUtf8(runtime, paths[index])));
        }
        result.setProperty(runtime, "IOS_DOCUMENT_PATH", jsi::Value::null());
        result.setProperty(runtime, "IOS_LIBRARY_PATH", jsi::Value::null());
        return result;
      }));
  runtime.global().getPropertyAsObject(runtime, "nativeModuleProxy")
      .setProperty(runtime, "OPSQLite", std::move(module));
}
}
