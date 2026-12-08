#pragma once
#include "../native/PeachModuleRegistry.h"
#include <memory>
namespace margelo::nitro { class Dispatcher; }
namespace peach {
void installObjectiveCModules(facebook::jsi::Runtime&, std::shared_ptr<margelo::nitro::Dispatcher>);
}
