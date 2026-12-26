/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <utility>

#include <yoga/Yoga.h>

#include <yoga/algorithm/AbsoluteLayout.h>
#include <yoga/algorithm/Align.h>
#include <yoga/algorithm/Baseline.h>
#include <yoga/algorithm/BoundAxis.h>
#include <yoga/algorithm/Cache.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/algorithm/FlexDirection.h>
#include <yoga/algorithm/FlexLine.h>
#include <yoga/algorithm/PixelGrid.h>
#include <yoga/algorithm/SizingMode.h>
#include <yoga/algorithm/TrailingPosition.h>
#include <yoga/debug/AssertFatal.h>
#include <yoga/debug/Log.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>
#include <yoga/numeric/Comparison.h>
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

std::atomic<uint32_t> gCurrentGenerationCount(0);
static ScrollAxisPolicy scrollAxisPolicy = nullptr;
static FlexBasisBatch flexBasisBatch = nullptr;
static FlexBasisBatch flexTailBatch = nullptr;
static thread_local Node* naturalHeightRoot = nullptr;
static thread_local Node* layoutLeaseRoot = nullptr;
void setLayoutLeaseRoot(Node* root) { layoutLeaseRoot = root; }
static thread_local uint32_t contentEpoch = 1;
// the pass this thread works for: what it measured of a dirty box holds in each pass that begins inside it. the innermost
// one began at a box that a block or a grid holds, or that stands alone, and that has a height only if it was given one
struct Pass {
  uint32_t number = 0;
  const Node* root = nullptr;
  bool rootHasHeight = false;
};
static thread_local Pass runningPass;

class RunningPass {
 public:
  explicit RunningPass(Pass pass) : outer_(std::exchange(runningPass, pass)) {}
  ~RunningPass() { runningPass = outer_; }
  RunningPass(const RunningPass&) = delete;
  RunningPass& operator=(const RunningPass&) = delete;

  static uint32_t outermost(uint32_t pass) { return runningPass.number != 0 ? runningPass.number : pass; }

 private:
  Pass outer_;
};

void invalidateContentMeasurements() {
  ++contentEpoch;
}

void setScrollAxisPolicy(ScrollAxisPolicy policy) {
  scrollAxisPolicy = policy;
}

void setFlexBasisBatch(FlexBasisBatch batch) {
  flexBasisBatch = batch;
}

void setFlexTailBatch(FlexBasisBatch batch) {
  flexTailBatch = batch;
}

void setNaturalHeightRoot(Node* root) {
  naturalHeightRoot = root;
}

static bool sharesNaturalHeight(const Node* node) {
  for (auto at = node; at; at = at->getOwner()) {
    if (at == naturalHeightRoot) return true;
  }
  return false;
}

static bool hasAutoHorizontalMargin(const Style& style) {
  for (const auto direction : {Direction::LTR, Direction::RTL}) {
    if (style.flexStartMarginIsAuto(FlexDirection::Row, direction) ||
        style.flexEndMarginIsAuto(FlexDirection::Row, direction)) {
      return true;
    }
  }
  return false;
}

static bool isColumnStretchEdge(
    const yoga::Node* const owner,
    const yoga::Node* const child) {
  if (owner == nullptr || child == nullptr) {
    return false;
  }
  const auto& ownerStyle = owner->style();
  const auto& childStyle = child->style();
  const auto childWidth = child->getProcessedDimension(Dimension::Width);
  return ownerStyle.display() == Display::Flex &&
      isColumn(ownerStyle.flexDirection()) &&
      ownerStyle.flexWrap() == Wrap::NoWrap &&
      childStyle.positionType() != PositionType::Absolute &&
      !childStyle.aspectRatio().isDefined() &&
      (childWidth.isAuto() || childWidth.isUndefined()) &&
      !hasAutoHorizontalMargin(childStyle) &&
      resolveChildAlignment(owner, child) == Align::Stretch;
}

static bool isInColumnStretchScrollSubtree(const yoga::Node* const node) {
  auto current = node;
  while (current != nullptr) {
    auto owner = current->getOwner();
    while (owner != nullptr && owner->style().display() == Display::Contents) {
      owner = owner->getOwner();
    }
    if (owner == nullptr || !isColumnStretchEdge(owner, current)) {
      return false;
    }
    if (owner->style().overflow() == Overflow::Scroll) {
      return true;
    }
    current = owner;
  }
  return false;
}

static bool isNonZeroLength(const Style::Length& length) {
  return length.isAuto() ||
      (length.value().isDefined() && length.value().unwrap() != 0.0f);
}

static bool hasNonZeroVerticalSpacing(const Style& style) {
  constexpr std::array<Edge, 4> verticalEdges = {
      Edge::Top, Edge::Bottom, Edge::Vertical, Edge::All};
  for (const auto edge : verticalEdges) {
    if (isNonZeroLength(style.margin(edge)) ||
        isNonZeroLength(style.padding(edge)) ||
        isNonZeroLength(style.border(edge))) {
      return true;
    }
  }
  return false;
}

static bool hasPercentageLength(const Style& style) {
  constexpr std::array<Edge, 9> edges = {
      Edge::Left,
      Edge::Top,
      Edge::Right,
      Edge::Bottom,
      Edge::Start,
      Edge::End,
      Edge::Horizontal,
      Edge::Vertical,
      Edge::All};
  for (const auto edge : edges) {
    if (style.margin(edge).isRelative() || style.position(edge).isRelative() ||
        style.padding(edge).isRelative() || style.border(edge).isRelative()) {
      return true;
    }
  }

  constexpr std::array<Dimension, 2> dimensions = {
      Dimension::Width, Dimension::Height};
  for (const auto dimension : dimensions) {
    if (style.dimension(dimension).isRelative() ||
        style.minDimension(dimension).isRelative() ||
        style.maxDimension(dimension).isRelative()) {
      return true;
    }
  }

  return style.flexBasis().isRelative() ||
      style.gap(Gutter::Column).isRelative() ||
      style.gap(Gutter::Row).isRelative() || style.gap(Gutter::All).isRelative();
}

static bool hasNonZeroFlex(const yoga::Node& node) {
  const auto& style = node.style();
  const auto flex = style.flex();
  const auto flexGrow = style.flexGrow();
  const auto flexShrink = style.flexShrink();
  const auto config = node.getConfig();
  const bool canGrow = flexGrow.isDefined()
      ? flexGrow.unwrap() != 0.0f
      : flex.isDefined() && flex.unwrap() > 0.0f;
  const bool canShrink = flexShrink.isDefined()
      ? flexShrink.unwrap() != 0.0f
      : (config != nullptr && config->useWebDefaults()) ||
          (flex.isDefined() && flex.unwrap() < 0.0f);
  return canGrow || canShrink;
}

static bool isHeightFitContentIndependent(const yoga::Node& node) {
  const auto& style = node.style();
  const auto height = style.dimension(Dimension::Height);
  const auto flexBasis = style.flexBasis();
  const bool hasRelativePercentPosition =
      style.position(Edge::Top).isRelative() ||
      style.position(Edge::Bottom).isRelative() ||
      style.position(Edge::Vertical).isRelative() ||
      style.position(Edge::All).isRelative();
  return !node.hasMeasureFunc() && !node.hasMinContentMeasureFunc() &&
      !node.hasBaselineFunc() && !node.isReferenceBaseline() &&
      (height.isAuto() || height.isUndefined()) &&
      style.minDimension(Dimension::Height).isUndefined() &&
      style.maxDimension(Dimension::Height).isUndefined() &&
      (flexBasis.isAuto() || flexBasis.isUndefined()) &&
      !hasNonZeroFlex(node) && style.boxSizing() == BoxSizing::BorderBox &&
      !style.aspectRatio().isDefined() &&
      style.positionType() != PositionType::Absolute &&
      style.overflow() != Overflow::Scroll &&
      style.display() == Display::Flex && isColumn(style.flexDirection()) &&
      style.alignItems() == Align::Stretch &&
      (style.alignSelf() == Align::Auto ||
       style.alignSelf() == Align::Stretch) &&
      style.justifyContent() == Justify::FlexStart &&
      style.flexWrap() == Wrap::NoWrap && !style.gap(Gutter::All).isDefined() &&
      !style.gap(Gutter::Row).isDefined() && !hasRelativePercentPosition &&
      !hasNonZeroVerticalSpacing(style) && !hasPercentageLength(style);
}

static bool canSkipHeightFitContent(const yoga::Node* const root) {
  if (root == nullptr) {
    return false;
  }

  constexpr std::size_t maxPendingNodes = 64;
  std::array<const yoga::Node*, maxPendingNodes> stack{root};
  std::size_t stackSize = 1;
  while (stackSize > 0) {
    const auto node = stack[--stackSize];
    if (node == nullptr || !isHeightFitContentIndependent(*node)) {
      return false;
    }
    for (const auto child : node->getLayoutChildren()) {
      if (stackSize == stack.size()) {
        return false;
      }
      stack[stackSize++] = child;
    }
  }
  return true;
}

// css flexbox §8.3: an item is stretched where its cross size is auto and neither of its cross margins
// is. react native's yoga stretches an item sized by its content as well
static bool isStretched(
    const yoga::Node* const node,
    yoga::Node* const child,
    const FlexDirection crossAxis,
    const Direction direction,
    const float crossAxisOwnerSize) {
  const Dimension crossDim = dimension(crossAxis);
  return resolveChildAlignment(node, child) == Align::Stretch &&
      !child->hasDefiniteLength(crossDim, crossAxisOwnerSize) &&
      (!child->getProcessedDimension(crossDim).isSizedByContent() ||
       node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto)) &&
      !child->style().flexStartMarginIsAuto(crossAxis, direction) &&
      !child->style().flexEndMarginIsAuto(crossAxis, direction);
}

// the box that the percentages of this one are of
static yoga::Node* containerOf(const yoga::Node* const node) {
  auto* container = node->getOwner();
  while (container && container->style().display() == Display::Contents) container = container->getOwner();
  return container;
}

// whether a box has its height from its content, of which a limit in percent is none (css2 §10.7). a stretched item and
// one that flexes from a length or in a height of its container's own have a height to take it of (css flexbox §9.8). it
// asks its container once at most, as that asks the next one up
static bool isAsHighAsContent(yoga::Node* const node) {
  const auto& style = node->style();
  const auto height = node->getProcessedDimension(Dimension::Height);
  if (height.isPoints() || style.aspectRatio().isDefined()) return false;
  if (node == runningPass.root) return !runningPass.rootHasHeight;
  auto* const container = containerOf(node);
  if (!container) return true;
  const auto direction = container->getLayout().direction();
  if (style.positionType() == PositionType::Absolute) {
    return !height.isRelative() &&
        (!style.isFlexStartPositionDefined(FlexDirection::Column, direction) ||
         style.isFlexStartPositionAuto(FlexDirection::Column, direction) ||
         !style.isFlexEndPositionDefined(FlexDirection::Column, direction) ||
         style.isFlexEndPositionAuto(FlexDirection::Column, direction));
  }
  if (container->style().display() == Display::Flex && isColumn(container->style().flexDirection())) {
    return !style.flexBasis().isPoints() && isAsHighAsContent(container);
  }
  if (height.isRelative() && !isAsHighAsContent(container)) return false;
  return !isStretched(container, node, FlexDirection::Column, direction, YGUndefined);
}

// whether a margin, a padding or a limit of a box may be a part of its container. react native's yoga does not ask
static bool mayBeSizedByContainer(const yoga::Node* const node) {
  return node->style().mayBeSizedByContainer() && !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto);
}

// whether the limits in percent of a box's height are none, as its container has no height but that of its content, or is
// measured to find one. the box that a pass began at is told the height of what holds it
static bool hasLimitsOfNoHeight(const yoga::Node* const node) {
  if (!mayBeSizedByContainer(node) || !node->style().hasRelativeLimits(Dimension::Height) ||
      node->style().positionType() == PositionType::Absolute || node == runningPass.root) {
    return false;
  }
  auto* const container = containerOf(node);
  return container &&
      (container->getLayout().heightSizingMode() != SizingMode::StretchFit || isAsHighAsContent(container));
}

void constrainToMaxSize(
    const yoga::Node* node,
    Direction direction,
    FlexDirection axis,
    float ownerAxisSize,
    float ownerWidth,
    /*in_out*/ SizingMode* mode,
    /*in_out*/ float* size) {
  FloatOptional maxSize = node->resolvedMaxDimension(
      direction, dimension(axis), ownerAxisSize, ownerWidth);
  if (maxSize.isDefined() && isColumn(axis) && hasLimitsOfNoHeight(node)) {
    ownerAxisSize = YGUndefined;
    maxSize = node->resolvedMaxDimension(direction, dimension(axis), ownerAxisSize, ownerWidth);
  }
  if (maxSize.isDefined() && !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto)) {
    // css sizing §5: a min size wins over a smaller max size
    maxSize = yoga::maxOrDefined(
        maxSize,
        node->resolvedMinDimension(
            direction, dimension(axis), ownerAxisSize, ownerWidth));
  }
  maxSize = maxSize + FloatOptional(node->style().computeMarginForAxis(axis, ownerWidth));
  switch (*mode) {
    case SizingMode::StretchFit:
    case SizingMode::FitContent:
      *size = (maxSize.isUndefined() || *size < maxSize.unwrap())
          ? *size
          : maxSize.unwrap();
      break;
    case SizingMode::MaxContent:
      if (maxSize.isDefined()) {
        *mode = SizingMode::FitContent;
        *size = maxSize.unwrap();
      }
      break;
  }
}

static float computeMinContentMainSize(
    yoga::Node* node,
    FlexDirection requestedAxis,
    Direction ownerDirection,
    float ownerWidth,
    float definiteCross);

static float computeMaxContentWidth(
    yoga::Node* node,
    Direction ownerDirection,
    float ownerWidth,
    float definiteHeight = YGUndefined);

// css sizing §5.1: the border box size that a box asks of its container for min-content or max-content, along the
// main axis of the flex container given
static float computeContentContribution(
    yoga::Node* node,
    const Style::SizeLength& content,
    FlexDirection axis,
    Direction ownerDirection,
    float ownerWidth,
    float definiteCross,
    const yoga::Node* flexParent = nullptr);

static bool isInFlow(const yoga::Node* const node) {
  return node->style().display() != Display::None &&
      node->style().positionType() != PositionType::Absolute;
}

// the item that alone gives way in a line that never breaks, which leaves it the same width from any base size
// that fills the line
static const yoga::Node* findOnlyShrinking(
    const yoga::Node* const node,
    const FlexDirection mainAxis,
    const float availableInnerWidth) {
  if (node->style().flexWrap() != Wrap::NoWrap) return nullptr;
  const yoga::Node* found = nullptr;
  for (const auto* child : node->getLayoutChildren()) {
    if (!isInFlow(child)) continue;
    if (child->style().computeMarginForAxis(mainAxis, availableInnerWidth) < 0.0f) return nullptr;
    if (child->resolveFlexShrink() == 0) continue;
    if (found != nullptr) return nullptr;
    found = child;
  }
  return found != nullptr && found->resolveFlexShrink() >= 1 ? found : nullptr;
}

// the height that a row's content is laid out in, undefined while the row looks for its own
static float definiteCrossHeight(
    const float height,
    const SizingMode mode,
    const LayoutData& layoutMarkerData,
    const uint32_t depth) {
  if (mode != SizingMode::StretchFit) return YGUndefined;
  return depth == 1 && layoutMarkerData.rootIntrinsicHeight >= 0
      ? std::min(height, layoutMarkerData.rootIntrinsicHeight)
      : height;
}

// css flexbox §9.8: a stretched item has a definite height only in a line that never wraps
static float definiteFlexItemHeight(
    const yoga::Node* parent,
    yoga::Node* child,
    Direction direction,
    float width,
    float height) {
  float used = child->getResolvedDimension(direction, Dimension::Height, height, width).unwrap();
  if (yoga::isUndefined(used) && yoga::isDefined(height) &&
      isRow(parent->style().flexDirection()) && parent->style().flexWrap() == Wrap::NoWrap &&
      isStretched(parent, child, FlexDirection::Column, direction, height)) {
    used = height - child->style().computeMarginForAxis(FlexDirection::Column, width);
  }
  return yoga::isDefined(used)
      ? boundAxis(child, FlexDirection::Column, direction, used, height, width)
      : YGUndefined;
}

static void computeFlexBasisForChild(
    const yoga::Node* const node,
    yoga::Node* const child,
    const float width,
    const SizingMode widthMode,
    const float height,
    const float ownerWidth,
    const float ownerHeight,
    const SizingMode heightMode,
    const Direction direction,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount,
    const bool takesWhatIsLeft,
    const bool fromContent = false) {
  const FlexDirection mainAxis =
      resolveDirection(node->style().flexDirection(), direction);
  const bool isMainAxisRow = isRow(mainAxis);
  const bool css = !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto);
  const float mainAxisSize = isMainAxisRow ? width : height;
  const float mainAxisOwnerSize = isMainAxisRow ? ownerWidth : ownerHeight;

  float childWidth = YGUndefined;
  float childHeight = YGUndefined;
  SizingMode childWidthSizingMode;
  SizingMode childHeightSizingMode;

  const FloatOptional resolvedFlexBasis = child->resolveFlexBasis(
      direction, mainAxis, mainAxisOwnerSize, ownerWidth);
  const bool isRowStyleDimDefined =
      child->hasDefiniteLength(Dimension::Width, ownerWidth);
  const bool isColumnStyleDimDefined =
      child->hasDefiniteLength(Dimension::Height, ownerHeight);

  const bool fixFlexBasisFitContent =
      node->getConfig()->isExperimentalFeatureEnabled(
          ExperimentalFeature::FixFlexBasisFitContent);

  // css sizing §5.1: a length is definite whatever the size of the container
  const bool useResolvedFlexBasis = !fromContent && resolvedFlexBasis.isDefined() &&
      (css || yoga::isDefined(mainAxisSize));

  auto preferredBasis = child->style().flexBasis();
  if (fromContent || preferredBasis.isAuto() || preferredBasis.isUndefined())
    preferredBasis = child->getProcessedDimension(dimension(mainAxis));
  if (preferredBasis.isMinContent()) {
    child->setLayoutComputedFlexBasis(FloatOptional{
        computeMinContentMainSize(child, mainAxis, direction, ownerWidth, YGUndefined)});
  } else if (useResolvedFlexBasis) {
    // a percentage basis can become definite in the stretch pass of the same generation.
    if (css || child->getLayout().computedFlexBasis.isUndefined() ||
        (child->getConfig()->isExperimentalFeatureEnabled(
             ExperimentalFeature::WebFlexBasis) &&
         child->getLayout().computedFlexBasisGeneration != generationCount)) {
      const FloatOptional paddingAndBorder = FloatOptional(
          paddingAndBorderForAxis(child, mainAxis, direction, ownerWidth));
      child->setLayoutComputedFlexBasis(
          yoga::maxOrDefined(resolvedFlexBasis, paddingAndBorder));
    }
  } else if (isMainAxisRow && isRowStyleDimDefined) {
    // The width is definite, so use that as the flex basis.
    const FloatOptional paddingAndBorder =
        FloatOptional(paddingAndBorderForAxis(
            child, FlexDirection::Row, direction, ownerWidth));

    child->setLayoutComputedFlexBasis(
        yoga::maxOrDefined(
            child->getResolvedDimension(
                direction, Dimension::Width, ownerWidth, ownerWidth),
            paddingAndBorder));
  } else if (!isMainAxisRow && isColumnStyleDimDefined) {
    // The height is definite, so use that as the flex basis.
    const FloatOptional paddingAndBorder =
        FloatOptional(paddingAndBorderForAxis(
            child, FlexDirection::Column, direction, ownerWidth));
    child->setLayoutComputedFlexBasis(
        yoga::maxOrDefined(
            child->getResolvedDimension(
                direction, Dimension::Height, ownerHeight, ownerWidth),
            paddingAndBorder));
  } else {
    // Compute the flex basis and hypothetical main size (i.e. the clamped flex
    // basis).
    childWidthSizingMode = SizingMode::MaxContent;
    childHeightSizingMode = SizingMode::MaxContent;

    auto marginRow =
        child->style().computeMarginForAxis(FlexDirection::Row, ownerWidth);
    auto marginColumn =
        child->style().computeMarginForAxis(FlexDirection::Column, ownerWidth);

    if (isRowStyleDimDefined) {
      childWidth = child
                       ->getResolvedDimension(
                           direction, Dimension::Width, ownerWidth, ownerWidth)
                       .unwrap() +
          marginRow;
      childWidthSizingMode = SizingMode::StretchFit;
    }
    if (isColumnStyleDimDefined) {
      childHeight =
          child
              ->getResolvedDimension(
                  direction, Dimension::Height, ownerHeight, ownerWidth)
              .unwrap() +
          marginColumn;
      childHeightSizingMode = SizingMode::StretchFit;
    }
    if (css && !isMainAxisRow &&
        child->getProcessedDimension(Dimension::Width).isMinContent()) {
      childWidth = marginRow +
          computeMinContentMainSize(
                       child, FlexDirection::Row, direction, ownerWidth, YGUndefined);
      childWidthSizingMode = SizingMode::StretchFit;
    }

    // css flexbox §9.2: an item's base size is the whole width of its content
    const bool takesWholeWidth = isMainAxisRow &&
        (preferredBasis.isMaxContent() ||
         (css && !preferredBasis.isFitContent() && !takesWhatIsLeft));

    // The W3C spec doesn't say anything about the 'overflow' property, but all
    // major browsers appear to implement the following logic.
    if ((!isMainAxisRow && node->style().overflow() == Overflow::Scroll) ||
        node->style().overflow() != Overflow::Scroll) {
      if (yoga::isUndefined(childWidth) && yoga::isDefined(width) &&
          !child->getProcessedDimension(Dimension::Width).isMaxContent() &&
          !takesWholeWidth) {
        childWidth = width;
        childWidthSizingMode = SizingMode::FitContent;
      }
    }

    // A zero-intrinsic-height column subtree has the same layout with an
    // unbounded height, allowing its measurement cache to survive unrelated
    // size changes elsewhere in a vertical scroll subtree.
    const bool parentDoesNotScroll =
        node != nullptr && node->style().overflow() != Overflow::Scroll;
    bool applyHeightFitContent = isMainAxisRow || parentDoesNotScroll;
    if (fixFlexBasisFitContent) {
      const bool childHadOverflow = child != nullptr && child->isDirty() &&
          child->getLayout().hadOverflow();
      const bool hasHeightIndependentSubtree = node != nullptr &&
          child != nullptr && !isMainAxisRow && parentDoesNotScroll &&
          yoga::isUndefined(childHeight) && yoga::isDefined(height) &&
          isColumnStretchEdge(node, child) &&
          isInColumnStretchScrollSubtree(node) &&
          canSkipHeightFitContent(child);
      if (hasHeightIndependentSubtree && childHadOverflow) {
        child->setLayoutHadOverflow(false);
      }
      if (hasHeightIndependentSubtree) {
        applyHeightFitContent = false;
      }
    }
    if (applyHeightFitContent && yoga::isUndefined(childHeight) &&
        yoga::isDefined(height)) {
      childHeight = height;
      childHeightSizingMode = SizingMode::FitContent;
    }

    const auto& childStyle = child->style();
    const auto stretches = [&](FlexDirection crossAxis, float crossAxisOwnerSize) {
      return css
          ? isStretched(node, child, crossAxis, direction, crossAxisOwnerSize)
          : resolveChildAlignment(node, child) == Align::Stretch;
    };
    const float definiteLineHeight = definiteCrossHeight(height, heightMode, layoutMarkerData, depth);
    const float availableCross = isMainAxisRow ? definiteLineHeight
        : widthMode == SizingMode::StretchFit ? width : YGUndefined;
    auto& cross = isMainAxisRow ? childHeight : childWidth;
    auto& crossMode = isMainAxisRow ? childHeightSizingMode : childWidthSizingMode;
    const bool stretch = yoga::isDefined(availableCross) && crossMode != SizingMode::StretchFit &&
        (isMainAxisRow ? !isColumnStyleDimDefined && stretches(FlexDirection::Column, ownerHeight)
                       : !isRowStyleDimDefined && stretches(FlexDirection::Row, ownerWidth));
    if (stretch) {
      cross = availableCross;
      crossMode = SizingMode::StretchFit;
    }
    if (childStyle.aspectRatio().isDefined() && crossMode == SizingMode::StretchFit) {
      const float border = cross - (isMainAxisRow ? marginColumn : marginRow);
      // react native omits the main-axis margin for a stretched item.
      const float margin = stretch && !css ? 0.0f : (isMainAxisRow ? marginRow : marginColumn);
      (isMainAxisRow ? childWidth : childHeight) =
          margin + sizeFromAspectRatio(child, mainAxis, direction, border, ownerWidth, ownerHeight);
      (isMainAxisRow ? childWidthSizingMode : childHeightSizingMode) = SizingMode::StretchFit;
    }

    constrainMaxSizeForMode(
        child,
        direction,
        FlexDirection::Row,
        ownerWidth,
        ownerWidth,
        &childWidthSizingMode,
        &childWidth);
    constrainMaxSizeForMode(
        child,
        direction,
        FlexDirection::Column,
        ownerHeight,
        ownerWidth,
        &childHeightSizingMode,
        &childHeight);

    // a height at this width would be of no use: the item takes its own once the line is shared out
    if (css && isMainAxisRow && childWidthSizingMode == SizingMode::MaxContent &&
        childHeightSizingMode != SizingMode::FitContent && childStyle.aspectRatio().isUndefined() &&
        child->getChildCount() != 0) {
      const float definiteHeight =
          definiteFlexItemHeight(node, child, direction, ownerWidth, definiteLineHeight);
      const float whole = computeMaxContentWidth(child, direction, ownerWidth, definiteHeight);
      child->setLayoutComputedFlexBasis(FloatOptional(
          boundAxis(child, FlexDirection::Row, direction, whole, ownerWidth, ownerWidth)));
      child->setLayoutComputedFlexBasisGeneration(generationCount);
      return;
    }

    // Measure the child
    calculateLayoutInternal(
        child,
        childWidth,
        childHeight,
        direction,
        childWidthSizingMode,
        childHeightSizingMode,
        ownerWidth,
        ownerHeight,
        false,
        LayoutPassReason::kMeasureChild,
        layoutMarkerData,
        depth,
        generationCount);

    child->setLayoutComputedFlexBasis(FloatOptional(
        yoga::maxOrDefined(
            child->getLayout().measuredDimension(dimension(mainAxis)),
            paddingAndBorderForAxis(child, mainAxis, direction, ownerWidth))));
  }
  child->setLayoutComputedFlexBasisGeneration(generationCount);
}

