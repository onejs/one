#pragma once

#include "../core/bridge-commit.h"
#include "../core/calls.h"
#include "../mount/PeachMeasurement.h"
#include "../peach_core_gesture.h"
#include "DesktopMetrics.h"

#include <node_api.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <cstring>
#include <string>
#include <vector>

// the node-api side of the core call table (specs/peach/core-abi/core-calls.md): a host's
// operate entry hands every op the core answers to callCore and keeps the rest
namespace peach::napi {

using CoreValue = peach::services::Value;

struct HeldFunction {
  napi_env env;
  napi_ref function;
};
inline void releaseFunction(void* held) {
  auto* function = static_cast<HeldFunction*>(held);
  napi_delete_reference(function->env, function->function);
  delete function;
}
inline napi_value heldFunction(napi_env env, const CoreValue& value) {
  if (value.kind != PEACH_SERVICE_RESOURCE || !value.resource || value.resource->release != releaseFunction)
    return nullptr;
  napi_value function = nullptr;
  napi_get_reference_value(env, static_cast<HeldFunction*>(value.resource->user)->function, &function);
  return function;
}

inline std::string utf8(napi_env env, napi_value value) {
  size_t length = 0;
  if (napi_get_value_string_utf8(env, value, nullptr, 0, &length) != napi_ok) return {};
  std::string text(length, '\0');
  napi_get_value_string_utf8(env, value, text.data(), length + 1, &length);
  return text;
}

struct Call {
  napi_env env;
  std::array<napi_value, 18> args{};
  size_t size = args.size();
  void* owner = nullptr;

  Call(napi_env env, napi_callback_info info) : env(env) {
    napi_get_cb_info(env, info, &size, args.data(), nullptr, &owner);
    if (size > args.size()) size = args.size();
  }

  bool operation(uint32_t& op) const {
    double value;
    if (!size || napi_get_value_double(env, args[0], &value) != napi_ok) return false;
    const auto code = uint32Field(value);
    if (!code) return false;
    op = *code;
    return true;
  }

  double num(size_t index) const {
    double result = 0;
    if (index < size) napi_get_value_double(env, args[index], &result);
    return result;
  }

  std::string string(size_t index) const {
    return index < size ? utf8(env, args[index]) : std::string{};
  }

  std::span<const napi_value> rest() const { return {args.data() + 1, size ? size - 1 : 0}; }

  void skip() {
    if (size) {
      std::move(args.begin() + 1, args.begin() + size, args.begin());
      --size;
    }
  }

  peach_node node(size_t index) const { return core_calls::handleFromNumber(num(index)); }
  peach_resource resource(size_t index) const { return core_calls::handleFromNumber<peach_resource>(num(index)); }

  template<class T> std::optional<std::span<T>> typedArray(size_t index, napi_typedarray_type expected) const {
    size_t length = 0;
    void* data = nullptr;
    napi_typedarray_type type;
    if (index >= size || napi_get_typedarray_info(env, args[index], &type, &length, &data, nullptr, nullptr)
        != napi_ok || type != expected || (length && !data))
      return std::nullopt;
    return std::span<T>(static_cast<T*>(data), length);
  }

  template<class T> std::span<T> array(size_t index, napi_typedarray_type expected) const {
    return typedArray<T>(index, expected).value_or(std::span<T>{});
  }

