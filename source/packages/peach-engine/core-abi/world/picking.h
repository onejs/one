#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace peach::world {
using Point3 = std::array<double, 3>;
using Quaternion = std::array<double, 4>;

struct PickRay { Point3 origin, direction; };
struct PickShape {
  uint32_t kind;
  Point3 position, scale, offset, halfExtents;
  Quaternion rotation;
  std::array<double, 2> size;
  double radius, height;
};
struct PickIntersection { double distance; Point3 point, normal; };

inline Point3 rotate(const Point3& v, const Quaternion& q) {
  const Point3 t{2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]),
      2 * (q[0] * v[1] - q[1] * v[0])};
  return {v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1],
      v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2],
      v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0]};
}

inline std::optional<PickIntersection> intersect(const PickRay& ray, const PickShape& shape) {
  for (auto scale : shape.scale) if (std::abs(scale) < 1e-12) return {};
  const Quaternion inverse{-shape.rotation[0], -shape.rotation[1], -shape.rotation[2], shape.rotation[3]};
  const auto local = rotate({ray.origin[0] - shape.position[0], ray.origin[1] - shape.position[1],
      ray.origin[2] - shape.position[2]}, inverse);
  const auto rotated = rotate(ray.direction, inverse);
  Point3 origin, direction;
  for (int axis = 0; axis < 3; ++axis) {
    origin[axis] = local[axis] / shape.scale[axis] - shape.offset[axis];
    direction[axis] = rotated[axis] / shape.scale[axis];
  }
  double best = std::numeric_limits<double>::infinity();
  Point3 normal{};
  const auto offer = [&](double distance, Point3 n) {
    if (distance >= 0 && distance < best) { best = distance; normal = n; }
  };
  if (shape.kind == 1) {
    double near = -best, far = best;
    Point3 nearNormal{}, farNormal{};
    for (int axis = 0; axis < 3; ++axis) {
      if (std::abs(direction[axis]) < 1e-12) {
        if (std::abs(origin[axis]) > shape.halfExtents[axis]) return {};
        continue;
      }
      double a = (-shape.halfExtents[axis] - origin[axis]) / direction[axis];
      double b = (shape.halfExtents[axis] - origin[axis]) / direction[axis], sign = -1;
      if (a > b) { std::swap(a, b); sign = 1; }
      if (a > near) { near = a; nearNormal = {}; nearNormal[axis] = sign; }
      if (b < far) { far = b; farNormal = {}; farNormal[axis] = -sign; }
      if (near > far) return {};
    }
    if (near >= 0) offer(near, nearNormal); else offer(far, farNormal);
  } else if (shape.kind == 2) {
    const double distance = std::abs(direction[1]) > 1e-12 ? -origin[1] / direction[1] : -1;
    if (std::abs(origin[0] + distance * direction[0]) <= shape.size[0] / 2 &&
        std::abs(origin[2] + distance * direction[2]) <= shape.size[1] / 2)
      offer(distance, {0, direction[1] < 0 ? 1. : -1., 0});
  } else {
    const double a = direction[0] * direction[0] + direction[2] * direction[2];
    const double b = origin[0] * direction[0] + origin[2] * direction[2];
    const double disc = b * b - a * (origin[0] * origin[0] + origin[2] * origin[2] - shape.radius * shape.radius);
    if (a > 1e-12 && disc >= 0)
      for (const double distance : {(-b - std::sqrt(disc)) / a, (-b + std::sqrt(disc)) / a}) {
        const double y = origin[1] + direction[1] * distance;
        if (y >= 0 && y <= shape.height)
          offer(distance, {origin[0] + direction[0] * distance, 0, origin[2] + direction[2] * distance});
      }
    if (std::abs(direction[1]) > 1e-12)
      for (const double y : {0., shape.height}) {
        const double distance = (y - origin[1]) / direction[1];
        const double x = origin[0] + direction[0] * distance, z = origin[2] + direction[2] * distance;
        if (x * x + z * z <= shape.radius * shape.radius) offer(distance, {0, y == 0 ? -1. : 1., 0});
      }
  }
  if (!std::isfinite(best)) return {};
  for (int axis = 0; axis < 3; ++axis) normal[axis] /= shape.scale[axis];
  normal = rotate(normal, shape.rotation);
  const double length = std::hypot(normal[0], normal[1], normal[2]);
  Point3 point;
  for (int axis = 0; axis < 3; ++axis) {
    point[axis] = ray.origin[axis] + best * ray.direction[axis];
    normal[axis] /= length > 0 ? length : 1;
  }
  return PickIntersection{best, point, normal};
}
}