static FloatOptional computeAutoMinMainSize(
    const yoga::Node* parent,
    yoga::Node* child,
    FlexDirection mainAxis,
    Direction direction,
    float definiteMainSize,
    float ownerWidth,
    float ownerHeight,
    float flexContentHeight);

static LayoutResults::ContentLimits contentWidthLimits(
    yoga::Node* child,
    Direction direction,
    float room,
    float ownerWidth);

// asks something of a box while its container is still looking for its own width
template <typename Ask>
static float withRoomlessLimits(
    yoga::Node* const child,
    const Direction direction,
    const float ownerWidth,
    const Ask& ask) {
  if (!child->style().hasContentLimits()) return ask();
  auto& layout = child->getLayout();
  const auto limits = std::exchange(
      layout.contentLimits, contentWidthLimits(child, direction, YGUndefined, ownerWidth));
  const float answer = ask();
  layout.contentLimits = limits;
  return answer;
}

// css flexbox §9.9: the width a row's items take side by side, each the one its content asks for. stops
// counting where they need more than the limit
struct RowContent {
  float width;
  // whether each item stands at the width it asked for, none taking part of another's
  bool fitsItems;
};
static RowContent measureRowContentWidth(
    const yoga::Node* node,
    const FlexDirection axis,
    const float widthLimit,
    const float height,
    const SizingMode heightMode,
    const Direction direction,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  const float gap = node->style().computeGapForAxis(axis, widthLimit);
  // css sizing §5.2.1: a percentage of the width being asked for acts as auto, and what fits into it as what
  // fits without any room
  const auto bound = [&](yoga::Node* child, FloatOptional width) {
    return withRoomlessLimits(child, direction, YGUndefined, [&] {
      return boundAxisWithinMinAndMax(
                 child, direction, axis, width, YGUndefined, YGUndefined).unwrap();
    });
  };
  const bool wraps = node->style().flexWrap() != Wrap::NoWrap;
  // the content of an item with a base size of its own. on one line only an item that shrinks can fall below
  // that size, and only one that grows can exceed it
  const auto contentWidth = [&](yoga::Node* child) {
    const auto basis = child->getLayout().computedFlexBasis;
    const auto generation = child->getLayout().computedFlexBasisGeneration;
    computeFlexBasisForChild(
        node, child, YGUndefined, SizingMode::MaxContent, height, YGUndefined,
        height, heightMode, direction, layoutMarkerData, depth, generationCount, false, true);
    FloatOptional width = child->getLayout().computedFlexBasis;
    child->setLayoutComputedFlexBasis(basis);
    child->setLayoutComputedFlexBasisGeneration(generation);
    if (child->resolveFlexBasis(direction, axis, YGUndefined, YGUndefined).isUndefined()) {
      return bound(child, width);
    }
    const bool grows = child->resolveFlexGrow() > 0;
    if (!grows && width > basis) width = basis;
    if (child->resolveFlexShrink() == 0 && width < basis) width = basis;
    const auto least = grows ? FloatOptional{} : computeAutoMinMainSize(
        node, child, axis, direction, YGUndefined, YGUndefined, YGUndefined, YGUndefined);
    return yoga::maxOrDefined(bound(child, width), least.unwrap());
  };
  bool canBreakEarly = yoga::isDefined(widthLimit);
  if (canBreakEarly) {
    for (const auto* child : node->getLayoutChildren()) {
      if (isInFlow(child) && child->style().computeMarginForAxis(axis, widthLimit) < 0.0f) {
        canBreakEarly = false;
        break;
      }
    }
  }
  float width = 0;
  float widest = 0;
  bool isFirst = true;
  bool fitsItems = true;
  for (auto* child : node->getLayoutChildren()) {
    if (canBreakEarly && width > widthLimit) break;
    if (!isInFlow(child)) continue;
    width += (child->processFlexBasis().isAuto() &&
                      !child->getProcessedDimension(Dimension::Width).isRelative()
                  ? bound(child, child->getLayout().computedFlexBasis)
                  : contentWidth(child)) +
        child->style().computeMarginForAxis(axis, widthLimit) + (isFirst ? 0.0f : gap);
    isFirst = false;
    if (child->processFlexBasis().isAuto()) continue;
    fitsItems = false;
    if (wraps) {
      // css flexbox §9.9.1: no narrower than its widest item, whose own width counts where its base size does not
      widest = std::max(widest, child->style().computeMarginForAxis(axis, widthLimit) +
          computeContentContribution(
              child, StyleSizeLength::ofMinContent(), axis, direction, YGUndefined, YGUndefined));
    }
  }
  return {std::max(width, widest), fitsItems};
}

static void measureNodeWithMeasureFunc(
    yoga::Node* const node,
    const Direction direction,
    float availableWidth,
    float availableHeight,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    LayoutData& layoutMarkerData,
    const LayoutPassReason reason) {
  yoga::assertFatalWithNode(
      node,
      node->hasMeasureFunc(),
      "Expected node to have custom measure function");

  if (widthSizingMode == SizingMode::MaxContent) {
    availableWidth = YGUndefined;
  }
  if (heightSizingMode == SizingMode::MaxContent) {
    availableHeight = YGUndefined;
  }

  const auto& layout = node->getLayout();
  const float paddingAndBorderAxisRow = layout.padding(PhysicalEdge::Left) +
      layout.padding(PhysicalEdge::Right) + layout.border(PhysicalEdge::Left) +
      layout.border(PhysicalEdge::Right);
  const float paddingAndBorderAxisColumn = layout.padding(PhysicalEdge::Top) +
      layout.padding(PhysicalEdge::Bottom) + layout.border(PhysicalEdge::Top) +
      layout.border(PhysicalEdge::Bottom);

  const bool css = !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto);
  if (css && yoga::isDefined(availableWidth)) {
    // css: the content is broken at the width the box ends up with
    availableWidth = boundAxis(
        node, FlexDirection::Row, direction, availableWidth, ownerWidth, ownerWidth);
  }

  // We want to make sure we don't call measure with negative size
  const float innerWidth = yoga::isUndefined(availableWidth)
      ? availableWidth
      : yoga::maxOrDefined(0.0f, availableWidth - paddingAndBorderAxisRow);
  const float innerHeight = yoga::isUndefined(availableHeight)
      ? availableHeight
      : yoga::maxOrDefined(0.0f, availableHeight - paddingAndBorderAxisColumn);

  if (widthSizingMode == SizingMode::StretchFit &&
      heightSizingMode == SizingMode::StretchFit) {
    // Don't bother sizing the text if both dimensions are already defined.
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Row,
            direction,
            availableWidth,
            ownerWidth,
            ownerWidth),
        Dimension::Width);
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Column,
            direction,
            availableHeight,
            ownerHeight,
            ownerWidth),
        Dimension::Height);
  } else {
    Event::publish<Event::MeasureCallbackStart>(node);

    // Measure the text under the current constraints.
    YGSize measuredSize = node->measure(
        innerWidth,
        measureMode(widthSizingMode),
        innerHeight,
        measureMode(heightSizingMode));
    if (css && widthSizingMode == SizingMode::FitContent) {
      const float width = boundAxis(
          node, FlexDirection::Row, direction, measuredSize.width + paddingAndBorderAxisRow,
          ownerWidth, ownerWidth);
      if (width < measuredSize.width + paddingAndBorderAxisRow &&
          !yoga::inexactEquals(width, measuredSize.width + paddingAndBorderAxisRow)) {
        // the longest word needs more than the max width, and the lines are broken at that one
        measuredSize = node->measure(
            std::max(0.0f, width - paddingAndBorderAxisRow), MeasureMode::Exactly, innerHeight,
            measureMode(heightSizingMode));
      }
    }

    layoutMarkerData.measureCallbacks += 1;
    layoutMarkerData.measureCallbackReasonsCount[static_cast<size_t>(reason)] +=
        1;

    Event::publish<Event::MeasureCallbackEnd>(
        node,
        {.width = innerWidth,
         .widthMeasureMode = unscopedEnum(measureMode(widthSizingMode)),
         .height = innerHeight,
         .heightMeasureMode = unscopedEnum(measureMode(heightSizingMode)),
         .measuredWidth = measuredSize.width,
         .measuredHeight = measuredSize.height,
         .reason = reason});

    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Row,
            direction,
            (widthSizingMode == SizingMode::MaxContent ||
             widthSizingMode == SizingMode::FitContent)
                ? measuredSize.width + paddingAndBorderAxisRow
                : availableWidth,
            ownerWidth,
            ownerWidth),
        Dimension::Width);

    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Column,
            direction,
            (heightSizingMode == SizingMode::MaxContent ||
             heightSizingMode == SizingMode::FitContent)
                ? measuredSize.height + paddingAndBorderAxisColumn
                : availableHeight,
            ownerHeight,
            ownerWidth),
        Dimension::Height);
  }
}

// For nodes with no children, use the available values if they were provided,
// or the minimum size as indicated by the padding and border sizes.
static void measureNodeWithoutChildren(
    yoga::Node* const node,
    const Direction direction,
    const float availableWidth,
    const float availableHeight,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight) {
  const auto& layout = node->getLayout();

  float width = availableWidth;
  if (widthSizingMode == SizingMode::MaxContent ||
      widthSizingMode == SizingMode::FitContent) {
    width = layout.padding(PhysicalEdge::Left) +
        layout.padding(PhysicalEdge::Right) +
        layout.border(PhysicalEdge::Left) + layout.border(PhysicalEdge::Right);
  }
  node->setLayoutMeasuredDimension(
      boundAxis(
          node, FlexDirection::Row, direction, width, ownerWidth, ownerWidth),
      Dimension::Width);

  float height = availableHeight;
  if (heightSizingMode == SizingMode::MaxContent ||
      heightSizingMode == SizingMode::FitContent) {
    height = layout.padding(PhysicalEdge::Top) +
        layout.padding(PhysicalEdge::Bottom) +
        layout.border(PhysicalEdge::Top) + layout.border(PhysicalEdge::Bottom);
  }
  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Column,
          direction,
          height,
          ownerHeight,
          ownerWidth),
      Dimension::Height);
}

inline bool isFixedSize(float dim, SizingMode sizingMode) {
  return sizingMode == SizingMode::StretchFit ||
      (yoga::isDefined(dim) && sizingMode == SizingMode::FitContent &&
       dim <= 0.0);
}

static bool measureNodeWithFixedSize(
    yoga::Node* const node,
    const Direction direction,
    const float availableWidth,
    const float availableHeight,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight) {
  if (isFixedSize(availableWidth, widthSizingMode) &&
      isFixedSize(availableHeight, heightSizingMode)) {
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Row,
            direction,
            yoga::isUndefined(availableWidth) ||
                    (widthSizingMode == SizingMode::FitContent &&
                     availableWidth < 0.0f)
                ? 0.0f
                : availableWidth,
            ownerWidth,
            ownerWidth),
        Dimension::Width);

    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Column,
            direction,
            yoga::isUndefined(availableHeight) ||
                    (heightSizingMode == SizingMode::FitContent &&
                     availableHeight < 0.0f)
                ? 0.0f
                : availableHeight,
            ownerHeight,
            ownerWidth),
        Dimension::Height);
    return true;
  }

  return false;
}

void zeroOutLayoutRecursively(yoga::Node* const node) {
  if (node->getLayout().zeroedForDisplayNone) return;
  node->resetLayout();
  node->getLayout().zeroedForDisplayNone = true;
  node->setLayoutDimension(0, Dimension::Width);
  node->setLayoutDimension(0, Dimension::Height);
  node->setHasNewLayout(true);

  node->cloneChildrenIfNeeded();
  for (const auto child : node->getChildren()) {
    zeroOutLayoutRecursively(child);
  }
}

void cleanupContentsNodesRecursively(
    yoga::Node* const node,
    bool didPerformLayout) {
  if (node->hasContentsChildren()) [[unlikely]] {
    node->cloneContentsChildrenIfNeeded();
    for (auto child : node->getChildren()) {
      if (child->style().display() == Display::Contents) {
        child->resetLayout();
        child->setLayoutDimension(0, Dimension::Width);
        child->setLayoutDimension(0, Dimension::Height);
        if (didPerformLayout) {
          child->setHasNewLayout(true);
        }
        child->setDirty(false);
        child->cloneChildrenIfNeeded();

        cleanupContentsNodesRecursively(child, didPerformLayout);
      }
    }
  }
}

float calculateAvailableInnerDimension(
    const yoga::Node* const node,
    const Direction direction,
    const Dimension dimension,
    const float availableDim,
    const float paddingAndBorder,
    const float ownerDim,
    const float ownerWidth) {
  float availableInnerDim = availableDim - paddingAndBorder;
  // Max dimension overrides predefined dimension value; Min dimension in turn
  // overrides both of the above
  if (yoga::isDefined(availableInnerDim)) {
    // We want to make sure our available height does not violate min and max
    // constraints
    const FloatOptional minDimensionOptional =
        node->resolvedMinDimension(
            direction, dimension, ownerDim, ownerWidth);
    const float minInnerDim = minDimensionOptional.isUndefined()
        ? 0.0f
        : minDimensionOptional.unwrap() - paddingAndBorder;

    const FloatOptional maxDimensionOptional =
        node->resolvedMaxDimension(
            direction, dimension, ownerDim, ownerWidth);

    const float maxInnerDim = maxDimensionOptional.isUndefined()
        ? FLT_MAX
        : maxDimensionOptional.unwrap() - paddingAndBorder;
    availableInnerDim = yoga::maxOrDefined(
        yoga::minOrDefined(availableInnerDim, maxInnerDim), minInnerDim);
  }

  return availableInnerDim;
}

static float columnItemWidth(
    const yoga::Node* node,
    yoga::Node* child,
    Direction direction,
    float width);

static float computeFlexBasisForChildren(
    yoga::Node* const node,
    const float availableInnerWidth,
    const float availableInnerHeight,
    const float ownerWidth,
    const float ownerHeight,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    Direction direction,
    FlexDirection mainAxis,
    bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  const bool useFlexBasisBatch = node->getChildCount() >= 128 && isColumn(mainAxis) &&
      node->style().flexWrap() == Wrap::NoWrap && node->style().overflow() == Overflow::Scroll &&
      widthSizingMode == SizingMode::StretchFit && yoga::isDefined(availableInnerWidth);
  const bool css = !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto);
  float totalOuterFlexBasis = 0.0f;
  YGNodeRef singleFlexChild = nullptr;
  auto children = node->getLayoutChildren();
  SizingMode sizingModeMainDim =
      isRow(mainAxis) ? widthSizingMode : heightSizingMode;
  // If there is only one child with flexGrow + flexShrink it means we can set
  // the computedFlexBasis to 0 instead of measuring and shrinking / flexing the
  // child to exactly match the remaining space
  // css: only a line that never wraps leaves its rest to one child, and a factor below 1 takes a part of it
  const auto takesRest = [&](float factor) {
    return css ? factor >= 1.0f : !yoga::inexactEquals(factor, 0.0f);
  };
  if (sizingModeMainDim == SizingMode::StretchFit &&
      (!css || node->style().flexWrap() == Wrap::NoWrap)) {
    for (auto child : children) {
      if (child->isNodeFlexible()) {
        if (singleFlexChild != nullptr || !takesRest(child->resolveFlexGrow()) ||
            !takesRest(child->resolveFlexShrink())) {
          // There is already a flexible child, or this flexible child doesn't
          // have flexGrow and flexShrink, abort
          singleFlexChild = nullptr;
          break;
        } else {
          singleFlexChild = child;
        }
      }
    }
  }

  const auto* const onlyShrinking = css && isRow(mainAxis)
      ? findOnlyShrinking(node, mainAxis, availableInnerWidth)
      : nullptr;
  const auto measure = [&](Node* child, LayoutData& marker, float& basis) {
    child->processDimensions();
    if (child->style().display() == Display::None) {
      // Only mutate display: none children during layout passes. Zeroing them
      // out during measure-only passes contributes nothing to the measurement,
      // but sets `hasNewLayout` on nodes the parent's layout pass may never
      // visit (e.g. when its layout is restored from cache, skipping
      // `cloneChildrenIfNeeded()`). Such a leaked flag survives the commit and
      // is copied into lazily-shared clones, later tripping the ownership
      // assertion in `YogaLayoutableShadowNode::layout`.
      if (performLayout) {
        zeroOutLayoutRecursively(child);
        child->setDirty(false);
      }
      return false;
    }
    if (performLayout) {
      // Set the initial position (relative to the owner).
      const Direction childDirection = child->resolveDirection(direction);
      child->setPosition(
          childDirection, availableInnerWidth, availableInnerHeight);
    }

    if (child->style().positionType() == PositionType::Absolute) return false;
    if (css && child->style().hasContentLimits()) {
      resolveContentWidthLimits(child, direction, availableInnerWidth, availableInnerWidth);
      if (isColumn(mainAxis)) {
        resolveContentHeightLimits(
            child, direction, columnItemWidth(node, child, direction, availableInnerWidth),
            availableInnerWidth);
      }
    }
    if (child == singleFlexChild) {
      child->setLayoutComputedFlexBasisGeneration(generationCount);
      child->setLayoutComputedFlexBasis(FloatOptional(0));
    } else {
      computeFlexBasisForChild(
          node,
          child,
          availableInnerWidth,
          widthSizingMode,
          availableInnerHeight,
          ownerWidth,
          ownerHeight,
          heightSizingMode,
          direction,
          marker,
          depth,
          generationCount,
          child == onlyShrinking);
    }
    basis = child->getLayout().computedFlexBasis.unwrap() +
        child->style().computeMarginForAxis(mainAxis, availableInnerWidth);
    return true;
  };

  if (flexBasisBatch && useFlexBasisBatch && !Event::hasSubscribers()) {
    std::vector<Node*> nodes(children.begin(), children.end());
    struct Result { LayoutData stats{}; float basis = 0; bool measured = false; };
    std::vector<Result> results(nodes.size());
    const auto epoch = contentEpoch;
    const auto pass = runningPass;
    auto* const heightRoot = naturalHeightRoot;
    const float rootIntrinsicHeight = layoutMarkerData.rootIntrinsicHeight;
    const auto work = [&](size_t index) {
      const auto previousEpoch = std::exchange(contentEpoch, epoch);
      const RunningPass running(pass);
      auto* const previousHeightRoot = std::exchange(naturalHeightRoot, heightRoot);
      auto& result = results[index];
      result.stats.rootIntrinsicHeight = rootIntrinsicHeight;
      result.measured = measure(nodes[index], result.stats, result.basis);
      contentEpoch = previousEpoch;
      naturalHeightRoot = previousHeightRoot;
    };
    if (flexBasisBatch(*node, nodes, &work, [](const void* data, size_t index) {
      (*static_cast<const decltype(work)*>(data))(index);
    })) {
      for (const auto& result : results) {
        const auto& stats = result.stats;
        if (result.measured) totalOuterFlexBasis += result.basis;
        layoutMarkerData.layouts += stats.layouts;
        layoutMarkerData.measures += stats.measures;
        layoutMarkerData.maxMeasureCache = std::max(layoutMarkerData.maxMeasureCache, stats.maxMeasureCache);
        layoutMarkerData.cachedLayouts += stats.cachedLayouts;
        layoutMarkerData.cachedMeasures += stats.cachedMeasures;
        layoutMarkerData.measureCallbacks += stats.measureCallbacks;
        for (size_t reason = 0; reason < stats.measureCallbackReasonsCount.size(); ++reason)
          layoutMarkerData.measureCallbackReasonsCount[reason] += stats.measureCallbackReasonsCount[reason];
      }
      return totalOuterFlexBasis;
    }
  }

  for (auto* child : children) {
    float basis;
    if (measure(child, layoutMarkerData, basis)) totalOuterFlexBasis += basis;
  }
  return totalOuterFlexBasis;
}

