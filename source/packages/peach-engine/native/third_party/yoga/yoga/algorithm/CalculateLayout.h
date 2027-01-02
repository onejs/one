/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <yoga/Yoga.h>
#include <yoga/algorithm/FlexDirection.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

using ScrollAxisPolicy = bool (*)(const Node& node, FlexDirection axis);
void setScrollAxisPolicy(ScrollAxisPolicy policy);
using NaturalRatioPolicy = bool (*)(const Node& node);
void setNaturalRatioPolicy(NaturalRatioPolicy policy);
using FlexBasisChildWork = void (*)(const void* data, size_t index);
using FlexBasisBatch = bool (*)(const Node& parent, const std::vector<Node*>& children,
                               const void* data, FlexBasisChildWork work);
void setFlexBasisBatch(FlexBasisBatch batch);
void setFlexTailBatch(FlexBasisBatch batch);
void setNaturalHeightRoot(Node* root);
void setLayoutLeaseRoot(Node* root);
void invalidateContentMeasurements();

void calculateLayout(
    yoga::Node* node,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection,
    bool stretchAutoHeight = true,
    bool stretchAutoWidth = true,
    float rootIntrinsicHeight = -1.0f);

// lays the absolute boxes a flex container holds against the containing block outside it, whose padding box
// starts at left and top from the container's border box
void layoutOuterAbsolutes(yoga::Node* node, float left, float top, float width, float height);

bool calculateLayoutInternal(
    yoga::Node* node,
    float availableWidth,
    float availableHeight,
    Direction ownerDirection,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    bool performLayout,
    LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

void constrainToMaxSize(
    const yoga::Node* node,
    Direction direction,
    FlexDirection axis,
    float ownerAxisSize,
    float ownerWidth,
    /*in_out*/ SizingMode* mode,
    /*in_out*/ float* size);

inline void constrainMaxSizeForMode(
    const yoga::Node* node,
    Direction direction,
    FlexDirection axis,
    float ownerAxisSize,
    float ownerWidth,
    /*in_out*/ SizingMode* mode,
    /*in_out*/ float* size) {
  if (node->style().hasMaxDimension(isRow(axis) ? Dimension::Width : Dimension::Height)) [[unlikely]] {
    constrainToMaxSize(node, direction, axis, ownerAxisSize, ownerWidth, mode, size);
  }
}

float calculateAvailableInnerDimension(
    const yoga::Node* const node,
    const Direction direction,
    const Dimension dimension,
    const float availableDim,
    float paddingAndBorder,
    const float ownerDim,
    const float ownerWidth);

// css sizing §4: the border box width that min-content, max-content or fit-content gives in a room
float computeContentWidth(
    yoga::Node* node,
    const Style::SizeLength& width,
    Direction ownerDirection,
    float room,
    float ownerWidth,
    float definiteHeight = YGUndefined);

// the same for a box that no flex container lays out, by its content alone: min-content or max-content
float measureContentWidth(
    yoga::Node* node,
    const Style::SizeLength& width,
    float ownerWidth,
    float definiteHeight = YGUndefined);

// keeps on a box what its content makes of its limits, for all that bounds it from there on. an undefined room
// is one not known yet
void resolveContentWidthLimits(
    yoga::Node* child,
    Direction direction,
    float ownerWidth,
    float room);
void resolveContentHeightLimits(
    yoga::Node* child,
    Direction direction,
    float width,
    float ownerWidth);

void zeroOutLayoutRecursively(yoga::Node* const node);

void cleanupContentsNodesRecursively(yoga::Node* node, bool didPerformLayout);

} // namespace facebook::yoga
