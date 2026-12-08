#pragma once

#include "../../native/animation/kernel_worklet.h"

#include <node_api.h>

#include <array>

namespace peach::linux_host {
namespace worklet {

struct Value {
  napi_env env;
  napi_value ref;

  Value operator[](Value key) const {
    napi_value property;
    napi_get_undefined(env, &property);
    napi_get_property(env, ref, key.ref, &property);
    return {env, property};
  }
  Value operator[](const char* key) const {
    napi_value property;
    napi_get_undefined(env, &property);
    napi_get_named_property(env, ref, key, &property);
    return {env, property};
  }
  Value operator[](unsigned key) const {
    napi_value property;
    napi_get_undefined(env, &property);
    napi_get_element(env, ref, key, &property);
    return {env, property};
  }
  Value operator[](int key) const { return (*this)[unsigned(key)]; }
  bool operator==(Value other) const {
    bool equal = false;
    napi_strict_equals(env, ref, other.ref, &equal);
    return equal;
  }
};

struct Host {
  using Value = worklet::Value;
  napi_env env;

  Value undefined() const {
    napi_value ref;
    napi_get_undefined(env, &ref);
    return {env, ref};
  }
  Value array() const {
    napi_value ref;
    napi_create_array(env, &ref);
    return {env, ref};
  }
  Value value(Value value) const { return value; }
  Value value(double number) const {
    napi_value ref;
    napi_create_double(env, number, &ref);
    return {env, ref};
  }
  Value value(const char* text) const {
    napi_value ref;
    napi_create_string_utf8(env, text, NAPI_AUTO_LENGTH, &ref);
    return {env, ref};
  }
  bool isNull(Value value) const {
    napi_value null;
    napi_get_null(env, &null);
    return value == Value{env, null};
  }
  bool isUndefined(Value value) const { return value == undefined(); }
  bool isString(Value value) const {
    napi_valuetype type = napi_undefined;
    napi_typeof(env, value.ref, &type);
    return type == napi_string;
  }
  double number(Value value) const {
    double result = 0;
    napi_get_value_double(env, value.ref, &result);
    return result;
  }
  std::string string(Value value) const {
    size_t size;
    if (napi_get_value_string_utf8(env, value.ref, nullptr, 0, &size) != napi_ok) return {};
    std::string result(size, '\0');
    napi_get_value_string_utf8(env, value.ref, result.data(), size + 1, &size);
    return result;
  }
  template <class... Args>
  Value call(Value receiver, const char* method, Args... args) const {
    const std::array<napi_value, sizeof...(Args)> arguments{value(args).ref...};
    napi_value result = undefined().ref;
    napi_call_function(env, receiver.ref, receiver[method].ref, arguments.size(), arguments.data(), &result);
    return {env, result};
  }
};

}  // namespace worklet
}  // namespace peach::linux_host
