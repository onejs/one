/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/Yoga.h>

#include <yoga/algorithm/PixelGrid.h>

#include <cstdint>
#include <cstring>
#include <yoga/numeric/Comparison.h>

namespace facebook::yoga {

float roundValueToPixelGrid(
    const double value,
    const double pointScaleFactor,
    const bool forceCeil,
    const bool forceFloor) {
  const double scaled = value * pointScaleFactor;
  double fraction = std::copysign(scaled - std::trunc(scaled), scaled);
  if (fraction == 0.0) return static_cast<float>((scaled - fraction) / pointScaleFactor);
  if (std::isnan(fraction)) return YGUndefined;
  if (fraction < 0) ++fraction;

  // keep values within yoga's tolerance of a pixel on that pixel, even for text.
  const double threshold = forceCeil ? 0.0 : forceFloor ? 1.0 : 0.5;
  const bool close = yoga::inexactEquals(fraction, threshold);
  const bool up = close ? !forceCeil : fraction > threshold;
  return static_cast<float>((scaled - fraction + (up ? 1.0 : 0.0)) / pointScaleFactor);
}

static bool sameBits(float a, float b) {
  uint32_t x;
  uint32_t y;
  std::memcpy(&x, &a, sizeof x);
  std::memcpy(&y, &b, sizeof y);
  return x == y;
}

// rounds the subtree and returns whether every value was already rounded
static bool roundSubtree(
    yoga::Node* const node,
    const double absoluteLeft,
    const double absoluteTop) {
  auto& layout = node->getLayout();
  if (layout.zeroedForDisplayNone) return true;
  const auto pointScaleFactor =
      static_cast<double>(node->getConfig()->getPointScaleFactor());

  const double nodeLeft = layout.position(PhysicalEdge::Left);
  const double nodeTop = layout.position(PhysicalEdge::Top);

  // rounding an already rounded size again can grow it a pixel on every pass.
  const double nodeWidth = layout.rawDimension(Dimension::Width);
  const double nodeHeight = layout.rawDimension(Dimension::Height);

  const double absoluteNodeLeft = absoluteLeft + nodeLeft;
  const double absoluteNodeTop = absoluteTop + nodeTop;

  const double absoluteNodeRight = absoluteNodeLeft + nodeWidth;
  const double absoluteNodeBottom = absoluteNodeTop + nodeHeight;

  bool fixed = true;
  if (pointScaleFactor != 0.0) {
    // If a node has a custom measure function we never want to round down its
    // size as this could lead to unwanted text truncation.
    const bool textRounding = node->getNodeType() == NodeType::Text;

    const float left =
        roundValueToPixelGrid(nodeLeft, pointScaleFactor, false, textRounding);
    const float top =
        roundValueToPixelGrid(nodeTop, pointScaleFactor, false, textRounding);

    const auto fractional = [pointScaleFactor](double size) {
      const double scaled = size * pointScaleFactor;
      return !yoga::inexactEquals(round(scaled), scaled);
    };
    const bool hasFractionalWidth = textRounding && fractional(nodeWidth);
    const bool hasFractionalHeight = textRounding && fractional(nodeHeight);

    const float width = roundValueToPixelGrid(
                            absoluteNodeRight,
                            pointScaleFactor,
                            hasFractionalWidth,
                            (textRounding && !hasFractionalWidth)) -
        roundValueToPixelGrid(
                            absoluteNodeLeft, pointScaleFactor, false, textRounding);
    const float height = roundValueToPixelGrid(
                             absoluteNodeBottom,
                             pointScaleFactor,
                             hasFractionalHeight,
                             (textRounding && !hasFractionalHeight)) -
        roundValueToPixelGrid(
                             absoluteNodeTop, pointScaleFactor, false, textRounding);

    fixed = sameBits(left, layout.position(PhysicalEdge::Left)) &&
        sameBits(top, layout.position(PhysicalEdge::Top)) &&
        sameBits(width, layout.dimension(Dimension::Width)) &&
        sameBits(height, layout.dimension(Dimension::Height));

    if (!fixed) {
      layout.setPosition(PhysicalEdge::Left, left);
      layout.setPosition(PhysicalEdge::Top, top);
      layout.setDimension(Dimension::Width, width);
      layout.setDimension(Dimension::Height, height);
      node->setHasNewLayout(true);
    }
  }

  if (const auto* external = node->externalLayout()) {
    external->place(node);
    node->roundedOrigin() = {absoluteLeft, absoluteTop, fixed};
    return fixed;
  }
  bool childChanged = false;
  for (yoga::Node* child : node->getChildren()) {
    if (child->getOwner() != node || child->isOmittedFromLayout()) {
      continue;
    }
    // rounding is a pure function of a subtree's values and its origin, so a
    // subtree nothing laid out since a rounding that changed nothing, at the
    // same origin, already holds what rounding it again would write
    const auto& memo = child->roundedOrigin();
    if (!child->getHasNewLayout() && memo.fixed &&
        memo.left == absoluteNodeLeft && memo.top == absoluteNodeTop) {
      continue;
    }
    if (!roundSubtree(child, absoluteNodeLeft, absoluteNodeTop)) {
      fixed = false;
      childChanged = true;
    }
  }
  if (childChanged) node->setHasNewLayout(true);
  node->roundedOrigin() = {absoluteLeft, absoluteTop, fixed};
  return fixed;
}

void roundLayoutResultsToPixelGrid(
    yoga::Node* const node,
    const double absoluteLeft,
    const double absoluteTop) {
  roundSubtree(node, absoluteLeft, absoluteTop);
}

} // namespace facebook::yoga
