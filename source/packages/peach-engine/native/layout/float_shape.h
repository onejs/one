#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace peach_block {

// css shapes 1 shape-outside as the cascade encodes it (clip-path's encoding):
// a reference box, a shape type and lengths of points plus a fraction of the
// reference box axis
struct FloatShape {
  struct Length {
    float px = 0, fraction = 0;
    bool operator==(const Length&) const = default;
  };
  // the cascade's box ordinals
  enum Box : uint8_t { kBorderBox = 0, kPaddingBox = 1, kContentBox = 2, kMarginBox = 3 };
  uint8_t box = kMarginBox;
  // b the box alone, c circle, e ellipse, i inset, p polygon
  char type = 'b';
  std::vector<Length> lengths;
  bool operator==(const FloatShape&) const = default;
};

std::optional<FloatShape> parseFloatShape(std::string_view text);

// a float area in the flow's coordinates: a rounded rect (circles, ellipses,
// insets and boxes) or a polygon, grown by shape-margin
struct FloatArea {
  bool polygon = false;
  double left = 0, top = 0, right = 0, bottom = 0;
  // rounded rect corner radii, top-left, top-right, bottom-right, bottom-left
  double rx[4] = {0, 0, 0, 0}, ry[4] = {0, 0, 0, 0};
  std::vector<double> points;
  double margin = 0;
  // the horizontal extent of the area over [top, bottom], false where the
  // line misses it
  bool excluded(double top, double bottom, double& x1, double& x2) const;
  void offset(double dx, double dy);
};

struct BoxEdges {
  double top, right, bottom, left;
};

// resolves a shape against the float's margin box, the insets from it to its
// border, padding and content boxes, and its used border radii from the
// top-left corner clockwise, which round a box shape's reference box
FloatArea resolveFloatArea(const FloatShape& shape, double margin, double left, double top, double right,
                           double bottom, const BoxEdges insets[3], const double rx[4], const double ry[4]);

}  // namespace peach_block