  void reference(size_t index, napi_ref& ref) const {
    if (ref) napi_delete_reference(env, ref);
    ref = nullptr;
    if (index >= size) return;
    napi_valuetype type;
    if (napi_typeof(env, args[index], &type) == napi_ok && type == napi_function)
      napi_create_reference(env, args[index], 1, &ref);
  }
};

inline napi_value coreError(napi_env env, peach_core* core, peach_status status) {
  char message[200]{};
  char error[256]{};
  peach_core_last_error(core, message, sizeof message);
  std::snprintf(error, sizeof error, "core operation failed (%u): %s", status, message);
  napi_throw_error(env, nullptr, error);
  return nullptr;
}

inline napi_value applyCommit(peach_core* core, peach_surface surface, const Call& call) {
  const auto env = call.env;
  const auto words = call.typedArray<uint32_t>(0, napi_uint32_array);
  const auto bytes = call.typedArray<uint8_t>(1, napi_uint8_array);
  if (!words || !bytes) {
    napi_throw_type_error(env, nullptr, "a commit requires command and payload buffers");
    return nullptr;
  }
  napi_value result = nullptr;
  const auto allocate = [&](size_t count) -> uint32_t* {
    napi_value buffer;
    void* data = nullptr;
    if (napi_create_arraybuffer(env, count * sizeof(uint32_t), &data, &buffer) != napi_ok ||
        napi_create_typedarray(env, napi_uint32_array, count, buffer, 0, &result) != napi_ok)
      return nullptr;
    return static_cast<uint32_t*>(data);
  };
  const auto status = applyBridgeCommit(core, surface, words->data(), words->size(),
      bytes->data(), bytes->size(), allocate, false);
  return status == PEACH_OK ? result : coreError(env, core, status);
}

inline napi_value number(napi_env env, double input) {
  napi_value value;
  napi_create_double(env, input, &value);
  return value;
}

inline napi_value boolean(napi_env env, bool input) {
  napi_value value;
  napi_get_boolean(env, input, &value);
  return value;
}

inline napi_value text(napi_env env, std::string_view input) {
  napi_value value;
  napi_create_string_utf8(env, input.data(), input.size(), &value);
  return value;
}

inline napi_value handle(napi_env env, uint64_t id) {
  return text(env, std::to_string(id));
}

inline void setNumber(napi_env env, napi_value object, const char* key, double value) {
  napi_set_named_property(env, object, key, number(env, value));
}

template<void (*wakeRuntime)() = nullptr>
inline peach_status attachGestures(peach_core* core, napi_env env) {
  const peach_gesture_host gestures{env, nullptr,
    [](void* user, peach_recognizer recognizer, peach_pointer_phase phase,
       const peach_gesture_pointer* points, size_t count, double, uint32_t contentTouch) {
      const auto env = static_cast<napi_env>(user);
      napi_value global, callback, batch;
      if (napi_get_global(env, &global) != napi_ok ||
          napi_get_named_property(env, global, "peachGesturePointer", &callback) != napi_ok) return;
      napi_create_array_with_length(env, count, &batch);
      for (size_t index = 0; index < count; ++index) {
        const auto& point = points[index];
        napi_value entry;
        napi_create_object(env, &entry);
        setNumber(env, entry, "pointer", point.pointer);
        napi_set_named_property(env, entry, "stationary", boolean(env, point.stationary));
        setNumber(env, entry, "x", point.x);
        setNumber(env, entry, "y", point.y);
        setNumber(env, entry, "surfaceX", point.surface_x);
        setNumber(env, entry, "surfaceY", point.surface_y);
        napi_set_element(env, batch, index, entry);
      }
      const napi_value args[] = {handle(env, recognizer), number(env, phase), batch, boolean(env, contentTouch)};
      napi_call_function(env, global, callback, std::size(args), args, nullptr);
      if constexpr (wakeRuntime != nullptr) wakeRuntime();
    }, nullptr};
  return peach_core_set_gesture_host(core, &gestures);
}

inline napi_value desktopMetrics(napi_env env, const desktop::Metrics& metrics) {
  napi_value result;
  napi_create_object(env, &result);
  setNumber(env, result, "width", metrics.width);
  setNumber(env, result, "height", metrics.height);
  setNumber(env, result, "scale", metrics.scale);
  napi_set_named_property(env, result, "dark", boolean(env, metrics.dark));
  napi_set_named_property(env, result, "reducedMotion", boolean(env, metrics.reducedMotion));
  napi_set_named_property(env, result, "highContrast", boolean(env, metrics.highContrast));
  return result;
}

inline napi_value rect(napi_env env, const peach_rect& box) {
  napi_value result;
  napi_create_object(env, &result);
  setNumber(env, result, "x", box.x);
  setNumber(env, result, "y", box.y);
  setNumber(env, result, "width", box.width);
  setNumber(env, result, "height", box.height);
  return result;
}

inline napi_value measure(napi_env env, peach_core* core, peach_node node) {
  peach_rect frame;
  double x, y;
  if (!measureLayer(core, node, frame, x, y)) {
    napi_value result;
    napi_get_null(env, &result);
    return result;
  }
  const auto result = rect(env, frame);
  setNumber(env, result, "pageX", x);
  setNumber(env, result, "pageY", y);
  return result;
}

inline std::optional<peach_status> scroll(peach_core* core, std::string_view op, const Call& call) {
  const auto command = core_calls::scrollCommand(op, [&](size_t index) { return call.num(index); });
  if (!command || command->kind == core_calls::ScrollCommand::Flash) return std::nullopt;
  auto [node, kind, x, y, animated] = *command;
  if (kind != core_calls::ScrollCommand::To) {
    peach_element_geometry box{};
    if (peach_node_read_geometry(core, node, &box) != PEACH_OK) return PEACH_OK;
    if (call.num(3)) x = box.scroll_width;
    else y = box.scroll_height;
  }
  return animated ? peach_core_animate_scroll(core, node, x, y)
                  : peach_core_scroll_to(core, node, x, y, 0);
}

inline const char* typedArrayName(napi_typedarray_type type) {
  switch (type) {
    case napi_int8_array: return "Int8Array";
    case napi_uint8_array: return "Uint8Array";
    case napi_uint8_clamped_array: return "Uint8ClampedArray";
    case napi_int16_array: return "Int16Array";
    case napi_uint16_array: return "Uint16Array";
    case napi_int32_array: return "Int32Array";
    case napi_uint32_array: return "Uint32Array";
    case napi_float32_array: return "Float32Array";
    case napi_float64_array: return "Float64Array";
    default: return "";
  }
}

inline size_t elementSize(napi_typedarray_type type) {
  switch (type) {
    case napi_int16_array:
    case napi_uint16_array: return 2;
    case napi_int32_array:
    case napi_uint32_array:
    case napi_float32_array: return 4;
    case napi_float64_array:
    case napi_bigint64_array:
    case napi_biguint64_array: return 8;
    default: return 1;
  }
}

// a javascript argument as the core reads it: typed arrays are lent for the call, functions held
inline CoreValue coreValue(napi_env env, napi_value value, int depth = 0) {
  napi_valuetype type;
  if (napi_typeof(env, value, &type) != napi_ok) return {};
  switch (type) {
    case napi_undefined: return {};
    case napi_null: return CoreValue::null();
    case napi_boolean: {
      bool result = false;
      napi_get_value_bool(env, value, &result);
      return result;
    }
    case napi_number: {
      double result = 0;
      napi_get_value_double(env, value, &result);
      return result;
    }
    case napi_string: return CoreValue(utf8(env, value));
    case napi_function: {
      napi_ref reference = nullptr;
      napi_create_reference(env, value, 1, &reference);
      CoreValue result(PEACH_SERVICE_RESOURCE);
      result.text = "function";
      result.resource = std::shared_ptr<peach_service_resource>(
          new peach_service_resource{new HeldFunction{env, reference}, releaseFunction});
      return result;
    }
    case napi_object: break;
    default: return {};
  }
  if (depth > 24) return {};
  bool flag = false;
  if (napi_is_typedarray(env, value, &flag) == napi_ok && flag) {
    napi_typedarray_type kind;
    size_t length = 0;
    void* data = nullptr;
    napi_get_typedarray_info(env, value, &kind, &length, &data, nullptr, nullptr);
    return peach::value::lent(typedArrayName(kind), static_cast<uint8_t*>(data), data ? length * elementSize(kind) : 0);
  }
  if (napi_is_arraybuffer(env, value, &flag) == napi_ok && flag) {
    void* data = nullptr;
    size_t length = 0;
    napi_get_arraybuffer_info(env, value, &data, &length);
    return peach::value::lent("ArrayBuffer", static_cast<uint8_t*>(data), length);
  }
  if (napi_is_array(env, value, &flag) == napi_ok && flag) {
    uint32_t length = 0;
    napi_get_array_length(env, value, &length);
    CoreValue result = CoreValue::array();
    result.items.reserve(length);
    for (uint32_t index = 0; index < length; ++index) {
      napi_value item;
      napi_get_element(env, value, index, &item);
      result.items.push_back(coreValue(env, item, depth + 1));
    }
    return result;
  }
  napi_value names;
  uint32_t count = 0;
  napi_get_property_names(env, value, &names);
  napi_get_array_length(env, names, &count);
  CoreValue result = CoreValue::object();
  for (uint32_t index = 0; index < count; ++index) {
    napi_value name, item;
    napi_get_element(env, names, index, &name);
    napi_get_property(env, value, name, &item);
    result.set(utf8(env, name), coreValue(env, item, depth + 1));
  }
  return result;
}

inline napi_value jsValue(napi_env env, const CoreValue& value) {
  napi_value result = nullptr;
  switch (value.kind) {
    case PEACH_SERVICE_NULL: napi_get_null(env, &result); return result;
    case PEACH_SERVICE_BOOLEAN: napi_get_boolean(env, value.truthy(), &result); return result;
    case PEACH_SERVICE_NUMBER: napi_create_double(env, value.number, &result); return result;
    case PEACH_SERVICE_TEXT:
      napi_create_string_utf8(env, value.text.data(), value.text.size(), &result);
      return result;
    case PEACH_SERVICE_ARRAY:
      napi_create_array_with_length(env, value.items.size(), &result);
      for (size_t index = 0; index < value.items.size(); ++index)
        napi_set_element(env, result, index, jsValue(env, value.items[index]));
      return result;
    case PEACH_SERVICE_OBJECT:
      napi_create_object(env, &result);
      for (size_t index = 0; index < value.items.size(); ++index)
        napi_set_named_property(env, result, value.keys[index].c_str(), jsValue(env, value.items[index]));
      return result;
    case PEACH_SERVICE_RESOURCE: {
      if (const auto function = heldFunction(env, value)) return function;
      if (const auto* bytes = peach::value::bytesOf(value)) {
        void* storage = nullptr;
        napi_value buffer;
        napi_create_arraybuffer(env, bytes->size(), &storage, &buffer);
        if (storage && !bytes->empty()) std::memcpy(storage, bytes->data(), bytes->size());
        napi_create_typedarray(env, napi_uint8_array, bytes->size(), buffer, 0, &result);
        return result;
      }
      break;
    }
    default: break;
  }
  napi_get_undefined(env, &result);
  return result;
}

// answers one core call from javascript arguments; a failure throws the core's detail
inline napi_value callCore(napi_env env, peach_core* core, peach_surface surface, uint32_t op,
                           std::span<const napi_value> args) {
  std::vector<CoreValue> values;
  values.reserve(args.size());
  for (const auto arg : args) values.push_back(coreValue(env, arg));
  CoreValue result;
  const auto status = peach::core_calls::call(core, surface, op, values, result);
  if (status == PEACH_OK) return jsValue(env, result);
  char detail[256]{};
  if (const auto refused = peach::core_calls::refused(); !refused.empty())
    std::snprintf(detail, sizeof detail, "%.*s", int(refused.size()), refused.data());
  else peach_core_last_error(core, detail, sizeof detail);
  const auto message = std::string(peach::core_calls::name(op)) + " failed with status " + std::to_string(status) + ": " + detail;
  napi_throw_error(env, nullptr, message.c_str());
  return nullptr;
}

// calls a function the app handed the core; false when it threw, leaving the exception pending
inline bool invokeHeld(napi_env env, const CoreValue& function, std::span<const CoreValue> args, CoreValue& result) {
  const auto callable = heldFunction(env, function);
  if (!callable) return false;
  std::vector<napi_value> values;
  values.reserve(args.size());
  for (const auto& arg : args) values.push_back(jsValue(env, arg));
  napi_value receiver, reply;
  napi_get_undefined(env, &receiver);
  if (napi_call_function(env, receiver, callable, values.size(), values.data(), &reply) != napi_ok) return false;
  result = coreValue(env, reply);
  return true;
}

}  // namespace peach::napi
