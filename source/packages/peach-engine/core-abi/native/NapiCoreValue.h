#pragma once

#include "../core/bridge-records.h"
#include "../peach_core_value.h"

#include <node_api.h>

#include <charconv>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach {

inline napi_value napiCoreValue(napi_env env, peach_core* core, std::string_view op,
    std::span<const napi_value> args) {
  const auto id = [&](size_t index) {
    size_t length = 0;
    if (index >= args.size() ||
        napi_get_value_string_utf8(env, args[index], nullptr, 0, &length) != napi_ok || length > 20)
      return uint64_t(0);
    char digits[21]{};
    napi_get_value_string_utf8(env, args[index], digits, sizeof digits, &length);
    uint64_t result = 0;
    const auto parsed = std::from_chars(digits, digits + length, result);
    return parsed.ec == std::errc{} && parsed.ptr == digits + length ? result : 0;
  };
  const auto bytesAt = [&](size_t index) -> std::span<const uint8_t> {
    napi_typedarray_type type;
    size_t length = 0;
    void* data = nullptr;
    if (index >= args.size() ||
        napi_get_typedarray_info(env, args[index], &type, &length, &data, nullptr, nullptr) != napi_ok ||
        type != napi_uint8_array)
      return {};
    return {static_cast<const uint8_t*>(data), length};
  };
  const auto numberAt = [&](size_t index) {
    double value = 0;
    if (index < args.size()) napi_get_value_double(env, args[index], &value);
    return value;
  };

  peach_status status = PEACH_E_INVALID;
  peach_value out = 0;
  if (op == "create") {
    const auto bytes = bytesAt(1);
    if (bytes.size() >= 48) {
      const BridgeRecord record(bytes.data(), bytes.size());
      peach_value_data data{};
      data.kind = static_cast<peach_value_kind>(record.read<uint32_t>(8));
      data.length = record.read<uint32_t>(12);
      if (data.length <= bytes.size() - 48) {
        std::memcpy(data.number, bytes.data() + 16, sizeof data.number);
        data.bytes = bytes.data() + 48;
        status = peach_value_create(core, &data, &out);
      }
    }
  } else if (op == "get") {
    peach_value_data data{};
    status = peach_value_get(core, id(1), &data);
    if (status == PEACH_OK) {
      const auto size = 48 + ((data.length + 7) & ~size_t(7));
      void* memory;
      napi_value result;
      napi_create_arraybuffer(env, size, &memory, &result);
      auto* bytes = static_cast<uint8_t*>(memory);
      std::memset(bytes, 0, size);
      const uint32_t kind = data.kind, length = data.length;
      std::memcpy(bytes + 8, &kind, sizeof kind);
      std::memcpy(bytes + 12, &length, sizeof length);
      std::memcpy(bytes + 16, data.number, sizeof data.number);
      if (data.length) std::memcpy(bytes + 48, data.bytes, data.length);
      return result;
    }
  } else if (op == "source" || op == "write") {
    const auto bytes = bytesAt(op == "source" ? 2 : 1);
    status = op == "source" ? peach_value_source_record(core, id(1), bytes.data(), bytes.size())
                             : peach_value_write(core, bytes.data(), bytes.size());
  } else if (op == "inputs") {
    const auto bytes = bytesAt(2);
    if (bytes.size() % sizeof(peach_value) == 0) {
      std::vector<peach_value> inputs(bytes.size() / sizeof(peach_value));
      if (!bytes.empty()) std::memcpy(inputs.data(), bytes.data(), bytes.size());
      status = peach_value_inputs(core, id(1), inputs.data(), inputs.size());
    }
  } else if (op == "gesture" && args.size() == 4) {
    const auto bytes = bytesAt(2);
    peach_gesture_values values{};
    bool updates;
    if (bytes.size() == sizeof values && napi_get_value_bool(env, args[3], &updates) == napi_ok) {
      std::memcpy(&values, bytes.data(), sizeof values);
      status = peach_value_bind_gesture(core, id(1), &values, updates);
    }
  } else if (op == "gesturePointers" && args.size() == 3) {
    status = peach_core_observe_gesture_pointers(core, id(1), uint32_t(numberAt(2)));
  } else if (op == "platform") {
    status = peach_value_platform(core, static_cast<peach_platform_value>(numberAt(1)), &out);
  } else if (op == "release") {
    status = peach_value_release(core, id(1));
  } else if (op == "text") {
    status = peach_value_bind_text(core, id(1), id(2));
  } else if (op == "style") {
    status = peach_value_bind_style(core, id(1), numberAt(3), numberAt(4), id(2));
  } else if (op == "scroll") {
    status = peach_value_bind_scroll(core, id(1), id(2), numberAt(3));
  } else if (op == "unbind") {
    status = peach_value_unbind(core, id(1), numberAt(2));
  } else if (op == "flush") {
    status = peach_value_flush(core);
  } else if (op == "batchBegin") {
    status = peach_value_batch_begin(core);
  } else if (op == "batchEnd") {
    status = peach_value_batch_end(core);
  } else if (op == "observe" && args.size() == 3) {
    status = peach_value_observe(core, id(1), uint32_t(numberAt(2)));
    if (status == PEACH_OK) {
      napi_value result;
      napi_get_boolean(env, true, &result);
      return result;
    }
  } else if (op == "takeChanged") {
    napi_value result;
    napi_get_boolean(env, peach_value_take_changed(core, 1) != 0, &result);
    return result;
  } else {
    const auto message = "unsupported native value operation " + std::string(op);
    napi_throw_error(env, nullptr, message.c_str());
    return nullptr;
  }
  if (status != PEACH_OK) {
    char message[200]{};
    char error[256]{};
    peach_core_last_error(core, message, sizeof message);
    std::snprintf(error, sizeof error, "core operation failed (%u): %s", status, message);
    napi_throw_error(env, nullptr, error);
    return nullptr;
  }
  if (out) {
    const auto digits = std::to_string(out);
    napi_value result;
    napi_create_string_utf8(env, digits.data(), digits.size(), &result);
    return result;
  }
  return nullptr;
}

}  // namespace peach
