/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <yoga/algorithm/FlexDirection.h>
#include <yoga/enums/Dimension.h>
#include <yoga/enums/FlexDirection.h>
#include <yoga/node/Node.h>
#include <yoga/numeric/Comparison.h>
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

inline float paddingAndBorderForAxis(
    const yoga::Node* const node,
    const FlexDirection axis,
    const Direction direction,
    const float widthSize) {
  return node->style().computeInlineStartPaddingAndBorder(
             axis, direction, widthSize) +
      node->style().computeInlineEndPaddingAndBorder(
          axis, direction, widthSize);
}

inline FloatOptional boundAxisWithinLimits(
    const yoga::Node* const node,
    const Direction direction,
    const FlexDirection axis,
    const FloatOptional value,
    const float axisSize,
    const float widthSize) {
  FloatOptional min;
  FloatOptional max;

  if (isColumn(axis)) {
    min = node->resolvedMinDimension(
        direction, Dimension::Height, axisSize, widthSize);
    max = node->resolvedMaxDimension(
        direction, Dimension::Height, axisSize, widthSize);
  } else if (isRow(axis)) {
    min = node->resolvedMinDimension(
        direction, Dimension::Width, axisSize, widthSize);
    max = node->resolvedMaxDimension(
        direction, Dimension::Width, axisSize, widthSize);
  }

  if (max >= FloatOptional{0} && value > max) {
    // css sizing §5: a min size wins over a smaller max size
    const bool minWins = min > max && !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto);
    return minWins ? min : max;
  }

  if (min >= FloatOptional{0} && value < min) {
    return min;
  }

  return value;
}

inline FloatOptional boundAxisWithinMinAndMax(
    const yoga::Node* const node,
    const Direction direction,
    const FlexDirection axis,
    const FloatOptional value,
    const float axisSize,
    const float widthSize) {
  const Dimension limited = isRow(axis) ? Dimension::Width : Dimension::Height;
  if (node->style().hasMinDimension(limited) || node->style().hasMaxDimension(limited)) [[unlikely]] {
    return boundAxisWithinLimits(node, direction, axis, value, axisSize, widthSize);
  }
  return value;
}

// css flexbox §9.2: the size an item takes before its line is flexed: its base size within its limits, the
// automatic minimum among them
inline float hypotheticalMainSize(
    const yoga::Node* const node,
    const Direction direction,
    const FlexDirection axis,
    const float axisSize,
    const float widthSize) {
  const auto& layout = node->getLayout();
  const auto size = boundAxisWithinMinAndMax(
      node, direction, axis, layout.computedFlexBasis, axisSize, widthSize);
  return (layout.computedAutoMinMainSize > size ? layout.computedAutoMinMainSize : size).unwrap();
}

// Like boundAxisWithinMinAndMax but also ensures that the value doesn't
// go below the padding and border amount.
inline float boundAxis(
    const yoga::Node* const node,
    const FlexDirection axis,
    const Direction direction,
    const float value,
    const float axisSize,
    const float widthSize) {
  return yoga::maxOrDefined(
      boundAxisWithinMinAndMax(
          node, direction, axis, FloatOptional{value}, axisSize, widthSize)
          .unwrap(),
      paddingAndBorderForAxis(node, axis, direction, widthSize));
}

} // namespace facebook::yoga
