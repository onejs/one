#pragma once
#include <JavaScriptCore/JavaScript.h>
#include <jsi/jsi.h>
#include <memory>

namespace margelo::nitro { class Dispatcher; }
namespace peach {
std::unique_ptr<facebook::jsi::Runtime> createNitroRuntime(
    JSGlobalContextRef context, std::shared_ptr<margelo::nitro::Dispatcher> dispatcher);
}
