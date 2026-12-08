#pragma once

// a view's hover tooltip (One's Tooltip trigger) as a container record
// (container_record.h), written by one-v3 ui/tooltipNative.tsx: the text, or
// absent to remove it

#include "container_record.h"

#include <optional>
#include <string>

namespace peach_container {

inline std::optional<std::optional<std::string>> readTooltip(Reader& in) {
  if (in.kind() != kTooltip) return std::nullopt;
  const auto text = in.string();
  if (!in.ok()) return std::nullopt;
  return text ? std::optional<std::string>(*text) : std::nullopt;
}

inline std::optional<std::optional<std::string>> readTooltip(std::span<const uint8_t> bytes) {
  auto reader = Reader::open(bytes);
  return reader ? readTooltip(*reader) : std::nullopt;
}

}  // namespace peach_container
