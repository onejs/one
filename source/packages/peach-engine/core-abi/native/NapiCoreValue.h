#pragma once

#include "NapiCoreCalls.h"
#include "NapiDomSvg.h"
#include "../value/bridge.h"

namespace peach::napi {

struct ValueCall {
  using Result = napi_value;
  const Call& call;

  uint64_t id(size_t index) const {
    size_t length = 0;
    if (napi_get_value_string_utf8(call.env, call.args[index], nullptr, 0, &length) != napi_ok || length > 20)
      return 0;
    char digits[21];
    napi_get_value_string_utf8(call.env, call.args[index], digits, sizeof digits, &length);
    return value_bridge::handle(digits, length);
  }
  std::optional<double> num(size_t index) const {
    double value;
    if (napi_get_value_double(call.env, call.args[index], &value) != napi_ok) return std::nullopt;
    return value;
  }
  std::optional<bool> flag(size_t index) const {
    bool value;
    if (napi_get_value_bool(call.env, call.args[index], &value) != napi_ok) return std::nullopt;
    return value;
  }
  value_bridge::Bytes bytes(size_t index) const {
    return call.typedArray<const uint8_t>(index, napi_uint8_array);
  }
  napi_value record(const peach_value_data& data) const {
    void* memory;
    napi_value buffer;
    if (napi_create_arraybuffer(call.env, ValueRecord::size(data), &memory, &buffer) != napi_ok || !memory) {
      napi_throw_error(call.env, nullptr, "cannot allocate a value record");
      return nullptr;
    }
    ValueRecord::write(static_cast<uint8_t*>(memory), data);
    return buffer;
  }
  napi_value boolean(bool value) const { return napi::boolean(call.env, value); }
  napi_value result(peach_value value) const { return value ? handle(call.env, value) : nullptr; }
  napi_value error(peach_core* core, std::string_view, peach_status status) const {
    return coreError(call.env, core, status);
  }
};

template<class ShapeText>
napi_value callValue(peach_core* core, const Call& call, peach_vector::PathCommands& paths,
    const ShapeText& shapeText) {
  const auto op = call.string(0);
  if (const auto result = napiMotionValue(call.env, op, call)) return *result;
  if (const auto result = napiDomSvg(call.env, op, call, paths, shapeText)) return *result;
  return value_bridge::call(core, op, call.size, ValueCall{call}, true);
}

}  // namespace peach::napi
