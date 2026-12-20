#include "android_stretch.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkString.h"
#include "include/core/SkSurface.h"
#include "include/core/SkColorSpace.h"
#include "include/effects/SkRuntimeEffect.h"
#include <emscripten/emscripten.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace peach::stretch {
sk_sp<SkRuntimeEffect> effect() {
  static const sk_sp<SkRuntimeEffect> value = SkRuntimeEffect::MakeForShader(SkString(R"stretch(
  uniform shader uContentTexture;

  uniform float uMaxStretchIntensity;

  uniform float uStretchAffectedDistX;
  uniform float uStretchAffectedDistY;

  uniform float uDistanceStretchedX;
  uniform float uDistanceStretchedY;
  uniform float uInverseDistanceStretchedX;
  uniform float uInverseDistanceStretchedY;
  uniform float uDistDiffX;
  uniform float uDistDiffY;

  uniform float uScrollX;
  uniform float uScrollY;

  uniform float uOverscrollX;
  uniform float uOverscrollY;
  uniform float viewportWidth;
  uniform float viewportHeight;

  uniform float uInterpolationStrength;

  float easeIn(float t, float d) {
    return t * d;
  }

  float computeOverscrollStart(
    float inPos,
    float overscroll,
    float uStretchAffectedDist,
    float uInverseStretchAffectedDist,
    float distanceStretched,
    float interpolationStrength
  ) {
    float offsetPos = uStretchAffectedDist - inPos;
    float posBasedVariation = mix(
        1.0, easeIn(offsetPos, uInverseStretchAffectedDist), interpolationStrength);
    float stretchIntensity = overscroll * posBasedVariation;
    return distanceStretched - (offsetPos / (1.0 + stretchIntensity));
  }

  float computeOverscrollEnd(
    float inPos,
    float overscroll,
    float reverseStretchDist,
    float uStretchAffectedDist,
    float uInverseStretchAffectedDist,
    float distanceStretched,
    float interpolationStrength,
    float viewportDimension
  ) {
    float offsetPos = inPos - reverseStretchDist;
    float posBasedVariation = mix(
        1.0, easeIn(offsetPos, uInverseStretchAffectedDist), interpolationStrength);
    float stretchIntensity = (-overscroll) * posBasedVariation;
    return viewportDimension - (distanceStretched - (offsetPos / (1.0 + stretchIntensity)));
  }

  float computeOverscroll(
    float inPos,
    float overscroll,
    float uStretchAffectedDist,
    float uInverseStretchAffectedDist,
    float distanceStretched,
    float distanceDiff,
    float interpolationStrength,
    float viewportDimension
  ) {
    if (overscroll > 0.0) {
      if (inPos <= uStretchAffectedDist) {
        return computeOverscrollStart(
          inPos,
          overscroll,
          uStretchAffectedDist,
          uInverseStretchAffectedDist,
          distanceStretched,
          interpolationStrength
        );
      } else {
        return distanceDiff + inPos;
      }
    } else if (overscroll < 0.0) {
      float stretchAffectedDist = viewportDimension - uStretchAffectedDist;
      if (inPos >= stretchAffectedDist) {
        return computeOverscrollEnd(
          inPos,
          overscroll,
          stretchAffectedDist,
          uStretchAffectedDist,
          uInverseStretchAffectedDist,
          distanceStretched,
          interpolationStrength,
          viewportDimension
        );
      } else {
        return -distanceDiff + inPos;
      }
    } else {
      return inPos;
    }
  }

  vec4 main(vec2 coord) {
    float inU = coord.x;
    float inV = coord.y;
    float outU;
    float outV;

    inU += uScrollX;
    inV += uScrollY;
    outU = computeOverscroll(
        inU,
        uOverscrollX,
        uStretchAffectedDistX,
        uInverseDistanceStretchedX,
        uDistanceStretchedX,
        uDistDiffX,
        uInterpolationStrength,
        viewportWidth
    );
    outV = computeOverscroll(
        inV,
        uOverscrollY,
        uStretchAffectedDistY,
        uInverseDistanceStretchedY,
        uDistanceStretchedY,
        uDistDiffY,
        uInterpolationStrength,
        viewportHeight
    );
    coord.x = outU;
    coord.y = outV;
    return uContentTexture.eval(coord);
  }
)stretch")).effect;
  return value;
}
}

extern "C" void peach_glass_program_capture_push(SkCanvas* source, SkCanvas* target, int preservesOutput);
extern "C" void peach_glass_program_capture_pop();

namespace {
bool draw(SkCanvas* canvas, SkImage* image, double x, double y, double w, double h, double dpr,
          double ox, double oy) {
  const double sx = w / (1 + std::abs(ox)), sy = h / (1 + std::abs(oy));
  const float uniforms[] = {0, static_cast<float>(w), static_cast<float>(h),
      static_cast<float>(sx), static_cast<float>(sy), static_cast<float>(1 / w),
      static_cast<float>(1 / h), static_cast<float>(sx - w), static_cast<float>(sy - h),
      0, 0, static_cast<float>(ox), static_cast<float>(oy), static_cast<float>(w),
      static_cast<float>(h), static_cast<float>(0.7)};
  const SkMatrix local = SkMatrix::Scale(1 / dpr, 1 / dpr);
  sk_sp<SkShader> children[] = {image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
      SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &local)};
  if (!children[0]) return false;
  auto shader = peach::stretch::effect()->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)), children, 1);
  if (!shader) return false;
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setShader(std::move(shader));
  canvas->save();
  canvas->translate(x, y);
  canvas->drawRect(SkRect::MakeXYWH(0, 0, w, h), paint);
  canvas->restore();
  return true;
}
}  // namespace

bool peach::stretch::paint(SkCanvas* canvas, SkSurface* parent, double x, double y, double w, double h, double dpr,
                           double ox, double oy, const std::function<void(SkCanvas*)>& children) {
  if (!canvas || !parent || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h) ||
      !std::isfinite(dpr) || !std::isfinite(ox) || !std::isfinite(oy) ||
      w <= 0 || h <= 0 || dpr <= 0 || (ox == 0 && oy == 0) || !effect()) return false;
  const double scaledW = std::floor(w * dpr + 0.5);
  const double scaledH = std::floor(h * dpr + 0.5);
  if (!std::isfinite(scaledW) || !std::isfinite(scaledH) || scaledW > 16384.0 || scaledH > 16384.0) return false;
  const int width = static_cast<int>(std::max(1.0, scaledW));
  const int height = static_cast<int>(std::max(1.0, scaledH));
  sk_sp<SkSurface> surface = parent->makeSurface(SkImageInfo::Make(
      width, height, parent->imageInfo().colorType(), kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
  if (!surface) return false;
  SkCanvas* offscreen = surface->getCanvas();
  offscreen->clear(SK_ColorTRANSPARENT);
  offscreen->save();
  offscreen->scale(static_cast<float>(dpr), static_cast<float>(dpr));
  offscreen->translate(static_cast<float>(-x), static_cast<float>(-y));
  peach_glass_program_capture_push(canvas, offscreen, 0);
  children(offscreen);
  peach_glass_program_capture_pop();
  offscreen->restore();
  const sk_sp<SkImage> image = surface->makeImageSnapshot();
  return image && draw(canvas, image.get(), x, y, w, h, dpr, ox, oy);
}
