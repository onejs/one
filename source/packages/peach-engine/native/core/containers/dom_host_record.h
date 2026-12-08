#pragma once

// One's DOM component host (a 'use dom' entry in a web view) as a container
// record (container_record.h), written by core-abi/ios/native-dom-host.tsx in
// this order

#include "container_record.h"

#include <optional>
#include <string>

namespace peach_container {

struct DOMHost {
  std::string entryId, developmentURL, bootstrapState;
  bool scrollEnabled = true;
  bool operator==(const DOMHost&) const = default;
};

inline std::optional<DOMHost> readDOMHost(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kDOMHost) return std::nullopt;
  auto& in = *opened;
  DOMHost out;
  out.entryId = std::string(in.stringOr(""));
  out.developmentURL = std::string(in.stringOr(""));
  out.bootstrapState = std::string(in.stringOr(""));
  out.scrollEnabled = in.flag();
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