static float definiteFlexItemWidth(
    const yoga::Node* parent,
    yoga::Node* child,
    Direction direction,
    float width) {
  float used = child->getResolvedDimension(direction, Dimension::Width, width, width).unwrap();
  if (yoga::isUndefined(used)) {
    const auto preferred = child->getProcessedDimension(Dimension::Width);
    const float room = width - child->style().computeMarginForAxis(FlexDirection::Row, width);
    if (preferred.isSizedByContent()) {
      used = computeContentWidth(child, preferred, direction, room, width);
    } else if (yoga::isDefined(width) && isColumn(parent->style().flexDirection()) &&
               parent->style().flexWrap() == Wrap::NoWrap &&
               isStretched(parent, child, FlexDirection::Row, direction, width)) {
      used = room;
    }
  }
  return yoga::isDefined(used)
      ? boundAxis(child, FlexDirection::Row, direction, used, width, width)
      : YGUndefined;
}

static void calculateLayoutImpl(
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
    uint32_t generationCount,
    bool findsWidth = false);

static void setEdgesInContainer(yoga::Node* const node, const Direction direction, const float ownerWidth) {
  auto& layout = node->getLayout();
  const auto& style = node->style();
  const auto set = [&](const FlexDirection axis, const PhysicalEdge start, const PhysicalEdge end) {
    layout.setMargin(start, style.computeInlineStartMargin(axis, direction, ownerWidth));
    layout.setMargin(end, style.computeInlineEndMargin(axis, direction, ownerWidth));
    layout.setPadding(start, style.computeInlineStartPadding(axis, direction, ownerWidth));
    layout.setPadding(end, style.computeInlineEndPadding(axis, direction, ownerWidth));
  };
  if (direction == Direction::RTL) set(FlexDirection::RowReverse, PhysicalEdge::Right, PhysicalEdge::Left);
  else set(FlexDirection::Row, PhysicalEdge::Left, PhysicalEdge::Right);
  set(FlexDirection::Column, PhysicalEdge::Top, PhysicalEdge::Bottom);
  layout.edgesOwnerWidth = ownerWidth;
}

// a box that keeps the layout it has can be measured beside it, which leaves its children with the sizes and the edges
// they were measured at. gives them back the ones they stand at
static void keepLaidOutChildren(yoga::Node* const node) {
  if (node->isDirty() || node->hasMeasureFunc()) return;
  for (auto* const child : node->getLayoutChildren()) {
    auto& layout = child->getLayout();
    if (yoga::isUndefined(layout.dimension(Dimension::Width))) continue;
    layout.setMeasuredDimension(Dimension::Width, layout.dimension(Dimension::Width));
    layout.setMeasuredDimension(Dimension::Height, layout.dimension(Dimension::Height));
    if (mayBeSizedByContainer(child) && yoga::isDefined(layout.layoutOwnerWidth) &&
        !yoga::inexactEquals(layout.edgesOwnerWidth, layout.layoutOwnerWidth)) {
      setEdgesInContainer(child, layout.direction(), layout.layoutOwnerWidth);
    }
  }
}

// measures a box as if it had no limits. its cache holds sizes within them, so what is measured stays out of it
template <typename Measure>
static float withoutLimits(yoga::Node* const node, const Measure& measure) {
  auto& layout = node->getLayout();
  const bool ignoredLimits = std::exchange(layout.ignoresLimits, true);
  const float size = measure();
  layout.ignoresLimits = ignoredLimits;
  keepLaidOutChildren(node);
  return size;
}

// css flexbox §4.5: flex containers contribute their children's intrinsic
// size along the requested axis, and measured leaves answer at min-content.
static float measureMinContentMainSize(
    yoga::Node* const node,
    const FlexDirection requestedAxis,
    const Direction ownerDirection,
    const float ownerWidth,
    const float definiteCross) {
  const bool wantRow = isRow(requestedAxis);
  const auto direction = node->resolveDirection(ownerDirection);
  const float contentHeight = wantRow && yoga::isDefined(definiteCross)
      ? std::max(0.0f, definiteCross - node->style().computePaddingAndBorderForDimension(
                      direction, Dimension::Height, ownerWidth))
      : YGUndefined;
  const float contentWidth = !wantRow && yoga::isDefined(definiteCross)
      ? std::max(0.0f, definiteCross - node->style().computePaddingAndBorderForDimension(
                      direction, Dimension::Width, ownerWidth))
      : YGUndefined;
  const auto contained = node->containedSize(dimension(requestedAxis));
  if (contained.isDefined()) {
    return contained.unwrap() + node->style().computePaddingAndBorderForDimension(
        direction, dimension(requestedAxis), ownerWidth);
  }

  // 1. Static value wins for any node (leaf or container). Short-circuits
  // both the measure callback path AND any container recursion. The most
  // common use is `YGNodeSetMinContentWidth(node, 0)` declaring no
  // contribution per CSS-Images (Image) or CSS-Overflow (scroll
  // containers along their scroll axis).
  const FloatOptional staticMin =
      wantRow ? node->getMinContentWidth() : node->getMinContentHeight();
  if (staticMin.isDefined()) {
    return staticMin.unwrap();
  }

  if (node->hasMeasureFunc()) {
    const float width = wantRow ? 0.0f : contentWidth;
    // a box's min-content height is its content's height at the given width
    // (css sizing §5.1), so the height stays unbounded on the column axis
    const float height = wantRow ? contentHeight : YGUndefined;
    const auto widthMode = wantRow ? MeasureMode::AtMost : yoga::isDefined(contentWidth)
        ? MeasureMode::Exactly : MeasureMode::Undefined;
    const auto heightMode = wantRow && yoga::isDefined(contentHeight)
        ? MeasureMode::Exactly : MeasureMode::Undefined;
    const YGSize size = node->hasMinContentMeasureFunc()
        ? node->measureMinContent(width, widthMode, height, heightMode)
        : node->measure(width, widthMode, height, heightMode);
    const float paddingAndBorder =
        node->style().computeFlexStartPaddingAndBorder(
            requestedAxis, direction, ownerWidth) +
        node->style().computeFlexEndPaddingAndBorder(
            requestedAxis, direction, ownerWidth);
    return (wantRow ? size.width : size.height) + paddingAndBorder;
  }

  if (node->getChildCount() == 0) {
    return node->style().computePaddingAndBorderForDimension(
        direction, dimension(requestedAxis), ownerWidth);
  }

  const FlexDirection nodeMainAxis =
      resolveDirection(node->style().flexDirection(), direction);
  const bool alongMainAxis = isRow(nodeMainAxis) == wantRow;
  if (!wantRow && !alongMainAxis && yoga::isDefined(definiteCross)) {
    // a row's block-axis min-content size is its height at that width (css sizing §5.1),
    // which only flex layout knows: its items' widths come from flexing, not intrinsic sizes
    LayoutData layoutMarkerData = {};
    const float width =
        definiteCross + node->style().computeMarginForAxis(FlexDirection::Row, ownerWidth);
    const auto generation = gCurrentGenerationCount.load(std::memory_order_relaxed);
    if (node->style().hasMinDimension(Dimension::Height) ||
        node->style().hasMaxDimension(Dimension::Height)) {
      return withoutLimits(node, [&] {
        calculateLayoutImpl(
            node, width, YGUndefined, ownerDirection, SizingMode::StretchFit, SizingMode::MaxContent,
            ownerWidth, YGUndefined, false, LayoutPassReason::kMeasureChild, layoutMarkerData, 2,
            generation);
        return node->getLayout().measuredDimension(Dimension::Height);
      });
    }
    calculateLayoutInternal(
        node, width, YGUndefined, ownerDirection, SizingMode::StretchFit, SizingMode::MaxContent,
        ownerWidth, YGUndefined, false, LayoutPassReason::kMeasureChild, layoutMarkerData, 2,
        generation);
    return node->getLayout().measuredDimension(Dimension::Height);
  }
  const auto axis = alongMainAxis ? nodeMainAxis : resolveCrossDirection(nodeMainAxis, direction);
  // css flexbox §9.9.1: a row that wraps is no narrower than its widest item
  const bool addsUp = alongMainAxis && (!wantRow || node->style().flexWrap() == Wrap::NoWrap);
  float used = 0.0f;
  size_t inFlowCount = 0;

  for (auto* const child : node->getLayoutChildren()) {
    if (!isInFlow(child)) continue;
    ++inFlowCount;
    // intrinsic sizing reaches descendants before their flex layout does.
    child->processDimensions();
    if (!wantRow && child->style().hasContentLimits()) {
      resolveContentWidthLimits(child, direction, contentWidth, contentWidth);
    }
    // a percentage of a width that comes from the items is none of theirs (css sizing §5.2.1)
    const float childCross = wantRow
        ? definiteFlexItemHeight(node, child, direction, contentWidth, contentHeight)
        : columnItemWidth(node, child, direction, contentWidth);
    const auto contribute = [&] {
      return computeContentContribution(
          child, StyleSizeLength::ofMinContent(), axis, direction, contentWidth, childCross,
          addsUp ? node : nullptr);
    };
    const float contribution = child->style().computeMarginForAxis(axis, contentWidth) +
        (wantRow ? withRoomlessLimits(child, direction, contentWidth, contribute) : contribute());
    used = addsUp ? used + contribution : std::max(used, contribution);
  }

  if (alongMainAxis && node->style().flexWrap() == Wrap::NoWrap && inFlowCount > 1) {
    used += node->style().computeGapForAxis(axis, YGUndefined) *
        static_cast<float>(inFlowCount - 1);
  }

  return used + node->style().computeFlexStartPaddingAndBorder(
                   axis, direction, ownerWidth) +
      node->style().computeFlexEndPaddingAndBorder(
          axis, direction, ownerWidth);
}

// measures a box's content once for all that ask the same of it
template <typename Measure>
static float measureContentOnce(
    yoga::Node* const node,
    LayoutResults::ContentMeasurement& cached,
    const FlexDirection axis,
    const Direction ownerDirection,
    const float ownerWidth,
    const float definiteCross,
    const Measure& measure) {
  const auto generation =
      RunningPass::outermost(gCurrentGenerationCount.load(std::memory_order_relaxed));
  const auto matches = [](float a, float b) {
    return a == b || (yoga::isUndefined(a) && yoga::isUndefined(b));
  };
  if (cached.epoch == contentEpoch &&
      (cached.generation == 0 || cached.generation == generation) &&
      cached.direction == ownerDirection && cached.axis == axis &&
      (matches(cached.ownerWidth, ownerWidth) || !node->style().hasRelativePadding()) &&
      matches(cached.definiteCross, definiteCross)) {
    return cached.size;
  }
  const float size = measure();
  cached = {
      contentEpoch, node->isDirty() ? generation : 0, ownerDirection, axis, ownerWidth,
      definiteCross, size};
  return size;
}

static float computeMinContentMainSize(
    yoga::Node* node,
    FlexDirection requestedAxis,
    Direction ownerDirection,
    float ownerWidth,
    float definiteCross) {
  auto& cached = node->getLayout().contentMeasurements[to_underlying(dimension(requestedAxis))];
  return measureContentOnce(
      node, cached, requestedAxis, ownerDirection, ownerWidth, definiteCross, [&] {
        return measureMinContentMainSize(
            node, requestedAxis, ownerDirection, ownerWidth, definiteCross);
      });
}

// whether the width of a container decides what its items make of theirs
static bool hasItemOfItsWidth(const yoga::Node* const node) {
  const bool inRow = isRow(node->style().flexDirection());
  const auto children = node->getLayoutChildren();
  return std::any_of(children.begin(), children.end(), [&](const yoga::Node* child) {
    const auto& style = child->style();
    return isInFlow(child) &&
        ((inRow && style.flexBasis().isRelative()) ||
         style.dimension(Dimension::Width).isRelative() ||
         (style.mayBeSizedByContainer() &&
          (style.hasRelativeLimits(Dimension::Width) || style.hasRelativePadding() || style.hasRelativeMargin())) ||
         style.minDimension(Dimension::Width).isFitContent() ||
         style.maxDimension(Dimension::Width).isFitContent());
  });
}

// whether a box is a column as wide as its widest item, whatever the heights are
static bool isAsWideAsItsWidestItem(const yoga::Node* const node) {
  if (node->hasMeasureFunc() || node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto) ||
      isRow(node->style().flexDirection()) || node->style().flexWrap() != Wrap::NoWrap) {
    return false;
  }
  const auto children = node->getLayoutChildren();
  return std::none_of(children.begin(), children.end(), [](const yoga::Node* child) {
    const auto& style = child->style();
    return isInFlow(child) &&
        (style.aspectRatio().isDefined() || style.hasMaxDimension(Dimension::Height) ||
         style.dimension(Dimension::Height).resolve(YGUndefined).isDefined());
  });
}

static float measureWidestItem(yoga::Node* const node, const Direction direction) {
  float widest = 0;
  for (auto* const child : node->getLayoutChildren()) {
    if (!isInFlow(child)) continue;
    child->processDimensions();
    const float width = withRoomlessLimits(child, direction, YGUndefined, [&] {
      return computeContentContribution(
          child, StyleSizeLength::ofMaxContent(), FlexDirection::Row, direction, YGUndefined, YGUndefined);
    });
    widest = std::max(
        widest, width + child->style().computeMarginForAxis(FlexDirection::Row, YGUndefined));
  }
  return widest;
}

// the width of a box's content alone, which none of its own limits holds
static float computeMaxContentWidth(
    yoga::Node* const node,
    const Direction ownerDirection,
    const float ownerWidth,
    const float givenHeight) {
  const auto direction = node->resolveDirection(ownerDirection);
  const auto* const external = node->externalLayout();
  const bool followsHeight = yoga::isDefined(givenHeight) &&
      !(external && external->isOneWidthAtAnyHeight && external->isOneWidthAtAnyHeight(node));
  const float definiteHeight = followsHeight ? givenHeight : YGUndefined;
  const auto measureContent = [&]() -> FloatOptional {
    const auto contained = node->containedSize(Dimension::Width);
    if (contained.isDefined()) return contained;
    if (external && external->maxContentWidth) {
      const float insets = paddingAndBorderForAxis(node, FlexDirection::Column, direction, ownerWidth);
      return FloatOptional{external->maxContentWidth(
          node, yoga::isUndefined(definiteHeight) ? YGUndefined : std::max(0.0f, definiteHeight - insets))};
    }
    return yoga::isUndefined(definiteHeight) && isAsWideAsItsWidestItem(node)
        ? FloatOptional{measureWidestItem(node, direction)}
        : FloatOptional{};
  };
  const auto measure = [&] {
    const auto content = measureContent();
    if (content.isDefined()) {
      return content.unwrap() + paddingAndBorderForAxis(node, FlexDirection::Row, direction, ownerWidth);
    }
    LayoutData layoutMarkerData = {};
    calculateLayoutImpl(
        node,
        YGUndefined,
        definiteHeight + node->style().computeMarginForAxis(FlexDirection::Column, ownerWidth),
        ownerDirection,
        SizingMode::MaxContent,
        yoga::isUndefined(definiteHeight) ? SizingMode::MaxContent : SizingMode::StretchFit,
        ownerWidth,
        YGUndefined,
        false,
        LayoutPassReason::kMeasureChild,
        layoutMarkerData,
        2,
        gCurrentGenerationCount.load(std::memory_order_relaxed),
        true);
    return node->getLayout().measuredDimension(Dimension::Width);
  };
  return measureContentOnce(
      node, node->getLayout().contentMeasurements.back(), FlexDirection::Row, ownerDirection,
      ownerWidth, definiteHeight, [&] { return withoutLimits(node, measure); });
}

float computeContentWidth(
    yoga::Node* const node,
    const Style::SizeLength& width,
    const Direction ownerDirection,
    const float room,
    const float ownerWidth,
    const float definiteHeight) {
  const auto least = [&] {
    return computeMinContentMainSize(
        node, FlexDirection::Row, ownerDirection, ownerWidth, definiteHeight);
  };
  if (width.isMinContent()) return least();
  const float whole = computeMaxContentWidth(node, ownerDirection, ownerWidth, definiteHeight);
  if (width.isMaxContent() || yoga::isUndefined(room) || whole <= room) return whole;
  return std::max(room, least());
}

float measureContentWidth(
    yoga::Node* const node,
    const Style::SizeLength& width,
    const float ownerWidth,
    const float definiteHeight) {
  const uint32_t generation = gCurrentGenerationCount.fetch_add(1, std::memory_order_relaxed) + 1;
  const RunningPass running({RunningPass::outermost(generation), node, yoga::isDefined(definiteHeight)});
  return computeContentWidth(node, width, Direction::LTR, YGUndefined, ownerWidth, definiteHeight);
}

// a least width of what fits is the least the content takes while there is no room yet
static Style::SizeLength roomlessMin(const Style::SizeLength& min) {
  return min.isFitContent() ? StyleSizeLength::ofMinContent() : min;
}

static float computeContentContribution(
    yoga::Node* const node,
    const Style::SizeLength& content,
    const FlexDirection axis,
    const Direction ownerDirection,
    const float ownerWidth,
    const float definiteCross,
    const yoga::Node* const flexParent) {
  const Dimension axisDimension = dimension(axis);
  const auto& style = node->style();
  const auto least = [&] {
    return FloatOptional{computeMinContentMainSize(
        node, axis, ownerDirection, ownerWidth, definiteCross)};
  };
  const auto whole = [&] {
    return isRow(axis)
        ? FloatOptional{computeMaxContentWidth(node, ownerDirection, ownerWidth, definiteCross)}
        : least();
  };
  // what fits into a room yet to be found is all of the content or the least of it, as it is asked for
  const auto contentSize = [&](const Style::SizeLength& size) {
    return size.isMaxContent() || (content.isMaxContent() && !size.isMinContent()) ? whole() : least();
  };
  const auto limit = [&](FloatOptional length, const Style::SizeLength& authored) {
    return authored.isSizedByContent() ? contentSize(authored) : length;
  };
  // a definite size is what the box asks for, whatever its content;
  // percentages stay cyclic here, so act as auto
  const auto authored = node->getProcessedDimension(axisDimension);
  const auto preferred = limit(
      node->getResolvedDimension(ownerDirection, axisDimension, YGUndefined, ownerWidth), authored);
  const auto min = limit(
      style.resolvedMinDimension(ownerDirection, axisDimension, YGUndefined, ownerWidth),
      roomlessMin(style.minDimension(axisDimension)));
  const auto max = limit(
      style.resolvedMaxDimension(ownerDirection, axisDimension, YGUndefined, ownerWidth),
      style.maxDimension(axisDimension));
  const auto basis = flexParent
      ? node->resolveFlexBasis(ownerDirection, axis, YGUndefined, ownerWidth)
      : FloatOptional{};
  const FloatOptional transferred =
      preferred.isUndefined() && (authored.isAuto() || authored.isUndefined()) &&
          style.aspectRatio().isDefined() && yoga::isDefined(definiteCross) &&
          style.aspectRatio().unwrap() > 0.0f
      ? FloatOptional{sizeFromAspectRatio(
            node, axis, ownerDirection, definiteCross, ownerWidth, YGUndefined)}
      : FloatOptional{};
  FloatOptional used = preferred.isDefined() ? preferred
      : transferred.isDefined() ? transferred
      : contentSize(content);
  if (basis.isDefined()) {
    // css flexbox §9.9.1: beside others in a row, only an item that shrinks falls below its base size, and only
    // one that grows exceeds it. in a column that takes its height from them, each keeps to that size
    if (!isRow(axis) || (node->resolveFlexGrow() == 0 && used > basis)) used = basis;
    if (node->resolveFlexShrink() == 0 && used < basis) used = basis;
    if (min.isUndefined()) {
      used = yoga::maxOrDefined(used, computeAutoMinMainSize(
          flexParent, node, axis, ownerDirection, YGUndefined, ownerWidth, YGUndefined, YGUndefined));
    }
  }
  if (max.isDefined() && used > max) used = max;
  if (min.isDefined() && used < min) used = min;
  return yoga::maxOrDefined(
      used.unwrap(), paddingAndBorderForAxis(node, axis, ownerDirection, ownerWidth));
}

