#pragma once

// a DOM popover on iOS (packages/one-runtime/src/core/ios/dom-presentation.ts) as a container
// record (container_record.h): its controlled presentation and content size,
// in this order

#include "container_record.h"

#include <optional>

namespace peach_container {

struct Popover {
  bool isPresented = false;
  double revision = 0, acknowledgedEvent = 0;
  double width = 0, height = 0;
  bool operator==(const Popover&) const = default;
};

inline std::optional<Popover> readPopover(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kPopover) return std::nullopt;
  auto& in = *opened;
  Popover out;
  out.isPresented = in.flag();
  out.revision = in.number();
  out.acknowledgedEvent = in.number();
  out.width = in.optionalNumber().value_or(0);
  out.height = in.optionalNumber().value_or(0);
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
