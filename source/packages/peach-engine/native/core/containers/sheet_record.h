#pragma once

// One's native sheet (OneNativeSheet: a presented content container, its
// detents and the controlled presentation and detent state) as a container
// record (container_record.h), written by packages/one-runtime/src/ios/native-sheet.tsx in this
// order

#include "container_record.h"

#include <optional>
#include <string>
#include <vector>

namespace peach_container {

struct SheetDetent {
  std::string type;  // medium, large, fraction or height
  double value = 0;
  bool operator==(const SheetDetent&) const = default;
};

struct NativeSheet {
  bool isPresented = false;
  double acknowledgedEvent = 0, revision = 0;
  std::vector<SheetDetent> detents;
  std::string selectedDetentType;
  double selectedDetentValue = 0, acknowledgedDetentEvent = 0, detentRevision = 0;
  bool interactiveDismissDisabled = false;
  std::string presentationDragIndicator;
  Color presentationBackground;
  std::optional<double> presentationCornerRadius;
  std::string presentationBackgroundInteraction, presentationBackgroundInteractionDetentType;
  double presentationBackgroundInteractionDetentValue = 0;
  std::string presentationContentInteraction, presentationSizing, presentation, colorScheme;
  double measuredHeight = 0;
  bool operator==(const NativeSheet&) const = default;
};

inline std::optional<NativeSheet> readNativeSheet(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kNativeSheet) return std::nullopt;
  auto& in = *opened;
  const auto text = [&] { return std::string(in.stringOr("")); };
  NativeSheet out;
  out.isPresented = in.flag();
  out.acknowledgedEvent = in.number();
  out.revision = in.number();
  const uint32_t count = in.count();
  for (uint32_t index = 0; index < count && in.ok(); ++index) {
    auto& detent = out.detents.emplace_back();
    detent.type = text();
    detent.value = in.number();
  }
  out.selectedDetentType = text();
  out.selectedDetentValue = in.number();
  out.acknowledgedDetentEvent = in.number();
  out.detentRevision = in.number();
  out.interactiveDismissDisabled = in.flag();
  out.presentationDragIndicator = text();
  out.presentationBackground = in.color();
  out.presentationCornerRadius = in.optionalNumber();
  out.presentationBackgroundInteraction = text();
  out.presentationBackgroundInteractionDetentType = text();
  out.presentationBackgroundInteractionDetentValue = in.number();
  out.presentationContentInteraction = text();
  out.presentationSizing = text();
  out.presentation = text();
  out.colorScheme = text();
  out.measuredHeight = in.number();
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
