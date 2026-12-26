#pragma once
#include "font_policy.h"
#include <algorithm>
#include <cmath>
#include <span>

namespace peach_text::sf {
inline constexpr double kCapHeightRatio = 1443.0 / 2048;
using FontCurvePoint = FontCurve::value_type;
using FontCurveView = std::span<const FontCurvePoint>;

inline constexpr auto SF_PRO_TRAK = std::to_array<FontCurvePoint>({
  {6, 82},
  {9, 38},
  {10, 24},
  {11, 12},
  {12, 0},
  {13, -12},
  {14, -22},
  {15, -32},
  {16, -40},
  {17, -52},
  {20, -46},
  {22, -24},
  {24, 6},
  {28, 28},
  {32, 26},
  {36, 21},
  {50, 14},
  {64, 7},
  {80, 0},
});
inline constexpr auto SF_PRO_NAMED_WGHT = std::to_array<FontCurvePoint>({
  {100, 30.925},
  {200, 110.725},
  {300, 274.315},
  {400, 400},
  {500, 510},
  {600, 590},
  {700, 700},
  {800, 860},
  {900, 1000},
});
// the rounded face names its instances at slightly different weights.
inline constexpr auto SF_ROUNDED_NAMED_WGHT = std::to_array<FontCurvePoint>({
  {100, 28.9299},
  {200, 112.72},
  {300, 276.3099},
  {400, 400},
  {500, 508},
  {600, 590.8},
  {700, 700},
  {800, 858.4},
  {900, 1000},
});

inline double namedAxis(double raw, FontCurveView curve) {
  if (raw <= curve.front()[0]) return curve.front()[1];
  for (size_t i = 1; i < curve.size(); ++i) {
    const auto& lo = curve[i - 1];
    const auto& hi = curve[i];
    if (raw <= hi[0]) return lo[1] + ((hi[1] - lo[1]) * (raw - lo[0])) / (hi[0] - lo[0]);
  }
  return curve.back()[1];
}

inline double trackingUnitsFor(FontCurveView curve, double size) {
  return std::trunc(namedAxis(size, curve));
}

inline double trackingFor(FontCurveView curve, double size) {
  return (trackingUnitsFor(curve, size) / 2048) * size;
}

inline double opticalSize(double size) {
  return std::isfinite(size) ? std::clamp(size, 17.0, 28.0) : 28;
}

enum class Metric { WeightAxis, OpticalSize, Tracking, TrackingUnits, CurveTracking, Weight };
inline double metric(Metric op, double input, double weight, const std::string* name,
                     const FontCurve* curve) {
  if ((curve && curve->empty()) || (!curve && (op == Metric::TrackingUnits || op == Metric::CurveTracking)))
    return NAN;
  if (name) {
    if (*name == "bold") weight = 700;
    else if (*name == "normal" || !std::isfinite(weight)) weight = 400;
  }
  switch (op) {
    case Metric::Weight: return weight;
    case Metric::WeightAxis: return namedAxis(weight, curve ? FontCurveView(*curve) : SF_PRO_NAMED_WGHT);
    case Metric::OpticalSize: return opticalSize(input);
    case Metric::Tracking: return trackingFor(SF_PRO_TRAK, input);
    case Metric::TrackingUnits: return trackingUnitsFor(*curve, input);
    case Metric::CurveTracking: return trackingFor(*curve, input);
  }
  return NAN;
}
}  // namespace peach_text::sf