static void forgetCachedResults(LayoutResults& layout) {
  layout.nextCachedMeasurementsIndex = 0;
  layout.cachedLayout.availableWidth = -1;
  layout.cachedLayout.availableHeight = -1;
  layout.cachedLayout.widthSizingMode = SizingMode::MaxContent;
  layout.cachedLayout.heightSizingMode = SizingMode::MaxContent;
  layout.cachedLayout.computedWidth = -1;
  layout.cachedLayout.computedHeight = -1;
}

static void keepContentLimits(
    yoga::Node* const child,
    const LayoutResults::ContentLimits& limits) {
  auto& layout = child->getLayout();
  if (layout.contentLimits == limits) return;
  layout.contentLimits = limits;
  forgetCachedResults(layout);
}

// what a box's content makes of the limits on its width, in the room there is, or without any
static LayoutResults::ContentLimits contentWidthLimits(
    yoga::Node* const child,
    const Direction direction,
    const float room,
    const float ownerWidth) {
  const auto& style = child->style();
  auto limits = child->getLayout().contentLimits;
  const auto min = style.minDimension(Dimension::Width);
  const auto resolve = [&](const Style::SizeLength& limit) {
    return limit.isSizedByContent()
        ? FloatOptional{computeContentWidth(child, limit, direction, room, ownerWidth)}
        : FloatOptional{};
  };
  limits.min[to_underlying(Dimension::Width)] = resolve(yoga::isUndefined(room) ? roomlessMin(min) : min);
  limits.max[to_underlying(Dimension::Width)] = resolve(style.maxDimension(Dimension::Width));
  return limits;
}

void resolveContentWidthLimits(
    yoga::Node* const child,
    const Direction direction,
    const float ownerWidth,
    const float room) {
  if (!child->style().hasContentLimits()) return;
  const float margin = child->style().computeMarginForAxis(FlexDirection::Row, ownerWidth);
  keepContentLimits(child, contentWidthLimits(child, direction, room - margin, ownerWidth));
}

void resolveContentHeightLimits(
    yoga::Node* const child,
    const Direction direction,
    const float width,
    const float ownerWidth) {
  const auto& style = child->style();
  const bool holdsMin = style.minDimension(Dimension::Height).isSizedByContent();
  const bool holdsMax = style.maxDimension(Dimension::Height).isSizedByContent();
  const auto height = holdsMin || holdsMax
      ? FloatOptional{computeMinContentMainSize(
            child, FlexDirection::Column, direction, ownerWidth, width)}
      : FloatOptional{};
  auto limits = child->getLayout().contentLimits;
  limits.min[to_underlying(Dimension::Height)] = holdsMin ? height : FloatOptional{};
  limits.max[to_underlying(Dimension::Height)] = holdsMax ? height : FloatOptional{};
  keepContentLimits(child, limits);
}

static float columnItemWidth(
    const yoga::Node* const node,
    yoga::Node* const child,
    const Direction direction,
    const float width) {
  const float used = definiteFlexItemWidth(node, child, direction, width);
  if (yoga::isDefined(used) || yoga::isUndefined(width)) return used;
  const float room = width - child->style().computeMarginForAxis(FlexDirection::Row, width);
  return boundAxis(
      child,
      FlexDirection::Row,
      direction,
      computeContentWidth(child, StyleSizeLength::ofFitContent(), direction, room, width),
      width,
      width);
}

// Computes the CSS Flexbox §4.5 automatic minimum main-axis size for
// `child`. Returns Undefined when no auto-min applies (feature off, explicit
// `min-{w,h}` already set, or `display:none`); 0 when the item's own
// computed overflow is scrollable in the main axis; or a concrete
// floor otherwise.
//
// Floor = min(content-size, specified-size) capped by max-size, with the
// transferred (aspect-ratio × cross-size) suggestion replacing the
// specified-size leg when the item has an aspect ratio but no specified
// main size. See https://www.w3.org/TR/css-flexbox-1/#min-size-auto.
static FloatOptional computeAutoMinMainSize(
    const yoga::Node* parent,
    yoga::Node* const child,
    const FlexDirection mainAxis,
    const Direction direction,
    const float definiteMainSize,
    const float ownerWidth,
    const float ownerHeight,
    const float flexContentHeight) {
  if (child->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto)) {
    return FloatOptional{};
  }
  if (child->style().display() == Display::None) {
    return FloatOptional{};
  }
  // Explicit `min-{w,h}` (including `0`) wins over auto. This is the
  // CSS-spec opt-out (§4.5).
  if (child->style().minDimension(dimension(mainAxis)).isDefined()) {
    return FloatOptional{};
  }
  const bool scrolls = scrollAxisPolicy ? scrollAxisPolicy(*child, mainAxis)
                                        : child->style().overflow() != Overflow::Visible;
  if (scrolls) {
    return FloatOptional{0.0f};
  }

  const Dimension mainDim = dimension(mainAxis);
  const Dimension crossDim =
      isRow(mainAxis) ? Dimension::Height : Dimension::Width;
  const bool isMainAxisRow = isRow(mainAxis);

  // Specified size suggestion: the resolved main-axis style dimension.
  const FloatOptional specifiedMain = child->getResolvedDimension(
      direction, mainDim, definiteMainSize, ownerWidth);

  // Transferred size suggestion: cross × aspect-ratio, if both are definite.
  FloatOptional transferredMain;
  const FloatOptional aspectRatio = child->style().aspectRatio();
  if (aspectRatio.isDefined()) {
    const float crossOwner = isMainAxisRow ? ownerHeight : ownerWidth;
    const FloatOptional crossResolved = child->getResolvedDimension(
        direction, crossDim, crossOwner, ownerWidth);
    if (crossResolved.isDefined()) {
      transferredMain = FloatOptional{
          sizeFromAspectRatio(
              child, mainAxis, direction, crossResolved.unwrap(), ownerWidth, ownerHeight)};
    }
  }

  // Content size suggestion: probe via min-content recursion.
  const float definiteCross = (child->hasMeasureFunc() || child->getChildCount())
      ? (isMainAxisRow
            ? definiteFlexItemHeight(parent, child, direction, ownerWidth, flexContentHeight)
            : definiteFlexItemWidth(parent, child, direction, ownerWidth))
      : YGUndefined;
  // the least height of a box is its content's height (css sizing §5.1), which is the base size of an item
  // that states none. the one item that takes all the space there is has 0 for it, unmeasured
  const bool hasContentHeight = !isMainAxisRow && yoga::isUndefined(definiteCross) &&
      specifiedMain.isUndefined() && child->processFlexBasis().isAuto();
  const FloatOptional contentMain = hasContentHeight && child->getLayout().computedFlexBasis > FloatOptional{0.0f}
      ? child->getLayout().computedFlexBasis
      : FloatOptional{computeMinContentMainSize(
            child, mainAxis, direction, ownerWidth,
            isMainAxisRow ? definiteCross : columnItemWidth(parent, child, direction, ownerWidth))};

  // Combine per §4.5: floor = min(content, specified) when specified is
  // definite; otherwise floor = min(content, transferred) when transferred
  // applies (item has aspect-ratio + definite cross + no specified main);
  // else floor = content.
  FloatOptional floor = contentMain;
  if (specifiedMain.isDefined()) {
    if (floor.isUndefined() || specifiedMain < floor) {
      floor = specifiedMain;
    }
  } else if (transferredMain.isDefined()) {
    if (floor.isUndefined() || transferredMain < floor) {
      floor = transferredMain;
    }
  }

  // §4.5: cap by the max main size.
  const FloatOptional maxMain = child->resolvedMaxDimension(
      direction, mainDim, definiteMainSize, ownerWidth);
  if (maxMain.isDefined() && floor > maxMain) {
    floor = maxMain;
  }

  if (floor.isUndefined() || floor.unwrap() < 0.0f) {
    floor = FloatOptional{0.0f};
  }
  return floor;
}

// boundAxis with an additional lower bound from `child`'s cached
// `computedAutoMinMainSize`, applied on the main axis only. Used inside
// the flex-shrink distribution to honor CSS §4.5 auto-min while preserving
// the existing min/max/padding-and-border clamping.
static float boundAxisWithAutoMin(
    const yoga::Node* const child,
    const FlexDirection axis,
    const Direction direction,
    const float value,
    const float axisSize,
    const float widthSize) {
  float bounded = boundAxis(child, axis, direction, value, axisSize, widthSize);
  const FloatOptional autoMin = child->getLayout().computedAutoMinMainSize;
  if (autoMin.isDefined() && bounded < autoMin.unwrap()) {
    bounded = autoMin.unwrap();
  }
  return bounded;
}

// It distributes the free space to the flexible items and ensures that the size
// of the flex items abide the min and max constraints. At the end of this
// function the child nodes would have proper size. Prior using this function
// please ensure that distributeFreeSpaceFirstPass is called.
static void reduceLayoutStats(LayoutData& total, const LayoutData& stats) {
  total.layouts += stats.layouts;
  total.measures += stats.measures;
  total.maxMeasureCache = std::max(total.maxMeasureCache, stats.maxMeasureCache);
  total.cachedLayouts += stats.cachedLayouts;
  total.cachedMeasures += stats.cachedMeasures;
  total.measureCallbacks += stats.measureCallbacks;
  for (size_t reason = 0; reason < stats.measureCallbackReasonsCount.size(); ++reason)
    total.measureCallbackReasonsCount[reason] += stats.measureCallbackReasonsCount[reason];
}

template <typename Work>
static bool layoutIndependentChildren(const Node& parent, const std::vector<Node*>& children,
                                      LayoutData& marker, const Work& compute) {
  if (!flexTailBatch || children.size() < 128 || Event::hasSubscribers()) return false;
  std::vector<LayoutData> stats(children.size());
  const auto epoch = contentEpoch;
  const auto pass = runningPass;
  auto* const heightRoot = naturalHeightRoot;
  const auto work = [&](size_t index) {
    const auto previousEpoch = std::exchange(contentEpoch, epoch);
    const RunningPass running(pass);
    auto* const previousHeightRoot = std::exchange(naturalHeightRoot, heightRoot);
    stats[index].rootIntrinsicHeight = marker.rootIntrinsicHeight;
    compute(index, stats[index]);
    contentEpoch = previousEpoch;
    naturalHeightRoot = previousHeightRoot;
  };
  if (!flexTailBatch(parent, children, &work, [](const void* data, size_t index) {
        (*static_cast<const decltype(work)*>(data))(index);
      })) return false;
  for (const auto& entry : stats) reduceLayoutStats(marker, entry);
  return true;
}

static float distributeFreeSpaceSecondPass(
    FlexLine& flexLine,
    yoga::Node* const node,
    const FlexDirection mainAxis,
    const FlexDirection crossAxis,
    const Direction direction,
    const float ownerWidth,
    const float mainAxisOwnerSize,
    const float availableInnerMainDim,
    const float availableInnerCrossDim,
    const float availableInnerWidth,
    const float availableInnerHeight,
    const bool mainAxisOverflows,
    const SizingMode sizingModeCrossDim,
    const bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount,
    const float* cssTargets) {
  float deltaFreeSpace = 0;
  const bool isMainAxisRow = isRow(mainAxis);
  const bool isNodeFlexWrap = node->style().flexWrap() != Wrap::NoWrap;

  const auto compute = [&](size_t index, LayoutData& stats) {
    auto* currentLineChild = flexLine.itemsInFlow[index];
    const float childFlexBasis = hypotheticalMainSize(
        currentLineChild, direction, mainAxis, mainAxisOwnerSize, ownerWidth);
    float updatedMainSize = childFlexBasis;

    const FloatOptional autoMin = currentLineChild->getLayout().computedAutoMinMainSize;
    if (cssTargets) {
      updatedMainSize = cssTargets[index];
    } else if (yoga::isDefined(flexLine.layout.remainingFreeSpace) &&
        flexLine.layout.remainingFreeSpace < 0) {
      const float flexShrinkScaledFactor = -currentLineChild->resolveFlexShrink() * childFlexBasis;
      // Is this child able to shrink?
      if (flexShrinkScaledFactor != 0 &&
          (autoMin.isUndefined() || autoMin.unwrap() <= childFlexBasis)) {
        float childSize = YGUndefined;

        // Use a relative epsilon guard instead of exact equality: after the
        // first pass removes all constrained items,
        // totalFlexShrinkScaledFactors may be near-zero rather than exactly 0
        // due to floating-point cancellation.  Dividing by a near-zero value
        // produces a gigantic childSize that overwhelms the min/max clamp.
        const float shrinkFactorMagnitude =
            std::abs(flexLine.layout.totalFlexShrinkScaledFactors);
        if (yoga::isDefined(flexLine.layout.totalFlexShrinkScaledFactors) &&
            shrinkFactorMagnitude < 1e-6f) {
          childSize = childFlexBasis + flexShrinkScaledFactor;
        } else {
          childSize = childFlexBasis +
              (flexLine.layout.remainingFreeSpace /
               flexLine.layout.totalFlexShrinkScaledFactors) *
                  flexShrinkScaledFactor;
        }

        updatedMainSize = boundAxis(
            currentLineChild,
            mainAxis,
            direction,
            childSize,
            availableInnerMainDim,
            availableInnerWidth);
      }
    } else if (
        yoga::isDefined(flexLine.layout.remainingFreeSpace) &&
        flexLine.layout.remainingFreeSpace > 0) {
      const float flexGrowFactor = currentLineChild->resolveFlexGrow();

      // Is this child able to grow?
      if (!std::isnan(flexGrowFactor) && flexGrowFactor != 0) {
        updatedMainSize = boundAxis(
            currentLineChild,
            mainAxis,
            direction,
            childFlexBasis +
                flexLine.layout.remainingFreeSpace /
                    flexLine.layout.totalFlexGrowFactors * flexGrowFactor,
            availableInnerMainDim,
            availableInnerWidth);
      }
    }

    if (autoMin.isDefined()) updatedMainSize = std::max(updatedMainSize, autoMin.unwrap());

    const bool css = cssTargets != nullptr;
    if (css && isMainAxisRow && currentLineChild->style().hasContentLimits(Dimension::Height)) {
      resolveContentHeightLimits(
          currentLineChild, direction, updatedMainSize, availableInnerWidth);
    }

    const float marginMain = currentLineChild->style().computeMarginForAxis(
        mainAxis, availableInnerWidth);
    const float marginCross = currentLineChild->style().computeMarginForAxis(
        crossAxis, availableInnerWidth);

    float childCrossSize = YGUndefined;
    float childMainSize = updatedMainSize + marginMain;
    SizingMode childCrossSizingMode;
    SizingMode childMainSizingMode = SizingMode::StretchFit;

    const auto& childStyle = currentLineChild->style();
    const bool hasDefiniteCross = currentLineChild->hasDefiniteLength(
        dimension(crossAxis), availableInnerCrossDim);
    const auto crossSize = currentLineChild->getProcessedDimension(dimension(crossAxis));
    const bool requiresStretchLayout = isStretched(
        node, currentLineChild, crossAxis, direction, availableInnerCrossDim);
    const bool stretchesCross = requiresStretchLayout && !std::isnan(availableInnerCrossDim) &&
        !crossSize.isSizedByContent() && sizingModeCrossDim == SizingMode::StretchFit &&
        !(isNodeFlexWrap && mainAxisOverflows);
    if (childStyle.aspectRatio().isDefined() &&
        (!css || (!hasDefiniteCross && !(stretchesCross && !isNodeFlexWrap)))) {
      childCrossSize = sizeFromAspectRatio(
          currentLineChild, crossAxis, direction, childMainSize - marginMain,
          availableInnerWidth, availableInnerHeight);
      childCrossSizingMode = SizingMode::StretchFit;

      childCrossSize += marginCross;
    } else if (stretchesCross) {
      childCrossSize = availableInnerCrossDim;
      childCrossSizingMode = SizingMode::StretchFit;
    } else if (crossSize.isMinContent()) {
      childCrossSize = computeMinContentMainSize(currentLineChild, crossAxis, direction,
          availableInnerWidth, childMainSize - marginMain) + marginCross;
      childCrossSizingMode = SizingMode::StretchFit;
    } else if (!hasDefiniteCross) {
      childCrossSize = crossSize.isMaxContent() ? YGUndefined : availableInnerCrossDim;
      childCrossSizingMode = yoga::isUndefined(childCrossSize)
          ? SizingMode::MaxContent
          : SizingMode::FitContent;
    } else {
      childCrossSize = currentLineChild
                           ->getResolvedDimension(
                               direction,
                               dimension(crossAxis),
                               availableInnerCrossDim,
                               availableInnerWidth)
                           .unwrap() +
          marginCross;
      const bool isLoosePercentageMeasurement =
          currentLineChild->getProcessedDimension(dimension(crossAxis))
              .isRelative() &&
          sizingModeCrossDim != SizingMode::StretchFit;
      if (css && isLoosePercentageMeasurement && yoga::isDefined(availableInnerCrossDim)) {
        // css: the percentage is cyclic while the container sizes to fit, so the item
        // gives its content, held to the space there is like any fit-content item
        childCrossSize = availableInnerCrossDim;
        childCrossSizingMode = SizingMode::FitContent;
      } else {
        childCrossSizingMode =
            yoga::isUndefined(childCrossSize) || isLoosePercentageMeasurement
            ? SizingMode::MaxContent
            : SizingMode::StretchFit;
      }
    }

    constrainMaxSizeForMode(
        currentLineChild,
        direction,
        mainAxis,
        availableInnerMainDim,
        availableInnerWidth,
        &childMainSizingMode,
        &childMainSize);
    constrainMaxSizeForMode(
        currentLineChild,
        direction,
        crossAxis,
        availableInnerCrossDim,
        availableInnerWidth,
        &childCrossSizingMode,
        &childCrossSize);

    const float childWidth = isMainAxisRow ? childMainSize : childCrossSize;
    const float childHeight = !isMainAxisRow ? childMainSize : childCrossSize;

    const SizingMode childWidthSizingMode =
        isMainAxisRow ? childMainSizingMode : childCrossSizingMode;
    const SizingMode childHeightSizingMode =
        !isMainAxisRow ? childMainSizingMode : childCrossSizingMode;

    const bool isLayoutPass = performLayout && !requiresStretchLayout;
    // Recursively call the layout algorithm for this child with the updated
    // main size.
    calculateLayoutInternal(
        currentLineChild,
        childWidth,
        childHeight,
        node->getLayout().direction(),
        childWidthSizingMode,
        childHeightSizingMode,
        availableInnerWidth,
        availableInnerHeight,
        isLayoutPass,
        isLayoutPass ? LayoutPassReason::kFlexLayout
                     : LayoutPassReason::kFlexMeasure,
        stats,
        depth,
        generationCount);
    return updatedMainSize - childFlexBasis;
  };
  const auto& children = flexLine.itemsInFlow;
  const auto updateOverflow = [&](size_t index) {
    node->setLayoutHadOverflow(node->getLayout().hadOverflow() ||
        children[index]->getLayout().hadOverflow());
  };
  if (flexTailBatch && children.size() >= 128) {
    std::vector<float> freeSpace(children.size());
    const auto measure = [&](size_t index, LayoutData& stats) {
      freeSpace[index] = compute(index, stats);
    };
    if (layoutIndependentChildren(*node, children, layoutMarkerData, measure)) {
      for (size_t index = 0; index < children.size(); ++index) {
        deltaFreeSpace += freeSpace[index];
        updateOverflow(index);
      }
      return deltaFreeSpace;
    }
  }
  for (size_t index = 0; index < children.size(); ++index) {
    deltaFreeSpace += compute(index, layoutMarkerData);
    updateOverflow(index);
  }
  return deltaFreeSpace;
}

