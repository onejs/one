#pragma once

// One's toolbar host, item and menu action (OneToolbarHost, OneToolbarItem,
// OneMenuAction) as a container record (container_record.h), written by
// packages/one-runtime/src/ios/native-toolbar.tsx in this order. the three share one record;
// each reads the fields its view manager has

#include "bar_item_record.h"

namespace peach_container {

struct ToolbarEntry {
  enum class Type : uint8_t { normal, fixedSpacer, fluidSpacer, searchBar };
  enum class Style : uint8_t { plain, done, prominent };
  std::optional<std::string> identifier, title, label, subtitle, discoverabilityLabel;
  std::optional<std::string> accessibilityLabel, accessibilityHint;
  Type type = Type::normal;
  Style barButtonItemStyle = Style::plain;
  bool hidden = false, disabled = false, selected = false, destructive = false;
  bool keepPresented = false, isOn = false, displayInline = false, displayAsPalette = false;
  bool singleSelection = false, hidesSharedBackground = false;
  std::optional<bool> sharesBackground, animated;
  uint8_t preferredElementSize = 0;  // automatic, small, medium, large
  std::optional<double> width;
  Color tintColor;
  // the menu action's icon and the item's system image, each falling back to
  // the asset or remote image
  std::optional<BarImage> icon, systemImage;
  std::optional<BarBadge> badge;
  std::optional<BarTextStyle> titleStyle;
  bool operator==(const ToolbarEntry&) const = default;
};

inline std::optional<ToolbarEntry> readToolbarEntry(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kToolbarEntry) return std::nullopt;
  auto& in = *opened;
  const auto owned = [&] {
    const auto value = in.string();
    return value ? std::optional<std::string>(*value) : std::nullopt;
  };
  ToolbarEntry out;
  out.identifier = owned();
  out.title = owned();
  out.label = owned();
  out.subtitle = owned();
  out.discoverabilityLabel = owned();
  out.accessibilityLabel = owned();
  out.accessibilityHint = owned();
  out.type = ToolbarEntry::Type(uint8_t(in.number()));
  out.barButtonItemStyle = ToolbarEntry::Style(uint8_t(in.number()));
  out.hidden = in.flag();
  out.disabled = in.flag();
  out.selected = in.flag();
  out.destructive = in.flag();
  out.keepPresented = in.flag();
  out.isOn = in.flag();
  out.displayInline = in.flag();
  out.displayAsPalette = in.flag();
  out.singleSelection = in.flag();
  out.hidesSharedBackground = in.flag();
  out.sharesBackground = in.optionalFlag();
  out.animated = in.optionalFlag();
  out.preferredElementSize = uint8_t(in.number());
  out.width = in.optionalNumber();
  out.tintColor = in.color();
  out.icon = in.barImage();
  out.systemImage = in.barImage();
  out.badge = readBarBadge(in);
  out.titleStyle = readBarTextStyle(in);
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
