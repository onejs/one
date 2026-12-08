#pragma once

// a bar button item's badge and title style inside a container record
// (container_record.h), shared by toolbar entries and stack header items and
// written by ContainerRecord.barTextStyle and barBadge

#include "container_record.h"

#include <optional>
#include <string>

namespace peach_container {

struct BarFont {
  std::optional<std::string> family;
  std::optional<double> size, weight;  // weight 100 to 900
  bool any() const { return family || size || weight; }
  bool operator==(const BarFont&) const = default;
};

struct BarTextStyle {
  Color color;
  BarFont font;
  std::optional<std::string> className;
  bool operator==(const BarTextStyle&) const = default;
};

// UIBarButtonItemBadge: a string, or an indicator without one
struct BarBadge {
  std::optional<std::string> value;
  Color background, foreground;
  BarFont font;
  bool operator==(const BarBadge&) const = default;
};

namespace bar_detail {

inline BarFont font(Reader& in) {
  BarFont out;
  if (const auto value = in.string()) out.family = std::string(*value);
  out.size = in.optionalNumber();
  out.weight = in.optionalNumber();
  return out;
}

}  // namespace bar_detail

inline std::optional<BarTextStyle> readBarTextStyle(Reader& in) {
  if (!in.flag()) return std::nullopt;
  BarTextStyle out;
  out.color = in.color();
  out.font = bar_detail::font(in);
  if (const auto value = in.string()) out.className = std::string(*value);
  return out;
}

inline std::optional<BarBadge> readBarBadge(Reader& in) {
  if (!in.flag()) return std::nullopt;
  BarBadge out;
  if (const auto value = in.string()) out.value = std::string(*value);
  out.background = in.color();
  out.foreground = in.color();
  out.font = bar_detail::font(in);
  return out;
}

}  // namespace peach_container
