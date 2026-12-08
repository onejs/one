#pragma once

#include "../../native/animation/kernel_worklet.h"
#include "../../native/animation/spring.h"
#include "../../native/core/scene_slots.h"
#include "../value/motion_source.h"

#include <node_api.h>

#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace peach {
namespace napi_worklet {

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
  using Value = napi_worklet::Value;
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

}  // namespace napi_worklet

struct NapiValueHost : napi_worklet::Host {
  explicit NapiValueHost(napi_env env) : Host{env} {}
  bool truthy(Value v) const {
    napi_value coerced;
    bool result = false;
    if (napi_coerce_to_bool(env, v.ref, &coerced) == napi_ok) napi_get_value_bool(env, coerced, &result);
    return result;
  }
  bool object(Value v) const {
    napi_valuetype type;
    return napi_typeof(env, v.ref, &type) == napi_ok && type == napi_object;
  }
  bool hasProperty(Value v, const char* key) const {
    bool present = false;
    napi_has_named_property(env, v.ref, key, &present);
    return present;
  }
  std::string describe(Value v) const {
    napi_value result;
    return napi_coerce_to_string(env, v.ref, &result) == napi_ok ? string({env, result}) : std::string{};
  }
  Value semantic(Value, double) const { return undefined(); }
  bool failed() const {
    bool pending = false;
    napi_is_exception_pending(env, &pending);
    return pending;
  }
  uint32_t arrayLength(Value v) const {
    uint32_t size = 0;
    napi_get_array_length(env, v.ref, &size);
    return size;
  }
  double coerceNumber(Value v) const {
    napi_value result;
    double n = NAN;
    if (napi_coerce_to_number(env, v.ref, &result) == napi_ok) napi_get_value_double(env, result, &n);
    return n;
  }
  bool isNumber(Value v) const {
    napi_valuetype type;
    return napi_typeof(env, v.ref, &type) == napi_ok && type == napi_number;
  }
  bool isArray(Value v) const {
    bool result = false;
    napi_is_array(env, v.ref, &result);
    return result;
  }
  Value numbers(std::span<const double> values) const {
    napi_value result;
    napi_create_array_with_length(env, values.size(), &result);
    for (size_t i = 0; i < values.size(); ++i)
      napi_set_element(env, result, i, value(values[i]).ref);
    return {env, result};
  }
  Value list(std::span<const Value> values) const {
    napi_value result;
    napi_create_array_with_length(env, values.size(), &result);
    for (size_t i = 0; i < values.size(); ++i) napi_set_element(env, result, i, values[i].ref);
    return {env, result};
  }
  void set(Value target, const char* name, Value field) const {
    napi_set_named_property(env, target.ref, name, field.ref);
  }
  Value pair(const char* first, Value a, const char* second, Value b) const {
    napi_value result;
    napi_create_object(env, &result);
    napi_set_named_property(env, result, first, a.ref);
    napi_set_named_property(env, result, second, b.ref);
    return {env, result};
  }
  Value error(const char* message) const {
    if (!failed()) napi_throw_error(env, nullptr, message);
    return {env, nullptr};
  }
};

namespace napi_worklet {

template<class T> napi_value typedArray(napi_env env, napi_typedarray_type type, std::span<const T> values) {
  void* storage;
  napi_value buffer, result;
  napi_create_arraybuffer(env, values.size_bytes(), &storage, &buffer);
  if (!values.empty()) std::memcpy(storage, values.data(), values.size_bytes());
  napi_create_typedarray(env, type, values.size(), buffer, 0, &result);
  return result;
}

}  // namespace napi_worklet

