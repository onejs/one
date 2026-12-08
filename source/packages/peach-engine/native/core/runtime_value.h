#ifndef PEACH_SHELL_RUNTIME_VALUE_H_
#define PEACH_SHELL_RUNTIME_VALUE_H_
#include "value_codec.h"
#include "../animation/value.h"
#include <initializer_list>
#include <string>
#include <utility>

// the value tree shell code builds and reads. typescript sends one with
// writeNativeValue and the export decodes it with peach::value::decode; a
// result goes back through peach::value::result and readNativeValue
// (plans/peach/native-link.md, "Value trees").
namespace peach::shell {
using Value = peach::services::Value;
inline Value object(std::initializer_list<std::pair<std::string, Value>> fields) {
  return peach::services::record(fields);
}
inline Value list(std::initializer_list<Value> items = {}) {
  auto result = Value::array();
  result.items = items;
  return result;
}
inline bool present(const Value& value) { return value.defined() && value.kind != PEACH_SERVICE_NULL; }
inline bool truthy(const Value& value) { return value.truthy(); }
inline unsigned length(const Value& value) { return static_cast<unsigned>(value.items.size()); }
inline bool isNumber(const Value& value) { return value.kind == PEACH_SERVICE_NUMBER; }
inline bool isString(const Value& value) { return value.kind == PEACH_SERVICE_TEXT; }
inline bool isArray(const Value& value) { return value.kind == PEACH_SERVICE_ARRAY; }
using peach::value::isFunction;
using peach::value::isObject;
inline bool isText(const Value& value, const char* text) { return isString(value) && value.text == text; }
inline bool isTrue(const Value& value) { return value.kind == PEACH_SERVICE_BOOLEAN && value.number == 1; }
// javascript String(value) for the leaves value trees carry
inline std::string jsText(const Value& value) {
  if (isString(value)) return value.text;
  if (isNumber(value)) return peach_animation::numericText(value.number);
  if (value.kind == PEACH_SERVICE_BOOLEAN) return value.number == 1 ? "true" : "false";
  return value.kind == PEACH_SERVICE_NULL ? "null" : "undefined";
}
}
#endif
