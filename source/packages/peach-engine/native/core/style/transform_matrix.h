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

}  // namespace peach_transform
