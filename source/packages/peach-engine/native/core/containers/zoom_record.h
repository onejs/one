#pragma once

// a zoom transition source or alignment marker (react-native-screens'
// ZoomTransitionSource as packages/one-runtime/src/ios/native-zoom.tsx hosts it) as a container
// record (container_record.h), written in this order

#include "container_record.h"

#include <array>
#include <optional>
#include <string>

namespace peach_container {

struct ZoomRect {
  double x = 0, y = 0, width = 0, height = 0;
  bool operator==(const ZoomRect&) const = default;
};

struct ZoomSourceAppearance {
  std::array<double, 4> fill{};
  double cornerRadius = 0;
  bool operator==(const ZoomSourceAppearance&) const = default;
};

struct ZoomMarker {
  std::string identifier;
  std::optional<ZoomRect> alignment;
  bool animateAspectRatioChange = false;
  // a source with no view of its own marks this node's view instead
  std::optional<double> target;
  std::optional<ZoomSourceAppearance> appearance;
  bool operator==(const ZoomMarker&) const = default;
};

inline std::optional<ZoomMarker> readZoomMarker(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kZoomMarker) return std::nullopt;
  auto& in = *opened;
  ZoomMarker out;
  out.identifier = std::string(in.stringOr(""));
  if (in.flag()) out.alignment = ZoomRect{in.number(), in.number(), in.number(), in.number()};
  out.animateAspectRatioChange = in.flag();
  if (in.flag()) out.target = in.number();
  if (in.hasFields()) {
    auto& appearance = out.appearance.emplace();
    for (auto& channel : appearance.fill) channel = in.number();
    appearance.cornerRadius = in.number();
  }
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::vector<uint8_t> writeZoomMarker(const ZoomMarker& marker) {
  Writer out(kZoomMarker);
  out.string(marker.identifier).flag(marker.alignment.has_value());
  if (const auto& rect = marker.alignment)
    out.number(rect->x).number(rect->y).number(rect->width).number(rect->height);
  out.flag(marker.animateAspectRatioChange).flag(marker.target.has_value());
  if (marker.target) out.number(*marker.target);
  if (const auto& appearance = marker.appearance) {
    for (const double channel : appearance->fill) out.number(channel);
    out.number(appearance->cornerRadius);
  }
  return out.bytes();
}

}  // namespace peach_container
