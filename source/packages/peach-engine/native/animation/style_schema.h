#ifndef PEACH_ANIMATION_STYLE_SCHEMA_H_
#define PEACH_ANIMATION_STYLE_SCHEMA_H_

#include "../paint/paint_values.h"
#include <array>
#include <cstdint>

namespace peach_animation_style {
// react-native@0.83.2 Libraries/Animated/NativeAnimatedAllowlist.js
inline constexpr const char* kColors[] = {
    "backgroundColor", "borderBottomColor", "borderColor", "borderEndColor", "borderLeftColor", "borderRightColor", "borderStartColor", "borderTopColor", "color", "tintColor",
};
inline constexpr const char* kRadii[] = {
    "borderBottomEndRadius", "borderBottomLeftRadius", "borderBottomRightRadius", "borderBottomStartRadius", "borderEndEndRadius", "borderEndStartRadius", "borderRadius", "borderTopEndRadius", "borderTopLeftRadius", "borderTopRightRadius", "borderTopStartRadius", "borderStartEndRadius", "borderStartStartRadius",
};
inline constexpr const char* kPaint[] = {
    "elevation", "opacity", "shadowOpacity", "shadowRadius", "filter", "transform", "zIndex", "scaleX", "scaleY", "translateX", "translateY",
};
inline constexpr const char* kTransform[] = {
    "translateX", "translateY", "scale", "scaleX", "scaleY", "rotate", "rotateX", "rotateY", "rotateZ", "perspective", "skewX", "skewY",
};
inline constexpr const char* kComposite[] = {
    "opacity", "transform",
};
inline constexpr const char* kRecordPreserving[] = {
    "pointerEvents", "_presentationLayerTransform",
};
inline constexpr const char* kFrame[] = {
    "width", "height", "minWidth", "minHeight", "maxWidth", "maxHeight", "top", "right", "bottom", "left", "start", "end",
};
inline constexpr const char* kLivePaint[] = {
    "_scrollPresentationOffsetY", "opacity", "filter", "_filter",
};
inline constexpr const char* kSvg[] = {
    "strokeDasharray", "strokeDashoffset",
};

template<size_t N> constexpr auto fields(const char* const (&keys)[N]) {
  std::array<uint32_t, N> ids{};
  for (size_t i = 0; i < N; ++i) ids[i] = peach_paint::paintField(keys[i]);
  return ids;
}

template<size_t N> inline bool contains(const std::array<uint32_t, N>& ids, uint32_t key) {
  for (const auto id : ids) if (id == key) return true;
  return false;
}

inline bool frame(uint32_t key) {
  return contains(fields(kFrame), key) || contains(fields(kRadii), key);
}

inline bool recordPreserving(uint32_t key) {
  return contains(fields(kComposite), key) || contains(fields(kRecordPreserving), key);
}
}

#endif
