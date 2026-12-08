#ifndef PEACH_CORE_STYLE_STYLE_SAMPLE_FIELDS_H_
#define PEACH_CORE_STYLE_STYLE_SAMPLE_FIELDS_H_

#include "style_entries.h"

namespace peach_style_store {

enum StyleSampleFlag : uint32_t {
  SampleResolve = 1,
  SampleColor = 2,
  SampleAuthored = 4,
  SampleSupplemental = 8,
  SampleTruthy = 16,
  SampleShadowPath = 32,
  SampleOwnData = 64,
};

struct StyleSampleField { uint32_t id; uint32_t flags; };
static_assert(sizeof(StyleSampleField) == 2 * sizeof(uint32_t));

inline constexpr StyleSampleField borderSampleFields[] = {
    {field("borderWidth"), SampleResolve | SampleAuthored},
    {field("borderTopWidth"), SampleResolve | SampleAuthored},
    {field("borderRightWidth"), SampleResolve | SampleAuthored},
    {field("borderBottomWidth"), SampleResolve | SampleAuthored},
    {field("borderLeftWidth"), SampleResolve | SampleAuthored},
    {field("borderStartWidth"), SampleResolve | SampleAuthored},
    {field("borderEndWidth"), SampleResolve | SampleAuthored},
    {field("borderRadius"), SampleResolve | SampleAuthored},
    {field("borderTopLeftRadius"), SampleResolve | SampleAuthored},
    {field("borderTopRightRadius"), SampleResolve | SampleAuthored},
    {field("borderBottomRightRadius"), SampleResolve | SampleAuthored},
    {field("borderBottomLeftRadius"), SampleResolve | SampleAuthored},
    {field("borderTopStartRadius"), SampleResolve | SampleAuthored},
    {field("borderTopEndRadius"), SampleResolve | SampleAuthored},
    {field("borderBottomStartRadius"), SampleResolve | SampleAuthored},
    {field("borderBottomEndRadius"), SampleResolve | SampleAuthored},
    {field("borderColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("borderTopColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("borderRightColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("borderBottomColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("borderLeftColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("borderStartColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("borderEndColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("backgroundColor"), SampleResolve | SampleColor | SampleSupplemental},
    {field("writingDirection"), 0},
    {field("borderStyle"), SampleAuthored},
    {field("borderCurve"), SampleAuthored},
    {field("_squircle"), SampleTruthy | SampleAuthored},
    {field("_squircleSmoothing"), SampleAuthored},
    {field("_coreAnimationShadowPath"), SampleShadowPath | SampleSupplemental},
};

inline constexpr StyleSampleField visualSampleFields[] = {
    {field("boxSizing"), SampleResolve | SampleAuthored},
    {field("objectFit"), SampleResolve | SampleAuthored},
    {field("imageRendering"), SampleResolve | SampleAuthored},
    {field("resizeMode"), SampleResolve | SampleAuthored},
    {field("pointerEvents"), SampleResolve | SampleAuthored},
    {field("display"), SampleResolve | SampleAuthored},
    {field("mixBlendMode"), SampleResolve | SampleAuthored},
    {field("isolation"), SampleResolve | SampleAuthored},
    {field("backfaceVisibility"), SampleResolve | SampleAuthored},
    {field("userInterfaceStyle"), SampleResolve | SampleAuthored},
    {field("outlineStyle"), SampleResolve | SampleAuthored},
    {field("outlineWidth"), SampleResolve | SampleAuthored},
    {field("outlineOffset"), SampleResolve | SampleAuthored},
    {field("outlineColor"), SampleResolve | SampleColor | SampleAuthored},
    {field("color"), SampleResolve | SampleColor | SampleAuthored},
};

inline constexpr StyleSampleField shadowSampleFields[] = {
    {field("boxShadow"), SampleAuthored},
    {field("_boxShadow"), SampleAuthored | SampleOwnData},
    {field("_boxShadowOpacity"), SampleAuthored},
    {field("shadowOpacity"), SampleAuthored},
    {field("shadowRadius"), SampleAuthored},
    {field("shadowOffset"), SampleAuthored},
    {field("shadowColor"), SampleAuthored},
    {field("elevation"), SampleAuthored},
};

}  // namespace peach_style_store

#endif