// It distributes the free space to the flexible items.For those flexible items
// whose min and max constraints are triggered, those flex item's clamped size
// is removed from the remaingfreespace.
static void distributeFreeSpaceFirstPass(
    FlexLine& flexLine,
    const Direction direction,
    const FlexDirection mainAxis,
    const float ownerWidth,
    const float mainAxisOwnerSize,
    const float availableInnerMainDim,
    const float availableInnerWidth) {
  float flexShrinkScaledFactor = 0;
  float flexGrowFactor = 0;
  float baseMainSize = 0;
  float boundMainSize = 0;
  float deltaFreeSpace = 0;

  for (auto currentLineChild : flexLine.itemsInFlow) {
    float childFlexBasis = boundAxisWithinMinAndMax(
                               currentLineChild,
                               direction,
                               mainAxis,
                               currentLineChild->getLayout().computedFlexBasis,
                               mainAxisOwnerSize,
                               ownerWidth)
                               .unwrap();

    if (flexLine.layout.remainingFreeSpace < 0) {
      const FloatOptional autoMin =
          currentLineChild->getLayout().computedAutoMinMainSize;
      if (autoMin.isDefined() && autoMin.unwrap() > childFlexBasis) {
        continue;
      }
      flexShrinkScaledFactor =
          -currentLineChild->resolveFlexShrink() * childFlexBasis;

      // Is this child able to shrink?
      if (yoga::isDefined(flexShrinkScaledFactor) &&
          flexShrinkScaledFactor != 0) {
        baseMainSize = childFlexBasis +
            flexLine.layout.remainingFreeSpace /
                flexLine.layout.totalFlexShrinkScaledFactors *
                flexShrinkScaledFactor;
        boundMainSize = boundAxisWithAutoMin(
            currentLineChild,
            mainAxis,
            direction,
            baseMainSize,
            availableInnerMainDim,
            availableInnerWidth);
        if (yoga::isDefined(baseMainSize) && yoga::isDefined(boundMainSize) &&
            baseMainSize != boundMainSize) {
          // By excluding this item's size and flex factor from remaining, this
          // item's min/max constraints should also trigger in the second pass
          // resulting in the item's size calculation being identical in the
          // first and second passes.
          deltaFreeSpace += boundMainSize - childFlexBasis;
          flexLine.layout.totalFlexShrinkScaledFactors -=
              (-currentLineChild->resolveFlexShrink() *
               currentLineChild->getLayout().computedFlexBasis.unwrap());
        }
      }
    } else if (
        yoga::isDefined(flexLine.layout.remainingFreeSpace) &&
        flexLine.layout.remainingFreeSpace > 0) {
      flexGrowFactor = currentLineChild->resolveFlexGrow();

      // Is this child able to grow?
      if (yoga::isDefined(flexGrowFactor) && flexGrowFactor != 0) {
        baseMainSize = childFlexBasis +
            flexLine.layout.remainingFreeSpace /
                flexLine.layout.totalFlexGrowFactors * flexGrowFactor;
        boundMainSize = boundAxisWithAutoMin(
            currentLineChild,
            mainAxis,
            direction,
            baseMainSize,
            availableInnerMainDim,
            availableInnerWidth);

        if (yoga::isDefined(baseMainSize) && yoga::isDefined(boundMainSize) &&
            baseMainSize != boundMainSize) {
          // By excluding this item's size and flex factor from remaining, this
          // item's min/max constraints should also trigger in the second pass
          // resulting in the item's size calculation being identical in the
          // first and second passes.
          deltaFreeSpace += boundMainSize - childFlexBasis;
          flexLine.layout.totalFlexGrowFactors -= flexGrowFactor;
        }
      }
    }
  }
  flexLine.layout.remainingFreeSpace -= deltaFreeSpace;
}

// whether a limit held back an item's base size, measured from its content
static bool isHeldBaseSize(
    yoga::Node* const child,
    const float base,
    const Direction direction,
    const FlexDirection axis,
    const float innerMainSize,
    const float innerWidth,
    const bool grow) {
  const Dimension axisDimension = dimension(axis);
  if (!(grow ? child->style().hasMinDimension(axisDimension)
             : child->style().hasMaxDimension(axisDimension)) ||
      !child->processFlexBasis().isAuto()) {
    return false;
  }
  const FloatOptional limit = grow
      ? child->resolvedMinDimension(direction, axisDimension, innerMainSize, innerWidth)
      : child->resolvedMaxDimension(direction, axisDimension, innerMainSize, innerWidth);
  // a margin that is no whole number leaves a base size a hair off the limit
  return (yoga::inexactEquals(base, limit.unwrap()) || (grow ? base < limit.unwrap() : base > limit.unwrap())) &&
      !child->hasDefiniteLength(axisDimension, innerMainSize) &&
      !child->getProcessedDimension(axisDimension).isMinContent();
}

// css flexbox §9.2: the whole size of an item's content, which is its base size and decides its share of the line
static float unheldBaseSize(
    const yoga::Node* const node,
    yoga::Node* const child,
    const Direction direction,
    const FlexDirection axis,
    const float innerMainSize,
    const float innerWidth) {
  const auto preferred = child->getProcessedDimension(dimension(axis));
  if (isRow(axis) && preferred.isFitContent()) {
    const float room = innerMainSize - child->style().computeMarginForAxis(axis, innerWidth);
    return computeContentWidth(child, preferred, direction, room, innerWidth);
  }
  return isRow(axis)
      ? computeMaxContentWidth(child, direction, innerWidth)
      : computeMinContentMainSize(
            child, axis, direction, innerWidth, columnItemWidth(node, child, direction, innerWidth));
}

static void resolveCssFlexTargets(
    const yoga::Node* const node,
    const FlexLine& line,
    Direction direction,
    FlexDirection axis,
    float ownerWidth,
    float axisOwnerSize,
    float innerMainSize,
    float innerWidth,
    float* targets) {
  struct Item {
    float base;
    float factor;
    float scaledFactor;
    float violation;
    bool frozen;
  };
  std::array<Item, 16> local;
  std::vector<Item> overflow;
  const size_t count = line.itemsInFlow.size();
  if (count > local.size()) overflow.resize(count);
  Item* items = overflow.empty() ? local.data() : overflow.data();
  const auto bound = [&](const Node* child, float value) {
    return boundAxisWithAutoMin(child, axis, direction, value, axisOwnerSize, ownerWidth);
  };
  float hypotheticalFree = line.layout.remainingFreeSpace;
  float remaining = hypotheticalFree;
  const bool hasRoom = hypotheticalFree > 0;
  const auto factorOf = [&](const Node* child) {
    return hasRoom ? child->resolveFlexGrow() : child->resolveFlexShrink();
  };
  const auto flexes = [&](const Node* child) { return factorOf(child) > 0; };
  // an item that takes all the line has over or lacks gets the same size from any base size
  std::optional<bool> flexesAlone;
  const auto takesAll = [&](const Node* child) {
    if (!flexesAlone) {
      flexesAlone = std::count_if(line.itemsInFlow.begin(), line.itemsInFlow.end(), flexes) == 1;
    }
    return *flexesAlone && factorOf(child) >= 1;
  };
  for (size_t i = 0; i < count; ++i) {
    auto* child = line.itemsInFlow[i];
    float base = child->getLayout().computedFlexBasis.unwrap();
    if (isHeldBaseSize(child, base, direction, axis, axisOwnerSize, ownerWidth, hasRoom) &&
        flexes(child) && !takesAll(child)) {
      base = unheldBaseSize(node, child, direction, axis, innerMainSize, innerWidth);
    }
    const float used = hypotheticalMainSize(child, direction, axis, axisOwnerSize, ownerWidth);
    targets[i] = bound(child, base);
    hypotheticalFree += used - targets[i];
    remaining += used - base;
    items[i].base = base;
  }
  const bool grow = hypotheticalFree > 0;
  size_t unfrozen = count;
  bool unfrozenKeepTheirBases = true;
  for (size_t i = 0; i < count; ++i) {
    const auto* child = line.itemsInFlow[i];
    auto& item = items[i];
    item.factor = grow ? child->resolveFlexGrow() : child->resolveFlexShrink();
    item.frozen = item.factor == 0 || (grow ? item.base > targets[i] : item.base < targets[i]);
    if (item.frozen) {
      remaining -= targets[i] - item.base;
      --unfrozen;
    } else {
      unfrozenKeepTheirBases = unfrozenKeepTheirBases && item.base == targets[i];
    }
  }
  if (remaining == 0 && unfrozenKeepTheirBases) return;
  double factors = 0, scaledFactors = 0;
  for (size_t i = 0; i < count; ++i) {
    auto& item = items[i];
    if (item.frozen) continue;
    item.scaledFactor = grow ? item.factor : item.factor * std::max(0.0f,
        item.base - paddingAndBorderForAxis(line.itemsInFlow[i], axis, direction, innerWidth));
    factors += item.factor;
    scaledFactors += item.scaledFactor;
  }
  const float initialFree = remaining;
  while (unfrozen) {
    double free = remaining;
    if (factors < 1 && std::abs(initialFree * factors) < std::abs(free))
      free = initialFree * factors;
    const double unit = scaledFactors > 0 ? free / scaledFactors : 0;
    double totalViolation = 0;
    for (size_t i = 0; i < count; ++i) {
      auto& item = items[i];
      if (item.frozen) continue;
      const float requested = item.base + unit * item.scaledFactor;
      targets[i] = bound(line.itemsInFlow[i], requested);
      item.violation = targets[i] - requested;
      totalViolation += item.violation;
    }
    if (totalViolation == 0) break;
    factors = scaledFactors = 0;
    for (size_t i = 0; i < count; ++i) {
      auto& item = items[i];
      if (item.frozen) continue;
      if (item.violation * totalViolation > 0) {
        item.frozen = true;
        remaining -= targets[i] - item.base;
        --unfrozen;
      } else {
        factors += item.factor;
        scaledFactors += item.scaledFactor;
      }
    }
  }
}

// css flexbox §4.5: finds each item's automatic minimum, before a line is broken or a size taken by it. gives
// whether the items of a container that wraps need more than the room there is
static bool resolveAutoMinMainSizes(
    yoga::Node* const node,
    const FlexDirection mainAxis,
    const Direction direction,
    const float availableInnerMainDim,
    const float availableInnerWidth,
    const float availableInnerHeight,
    const SizingMode sizingModeMainDim,
    const SizingMode sizingModeCrossDim,
    const bool fitsContent,
    const bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth) {
  // a constrained but indefinite flex container cannot resolve percentages.
  const float definiteMainSize = sizingModeMainDim == SizingMode::StretchFit
      ? availableInnerMainDim : YGUndefined;
  const float intrinsicHeight =
      definiteCrossHeight(availableInnerHeight, sizingModeCrossDim, layoutMarkerData, depth);
  // a line as long as its content never shrinks and a measured one may not be flexed, and an auto basis is the
  // item's content or specified size, which the automatic minimum never exceeds
  const bool shrinks = !fitsContent && sizingModeMainDim != SizingMode::MaxContent &&
      (performLayout || sizingModeCrossDim != SizingMode::StretchFit);
  const auto resolve = [&](yoga::Node* child) {
    child->getLayout().computedAutoMinMainSize = shrinks || !child->processFlexBasis().isAuto()
        ? computeAutoMinMainSize(
              node, child, mainAxis, direction, definiteMainSize, availableInnerWidth,
              availableInnerHeight, intrinsicHeight)
        : FloatOptional{};
  };
  const auto children = node->getLayoutChildren();
  bool resolved = false;
  if (flexTailBatch && node->getChildCount() >= 128) {
    std::vector<yoga::Node*> inFlow;
    for (auto* child : children) if (isInFlow(child)) inFlow.push_back(child);
    resolved = layoutIndependentChildren(*node, inFlow, layoutMarkerData,
        [&](size_t index, LayoutData&) { resolve(inFlow[index]); });
  }
  if (!resolved) {
    for (auto* child : children) if (isInFlow(child)) resolve(child);
  }
  if (node->style().flexWrap() == Wrap::NoWrap) return false;
  const float gap = node->style().computeGapForAxis(mainAxis, availableInnerMainDim);
  float needed = -gap;
  for (auto* child : children) {
    if (!isInFlow(child)) continue;
    needed += gap + child->style().computeMarginForAxis(mainAxis, availableInnerWidth) +
        hypotheticalMainSize(child, direction, mainAxis, availableInnerMainDim, availableInnerWidth);
  }
  return needed > availableInnerMainDim;
}

// Legacy Yoga distributes free space in two passes. CSS uses iterative freezing.
//
// The first pass finds the items whose min/max constraints trigger, freezes
// them at those sizes, and excludes those sizes from the remaining space.
//
// The second pass sets the size of each flexible item. It distributes the
// remaining space amongst the items whose min/max constraints didn't trigger in
// the first pass. For the other items, it sets their sizes by forcing their
// min/max constraints to trigger again.
//
// This two pass approach for resolving min/max constraints deviates from the
// spec. The spec
// (https://www.w3.org/TR/CSS-flexbox-1/#resolve-flexible-lengths) describes a
// process that needs to be repeated a variable number of times. The algorithm
// implemented here won't handle all cases but it was simpler to implement and
// it mitigates performance concerns because we know exactly how many passes
// it'll do.
//
// At the end of this function the child nodes would have the proper size
// assigned to them.
//
static void resolveFlexibleLength(
    yoga::Node* const node,
    FlexLine& flexLine,
    const FlexDirection mainAxis,
    const FlexDirection crossAxis,
    const Direction direction,
    const float ownerWidth,
    const float mainAxisOwnerSize,
    const float availableInnerMainDim,
    const float availableInnerCrossDim,
    const float availableInnerWidth,
    const float availableInnerHeight,
    const bool mainAxisOverflows,
    const SizingMode sizingModeMainDim,
    const SizingMode sizingModeCrossDim,
    const bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  const float originalFreeSpace = flexLine.layout.remainingFreeSpace;
  std::array<float, 16> localTargets;
  std::vector<float> largeTargets;
  float* targets = nullptr;

  // The items' automatic minimums are found by now, and undefined where the
  // feature is off or an explicit `min-{w,h}` already pins the floor, in which
  // case `boundAxisWithAutoMin` reduces to `boundAxis`.
  const float definiteMainSize = sizingModeMainDim == SizingMode::StretchFit
      ? availableInnerMainDim : YGUndefined;
  if (!node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto)) {
    if (flexLine.itemsInFlow.size() > localTargets.size())
      largeTargets.resize(flexLine.itemsInFlow.size());
    targets = largeTargets.empty() ? localTargets.data() : largeTargets.data();
    resolveCssFlexTargets(node, flexLine, direction, mainAxis, availableInnerWidth, definiteMainSize,
                          availableInnerMainDim, availableInnerWidth, targets);
  } else {
    for (auto currentLineChild : flexLine.itemsInFlow) {
      currentLineChild->getLayout().computedAutoMinMainSize = FloatOptional{};
    }
    distributeFreeSpaceFirstPass(
      flexLine,
      direction,
      mainAxis,
      ownerWidth,
      mainAxisOwnerSize,
      availableInnerMainDim,
      availableInnerWidth);
  }

  // Second pass: resolve the sizes of the flexible items
  const float distributedFreeSpace = distributeFreeSpaceSecondPass(
      flexLine,
      node,
      mainAxis,
      crossAxis,
      direction,
      targets ? availableInnerWidth : ownerWidth,
      targets ? definiteMainSize : mainAxisOwnerSize,
      availableInnerMainDim,
      availableInnerCrossDim,
      availableInnerWidth,
      availableInnerHeight,
      mainAxisOverflows,
      sizingModeCrossDim,
      performLayout,
      layoutMarkerData,
      depth,
      generationCount,
      targets);

  flexLine.layout.remainingFreeSpace = originalFreeSpace - distributedFreeSpace;
}

static float flexItemBaseline(const yoga::Node* child, FlexDirection crossAxis) {
  if (isColumn(crossAxis)) return calculateBaseline(child);
  return crossAxis == FlexDirection::RowReverse
      ? child->getLayout().measuredDimension(Dimension::Width)
      : 0.0f;
}

static bool participatesInBaseline(
    const yoga::Node* node,
    const yoga::Node* child,
    FlexDirection crossAxis,
    Direction direction) {
  return resolveChildAlignment(node, child) == Align::Baseline &&
      !child->style().flexStartMarginIsAuto(crossAxis, direction) &&
      !child->style().flexEndMarginIsAuto(crossAxis, direction);
}

static void justifyMainAxis(
    yoga::Node* const node,
    FlexLine& flexLine,
    const FlexDirection mainAxis,
    const FlexDirection crossAxis,
    const Direction direction,
    const SizingMode sizingModeMainDim,
    const bool canSkipFlex,
    const float mainAxisOwnerSize,
    const float ownerWidth,
    const float availableInnerMainDim,
    const float availableInnerCrossDim,
    const float availableInnerWidth,
    const bool performLayout,
    const bool isNodeBaselineLayout) {
  const float leadingPaddingAndBorderMain =
      node->style().computeFlexStartPaddingAndBorder(
          mainAxis, direction, ownerWidth);
  const float trailingPaddingAndBorderMain =
      node->style().computeFlexEndPaddingAndBorder(
          mainAxis, direction, ownerWidth);

  const float gap =
      node->style().computeGapForAxis(mainAxis, availableInnerMainDim);
  // If we are using "at most" rules in the main axis, make sure that
  // remainingFreeSpace is 0 when min main dimension is not given
  if (sizingModeMainDim == SizingMode::FitContent &&
      flexLine.layout.remainingFreeSpace > 0) {
    const FloatOptional minMainDim = node->resolvedMinDimension(
        direction, dimension(mainAxis), mainAxisOwnerSize, ownerWidth);
    if (minMainDim.isDefined()) {
      // This condition makes sure that if the size of main dimension(after
      // considering child nodes main dim, leading and trailing padding etc)
      // falls below min dimension, then the remainingFreeSpace is reassigned
      // considering the min dimension

      // `minAvailableMainDim` denotes minimum available space in which child
      // can be laid out, it will exclude space consumed by padding and border.
      const float minAvailableMainDim = minMainDim.unwrap() -
          leadingPaddingAndBorderMain - trailingPaddingAndBorderMain;
      const float occupiedSpaceByChildNodes =
          availableInnerMainDim - flexLine.layout.remainingFreeSpace;
      flexLine.layout.remainingFreeSpace = yoga::maxOrDefined(
          0.0f, minAvailableMainDim - occupiedSpaceByChildNodes);
    } else {
      flexLine.layout.remainingFreeSpace = 0;
    }
  }

  // In order to position the elements in the main axis, we have two controls.
  // The space between the beginning and the first element and the space between
  // each two elements.
  float leadingMainDim = 0;
  float betweenMainDim = gap;
  const Justify justifyContent = flexLine.layout.remainingFreeSpace >= 0
      ? node->style().justifyContent()
      : fallbackAlignment(node->style().justifyContent());

  if (flexLine.numberOfAutoMargins == 0) {
    switch (justifyContent) {
      case Justify::Start:
      case Justify::End:
      case Justify::Auto:
        // No-Op
        break;
      case Justify::Stretch:
        // No-Op
        break;
      case Justify::Center:
        leadingMainDim = flexLine.layout.remainingFreeSpace / 2;
        break;
      case Justify::FlexEnd:
        leadingMainDim = flexLine.layout.remainingFreeSpace;
        break;
      case Justify::SpaceBetween:
        if (flexLine.itemsInFlow.size() > 1) {
          betweenMainDim += flexLine.layout.remainingFreeSpace /
              static_cast<float>(flexLine.itemsInFlow.size() - 1);
        }
        break;
      case Justify::SpaceEvenly:
        // Space is distributed evenly across all elements
        leadingMainDim = flexLine.layout.remainingFreeSpace /
            static_cast<float>(flexLine.itemsInFlow.size() + 1);
        betweenMainDim += leadingMainDim;
        break;
      case Justify::SpaceAround:
        // Space on the edges is half of the space between elements
        leadingMainDim = 0.5f * flexLine.layout.remainingFreeSpace /
            static_cast<float>(flexLine.itemsInFlow.size());
        betweenMainDim += leadingMainDim * 2;
        break;
      case Justify::FlexStart:
        break;
    }
  }

  flexLine.layout.mainDim = leadingPaddingAndBorderMain + leadingMainDim;
  flexLine.layout.crossDim = 0;

  float maxAscentForCurrentLine = 0;
  float maxDescentForCurrentLine = 0;
  const bool css = !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto);
  const float itemMainOwner = css
      ? (sizingModeMainDim == SizingMode::StretchFit ? availableInnerMainDim : YGUndefined)
      : mainAxisOwnerSize;
  const float itemWidthOwner = css ? availableInnerWidth : ownerWidth;
  for (auto child : flexLine.itemsInFlow) {
    const LayoutResults& childLayout = child->getLayout();
    if (child->style().flexStartMarginIsAuto(mainAxis, direction) &&
        flexLine.layout.remainingFreeSpace > 0.0f) {
      flexLine.layout.mainDim += flexLine.layout.remainingFreeSpace /
          static_cast<float>(flexLine.numberOfAutoMargins);
    }

    if (performLayout) {
      child->setLayoutPosition(
          childLayout.position(flexStartEdge(mainAxis)) +
              flexLine.layout.mainDim,
          flexStartEdge(mainAxis));
    }

    if (child != flexLine.itemsInFlow.back()) {
      flexLine.layout.mainDim += betweenMainDim;
    }

    if (child->style().flexEndMarginIsAuto(mainAxis, direction) &&
        flexLine.layout.remainingFreeSpace > 0.0f) {
      flexLine.layout.mainDim += flexLine.layout.remainingFreeSpace /
          static_cast<float>(flexLine.numberOfAutoMargins);
    }
    if (canSkipFlex) {
      // If we skipped the flex step, then we can't rely on the measuredDims
      // because they weren't computed. This means we can't call
      // dimensionWithMargin.
      flexLine.layout.mainDim +=
          child->style().computeMarginForAxis(mainAxis, availableInnerWidth) +
          hypotheticalMainSize(
              child, direction, mainAxis, itemMainOwner, itemWidthOwner);
      flexLine.layout.crossDim = availableInnerCrossDim;
    } else {
      // The main dimension is the sum of all the elements dimension plus
      // the spacing.
      flexLine.layout.mainDim +=
          child->dimensionWithMargin(mainAxis, availableInnerWidth);

      if (isNodeBaselineLayout &&
          (!css || participatesInBaseline(node, child, crossAxis, direction))) {
        // If the child is baseline aligned then the cross dimension is
        // calculated by adding maxAscent and maxDescent from the baseline.
        const float ascent = flexItemBaseline(child, crossAxis) +
            child->style().computeFlexStartMargin(
                crossAxis, direction, availableInnerWidth);
        const float descent =
            child->dimensionWithMargin(crossAxis, availableInnerWidth) - ascent;

        maxAscentForCurrentLine =
            yoga::maxOrDefined(maxAscentForCurrentLine, ascent);
        maxDescentForCurrentLine =
            yoga::maxOrDefined(maxDescentForCurrentLine, descent);
      } else {
        // The cross dimension is the max of the elements dimension since
        // there can only be one element in that cross dimension in the case
        // when the items are not baseline aligned
        flexLine.layout.crossDim = yoga::maxOrDefined(
            flexLine.layout.crossDim,
            child->dimensionWithMargin(crossAxis, availableInnerWidth));
      }
    }
  }
  flexLine.layout.mainDim += trailingPaddingAndBorderMain;

  if (isNodeBaselineLayout) {
    const float baselineSize = maxAscentForCurrentLine + maxDescentForCurrentLine;
    flexLine.layout.crossDim = css ? std::max(flexLine.layout.crossDim, baselineSize) : baselineSize;
  }
}

