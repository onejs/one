#include "float_shape.h"

#include "../paint/box_geometry.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace peach_block {
namespace {

bool readNumber(const char*& next, float& value) {
  if (*next != ' ') return false;
  char* end = nullptr;
  value = std::strtof(++next, &end);
  if (end == next || !std::isfinite(value)) return false;
  next = end;
  return true;
}

// the x extent of a segment's part inside [a, b], inclusive of its ends
bool clippedSegment(double x0, double y0, double x1, double y1, double a, double b, double& lo, double& hi) {
  if (y0 == y1) {
    if (y0 < a || y0 > b) return false;
    lo = std::min(x0, x1);
    hi = std::max(x0, x1);
    return true;
  }
  double t0 = (a - y0) / (y1 - y0), t1 = (b - y0) / (y1 - y0);
  if (t0 > t1) std::swap(t0, t1);
  t0 = std::max(t0, 0.0);
  t1 = std::min(t1, 1.0);
  if (t0 > t1) return false;
  const double xa = x0 + (x1 - x0) * t0, xb = x0 + (x1 - x0) * t1;
  lo = std::min(xa, xb);
  hi = std::max(xa, xb);
  return true;
}

bool circleRange(double cx, double cy, double r, double a, double b, double& lo, double& hi) {
  const double dy = cy < a ? a - cy : cy > b ? cy - b : 0;
  if (dy > r) return false;
  const double half = std::sqrt(std::max(0.0, r * r - dy * dy));
  lo = cx - half;
  hi = cx + half;
  return true;
}

double side(const BoxEdges& edges, int index) {
  return index == 0 ? edges.top : index == 1 ? edges.right : index == 2 ? edges.bottom : edges.left;
}

// a corner's horizontal inset at a distance d into its radius band
double cornerInset(double rx, double ry, double d) {
  if (rx <= 0 || ry <= 0 || d <= 0) return 0;
  const double t = std::min(1.0, d / ry);
  return rx * (1 - std::sqrt(std::max(0.0, 1 - t * t)));
}

}  // namespace

std::optional<FloatShape> parseFloatShape(std::string_view source) {
  const std::string text(source);
  if (text.size() < 3 || text[0] < '0' || text[0] > '3' || text[1] != ' ') return {};
  FloatShape shape;
  shape.box = static_cast<uint8_t>(text[0] - '0');
  shape.type = text[2];
  const char* next = text.c_str() + 3;
  if (shape.type == 'p') {
    if (next[0] != ' ' || (next[1] != '0' && next[1] != '1')) return {};
    next += 2;
  }
  while (*next) {
    FloatShape::Length length;
    if (!readNumber(next, length.px) || !readNumber(next, length.fraction)) return {};
    shape.lengths.push_back(length);
  }
  const size_t size = shape.lengths.size();
  const bool valid = (shape.type == 'b' && size == 0) || (shape.type == 'c' && size == 3) ||
      (shape.type == 'e' && size == 4) || (shape.type == 'i' && (size == 4 || size == 12)) ||
      (shape.type == 'p' && size >= 6 && size % 2 == 0);
  if (!valid) return {};
  return shape;
}

bool FloatArea::excluded(double top, double bottom, double& x1, double& x2) const {
  if (polygon) {
    const size_t count = points.size() / 2;
    double minY = INFINITY, maxY = -INFINITY;
    for (size_t i = 0; i < count; ++i) {
      minY = std::min(minY, points[i * 2 + 1]);
      maxY = std::max(maxY, points[i * 2 + 1]);
    }
    minY -= margin;
    maxY += margin;
    if (!(top < maxY && bottom > minY) && !(top == bottom && top >= minY && top < maxY)) return false;
    bool any = false;
    x1 = INFINITY;
    x2 = -INFINITY;
    const auto unite = [&](bool hit, double lo, double hi) {
      if (!hit) return;
      any = true;
      x1 = std::min(x1, lo);
      x2 = std::max(x2, hi);
    };
    // as blink, an edge counts when it crosses into the line, and horizontal
    // edges count through their neighbours
    for (size_t i = 0; i < count; ++i) {
      const double ax = points[i * 2], ay = points[i * 2 + 1];
      const double bx = points[(i + 1) % count * 2], by = points[(i + 1) % count * 2 + 1];
      if (ay == by || std::min(ay, by) - margin >= bottom || std::max(ay, by) + margin <= top) continue;
      double lo, hi;
      if (margin <= 0) {
        unite(clippedSegment(ax, ay, bx, by, top, bottom, lo, hi), lo, hi);
        continue;
      }
      // the edge grown by the margin: a capsule around it
      unite(circleRange(ax, ay, margin, top, bottom, lo, hi), lo, hi);
      const double length = std::hypot(bx - ax, by - ay);
      if (length == 0) continue;
      const double nx = -(by - ay) / length * margin, ny = (bx - ax) / length * margin;
      unite(clippedSegment(ax + nx, ay + ny, bx + nx, by + ny, top, bottom, lo, hi), lo, hi);
      unite(clippedSegment(ax - nx, ay - ny, bx - nx, by - ny, top, bottom, lo, hi), lo, hi);
    }
    return any;
  }
  if (right < left || this->bottom < this->top) return false;
  if (!(top < this->bottom && bottom > this->top) &&
      !(top == bottom && top >= this->top && top < this->bottom)) return false;
  const double a = std::max(top, this->top), b = std::min(bottom, this->bottom);
  // each side's edge is unimodal in y, so its extreme over [a, b] lies at the
  // end of its straight run nearest the band
  const auto side = [&](int upper, int lower) {
    const double flatTop = this->top + ry[upper], flatBottom = this->bottom - ry[lower];
    double inset = INFINITY;
    for (const double y : {std::clamp(flatTop, a, b), std::clamp(flatBottom, a, b)})
      inset = std::min(inset, std::max(cornerInset(rx[upper], ry[upper], flatTop - y),
                                       cornerInset(rx[lower], ry[lower], y - flatBottom)));
    return inset;
  };
  x1 = left + side(0, 3);
  x2 = right - side(1, 2);
  return true;
}

