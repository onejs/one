#pragma once

#include "block_layout.h"
#include <yoga/algorithm/CalculateLayout.h>
#include <algorithm>
#include <cmath>

namespace peach_layout {

// a control its host measures has one width, whatever its container asks, and so has react native's own view
inline bool hasOneContentWidth(const facebook::yoga::Node* node) {
  return (node->hasMeasureFunc() && !node->hasMinContentMeasureFunc()) ||
      node->hasErrata(facebook::yoga::Errata::MinSizeUndefinedInsteadOfAuto);
}

// the border box width that min-content or max-content gives a flex box, whatever its own width and limits
inline double flexContentWidth(facebook::yoga::Node* node, bool least, double containingWidth,
                               double borderHeight = NAN) {
  using namespace facebook::yoga;
  const auto keyword = least && !hasOneContentWidth(node) ? StyleSizeLength::ofMinContent()
                                                          : StyleSizeLength::ofMaxContent();
  return measureContentWidth(
      node, keyword, static_cast<float>(containingWidth),
      std::isfinite(borderHeight) ? static_cast<float>(borderHeight) : YGUndefined);
}

inline peach_block::Size layoutAtomicFlex(facebook::yoga::Node* node, double borderWidth,
                                         double containingWidth, double containingHeight,
                                         double borderHeight) {
  using namespace facebook::yoga;
  auto& style = node->style();
  const auto oldWidth = style.dimension(Dimension::Width);
  const auto oldHeight = style.dimension(Dimension::Height);
  const float ownerWidth = static_cast<float>(containingWidth);
  const float ownerHeight = static_cast<float>(containingHeight);
  const auto direction = node->resolveDirection(Direction::LTR);
  const auto setBorderSize = [&](Dimension axis, double size) {
    const auto inset = style.boxSizing() == BoxSizing::ContentBox
        ? style.computePaddingAndBorderForDimension(direction, axis, ownerWidth)
        : 0;
    style.setDimension(axis, StyleSizeLength::points(static_cast<float>(std::max(0.0, size - inset))));
  };
  const bool hasBorderWidth = std::isfinite(borderWidth);
  if (hasBorderWidth) setBorderSize(Dimension::Width, borderWidth);
  float intrinsicHeight = -1.0f;
  if (std::isfinite(borderHeight)) {
    setBorderSize(Dimension::Height, borderHeight);
  } else if (hasBorderWidth && style.aspectRatio().isDefined() &&
             oldHeight.resolve(ownerHeight).isUndefined()) {
    const auto verticalInsets = style.computePaddingAndBorderForDimension(
        direction, Dimension::Height, ownerWidth);
    const float preferred = style.dimension(Dimension::Width).value().unwrap() / style.aspectRatio().unwrap();
    const bool contentBox = style.boxSizing() == BoxSizing::ContentBox;
    float height = preferred;
    const auto minHeight = style.minDimension(Dimension::Height);
    if (node->getChildCount() && style.overflow() == Overflow::Visible &&
        (minHeight.isAuto() || minHeight.isUndefined())) {
      node->setDirty(true);
      calculateLayout(node, ownerWidth, ownerHeight, Direction::LTR, false, true);
      height = std::max(height, node->getLayout().dimension(Dimension::Height) - (contentBox ? verticalInsets : 0));
      if (height > preferred && isRow(style.flexDirection()))
        intrinsicHeight = std::max(0.0f, preferred - (contentBox ? 0 : verticalInsets));
    }
    style.setDimension(Dimension::Height, StyleSizeLength::points(height));
  }
  node->setDirty(true);
  calculateLayout(node, ownerWidth, ownerHeight, Direction::LTR, false, hasBorderWidth, intrinsicHeight);
  style.setDimension(Dimension::Width, oldWidth);
  style.setDimension(Dimension::Height, oldHeight);
  return {node->getLayout().dimension(Dimension::Width),
          node->getLayout().dimension(Dimension::Height)};
}

}  // namespace peach_layout
