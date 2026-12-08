#pragma once

#include "style_fields.h"

#include <cmath>
#include <limits>

namespace peach_style_store::border {

inline constexpr double absent = std::numeric_limits<double>::quiet_NaN();
enum Side { All, Top, Right, Bottom, Left, Start, End, SideCount };
enum Corner { AllCorners, TopLeft, TopRight, BottomRight, BottomLeft, CornerCount };
enum class ImageRepeat { Stretch, Repeat, Round, Space };
struct ImageWidth {
  enum class Unit { Border, Length, Auto };
  Unit unit = Unit::Border;
  double value = 1;
  double fraction = 0;
};
struct ImageOutset {
  double value = 0;
  bool length = false;
};

inline int widthIndex(uint32_t f) {
  switch (f) {
    case field("borderWidth"): return 0;
    case field("borderTopWidth"): return 1;
    case field("borderRightWidth"): return 2;
    case field("borderBottomWidth"): return 3;
    case field("borderLeftWidth"): return 4;
    case field("borderStartWidth"): return 5;
    case field("borderEndWidth"): return 6;
    default: return -1;
  }
}

inline int radiusIndex(uint32_t f) {
  switch (f) {
    case field("borderRadius"): return 0;
    case field("borderTopLeftRadius"): return 1;
    case field("borderTopRightRadius"): return 2;
    case field("borderBottomRightRadius"): return 3;
    case field("borderBottomLeftRadius"): return 4;
    case field("borderTopStartRadius"): return 5;
    case field("borderTopEndRadius"): return 6;
    case field("borderBottomStartRadius"): return 7;
    case field("borderBottomEndRadius"): return 8;
    default: return -1;
  }
}

inline int colorIndex(uint32_t f) {
  switch (f) {
    case field("borderColor"): return 0;
    case field("borderTopColor"): return 1;
    case field("borderRightColor"): return 2;
    case field("borderBottomColor"): return 3;
    case field("borderLeftColor"): return 4;
    case field("borderStartColor"): return 5;
    case field("borderEndColor"): return 6;
    default: return -1;
  }
}

inline int strokeCode(uint32_t ordinal) {
  return ordinal == 1 ? 2 : ordinal == 2 ? 1 : ordinal == 3 ? 3 : 0;
}

inline int logicalSide(int side, bool rtl) {
  if (side == Left) return rtl ? End : Start;
  if (side == Right) return rtl ? Start : End;
  return All;
}

inline double resolveWidth(const double* widths, int side, bool rtl) {
  if (std::isfinite(widths[side])) return widths[side];
  const int logical = logicalSide(side, rtl);
  return logical == All ? absent : widths[logical];
}

inline double widthWithFallback(double edge, double all) {
  return std::isfinite(edge) ? edge : std::isfinite(all) ? all : 0;
}

inline double resolveRadius(const double* radii, int physical, int logical = AllCorners) {
  if (std::isfinite(radii[physical])) return radii[physical];
  if (std::isfinite(radii[logical])) return radii[logical];
  return std::isfinite(radii[AllCorners]) ? radii[AllCorners] : 0;
}

template <typename Color, typename Present>
const Color& resolveColor(const Color* colors, int side, bool rtl, Present present) {
  if (present(colors[side])) return colors[side];
  const auto& logical = colors[logicalSide(side, rtl)];
  return present(logical) ? logical : colors[All];
}

}  // namespace peach_style_store::border
