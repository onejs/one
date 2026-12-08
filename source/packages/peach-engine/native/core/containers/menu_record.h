#pragma once

// a UIMenu tree inside a container record (container_record.h), written by
// ContainerRecord.menu in packages/one-runtime/src/ios/container-record.ts. an action reports
// its path of child indexes from the root, and its identifier when it has one

#include "container_record.h"

#include <optional>
#include <string>
#include <vector>

namespace peach_container {

struct MenuElement {
  enum Attribute : uint8_t { kDisabled = 1, kDestructive = 2, kHidden = 4, kKeepsMenuPresented = 8 };
  enum Option : uint8_t { kSingleSelection = 1, kDisplayAsPalette = 2, kDisplayInline = 4, kDestructiveMenu = 8 };
  bool menu = false;
  std::string title;
  std::optional<std::string> subtitle, identifier, discoverabilityTitle;
  std::optional<BarImage> image;
  uint8_t state = 0;  // off, on, mixed
  uint8_t attributes = 0;
  uint8_t options = 0;
  uint8_t preferredSize = 0;  // automatic, small, medium, large
  std::vector<MenuElement> children;
  bool operator==(const MenuElement&) const = default;
};

inline MenuElement readMenu(Reader& in) {
  MenuElement out;
  out.menu = in.flag();
  out.title = std::string(in.stringOr(""));
  if (const auto value = in.string()) out.subtitle = std::string(*value);
  if (const auto value = in.string()) out.identifier = std::string(*value);
  if (const auto value = in.string()) out.discoverabilityTitle = std::string(*value);
  out.image = in.barImage();
  if (!out.menu) {
    out.state = uint8_t(in.number());
    out.attributes = uint8_t(in.number());
    return out;
  }
  out.options = uint8_t(in.number());
  out.preferredSize = uint8_t(in.number());
  const uint32_t count = in.count();
  out.children.reserve(count);
  for (uint32_t index = 0; index < count && in.ok(); ++index) out.children.push_back(readMenu(in));
  return out;
}

}  // namespace peach_container
