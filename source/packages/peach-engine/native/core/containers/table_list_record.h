#pragma once

// One's native table list (one-v3 ui/nativeTableList.ios.tsx) as a container
// record (container_record.h), written in this order. the key set and its
// selectable flags ride only when they change

#include "container_record.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace peach_container {

struct TableListMotion {
  uint32_t flags = 0;
  double mass = 0, stiffness = 0, damping = 0, durationMs = 0;
  bool operator==(const TableListMotion&) const = default;
};

struct TableList {
  std::optional<std::vector<std::string>> keys;
  std::optional<std::vector<bool>> selectable;
  std::optional<TableListMotion> motion;
  bool allowsSelection = true, selectedControlled = false;
  std::optional<std::string> selectedKey, navigationSelectionKey;
  std::optional<double> estimatedRowHeight, lead;
  bool hasHeader = false, hasFooter = false;
  double paddingTop = 0, paddingBottom = 0;
  std::optional<bool> showsVerticalScrollIndicator, bounces, directionalLockEnabled, scrollEnabled, scrollsToTop;
  double keyboardDismissMode = 0;
  std::array<double, 4> contentInset{};  // top, right, bottom, left
  double insetAdjustment = 2;
  // top, right, bottom, left
  std::optional<std::array<std::optional<std::string>, 4>> edgeEffects;
  bool hasRefresh = false, refreshing = false;
  std::optional<double> refreshOffset;
  std::optional<std::string> scrollOffsetY;  // a value handle, decimal
  std::optional<double> scrollEventThrottle;
  bool observeScroll = false, observeRange = false, observeRowFrame = false;
  bool reportRange = false, observeViewportLayout = false, observeContentLayout = false;
  // the row window: plan revision, initial rows, prefetch lookahead and rows kept mounted
  bool windowed = false;
  uint32_t revision = 0, initialIndex = 0, initialRowCount = 0, prefetchLookahead = 0;
  std::vector<uint32_t> pinnedIndices;
  std::optional<std::string> testID;
};

inline std::optional<TableList> readTableList(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kTableList) return std::nullopt;
  auto& in = *opened;
  const auto owned = [&] {
    const auto value = in.string();
    return value ? std::optional<std::string>(*value) : std::nullopt;
  };
  TableList out;
  if (in.flag()) {
    auto& keys = out.keys.emplace();
    const uint32_t count = in.count();
    for (uint32_t index = 0; index < count && in.ok(); ++index) keys.emplace_back(in.stringOr(""));
    if (in.flag()) {
      auto& selectable = out.selectable.emplace();
      const uint32_t flags = in.count();
      for (uint32_t index = 0; index < flags && in.ok(); ++index) selectable.push_back(in.flag());
    }
  }
  if (in.flag()) {
    auto& motion = out.motion.emplace();
    motion.flags = uint32_t(in.number());
    motion.mass = in.number();
    motion.stiffness = in.number();
    motion.damping = in.number();
    motion.durationMs = in.number();
  }
  out.allowsSelection = in.flag();
  out.selectedControlled = in.flag();
  out.selectedKey = owned();
  out.navigationSelectionKey = owned();
  out.estimatedRowHeight = in.optionalNumber();
  out.lead = in.optionalNumber();
  out.hasHeader = in.flag();
  out.hasFooter = in.flag();
  out.paddingTop = in.number();
  out.paddingBottom = in.number();
  out.showsVerticalScrollIndicator = in.optionalFlag();
  out.bounces = in.optionalFlag();
  out.directionalLockEnabled = in.optionalFlag();
  out.scrollEnabled = in.optionalFlag();
  out.scrollsToTop = in.optionalFlag();
  out.keyboardDismissMode = in.number();
  for (auto& edge : out.contentInset) edge = in.number();
  out.insetAdjustment = in.number();
  if (in.flag()) {
    auto& effects = out.edgeEffects.emplace();
    for (auto& effect : effects) effect = owned();
  }
  out.hasRefresh = in.flag();
  out.refreshing = in.flag();
  out.refreshOffset = in.optionalNumber();
  out.scrollOffsetY = owned();
  out.scrollEventThrottle = in.optionalNumber();
  out.observeScroll = in.flag();
  out.observeRange = in.flag();
  out.observeRowFrame = in.flag();
  out.reportRange = in.flag();
  out.observeViewportLayout = in.flag();
  out.observeContentLayout = in.flag();
  out.windowed = in.flag();
  out.revision = uint32_t(in.number());
  out.initialIndex = uint32_t(in.number());
  out.initialRowCount = uint32_t(in.number());
  out.prefetchLookahead = uint32_t(in.number());
  for (uint32_t index = 0, pins = in.count(); index < pins && in.ok(); ++index)
    out.pinnedIndices.push_back(uint32_t(in.number()));
  out.testID = owned();
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
