#ifndef PEACH_ANIMATION_VALUE_H_
#define PEACH_ANIMATION_VALUE_H_
#include "../core/services/service_value.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>
#include <vector>

namespace peach_animation {
using Value = peach::services::Value;
using peach::services::record;
inline bool number(const Value &v) { return v.kind == PEACH_SERVICE_NUMBER; }
inline bool string(const Value &v) { return v.kind == PEACH_SERVICE_TEXT; }
inline bool object(const Value &v) { return v.kind == PEACH_SERVICE_OBJECT; }
inline bool array(const Value &v) { return v.kind == PEACH_SERVICE_ARRAY; }
inline bool present(const Value &v) {
  return v.defined() && v.kind != PEACH_SERVICE_NULL;
}
inline bool yes(const Value &v) {
  return v.kind == PEACH_SERVICE_BOOLEAN && v.number == 1;
}
inline bool no(const Value &v) {
  return v.kind == PEACH_SERVICE_BOOLEAN && v.number == 0;
}
inline double finite(const Value &v, double fallback) {
  return number(v) && std::isfinite(v.number) ? v.number : fallback;
}
inline double clamp(double x) { return std::max(0., std::min(1., x)); }
inline Value list(std::initializer_list<Value> items = {}) {
  auto v = Value::array();
  v.items = items;
  return v;
}
inline const Value &at(const Value &v, size_t i) {
  static const Value absent;
  return i < v.items.size() ? v.items[i] : absent;
}
inline Value fallback(const Value &v, const Value &other) {
  return present(v) ? v : other;
}
inline Value merge(Value base, const Value &update) {
  if (!object(base))
    base = Value::object();
  for (size_t i = 0; i < update.keys.size(); ++i)
    base.set(update.keys[i], update.items[i]);
  return base;
}
inline bool equal(const Value &a, const Value &b) {
  if (a.kind != b.kind)
    return false;
  if (object(a)) {
    if (a.keys.size() != b.keys.size())
      return false;
    for (const auto &key : a.keys)
      if (!b.has(key) || !equal(a.get(key), b.get(key)))
        return false;
    return true;
  }
  if (array(a)) {
    if (a.items.size() != b.items.size())
      return false;
    for (size_t i = 0; i < a.items.size(); ++i)
      if (!equal(a.items[i], b.items[i]))
        return false;
    return true;
  }
  return a.same(b);
}
inline std::vector<std::string> unionKeys(const Value &a, const Value &b) {
  auto keys = a.keys;
  for (const auto &key : b.keys)
    if (std::find(keys.begin(), keys.end(), key) == keys.end())
      keys.push_back(key);
  return keys;
}
inline std::pair<Value, Value> changes(const Value &a, const Value &b) {
  if (equal(a, b))
    return {Value::null(), Value::null()};
  if (!object(a) || !object(b))
    return {fallback(a, Value::null()), fallback(b, Value::null())};
  Value from = Value::object(), to = Value::object();
  for (const auto &key : unionKeys(a, b)) {
    if (!b.has(key))
      from.set(key, a.get(key));
    else if (!a.has(key))
      to.set(key, b.get(key));
    else {
      auto pair = changes(a.get(key), b.get(key));
      if (pair.first.kind != PEACH_SERVICE_NULL &&
          pair.second.kind != PEACH_SERVICE_NULL) {
        from.set(key, std::move(pair.first));
        to.set(key, std::move(pair.second));
      }
    }
  }
  return {from.keys.empty() ? Value::null() : from,
          to.keys.empty() ? Value::null() : to};
}
inline std::string numericText(double n) {
  if (n == 0)
    return "0";
  if (std::isnan(n))
    return "NaN";
  if (!std::isfinite(n))
    return n < 0 ? "-Infinity" : "Infinity";
  char buffer[128];
  auto result = std::to_chars(buffer, buffer + sizeof(buffer), n, std::chars_format::general);
  std::string text(buffer, result.ptr);
  const auto e = text.find('e');
  if (e == std::string::npos)
    return text;
  const int exponent = std::strtol(text.c_str() + e + 1, nullptr, 10);
  auto mantissa = text.substr(0, e);
  if (exponent >= -6 && exponent < 21) {
    const bool negative = mantissa[0] == '-';
    if (negative)
      mantissa.erase(0, 1);
    const auto dot = mantissa.find('.');
    int position = dot == std::string::npos ? static_cast<int>(mantissa.size())
                                            : static_cast<int>(dot);
    if (dot != std::string::npos)
      mantissa.erase(dot, 1);
    position += exponent;
    if (position <= 0)
      mantissa = "0." + std::string(-position, '0') + mantissa;
    else if (position >= static_cast<int>(mantissa.size()))
      mantissa += std::string(position - mantissa.size(), '0');
    else
      mantissa.insert(position, ".");
    return (negative ? "-" : "") + mantissa;
  }
  return mantissa + "e" + (exponent >= 0 ? "+" : "") + std::to_string(exponent);
}
} // namespace peach_animation
#endif
