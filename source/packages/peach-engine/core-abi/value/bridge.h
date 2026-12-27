#pragma once

#include "../core/bridge-records.h"
#include "../peach_core_value.h"

#include <charconv>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace peach::value_bridge {

using Bytes = std::optional<std::span<const uint8_t>>;

inline uint64_t handle(const char* digits, size_t length) {
  uint64_t result = 0;
  const auto end = digits + length;
  const auto parsed = std::from_chars(digits, end, result);
  return parsed.ec == std::errc{} && parsed.ptr == end ? result : 0;
}

inline peach_status platform(peach_core* core, std::optional<double> number, peach_value* out) {
  const auto index = uint32Field(number, PEACH_VALUE_KEYBOARD_VISIBLE);
  return index ? peach_value_platform(core, static_cast<peach_platform_value>(*index), out) : PEACH_E_INVALID;
}

// the simulator core does not link the app host's value observation functions.
template<bool observes, class Host>
typename Host::Result call(peach_core* core, std::string_view op, size_t count, Host host) {
  peach_status status = PEACH_E_INVALID;
  peach_value out = 0;
  if ((op == "create" || op == "write") && count == 2) {
    if (const auto bytes = host.bytes(1)) {
      peach_value_data data;
      if (op == "write") status = peach_value_write(core, bytes->data(), bytes->size());
      else if (ValueRecord::read(bytes->data(), bytes->size(), data))
        status = peach_value_create(core, &data, &out);
    }
  } else if (op == "get" && count == 2) {
    peach_value_data data;
    status = peach_value_get(core, host.id(1), &data);
    if (status == PEACH_OK) return host.record(data);
  } else if (op == "source" && count == 3) {
    const auto id = host.id(1);
    if (const auto bytes = host.bytes(2))
      status = peach_value_source_record(core, id, bytes->data(), bytes->size());
  } else if (op == "inputs" && count == 3) {
    const auto id = host.id(1);
    const auto bytes = host.bytes(2);
    if (bytes && bytes->size() % sizeof(peach_value) == 0) {
      std::vector<peach_value> inputs(bytes->size() / sizeof(peach_value));
      if (!bytes->empty()) std::memcpy(inputs.data(), bytes->data(), bytes->size());
      status = peach_value_inputs(core, id, inputs.data(), inputs.size());
    }
  } else if (op == "gesture" && count == 4) {
    const auto id = host.id(1);
    const auto updates = host.flag(3);
    const auto bytes = host.bytes(2);
    peach_gesture_values values;
    if (updates && bytes && bytes->size() == sizeof values) {
      std::memcpy(&values, bytes->data(), sizeof values);
      status = peach_value_bind_gesture(core, id, &values, *updates);
    }
  } else if (op == "gesturePointers" && count == 3) {
    if (const auto mode = uint32Field(host.num(2), 2))
      status = peach_core_observe_gesture_pointers(core, host.id(1), *mode);
  } else if (op == "platform" && count == 2) {
    status = platform(core, host.num(1), &out);
  } else if (op == "release" && count == 2) {
    status = peach_value_release(core, host.id(1));
  } else if (op == "text" && count == 3) {
    status = peach_value_bind_text(core, host.id(1), host.id(2));
  } else if (op == "style" && count == 5) {
    const auto property = uint32Field(host.num(3)), unit = uint32Field(host.num(4));
    if (property && unit) status = peach_value_bind_style(core, host.id(1), *property, *unit, host.id(2));
  } else if (op == "scroll" && count == 4) {
    if (const auto horizontal = uint32Field(host.num(3), 1))
      status = peach_value_bind_scroll(core, host.id(1), host.id(2), *horizontal);
  } else if (op == "unbind" && count == 3) {
    if (const auto property = uint32Field(host.num(2))) status = peach_value_unbind(core, host.id(1), *property);
  } else if (op == "flush" && count == 1) {
    status = peach_value_flush(core);
  } else if (op == "batchBegin" && count == 1) {
    status = peach_value_batch_begin(core);
  } else if (op == "batchEnd" && count == 1) {
    status = peach_value_batch_end(core);
  } else if (op == "observe" && count == 3) {
    if (const auto enabled = uint32Field(host.num(2), 1)) {
      if constexpr (observes) {
        status = peach_value_observe(core, host.id(1), *enabled);
        if (status == PEACH_OK) return host.boolean(true);
      } else return host.boolean(false);
    }
  } else if constexpr (observes) {
    if (op == "takeChanged" && count == 1)
      return host.boolean(peach_value_take_changed(core, 1) != 0);
  }
  return status == PEACH_OK ? host.result(out) : host.error(core, op, status);
}

}  // namespace peach::value_bridge
