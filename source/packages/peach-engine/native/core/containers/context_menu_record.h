#pragma once

// a context menu (a long-press interaction on a trigger view, or a tap menu
// that owns its trigger) as a container record (container_record.h), written
// by packages/one-runtime/src/ios/native-context-menu.tsx in this order. an interaction without
// a menu detaches from its trigger

#include "menu_record.h"

namespace peach_container {

struct ContextMenu {
  std::optional<double> triggerNode;
  bool disabled = false, primaryAction = false;
  std::optional<std::string> accessibilityLabel, accessibilityHint, accessibilityValue, accessibilityIdentifier;
  std::optional<MenuElement> menu;
  bool operator==(const ContextMenu&) const = default;
};

inline std::optional<ContextMenu> readContextMenu(Reader& in) {
  const auto owned = [&] {
    const auto value = in.string();
    return value ? std::optional<std::string>(*value) : std::nullopt;
  };
  ContextMenu out;
  out.triggerNode = in.optionalNumber();
  out.disabled = in.flag();
  out.primaryAction = in.flag();
  out.accessibilityLabel = owned();
  out.accessibilityHint = owned();
  out.accessibilityValue = owned();
  out.accessibilityIdentifier = owned();
  if (in.flag()) out.menu = readMenu(in);
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<ContextMenu> readContextMenu(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kContextMenu) return std::nullopt;
  return readContextMenu(*opened);
}

}  // namespace peach_container
