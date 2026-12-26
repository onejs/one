#ifndef PEACH_SERVICE_VALUE_H_
#define PEACH_SERVICE_VALUE_H_

#include "peach_core_services.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <memory>
#include <type_traits>
#include <vector>

struct peach_service_resource {
  void* user;
  void (*release)(void*);
  ~peach_service_resource() { if (release) release(user); }
};

struct peach_service_value {
  peach_service_value_kind kind = PEACH_SERVICE_UNDEFINED;
  bool raw = false;
  double number = 0;
  uint64_t event_id = 0;
  std::string text;
  std::shared_ptr<peach_service_resource> resource;
  std::vector<std::string> keys;
  std::vector<peach_service_value> items;

  peach_service_value() = default;
  explicit peach_service_value(peach_service_value_kind type) : kind(type) {}
  peach_service_value(double value) : kind(PEACH_SERVICE_NUMBER), number(value) {}
  peach_service_value(bool value) : kind(PEACH_SERVICE_BOOLEAN), number(value) {}
  template <class Integer, std::enable_if_t<std::is_integral_v<Integer> && !std::is_same_v<Integer, bool>, int> = 0>
  peach_service_value(Integer value) : kind(PEACH_SERVICE_NUMBER), number(static_cast<double>(value)) {}
  peach_service_value(const char* value) : kind(PEACH_SERVICE_TEXT), text(value) {}
  peach_service_value(std::string value) : kind(PEACH_SERVICE_TEXT), text(std::move(value)) {}
  static peach_service_value object() { return peach_service_value(PEACH_SERVICE_OBJECT); }
  static peach_service_value array() { return peach_service_value(PEACH_SERVICE_ARRAY); }
  static peach_service_value null() { return peach_service_value(PEACH_SERVICE_NULL); }
  bool defined() const { return kind != PEACH_SERVICE_UNDEFINED; }
  std::string_view rawBytes() const {
    if (raw && resource && resource->user) {
      const auto* buf = static_cast<const std::string*>(resource->user);
      const size_t off = static_cast<size_t>(event_id >> 32);
      const size_t len = static_cast<size_t>(event_id & 0xffffffffu);
      return std::string_view(buf->data() + off, len);
    }
    return text;
  }
  bool truthy() const {
    if (!defined() || kind == PEACH_SERVICE_NULL) return false;
    if (kind == PEACH_SERVICE_RESOURCE && text == "bigint") return number != 0;
    if (kind == PEACH_SERVICE_BOOLEAN || kind == PEACH_SERVICE_NUMBER) return number != 0 && !std::isnan(number);
    return kind != PEACH_SERVICE_TEXT || !(raw ? rawBytes().empty() : text.empty());
  }
  const peach_service_value& get(std::string_view name) const {
    static const peach_service_value absent;
    auto found = std::find(keys.begin(), keys.end(), name);
    return found == keys.end() ? absent : items[found - keys.begin()];
  }
  // reads like a javascript member access: an absent key or index is undefined
  const peach_service_value& operator[](std::string_view name) const { return get(name); }
  const peach_service_value& operator[](size_t index) const {
    static const peach_service_value absent;
    return kind == PEACH_SERVICE_ARRAY && index < items.size() ? items[index] : absent;
  }
  // the named member to change in place, added as undefined when absent
  peach_service_value& field(std::string_view name) {
    auto found = std::find(keys.begin(), keys.end(), name);
    if (found != keys.end()) return items[found - keys.begin()];
    keys.emplace_back(name);
    return items.emplace_back();
  }
  bool has(std::string_view name) const { return std::find(keys.begin(), keys.end(), name) != keys.end(); }
  peach_service_value& set(std::string name, peach_service_value value) {
    auto found = std::find(keys.begin(), keys.end(), name);
    if (found == keys.end()) { keys.push_back(std::move(name)); items.push_back(std::move(value)); }
    else items[found - keys.begin()] = std::move(value);
    return *this;
  }
  bool same(const peach_service_value& other) const {
    if (kind != other.kind) return false;
    if (kind == PEACH_SERVICE_RESOURCE) return resource == other.resource;
    if (kind == PEACH_SERVICE_NUMBER)
      return (std::isnan(number) && std::isnan(other.number)) ||
          (number == other.number && (number != 0 || std::signbit(number) == std::signbit(other.number)));
    if (kind == PEACH_SERVICE_TEXT)
      return (raw ? rawBytes() : std::string_view(text)) ==
          (other.raw ? other.rawBytes() : std::string_view(other.text));
    if (number != other.number || text != other.text || keys != other.keys || items.size() != other.items.size()) return false;
    for (size_t i = 0; i < items.size(); ++i) if (!items[i].same(other.items[i])) return false;
    return true;
  }
};

namespace peach::services {
using Value = peach_service_value;
inline Value record(std::initializer_list<std::pair<std::string, Value>> fields) {
  auto value = Value::object();
  for (const auto& field : fields) value.set(field.first, field.second);
  return value;
}
}

#endif
