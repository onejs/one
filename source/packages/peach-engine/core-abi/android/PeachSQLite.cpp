#include "PeachSQLite.h"
#include "OPSqlite.hpp"
#include "AndroidCallInvoker.h"

namespace jsi = facebook::jsi;

namespace peach {
void installAndroidSQLite(jsi::Runtime& runtime, std::array<std::string, 3> paths) {
  opsqlite::install(runtime, std::make_shared<AndroidCallInvoker>(runtime), paths[0].c_str(), "libsqlite_vec");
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
