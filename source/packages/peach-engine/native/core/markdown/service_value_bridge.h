#pragma once

#include "../services/service_value.h"
#include "../style/style_policy.h"

#include <array>
#include <cmath>
#include <optional>

namespace peach::markdown {

using services::Value;

class ServiceValueMarkdownBridge {
 public:
  using Value = const peach::services::Value*;

  peach::services::Value object() { return peach::services::Value::object(); }
  peach::services::Value array(size_t capacity) {
    auto out = peach::services::Value::array();
    out.items.reserve(capacity);
    return out;
  }
  [[clang::minsize, gnu::noinline]] peach::services::Value text(std::string_view data) {
    return peach::services::Value(std::string(data));
  }
  peach::services::Value number(double data) { return peach::services::Value(data); }
  peach::services::Value boolean(bool data) { return peach::services::Value(data); }
  [[clang::minsize, gnu::noinline]] void put(peach::services::Value& record, const char* key, peach::services::Value data) {
    record.keys.emplace_back(key);
    record.items.emplace_back(std::move(data));
  }
  [[clang::minsize, gnu::noinline]] void put(peach::services::Value& list, size_t, peach::services::Value data) {
    list.items.emplace_back(std::move(data));
  }

  std::optional<double> numberProperty(Value target, const char* name) {
    const auto* value = property(target, name);
    if (!value || value->kind != PEACH_SERVICE_NUMBER) return {};
    return value->number;
  }
  std::optional<bool> booleanProperty(Value target, const char* name) {
    const auto* value = property(target, name);
    if (!value || value->kind != PEACH_SERVICE_BOOLEAN) return {};
    return value->truthy();
  }
  std::optional<std::string> stringProperty(Value target, const char* name) {
    const auto* value = property(target, name);
    if (!value || value->kind != PEACH_SERVICE_TEXT) return {};
    return value->text;
  }
  std::optional<std::array<float, 4>> colorProperty(Value target, const char* name) {
    const auto value = numberProperty(target, name);
    if (!value || !(*value >= 0 && *value <= UINT32_MAX && *value == std::trunc(*value)))
      return {};
    const auto [r, g, b, a] = peach_style_policy::rgbaChannels(*value);
    return std::array<float, 4>{float(r), float(g), float(b), float(a)};
  }

 private:
  const peach::services::Value* property(Value target, const char* name) {
    if (!target || target->kind != PEACH_SERVICE_OBJECT) return nullptr;
    const auto& value = target->get(name);
    return value.defined() ? &value : nullptr;
  }
};

}  // namespace peach::markdown
