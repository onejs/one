#include "css_transform_motion.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "../style/transform_matrix.h"
#include "../style/peach_core_closure_fields.h"

#include <algorithm>
#include <bitset>

namespace peach_core_impl {
namespace {

enum class Family { Other, Translation, Scale };

Family family(uint32_t unit) {
  if ((unit >= PEACH_TRANSFORM_TRANSLATE_X && unit <= PEACH_TRANSFORM_TRANSLATE_Z) ||
      unit == PEACH_TRANSFORM_TRANSLATE_X_PERCENT || unit == PEACH_TRANSFORM_TRANSLATE_Y_PERCENT)
    return Family::Translation;
  if (unit >= PEACH_TRANSFORM_SCALE_X && unit <= PEACH_TRANSFORM_SCALE_Z) return Family::Scale;
  return Family::Other;
}

peach_style_entry identity(peach_style_entry operation) {
  operation.value[0] = family(operation.unit) == Family::Scale ? 1 : 0;
  return operation;
}

uint32_t alternateUnit(uint32_t unit) {
  switch (unit) {
    case PEACH_TRANSFORM_TRANSLATE_X: return PEACH_TRANSFORM_TRANSLATE_X_PERCENT;
    case PEACH_TRANSFORM_TRANSLATE_Y: return PEACH_TRANSFORM_TRANSLATE_Y_PERCENT;
    case PEACH_TRANSFORM_TRANSLATE_X_PERCENT: return PEACH_TRANSFORM_TRANSLATE_X;
    case PEACH_TRANSFORM_TRANSLATE_Y_PERCENT: return PEACH_TRANSFORM_TRANSLATE_Y;
    default: return PEACH_STYLE_UNSET;
  }
}

}  // namespace

bool sameTransforms(const std::shared_ptr<const peach::css::Records>& a,
                    const std::shared_ptr<const peach::css::Records>& b) {
  if (a == b) return true;
  return std::ranges::equal(transformEntries(a), transformEntries(b), [](const auto& x, const auto& y) {
    return x.unit == y.unit && std::ranges::equal(x.value, y.value);
  });
}

std::optional<std::vector<peach::css::Records>> matchTransformChannels(std::span<const TransformRecords> lists) {
  if (lists.empty()) return {};
  const auto& longest = *std::ranges::max_element(lists, {}, &TransformRecords::size);
  if (longest.empty()) return std::vector<peach::css::Records>(lists.size());
  const auto group = family(longest.front().unit);
  auto validGroup = [group](TransformRecords list) {
    std::bitset<PEACH_TRANSFORM_TRANSLATE_Y_PERCENT + 1> used;
    for (const auto& operation : list) {
      if (family(operation.unit) != group || used[operation.unit]) return false;
      used[operation.unit] = true;
    }
    return true;
  };
  std::vector<peach::css::Records> result(lists.size());
  if (group != Family::Other && std::ranges::all_of(lists, validGroup)) {
    peach::css::Records operations;
    for (const auto list : lists)
      for (const auto& operation : list)
        if (std::ranges::find(operations, operation.unit, &peach_style_entry::unit) == operations.end())
          operations.push_back(operation);
    for (size_t at = 0; at < lists.size(); ++at)
      for (const auto& operation : operations) {
        const auto match = std::ranges::find(lists[at], operation.unit, &peach_style_entry::unit);
        result[at].push_back(match == lists[at].end() ? identity(operation) : *match);
      }
    return result;
  }
  for (size_t index = 0; index < longest.size(); ++index) {
    const auto operation = longest[index];
    if (operation.unit < PEACH_TRANSFORM_TRANSLATE_X) return {};
    const uint32_t alternate = alternateUnit(operation.unit);
    bool mixed = false;
    for (auto list : lists) {
      if (index >= list.size() || list[index].unit == operation.unit) continue;
      if (alternate == PEACH_STYLE_UNSET || list[index].unit != alternate) return {};
      mixed = true;
    }
    for (size_t at = 0; at < lists.size(); ++at) {
      const auto list = lists[at];
      const auto emit = [&](peach_style_entry entry) {
        result[at].push_back(index < list.size() && list[index].unit == entry.unit ? list[index] : identity(entry));
      };
      emit(operation);
      if (mixed) {
        auto additional = operation;
        additional.unit = alternate;
        emit(additional);
      }
    }
  }
  return result;
}

namespace {
using peach_transform::Matrix;
using Vector = std::array<double, 3>;
using Quaternion = std::array<double, 4>;

template <size_t N>
double dot(const std::array<double, N>& a, const std::array<double, N>& b) {
  double result = 0;
  for (size_t i = 0; i < N; ++i) result += a[i] * b[i];
  return result;
}

Vector cross(const Vector& a, const Vector& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

struct Components {
  Vector translation, scale, skew;
  Quaternion perspective, rotation;
};

std::optional<Components> decompose(Matrix matrix, bool planar) {
  if (matrix[15] == 0) return {};
  const double homogeneous = matrix[15];
  for (auto& value : matrix) value /= homogeneous;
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
  result.perspective = {perspective[0], perspective[1], perspective[2], 1 - dot(perspective, result.translation)};

  size_t skew = 0;
  for (size_t col = 0; col < 3; ++col) {
    const size_t first = skew;
    for (size_t prev = 0; prev < col; ++prev) {
      const double projection = dot(basis[col], basis[prev]);
      for (size_t row = 0; row < 3; ++row) basis[col][row] -= projection * basis[prev][row];
      result.skew[skew++] = projection;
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
  return result;
}

Quaternion slerp(const Quaternion& from, const Quaternion& to, double progress) {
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

Matrix compose(const Components& parts) {
  const auto [x, y, z, w] = parts.rotation;
  const Matrix rotation{
    1 - 2 * (y*y + z*z), 2 * (x*y + z*w), 2 * (x*z - y*w), 0,
    2 * (x*y - z*w), 1 - 2 * (x*x + z*z), 2 * (y*z + x*w), 0,
    2 * (x*z + y*w), 2 * (y*z - x*w), 1 - 2 * (x*x + y*y), 0,
    0, 0, 0, 1,
  };
  auto matrix = peach_transform::identity();
  for (size_t i = 0; i < 4; ++i) matrix[4 * i + 3] = parts.perspective[i];
  for (size_t i = 0; i < 3; ++i)
    peach_transform::appendScalar(matrix, PEACH_MOTION_TRANSLATE_X + i, parts.translation[i]);
  matrix = peach_transform::multiply(matrix, rotation);
  for (size_t row = 0; row < 4; ++row) {
    matrix[8 + row] += matrix[row] * parts.skew[1] + matrix[4 + row] * parts.skew[2];
    matrix[4 + row] += matrix[row] * parts.skew[0];
  }
  for (size_t i = 0; i < 3; ++i)
    peach_transform::appendScalar(matrix, PEACH_MOTION_SCALE_X + i, parts.scale[i]);
  return matrix;
}

std::optional<Matrix> mixMatrices(const Matrix& a, const Matrix& b, double progress) {
  const bool planar = peach_transform::is2D(a) && peach_transform::is2D(b);
  auto from = decompose(a, planar);
  const auto to = decompose(b, planar);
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
}  // namespace

TransformInterpolation interpolateTransforms(TransformRecords from, TransformRecords to) {
  const TransformRecords lists[]{from, to};
  if (auto matched = matchTransformChannels(lists)) {
    const auto count = matched->front().size();
    return {std::move((*matched)[0]), std::move((*matched)[1]), count};
  }
  TransformInterpolation result{{}, {}, 0};
  const auto primitive = [](TransformRecords operations) {
    if (operations.empty() || operations.front().unit < PEACH_TRANSFORM_TRANSLATE_X) return TransformRecords{};
    const auto count = size_t(std::clamp(operations.front().value[3], 1.0, double(operations.size())));
    return operations.first(count);
  };
  while (!from.empty() || !to.empty()) {
    const TransformRecords parts[]{primitive(from), primitive(to)};
    if ((parts[0].empty() && !from.empty()) || (parts[1].empty() && !to.empty())) break;
    auto matching = matchTransformChannels(parts);
    if (!matching) break;
    for (auto& part : *matching) {
      for (auto& operation : part) operation.value[3] = 0;
      part.front().value[3] = part.size();
    }
    result.from.insert(result.from.end(), (*matching)[0].begin(), (*matching)[0].end());
    result.to.insert(result.to.end(), (*matching)[1].begin(), (*matching)[1].end());
    from = from.subspan(parts[0].size());
    to = to.subspan(parts[1].size());
  }
  result.direct = result.from.size();
  result.from.insert(result.from.end(), from.begin(), from.end());
  result.to.insert(result.to.end(), to.begin(), to.end());
  return result;
}

bool TransformInterpolation::interpolates(double width, double height) const {
  if (direct == from.size() && direct == to.size()) return true;
  const auto a = peach_transform::operationsMatrix(TransformRecords(from).subspan(direct), width, height);
  const auto b = peach_transform::operationsMatrix(TransformRecords(to).subspan(direct), width, height);
  const bool planar = peach_transform::is2D(a) && peach_transform::is2D(b);
  return decompose(a, planar).has_value() && decompose(b, planar).has_value();
}

void TransformInterpolation::sample(peach::css::Records& records, double progress, double width, double height) const {
  records.assign(from.begin(), from.begin() + direct);
  for (size_t i = 0; i < direct; ++i)
    records[i].value[0] = std::lerp(from[i].value[0], to[i].value[0], progress);
  if (direct == from.size() && direct == to.size()) return;
  const auto a = peach_transform::operationsMatrix(TransformRecords(from).subspan(direct), width, height);
  const auto b = peach_transform::operationsMatrix(TransformRecords(to).subspan(direct), width, height);
  if (auto matrix = mixMatrices(a, b, progress)) {
    for (size_t col = 0; col < 4; ++col) {
      auto& entry = records.emplace_back(peach_style_entry{PEACH_FIELD_transform,
          uint32_t(PEACH_TRANSFORM_MATRIX_0 + col), {}});
      std::copy_n(matrix->begin() + 4 * col, 4, entry.value);
    }
  } else {
    const auto& discrete = progress < .5 ? from : to;
    records.insert(records.end(), discrete.begin() + direct, discrete.end());
  }
}

}  // namespace peach_core_impl
#endif
