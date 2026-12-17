#ifndef PEACH_CORE_STYLE_GRADIENT_MESH_H_
#define PEACH_CORE_STYLE_GRADIENT_MESH_H_

#include "color_parse.h"
#include "style_store.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace peach_style_store {

struct GradientMesh {
  std::vector<float> positions, colors;
  std::vector<uint16_t> indices;
};

inline GradientMesh gradientMesh(const GradientPaint& mesh, double x, double y, double w,
                                 double h) {
  const int columns = mesh.meshColumns, rows = mesh.meshRows;
  if (columns < 2 || rows < 2 || uint64_t(columns - 1) * (rows - 1) > 0xffff / 4) return {};
  const int patches = (columns - 1) * (rows - 1);
  const size_t count = size_t(rows) * columns;
  const bool bezier = mesh.meshPoints.size() == count * 10;
  if ((!bezier && mesh.meshPoints.size() != count * 2) || mesh.rgba.size() != count * 4) return {};
  const auto point = [&](int r, int c, int axis) {
    return mesh.meshPoints[(r * columns + c) * (bezier ? 10 : 2) + axis];
  };
  const auto colorSegments = [&] {
    float maxTwist = 0;
    for (int pr = 0; pr < rows - 1; ++pr) {
      for (int pc = 0; pc < columns - 1; ++pc) {
        const float* c00 = mesh.rgba.data() + (pr * columns + pc) * 4;
        const float* c01 = c00 + 4;
        const float* c10 = c00 + columns * 4;
        const float* c11 = c10 + 4;
        for (int k = 0; k < 4; ++k) {
          const float tw = std::fabs(c00[k] - c01[k] - c10[k] + c11[k]);
          if (tw > maxTwist) maxTwist = tw;
        }
      }
    }
    return std::min(std::max(1, static_cast<int>(std::ceil(std::sqrt(double(maxTwist) / 0.008)))), 16);
  };
  // uniform rectilinear meshes with linear color interpolation need no cubic Hermite
  // or cosine subdivision; size the shared grid from the maximum bilinear twist.
  if (!bezier && !mesh.meshSmoothsColors && !mesh.meshPerceptual) {
    bool uniformGrid = true;
    const double invCols = 1.0 / (columns - 1), invRows = 1.0 / (rows - 1);
    for (int r = 0; r < rows && uniformGrid; ++r) {
      const double expectedY = r * invRows;
      for (int c = 0; c < columns; ++c) {
        if (std::fabs(point(r, c, 0) - c * invCols) > 1e-5 ||
            std::fabs(point(r, c, 1) - expectedY) > 1e-5) {
          uniformGrid = false;
          break;
        }
      }
    }
    if (uniformGrid) {
      int seg = colorSegments();
      while (seg > 1 && size_t((columns - 1) * seg + 1) * size_t((rows - 1) * seg + 1) > 65535) --seg;
      const int gw = (columns - 1) * seg + 1, gh = (rows - 1) * seg + 1;
      GradientMesh out;
      out.positions.resize(size_t(gw) * gh * 2);
      out.colors.resize(size_t(gw) * gh * 4);
      out.indices.reserve(size_t(gw - 1) * (gh - 1) * 6);
      const float invSeg = 1.0f / seg;
      const double stepX = w / (gw - 1), stepY = h / (gh - 1);
      for (int gy = 0; gy < gh; ++gy) {
        const int pr = std::min(rows - 2, gy / seg);
        const float v = (gy - pr * seg) * invSeg;
        const float py = static_cast<float>(y + gy * stepY);
        for (int gx = 0; gx < gw; ++gx) {
          const int pc = std::min(columns - 2, gx / seg);
          const float u = (gx - pc * seg) * invSeg;
          const size_t vi = size_t(gy) * gw + gx;
          out.positions[vi * 2] = static_cast<float>(x + gx * stepX);
          out.positions[vi * 2 + 1] = py;
          const float* c00 = mesh.rgba.data() + (pr * columns + pc) * 4;
          const float* c01 = c00 + 4;
          const float* c10 = c00 + columns * 4;
          const float* c11 = c10 + 4;
          for (int k = 0; k < 4; ++k) {
            const float upper = c00[k] + (c01[k] - c00[k]) * u;
            const float lower = c10[k] + (c11[k] - c10[k]) * u;
            out.colors[vi * 4 + k] = upper + (lower - upper) * v;
          }
        }
      }
      for (int gy = 0; gy < gh - 1; ++gy) {
        for (int gx = 0; gx < gw - 1; ++gx) {
          const uint16_t a = static_cast<uint16_t>(gy * gw + gx);
          const uint16_t b = static_cast<uint16_t>(a + gw);
          out.indices.insert(out.indices.end(), {a, uint16_t(a + 1), b, uint16_t(a + 1), uint16_t(b + 1), b});
        }
      }
      return out;
    }
  }
  std::vector<float> perceptual;
  if (mesh.meshPerceptual) {
    perceptual = mesh.rgba;
    for (size_t i = 0; i < count; ++i) {
      auto* c = perceptual.data() + i * 4;
      const auto lab = srgbToOklab(c);
      std::copy(lab.begin(), lab.end(), c);
    }
  }
  const float* palette = mesh.meshPerceptual ? perceptual.data() : mesh.rgba.data();
  const int limit = std::min(16, static_cast<int>(std::floor(std::sqrt(65535.0 / patches))) - 1);
  int segments = limit;
  if (bezier) {
    // adjacent patches must agree on the subdivision of their shared edge.
    // halving a cubic reduces the second-difference bound by a factor of four.
    segments = colorSegments();
    const auto edge = [&](int r, int c, int dr, int dc) {
      const int control = dr ? 8 : 6;
      for (int axis = 0; axis < 2; ++axis) {
        const double a = point(r, c, axis), b = point(r, c, control + axis);
        const double c2 = point(r + dr, c + dc, control - 4 + axis);
        const double d = point(r + dr, c + dc, axis);
        const double bend = (axis ? h : w) * std::max(std::abs(a - 2 * b + c2), std::abs(b - 2 * c2 + d));
        while (segments < limit && bend > 4 * segments * segments) segments *= 2;
      }
    };
    for (int r = 0; r < rows && segments < limit; ++r) {
      for (int c = 0; c < columns; ++c) {
        if (c + 1 < columns) edge(r, c, 0, 1);
        if (r + 1 < rows) edge(r, c, 1, 0);
        const auto* color = palette + (r * columns + c) * 4;
        if ((mesh.meshSmoothsColors || mesh.meshPerceptual) &&
            !std::equal(color, color + 4, palette)) segments = limit;
      }
    }
    segments = std::min(segments, limit);
  }
  const int side = segments + 1, perPatch = side * side;
  GradientMesh out;
  out.positions.resize(patches * perPatch * 2);
  out.colors.resize(patches * perPatch * 4);
  out.indices.reserve(patches * segments * segments * 6);
  const auto tangent = [&](int r, int c, int dr, int dc, int axis, bool entering) {
    if (bezier) {
      // position, leading, top, trailing, bottom. a cubic's endpoint derivative
      // is three times the signed displacement of the adjacent control point.
      const int control = (dr ? 4 : 2) + (entering ? 0 : 4);
      return (point(r, c, control + axis) - point(r, c, axis)) * (entering ? -3 : 3);
    }
    const bool previous = r - dr >= 0 && c - dc >= 0;
    const bool next = r + dr < rows && c + dc < columns;
    const double p = previous ? point(r - dr, c - dc, axis) : point(r, c, axis);
    const double n = next ? point(r + dr, c + dc, axis) : point(r, c, axis);
    return (n - p) / (previous && next ? 2 : 1);
  };
  const auto h00 = [](double t) { return 2 * (t * t * t) - 3 * (t * t) + 1; };
  const auto h10 = [](double t) { return (t * t * t) - 2 * (t * t) + t; };
  const auto h01 = [](double t) { return -2 * (t * t * t) + 3 * (t * t); };
  const auto h11 = [](double t) { return (t * t * t) - (t * t); };
  const auto node = [&](int i) {
    if (bezier) return double(i) / segments;
    return (1 - std::cos((3.141592653589793 * i) / segments)) / 2;
  };
  int vertex = 0;
  for (int pr = 0; pr < rows - 1; ++pr) {
    for (int pc = 0; pc < columns - 1; ++pc) {
      const int first = vertex;
      const auto rowAt = [&](int r, double u, int axis) {
        const double p0 = point(r, pc, axis), p1 = point(r, pc + 1, axis);
        const double t0 = tangent(r, pc, 0, 1, axis, false), t1 = tangent(r, pc + 1, 0, 1, axis, true);
        const double d0 = tangent(r, pc, 1, 0, axis, r != pr), d1 = tangent(r, pc + 1, 1, 0, axis, r != pr);
        return std::pair<double, double>{
            h00(u) * p0 + h10(u) * t0 + h01(u) * p1 + h11(u) * t1,
            d0 + (d1 - d0) * u};
      };
      const float* c00 = palette + (pr * columns + pc) * 4;
      const float* c01 = c00 + 4;
      const float* c10 = c00 + columns * 4;
      const float* c11 = c10 + 4;
      for (int j = 0; j < side; ++j) {
        const double v = node(j);
        for (int i = 0; i < side; ++i) {
          const double u = node(i);
          for (int axis = 0; axis < 2; ++axis) {
            const auto top = rowAt(pr, u, axis), bottom = rowAt(pr + 1, u, axis);
            out.positions[vertex * 2 + axis] =
                (axis == 0 ? x : y) + (axis == 0 ? w : h) *
                    (h00(v) * top.first + h10(v) * top.second +
                     h01(v) * bottom.first + h11(v) * bottom.second);
          }
          const double su = mesh.meshSmoothsColors ? h01(u) : u;
          const double sv = mesh.meshSmoothsColors ? h01(v) : v;
          for (int k = 0; k < 4; ++k) {
            const double upper = c00[k] + (double(c01[k]) - c00[k]) * su;
            const double lower = c10[k] + (double(c11[k]) - c10[k]) * su;
            out.colors[vertex * 4 + k] = upper + (lower - upper) * sv;
          }
          if (mesh.meshPerceptual) {
            auto* c = out.colors.data() + vertex * 4;
            oklabToSrgb(c[0], c[1], c[2], c);
          }
          ++vertex;
        }
      }
      for (int j = 0; j < segments; ++j) {
        for (int i = 0; i < segments; ++i) {
          const int a = first + j * side + i;
          for (int index : {a, a + 1, a + side, a + 1, a + side + 1, a + side})
            out.indices.push_back(static_cast<uint16_t>(index));
        }
      }
    }
  }
  return out;
}

}  // namespace peach_style_store

#endif
