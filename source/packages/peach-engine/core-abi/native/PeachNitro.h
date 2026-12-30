#pragma once
#include <JavaScriptCore/JavaScript.h>
#include <jsi/jsi.h>
#include <memory>

namespace peach {
class MainDispatcher;
std::unique_ptr<facebook::jsi::Runtime> createNitroRuntime(
    JSGlobalContextRef context, std::shared_ptr<MainDispatcher> dispatcher);
}
