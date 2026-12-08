#pragma once

#include <cstdint>
#include <string_view>

// an op's code is the FNV-1a hash of its name, as web/op-code.ts computes it, so ops added on
// separate branches never share a number. each op list's known() switch makes a clash a duplicate case
constexpr uint32_t peach_op_code(std::string_view name) {
  uint32_t hash = 2166136261u;
  for (const char c : name) hash = (hash ^ uint8_t(c)) * 16777619u;
  return hash;
}
