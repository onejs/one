/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <array>

#include <yoga/debug/AssertFatal.h>
#include <yoga/enums/Dimension.h>
#include <yoga/enums/Direction.h>
#include <yoga/enums/Edge.h>
#include <yoga/enums/FlexDirection.h>
#include <yoga/enums/PhysicalEdge.h>
#include <yoga/node/CachedMeasurement.h>
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

struct LayoutResults {
  // This value was chosen based on empirical data:
  // 98% of analyzed layouts require less than 8 entries.
  static constexpr int32_t MaxCachedMeasurements = 8;

  uint32_t computedFlexBasisGeneration = 0;
  FloatOptional computedFlexBasis = {};

  // Per-flex-item floor along the main axis derived from CSS Flexbox §4.5
  // automatic minimum sizing. Set by `resolveAutoMinMainSizes` when the parent's
  // config does NOT carry the `MinSizeUndefinedInsteadOfAuto` errata and the
  // item has no explicit main-axis `min-{width,height}`. Read by the
  // shrink/bound machinery to keep items at least this large. `Undefined`
  // means "no auto-min applies."
  FloatOptional computedAutoMinMainSize = {};

  // the border box lengths that min-content, max-content and fit-content limits come to, undefined for
  // any other limit. the item's container sets them before it sizes the item
  struct ContentLimits {
    std::array<FloatOptional, 2> min{};
    std::array<FloatOptional, 2> max{};
    bool operator==(const ContentLimits&) const = default;
  } contentLimits;

  // the least width, the least height and the whole width of a box's content
  struct ContentMeasurement {
    uint32_t epoch = 0;
    // the pass that measured a dirty box, which can change again before the next one. 0 for a clean box
    uint32_t generation = 0;
    Direction direction = Direction::Inherit;
    FlexDirection axis = FlexDirection::Column;
    float ownerWidth = YGUndefined;
    float definiteCross = YGUndefined;
    float size = 0;
  };
  std::array<ContentMeasurement, 3> contentMeasurements;

  // Instead of recomputing the entire layout every single time, we cache some
  // information to break early when nothing changed
  uint32_t generationCount = 0;
  uint32_t configVersion = 0;
  Direction lastOwnerDirection = Direction::Inherit;
  bool zeroedForDisplayNone = false;
  // while a box's content is measured, no limit of its own holds it
  bool ignoresLimits = false;

  uint8_t nextCachedMeasurementsIndex = 0;
  // the last definite width and height of the container that this box was measured in
  float ownerWidth = YGUndefined;
  float ownerHeight = YGUndefined;
  // the width of the container that the margins and the paddings here were taken of
  float edgesOwnerWidth = YGUndefined;
  // the width of the container that this box was laid out in, where a part of the container sizes it or it is absolute
  float layoutOwnerWidth = YGUndefined;
  std::array<CachedMeasurement, MaxCachedMeasurements> cachedMeasurements = {};

  CachedMeasurement cachedLayout{};

  struct AbsoluteProposal {
    float width = YGUndefined;
    float height = YGUndefined;
    float ownerHeight = YGUndefined;
    SizingMode widthMode = SizingMode::MaxContent;
    SizingMode heightMode = SizingMode::MaxContent;
    bool measuresSize = false;
    bool valid = false;
  } absoluteProposal;

  Direction direction() const {
    return direction_;
  }

  void setDirection(Direction direction) {
    direction_ = direction;
  }

  bool hadOverflow() const {
    return hadOverflow_;
  }

  void setHadOverflow(bool hadOverflow) {
    hadOverflow_ = hadOverflow;
  }

  // the one that the box is laid out in just now
  SizingMode heightSizingMode() const {
    return heightSizingMode_;
  }

  void setHeightSizingMode(SizingMode mode) {
    heightSizingMode_ = mode;
  }

  float dimension(Dimension axis) const {
    return dimensions_[yoga::to_underlying(axis)];
  }

  void setDimension(Dimension axis, float dimension) {
    dimensions_[yoga::to_underlying(axis)] = dimension;
  }

  float measuredDimension(Dimension axis) const {
    return measuredDimensions_[yoga::to_underlying(axis)];
  }

  float rawDimension(Dimension axis) const {
    return rawDimensions_[yoga::to_underlying(axis)];
  }

  void setMeasuredDimension(Dimension axis, float dimension) {
    measuredDimensions_[yoga::to_underlying(axis)] = dimension;
  }

  void setRawDimension(Dimension axis, float dimension) {
    rawDimensions_[yoga::to_underlying(axis)] = dimension;
  }

  float position(PhysicalEdge physicalEdge) const {
    return position_[yoga::to_underlying(physicalEdge)];
  }

  void setPosition(PhysicalEdge physicalEdge, float dimension) {
    position_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float margin(PhysicalEdge physicalEdge) const {
    return margin_[yoga::to_underlying(physicalEdge)];
  }

  void setMargin(PhysicalEdge physicalEdge, float dimension) {
    margin_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float border(PhysicalEdge physicalEdge) const {
    return border_[yoga::to_underlying(physicalEdge)];
  }

  void setBorder(PhysicalEdge physicalEdge, float dimension) {
    border_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float padding(PhysicalEdge physicalEdge) const {
    return padding_[yoga::to_underlying(physicalEdge)];
  }

  void setPadding(PhysicalEdge physicalEdge, float dimension) {
    padding_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  bool operator==(LayoutResults layout) const;

 private:
  Direction direction_ : bitCount<Direction>() = Direction::Inherit;
  bool hadOverflow_ : 1 = false;
  SizingMode heightSizingMode_ = SizingMode::MaxContent;

  std::array<float, 2> dimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 2> measuredDimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 2> rawDimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 4> position_ = {};
  std::array<float, 4> margin_ = {};
  std::array<float, 4> border_ = {};
  std::array<float, 4> padding_ = {};
};

} // namespace facebook::yoga
