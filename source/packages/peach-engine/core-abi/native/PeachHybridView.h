#pragma once
#include <NitroModules/HybridObject.hpp>
#include <functional>
#include <memory>
#include <string>

namespace peach {
struct HybridView {
  std::shared_ptr<margelo::nitro::HybridObject> object;
  std::function<void*()> view;
  std::function<void()> before;
  std::function<void()> after;
  std::function<void()> drop;
};
using HybridViewFactory = std::function<HybridView(std::shared_ptr<margelo::nitro::HybridObject>)>;
void registerHybridView(const std::string& name, HybridViewFactory factory);
bool hasHybridView(const std::string& name);
HybridView hybridView(const std::string& name, std::shared_ptr<margelo::nitro::HybridObject> object);
}
