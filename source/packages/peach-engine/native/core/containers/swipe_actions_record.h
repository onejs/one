#pragma once

// a row's swipe actions (One's NativeSwipeActions) as a container record
// (container_record.h), written by core-abi/ios/native-swipe-actions.tsx in
// this order

#include "container_record.h"

#include <string>
#include <vector>

namespace peach_container {

struct SwipeAction {
  std::string title;
  Color color;
  bool destructive = false;
  // the SF Symbol drawn in place of the title
  std::string icon;
  bool operator==(const SwipeAction&) const = default;
};

struct SwipeActions {
  std::vector<SwipeAction> leading, trailing;
  bool fullSwipeLeading = false, fullSwipeTrailing = false;
  bool operator==(const SwipeActions&) const = default;
};

inline std::optional<SwipeActions> readSwipeActions(std::span<const uint8_t> bytes) {
  // a stored app from before icons wrote none, and its record ends sooner
  for (const bool icons : {true, false}) {
    auto opened = Reader::open(bytes);
    if (!opened || opened->kind() != kSwipeActions) return std::nullopt;
    auto& in = *opened;
    const auto edge = [&](std::vector<SwipeAction>& out) {
      const uint32_t count = in.count();
      for (uint32_t index = 0; index < count && in.ok(); ++index) {
        auto& action = out.emplace_back();
        action.title = std::string(in.stringOr(""));
        action.color = in.color();
        action.destructive = in.flag();
        if (icons) action.icon = std::string(in.stringOr(""));
      }
    };
    SwipeActions out;
    edge(out.leading);
    edge(out.trailing);
    out.fullSwipeLeading = in.flag();
    out.fullSwipeTrailing = in.flag();
    if (in.ok() && !in.hasFields() && !in.hasText()) return out;
  }
  return std::nullopt;
}

}  // namespace peach_container
