#pragma once

#include "list.h"
#include "../services/service_value.h"

namespace peach::list {

inline services::Value planValue(peach_core* core, peach_node node, uint32_t sequence) {
  peach_list_plan plan{};
  if (!peach_list_plan_read(core, node, sequence, &plan)) return services::Value::null();
  const auto array = [](const uint32_t* values, uint32_t count) {
    auto value = services::Value::array();
    value.items.reserve(count);
    for (uint32_t i = 0; i < count; ++i) value.items.emplace_back(values[i]);
    return value;
  };
  auto value = services::Value::object();
  if (plan.urgent_count) value.set("urgent", array(plan.urgent, plan.urgent_count));
  if (plan.has_rows) value.set("rows", array(plan.rows, plan.row_count));
  if (plan.prefetch_count) value.set("prefetch", array(plan.prefetch, plan.prefetch_count));
  return value;
}

}  // namespace peach::list
