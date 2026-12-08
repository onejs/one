#pragma once

#include "peach_core.h"
#include <array>

namespace peach_node_geometry_queries {
std::array<double, 2> placement(peach_node node, double x, double y);
std::array<double, 2> touchLocalPoint(peach_node node, double x, double y);
struct ScrollIndicatorGeometry {
  std::array<double, 4> frame;
  std::array<double, 2> layout;
  std::array<double, 2> safeArea;
};
ScrollIndicatorGeometry scrollIndicatorGeometry(peach_node node);
enum class Query {
  position = 0, sized = 1, quad = 2, rect = 3, scrollPresentation = 4,
  layout = 5, placement = 6, clip = 7, extent = 8, innerView = 9,
  safeArea = 10, pointHit = 11, hitTestable = 12,
  touchPoint = 16, touchLocalPoint = 17,
  onscreen = 18, presentationShift = 19, scrollIndicatorFrame = 20,
  absolute = 21, windowMeasurement = 22, relativeMeasurement = 23, clientRect = 24,
  keyboardScrollTarget = 25, relativeTranslation = 26, documentPosition = 27,
};
inline constexpr int kClientOpacity = 20;
inline constexpr int kVisibleFrameAccessibility = 1 << 2;
}

namespace peach_visible {
enum TapStrategy { matchedNode, actionableAncestor, actionableDescendant, actionableAtPoint };
struct TapResult { int target, coordinate; TapStrategy strategy; };
TapResult resolveTapTarget(int slot, double geometry, int flags, bool includeUnreachable);
}