//
// This is the main routine that implements a subset of the flexbox layout
// algorithm described in the W3C CSS documentation:
// https://www.w3.org/TR/CSS3-flexbox/.
//
// Limitations of this algorithm, compared to the full standard:
//  * Display property is always assumed to be 'flex' except for Text nodes,
//    which are assumed to be 'inline-flex'.
//  * The 'zIndex' property (or any form of z ordering) is not supported. Nodes
//    are stacked in document order.
//  * The 'order' property is not supported. The order of flex items is always
//    defined by document order.
//  * The 'visibility' property is always assumed to be 'visible'. Values of
//    'collapse' and 'hidden' are not supported.
//  * There is no support for forced breaks.
//  * It does not support vertical inline directions (top-to-bottom or
//    bottom-to-top text).
//
// Deviations from standard:
//  * Section 4.5 of the spec indicates that all flex items have a default
//    minimum main size. For text blocks, for example, this is the width of the
//    widest word. Calculating the minimum width is expensive, so we forego it
//    and assume a default minimum main size of 0.
//  * Min/Max sizes in the main axis are not honored when resolving flexible
//    lengths.
//  * The spec indicates that the default value for 'flexDirection' is 'row',
//    but the algorithm below assumes a default of 'column'.
//
// Input parameters:
//    - node: current node to be sized and laid out
//    - availableWidth & availableHeight: available size to be used for sizing
//      the node or YGUndefined if the size is not available; interpretation
//      depends on layout flags
//    - ownerDirection: the inline (text) direction within the owner
//      (left-to-right or right-to-left)
//    - widthSizingMode: indicates the sizing rules for the width (see below
//      for explanation)
//    - heightSizingMode: indicates the sizing rules for the height (see below
//      for explanation)
//    - performLayout: specifies whether the caller is interested in just the
//      dimensions of the node or it requires the entire node and its subtree to
//      be laid out (with final positions)
//
// Details:
//    This routine is called recursively to lay out subtrees of flexbox
//    elements. It uses the information in node.style, which is treated as a
//    read-only input. It is responsible for setting the layout.direction and
//    layout.measuredDimensions fields for the input node as well as the
//    layout.position and layout.lineIndex fields for its child nodes. The
//    layout.measuredDimensions field includes any border or padding for the
//    node but does not include margins.
//
//    When calling calculateLayoutImpl and calculateLayoutInternal, if the
//    caller passes an available size of undefined then it must also pass a
//    measure mode of SizingMode::MaxContent in that dimension.
//
static void calculateLayoutImpl(
    yoga::Node* const node,
    float availableWidth,
    float availableHeight,
    const Direction ownerDirection,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const bool performLayout,
    const LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount,
    const bool findsWidth) {
  yoga::assertFatalWithNode(
      node,
      yoga::isUndefined(availableWidth)
          ? widthSizingMode == SizingMode::MaxContent
          : true,
      "availableWidth is indefinite so widthSizingMode must be "
      "SizingMode::MaxContent");
  yoga::assertFatalWithNode(
      node,
      yoga::isUndefined(availableHeight)
          ? heightSizingMode == SizingMode::MaxContent
          : true,
      "availableHeight is indefinite so heightSizingMode must be "
      "SizingMode::MaxContent");

  (performLayout ? layoutMarkerData.layouts : layoutMarkerData.measures) += 1;
  node->getLayout().setHeightSizingMode(heightSizingMode);

  // Set the resolved resolution in the node's layout.
  const Direction direction = node->resolveDirection(ownerDirection);
  node->setLayoutDirection(direction);
  const bool fixFlexBasisFitContent =
      node->getConfig()->isExperimentalFeatureEnabled(
          ExperimentalFeature::FixFlexBasisFitContent);
  if (fixFlexBasisFitContent && performLayout) {
    node->setLayoutHadOverflow(false);
  }

  const FlexDirection flexRowDirection =
      resolveDirection(FlexDirection::Row, direction);
  const FlexDirection flexColumnDirection =
      resolveDirection(FlexDirection::Column, direction);

  const auto startEdge =
      direction == Direction::LTR ? PhysicalEdge::Left : PhysicalEdge::Right;
  const auto endEdge =
      direction == Direction::LTR ? PhysicalEdge::Right : PhysicalEdge::Left;

  const float marginRowLeading = node->style().computeInlineStartMargin(
      flexRowDirection, direction, ownerWidth);
  node->setLayoutMargin(marginRowLeading, startEdge);
  const float marginRowTrailing = node->style().computeInlineEndMargin(
      flexRowDirection, direction, ownerWidth);
  node->setLayoutMargin(marginRowTrailing, endEdge);
  const float marginColumnLeading = node->style().computeInlineStartMargin(
      flexColumnDirection, direction, ownerWidth);
  node->setLayoutMargin(marginColumnLeading, PhysicalEdge::Top);
  const float marginColumnTrailing = node->style().computeInlineEndMargin(
      flexColumnDirection, direction, ownerWidth);
  node->setLayoutMargin(marginColumnTrailing, PhysicalEdge::Bottom);

  const float marginAxisRow = marginRowLeading + marginRowTrailing;
  const float marginAxisColumn = marginColumnLeading + marginColumnTrailing;

  node->setLayoutBorder(
      node->style().computeInlineStartBorder(flexRowDirection, direction),
      startEdge);
  node->setLayoutBorder(
      node->style().computeInlineEndBorder(flexRowDirection, direction),
      endEdge);
  node->setLayoutBorder(
      node->style().computeInlineStartBorder(flexColumnDirection, direction),
      PhysicalEdge::Top);
  node->setLayoutBorder(
      node->style().computeInlineEndBorder(flexColumnDirection, direction),
      PhysicalEdge::Bottom);

  node->setLayoutPadding(
      node->style().computeInlineStartPadding(
          flexRowDirection, direction, ownerWidth),
      startEdge);
  node->setLayoutPadding(
      node->style().computeInlineEndPadding(
          flexRowDirection, direction, ownerWidth),
      endEdge);
  node->setLayoutPadding(
      node->style().computeInlineStartPadding(
          flexColumnDirection, direction, ownerWidth),
      PhysicalEdge::Top);
  node->setLayoutPadding(
      node->style().computeInlineEndPadding(
          flexColumnDirection, direction, ownerWidth),
      PhysicalEdge::Bottom);

  node->getLayout().edgesOwnerWidth = ownerWidth;

  const auto contain = [&](Dimension dimension, FlexDirection axis, float ownerSize,
                           float margin, float& available, SizingMode& mode) {
    const auto size = node->containedSize(dimension);
    if (size.isUndefined() || mode == SizingMode::StretchFit) return;
    const float borderBox = size.unwrap() +
        node->style().computePaddingAndBorderForDimension(direction, dimension, ownerWidth);
    available = margin + boundAxis(node, axis, direction, borderBox, ownerSize, ownerWidth);
    mode = SizingMode::StretchFit;
  };
  contain(Dimension::Width, flexRowDirection, ownerWidth, marginAxisRow, availableWidth, widthSizingMode);
  contain(Dimension::Height, flexColumnDirection, ownerHeight, marginAxisColumn, availableHeight, heightSizingMode);

  if (node->hasMeasureFunc()) {
    measureNodeWithMeasureFunc(
        node,
        direction,
        availableWidth - marginAxisRow,
        availableHeight - marginAxisColumn,
        widthSizingMode,
        heightSizingMode,
        ownerWidth,
        ownerHeight,
        layoutMarkerData,
        reason);

    // Clean and update all display: contents nodes with a direct path to the
    // current node as they will not be traversed
    cleanupContentsNodesRecursively(node, performLayout);
    return;
  }

  const auto childCount = node->getLayoutChildCount();
  if (childCount == 0) {
    measureNodeWithoutChildren(
        node,
        direction,
        availableWidth - marginAxisRow,
        availableHeight - marginAxisColumn,
        widthSizingMode,
        heightSizingMode,
        ownerWidth,
        ownerHeight);

    // Clean and update all display: contents nodes with a direct path to the
    // current node as they will not be traversed
    cleanupContentsNodesRecursively(node, performLayout);
    return;
  }

  // If we're not being asked to perform a full layout we can skip the algorithm
  // if we already know the size
  if (!performLayout &&
      measureNodeWithFixedSize(
          node,
          direction,
          availableWidth - marginAxisRow,
          availableHeight - marginAxisColumn,
          widthSizingMode,
          heightSizingMode,
          ownerWidth,
          ownerHeight)) {
    // Clean and update all display: contents nodes with a direct path to the
    // current node as they will not be traversed
    cleanupContentsNodesRecursively(node, /* didPerformLayout */ false);
    return;
  }

  // css sizing §5.2.1: a percentage of a width that comes from the content acts as auto while that width is
  // found, and is a part of it once it is
  if (widthSizingMode != SizingMode::StretchFit && !findsWidth &&
      !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto) && hasItemOfItsWidth(node)) {
    const float width = boundAxis(
        node, FlexDirection::Row, direction,
        computeContentWidth(
            node, StyleSizeLength::ofFitContent(), ownerDirection,
            availableWidth - marginAxisRow, ownerWidth),
        ownerWidth, ownerWidth);
    calculateLayoutImpl(
        node, width + marginAxisRow, availableHeight, ownerDirection, SizingMode::StretchFit,
        heightSizingMode, ownerWidth, ownerHeight, performLayout, reason, layoutMarkerData, depth,
        generationCount);
    return;
  }

  // At this point we know we're going to perform work. Ensure that each child
  // has a mutable copy.
  node->cloneChildrenIfNeeded();
  if (!fixFlexBasisFitContent || !performLayout) {
    node->setLayoutHadOverflow(false);
  }
  // Clean and update all display: contents nodes with a direct path to the
  // current node as they will not be traversed
  cleanupContentsNodesRecursively(node, performLayout);

  // STEP 1: CALCULATE VALUES FOR REMAINDER OF ALGORITHM
  const FlexDirection mainAxis =
      resolveDirection(node->style().flexDirection(), direction);
  const FlexDirection crossAxis = resolveCrossDirection(mainAxis, direction);
  const bool isMainAxisRow = isRow(mainAxis);
  const bool isNodeFlexWrap = node->style().flexWrap() != Wrap::NoWrap;

  const float mainAxisOwnerSize = isMainAxisRow ? ownerWidth : ownerHeight;
  const float crossAxisOwnerSize = isMainAxisRow ? ownerHeight : ownerWidth;

  const float paddingAndBorderAxisMain =
      paddingAndBorderForAxis(node, mainAxis, direction, ownerWidth);
  const float paddingAndBorderAxisCross =
      paddingAndBorderForAxis(node, crossAxis, direction, ownerWidth);
  const float leadingPaddingAndBorderCross =
      node->style().computeFlexStartPaddingAndBorder(
          crossAxis, direction, ownerWidth);

  SizingMode sizingModeMainDim =
      isMainAxisRow ? widthSizingMode : heightSizingMode;
  SizingMode sizingModeCrossDim =
      isMainAxisRow ? heightSizingMode : widthSizingMode;

  const float paddingAndBorderAxisRow =
      isMainAxisRow ? paddingAndBorderAxisMain : paddingAndBorderAxisCross;
  const float paddingAndBorderAxisColumn =
      isMainAxisRow ? paddingAndBorderAxisCross : paddingAndBorderAxisMain;

  // STEP 2: DETERMINE AVAILABLE SIZE IN MAIN AND CROSS DIRECTIONS

  float availableInnerWidth = calculateAvailableInnerDimension(
      node,
      direction,
      Dimension::Width,
      availableWidth - marginAxisRow,
      paddingAndBorderAxisRow,
      ownerWidth,
      ownerWidth);
  float availableInnerHeight = calculateAvailableInnerDimension(
      node,
      direction,
      Dimension::Height,
      availableHeight - marginAxisColumn,
      paddingAndBorderAxisColumn,
      ownerHeight,
      ownerWidth);

  float availableInnerMainDim =
      isMainAxisRow ? availableInnerWidth : availableInnerHeight;
  const float availableInnerCrossDim =
      isMainAxisRow ? availableInnerHeight : availableInnerWidth;

  // STEP 3: DETERMINE FLEX BASIS FOR EACH ITEM

  // Computed basis + margins + gap
  float totalMainDim = 0;
  totalMainDim += computeFlexBasisForChildren(
      node,
      availableInnerWidth,
      availableInnerHeight,
      availableInnerWidth,
      availableInnerHeight,
      widthSizingMode,
      heightSizingMode,
      direction,
      mainAxis,
      performLayout,
      layoutMarkerData,
      depth,
      generationCount);

  if (childCount > 1) {
    totalMainDim +=
        node->style().computeGapForAxis(mainAxis, availableInnerMainDim) *
        static_cast<float>(childCount - 1);
  }

  bool mainAxisOverflows =
      (sizingModeMainDim != SizingMode::MaxContent) &&
      totalMainDim > availableInnerMainDim;

  const bool css = !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto);
  bool fitsContent = false;
  if (css && isMainAxisRow && sizingModeMainDim != SizingMode::StretchFit) {
    // css sizing §4.1: a row takes the width of its content, and fit-content no more than the room but no less
    // than the least its content takes. a scroller keeps to the room and scrolls the rest
    const auto [content, fitsItems] = measureRowContentWidth(
        node, mainAxis, availableInnerWidth, availableInnerHeight, heightSizingMode, direction,
        layoutMarkerData, depth, generationCount);
    float width = content + paddingAndBorderAxisRow;
    const float room = availableWidth - marginAxisRow;
    if (width > room) {
      const float least = node->style().overflow() == Overflow::Scroll
          ? 0.0f
          : computeMinContentMainSize(
                node, FlexDirection::Row, ownerDirection, ownerWidth, YGUndefined);
      if (least > room) {
        calculateLayoutImpl(
            node, least + marginAxisRow, availableHeight, ownerDirection,
            SizingMode::StretchFit, heightSizingMode, ownerWidth, ownerHeight,
            performLayout, reason, layoutMarkerData, depth, generationCount);
        return;
      }
      width = room;
    }
    width = boundAxis(node, mainAxis, direction, width, ownerWidth, ownerWidth);
    if (findsWidth) {
      node->setLayoutMeasuredDimension(width, Dimension::Width);
      return;
    }
    availableWidth = width + marginAxisRow;
    const bool takesContentWidth = width == content + paddingAndBorderAxisRow;
    fitsContent = takesContentWidth && fitsItems;
    availableInnerWidth = availableInnerMainDim =
        takesContentWidth ? content : width - paddingAndBorderAxisRow;
    sizingModeMainDim = SizingMode::StretchFit;
  } else if (isNodeFlexWrap && mainAxisOverflows &&
             sizingModeMainDim == SizingMode::FitContent) {
    sizingModeMainDim = SizingMode::StretchFit;
  }
  if (css) {
    mainAxisOverflows = resolveAutoMinMainSizes(
        node, mainAxis, direction, availableInnerMainDim, availableInnerWidth,
        availableInnerHeight, sizingModeMainDim, sizingModeCrossDim, fitsContent,
        performLayout, layoutMarkerData, depth);
  }
  // css: an item's percentages are parts of its own definite inner size
  const float itemMainOwnerSize = css
      ? (sizingModeMainDim == SizingMode::StretchFit ? availableInnerMainDim : YGUndefined)
      : mainAxisOwnerSize;
  const float itemOwnerWidth = css ? availableInnerWidth : ownerWidth;

  // STEP 4: COLLECT FLEX ITEMS INTO FLEX LINES

  const auto flexChildren = node->getFlexLayoutChildren();
  // Iterator representing the beginning of the current line
  auto startOfLineIterator = flexChildren.begin();

  // Number of lines.
  size_t lineCount = 0;

  // Accumulated cross dimensions of all lines so far.
  float totalLineCrossDim = 0;

  const float crossAxisGap =
      node->style().computeGapForAxis(crossAxis, availableInnerCrossDim);

  // Max main dimension of all the lines.
  float maxLineMainDim = 0;
  const bool isNodeBaselineLayout = isBaselineLayout(node);
  for (; startOfLineIterator != flexChildren.end(); lineCount++) {
    auto flexLine = calculateFlexLine(
        node,
        ownerDirection,
        itemOwnerWidth,
        itemMainOwnerSize,
        availableInnerWidth,
        availableInnerMainDim,
        startOfLineIterator,
        lineCount);

    // If we don't need to measure the cross axis, we can skip the entire flex
    // step.
    const bool canSkipFlex =
        !performLayout && sizingModeCrossDim == SizingMode::StretchFit;

    // STEP 5: RESOLVING FLEXIBLE LENGTHS ON MAIN AXIS
    // Calculate the remaining available space that needs to be allocated. If
    // the main dimension size isn't known, it is computed based on the line
    // length, so there's no more space left to distribute.

    bool sizeBasedOnContent = false;
    // If we don't measure with exact main dimension we want to ensure we don't
    // violate min and max
    if (sizingModeMainDim != SizingMode::StretchFit) {
      const float minInnerWidth =
          node
              ->resolvedMinDimension(
                  direction, Dimension::Width, ownerWidth, ownerWidth)
              .unwrap() -
          paddingAndBorderAxisRow;
      const float maxInnerWidth =
          node
              ->resolvedMaxDimension(
                  direction, Dimension::Width, ownerWidth, ownerWidth)
              .unwrap() -
          paddingAndBorderAxisRow;
      const float minInnerHeight =
          node
              ->resolvedMinDimension(
                  direction, Dimension::Height, ownerHeight, ownerWidth)
              .unwrap() -
          paddingAndBorderAxisColumn;
      const float maxInnerHeight =
          node
              ->resolvedMaxDimension(
                  direction, Dimension::Height, ownerHeight, ownerWidth)
              .unwrap() -
          paddingAndBorderAxisColumn;

      const float minInnerMainDim =
          isMainAxisRow ? minInnerWidth : minInnerHeight;
      const float maxInnerMainDim =
          isMainAxisRow ? maxInnerWidth : maxInnerHeight;
      const bool useLegacyStretchBehaviour = node->hasErrata(Errata::StretchFlexBasis);

      if (yoga::isDefined(minInnerMainDim) &&
          flexLine.sizeConsumed < minInnerMainDim) {
        availableInnerMainDim = minInnerMainDim;
      } else if (
          yoga::isDefined(maxInnerMainDim) &&
          flexLine.sizeConsumed > maxInnerMainDim) {
        availableInnerMainDim = maxInnerMainDim;
      } else {
        if (!useLegacyStretchBehaviour &&
            ((yoga::isDefined(flexLine.layout.totalFlexGrowFactors) &&
              flexLine.layout.totalFlexGrowFactors == 0) ||
             (yoga::isDefined(node->resolveFlexGrow()) &&
              node->resolveFlexGrow() == 0))) {
          // If we don't have any children to flex or we can't flex the node
          // itself, space we've used is all space we need. Root node also
          // should be shrunk to minimum
          availableInnerMainDim = flexLine.sizeConsumed;
        }

        sizeBasedOnContent = !useLegacyStretchBehaviour;
      }
    }

    if (!sizeBasedOnContent && yoga::isDefined(availableInnerMainDim)) {
      flexLine.layout.remainingFreeSpace =
          availableInnerMainDim - flexLine.sizeConsumed;
    } else if (flexLine.sizeConsumed < 0) {
      // availableInnerMainDim is indefinite which means the node is being sized
      // based on its content. sizeConsumed is negative which means
      // the node will allocate 0 points for its content. Consequently,
      // remainingFreeSpace is 0 - sizeConsumed.
      flexLine.layout.remainingFreeSpace = -flexLine.sizeConsumed;
    }

    if (!canSkipFlex) {
      resolveFlexibleLength(
          node,
          flexLine,
          mainAxis,
          crossAxis,
          direction,
          itemOwnerWidth,
          itemMainOwnerSize,
          availableInnerMainDim,
          availableInnerCrossDim,
          availableInnerWidth,
          availableInnerHeight,
          mainAxisOverflows,
          sizingModeMainDim,
          sizingModeCrossDim,
          performLayout,
          layoutMarkerData,
          depth,
          generationCount);
    }

    node->setLayoutHadOverflow(
        node->getLayout().hadOverflow() ||
        (flexLine.layout.remainingFreeSpace < 0));

    // STEP 6: MAIN-AXIS JUSTIFICATION & CROSS-AXIS SIZE DETERMINATION

    // At this point, all the children have their dimensions set in the main
    // axis. Their dimensions are also set in the cross axis with the exception
    // of items that are aligned "stretch". We need to compute these stretch
    // values and set the final positions.

    justifyMainAxis(
        node,
        flexLine,
        mainAxis,
        crossAxis,
        direction,
        sizingModeMainDim,
        canSkipFlex,
        mainAxisOwnerSize,
        ownerWidth,
        availableInnerMainDim,
        availableInnerCrossDim,
        availableInnerWidth,
        performLayout,
        isNodeBaselineLayout);

    float containerCrossAxis = availableInnerCrossDim;
    if (sizingModeCrossDim == SizingMode::MaxContent ||
        sizingModeCrossDim == SizingMode::FitContent) {
      // Compute the cross axis from the max cross dimension of the children.
      containerCrossAxis =
          boundAxis(
              node,
              crossAxis,
              direction,
              flexLine.layout.crossDim + paddingAndBorderAxisCross,
              crossAxisOwnerSize,
              ownerWidth) -
          paddingAndBorderAxisCross;
    }

    if (css && !isMainAxisRow && !isNodeFlexWrap && sizingModeCrossDim == SizingMode::FitContent &&
        node->style().overflow() != Overflow::Scroll &&
        flexLine.layout.crossDim > availableInnerCrossDim) {
      // css sizing §4.1: the least its content takes, held by its limits, is the width its items stand in
      calculateLayoutImpl(
          node, containerCrossAxis + paddingAndBorderAxisCross + marginAxisRow, availableHeight,
          ownerDirection, SizingMode::StretchFit, heightSizingMode, ownerWidth, ownerHeight,
          performLayout, reason, layoutMarkerData, depth, generationCount);
      return;
    }

    // If there's no flex wrap, the cross dimension is defined by the container.
    if (!isNodeFlexWrap && sizingModeCrossDim == SizingMode::StretchFit) {
      flexLine.layout.crossDim = availableInnerCrossDim;
    }

    // As-per https://www.w3.org/TR/css-flexbox-1/#cross-sizing, the
    // cross-size of the line within a single-line container should be bound to
    // min/max constraints before alignment within the line. In a multi-line
    // container, affecting alignment between the lines.
    if (!isNodeFlexWrap) {
      flexLine.layout.crossDim =
          boundAxis(
              node,
              crossAxis,
              direction,
              flexLine.layout.crossDim + paddingAndBorderAxisCross,
              crossAxisOwnerSize,
              ownerWidth) -
          paddingAndBorderAxisCross;
    }

    // STEP 7: CROSS-AXIS ALIGNMENT
    // We can skip child alignment if we're just measuring the container.
    if (performLayout) {
      const auto& children = flexLine.itemsInFlow;
      const auto align = [&](size_t index, LayoutData& stats) {
        auto* child = children[index];
        float leadingCrossDim = leadingPaddingAndBorderCross;

        // For a relative children, we're either using alignItems (owner) or
        // alignSelf (child) in order to determine the position in the cross
        // axis
        const Align alignItem = resolveChildAlignment(node, child);

        // If the child uses align stretch, we need to lay it out one more
        // time, this time forcing the cross-axis size to be the computed
        // cross size for the current line.
        if (alignItem == Align::Stretch &&
            !child->style().flexStartMarginIsAuto(crossAxis, direction) &&
            !child->style().flexEndMarginIsAuto(crossAxis, direction)) {
          // If the child defines a definite size for its cross axis, or takes
          // it from its content, there's no need to stretch.
          if (isStretched(node, child, crossAxis, direction, availableInnerCrossDim)) {
            float childMainSize =
                child->getLayout().measuredDimension(dimension(mainAxis));
            const auto& childStyle = child->style();
            const bool cssStretch = !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto) &&
                !isNodeFlexWrap && sizingModeCrossDim == SizingMode::StretchFit;
            float childCrossSize = childStyle.aspectRatio().isDefined() && !cssStretch
                ? child->style().computeMarginForAxis(
                      crossAxis, availableInnerWidth) +
                    sizeFromAspectRatio(
                        child, crossAxis, direction, childMainSize,
                        availableInnerWidth, availableInnerHeight)
                : flexLine.layout.crossDim;

            childMainSize += child->style().computeMarginForAxis(
                mainAxis, availableInnerWidth);

            SizingMode childMainSizingMode = SizingMode::StretchFit;
            SizingMode childCrossSizingMode = SizingMode::StretchFit;
            constrainMaxSizeForMode(
                child,
                direction,
                mainAxis,
                availableInnerMainDim,
                availableInnerWidth,
                &childMainSizingMode,
                &childMainSize);
            constrainMaxSizeForMode(
                child,
                direction,
                crossAxis,
                availableInnerCrossDim,
                availableInnerWidth,
                &childCrossSizingMode,
                &childCrossSize);

            const float childWidth =
                isMainAxisRow ? childMainSize : childCrossSize;
            const float childHeight =
                !isMainAxisRow ? childMainSize : childCrossSize;

            auto alignContent = node->style().alignContent();
            auto crossAxisDoesNotGrow =
                alignContent != Align::Stretch && isNodeFlexWrap;
            const SizingMode childWidthSizingMode =
                yoga::isUndefined(childWidth) ||
                    (!isMainAxisRow && crossAxisDoesNotGrow)
                ? SizingMode::MaxContent
                : SizingMode::StretchFit;
            const SizingMode childHeightSizingMode =
                yoga::isUndefined(childHeight) ||
                    (isMainAxisRow && crossAxisDoesNotGrow)
                ? SizingMode::MaxContent
                : SizingMode::StretchFit;

            calculateLayoutInternal(
                child,
                childWidth,
                childHeight,
                direction,
                childWidthSizingMode,
                childHeightSizingMode,
                availableInnerWidth,
                availableInnerHeight,
                true,
                LayoutPassReason::kStretch,
                stats,
                depth,
                generationCount);
          }
        } else {
          const float remainingCrossDim = containerCrossAxis -
              child->dimensionWithMargin(crossAxis, availableInnerWidth);

          if (child->style().flexStartMarginIsAuto(crossAxis, direction) &&
              child->style().flexEndMarginIsAuto(crossAxis, direction)) {
            leadingCrossDim += yoga::maxOrDefined(0.0f, remainingCrossDim / 2);
          } else if (child->style().flexEndMarginIsAuto(crossAxis, direction)) {
            // No-Op
          } else if (child->style().flexStartMarginIsAuto(
                         crossAxis, direction)) {
            leadingCrossDim += yoga::maxOrDefined(0.0f, remainingCrossDim);
          } else if (alignItem == Align::FlexStart) {
            // No-Op
          } else if (alignItem == Align::Center) {
            leadingCrossDim += remainingCrossDim / 2;
          } else {
            leadingCrossDim += remainingCrossDim;
          }
        }
        // And we apply the position
        child->setLayoutPosition(
            child->getLayout().position(flexStartEdge(crossAxis)) +
                totalLineCrossDim + leadingCrossDim,
            flexStartEdge(crossAxis));
      };
      if (!layoutIndependentChildren(*node, children, layoutMarkerData, align))
        for (size_t index = 0; index < children.size(); ++index) align(index, layoutMarkerData);
    }

    const float appliedCrossGap = lineCount != 0 ? crossAxisGap : 0.0f;
    totalLineCrossDim += flexLine.layout.crossDim + appliedCrossGap;
    maxLineMainDim = yoga::maxOrDefined(maxLineMainDim, flexLine.layout.mainDim);
  }

  // STEP 8: MULTI-LINE CONTENT ALIGNMENT
  // currentLead stores the size of the cross dim
  if (performLayout && (isNodeFlexWrap || isNodeBaselineLayout)) {
    float leadPerLine = 0;
    float currentLead = leadingPaddingAndBorderCross;
    float extraSpacePerLine = 0;
    const bool reverse = node->style().flexWrap() == Wrap::WrapReverse;

    const float unclampedCrossDim = sizingModeCrossDim == SizingMode::StretchFit
        ? availableInnerCrossDim + paddingAndBorderAxisCross
        : node->hasDefiniteLength(dimension(crossAxis), crossAxisOwnerSize)
        ? node->getResolvedDimension(
                  direction,
                  dimension(crossAxis),
                  crossAxisOwnerSize,
                  ownerWidth)
              .unwrap()
        : totalLineCrossDim + paddingAndBorderAxisCross;

    const float innerCrossDim = boundAxis(
                                    node,
                                    crossAxis,
                                    direction,
                                    unclampedCrossDim,
                                    crossAxisOwnerSize,
                                    ownerWidth) -
        paddingAndBorderAxisCross;

    const float remainingAlignContentDim = innerCrossDim - totalLineCrossDim;

    const auto alignContent = remainingAlignContentDim >= 0
        ? node->style().alignContent()
        : fallbackAlignment(node->style().alignContent());

    switch (alignContent) {
      case Align::Start:
      case Align::End:
        if ((alignContent == Align::End) !=
            (node->style().flexWrap() == Wrap::WrapReverse)) {
          currentLead += remainingAlignContentDim;
        }
        break;
      case Align::FlexEnd:
        currentLead += remainingAlignContentDim;
        break;
      case Align::Center:
        currentLead += remainingAlignContentDim / 2;
        break;
      case Align::Stretch:
        extraSpacePerLine =
            remainingAlignContentDim / static_cast<float>(lineCount);
        break;
      case Align::SpaceAround:
        currentLead +=
            remainingAlignContentDim / (2 * static_cast<float>(lineCount));
        leadPerLine = remainingAlignContentDim / static_cast<float>(lineCount);
        break;
      case Align::SpaceEvenly:
        currentLead +=
            remainingAlignContentDim / static_cast<float>(lineCount + 1);
        leadPerLine =
            remainingAlignContentDim / static_cast<float>(lineCount + 1);
        break;
      case Align::SpaceBetween:
        if (lineCount > 1) {
          leadPerLine =
              remainingAlignContentDim / static_cast<float>(lineCount - 1);
        }
        break;
      case Align::Auto:
      case Align::FlexStart:
      case Align::Baseline:
        break;
    }
    auto endIterator = flexChildren.begin();
    for (size_t i = 0; i < lineCount; i++) {
      const Node::LayoutableChildren::Iterator startIterator = endIterator;
      auto iterator = startIterator;

      // compute the line's height and find the endIndex
      float lineHeight = 0;
      float maxAscentForCurrentLine = 0;
      float maxDescentForCurrentLine = 0;
      for (; iterator != flexChildren.end(); iterator++) {
        const auto child = *iterator;
        if (child->style().display() == Display::None) {
          continue;
        }
        if (child->style().positionType() != PositionType::Absolute) {
          if (child->getLineIndex() != i) {
            break;
          }
          if (child->isLayoutDimensionDefined(crossAxis)) {
            lineHeight = yoga::maxOrDefined(
                lineHeight,
                child->getLayout().measuredDimension(dimension(crossAxis)) +
                    child->style().computeMarginForAxis(
                        crossAxis, availableInnerWidth));
          }
          if (css ? participatesInBaseline(node, child, crossAxis, direction)
                  : resolveChildAlignment(node, child) == Align::Baseline) {
            const float ascent = flexItemBaseline(child, crossAxis) +
                child->style().computeFlexStartMargin(
                    crossAxis, direction, availableInnerWidth);
            const float descent =
                child->dimensionWithMargin(crossAxis, availableInnerWidth) - ascent;
            maxAscentForCurrentLine =
                yoga::maxOrDefined(maxAscentForCurrentLine, ascent);
            maxDescentForCurrentLine =
                yoga::maxOrDefined(maxDescentForCurrentLine, descent);
            lineHeight = yoga::maxOrDefined(
                lineHeight, maxAscentForCurrentLine + maxDescentForCurrentLine);
          }
        }
      }
      endIterator = iterator;
      currentLead += i != 0 ? crossAxisGap : 0;
      lineHeight += extraSpacePerLine;

      for (iterator = startIterator; iterator != endIterator; iterator++) {
        const auto child = *iterator;
        if (child->style().display() == Display::None) {
          continue;
        }
        if (child->style().positionType() != PositionType::Absolute) {
          const auto& style = child->style();
          float childLead = currentLead;
          if (css) {
            const float relativeOffset =
                child->relativePosition(crossAxis, direction, availableInnerCrossDim);
            childLead += reverse ? -relativeOffset : relativeOffset;
            const bool startAuto = reverse
                ? style.flexEndMarginIsAuto(crossAxis, direction)
                : style.flexStartMarginIsAuto(crossAxis, direction);
            const bool endAuto = reverse
                ? style.flexStartMarginIsAuto(crossAxis, direction)
                : style.flexEndMarginIsAuto(crossAxis, direction);
            if (startAuto || endAuto) {
              const float startMargin = reverse
                  ? style.computeFlexEndMargin(
                        crossAxis, direction, availableInnerWidth)
                  : style.computeFlexStartMargin(
                        crossAxis, direction, availableInnerWidth);
              const float freeSpace = std::max(
                  0.0f,
                  lineHeight -
                      child->dimensionWithMargin(crossAxis, availableInnerWidth));
              const float autoMargin = startAuto ? freeSpace / (endAuto ? 2 : 1) : 0;
              child->setLayoutPosition(
                  childLead + startMargin + autoMargin, flexStartEdge(crossAxis));
              continue;
            }
          }
          switch (resolveChildAlignment(node, child)) {
            case Align::Start:
            case Align::End:
              // Not yet implemented
              break;
            case Align::FlexStart: {
              const float start = !css
                  ? style.computeFlexStartPosition(
                        crossAxis, direction, availableInnerWidth)
                  : reverse
                  ? style.computeFlexEndMargin(
                        crossAxis, direction, availableInnerWidth)
                  : style.computeFlexStartMargin(
                        crossAxis, direction, availableInnerWidth);
              child->setLayoutPosition(
                  childLead + start, flexStartEdge(crossAxis));
              break;
            }
            case Align::FlexEnd: {
              const float end = css && reverse
                  ? style.computeFlexStartMargin(
                        crossAxis, direction, availableInnerWidth)
                  : style.computeFlexEndMargin(
                        crossAxis, direction, availableInnerWidth);
              child->setLayoutPosition(
                  childLead + lineHeight - end -
                      child->getLayout().measuredDimension(
                          dimension(crossAxis)),
                  flexStartEdge(crossAxis));
              break;
            }
            case Align::Center: {
              float childHeight =
                  child->getLayout().measuredDimension(dimension(crossAxis));

              child->setLayoutPosition(
                  childLead + (lineHeight - childHeight) / 2,
                  flexStartEdge(crossAxis));
              break;
            }
            case Align::Stretch: {
              child->setLayoutPosition(
                  childLead +
                      child->style().computeFlexStartMargin(
                          crossAxis, direction, availableInnerWidth),
                  flexStartEdge(crossAxis));

              // Remeasure child with the line height as it as been only
              // measured with the owners height yet.
              if (css ? isStretched(node, child, crossAxis, direction, availableInnerCrossDim)
                      : !child->hasDefiniteLength(
                            dimension(crossAxis), availableInnerCrossDim)) {
                const float stretchSize = css ? lineHeight : leadPerLine + lineHeight;
                const float childWidth = isMainAxisRow
                    ? (child->getLayout().measuredDimension(Dimension::Width) +
                       child->style().computeMarginForAxis(
                           mainAxis, availableInnerWidth))
                    : stretchSize;

                const float childHeight = !isMainAxisRow
                    ? (child->getLayout().measuredDimension(Dimension::Height) +
                       child->style().computeMarginForAxis(
                           css ? mainAxis : crossAxis, availableInnerWidth))
                    : stretchSize;

                if (!(yoga::inexactEquals(
                          childWidth,
                          child->getLayout().measuredDimension(
                              Dimension::Width)) &&
                      yoga::inexactEquals(
                          childHeight,
                          child->getLayout().measuredDimension(
                              Dimension::Height)))) {
                  calculateLayoutInternal(
                      child,
                      childWidth,
                      childHeight,
                      direction,
                      SizingMode::StretchFit,
                      SizingMode::StretchFit,
                      availableInnerWidth,
                      availableInnerHeight,
                      true,
                      LayoutPassReason::kMultilineStretch,
                      layoutMarkerData,
                      depth,
                      generationCount);
                }
              }
              break;
            }
            case Align::Baseline: {
              const float baseline = flexItemBaseline(child, crossAxis);
              if (css) {
                const float offset = reverse
                    ? maxDescentForCurrentLine + baseline -
                        child->getLayout().measuredDimension(dimension(crossAxis))
                    : maxAscentForCurrentLine - baseline;
                child->setLayoutPosition(childLead + offset, flexStartEdge(crossAxis));
              } else {
                child->setLayoutPosition(
                    childLead + maxAscentForCurrentLine - baseline +
                        style.computeFlexStartPosition(crossAxis, direction, availableInnerCrossDim),
                    PhysicalEdge::Top);
              }
              break;
            }
            case Align::Auto:
            case Align::SpaceBetween:
            case Align::SpaceAround:
            case Align::SpaceEvenly:
              break;
          }
        }
      }

      currentLead = currentLead + leadPerLine + lineHeight;
    }
  }

  // STEP 9: COMPUTING FINAL DIMENSIONS

  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Row,
          direction,
          availableWidth - marginAxisRow,
          ownerWidth,
          ownerWidth),
      Dimension::Width);

  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Column,
          direction,
          availableHeight - marginAxisColumn,
          ownerHeight,
          ownerWidth),
      Dimension::Height);

  // If the user didn't specify a width or height for the node, set the
  // dimensions based on the children.
  if (sizingModeMainDim == SizingMode::MaxContent ||
      (node->style().overflow() != Overflow::Scroll &&
       sizingModeMainDim == SizingMode::FitContent)) {
    // Clamp the size to the min/max size, if specified, and make sure it
    // doesn't go below the padding and border amount.
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            mainAxis,
            direction,
            maxLineMainDim,
            mainAxisOwnerSize,
            ownerWidth),
        dimension(mainAxis));

  } else if (
      sizingModeMainDim == SizingMode::FitContent &&
      node->style().overflow() == Overflow::Scroll) {
    node->setLayoutMeasuredDimension(
        yoga::maxOrDefined(
            yoga::minOrDefined(
                availableInnerMainDim + paddingAndBorderAxisMain,
                boundAxisWithinMinAndMax(
                    node,
                    direction,
                    mainAxis,
                    FloatOptional{maxLineMainDim},
                    mainAxisOwnerSize,
                    ownerWidth)
                    .unwrap()),
            paddingAndBorderAxisMain),
        dimension(mainAxis));
  }

  if (sizingModeCrossDim == SizingMode::MaxContent ||
      (node->style().overflow() != Overflow::Scroll &&
       sizingModeCrossDim == SizingMode::FitContent)) {
    // Clamp the size to the min/max size, if specified, and make sure it
    // doesn't go below the padding and border amount.
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            crossAxis,
            direction,
            totalLineCrossDim + paddingAndBorderAxisCross,
            crossAxisOwnerSize,
            ownerWidth),
        dimension(crossAxis));

  } else if (
      sizingModeCrossDim == SizingMode::FitContent &&
      node->style().overflow() == Overflow::Scroll) {
    node->setLayoutMeasuredDimension(
        yoga::maxOrDefined(
            yoga::minOrDefined(
                availableInnerCrossDim + paddingAndBorderAxisCross,
                boundAxisWithinMinAndMax(
                    node,
                    direction,
                    crossAxis,
                    FloatOptional{
                        totalLineCrossDim + paddingAndBorderAxisCross},
                    crossAxisOwnerSize,
                    ownerWidth)
                    .unwrap()),
            paddingAndBorderAxisCross),
        dimension(crossAxis));
  }

  // As we only wrapped in normal direction yet, we need to reverse the
  // positions on wrap-reverse.
  if (performLayout && node->style().flexWrap() == Wrap::WrapReverse) {
    for (auto child : node->getLayoutChildren()) {
      if (child->style().positionType() != PositionType::Absolute) {
        child->setLayoutPosition(
            node->getLayout().measuredDimension(dimension(crossAxis)) -
                child->getLayout().position(flexStartEdge(crossAxis)) -
                child->getLayout().measuredDimension(dimension(crossAxis)),
            flexStartEdge(crossAxis));
      }
    }
  }

  if (performLayout) {
    // STEP 10: SETTING TRAILING POSITIONS FOR CHILDREN
    const bool needsMainTrailingPos = needsTrailingPosition(mainAxis);
    const bool needsCrossTrailingPos = needsTrailingPosition(crossAxis);

    if (needsMainTrailingPos || needsCrossTrailingPos) {
      for (auto child : node->getLayoutChildren()) {
        // Absolute children will be handled by their containing block since we
        // cannot guarantee that their positions are set when their parents are
        // done with layout.
        if (child->style().display() == Display::None ||
            child->style().positionType() == PositionType::Absolute) {
          continue;
        }
        if (needsMainTrailingPos) {
          setChildTrailingPosition(node, child, mainAxis);
        }

        if (needsCrossTrailingPos) {
          setChildTrailingPosition(node, child, crossAxis);
        }
      }
    }

    // STEP 11: SIZING AND POSITIONING ABSOLUTE CHILDREN
    // Let the containing block layout its absolute descendants.
    if (node->style().positionType() != PositionType::Static ||
        node->alwaysFormsContainingBlock() || depth == 1) {
      layoutAbsoluteDescendants(
          node,
          node,
          isMainAxisRow ? sizingModeMainDim : sizingModeCrossDim,
          direction,
          layoutMarkerData,
          depth,
          generationCount,
          0.0f,
          0.0f,
          availableInnerWidth,
          availableInnerHeight);
    }
  }
}

