#pragma once

// the scroll attachments as container records (container_record.h): a
// refresh control (core-abi/ios/native-refresh-control.tsx) and a screen's
// scroll edge effects (core-abi/ios/native-scroll-scope.tsx), each written in
// this order

#include "container_record.h"

#include <array>
#include <string>

namespace peach_container {

struct RefreshControl {
  bool refreshing = false;
  double command = 0;
  Color tintColor, titleColor;
  std::string title;
  double progressViewOffset = 0;
  bool operator==(const RefreshControl&) const = default;
};

// UIScrollEdgeEffect per edge: top, right, bottom, left
struct ScrollScope {
  enum class Effect : uint8_t { automatic, hard, soft, hidden };
  enum RouteEdge : uint32_t { softTop = 1, softBottom = 2, hiddenTop = 4, hiddenBottom = 8 };
  std::array<Effect, 4> edges{};
  bool operator==(const ScrollScope&) const = default;
};

inline std::optional<RefreshControl> readRefreshControl(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kRefreshControl) return std::nullopt;
  auto& in = *opened;
  RefreshControl out;
  out.refreshing = in.flag();
  out.command = in.number();
  out.tintColor = in.color();
  out.titleColor = in.color();
  out.title = std::string(in.stringOr(""));
  out.progressViewOffset = in.number();
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<ScrollScope> readScrollScope(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kScrollScope) return std::nullopt;
  auto& in = *opened;
  ScrollScope out;
  for (auto& edge : out.edges) edge = ScrollScope::Effect(uint8_t(in.number()));
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
