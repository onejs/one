#include "PeachHybridView.h"
#include <map>
#include <stdexcept>

namespace peach {
static std::map<std::string, HybridViewFactory>& factories() {
  static std::map<std::string, HybridViewFactory> value;
  return value;
}
void registerHybridView(const std::string& name, HybridViewFactory factory) {
  if (!factories().emplace(name, std::move(factory)).second)
    throw std::invalid_argument("duplicate Nitro Hybrid View: " + name);
}
bool hasHybridView(const std::string& name) { return factories().contains(name); }
HybridView hybridView(const std::string& name, std::shared_ptr<margelo::nitro::HybridObject> object) {
  return factories().at(name)(std::move(object));
}
}
