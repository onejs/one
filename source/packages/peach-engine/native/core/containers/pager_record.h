#pragma once

// One's pager (OneNativePagerView) as a container record (container_record.h),
// written by core-abi/native/pager.tsx in this order and read by the iOS host
// (PeachPager.mm) and Android (PeachPager.java)

#include "container_record.h"

#include <optional>

namespace peach_container {

struct Pager {
  enum class OverScroll : uint8_t { automatic, always, never };
  double initialPage = 0;
  bool scrollEnabled = true, vertical = false, rtl = false;
  double pageMargin = 0;
  bool overdrag = false;
  std::optional<double> offscreenPageLimit;
  OverScroll overScrollMode = OverScroll::automatic;
  bool dismissKeyboardOnDrag = false;
  // whether the app hears of its moves
  bool followed = false;
  bool operator==(const Pager&) const = default;
};

inline std::optional<Pager> readPager(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kPager) return std::nullopt;
  auto& in = *opened;
  Pager out;
  out.initialPage = in.number();
  out.scrollEnabled = in.flag();
  out.vertical = in.flag();
  out.rtl = in.flag();
  out.pageMargin = in.number();
  out.overdrag = in.flag();
  out.offscreenPageLimit = in.optionalNumber();
  out.overScrollMode = Pager::OverScroll(uint8_t(in.number()));
  out.dismissKeyboardOnDrag = in.flag();
  out.followed = in.flag();
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container