void FloatArea::offset(double dx, double dy) {
  left += dx;
  right += dx;
  top += dy;
  bottom += dy;
  for (size_t index = 0; index < points.size(); index += 2) {
    points[index] += dx;
    points[index + 1] += dy;
  }
}

FloatArea resolveFloatArea(const FloatShape& shape, double margin, double left, double top, double right,
                           double bottom, const BoxEdges insets[3], const double rx[4], const double ry[4]) {
  const BoxEdges& margins = insets[0];
  if (shape.box != FloatShape::kMarginBox) {
    const BoxEdges& inset = insets[shape.box];
    left += inset.left;
    top += inset.top;
    right -= inset.right;
    bottom -= inset.bottom;
  }
  const double w = right - left, h = bottom - top;
  const auto& lengths = shape.lengths;
  // in float, as blink resolves basic shapes, so a percentage lands on its
  // exact length
  const auto at = [&](size_t index, double size) {
    return static_cast<double>(lengths[index].px + lengths[index].fraction * static_cast<float>(size));
  };
  FloatArea area;
  area.margin = margin;
  if (shape.type == 'p') {
    area.polygon = true;
    for (size_t index = 0; index < lengths.size(); index += 2) {
      area.points.push_back(left + at(index, w));
      area.points.push_back(top + at(index + 1, h));
    }
    return area;
  }
  if (shape.type == 'c' || shape.type == 'e') {
    const double cx = at(0, w), cy = at(1, h);
    const double nearX = std::min(std::abs(cx), std::abs(w - cx)), farX = std::max(std::abs(cx), std::abs(w - cx));
    const double nearY = std::min(std::abs(cy), std::abs(h - cy)), farY = std::max(std::abs(cy), std::abs(h - cy));
    const auto radius = [&](size_t index, double size, double nearest, double farthest) {
      const auto& length = lengths[index];
      if (length.px == -1 && length.fraction == 0) return nearest;
      if (length.px == -2 && length.fraction == 0) return farthest;
      return std::max(0.0, at(index, size));
    };
    const bool circle = shape.type == 'c';
    const double rx = circle ? radius(2, std::hypot(w, h) / std::sqrt(2.0), std::min(nearX, nearY),
                                      std::max(farX, farY))
                             : radius(2, w, nearX, farX);
    const double ry = circle ? rx : radius(3, h, nearY, farY);
    area.left = left + cx - rx;
    area.right = left + cx + rx;
    area.top = top + cy - ry;
    area.bottom = top + cy + ry;
    std::fill_n(area.rx, 4, rx);
    std::fill_n(area.ry, 4, ry);
  } else {
    area.left = left;
    area.top = top;
    area.right = right;
    area.bottom = bottom;
    if (shape.type == 'b') {
      // the box's offset from the border box grows or shrinks each used
      // radius as box-shadow spread does
      const auto offset = [&](int index) {
        return shape.box == FloatShape::kMarginBox ? side(margins, index)
            : side(margins, index) - side(insets[shape.box], index);
      };
      for (int corner = 0; corner < 4; ++corner) {
        const int horizontal = corner == 0 || corner == 3 ? 3 : 1, vertical = corner < 2 ? 0 : 2;
        area.rx[corner] = peach_box::spreadRadius(rx[corner], offset(horizontal));
        area.ry[corner] = peach_box::spreadRadius(ry[corner], offset(vertical));
      }
    }
    if (shape.type == 'i') {
      area.top += at(0, h);
      area.right -= at(1, w);
      area.bottom -= at(2, h);
      area.left += at(3, w);
      if (area.right < area.left || area.bottom < area.top) {
        area.right = area.left - 1;
        return area;
      }
      if (lengths.size() == 12) {
        for (int corner = 0; corner < 4; ++corner) {
          area.rx[corner] = std::max(0.0, at(4 + corner, w));
          area.ry[corner] = std::max(0.0, at(8 + corner, h));
        }
        const double width = area.right - area.left, height = area.bottom - area.top;
        double scale = 1;
        const auto fit = [&](double span, double sum) { if (sum > span) scale = std::min(scale, span / sum); };
        fit(width, area.rx[0] + area.rx[1]);
        fit(width, area.rx[3] + area.rx[2]);
        fit(height, area.ry[0] + area.ry[3]);
        fit(height, area.ry[1] + area.ry[2]);
        for (int corner = 0; corner < 4; ++corner) {
          area.rx[corner] *= scale;
          area.ry[corner] *= scale;
        }
      }
    }
  }
  if (margin > 0) {
    area.left -= margin;
    area.top -= margin;
    area.right += margin;
    area.bottom += margin;
    for (int corner = 0; corner < 4; ++corner) {
      area.rx[corner] += margin;
      area.ry[corner] += margin;
    }
  }
  return area;
}

}  // namespace peach_block