// whether a part of the container that a size was kept from went into the size's length along this dimension
static bool tookPartOfContainer(
    const yoga::Node* const node,
    const CachedMeasurement& kept,
    const Dimension dimension,
    const float ownerLength,
    const float ownerWidth) {
  const auto& style = node->style();
  const auto direction = node->getLayout().direction();
  const FloatOptional length{dimension == Dimension::Width ? kept.computedWidth : kept.computedHeight};
  return (style.minDimension(dimension).isRelative() &&
          node->resolvedMinDimension(direction, dimension, ownerLength, ownerWidth) >= length) ||
      (style.maxDimension(dimension).isRelative() &&
       node->resolvedMaxDimension(direction, dimension, ownerLength, ownerWidth) <= length);
}

static bool isWithinLimits(
    const yoga::Node* const node,
    const CachedMeasurement& kept,
    const Dimension dimension,
    const float ownerLength,
    const float ownerWidth) {
  const auto direction = node->getLayout().direction();
  const FloatOptional length{dimension == Dimension::Width ? kept.computedWidth : kept.computedHeight};
  return !(node->resolvedMinDimension(direction, dimension, ownerLength, ownerWidth) > length) &&
      !(node->resolvedMaxDimension(direction, dimension, ownerLength, ownerWidth) < length);
}

