#pragma once

#include "../peach_core_closure.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <span>

namespace peach_transform {

using Matrix = std::array<double, 16>;

inline Matrix identity() {
  Matrix result{};
  for (int axis = 0; axis < 4; ++axis) result[axis * 5] = 1;
  return result;
}

inline bool is2D(const Matrix& matrix) {
  return matrix[2] == 0 && matrix[3] == 0 && matrix[6] == 0 && matrix[7] == 0 &&
      matrix[8] == 0 && matrix[9] == 0 && matrix[10] == 1 && matrix[11] == 0 &&
      matrix[14] == 0 && matrix[15] == 1;
}

inline Matrix multiply(const Matrix& a, const Matrix& b) {
  Matrix result{};
  for (int col = 0; col < 4; ++col)
    for (int row = 0; row < 4; ++row)
      for (int k = 0; k < 4; ++k) result[col * 4 + row] += a[k * 4 + row] * b[col * 4 + k];
  return result;
}

inline void appendScalar(Matrix& matrix, int property, double value) {
  if (property <= PEACH_MOTION_TRANSLATE_Z) {
    const int column = (property - PEACH_MOTION_TRANSLATE_X) * 4;
    for (int row = 0; row < 4; ++row) matrix[12 + row] += matrix[column + row] * value;
  } else if (property <= PEACH_MOTION_SCALE_Z) {
    const int column = (property - PEACH_MOTION_SCALE_X) * 4;
    for (int row = 0; row < 4; ++row) matrix[column + row] *= value;
  } else {
    const int axis = property - PEACH_MOTION_ROTATE_X;
    const int a = ((axis + 1) % 3) * 4, b = ((axis + 2) % 3) * 4;
    const double cosine = std::cos(value), sine = std::sin(value);
    for (int row = 0; row < 4; ++row) {
      const double first = matrix[a + row], second = matrix[b + row];
      matrix[a + row] = first * cosine + second * sine;
      matrix[b + row] = first * -sine + second * cosine;
    }
  }
}

template <class Entry>
Matrix operationsMatrix(std::span<const Entry> operations, double width, double height,
                        const double* motion = nullptr, unsigned motionMask = 0,
                        std::span<const std::optional<double>> channels = {}) {
  auto matrix = identity();
  unsigned pendingMotion = motionMask;
  auto append = [&](int property, double value) {
    const unsigned bit = 1u << (property - 1);
    if (motionMask & bit) {
      value = motion[property - 1];
      pendingMotion &= ~bit;
    }
    appendScalar(matrix, property, value);
  };
  for (size_t index = 0; index < operations.size(); ++index) {
    auto op = operations[index];
    if (index < channels.size()) op.value[0] = channels[index].value_or(op.value[0]);
    const auto* v = op.value;
    if (op.unit == 0) {
      const int kind = int(v[0]);
      if (kind == 2) { append(PEACH_MOTION_SCALE_X, v[1]); append(PEACH_MOTION_SCALE_Y, v[2] != 0 ? v[2] : v[1]); }
      else if (kind == 3) append(PEACH_MOTION_ROTATE_Z, v[1]);
      else {
        append(PEACH_MOTION_TRANSLATE_X, kind == 1 ? v[1] : v[0]);
        append(PEACH_MOTION_TRANSLATE_Y, kind == 1 ? v[2] : v[1]);
      }
    } else if (op.unit == 1) {
      append(PEACH_MOTION_TRANSLATE_X, int(v[2]) & 1 ? v[0] * width / 100 : v[0]);
      append(PEACH_MOTION_TRANSLATE_Y, int(v[2]) & 2 ? v[1] * height / 100 : v[1]);
    } else if (op.unit == 2) {
      append(PEACH_MOTION_SCALE_X, v[0]);
      append(PEACH_MOTION_SCALE_Y, v[1]);
    } else if (op.unit == 3) append(PEACH_MOTION_ROTATE_Z, v[0]);
    else if (op.unit >= PEACH_TRANSFORM_MATRIX_0 && op.unit <= PEACH_TRANSFORM_MATRIX_3) {
      Matrix supplied{};
      const size_t start = index;
      for (int col = 0; col < 4 && index < operations.size(); ++col, ++index)
        std::copy_n(operations[index].value, 4, supplied.data() + col * 4);
      --index;
      if (index - start == 3) matrix = multiply(matrix, supplied);
    } else if (op.unit >= PEACH_TRANSFORM_TRANSLATE_X && op.unit <= PEACH_TRANSFORM_ROTATE_Z) append(op.unit - PEACH_TRANSFORM_TRANSLATE_X + 1, v[0]);
    else if (op.unit == PEACH_TRANSFORM_PERSPECTIVE) {
      auto perspective = identity();
      // css stores the interpolable matrix coefficient; native style stores a distance.
      if (v[1] == 1) perspective[11] = v[0];
      else if (v[0] != 0) perspective[11] = -1 / v[0];
      matrix = multiply(matrix, perspective);
    } else if (op.unit == PEACH_TRANSFORM_SKEW_X || op.unit == PEACH_TRANSFORM_SKEW_Y) {
      auto skew = identity();
      skew[op.unit == PEACH_TRANSFORM_SKEW_X ? 4 : 1] = std::tan(v[0]);
      matrix = multiply(matrix, skew);
    } else if (op.unit == PEACH_TRANSFORM_TRANSLATE_X_PERCENT || op.unit == PEACH_TRANSFORM_TRANSLATE_Y_PERCENT) {
      const bool horizontal = op.unit == PEACH_TRANSFORM_TRANSLATE_X_PERCENT;
      append(horizontal ? PEACH_MOTION_TRANSLATE_X : PEACH_MOTION_TRANSLATE_Y,
        v[0] * (horizontal ? width : height) / 100);
    }
  }
  while (pendingMotion) {
    const auto index = std::countr_zero(pendingMotion);
    appendScalar(matrix, index + 1, motion[index]);
    pendingMotion &= pendingMotion - 1;
  }
  return matrix;
}

using Vector = std::array<double, 3>;
using Quaternion = std::array<double, 4>;

template <size_t N>
double dot(const std::array<double, N>& a, const std::array<double, N>& b) {
  double result = 0;
  for (size_t i = 0; i < N; ++i) result += a[i] * b[i];
  return result;
}

inline Vector cross(const Vector& a, const Vector& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

struct Components {
  Vector translation, scale, skew;
  Quaternion perspective, rotation;
};

// css divides by m44. core animation preserves the fourth coordinate
// when interpolating a perspective transform that includes translation.
enum class Projection { normalize, preserve };

inline std::optional<Components> decompose(Matrix matrix, bool planar, Projection projection) {
  if (projection == Projection::normalize) {
    if (matrix[15] == 0) return {};
    const double homogeneous = matrix[15];
    for (auto& value : matrix) value /= homogeneous;
  }
  if (!std::ranges::all_of(matrix, [](double value) { return std::isfinite(value); })) return {};
  Vector basis[]{{matrix[0], matrix[1], matrix[2]}, {matrix[4], matrix[5], matrix[6]},
                 {matrix[8], matrix[9], matrix[10]}};
  const Vector adjugate[]{cross(basis[1], basis[2]), cross(basis[2], basis[0]), cross(basis[0], basis[1])};
  const double determinant = dot(basis[0], adjugate[0]);
  if (determinant == 0 || !std::isfinite(determinant)) return {};
  Components result{};
  std::copy_n(matrix.begin() + 12, 3, result.translation.begin());
  Vector perspective{};
  for (size_t i = 0; i < 3; ++i)
    for (size_t j = 0; j < 3; ++j) perspective[i] += adjugate[j][i] * matrix[4 * j + 3] / determinant;
  result.perspective = {perspective[0], perspective[1], perspective[2], matrix[15] - dot(perspective, result.translation)};

  size_t skew = 0;
  for (size_t col = 0; col < 3; ++col) {
    const size_t first = skew;
    for (size_t prev = 0; prev < col; ++prev) {
      const double component = dot(basis[col], basis[prev]);
      for (size_t row = 0; row < 3; ++row) basis[col][row] -= component * basis[prev][row];
      result.skew[skew++] = component;
    }
    const double scale = std::hypot(basis[col][0], basis[col][1], basis[col][2]);
    if (scale == 0 || !std::isfinite(scale)) return {};
    result.scale[col] = scale;
    for (auto& value : basis[col]) value /= scale;
    for (size_t i = first; i < skew; ++i) result.skew[i] /= scale;
  }
  if (determinant < 0) {
    const auto flip = [&](size_t axis) {
      result.scale[axis] *= -1;
      for (auto& value : basis[axis]) value *= -1;
    };
    if (planar) {
      flip(matrix[0] < matrix[5] ? 0 : 1);
      result.skew[0] *= -1;
    } else for (size_t axis = 0; axis < 3; ++axis) flip(axis);
  }

  auto& q = result.rotation;
  const double x = basis[0][0], y = basis[1][1], z = basis[2][2];
  q[0] = std::copysign(.5 * std::sqrt(std::max(0.0, 1 + x - y - z)), basis[1][2] - basis[2][1]);
  q[1] = std::copysign(.5 * std::sqrt(std::max(0.0, 1 - x + y - z)), basis[2][0] - basis[0][2]);
  q[2] = std::copysign(.5 * std::sqrt(std::max(0.0, 1 - x - y + z)), basis[0][1] - basis[1][0]);
  q[3] = .5 * std::sqrt(std::max(0.0, 1 + x + y + z));
  // at a half turn the antisymmetric part vanishes. recover the axis
  // from a row of R + I and take the negative last component as CA does.
  if (projection == Projection::preserve && q[3] < 1e-7) {
    const int i = x >= y && x >= z ? 0 : y >= z ? 1 : 2;
    const double scale = 2 * std::abs(q[i]);
    for (int k = 0; k < 3; ++k) q[k] = (basis[i][k] + (k == i)) / scale;
    for (int k = 2; k >= 0; --k) {
      if (std::abs(q[k]) < 1e-12) continue;
      if (q[k] > 0) for (int j = 0; j < 3; ++j) q[j] = -q[j];
      break;
    }
    q[3] = 0;
  }
  return result;
}

inline Quaternion slerp(const Quaternion& from, const Quaternion& to, double progress) {
  const double product = std::clamp(dot(from, to), -1.0, 1.0);
  const double angle = std::acos(std::abs(product));
  const double sinAngle = std::sin(angle);
  const double a = sinAngle > 1e-7 ? std::sin((1 - progress) * angle) / sinAngle : 1 - progress;
  const double b = std::copysign(1.0, product) *
      (sinAngle > 1e-7 ? std::sin(progress * angle) / sinAngle : progress);
  Quaternion q;
  for (size_t i = 0; i < 4; ++i) q[i] = from[i] * a + to[i] * b;
  const double length = std::sqrt(dot(q, q));
  for (auto& value : q) value /= length;
  return q;
}

inline Matrix compose(const Components& parts) {
  const auto [x, y, z, w] = parts.rotation;
  const Matrix rotation{
    1 - 2 * (y*y + z*z), 2 * (x*y + z*w), 2 * (x*z - y*w), 0,
    2 * (x*y - z*w), 1 - 2 * (x*x + z*z), 2 * (y*z + x*w), 0,
    2 * (x*z + y*w), 2 * (y*z - x*w), 1 - 2 * (x*x + y*y), 0,
    0, 0, 0, 1,
  };
  auto matrix = identity();
  for (size_t i = 0; i < 4; ++i) matrix[4 * i + 3] = parts.perspective[i];
  for (size_t i = 0; i < 3; ++i)
    appendScalar(matrix, PEACH_MOTION_TRANSLATE_X + i, parts.translation[i]);
  matrix = multiply(matrix, rotation);
  for (size_t row = 0; row < 4; ++row) {
    matrix[8 + row] += matrix[row] * parts.skew[1] + matrix[4 + row] * parts.skew[2];
    matrix[4 + row] += matrix[row] * parts.skew[0];
  }
  for (size_t i = 0; i < 3; ++i)
    appendScalar(matrix, PEACH_MOTION_SCALE_X + i, parts.scale[i]);
  return matrix;
}

inline std::optional<Matrix> mixMatrices(const Matrix& a, const Matrix& b, double progress, Projection projection) {
  const bool planar = is2D(a) && is2D(b);
  auto from = decompose(a, planar, projection);
  const auto to = decompose(b, planar, projection);
  if (!from || !to) return {};
  if (planar && ((from->scale[0] < 0 && to->scale[1] < 0) ||
                 (from->scale[1] < 0 && to->scale[0] < 0))) {
    from->scale[0] *= -1;
    from->scale[1] *= -1;
    std::swap(from->rotation[2], from->rotation[3]);
    from->rotation[3] *= -1;
  }
  Components mixed;
  const auto interpolate = [progress](auto& result, const auto& first, const auto& last) {
    for (size_t i = 0; i < result.size(); ++i) result[i] = std::lerp(first[i], last[i], progress);
  };
  interpolate(mixed.translation, from->translation, to->translation);
  interpolate(mixed.scale, from->scale, to->scale);
  interpolate(mixed.skew, from->skew, to->skew);
  interpolate(mixed.perspective, from->perspective, to->perspective);
  mixed.rotation = slerp(from->rotation, to->rotation, progress);
  return compose(mixed);
}

}  // namespace peach_transform
