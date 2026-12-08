#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace peach::services {
struct MetalEntrySelection {
  int index = -1;
  int code = 0;
  std::string message;
};

template <class ReadError, class ContainsSymbol>
MetalEntrySelection selectMetalEntry(
    const std::string& name, size_t count, ReadError error, ContainsSymbol contains) {
  for (size_t i = 0; i < count; ++i)
    if (auto failure = error(i)) return {-1, 2, *failure};
  int found = -1;
  for (size_t i = 0; i < count; ++i) {
    if (!contains(i, name)) continue;
    if (found >= 0) return {-1, 2, "Metal function " + name + " is defined more than once"};
    found = static_cast<int>(i);
  }
  if (found < 0) return {-1, 1, "Unknown Metal function: " + name};
  return {found, 0, {}};
}

inline std::string metalStitchFailure(const std::string& name, double count, double expected) {
  return "Function stitching failed: " + name +
      ".\nToo few function arguments: expected " + std::to_string(static_cast<uint64_t>(expected)) +
      ", received " + std::to_string(static_cast<uint64_t>(count)) + ".\n";
}
}