// the room that a box in percent is given, and what of it is another part in each container. so a room is kept without the
// margins, and that of a text and its size without its paddings, which leave its words as they are
struct RoomInContainer {
  float ownerWidth;
  float ownerHeight;
  float availableWidth;
  float availableHeight;
  float marginWidth = 0;
  float marginHeight = 0;
  float paddingWidth = 0;
  float paddingHeight = 0;
  bool isWithoutMargins = false;
  bool isWithoutPaddings = false;
  // the first measured size that fits the room but was taken in another container
  CachedMeasurement* refused = nullptr;

  float keptWidth() const {
    return availableWidth - marginWidth - paddingWidth;
  }
  float keptHeight() const {
    return availableHeight - marginHeight - paddingHeight;
  }
};

static RoomInContainer roomInContainer(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction direction,
    const float ownerWidth,
    const float ownerHeight,
    const bool isChanged) {
  const auto& layout = node->getLayout();
  if (isChanged || !yoga::inexactEquals(layout.edgesOwnerWidth, ownerWidth)) {
    setEdgesInContainer(node, direction, ownerWidth);
  }
  RoomInContainer room{ownerWidth, ownerHeight, availableWidth, availableHeight};
  // an absolute box is laid out again in the room that is kept of it, which is its container's own
  if (node->style().positionType() == PositionType::Absolute) return room;
  room.isWithoutMargins = true;
  room.marginWidth = layout.margin(PhysicalEdge::Left) + layout.margin(PhysicalEdge::Right);
  room.marginHeight = layout.margin(PhysicalEdge::Top) + layout.margin(PhysicalEdge::Bottom);
  room.isWithoutPaddings = node->hasMeasureFunc() && !node->style().hasLimits();
  if (room.isWithoutPaddings) {
    room.paddingWidth = layout.padding(PhysicalEdge::Left) + layout.padding(PhysicalEdge::Right);
    room.paddingHeight = layout.padding(PhysicalEdge::Top) + layout.padding(PhysicalEdge::Bottom);
  }
  return room;
}

// whether a size kept of a box in percent is, along this dimension, the one that it has in this container
static bool hasLengthInContainer(
    const yoga::Node* const node,
    const CachedMeasurement& kept,
    const Dimension dimension,
    const float ownerWidth,
    const float ownerHeight) {
  const bool isWidth = dimension == Dimension::Width;
  const auto& layout = node->getLayout();
  const float ownerLength = isWidth ? ownerWidth : ownerHeight;
  const auto tookPartOf = [&](const float length) {
    return (isWidth && node->style().hasRelativePadding()) ||
        tookPartOfContainer(node, kept, dimension, length, isWidth ? length : ownerWidth);
  };
  const auto isWithin = [&] { return isWithinLimits(node, kept, dimension, ownerLength, ownerWidth); };
  switch (isWidth ? kept.ownerWidth : kept.ownerHeight) {
    case ContainerLength::Any:
      return true;
    case ContainerLength::WithinLimits:
      return isWithin();
    case ContainerLength::Indefinite:
      return yoga::isUndefined(ownerLength) || (!tookPartOf(YGUndefined) && isWithin());
    case ContainerLength::Last:
      return !tookPartOf(isWidth ? layout.ownerWidth : layout.ownerHeight) && isWithin();
    case ContainerLength::Former:
      return false;
  }
  return false;
}

static bool standsInContainer(const yoga::Node* const node, CachedMeasurement& kept, RoomInContainer& room) {
  const auto& layout = node->getLayout();
  const auto isOfLast = [](const ContainerLength length, const float last, const float ownerLength) {
    return length == ContainerLength::Any || (length == ContainerLength::Last && yoga::inexactEquals(last, ownerLength));
  };
  if ((isOfLast(kept.ownerWidth, layout.ownerWidth, room.ownerWidth) ||
       hasLengthInContainer(node, kept, Dimension::Width, room.ownerWidth, room.ownerHeight)) &&
      (isOfLast(kept.ownerHeight, layout.ownerHeight, room.ownerHeight) ||
       hasLengthInContainer(node, kept, Dimension::Height, room.ownerWidth, room.ownerHeight))) {
    return true;
  }
  if (!room.refused && &kept != &layout.cachedLayout) room.refused = &kept;
  return false;
}

// tells the sizes kept of a box in percent that its container has another size than the last one
static void enterContainer(yoga::Node* const node, const RoomInContainer& room) {
  auto& layout = node->getLayout();
  const auto eachKept = [&](const auto& tell) {
    std::for_each(layout.cachedMeasurements.begin(), layout.cachedMeasurements.end(), tell);
    tell(layout.cachedLayout);
  };
  const auto outdated = [](const bool tookPart) {
    return tookPart ? ContainerLength::Former : ContainerLength::WithinLimits;
  };
  if (yoga::isDefined(room.ownerWidth) && !yoga::inexactEquals(layout.ownerWidth, room.ownerWidth)) {
    const float last = layout.ownerWidth;
    const bool hasRelativePadding = node->style().hasRelativePadding();
    eachKept([&](CachedMeasurement& each) {
      if (each.ownerWidth != ContainerLength::Last) return;
      each.ownerWidth =
          outdated(hasRelativePadding || tookPartOfContainer(node, each, Dimension::Width, last, last));
    });
    layout.ownerWidth = room.ownerWidth;
  }
  if (yoga::isDefined(room.ownerHeight) && !yoga::inexactEquals(layout.ownerHeight, room.ownerHeight)) {
    const float last = layout.ownerHeight;
    eachKept([&](CachedMeasurement& each) {
      if (each.ownerHeight != ContainerLength::Last) return;
      each.ownerHeight = outdated(tookPartOfContainer(node, each, Dimension::Height, last, room.ownerWidth));
    });
    layout.ownerHeight = room.ownerHeight;
  }
}

// whether a size stands in no container any more. the one that is taken instead gets its place, as yoga forgets all of
// them at once when it has no place left
static bool isOutdated(const CachedMeasurement* const kept) {
  return kept && (kept->ownerWidth == ContainerLength::Former || kept->ownerHeight == ContainerLength::Former);
}

static void keepInContainer(yoga::Node* const node, const RoomInContainer& room, CachedMeasurement& kept) {
  kept.availableWidth = room.keptWidth();
  kept.availableHeight = room.keptHeight();
  if (room.isWithoutPaddings) {
    // a size below zero is none, and rounding could leave that of an empty box there
    kept.computedWidth = std::max(0.0f, kept.computedWidth - room.paddingWidth);
    kept.computedHeight = std::max(0.0f, kept.computedHeight - room.paddingHeight);
    kept.ownerWidth = kept.ownerHeight = ContainerLength::Any;
    return;
  }
  const auto of = [](const float ownerLength) {
    return yoga::isUndefined(ownerLength) ? ContainerLength::Indefinite : ContainerLength::Last;
  };
  kept.ownerWidth = of(room.ownerWidth);
  kept.ownerHeight = node->style().hasRelativeLimits(Dimension::Height) ? of(room.ownerHeight) : ContainerLength::Any;
}

//
// This is a wrapper around the calculateLayoutImpl function. It determines
// whether the layout request is redundant and can be skipped.
//
// Parameters:
//  Input parameters are the same as calculateLayoutImpl (see above)
//  Return parameter is true if layout was performed, false if skipped
//
template <bool isInPercent>
static bool layOut(
    yoga::Node* const node,
    float availableWidth,
    float availableHeight,
    const Direction ownerDirection,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    float ownerHeight,
    const bool performLayout,
    const LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    const uint32_t generationCount) {
  if (isInPercent && hasLimitsOfNoHeight(node)) ownerHeight = YGUndefined;
  LayoutResults* layout = &node->getLayout();
  if (const auto* external = node->externalLayout(); external &&
      (node->isDirty() || layout->zeroedForDisplayNone)) {
    external->invalidate(node);
  }
  node->invalidateDisplayNoneLayout();

  depth++;

  const bool needToVisitNode =
      (node->isDirty() && layout->generationCount != generationCount) ||
      layout->configVersion != node->getConfig()->getVersion() ||
      layout->lastOwnerDirection != ownerDirection;

  if (needToVisitNode) {
    forgetCachedResults(*layout);
  }

  CachedMeasurement* cachedResults = nullptr;

  auto room = isInPercent
      ? roomInContainer(
            node, availableWidth, availableHeight, node->resolveDirection(ownerDirection), ownerWidth, ownerHeight,
            needToVisitNode)
      : RoomInContainer{};
  if (isInPercent) {
    availableWidth = room.keptWidth();
    availableHeight = room.keptHeight();
  }

  // Determine whether the results are already cached. We maintain a separate
  // cache for layouts and measurements. A layout operation modifies the
  // positions and dimensions for nodes in the subtree. The algorithm assumes
  // that each node gets laid out a maximum of one time per tree layout, but
  // multiple measurements may be required to resolve all of the flex
  // dimensions. We handle nodes with measure functions specially here because
  // they are the most expensive to measure, so it's worth avoiding redundant
  // measurements if at all possible.
  if (node->hasMeasureFunc()) {
    const float marginAxisRow =
        isInPercent && room.isWithoutMargins ? 0 : node->style().computeMarginForAxis(FlexDirection::Row, ownerWidth);
    const float marginAxisColumn =
        isInPercent && room.isWithoutMargins ? 0 : node->style().computeMarginForAxis(FlexDirection::Column, ownerWidth);

    // First, try to use the layout cache.
    if (canUseCachedMeasurement(
            widthSizingMode,
            availableWidth,
            heightSizingMode,
            availableHeight,
            layout->cachedLayout.widthSizingMode,
            layout->cachedLayout.availableWidth,
            layout->cachedLayout.heightSizingMode,
            layout->cachedLayout.availableHeight,
            layout->cachedLayout.computedWidth,
            layout->cachedLayout.computedHeight,
            marginAxisRow,
            marginAxisColumn,
            node->getConfig()) &&
        (!isInPercent || standsInContainer(node, layout->cachedLayout, room))) {
      cachedResults = &layout->cachedLayout;
    } else {
      // Try to use the measurement cache.
      for (size_t i = 0; i < layout->nextCachedMeasurementsIndex; i++) {
        if (canUseCachedMeasurement(
                widthSizingMode,
                availableWidth,
                heightSizingMode,
                availableHeight,
                layout->cachedMeasurements[i].widthSizingMode,
                layout->cachedMeasurements[i].availableWidth,
                layout->cachedMeasurements[i].heightSizingMode,
                layout->cachedMeasurements[i].availableHeight,
                layout->cachedMeasurements[i].computedWidth,
                layout->cachedMeasurements[i].computedHeight,
                marginAxisRow,
                marginAxisColumn,
                node->getConfig()) &&
            (!isInPercent || standsInContainer(node, layout->cachedMeasurements[i], room))) {
          cachedResults = &layout->cachedMeasurements[i];
          break;
        }
      }
    }
  } else if (performLayout) {
    if (yoga::inexactEquals(
            layout->cachedLayout.availableWidth, availableWidth) &&
        yoga::inexactEquals(
            layout->cachedLayout.availableHeight, availableHeight) &&
        layout->cachedLayout.widthSizingMode == widthSizingMode &&
        layout->cachedLayout.heightSizingMode == heightSizingMode &&
        (!isInPercent || standsInContainer(node, layout->cachedLayout, room))) {
      cachedResults = &layout->cachedLayout;
    }
  } else {
    for (uint32_t i = 0; i < layout->nextCachedMeasurementsIndex; i++) {
      auto& entry = layout->cachedMeasurements[i];
      if (entry.widthSizingMode != widthSizingMode ||
          entry.heightSizingMode != heightSizingMode ||
          !yoga::inexactEquals(entry.availableWidth, availableWidth)) {
        continue;
      }
      if ((yoga::inexactEquals(entry.availableHeight, availableHeight) ||
           (naturalHeightRoot && widthSizingMode == SizingMode::StretchFit &&
            heightSizingMode == SizingMode::FitContent &&
            entry.computedHeight +
                    (isInPercent && room.isWithoutMargins
                         ? 0
                         : node->style().computeMarginForAxis(FlexDirection::Column, ownerWidth)) <
                std::min(entry.availableHeight, availableHeight) &&
            sharesNaturalHeight(node))) &&
          (!isInPercent || standsInContainer(node, entry, room))) {
        cachedResults = &entry;
        break;
      }
    }
  }

  if (!needToVisitNode && cachedResults != nullptr) {
    layout->setMeasuredDimension(
        Dimension::Width, cachedResults->computedWidth);
    layout->setMeasuredDimension(
        Dimension::Height, cachedResults->computedHeight);
    if (isInPercent) {
      layout->setMeasuredDimension(Dimension::Width, cachedResults->computedWidth + room.paddingWidth);
      layout->setMeasuredDimension(Dimension::Height, cachedResults->computedHeight + room.paddingHeight);
    }

    (performLayout ? layoutMarkerData.cachedLayouts
                   : layoutMarkerData.cachedMeasures) += 1;
  } else {
    if (isInPercent) {
      availableWidth = room.availableWidth;
      availableHeight = room.availableHeight;
    }
    calculateLayoutImpl(
        node,
        availableWidth,
        availableHeight,
        ownerDirection,
        widthSizingMode,
        heightSizingMode,
        ownerWidth,
        ownerHeight,
        performLayout,
        reason,
        layoutMarkerData,
        depth,
        generationCount);

    if (!performLayout && !needToVisitNode &&
        !node->hasErrata(Errata::MinSizeUndefinedInsteadOfAuto)) {
      keepLaidOutChildren(node);
    }

    layout->lastOwnerDirection = ownerDirection;
    layout->configVersion = node->getConfig()->getVersion();

    if (cachedResults == nullptr) {
      layoutMarkerData.maxMeasureCache = std::max(
          layoutMarkerData.maxMeasureCache,
          layout->nextCachedMeasurementsIndex + 1u);

      if (isInPercent) enterContainer(node, room);
      const bool takesPlaceOfRefused = isInPercent && isOutdated(room.refused);

      if (!takesPlaceOfRefused &&
          layout->nextCachedMeasurementsIndex ==
              LayoutResults::MaxCachedMeasurements) {
        layout->nextCachedMeasurementsIndex = 0;
      }

      CachedMeasurement* newCacheEntry = nullptr;
      if (performLayout) {
        // Use the single layout cache entry.
        newCacheEntry = &layout->cachedLayout;
      } else if (takesPlaceOfRefused) {
        newCacheEntry = room.refused;
      } else {
        // Allocate a new measurement cache entry.
        newCacheEntry =
            &layout->cachedMeasurements[layout->nextCachedMeasurementsIndex];
        layout->nextCachedMeasurementsIndex++;
      }

      newCacheEntry->availableWidth = availableWidth;
      newCacheEntry->availableHeight = availableHeight;
      newCacheEntry->widthSizingMode = widthSizingMode;
      newCacheEntry->heightSizingMode = heightSizingMode;
      newCacheEntry->computedWidth =
          layout->measuredDimension(Dimension::Width);
      newCacheEntry->computedHeight =
          layout->measuredDimension(Dimension::Height);
      if (isInPercent) keepInContainer(node, room, *newCacheEntry);
    }
  }

  if (performLayout) {
    layout->absoluteProposal.valid = false;
    if (isInPercent) {
      // a block or a grid places its content by its paddings, and again only once its size is another one
      if (const auto* external = node->externalLayout(); external && node->style().hasRelativePadding() &&
          !yoga::inexactEquals(layout->layoutOwnerWidth, ownerWidth)) {
        external->invalidate(node);
      }
      layout->layoutOwnerWidth = ownerWidth;
    }
    node->setLayoutDimension(
        node->getLayout().measuredDimension(Dimension::Width),
        Dimension::Width);
    node->setLayoutDimension(
        node->getLayout().measuredDimension(Dimension::Height),
        Dimension::Height);

    node->setHasNewLayout(true);
    node->setDirty(false);
  }

  layout->generationCount = generationCount;

  LayoutType layoutType;
  if (performLayout) {
    layoutType = !needToVisitNode && cachedResults == &layout->cachedLayout
        ? LayoutType::kCachedLayout
        : LayoutType::kLayout;
  } else {
    layoutType = cachedResults != nullptr ? LayoutType::kCachedMeasure
                                          : LayoutType::kMeasure;
  }
  Event::publish<Event::NodeLayout>(node, {layoutType});

  return (needToVisitNode || cachedResults == nullptr);
}

// a box that takes no part of its container is laid out as if none did
bool calculateLayoutInternal(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction ownerDirection,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const bool performLayout,
    const LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    const uint32_t generationCount) {
  if (mayBeSizedByContainer(node)) {
    return layOut<true>(
        node, availableWidth, availableHeight, ownerDirection, widthSizingMode, heightSizingMode, ownerWidth, ownerHeight,
        performLayout, reason, layoutMarkerData, depth, generationCount);
  }
  return layOut<false>(
      node, availableWidth, availableHeight, ownerDirection, widthSizingMode, heightSizingMode, ownerWidth, ownerHeight,
      performLayout, reason, layoutMarkerData, depth, generationCount);
}

// the block or the grid that a flex container stands in has found its width with the limits on it
static void keepRootLimits(yoga::Node* const node, const Direction direction, const float ownerWidth) {
  const auto width =
      node->getResolvedDimension(direction, Dimension::Width, ownerWidth, ownerWidth);
  auto limits = node->getLayout().contentLimits;
  limits.min[to_underlying(Dimension::Width)] = limits.max[to_underlying(Dimension::Width)] = width;
  keepContentLimits(node, limits);
  resolveContentHeightLimits(node, direction, width.unwrap(), ownerWidth);
}

void calculateLayout(
    yoga::Node* const node,
    const float ownerWidth,
    const float ownerHeight,
    const Direction ownerDirection,
    bool stretchAutoHeight,
    bool stretchAutoWidth,
    float rootIntrinsicHeight) {
  Event::publish<Event::LayoutPassStart>(node);
  LayoutData markerData = {};
  markerData.rootIntrinsicHeight = rootIntrinsicHeight;
  // a pass rooted inside a larger tree changes results its owners memoized
  for (yoga::Node* at = node; at != nullptr; at = at->getOwner()) {
    at->roundedOrigin().fixed = false;
    if (at == layoutLeaseRoot) break;
  }

  // Increment the generation count. This will force the recursive routine to
  // visit all dirty nodes at least once. Subsequent visits will be skipped if
  // the input parameters don't change.
  const uint32_t currentGenerationCount =
      gCurrentGenerationCount.fetch_add(1, std::memory_order_relaxed) + 1;
  const RunningPass running({RunningPass::outermost(currentGenerationCount), node});
  node->processDimensions();
  const Direction direction = node->resolveDirection(ownerDirection);
  float width = YGUndefined;
  SizingMode widthSizingMode = SizingMode::MaxContent;
  const auto& style = node->style();
  if (style.hasContentLimits()) keepRootLimits(node, direction, ownerWidth);
  if (node->hasDefiniteLength(Dimension::Width, ownerWidth)) {
    width =
        (node->getResolvedDimension(
                 direction,
                 dimension(FlexDirection::Row),
                 ownerWidth,
                 ownerWidth)
             .unwrap() +
         node->style().computeMarginForAxis(FlexDirection::Row, ownerWidth));
    widthSizingMode = SizingMode::StretchFit;
  } else if (style
                 .resolvedMaxDimension(
                     direction, Dimension::Width, ownerWidth, ownerWidth)
                 .isDefined()) {
    width = style
                .resolvedMaxDimension(
                    direction, Dimension::Width, ownerWidth, ownerWidth)
                .unwrap();
    widthSizingMode = SizingMode::FitContent;
  } else if (stretchAutoWidth) {
    width = ownerWidth;
    widthSizingMode = yoga::isUndefined(width) ? SizingMode::MaxContent
                                               : SizingMode::StretchFit;
  }

  float height = YGUndefined;
  SizingMode heightSizingMode = SizingMode::MaxContent;
  if (node->hasDefiniteLength(Dimension::Height, ownerHeight)) {
    height =
        (node->getResolvedDimension(
                 direction,
                 dimension(FlexDirection::Column),
                 ownerHeight,
                 ownerWidth)
             .unwrap() +
         node->style().computeMarginForAxis(FlexDirection::Column, ownerWidth));
    heightSizingMode = SizingMode::StretchFit;
  } else if (style
                 .resolvedMaxDimension(
                     direction, Dimension::Height, ownerHeight, ownerWidth)
                 .isDefined()) {
    height = style
                 .resolvedMaxDimension(
                     direction, Dimension::Height, ownerHeight, ownerWidth)
                 .unwrap();
    heightSizingMode = SizingMode::FitContent;
  } else if (stretchAutoHeight) {
    height = ownerHeight;
    heightSizingMode = yoga::isUndefined(height) ? SizingMode::MaxContent
                                                 : SizingMode::StretchFit;
  }
  runningPass.rootHasHeight = heightSizingMode == SizingMode::StretchFit;
  const uint32_t generationCount =
      node->getConfig()->isExperimentalFeatureEnabled(
          ExperimentalFeature::FixFlexBasisFitContent)
      ? currentGenerationCount
      : gCurrentGenerationCount.load(std::memory_order_relaxed);
  if (calculateLayoutInternal(
          node,
          width,
          height,
          ownerDirection,
          widthSizingMode,
          heightSizingMode,
          ownerWidth,
          ownerHeight,
          true,
          LayoutPassReason::kInitial,
          markerData,
          0, // tree root
          generationCount)) {
    node->setPosition(node->getLayout().direction(), ownerWidth, ownerHeight);
    roundLayoutResultsToPixelGrid(node, 0.0f, 0.0f);
  }

  Event::publish<Event::LayoutPassEnd>(node, {&markerData});
}

} // namespace facebook::yoga
