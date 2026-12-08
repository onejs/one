#pragma once

// One's native menu (OneNativeMenu: a trigger, its flat item list and the
// controlled toggle and picker state) as a container record
// (container_record.h), written by packages/one-runtime/src/ios/native-menu.tsx in this order

#include "container_record.h"

#include <optional>
#include <string>
#include <vector>

namespace peach_container {

// OneNativeMenuNode: every string is present, empty when unset
struct NativeMenuItem {
  std::string parentId, type, id, title, systemImage, role;
  bool disabled = false, hidden = false;
  std::string help, controlGroupStyle;
  std::vector<bool> values;
  std::string selection, menuOrder, menuActionDismissBehavior;
  bool operator==(const NativeMenuItem&) const = default;
};

struct NativeMenu {
  std::string triggerLabel, menuOrder, menuActionDismissBehavior, presentation;
  std::optional<std::string> testID;
  bool disabled = false, hasPrimaryAction = false;
  double acknowledgedEvent = 0, pickerAcknowledgedEvent = 0, revision = 0;
  std::vector<NativeMenuItem> items;
  bool operator==(const NativeMenu&) const = default;
};

inline std::optional<NativeMenu> readNativeMenu(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kNativeMenu) return std::nullopt;
  auto& in = *opened;
  const auto text = [&] { return std::string(in.stringOr("")); };
  NativeMenu out;
  out.triggerLabel = text();
  out.disabled = in.flag();
  out.hasPrimaryAction = in.flag();
  out.menuOrder = text();
  out.menuActionDismissBehavior = text();
  out.presentation = text();
  out.acknowledgedEvent = in.number();
  out.pickerAcknowledgedEvent = in.number();
  out.revision = in.number();
  if (const auto value = in.string()) out.testID = std::string(*value);
  const uint32_t count = in.count();
  out.items.reserve(count);
  for (uint32_t index = 0; index < count && in.ok(); ++index) {
    auto& item = out.items.emplace_back();
    item.parentId = text();
    item.type = text();
    item.id = text();
    item.title = text();
    item.systemImage = text();
    item.role = text();
    item.disabled = in.flag();
    item.hidden = in.flag();
    item.help = text();
    item.controlGroupStyle = text();
    const uint32_t values = in.count();
    for (uint32_t value = 0; value < values && in.ok(); ++value) item.values.push_back(in.flag());
    item.selection = text();
    item.menuOrder = text();
    item.menuActionDismissBehavior = text();
  }
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