template<class Call>
std::optional<napi_value> napiMotionValue(napi_env env, std::string_view op, const Call& call) {
  const auto reject = [](napi_env env, const char* message) -> napi_value {
    napi_throw_error(env, nullptr, message);
    return nullptr;
  };
  const auto number = [](napi_env env, double value) { return napi_worklet::Host{env}.value(value).ref; };
  const auto boolean = [](napi_env env, bool value) {
    napi_value result;
    napi_get_boolean(env, value, &result);
    return result;
  };
  using napi_worklet::typedArray;

  if (op == "resolveMotion" && call.size == 4) {
    NapiValueHost host(env);
    return peach::motion_source::resolve(host, {env, call.args[1]}, call.num(2), call.num(3)).ref;
  }
  if (op == "interpolateMotion" && call.size == 4) {
    NapiValueHost host(env);
    return peach::motion_source::interpolation(host, {env, call.args[1]}, {env, call.args[2]}, {env, call.args[3]}).ref;
  }
  static constexpr napi_type_tag motionSourceTag{0x39500af6ea5b4498ull, 0x89357821916edd02ull};
  if (op == "prepareMotion" && call.size == 3) {
    NapiValueHost host(env);
    auto source = std::make_unique<peach::motion_source::Source>();
    const auto inputCount = peach::motion_source::scalar(host, {env, call.args[2]});
    if (!peach::motion_source::prepare(host, {env, call.args[1]}, inputCount, *source))
      return host.error("invalid kernel source").ref;
    napi_value handle;
    if (napi_create_object(env, &handle) != napi_ok ||
        napi_type_tag_object(env, handle, &motionSourceTag) != napi_ok ||
        napi_wrap(env, handle, source.get(), [](napi_env, void* ptr, void*) {
          delete static_cast<peach::motion_source::Source*>(ptr);
        }, nullptr, nullptr) != napi_ok) return reject(env, "cannot create native motion source");
    source.release();
    return handle;
  }
  if ((op == "sampleMotion" || op == "motionRecord") && call.size == 4) {
    NapiValueHost host(env);
    bool valid = false;
    void* state = nullptr;
    if (napi_check_object_type_tag(env, call.args[1], &motionSourceTag, &valid) != napi_ok || !valid ||
        napi_unwrap(env, call.args[1], &state) != napi_ok)
      return host.error("invalid kernel source").ref;
    auto& source = *static_cast<peach::motion_source::Source*>(state);
    const auto clock = call.num(3);
    if (op == "sampleMotion")
      return peach::motion_source::sample(host, source, {env, call.args[2]}, clock).ref;
    const auto ids = call.template array<uint8_t>(2, napi_uint8_array);
    if (host.failed() || ids.size() > 8192 || ids.size() != source.inputCount * sizeof(uint64_t))
      return host.error("invalid kernel inputs").ref;
    const auto bytes = peach::motion_source::record(source, clock, ids);
    return typedArray<uint8_t>(env, napi_uint8_array, bytes);
  }
  static constexpr napi_type_tag builderTag{0x542d6a2735274018ull, 0x8bd79eef19280886ull};
  if (op == "kernelBuilder" && call.size == 1) {
    napi_value builder;
    napi_create_object(env, &builder);
    auto state = std::make_unique<peach::kernels::Builder>();
    if (napi_type_tag_object(env, builder, &builderTag) != napi_ok ||
        napi_wrap(env, builder, state.get(), [](napi_env, void* ptr, void*) {
          delete static_cast<peach::kernels::Builder*>(ptr);
        }, nullptr, nullptr) != napi_ok) return reject(env, "cannot create native kernel builder");
    state.release();
    return builder;
  }
  if (op == "kernelIntern" && call.size == 5) {
    bool valid = false, table = false;
    void* state = nullptr;
    uint32_t offset = 0;
    if (napi_check_object_type_tag(env, call.args[1], &builderTag, &valid) != napi_ok || !valid ||
        napi_unwrap(env, call.args[1], &state) != napi_ok ||
        napi_get_value_bool(env, call.args[2], &table) != napi_ok ||
        napi_get_value_uint32(env, call.args[3], &offset) != napi_ok)
      return reject(env, "invalid native kernel builder");
    return number(env, static_cast<peach::kernels::Builder*>(state)->intern(table, offset,
        call.template array<double>(4, napi_float64_array)));
  }
  if (op == "validKernel" && call.size == 4) {
    bool strict = false;
    napi_get_value_bool(env, call.args[3], &strict);
    NapiValueHost host(env);
    peach_kernel_ir::Kernel kernel;
    return boolean(env, peach::kernels::read(host, {env, call.args[1]}, kernel, strict) &&
        peach::kernels::valid(kernel, call.num(2)));
  }
  if (op == "lowerWorkletKernel" && call.size == 4) {
    napi_worklet::Host host{env};
    return peach_kernel_worklet::lower(host, {env, call.args[1]}, {env, call.args[2]}, {env, call.args[3]}).ref;
  }
  if (op == "sampleKernel" && call.size == 3) {
    const auto words = call.template array<double>(1, napi_float64_array);
    const auto inputs = call.template array<double>(2, napi_float64_array);
    peach_kernel_ir::Kernel kernel;
    if (words.size() < peach_kernel_ir::kHeaderWords ||
        inputs.size() > std::numeric_limits<int>::max() ||
        peach_kernel_ir::read(words.data(), words.size(), kernel, int(inputs.size())) != words.size()) {
      napi_throw_type_error(env, nullptr, "invalid kernel sample");
      return nullptr;
    }
    peach_kernel_ir::run(kernel, inputs.data());
    napi_value result;
    napi_create_array_with_length(env, kernel.values.size(), &result);
    for (size_t i = 0; i < kernel.values.size(); ++i)
      napi_set_element(env, result, i, number(env, kernel.values[i]));
    return result;
  }
  if (op == "springLeaf" && call.size == 6) {
    napi_worklet::Host host{env};
    const napi_worklet::Value config{env, call.args[3]}, duration{env, call.args[5]};
    const auto numeric = [&](napi_worklet::Value value) {
      double result;
      return napi_get_value_double(env, value.ref, &result) == napi_ok ? result : NAN;
    };
    const auto field = [&](const char* key) { return numeric(config[key]); };
    bool clamp = false;
    napi_get_value_bool(env, config["overshootClamping"].ref, &clamp);
    const auto profile = config["uikit"];
    double epsilon = field("uikitRestEpsilon"), response = NAN, ratio = NAN;
    if (!host.isUndefined(profile) && !host.isNull(profile)) {
      response = numeric(profile[0]);
      ratio = numeric(profile[1]);
      const auto pixels = profile[2], span = profile[3];
      if (std::isnan(epsilon) && !host.isUndefined(pixels) && !host.isNull(pixels)) {
        const double scale = peach_core_scene::sceneDevice().scale;
        epsilon = numeric(pixels) / (std::isfinite(scale) && scale > 0 ? scale : 1) /
            (host.isUndefined(span) || host.isNull(span) ? 1 : numeric(span));
      }
    }
    const auto spring = peach_spring::resolve({
      field("stiffness"), field("damping"), field("mass"), field("bounciness"),
      field("speed"), field("tension"), field("friction"), field("velocity"),
      double(clamp), field("restDisplacementThreshold"), field("restSpeedThreshold"),
      field("restVelocityThreshold"), epsilon, field("animationKitScalarEpsilon"), response, ratio,
    });
    const double from = numeric({env, call.args[1]}), to = numeric({env, call.args[2]}),
        anchor = numeric({env, call.args[4]}), fixed = numeric(duration);
    const double rest = peach_spring::graphDuration(spring, from, to, anchor, 0, fixed);
    napi_value result;
    if (std::isnan(rest) || (std::isnan(fixed) && !host.isUndefined(duration))) {
      napi_get_null(env, &result);
      return result;
    }
    const double parameters[] = {anchor, from, to, spring.stiffness, spring.damping,
        spring.mass, spring.initialVelocity, rest, 0};
    napi_create_array_with_length(env, std::size(parameters), &result);
    for (size_t i = 0; i < std::size(parameters); ++i)
      napi_set_element(env, result, i, number(env, parameters[i]));
    return result;
  }
  return std::nullopt;
}

}  // namespace peach
