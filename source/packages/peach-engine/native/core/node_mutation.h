#ifndef PEACH_CORE_NODE_MUTATION_H_
#define PEACH_CORE_NODE_MUTATION_H_

#include "../paint/paint_values.h"

namespace peach_core_scene {
using peach_paint::paintField;

inline int propPaintScope(uint32_t field) {
  switch (field) {
    case paintField("pointerEvents"):
    case paintField("aria-hidden"):
    case paintField("aria-modal"):
    case paintField("accessibilityElementsHidden"):
    case paintField("accessibilityViewIsModal"):
    case paintField("importantForAccessibility"):
    case paintField("accessibilityLabel"):
    case paintField("accessibilityHint"):
    case paintField("accessibilityState"):
    case paintField("accessibilityValue"):
    case paintField("testID"):
    case paintField("__peachScreenDetached"):
    case paintField("_shellControl"):
      return 2;
    default: return 3;
  }
}

inline int stylePaintScope(uint32_t field) {
  switch (field) {
    case paintField("width"):
    case paintField("height"):
    case paintField("minWidth"):
    case paintField("maxWidth"):
    case paintField("minHeight"):
    case paintField("maxHeight"):
    case paintField("top"):
    case paintField("left"):
    case paintField("right"):
    case paintField("bottom"):
      return 1;
    case paintField("padding"):
    case paintField("paddingTop"):
    case paintField("paddingRight"):
    case paintField("paddingBottom"):
    case paintField("paddingLeft"):
    case paintField("paddingHorizontal"):
    case paintField("paddingVertical"):
    case paintField("paddingStart"):
    case paintField("paddingEnd"):
      return 4;
    case paintField("borderRadius"):
    case paintField("borderTopLeftRadius"):
    case paintField("borderTopRightRadius"):
    case paintField("borderBottomLeftRadius"):
    case paintField("borderBottomRightRadius"):
    case paintField("opacity"):
    case paintField("transform"):
    case paintField("pointerEvents"):
    case paintField("zIndex"):
    case paintField("_layoutOnly"):
    case paintField("_sdfDisplacement"):
    case paintField("_liquidGlassSdf"):
    case paintField("_liquidGlassRect"):
    case paintField("_coreAnimationShadowPath"):
    case paintField("__animated"):
    case paintField("__hasAnimatedValue"):
    case paintField("___sootsimAnimatedDrivenKeys"):
    case paintField("___sootsimAnimatedDrivenKeyNames"):
    case paintField("___sootsimAnimatedDrivenLeaseState"):
      return 2;
    default: return 3;
  }
}

inline int opacityPaintShape(double value) {
  return value <= 0 ? 0 : value < 1 ? 1 : value == 1 ? 2 : 3;
}

inline bool pointerEventsBlock(uint32_t field) {
  return field == paintField("none") || field == paintField("box-only");
}

}  // namespace peach_core_scene
#endif
