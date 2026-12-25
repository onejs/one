#ifndef PEACH_PAINT_FILTER_OPS_H_
#define PEACH_PAINT_FILTER_OPS_H_

#include "../core/style/filter_recipe.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkMatrix.h"
#include <optional>
#include <string_view>

class SkRuntimeEffect;
class SkColorFilter;

namespace peach_paint {
sk_sp<SkRuntimeEffect> uiMaterialEffect();
}

// a css filter list as image filters, left to right: each op reads the last
// one's output.
namespace peach_filter_ops {

inline double* input() {
  static thread_local double buffer[kMaxOps * kStride];
  return buffer;
}
int readCssFilter(std::string_view source, double* output);

// the op's color matrix; false for an op that is not a color matrix
sk_sp<SkColorFilter> canvasColorFilter(const double* op);
bool colorMatrix(const double* op, float out[20]);
SkRuntimeEffect* backdropBlurNormalizationEffect();

struct DeviceBlurTransform {
  SkMatrix inverse;
  float scaleX;
  float scaleY;
};
std::optional<DeviceBlurTransform> deviceBlurTransform(const SkMatrix& transform);

// the op over `input`, a blur scaled by sx and sy along the axes and
// `laneSigma` standing in for a lane blur; `input` itself when the op draws
// nothing. backdrop blurs normalize edge weights to in-bounds samples.
sk_sp<SkImageFilter> filter(const double* op, sk_sp<SkImageFilter> input, float sx, float sy,
                            double laneSigma, bool backdrop = false);

// the shadow of a shape style's drop: cast from the shape's alpha, and only outside its filled silhouette
sk_sp<SkImageFilter> shapeStyleShadow(const double* op, const sk_sp<SkImageFilter>& shape);

}  // namespace peach_filter_ops

#endif
