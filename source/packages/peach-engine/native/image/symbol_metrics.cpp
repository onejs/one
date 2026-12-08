#include "symbol_metrics.h"

#include <cmath>

#include "../core/js_math.h"

namespace peach_symbol_metrics {

namespace {

// the system font's ascender and descender in UIFont's units per em
constexpr double kUnitsPerEm = 2048;
constexpr double kAscender = 1950;
constexpr double kDescender = 494;
constexpr double kCustomPad = 140;

double ceilPixels(double points, double scale) {
  return std::ceil(points * scale - 1e-6) / scale;
}

double nearPixels(double points, double scale) {
  return peach_js::round(points * scale) / scale;
}

}  // namespace

Packed pack(const Drawing& d, double pointSize, double scale) {
  Packed p{};
  p.glyphScale = (pointSize * scale) / d.referencePointSize;
  // negative alignment bearings do not become negative UIImage content padding
  for (int i = 0; i < 4; ++i)
    p.insets[i] =
        peach_js::max(0, peach_js::round((d.insets[i] * pointSize * scale) / d.basePointSize));
  p.width = p.insets[0] + p.insets[2] + std::ceil(d.canvasWidth * p.glyphScale);
  p.height = p.insets[1] + p.insets[3] + std::ceil(d.canvasHeight * p.glyphScale);
  p.baseline = peach_js::round((d.baselineOffset * pointSize * scale) / d.basePointSize) +
               p.insets[3];
  p.capHeight = peach_js::round((d.capHeight * pointSize * scale) / d.basePointSize);
  return p;
}

Image systemImage(const Drawing& d, double pointSize, double scale) {
  const Packed p = pack(d, pointSize, scale);
  const auto bearing = [&](double inset) {
    return peach_js::max(-peach_js::round((inset * pointSize * scale) / d.basePointSize), 0) /
           scale;
  };
  Image image{};
  image.width = p.width / scale;
  image.height = p.height / scale;
  image.baseline = p.baseline / scale;
  image.top = image.height - image.baseline -
              nearPixels((pointSize * kAscender) / kUnitsPerEm, scale);
  image.left = bearing(d.insets[0]);
  image.bottom = image.baseline - nearPixels((pointSize * kDescender) / kUnitsPerEm, scale);
  image.right = bearing(d.insets[2]);
  return image;
}

Image customImage(const double box[4], const double bearings[2], double descent,
                  double pointSize, double scale) {
  const double em = pointSize / 24;
  const double pad = nearPixels((pointSize * kCustomPad) / kUnitsPerEm, scale);
  Image image{};
  image.width = ceilPixels(box[2] * em, scale) + nearPixels(bearings[0] * em, scale) +
                nearPixels(bearings[1] * em, scale);
  image.height = ceilPixels(box[3] * em, scale) + 2 * pad;
  image.baseline = pad + nearPixels(descent * em, scale);
  image.top = image.height - image.baseline -
              nearPixels((pointSize * kAscender) / kUnitsPerEm, scale);
  image.bottom = image.baseline - nearPixels((pointSize * kDescender) / kUnitsPerEm, scale);
  return image;
}

Rect imageRect(const Drawing& d, double pointSize, double scale, const double box[4], Fit fit) {
  Rect r{};
  r.packed = pack(d, pointSize, scale);
  const Packed& p = r.packed;
  if (fit != Fit::centered) {
    r.units = d.referencePointSize / (pointSize * scale);
    r.left = -p.insets[0] * r.units;
    r.top = fit == Fit::bitmap
                ? -p.insets[1] * r.units
                : -(p.height - p.insets[1] - p.glyphScale * d.canvasHeight) * r.units;
    r.width = p.width * r.units;
    r.height = p.height * r.units;
    // RAN iOS 27 (uikitsymbolconfig, 108 cells): ink x offsets fit ceil(w)/w to 0.06 device px
    const double glyphWidth = d.canvasWidth * p.glyphScale;
    if (fit == Fit::bitmap && glyphWidth > 0) r.stretchX = std::ceil(glyphWidth) / glyphWidth;
  } else {
    r.units = 24 / (pointSize * scale);
    r.width = p.width * r.units;
    r.height = p.height * r.units;
    r.left = box[0] + box[2] / 2 - r.width / 2;
    r.top = box[1] + box[3] / 2 - r.height / 2;
  }
  r.contentLeft = r.left + p.insets[0] * r.units;
  r.contentTop = r.top + p.insets[1] * r.units;
  r.contentWidth = r.width - (p.insets[0] + p.insets[2]) * r.units;
  r.contentHeight = r.height - (p.insets[1] + p.insets[3]) * r.units;
  return r;
}

void drawOrigin(const Rect& r, Fit fit, const double root[4], const double* origin,
                double scale, double out[2]) {
  const double tx = root[0], ty = root[1], sx = root[2], sy = root[3];
  if (origin) {
    out[0] = (origin[0] - tx) / sx;
    out[1] = (origin[1] - ty) / sy;
  } else if (fit != Fit::centered) {
    out[0] = r.left;
    out[1] = r.top;
  } else {
    out[0] = (peach_js::round((r.left * sx + tx) * scale) / scale - tx) / sx;
    out[1] = (peach_js::round((r.top * sy + ty) * scale) / scale - ty) / sy;
  }
}

void controlImageOffset(double width, double height, double scale, double out[2]) {
  out[0] = -(std::ceil(width - 1e-6) - width) / (2 * scale);
  out[1] = (std::ceil(height - 1e-6) - height) / (2 * scale);
}

bool uikitDrawsDefaultVariant(int scale, int weight, bool singleGlyph) {
  // large, at regular or medium
  return singleGlyph && scale == 2 && (weight == 3 || weight == 4);
}

}  // namespace peach_symbol_metrics
