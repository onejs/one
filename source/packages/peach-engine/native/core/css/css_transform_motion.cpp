#include "css_transform_motion.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "../style/transform_matrix.h"
#include "../style/peach_core_closure_fields.h"

#include <algorithm>
#include <bitset>
#include <cmath>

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

std::optional<double> percentExtent(uint32_t unit, double width, double height) {
  if (unit == PEACH_TRANSFORM_TRANSLATE_X_PERCENT) return width / 100;
  if (unit == PEACH_TRANSFORM_TRANSLATE_Y_PERCENT) return height / 100;
  return {};
}

// a layer applies translation, rotation and scale in that order, once per axis.
std::optional<peach_motion_property> LayerTransform::append(uint32_t unit) {
  peach_motion_property property;
  int order = 0;
  switch (unit) {
    case PEACH_TRANSFORM_TRANSLATE_X:
    case PEACH_TRANSFORM_TRANSLATE_X_PERCENT: property = PEACH_MOTION_TRANSLATE_X; break;
    case PEACH_TRANSFORM_TRANSLATE_Y:
    case PEACH_TRANSFORM_TRANSLATE_Y_PERCENT: property = PEACH_MOTION_TRANSLATE_Y; break;
    case PEACH_TRANSFORM_ROTATE_Z: property = PEACH_MOTION_ROTATE_Z; order = 1; break;
    case PEACH_TRANSFORM_SCALE_X: property = PEACH_MOTION_SCALE_X; order = 2; break;
    case PEACH_TRANSFORM_SCALE_Y: property = PEACH_MOTION_SCALE_Y; order = 2; break;
    default: return {};
  }
  if (order < rank || (order && (channels & (1u << property)))) return {};
  rank = order;
  channels |= 1u << property;
  return property;
}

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
      if (family(operation.unit) != group || operation.unit >= used.size() || used[operation.unit]) return false;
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

TransformInterpolation interpolateTransforms(TransformRecords from, TransformRecords to) {
  const TransformRecords lists[]{from, to};
  if (auto matched = matchTransformChannels(lists)) {
    const auto count = matched->front().size();
    return {std::move((*matched)[0]), std::move((*matched)[1]), count};
  }
  TransformInterpolation result{{}, {}, 0};
  const auto primitive = [](TransformRecords operations) {
    if (operations.empty() || operations.front().unit < PEACH_TRANSFORM_TRANSLATE_X) return TransformRecords{};
    const double raw = operations.front().value[3];
    const auto count = size_t(std::isfinite(raw) ? std::clamp(raw, 1.0, double(operations.size())) : 1.0);
    return operations.first(count);
  };
  while (!from.empty() || !to.empty()) {
    const TransformRecords parts[]{primitive(from), primitive(to)};
    if ((parts[0].empty() && !from.empty()) || (parts[1].empty() && !to.empty())) break;
    auto matching = matchTransformChannels(parts);
    if (!matching) break;
    for (auto& part : *matching) {
      for (auto& operation : part) operation.value[3] = 0;
      if (!part.empty()) part.front().value[3] = part.size();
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
  constexpr auto projection = peach_transform::Projection::normalize;
  return peach_transform::decompose(a, planar, projection) && peach_transform::decompose(b, planar, projection);
}

void TransformInterpolation::sample(peach::css::Records& records, double progress, double width, double height) const {
  const double t = std::isfinite(progress) ? progress : 0.0;
  records.assign(from.begin(), from.begin() + direct);
  for (size_t i = 0; i < direct; ++i)
    records[i].value[0] = std::lerp(from[i].value[0], to[i].value[0], t);
  if (direct == from.size() && direct == to.size()) return;
  const auto a = peach_transform::operationsMatrix(TransformRecords(from).subspan(direct), width, height);
  const auto b = peach_transform::operationsMatrix(TransformRecords(to).subspan(direct), width, height);
  if (auto matrix = peach_transform::mixMatrices(a, b, t, peach_transform::Projection::normalize)) {
    for (size_t col = 0; col < 4; ++col) {
      auto& entry = records.emplace_back(peach_style_entry{PEACH_FIELD_transform,
          uint32_t(PEACH_TRANSFORM_MATRIX_0 + col), {}});
      std::copy_n(matrix->begin() + 4 * col, 4, entry.value);
    }
  } else {
    const auto& discrete = t < .5 ? from : to;
    records.insert(records.end(), discrete.begin() + direct, discrete.end());
  }
}

}  // namespace peach_core_impl
#endif
