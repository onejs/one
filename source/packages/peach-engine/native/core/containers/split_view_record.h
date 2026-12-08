#pragma once

// react-native-screens' ios split view (RNSSplitHost and its RNSSplitScreen
// columns) as a container record (container_record.h), written by
// packages/one-runtime/src/ios/native-split-view.tsx in this order

#include "container_record.h"

#include <optional>
#include <vector>

namespace peach_container {

// the order of SplitHost's columnMetrics, as the writer's SPLIT_METRICS
enum SplitMetric : uint8_t {
  kMinimumPrimary,
  kMaximumPrimary,
  kPreferredPrimary,
  kMinimumSupplementary,
  kMaximumSupplementary,
  kPreferredSupplementary,
  kMinimumSecondary,
  kPreferredSecondary,
  kMinimumInspector,
  kMaximumInspector,
  kPreferredInspector,
  kSplitMetricCount,
};

struct SplitColumn {
  double node = 0;
  bool inspector = false;
  bool insetToHorizontalSafeArea = false;
  bool operator==(const SplitColumn&) const = default;
};

struct SplitView {
  std::optional<double> metrics[kSplitMetricCount];
  uint8_t colorScheme = 0;                  // inherit, light, dark
  uint8_t displayModeButtonVisibility = 0;  // automatic, never, always
  uint8_t orientation = 0;  // inherit, all, allButUpsideDown, portrait, portraitUp, portraitDown, landscape, landscapeLeft, landscapeRight
  uint8_t preferredDisplayMode = 0;  // automatic, secondaryOnly, oneBesideSecondary, oneOverSecondary, twoBesideSecondary, twoOverSecondary, twoDisplaceSecondary
  uint8_t preferredSplitBehavior = 0;  // automatic, tile, overlay, displace
  uint8_t primaryEdge = 0;             // leading, trailing
  bool presentsWithGesture = true;
  bool primaryBackgroundNone = false;
  bool showInspector = false;
  bool showSecondaryToggleButton = false;
  uint8_t topColumnForCollapsing = 0;  // none, primary, supplementary, secondary
  double requestId = 0;
  uint8_t requestColumn = 0;  // none, primary, supplementary, secondary
  std::vector<SplitColumn> columns;
  bool operator==(const SplitView&) const = default;

  const SplitColumn* column(double node) const {
    for (const auto& column : columns)
      if (column.node == node) return &column;
    return nullptr;
  }
  bool sameMetrics(const SplitView& other) const {
    for (int index = 0; index < kSplitMetricCount; ++index)
      if (metrics[index] != other.metrics[index]) return false;
    return true;
  }
};

inline std::optional<SplitView> readSplitView(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kSplitView) return std::nullopt;
  auto& in = *opened;
  SplitView out;
  for (auto& metric : out.metrics) metric = in.optionalNumber();
  out.colorScheme = uint8_t(in.number());
  out.displayModeButtonVisibility = uint8_t(in.number());
  out.orientation = uint8_t(in.number());
  out.preferredDisplayMode = uint8_t(in.number());
  out.preferredSplitBehavior = uint8_t(in.number());
  out.primaryEdge = uint8_t(in.number());
  out.presentsWithGesture = in.flag();
  out.primaryBackgroundNone = in.flag();
  out.showInspector = in.flag();
  out.showSecondaryToggleButton = in.flag();
  out.topColumnForCollapsing = uint8_t(in.number());
  out.requestId = in.number();
  out.requestColumn = uint8_t(in.number());
  const uint32_t count = in.count();
  out.columns.reserve(count);
  for (uint32_t index = 0; index < count && in.ok(); ++index) {
    auto& column = out.columns.emplace_back();
    column.node = in.number();
    column.inspector = in.flag();
    column.insetToHorizontalSafeArea = in.flag();
  }
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
