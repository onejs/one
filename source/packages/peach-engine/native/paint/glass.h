#ifndef PEACH_PAINT_GLASS_H_
#define PEACH_PAINT_GLASS_H_

// liquid glass effects, capture surfaces, backdrop cache and per-frame ink.
// glass_program.h executes the authored material parameters at live geometry.

#include "../pointer_lane.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkM44.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTileMode.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkRuntimeEffect.h"
#include "src/core/SkLRUCache.h"
#include "src/shaders/SkImageShader.h"
#if defined(SK_GRAPHITE)
#include "include/gpu/graphite/Image.h"
#endif

#include "continuous_shape.h"
#include "surface_snapshot.h"
#include "glass_cache_policy.h"
#include "../core/js_math.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "damage.h"

extern "C" {
int peach_box_shadow(SkCanvas* canvas, float r, float g, float b, float a, SkMaskFilter* blur,
                     int antiAlias, double squircle, int hole, double x, double y, double w,
                     double h, double tl, double tr, double br, double bl, int alwaysRRect,
                     double sx, double sy, double sw, double sh, double stl, double str,
                     double sbr, double sbl);
void peach_box_clip_padding(SkCanvas* canvas, double x, double y, double w, double h,
                            double tl, double tr, double br, double bl, double squircle,
                            double topBW, double rightBW, double bottomBW, double leftBW);
int peach_box_draw(SkCanvas* canvas, const SkPaint* paint, double x, double y, double w, double h,
                   double tl, double tr, double br, double bl, double squircle);
void peach_box_clip_difference(SkCanvas* canvas, double x, double y, double w, double h,
                               double tl, double tr, double br, double bl, double squircle);
void peach_box_cached_outer_shadow(SkCanvas* canvas, float r, float g, float b, float a,
                                   double squircle, double sigma, double sx, double sy, double sw,
                                   double sh, double stl, double str, double sbr, double sbl,
                                   const SkPixmap* composite, int motion, double divisor);
void peach_box_cached_outer_shadow_elliptical(SkCanvas* canvas, float r, float g, float b, float a,
                                              double sigma, double sx, double sy, double sw,
                                              double sh, double rxtl, double rxtr, double rxbr,
                                              double rxbl, double rytl, double rytr, double rybr,
                                              double rybl, int motion, double strokeWidth = 0);
}

namespace peach_glass {

inline void appendU64(std::string& out, uint64_t value) {
    char buf[24];
    char* end = buf + sizeof(buf);
    char* p = end;
    do {
        *--p = static_cast<char>('0' + (value % 10));
        value /= 10;
    } while (value != 0);
    out.append(p, static_cast<size_t>(end - p));
}

inline void appendInt(std::string& out, int64_t value) {
    uint64_t mag;
    if (value < 0) {
        out.push_back('-');
        mag = static_cast<uint64_t>(-(value + 1)) + 1;
    } else {
        mag = static_cast<uint64_t>(value);
    }
    appendU64(out, mag);
}

constexpr int kUniformCapacity = 512;

inline bool effectOutsideClip(SkCanvas* canvas, double x, double y, double w, double h,
                              double outset = 0) {
    return canvas->quickReject(SkRect::MakeLTRB(x - outset, y - outset,
                                               x + w + outset, y + h + outset));
}

// Math.min and Math.max: a NaN operand wins
inline double jsMin(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    return a < b ? a : b;
}

inline double jsMax(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    return a > b ? a : b;
}

inline sk_sp<SkImage> imageRef(double handle) {
    return sk_ref_sp(peach::lanePointer<SkImage>(handle));
}

// each bilinear tap averages a 2x2 texel square. spread at most 16 per axis across the box.
inline SkRuntimeEffect* boxDownsample() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"box(
uniform shader src;
uniform float2 origin;
uniform float ratio;
uniform float taps;
half4 main(float2 p) {
  float2 c = (p - origin) * ratio;
  float step = ratio / taps;
  float2 first = c - 0.5 * (ratio - step);
  half4 sum = half4(0);
  for (int y = 0; y < 16; y++) {
    if (float(y) >= taps) break;
    for (int x = 0; x < 16; x++) {
      if (float(x) >= taps) break;
      sum += src.eval(first + float2(x, y) * step);
    }
  }
  return sum / half(taps * taps);
}
)box"));
        if (!made) peach_fatal(error.c_str());
        return made;
    }();
    return compiled.get();
}

// a gaussian of sigma up to 2 in one pass, its taps on texel centres
inline SkRuntimeEffect* smallGaussian() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"gauss(
uniform shader src;
uniform float sigma;
half4 main(float2 p) {
  float reach = ceil(3 * sigma);
  float falloff = -0.5 / (sigma * sigma);
  half4 sum = half4(0);
  float total = 0;
  for (int y = -6; y <= 6; y++) {
    if (abs(float(y)) > reach) continue;
    for (int x = -6; x <= 6; x++) {
      if (abs(float(x)) > reach) continue;
      float weight = exp(float(x * x + y * y) * falloff);
      sum += half(weight) * src.eval(p + float2(x, y));
      total += weight;
    }
  }
  return sum / half(total);
}
)gauss"));
        if (!made) peach_fatal(error.c_str());
        return made;
    }();
    return compiled.get();
}

// graphite can pad a capture to a reusable texture size. clamp every tap to the copied pixels.
inline sk_sp<SkShader> glassSample(SkImage* image, SkISize size, SkFilterMode filter,
                                   const SkMatrix* matrix = nullptr) {
    return SkImageShader::MakeSubset(sk_ref_sp(image), SkRect::Make(size), SkTileMode::kClamp,
                                     SkTileMode::kClamp, SkSamplingOptions(filter), matrix);
}

class GlassBlurSurfaces {
public:
    sk_sp<SkImage> captureTenant(SkSurface* parent, int x, int y, int width, int height,
                                SkImage* tenant, double tenantScale) {
        sk_sp<SkSurface> target = scratch(parent, width, height);
        if (!target) return nullptr;
        SkCanvas* canvas = target->getCanvas();
        canvas->clear(SK_ColorTRANSPARENT);
        SkPaint paint;
        canvas->drawImageRect(
                tenant,
                SkRect::MakeXYWH(static_cast<float>(x * tenantScale),
                                 static_cast<float>(y * tenantScale),
                                 static_cast<float>(width * tenantScale),
                                 static_cast<float>(height * tenantScale)),
                SkRect::MakeWH(static_cast<float>(width), static_cast<float>(height)),
                SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint,
                SkCanvas::kFast_SrcRectConstraint);
        return peach_surface_snapshot::take(std::move(target));
    }

    sk_sp<SkImage> draw(SkSurface* parent, SkImage* sharp, SkIRect crop, double sigma, double wide,
                        double scale, double ambientScale, bool dark) {
        sk_sp<SkImage> image = draw(parent, sharp, crop, sigma, scale);
        if (!image || !wide) return image;
        const double wideScale = std::min(scale, 2 / wide);
        const sk_sp<SkImage> tail = draw(parent, sharp, crop, wide, wideScale);
        if (!tail) return nullptr;
        const auto ambient = draw(parent, tail.get(), SkIRect::MakeSize(tail->dimensions()),
                                  2 / ambientScale, ambientScale);
        sk_sp<SkSurface> target = scratch(parent, image->width(), image->height());
        if (!ambient || !target) return nullptr;
        // iOS 27 spreads chroma farther as the backdrop approaches the panel's tint.
        static const auto panelBlend = [] {
            auto [effect, error] = SkRuntimeEffect::MakeForShader(SkString(R"(
uniform shader narrow;
uniform shader wide;
uniform shader backdrop;
uniform float dark;
half4 main(float2 p) {
    half4 a = narrow.eval(p), b = wide.eval(p);
    half4 mean = (a + b) * 0.5;
    const half3 luma = half3(0.2126, 0.7152, 0.0722);
    half3 ambient = backdrop.eval(p).rgb;
    half3 chroma = mean.rgb + (a.rgb - b.rgb) * (0.1 * half(dark) * dot(mean.rgb, luma));
    half y = dot(mix(chroma, ambient, 0.18), luma) - half(dark);
    chroma = mix(chroma, ambient, 0.38 * y * y);
    half3 light = mix(b.rgb, a.rgb, 0.62 + 0.12 * half(dark));
    half level = dot(mix(light, ambient, 0.02 + 0.09 * half(dark)), luma);
    half gain = dark > 0.5 ? 1.0 - 0.15 * level : 0.93 + 0.07 * level;
    mean.rgb = level + (chroma - dot(chroma, luma)) * gain;
    return clamp(mean, 0.0, mean.a);
}
)"));
            if (!effect) peach_fatal(error.c_str());
            return effect;
        }();
        const float ratio = static_cast<float>(scale / wideScale);
        const auto matrix = SkMatrix::Scale(ratio, ratio);
        const auto ambientMatrix = SkMatrix::Scale(ratio / ambientScale, ratio / ambientScale);
        SkRuntimeEffect::ChildPtr layers[] = {
            glassSample(image.get(), image->dimensions(), SkFilterMode::kNearest),
            glassSample(tail.get(), tail->dimensions(), SkFilterMode::kLinear, &matrix),
            glassSample(ambient.get(), ambient->dimensions(), SkFilterMode::kLinear, &ambientMatrix),
        };
        SkPaint paint;
        paint.setBlendMode(SkBlendMode::kSrc);
        const float scheme = dark ? 1.f : 0.f;
        paint.setShader(panelBlend->makeShader(SkData::MakeWithCopy(&scheme, sizeof(scheme)), layers));
        target->getCanvas()->drawPaint(paint);
        return peach_surface_snapshot::take(std::move(target));
    }

    sk_sp<SkImage> draw(SkSurface* parent, SkImage* sharp, SkIRect crop, double sigma, double scale) {
        const int blurW = std::max(1.0, std::ceil(crop.width() * scale));
        const int blurH = std::max(1.0, std::ceil(crop.height() * scale));
        const int edge = static_cast<int>(std::ceil(3 * sigma * scale));
        const int leftPad = crop.left() == 0 ? edge : 0, topPad = crop.top() == 0 ? edge : 0;
        const int rightPad = crop.right() == parent->width() ? edge : 0;
        const int bottomPad = crop.bottom() == parent->height() ? edge : 0;
        const int width = blurW + leftPad + rightPad;
        const int height = blurH + topPad + bottomPad;
        if (width <= 0 || height <= 0) return nullptr;
        const float lowSigma = static_cast<float>(std::max(0.01, sigma * scale));
        // one pass box-filters the crop to the blur resolution and one more
        // blurs it there, reading the box image with clamped edges
        const float ratio = static_cast<float>(1 / scale);
        const float taps = std::clamp(std::ceil(ratio / 2), 1.0f, 16.0f);
        const float uniforms[4] = {static_cast<float>(leftPad), static_cast<float>(topPad), ratio,
                                   taps};
        SkRuntimeEffect::ChildPtr child[] = {glassSample(sharp, crop.size(), SkFilterMode::kLinear)};
        sk_sp<SkShader> source =
                boxDownsample()->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)), child);
        if (!source) return nullptr;
        const SkIRect content = SkIRect::MakeWH(width, height);
#if defined(SK_GRAPHITE)
        SkRuntimeEffectBuilder gaussian(sk_ref_sp(smallGaussian()));
        gaussian.uniform("sigma") = lowSigma;
        sk_sp<SkImageFilter> filter = SkImageFilters::RuntimeShader(
                gaussian, std::ceil(3 * lowSigma), "src",
                SkImageFilters::Crop(SkRect::Make(content), SkTileMode::kClamp,
                                     SkImageFilters::Shader(std::move(source))));
#else
        sk_sp<SkImageFilter> filter = SkImageFilters::Blur(
                lowSigma, lowSigma, SkTileMode::kClamp,
                SkImageFilters::Crop(SkRect::Make(content), SkTileMode::kClamp,
                                     SkImageFilters::Shader(std::move(source))));
#endif
        if (!filter) return nullptr;
        const SkIRect subset = SkIRect::MakeXYWH(leftPad, topPad, blurW, blurH);
        SkIRect out;
        SkIPoint offset;
        sk_sp<SkImage> image;
        const SkIRect bounds = SkIRect::MakeSize(crop.size());
#if defined(SK_GRAPHITE)
        if (auto* recorder = parent->recorder())
            image = SkImages::MakeWithFilter(recorder, sk_ref_sp(sharp), filter.get(), bounds,
                                             subset, &out, &offset);
        else
#endif
            image = SkImages::MakeWithFilter(sk_ref_sp(sharp), filter.get(), bounds, subset,
                                             &out, &offset);
        if (!image) return nullptr;
        if (offset != subset.topLeft() || out.size() != subset.size()) return nullptr;
        if (out == SkIRect::MakeWH(image->width(), image->height())) return image;
        return image->makeSubset(parent->baseRecorder(), out, {});
    }

    sk_sp<SkImage> narrow(SkSurface* parent, SkImage* sharp, SkISize size, SkIRect subset,
                          double sigma) {
        const int x = subset.x(), y = subset.y(), width = subset.width(), height = subset.height();
        const int sigmaKey = static_cast<int>(std::round(std::max(0.0, sigma) * 10));
        const float rounded = static_cast<float>(sigmaKey) / 10.0f;
#if defined(SK_GRAPHITE)
        // small isotropic narrow blurs fit in smallGaussian's [-6,6] 2D kernel in one pass
        // instead of Graphite's 2-pass blur + target composite (3 passes).
        if (rounded <= 2.0f) {
            const float s = std::max(0.01f, rounded);
            sk_sp<SkSurface> target = scratch(parent, width, height);
            if (!target) return nullptr;
            const SkMatrix shift = SkMatrix::Translate(static_cast<float>(-x), static_cast<float>(-y));
            SkRuntimeEffect::ChildPtr child[] = {glassSample(sharp, size, SkFilterMode::kNearest, &shift)};
            sk_sp<SkShader> shader = smallGaussian()->makeShader(
                    SkData::MakeWithCopy(&s, sizeof(s)), child);
            if (shader) {
                SkPaint paint;
                paint.setShader(std::move(shader));
                paint.setBlendMode(SkBlendMode::kSrc);
                target->getCanvas()->drawRect(SkRect::MakeIWH(width, height), paint);
                return peach_surface_snapshot::take(std::move(target));
            }
        }
#endif
        auto filter = blurFilter(rounded, rounded, SkTileMode::kClamp);
        if (!filter) return nullptr;
        const SkIRect bounds = SkIRect::MakeSize(size);
        SkIRect out;
        SkIPoint offset;
        sk_sp<SkImage> image;
#if defined(SK_GRAPHITE)
        if (auto* recorder = parent->recorder())
            image = SkImages::MakeWithFilter(recorder, sk_ref_sp(sharp), filter.get(), bounds,
                                             subset, &out, &offset);
        else
#endif
            image = SkImages::MakeWithFilter(sk_ref_sp(sharp), filter.get(), bounds, subset,
                                             &out, &offset);
        if (image && offset == subset.topLeft() && out.size() == subset.size()) {
            if (out == SkIRect::MakeWH(image->width(), image->height())) return image;
            return image->makeSubset(parent->baseRecorder(), out, {});
        }
        sk_sp<SkSurface> target = scratch(parent, width, height);
        if (!target) return nullptr;
        SkPaint paint;
        paint.setImageFilter(filter);
        SkCanvas* canvas = target->getCanvas();
        canvas->clear(SK_ColorTRANSPARENT);
        canvas->drawImageRect(sharp, SkRect::Make(size), SkRect::Make(size).makeOffset(-x, -y),
                              SkSamplingOptions(), &paint, SkCanvas::kStrict_SrcRectConstraint);
        return peach_surface_snapshot::take(std::move(target));
    }

    sk_sp<SkImageFilter> blurFilter(float x, float y, SkTileMode tile, uint32_t factor = 1) {
        const std::array<uint32_t, 4> key{std::bit_cast<uint32_t>(x), std::bit_cast<uint32_t>(y),
                                          static_cast<uint32_t>(tile), factor};
        if (const auto* cached = filters_.find(key)) return *cached;
        const SkSamplingOptions sampling(SkFilterMode::kLinear, SkMipmapMode::kNone);
        sk_sp<SkImageFilter> input;
        if (factor > 1) {
            const float inverse = 1.0f / factor;
            input = SkImageFilters::MatrixTransform(SkMatrix::Scale(inverse, inverse), sampling,
                                                     nullptr);
        }
        auto filter = SkImageFilters::Blur(x, y, tile, std::move(input));
        if (filter && factor > 1)
            filter = SkImageFilters::MatrixTransform(SkMatrix::Scale(factor, factor), sampling,
                                                      std::move(filter));
        if (filter) filters_.insert(key, filter);
        return filter;
    }

    void clear() { filters_.reset(); }

private:
    // a target drawn once and handed to its image whole: the backend's
    // scratch textures recycle it, and no copy splits a pass
    static sk_sp<SkSurface> scratch(SkSurface* parent, int width, int height) {
        return parent->makeSurface(SkImageInfo::Make(width, height, parent->imageInfo().colorType(),
                                                     kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
    }

    SkLRUCache<std::array<uint32_t, 4>, sk_sp<SkImageFilter>> filters_{96};
};

// canvas.concat of a 3x3 array: the row-major 4x4 CanvasKit upscales it to
// in a Float32Array
inline void concat(SkCanvas* canvas, const double m[9]) {
    const float values[16] = {static_cast<float>(m[0]), static_cast<float>(m[1]), 0,
                              static_cast<float>(m[2]), static_cast<float>(m[3]),
                              static_cast<float>(m[4]), 0, static_cast<float>(m[5]),
                              0, 0, 1, 0,
                              static_cast<float>(m[6]), static_cast<float>(m[7]), 0,
                              static_cast<float>(m[8])};
    canvas->concat(SkM44::RowMajor(values));
}

inline void totalMatrix(SkCanvas* canvas, double out[9]) {
    const SkMatrix total = canvas->getTotalMatrix();
    for (int i = 0; i < 9; i++) out[i] = total.get(i);
}

inline bool invertMatrix(const double m[9], double out[9]) {
    const double det = m[0] * m[4] * m[8] + m[1] * m[5] * m[6] + m[2] * m[3] * m[7] -
                       m[2] * m[4] * m[6] - m[1] * m[3] * m[8] - m[0] * m[5] * m[7];
    if (!(det != 0)) return false;
    const double inverse[9] = {
        (m[4] * m[8] - m[5] * m[7]) / det, (m[2] * m[7] - m[1] * m[8]) / det,
        (m[1] * m[5] - m[2] * m[4]) / det, (m[5] * m[6] - m[3] * m[8]) / det,
        (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
        (m[3] * m[7] - m[4] * m[6]) / det, (m[1] * m[6] - m[0] * m[7]) / det,
        (m[0] * m[4] - m[1] * m[3]) / det};
    std::copy(inverse, inverse + 9, out);
    return true;
}

inline void multiplyMatrices(const double a[9], const double b[9], double out[9]) {
    double product[9];
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++)
            product[row * 3 + col] = a[row * 3] * b[col] + a[row * 3 + 1] * b[3 + col] +
                                     a[row * 3 + 2] * b[6 + col];
    std::copy(product, product + 9, out);
}

// a rect with each corner's own x and y radius: top left, top right, bottom
// right, bottom left
inline SkRRect rrectRadii(double x, double y, double w, double h, const double rx[4],
                          const double ry[4]) {
    const SkRect rect = SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                         static_cast<float>(x + w), static_cast<float>(y + h));
    SkVector radii[4];
    for (int i = 0; i < 4; i++)
        radii[i] = {static_cast<float>(rx[i]), static_cast<float>(ry[i])};
    SkRRect rrect;
    rrect.setRectRadii(rect, radii);
    return rrect;
}

// a box shadow of the material's rounded rect, its footprint clipped out as
// RCTBoxShadow.mm does. v: the top left, top right, bottom right and bottom
// left corner radii, opacity, blur sigma, y offset, spread on each axis and a
// stroke width (0 fills). squircle is the continuous-corner shape, -1 for
// circular arcs.
//
// a mask blur under a scale that differs per axis leaves the gpu's analytic
// rrect blur, and inside an offscreen layer the path it takes instead stalls
// the frame that first draws it. an axis-aligned stretch is drawn instead at
// the geometric mean of the two scales with the shape stretched to match, so
// the blur stays uniform
inline void drawShadow(SkCanvas* canvas, double x, double y, double w, double h,
                       const double* v, double squircle, int motion = 0) {
    const double* radius = v;
    const double offsetY = v[6];
    const double spreadX = v[7];
    const double spreadY = v[8];
    if (squircle >= 0) {
        // a continuous corner keeps one radius per corner, so it draws under
        // the canvas's own scale
        if (v[9] != 0) peach_fatal("a stroked glass shadow takes no continuous corner");
        const double shadowW = w + spreadX * 2;
        const double shadowH = h + spreadY * 2;
        if (!(shadowW > 0 && shadowH > 0)) return;
        double r[4];
        for (int i = 0; i < 4; i++)
            r[i] = jsMax(0, jsMin(jsMin(shadowW, shadowH) / 2, radius[i] + jsMax(spreadX, spreadY)));
        if (v[5] > 0) {
            canvas->save();
            peach_box_clip_difference(canvas, x, y, w, h, radius[0], radius[1], radius[2],
                                      radius[3], squircle);
            peach_box_cached_outer_shadow(canvas, 0, 0, 0, static_cast<float>(v[4]), squircle,
                                          v[5], x - spreadX, y + offsetY - spreadY, shadowW,
                                          shadowH, r[0], r[1], r[2], r[3], nullptr, motion, 0);
            canvas->restore();
            return;
        }
        const sk_sp<SkMaskFilter> blur =
                SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, static_cast<float>(v[5]), true);
        peach_box_shadow(canvas, 0, 0, 0, static_cast<float>(v[4]), blur.get(), 1, squircle, 1,
                         x, y, w, h, radius[0], radius[1], radius[2], radius[3], 0,
                         x - spreadX, y + offsetY - spreadY, shadowW, shadowH, r[0], r[1],
                         r[2], r[3]);
        return;
    }
    SkPaint paint;
    paint.setColor(SkColor4f{0, 0, 0, static_cast<float>(v[4])}, nullptr);
    paint.setMaskFilter(
            SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, static_cast<float>(v[5]), true));
    paint.setAntiAlias(true);
    if (v[9] != 0) {
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(static_cast<float>(v[9]));
    }
    canvas->save();
    double m[9];
    totalMatrix(canvas, m);
    double kx = 1;
    double ky = 1;
    if (m[1] == 0 && m[3] == 0 && m[6] == 0 && m[7] == 0 && m[0] != m[4]) {
        const double mean = std::sqrt(std::fabs(m[0] * m[4]));
        if (mean > 0) {
            kx = std::fabs(m[0]) / mean;
            ky = std::fabs(m[4]) / mean;
            canvas->scale(static_cast<float>(1 / kx), static_cast<float>(1 / ky));
        }
    }
    double clipX[4];
    double clipY[4];
    for (int i = 0; i < 4; i++) {
        clipX[i] = radius[i] * kx;
        clipY[i] = radius[i] * ky;
    }
    canvas->clipRRect(rrectRadii(x * kx, y * ky, w * kx, h * ky, clipX, clipY),
                      SkClipOp::kDifference, true);
    // a spread that swallows the box draws nothing, and the radii fit the box
    const double shadowW = (w + spreadX * 2) * kx;
    const double shadowH = (h + spreadY * 2) * ky;
    if (shadowW > 0 && shadowH > 0) {
        double rx[4];
        double ry[4];
        for (int i = 0; i < 4; i++) {
            rx[i] = jsMax(0, jsMin(shadowW / 2, (radius[i] + spreadX) * kx));
            ry[i] = jsMax(0, jsMin(shadowH / 2, (radius[i] + spreadY) * ky));
        }
        if (v[5] > 0 && (v[9] == 0 || (kx == 1 && ky == 1))) {
            peach_box_cached_outer_shadow_elliptical(
                    canvas, 0, 0, 0, static_cast<float>(v[4]), v[5], (x - spreadX) * kx,
                    (y + offsetY - spreadY) * ky, shadowW, shadowH, rx[0], rx[1], rx[2], rx[3],
                    ry[0], ry[1], ry[2], ry[3], motion, v[9]);
        } else {
            canvas->drawRRect(rrectRadii((x - spreadX) * kx, (y + offsetY - spreadY) * ky, shadowW,
                                         shadowH, rx, ry),
                              paint);
        }
    }
    canvas->restore();
}

// the outer rim: an even ring outside the box, faint along its ends and darkening
// round each corner to its walls. v: the rim width, the wall and end opacities,
// the corner radii and the continuous-corner shape. returns the path draws it made
inline int drawRim(SkCanvas* canvas, double x, double y, double w, double h, const double* v) {
    const double width = v[0];
    const double* radii = v + 3;
    // a continuous corner's curve runs past its radius
    const double reach = std::min(1.3 * *std::max_element(radii, radii + 4) / h, 0.5);
    constexpr float kTurn[] = {0, 0.03f, 0.1f, 0.24f, 0.5f, 1};
    constexpr float kRise[] = {0, 0.29f, 0.45f, 0.61f, 0.78f, 1};
    constexpr int kStops = std::size(kTurn);
    std::array<SkColor4f, 2 * kStops> colors;
    std::array<float, 2 * kStops> at;
    for (int i = 0; i < kStops; ++i) {
        const float alpha = static_cast<float>(v[2] + (v[1] - v[2]) * kRise[i]);
        const float offset = static_cast<float>(kTurn[i] * reach);
        colors[i] = colors[2 * kStops - 1 - i] = {0, 0, 0, alpha};
        at[i] = offset;
        at[2 * kStops - 1 - i] = 1 - offset;
    }
    SkPaint paint;
    paint.setAntiAlias(true);
    const SkGradient fade({{colors.data(), colors.size()}, {at.data(), at.size()},
                           SkTileMode::kClamp, nullptr}, {});
    const SkPoint ends[] = {{0, static_cast<float>(y)}, {0, static_cast<float>(y + h)}};
    paint.setShader(SkShaders::LinearGradient(ends, fade, nullptr));
    canvas->save();
    peach_box_clip_difference(canvas, x, y, w, h, radii[0], radii[1], radii[2], radii[3], v[7]);
    const int draws = peach_box_draw(canvas, &paint, x - width, y - width, w + 2 * width,
                                     h + 2 * width, radii[0] + width, radii[1] + width,
                                     radii[2] + width, radii[3] + width, v[7]);
    canvas->restore();
    return draws;
}

// the style-corner clip the material draws under. v: the corner radii and the
// continuous-corner shape
inline void drawClip(SkCanvas* canvas, double x, double y, double w, double h,
                     const double* v) {
    canvas->save();
    peach_box_clip_padding(canvas, x, y, w, h, v[0], v[1], v[2], v[3], v[4], 0, 0, 0, 0);
}

// the adaptive foreground program and compilation belong to this wasm module.
// javascript supplies the material uniforms and owns its published handle.
inline sk_sp<SkRuntimeEffect> adaptiveForegroundEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"adaptiveink(
uniform float2 iScreenPixelPos;
uniform float2 iForegroundOffset;
uniform float2 iLocalToPixelX;
uniform float2 iLocalToPixelY;
uniform float3 iLightMaterialForeground;
uniform float3 iDarkMaterialForeground;
uniform float iLightAppearance;
uniform shader sharpBg;

half3 sampleBackdrop(float2 sampleCoord) {
  return sharpBg.eval(sampleCoord).rgb;
}

half4 main(float2 fragCoord) {
  float3 transfer = mix(
    iDarkMaterialForeground,
    iLightMaterialForeground,
    iLightAppearance
  );
  float2 pixelCoord =
    iScreenPixelPos +
    iForegroundOffset.x * iLocalToPixelX +
    iForegroundOffset.y * iLocalToPixelY;
  half3 backdrop = sampleBackdrop(pixelCoord);
  half luma = dot(backdrop, half3(0.299, 0.587, 0.114));
  half level = half(transfer.x + transfer.y * float(luma));
  return half4(
    clamp(level + (backdrop - half3(luma)) * half(transfer.z), half3(0.0), half3(1.0)),
    half(1.0)
  );
}
)adaptiveink"));
        if (!made) {
            SkDebugf("peach: the adaptive foreground did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

// immutable material programs and their default compilation belong to this module.
// javascript retains uniforms, shader construction and serialized effect positions.
inline sk_sp<SkRuntimeEffect> materialStateEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"matstate(
uniform float2 iSize;
uniform float2 iScreenPixelPos;
uniform float2 iLocalToPixelX;
uniform float2 iLocalToPixelY;
uniform float iLightAppearance;
uniform float iHasSharedMaterialProbe;
uniform float2 iSharedMaterialProbeSize;
uniform float2 iMaterialSwitchLuma;
uniform float iMaterialFollowsAppearance;
uniform float iElapsedSeconds;
uniform float iDebounceSeconds;
uniform float iTransitionSeconds;
uniform float iThrottleSeconds;
uniform shader sharpBg;
uniform shader materialProbeBg;
uniform shader previousState;

half3 sampleBackdrop(float2 sampleCoord) {
  return sharpBg.eval(sampleCoord).rgb;
}


half4 liquidGlassBackdropScheme(
  float2 size,
  float2 screenPixelPos,
  float2 localToPixelX,
  float2 localToPixelY,
  float lightAppearance
) {
  half3 surfaceTotal = half3(0.0);
  for (int sy = 0; sy < 3; sy++) {
    for (int sx = 0; sx < 3; sx++) {
      float2 grid = float2(float(sx), float(sy)) * 0.3183 + float2(0.1147, 0.2371);
      float2 local = fract(grid) * size;
      if (iHasSharedMaterialProbe > 0.5) {
        surfaceTotal += materialProbeBg.eval(
          fract(grid) * iSharedMaterialProbeSize
        ).rgb;
      } else {
        surfaceTotal += sampleBackdrop(
          screenPixelPos + local.x * localToPixelX + local.y * localToPixelY
        );
      }
    }
  }
  half3 mean = surfaceTotal * half(1.0 / 9.0);
  return half4(mean, half(1.0));
}


float liquidGlassLightScheme(
  half4 surfaceProbe,
  float lightAppearance,
  float2 size,
  float2 switchLuma,
  float followsAppearance
) {
  float probeLuma = float(dot(surfaceProbe.rgb, half3(0.2126, 0.7152, 0.0722)));
  float thickSurface = smoothstep(62.0, 84.0, min(size.x, size.y));
  return max(
    followsAppearance * lightAppearance * max(float(surfaceProbe.a), thickSurface),
    smoothstep(switchLuma.x, switchLuma.y, probeLuma)
  );
}


half4 main(float2 fragCoord) {
  half4 previous = previousState.eval(float2(0.5));
  half4 surfaceProbe = liquidGlassBackdropScheme(
    iSize,
    iScreenPixelPos,
    iLocalToPixelX,
    iLocalToPixelY,
    iLightAppearance
  );
  float desired = step(
    0.5,
    liquidGlassLightScheme(
      surfaceProbe,
      iLightAppearance,
      iSize,
      iMaterialSwitchLuma,
      iMaterialFollowsAppearance
    )
  );

  if (float(previous.a) < 0.5) {
    return half4(half(desired), half(desired), half(0.0), half(1.0));
  }

  float current = float(previous.r);
  float target = step(0.5, float(previous.g));
  float packedTimer = float(previous.b);
  float candidate = packedTimer < 0.5 ? packedTimer * 2.0 : 0.0;
  float targetChanged = 0.0;
  float throttle = max(
    0.0,
    (packedTimer - 0.5) * 2.0 - iElapsedSeconds / iThrottleSeconds
  );

  if (abs(desired - target) < 0.5) {
    candidate = 0.0;
  } else if (throttle <= 0.0) {
    candidate = min(1.0, candidate + iElapsedSeconds / iDebounceSeconds);
    if (candidate >= 0.999) {
      target = desired;
      candidate = 0.0;
      throttle = 1.0;
      targetChanged = 1.0;
    }
  }

  float transitionStep =
    (1.0 - targetChanged) * min(1.0, iElapsedSeconds / iTransitionSeconds);
  current += clamp(target - current, -transitionStep, transitionStep);
  packedTimer = throttle > 0.0 ? 0.5 + 0.5 * throttle : 0.5 * candidate;
  return half4(
    half(current),
    half(target),
    half(packedTimer),
    half(1.0)
  );
}
)matstate"));
        if (!made) {
            SkDebugf("peach: the material state did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

inline sk_sp<SkRuntimeEffect> materialCrossfadeEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"matcrossfade(
uniform shader lightPaint;
uniform shader darkPaint;
uniform float iLightAppearance;

half4 main(float2 fragCoord) {
  return mix(darkPaint.eval(fragCoord), lightPaint.eval(fragCoord), half(iLightAppearance));
}
)matcrossfade"));
        if (!made) {
            SkDebugf("peach: the material crossfade did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

inline sk_sp<SkRuntimeEffect> materialTintEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"mattint(
uniform float4 iLightTint;
uniform float4 iDarkTint;
uniform float iLightAppearance;

half4 main(float2 fragCoord) {
  return half4(mix(
    float4(iDarkTint.rgb * iDarkTint.a, iDarkTint.a),
    float4(iLightTint.rgb * iLightTint.a, iLightTint.a),
    iLightAppearance
  ));
}
)mattint"));
        if (!made) {
            SkDebugf("peach: the material tint did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

// javascript supplies uniforms and children; this module owns the program.
inline sk_sp<SkRuntimeEffect> containerBodyEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"glassprogram(
uniform float2 iSize;
uniform float iRadius;
uniform float4 iGlassColor;
uniform float4 iDarkGlassColor;
uniform float iBodyOpacity;
uniform float iThickness;
uniform float2 iLightDir;
uniform float iLightIntensity;
uniform float iAmbientStrength;
uniform float iEdgeAmbient;
uniform float iPixelsPerPoint;

const float LIQUID_GLASS_DEFAULT_EDGE_AMBIENT = 0.1;
float liquidGlassEdgeFade(float progress) {
return 1.0 - smoothstep(0.0, 0.65, progress);
}
float liquidGlassLightAxisAlignment(float2 lightSign) {
return abs(abs(lightSign.x) - abs(lightSign.y));
}
float liquidGlassEdgeAmbient(float2 surfaceNormal, float2 lightDir, float edgeAmbient) {
float2 lightAxis = lightDir / max(length(lightDir), 0.0001);
float2 lightSign = lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float parallel = 1.0 - abs(dot(surfaceNormal, lightAxis));
return edgeAmbient * mix(1.0, parallel, liquidGlassLightAxisAlignment(lightSign));
}
float2 liquidGlassEdgeHighlights(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir
) {
float2 uv = clamp(localCoord / size, float2(0.0), float2(1.0));
float2 lightCorner = step(float2(0.0), lightDir);
float2 lightSign =
lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float2 cornerProgress = mix(uv, float2(1.0) - uv, lightCorner);
float2 keyProgress = cornerProgress * abs(lightSign);
float axisAligned = liquidGlassLightAxisAlignment(lightSign);
float facingStart = mix(0.15, 0.58, axisAligned);
float facingEnd = mix(0.65, 1.0, axisAligned);
float2 keyFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
surfaceNormal * lightSign
);
float2 kickFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
-surfaceNormal * lightSign
);
float keyHighlight = max(
keyFacing.y * liquidGlassEdgeFade(keyProgress.x),
keyFacing.x * liquidGlassEdgeFade(keyProgress.y)
);
float2 kickProgress = (float2(1.0) - cornerProgress) * abs(lightSign);
float kickHighlight = max(
kickFacing.y * liquidGlassEdgeFade(kickProgress.x),
kickFacing.x * liquidGlassEdgeFade(kickProgress.y)
);
return float2(keyHighlight, kickHighlight);
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float keyIntensity,
float kickIntensity,
float edgeAmbient
) {
if (keyIntensity == 0.0 && kickIntensity == 0.0 && edgeAmbient == 0.0) return 0.0;
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * keyIntensity + highlights.y * kickIntensity;
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float lightIntensity,
float edgeAmbient
) {
if (lightIntensity == 0.0 && edgeAmbient == 0.0) return 0.0;
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * lightIntensity + highlights.y * lightIntensity * 0.3;
}
float liquidGlassClearRimOpacity(
float distanceFromEdge, float pixelWidth, float lightAppearance
) {
float distance = clamp(distanceFromEdge, 0.0, 1.0);
float coverage = clamp((1.0 - distanceFromEdge) / pixelWidth + 0.5, 0.0, 1.0);
return mix(0.145, 0.64, lightAppearance) * (1.0 - 0.7 * distance) * coverage;
}
float liquidGlassBorderMask(float distanceFromEdge, float pixelWidth) {
return 1.0 - smoothstep(
0.0,
2.0 * pixelWidth,
distanceFromEdge - 1.35 * pixelWidth
);
}

const float kNormalThreshold      = 0.01;
const float kRimBaseOpacity       = 0.4;
const float kRimSpecularMix       = 0.6;
const float kRimAlphaBase         = 0.8;
const float kRimAlphaSpecular     = 0.5;
const float kBodyAmbientBoost     = 0.1;
const float kCompositeRimAlpha    = 0.8;
const float kMinRimVisibility     = 0.5;
const float kRimIntensityScale    = 0.6;
const float kBodyIntensityScale   = 0.15;
const float kThicknessReference   = 10.0;
const float kThicknessRimBoost    = 0.15;
float rrectSDF(float2 p, float2 b, float r) {
float shortest = min(b.x, b.y);
r = min(r, shortest);
float2 q = abs(p) - b + float2(r);
return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}
half4 main(float2 fragCoord) {
float2 halfSize = iSize * 0.5;
float2 localCoord = fragCoord;
float2 q = abs(localCoord - halfSize) - halfSize + float2(iRadius);
float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - iRadius;
float smoothing = 1.0 / max(iPixelsPerPoint, 0.001);
float mask = 1.0 - smoothstep(-smoothing, smoothing, dist);
if (mask <= 0.0) {
return half4(0.0);
}
float2 innerHalfSize = halfSize - float2(iRadius);
float2 p = localCoord - halfSize;
float2 closest = clamp(p, -innerHalfSize, innerHalfSize);
float2 grad = p - closest;
float2 surfaceNormal = (length(grad) > kNormalThreshold) ? normalize(grad) : float2(0.0);
float borderMask = liquidGlassBorderMask(abs(dist), smoothing);
float uThickness = iThickness * kThicknessReference;
float thicknessNorm = uThickness / kThicknessReference;
float edgeBrightness = liquidGlassRimBrightness(
surfaceNormal,
localCoord,
iSize,
iLightDir,
iLightIntensity,
iEdgeAmbient
);
float bodyIntensityBoost = kBodyAmbientBoost * (1.0 + iLightIntensity * kBodyIntensityScale);
half3 lightBodyColor =
half3(iGlassColor.rgb) * half((iAmbientStrength + bodyIntensityBoost) * iBodyOpacity);
half3 darkBodyColor =
half3(iDarkGlassColor.rgb) * half((iAmbientStrength * 0.72 + bodyIntensityBoost * 0.55) * iBodyOpacity);
half3 bodyColor = mix(darkBodyColor, lightBodyColor, half(0.64));
float bodyAlpha = max(iGlassColor.a, iDarkGlassColor.a * 0.85) * mask * iBodyOpacity;
float thicknessOffset = (uThickness - kThicknessReference) / kThicknessReference;
float totalSpecular = max(0.0, edgeBrightness - 0.1);
float rimBaseWithIntensity = max(kMinRimVisibility, kRimBaseOpacity * iLightIntensity * kRimIntensityScale);
float rimBrightness = rimBaseWithIntensity + thicknessOffset * 0.10;
half3 rimColorBase = half3(1.0) * half(rimBrightness + totalSpecular * kRimSpecularMix);
)glassprogram"
// boost for glass look
R"glassprogram(
float rimAlphaBase = kRimAlphaBase * 1.5;
rimAlphaBase += totalSpecular * kRimAlphaSpecular;
rimAlphaBase *= (1.0 + thicknessOffset * kThicknessRimBoost);
rimAlphaBase *= borderMask;
rimAlphaBase = clamp(rimAlphaBase, 0.0, 1.0);
half3 finalColor = mix(bodyColor, rimColorBase, half(rimAlphaBase));
float finalAlpha = max(bodyAlpha, rimAlphaBase * kCompositeRimAlpha);
const half3 LUMA = half3(0.299, 0.587, 0.114);
half luminance = dot(finalColor, LUMA);
finalColor = mix(half3(luminance), finalColor, half(1.2));
finalColor = clamp(finalColor, half3(0.0), half3(1.0));
return half4(finalColor * half(finalAlpha), half(finalAlpha));
}
)glassprogram"));
        if (!made) {
            SkDebugf("peach: containerBodyEffect did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

// javascript supplies uniforms and children; this module owns the program.
inline sk_sp<SkRuntimeEffect> containerEdgeEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"glassprogram(
uniform float2 iSize;
uniform float iRadius;
uniform float2 iLightDir;
uniform float iLightIntensity;
uniform float iOpacity;
uniform float iPixelsPerPoint;
uniform float iDevicePixelsPerPoint;


const float LIQUID_GLASS_DEFAULT_EDGE_AMBIENT = 0.1;
float liquidGlassEdgeFade(float progress) {
return 1.0 - smoothstep(0.0, 0.65, progress);
}
float liquidGlassLightAxisAlignment(float2 lightSign) {
return abs(abs(lightSign.x) - abs(lightSign.y));
}
float liquidGlassEdgeAmbient(float2 surfaceNormal, float2 lightDir, float edgeAmbient) {
float2 lightAxis = lightDir / max(length(lightDir), 0.0001);
float2 lightSign = lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float parallel = 1.0 - abs(dot(surfaceNormal, lightAxis));
return edgeAmbient * mix(1.0, parallel, liquidGlassLightAxisAlignment(lightSign));
}
float2 liquidGlassEdgeHighlights(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir
) {
float2 uv = clamp(localCoord / size, float2(0.0), float2(1.0));
float2 lightCorner = step(float2(0.0), lightDir);
float2 lightSign =
lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float2 cornerProgress = mix(uv, float2(1.0) - uv, lightCorner);
float2 keyProgress = cornerProgress * abs(lightSign);
float axisAligned = liquidGlassLightAxisAlignment(lightSign);
float facingStart = mix(0.15, 0.58, axisAligned);
float facingEnd = mix(0.65, 1.0, axisAligned);
float2 keyFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
surfaceNormal * lightSign
);
float2 kickFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
-surfaceNormal * lightSign
);
float keyHighlight = max(
keyFacing.y * liquidGlassEdgeFade(keyProgress.x),
keyFacing.x * liquidGlassEdgeFade(keyProgress.y)
);
float2 kickProgress = (float2(1.0) - cornerProgress) * abs(lightSign);
float kickHighlight = max(
kickFacing.y * liquidGlassEdgeFade(kickProgress.x),
kickFacing.x * liquidGlassEdgeFade(kickProgress.y)
);
return float2(keyHighlight, kickHighlight);
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float keyIntensity,
float kickIntensity,
float edgeAmbient
) {
if (keyIntensity == 0.0 && kickIntensity == 0.0 && edgeAmbient == 0.0) return 0.0;
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * keyIntensity + highlights.y * kickIntensity;
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float lightIntensity,
float edgeAmbient
) {
if (lightIntensity == 0.0 && edgeAmbient == 0.0) return 0.0;
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * lightIntensity + highlights.y * lightIntensity * 0.3;
}
float liquidGlassClearRimOpacity(
float distanceFromEdge, float pixelWidth, float lightAppearance
) {
float distance = clamp(distanceFromEdge, 0.0, 1.0);
float coverage = clamp((1.0 - distanceFromEdge) / pixelWidth + 0.5, 0.0, 1.0);
return mix(0.145, 0.64, lightAppearance) * (1.0 - 0.7 * distance) * coverage;
}
float liquidGlassBorderMask(float distanceFromEdge, float pixelWidth) {
return 1.0 - smoothstep(
0.0,
2.0 * pixelWidth,
distanceFromEdge - 1.35 * pixelWidth
);
}


half4 main(float2 fragCoord) {
  float2 halfSize = iSize * 0.5;
  float2 q = abs(fragCoord - halfSize) - halfSize + float2(iRadius);
  float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - iRadius;
  float pixelWidth = 1.0 / max(iPixelsPerPoint, 0.001);
  float devicePixelWidth = 1.0 / max(iDevicePixelsPerPoint, 0.001);
  float mask = 1.0 - smoothstep(-pixelWidth, pixelWidth, dist);
  if (mask <= 0.0) return half4(0.0);

  float2 innerHalfSize = halfSize - float2(iRadius);
  float2 p = fragCoord - halfSize;
  float2 closest = clamp(p, -innerHalfSize, innerHalfSize);
  float2 toEdge = p - closest;
  float edgeLen = length(toEdge);
  float2 surfaceNormal =
      (edgeLen > 0.001) ? normalize(toEdge) : float2(0.0);
  float distFromEdge = abs(dist);
  float borderMask = liquidGlassBorderMask(distFromEdge, devicePixelWidth);
  float rimBrightness = liquidGlassRimBrightness(
    surfaceNormal,
    fragCoord,
    iSize,
    iLightDir,
    iLightIntensity,
    LIQUID_GLASS_DEFAULT_EDGE_AMBIENT
  );
  float alpha = mask * borderMask * rimBrightness * 0.5 * iOpacity;
  return half4(half3(alpha), half(alpha));
}
)glassprogram"));
        if (!made) {
            SkDebugf("peach: containerEdgeEffect did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

// javascript supplies uniforms and children; this module owns the program.
inline sk_sp<SkRuntimeEffect> refractionLensEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(
            std::string(peach_uikit_glass::kContinuousSdf) + R"glassprogram(

uniform shader bg;
uniform shader sharpBg;
uniform shader materialProbeBg;
uniform shader narrowBg;
uniform float2 iSize;
uniform float iRadius;
uniform float4 iCornerRadii;
uniform float4 iGlassColor;
uniform float4 iDarkGlassColor;
uniform float iBodyOpacity;
uniform float iThickness;
uniform float2 iLightDir;
uniform float iLightIntensity;
uniform float iAmbientStrength;
uniform float iInteractionIntensity;
uniform float iChromaticAberration;
uniform float iRefractionInset;
uniform float iLensStrength;
uniform float iRefractionExponent;
uniform float iMagnification;
uniform float2 iMagnifyCentre;
uniform float2 iScreenPixelPos;
uniform float2 iImgSize;
uniform float2 iLocalToPixelX;
uniform float2 iLocalToPixelY;
uniform float iPixelsPerPoint;
uniform float2 iVisibleMin;
uniform float2 iVisibleMax;
uniform float iVibrancy;
uniform float iCapturePadding;
uniform float iAdaptiveContrast;
uniform float iLightAppearance;
uniform float iMeasuredTransfer;
uniform float iEdgeAmbient;
uniform float4 iGlassColorDark;
uniform float4 iDarkGlassColorDark;
uniform float4 iSurfaceTint;
uniform float4 iBodyTint;
uniform float iHasSharedMaterialProbe;
uniform float2 iSharedMaterialProbeSize;
uniform float2 iBodyLift;
uniform float iVibrancyRec709;
uniform float4 iRimLighting;
uniform float iRimWidth;
uniform float4 iBevelShade;
uniform float iRimChroma;
uniform float2 iLobeBody;
uniform float2 iLobeEnd;
uniform float4 iLobeTop;
uniform float iContinuousCorners;
uniform float4 iContourRing;
uniform float iContourSlope;
uniform float2 iContourKnee;
uniform float4 iContourHighlight;
uniform float2 iContourHighlightAxis;
uniform float2 iRefractionSampleOffset;
uniform float4 iLensOptics;
uniform float iReflectionPersistence;
uniform float iReflectionDirection;
uniform float iReflectionOpacity;
uniform float iDarkContextLean;
uniform float iDetailLift;
uniform float3 iTintBody;
uniform float3 iAccessLight;
uniform float3 iAccessDark;
uniform float iAccessBody;
uniform float2 iBodyLiftOutside;
uniform float4 iBodyLiftExcludedRect;
uniform float iBodyLiftExcludedRadius;
uniform float2 iBodyLiftExcludedScale;
uniform float3 iRimFold;
uniform float2 iBodyLiftChroma;
uniform float4 iBodyCurve;
uniform float2 iBodyCurveChroma;
uniform float4 iBodyCurveRim;
uniform float4 iBodyCurveRimShape;
uniform float4 iBodyCurveRimRamp;
uniform float4 iBodyCurveRimWrap;
uniform float2 iRefractionAnisotropy;
uniform float iRefractionZone;
uniform float iRefractionSharpShare;
uniform float4 iSoftFold;
uniform float4 iTintShade;
uniform float iMergeCount;
uniform float iMergeSpacing;
uniform float4 iMergeRect[8];
uniform float4 iMergeInfo[8];
uniform float4 iMergeContour[3];


float cornerRadiusAt(float2 p) {
  return p.x < 0.0 ? (p.y < 0.0 ? iCornerRadii.x : iCornerRadii.w)
    : (p.y < 0.0 ? iCornerRadii.y : iCornerRadii.z);
}


const float LIQUID_GLASS_DEFAULT_EDGE_AMBIENT = 0.1;
float liquidGlassEdgeFade(float progress) {
return 1.0 - smoothstep(0.0, 0.65, progress);
}
float liquidGlassLightAxisAlignment(float2 lightSign) {
return abs(abs(lightSign.x) - abs(lightSign.y));
}
float liquidGlassEdgeAmbient(float2 surfaceNormal, float2 lightDir, float edgeAmbient) {
float2 lightAxis = lightDir / max(length(lightDir), 0.0001);
float2 lightSign = lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float parallel = 1.0 - abs(dot(surfaceNormal, lightAxis));
return edgeAmbient * mix(1.0, parallel, liquidGlassLightAxisAlignment(lightSign));
}
float2 liquidGlassEdgeHighlights(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir
) {
float2 uv = clamp(localCoord / size, float2(0.0), float2(1.0));
float2 lightCorner = step(float2(0.0), lightDir);
float2 lightSign =
lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float2 cornerProgress = mix(uv, float2(1.0) - uv, lightCorner);
float2 keyProgress = cornerProgress * abs(lightSign);
float axisAligned = liquidGlassLightAxisAlignment(lightSign);
float facingStart = mix(0.15, 0.58, axisAligned);
float facingEnd = mix(0.65, 1.0, axisAligned);
float2 keyFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
surfaceNormal * lightSign
);
float2 kickFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
-surfaceNormal * lightSign
);
float keyHighlight = max(
keyFacing.y * liquidGlassEdgeFade(keyProgress.x),
keyFacing.x * liquidGlassEdgeFade(keyProgress.y)
);
float2 kickProgress = (float2(1.0) - cornerProgress) * abs(lightSign);
float kickHighlight = max(
kickFacing.y * liquidGlassEdgeFade(kickProgress.x),
kickFacing.x * liquidGlassEdgeFade(kickProgress.y)
);
return float2(keyHighlight, kickHighlight);
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float keyIntensity,
float kickIntensity,
float edgeAmbient
) {
if (keyIntensity == 0.0 && kickIntensity == 0.0 && edgeAmbient == 0.0) return 0.0;
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * keyIntensity + highlights.y * kickIntensity;
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float lightIntensity,
float edgeAmbient
) {
if (lightIntensity == 0.0 && edgeAmbient == 0.0) return 0.0;
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * lightIntensity + highlights.y * lightIntensity * 0.3;
}
float liquidGlassClearRimOpacity(
float distanceFromEdge, float pixelWidth, float lightAppearance
) {
float distance = clamp(distanceFromEdge, 0.0, 1.0);
float coverage = clamp((1.0 - distanceFromEdge) / pixelWidth + 0.5, 0.0, 1.0);
return mix(0.145, 0.64, lightAppearance) * (1.0 - 0.7 * distance) * coverage;
}
float liquidGlassBorderMask(float distanceFromEdge, float pixelWidth) {
return 1.0 - smoothstep(
0.0,
2.0 * pixelWidth,
distanceFromEdge - 1.35 * pixelWidth
);
}


half3 sampleBackdrop(float2 sampleCoord) {
  float2 outsideVec = max(max(iVisibleMin - sampleCoord, sampleCoord - iVisibleMax), float2(0.0));
  float outsideDist = length(outsideVec);
  half3 sampled = bg.eval(sampleCoord).rgb;
  if (outsideDist <= 0.0) {
    return sampled;
  }

  float outsideWeight = 1.0 - smoothstep(0.0, max(iCapturePadding, 1.0), outsideDist) * 0.65;
  half3 clamped = bg.eval(clamp(sampleCoord, iVisibleMin, iVisibleMax)).rgb;
  return mix(clamped, sampled, half(outsideWeight));
}


half4 liquidGlassBackdropScheme(
  float2 size,
  float2 screenPixelPos,
  float2 localToPixelX,
  float2 localToPixelY,
  float lightAppearance
) {
  half3 surfaceTotal = half3(0.0);
  for (int sy = 0; sy < 3; sy++) {
    for (int sx = 0; sx < 3; sx++) {
      float2 grid = float2(float(sx), float(sy)) * 0.3183 + float2(0.1147, 0.2371);
      float2 local = fract(grid) * size;
      if (iHasSharedMaterialProbe > 0.5) {
        surfaceTotal += materialProbeBg.eval(
          fract(grid) * iSharedMaterialProbeSize
        ).rgb;
      } else {
        surfaceTotal += sampleBackdrop(
          screenPixelPos + local.x * localToPixelX + local.y * localToPixelY
        );
      }
    }
  }
  half3 mean = surfaceTotal * half(1.0 / 9.0);
  return half4(mean, half(1.0));
}


half4 main(float2 fragCoord) {
  float2 halfSize = iSize * 0.5;
  float2 localCoord = fragCoord;

  float cornerR = cornerRadiusAt(localCoord - halfSize);
  float2 q = abs(localCoord - halfSize) - halfSize + float2(cornerR);
  float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - cornerR;
  float3 continuousShape = float3(dist, 0, 0);
  if (iContinuousCorners > 0.5) {
    continuousShape = continuousShapeSdf(localCoord - halfSize, halfSize, cornerR);
    dist = continuousShape.x;
  }
  float pixelWidth = 1.0 / max(iPixelsPerPoint, 0.001);
  float mask = 1.0 - smoothstep(-0.5 * pixelWidth, 0.5 * pixelWidth, dist);
  if (mask <= 0.0) return half4(0.0);

  float2 innerHalfSize = halfSize - float2(cornerR);
  float2 p = localCoord - halfSize;
  float2 closest = clamp(p, -innerHalfSize, innerHalfSize);
  float2 toEdge = p - closest;
  float edgeLen = length(toEdge);
  float2 surfaceNormal = (edgeLen > 0.001) ? normalize(toEdge) : float2(0.0);
  if (iContinuousCorners > 0.5) surfaceNormal = continuousShape.yz;

  float lightScheme = iLightAppearance;
  float distFromEdge = abs(dist);
  float edgeZone = iRefractionZone;
  float edgeInfluence = smoothstep(edgeZone, 0.0, distFromEdge);
  float refractionFeather = min(iRefractionZone, 12.0);
  float refractionVisible = 1.0 - smoothstep(
    iRefractionInset,
    iRefractionInset + refractionFeather,
    distFromEdge
  );
  float edgeSq =
      pow(edgeInfluence, max(iRefractionExponent, 0.25031)) * refractionVisible;
  float2 magnifyShift = (localCoord - iMagnifyCentre) * (1.0 - 1.0 / max(iMagnification, 0.01));
  float2 pixelCoord =
      iScreenPixelPos + fragCoord.x * iLocalToPixelX + fragCoord.y * iLocalToPixelY -
      (magnifyShift.x * iLocalToPixelX + magnifyShift.y * iLocalToPixelY);
  float foldMix = 0.0;
  float reflectMix = 0.0;
  half3 bgColor;
)glassprogram"
  // an inward fold reflects color from outside the panel across the refracted image.
R"glassprogram(
  const half3 LUMA709 = half3(0.2126, 0.7152, 0.0722);
  half bendLight = 0.0;
  bool inward = iRimFold.x < 0.0 && iRimFold.y > 0.0;
  if (inward && distFromEdge < 36.0) {
    float axis = abs(surfaceNormal.y);
    float2 relative = (halfSize - localCoord) / max(halfSize, float2(1.0));
    float2 tangent = float2(-surfaceNormal.y, surfaceNormal.x);
    float along = dot(relative, tangent);
    float edge = 1.0 - smoothstep(0.0, 14.0, distFromEdge);
    float slide = along * abs(along) * (5.0 + 11.0 * lightScheme) * edge;
    float2 shifted = pixelCoord + slide * (tangent.x * iLocalToPixelX + tangent.y * iLocalToPixelY);
    bgColor = sampleBackdrop(shifted);
    float band = iRimFold.y * (1.0 + 0.35 * lightScheme);
    float2 offset = surfaceNormal.x * iLocalToPixelX + surfaceNormal.y * iLocalToPixelY;
    if (distFromEdge < band) {
      float t = distFromEdge / band;
      float pull = iRimFold.x * (1.0 - sqrt(t * (2.0 - t)));
      float side = (1.0 - axis) * (1.0 - (1.0 - lightScheme) * smoothstep(0.15, 0.7, dot(bgColor, LUMA709)));
      float strength = 1.0 - 0.5 * side;
      half3 folded = sampleBackdrop(shifted + pull * strength * offset);
      half contrast = abs(dot(folded - bgColor, LUMA709));
      bendLight = contrast * half(0.13 * axis * lightScheme * (1.0 - smoothstep(0.0, 0.65, t)));
      bgColor = mix(bgColor, folded, half((iRimFold.z + t * (0.2 - 0.36 * lightScheme)) * strength));
    }
    half3 reflection = bg.eval(shifted + (36.0 + 36.0 * axis) * offset).rgb - bgColor;
    half amount = lightScheme > 0.5 ? half(0.14) : half(0.2) * (1.0 - dot(bgColor, LUMA709));
    bgColor += (reflection - dot(reflection, LUMA709)) * amount *
        half(mix(0.5 * (1.0 - lightScheme), 1.0, axis) * (1.0 - smoothstep(0.0, 36.0, distFromEdge)));
  } else if (inward || (iLensStrength == 0.0 && iChromaticAberration == 0.0 &&
      iRimFold.y == 0.0 && iReflectionPersistence == 0.0 &&
      iRefractionSampleOffset == float2(0.0))) {
    bgColor = sampleBackdrop(pixelCoord);
  } else {
    float strength = iInteractionIntensity * refractionVisible * iLensStrength;

    float refScale = min(iSize.x, iSize.y) * 0.05;

    float2 refractOffset =
        surfaceNormal * edgeSq * strength * refScale * 0.82 * iLensOptics.x;
    refractOffset *= iRefractionAnisotropy;
    float refractionSampleShift =
        edgeInfluence * smoothstep(0.0, 0.5, surfaceNormal.x);
    foldMix = 0.0;
    if (iRimFold.y > 0.0) {
      float foldAxis = smoothstep(0.15, 0.62, abs(surfaceNormal.y));
      float foldBand = iRimFold.y * foldAxis;
      float foldT = (foldBand > 0.0)
          ? 1.0 - smoothstep(0.0, foldBand, distFromEdge)
          : 0.0;
      foldMix = pow(foldT, max(iRimFold.z, 0.1));
      float foldPull = foldMix * iRimFold.x * foldAxis * iInteractionIntensity;
      refractOffset = refractOffset * (1.0 - foldT) * (1.0 - foldT) -
          surfaceNormal * foldPull;
      foldMix = clamp(foldPull / max(iRimFold.x, 0.001), 0.0, 1.0);
      refractionSampleShift = 0.0;
    }
    float2 refractedPixel = pixelCoord +
        ((iRefractionSampleOffset.x * refractionSampleShift - refractOffset.x) * iLocalToPixelX +
         (iRefractionSampleOffset.y * refractionSampleShift - refractOffset.y) * iLocalToPixelY);

    float2 reflectOffset = surfaceNormal * edgeSq * strength * refScale * 1.16;
    reflectOffset.x *= 1.3 * iLensOptics.y;
    float2 reflectedPixel = pixelCoord +
        iReflectionDirection *
        (reflectOffset.x * iLocalToPixelX + reflectOffset.y * iLocalToPixelY);

    float reflectionPresence = mix(
        min(1.0, strength), 1.0, iReflectionPersistence
    );
    reflectMix =
        smoothstep(0.18, iLensOptics.z, edgeInfluence) *
        reflectionPresence * iReflectionOpacity;

    float2 chromShift = surfaceNormal * edgeSq * iChromaticAberration;
    chromShift.x *= 1.4;
    chromShift = chromShift.x * iLocalToPixelX + chromShift.y * iLocalToPixelY;

    float2 foldChromShift = surfaceNormal * foldMix * iChromaticAberration;
    foldChromShift.x *= 1.4;
    foldChromShift = foldChromShift.x * iLocalToPixelX + foldChromShift.y * iLocalToPixelY;
)glassprogram"
    // zero dispersion uses the same sample for all three channels.
R"glassprogram(
    half3 refractColor = iChromaticAberration == 0.0
      ? sampleBackdrop(refractedPixel)
      : half3(
          sampleBackdrop(refractedPixel + foldChromShift).r,
          sampleBackdrop(refractedPixel).g,
          sampleBackdrop(refractedPixel - foldChromShift).b
        );
    if (foldMix > 0.0) {
      float2 foldTangent = float2(-surfaceNormal.y, surfaceNormal.x) * foldMix * iRimFold.x * 0.6;
      float2 foldTangentPx = foldTangent.x * iLocalToPixelX + foldTangent.y * iLocalToPixelY;
      for (int i = 1; i <= 2; i++) {
        float2 o = foldTangentPx * (float(i) * 0.5);
        refractColor += half3(
          sampleBackdrop(refractedPixel + o + foldChromShift).r,
          sampleBackdrop(refractedPixel + o).g,
          sampleBackdrop(refractedPixel + o - foldChromShift).b
        );
        refractColor += half3(
          sampleBackdrop(refractedPixel - o + foldChromShift).r,
          sampleBackdrop(refractedPixel - o).g,
          sampleBackdrop(refractedPixel - o - foldChromShift).b
        );
      }
      refractColor /= 5.0;
    }

    half3 reflectColor;
    if (iChromaticAberration == 0.0) {
      reflectColor = mix(
        sampleBackdrop(reflectedPixel), sharpBg.eval(reflectedPixel).rgb, half(iLensOptics.w)
      );
    } else {
    half3 sharpReflR = sharpBg.eval(reflectedPixel + chromShift).rgb;
    half3 sharpReflG = sharpBg.eval(reflectedPixel).rgb;
    half3 sharpReflB = sharpBg.eval(reflectedPixel - chromShift).rgb;
    half3 reflR = mix(
        sampleBackdrop(reflectedPixel + chromShift),
        sharpReflR,
        half(iLensOptics.w)
    );
    half3 reflG = mix(
        sampleBackdrop(reflectedPixel),
        sharpReflG,
        half(iLensOptics.w)
    );
    half3 reflB = mix(
        sampleBackdrop(reflectedPixel - chromShift),
        sharpReflB,
        half(iLensOptics.w)
    );
    reflectColor = half3(reflR.r, reflG.g, reflB.b);
    }

    bgColor = mix(refractColor, reflectColor, half(reflectMix));
  }
  half3 sharpColor = sharpBg.eval(pixelCoord).rgb;
  bgColor = mix(
    bgColor,
    sharpColor,
    half(edgeSq * iRefractionSharpShare / max(iRefractionExponent, 1.0))
  );
  float rimBrightness = liquidGlassRimBrightness(
    surfaceNormal,
    localCoord,
    iSize,
    iLightDir,
    iLightIntensity,
    iEdgeAmbient
  );

  float fresnel = pow(length((localCoord - halfSize) / halfSize), 2.0) * 0.25;

  float borderMask = liquidGlassBorderMask(distFromEdge, pixelWidth);
  float regularRimMask =
      1.0 - smoothstep(0.0, 3.4 * pixelWidth, distFromEdge - 0.6 * pixelWidth);
  float configuredRimMask = 1.0 - smoothstep(
    0.0, max(iRimWidth, pixelWidth), distFromEdge - 0.6 * pixelWidth
  );
  float clearRimMask = mix(borderMask, configuredRimMask, step(0.001, iRimWidth));
  float rimMask = mix(clearRimMask, regularRimMask, iAdaptiveContrast);
  float bevelBrightness = mix(rimBrightness, iEdgeAmbient, iAdaptiveContrast);
  float directionalBrightness = liquidGlassRimBrightness(
    surfaceNormal, localCoord, iSize, iLightDir,
    iRimLighting.y, iRimLighting.z, iRimLighting.x
  );
  half3 rimColor = half3(1.0) * half(mix(
    bevelBrightness, directionalBrightness, iRimLighting.w
  ));

  float schemeMix = lightScheme;
  half3 tintRgb = mix(half3(iGlassColorDark.rgb), half3(iGlassColor.rgb), half(schemeMix));
  float tintA = mix(iGlassColorDark.a, iGlassColor.a, schemeMix);
  half3 darkTintRgb =
      mix(half3(iDarkGlassColorDark.rgb), half3(iDarkGlassColor.rgb), half(schemeMix));
  float darkTintA = mix(iDarkGlassColorDark.a, iDarkGlassColor.a, schemeMix);
  const half3 LUMA = half3(0.299, 0.587, 0.114);
  half backdropLuma = dot(bgColor, LUMA);
  float brightBackdrop = smoothstep(0.82, 0.98, float(backdropLuma)) * iAdaptiveContrast;
  half3 finalColor = bgColor;
  finalColor = mix(finalColor, darkTintRgb, half(darkTintA * iBodyOpacity * 0.5));
  finalColor = mix(finalColor, tintRgb, half(tintA * iBodyOpacity));
  half curveLuma = dot(bgColor, LUMA709);
  half curveLevel = half(iBodyCurve.x) +
    curveLuma * (half(iBodyCurve.y) + curveLuma * (half(iBodyCurve.z) + curveLuma * half(iBodyCurve.w)));
  half3 curveBody = clamp(
    half3(curveLevel) + (bgColor - half3(curveLuma)) * half(iBodyCurveChroma.x),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, curveBody, half(iBodyCurveChroma.y * iBodyOpacity));
  half unresolvedContrast = abs(dot(sharpColor, LUMA709) - curveLuma);
  half darkShare = max(half(1.0) - curveLuma, half(0.0));
  finalColor += half3(half(iDetailLift * lightScheme) * unresolvedContrast *
    abs(curveLuma - half(0.5)) * darkShare * sqrt(darkShare));
)glassprogram"
  // the rim reflects the blurred backdrop 6pt outside the edge, so content
  // under the glass near the edge reaches it through the blur as well as the
  // page beyond it.
R"glassprogram(
  float2 rimProbePixel = pixelCoord +
    (surfaceNormal.x * iLocalToPixelX + surfaceNormal.y * iLocalToPixelY) * (6.0 * iPixelsPerPoint);
  half rimLuma = dot(bg.eval(rimProbePixel).rgb, LUMA709);
  if (inward) {
    half glint = max(rimLuma - curveLuma, half(0.0)) *
        half(abs(surfaceNormal.x) * (1.0 - smoothstep(0.0, 1.5, distFromEdge)));
    half shade = abs(curveLuma - rimLuma) *
        half(0.045 * abs(surfaceNormal.y) * (1.0 - lightScheme) * (1.0 - smoothstep(0.0, 45.0, distFromEdge)));
    finalColor += half3(bendLight + (0.14 + 0.16 * lightScheme) * glint - shade);
  }
  half rimLevel = half(iBodyCurve.x) +
    rimLuma * (half(iBodyCurve.y) + rimLuma * (half(iBodyCurve.z) + rimLuma * half(iBodyCurve.w)));
  half curveRim = half(iBodyCurveRim.x) + rimLuma * half(iBodyCurveRim.y) + rimLevel * half(iBodyCurveRim.z) +
    curveLevel * half(iBodyCurveRimShape.y);
  float horizontalEdge = step(
    min(localCoord.y, iSize.y - localCoord.y),
    min(localCoord.x, iSize.x - localCoord.x)
  );
  float2 edgeAlong = abs(localCoord - iSize * 0.5) / max(iSize * 0.5, float2(0.001));
  float centreAlong = mix(edgeAlong.y, edgeAlong.x, horizontalEdge);
  curveRim += half(iBodyCurveRimShape.z *
    exp(-centreAlong * centreAlong / max(2.0 * iBodyCurveRimShape.w * iBodyCurveRimShape.w, 0.0001)));
  float2 rimEdgePoint = localCoord + surfaceNormal * distFromEdge;
  float2 rimEdgeGap = min(rimEdgePoint, iSize - rimEdgePoint);
  float rimWrap = mix(
    iBodyCurveRimWrap.x * exp(-rimEdgeGap.y / max(iBodyCurveRimWrap.y, 0.001)) *
      (1.0 - smoothstep(iBodyCurveRimWrap.z, iBodyCurveRimWrap.w, rimEdgeGap.y)),
    1.0,
    smoothstep(1.528 * iRadius - 2.0, 1.528 * iRadius, rimEdgeGap.x)
  );
  curveRim *= half(mix(
    1.0,
    iBodyCurveRimWrap.x > 0.0 ? rimWrap : horizontalEdge,
    iBodyCurveRimShape.x
  ));
  float curveRimDepth = max(distFromEdge - mix(1.5, 0.5, iBodyCurveRimRamp.x) * pixelWidth, 0.0);
  float curveRimFall = mix(
    iBodyCurveRimRamp.x > 0.5
      ? clamp(1.0 - curveRimDepth / max(iBodyCurveRim.w, 0.001), 0.0, 1.0)
      : exp(-curveRimDepth / max(iBodyCurveRim.w, 0.001)),
    exp(-curveRimDepth / max(iBodyCurveRimRamp.z, 0.001)),
    iBodyCurveRimRamp.y
  );
  half3 curveRimLift = half3(max(curveRim, half(0.0)) * half(curveRimFall) * half(iBodyCurveChroma.y));
  half3 curveRimRoom = max(half3(1.0) - finalColor, half3(0.001));
  finalColor = mix(
    finalColor + curveRimLift,
    half3(1.0) - curveRimRoom * exp(-curveRimLift / curveRimRoom),
    half(iBodyCurveRimRamp.w)
  );
  half luma = dot(finalColor, mix(LUMA, half3(0.2126, 0.7152, 0.0722), half(iVibrancyRec709)));
  finalColor = mix(half3(luma), finalColor, half(iVibrancy));
  half darkLuma = dot(bgColor, LUMA709);
  half darkSurfaceLuma = darkLuma;
  if (iDarkContextLean > 0.0) {
    half3 leanTotal = half3(0.0);
    for (int sy = 0; sy < 3; sy++) {
      for (int sx = 0; sx < 3; sx++) {
        float2 leanLocal =
          fract(float2(float(sx), float(sy)) * 0.3183 + float2(0.1147, 0.2371)) * iSize;
        leanTotal += sampleBackdrop(
          iScreenPixelPos + leanLocal.x * iLocalToPixelX + leanLocal.y * iLocalToPixelY
        );
      }
    }
    darkSurfaceLuma = dot(leanTotal * half(1.0 / 9.0), LUMA709);
  }
  float2 liftHoleScale = max(iBodyLiftExcludedScale, float2(0.001));
  float2 liftHoleQ =
    abs(localCoord - iBodyLiftExcludedRect.xy) / liftHoleScale -
    iBodyLiftExcludedRect.zw + float2(iBodyLiftExcludedRadius);
  float liftHoleDist =
    (length(max(liftHoleQ, 0.0)) + min(max(liftHoleQ.x, liftHoleQ.y), 0.0) -
     iBodyLiftExcludedRadius) * min(liftHoleScale.x, liftHoleScale.y);
  float liftHoleMask = smoothstep(-pixelWidth, pixelWidth, liftHoleDist);
  half2 bodyLift = half2(iBodyLift + iBodyLiftOutside * liftHoleMask);
  half2 bodyLiftChroma = half2(1.0) + half2(iBodyLiftChroma * liftHoleMask);
)glassprogram"
  // test uniforms directly so rasterRefraction can fold away inactive curves.
R"glassprogram(
  float lightSurface = 0.0;
  if (iAdaptiveContrast * iMeasuredTransfer * iLightAppearance != 0.0) {
    half4 surfaceProbe = liquidGlassBackdropScheme(
      iSize,
      iScreenPixelPos,
      iLocalToPixelX,
      iLocalToPixelY,
      iLightAppearance
    );
    lightSurface = iMeasuredTransfer * smoothstep(
      0.65,
      0.9,
      float(max(max(surfaceProbe.r, surfaceProbe.g), surfaceProbe.b))
    );
    half lightLuma = darkLuma;
    half lightCurveIn =
      lightLuma + half(iDarkContextLean) * (half(1.0) - half(foldMix)) *
      max(half(0.0), darkSurfaceLuma - lightLuma) *
      half(smoothstep(
        0.08, 0.2,
        max(max(bgColor.r, bgColor.g), bgColor.b) - min(min(bgColor.r, bgColor.g), bgColor.b)
      ));
    half lightLevel =
      half(0.5199) + lightCurveIn * (half(0.4992) - half(0.0266) * lightCurveIn);
    half lightChromaGain = half(0.96) - half(0.04) * lightLuma;

    half3 lightBody = clamp(
      half3(lightLevel + bodyLift.x) +
        (bgColor - half3(lightLuma)) * lightChromaGain * bodyLiftChroma.x,
      half3(0.0),
      half3(1.0)
    );
    lightBody = clamp(
      lightBody +
        half(
          0.01294 * (1.0 - exp(-float(lightLuma) / 0.2)) *
            (1.0 - smoothstep(0.9, 1.0, float(lightLuma))) *
            smoothstep(62.0, 108.0, min(iSize.x, iSize.y))
        ),
      half3(0.0),
      half3(1.0)
    );
    finalColor = mix(finalColor, lightBody, half(iMeasuredTransfer));
  } else if (iAdaptiveContrast * iMeasuredTransfer != 0.0) {
    half darkCurveIn =
      darkLuma - half(iDarkContextLean) * (half(1.0) - half(foldMix)) *
      max(half(0.0), darkLuma - darkSurfaceLuma) *
      half(smoothstep(
        0.08, 0.2,
        max(max(bgColor.r, bgColor.g), bgColor.b) - min(min(bgColor.r, bgColor.g), bgColor.b)
      ));
    half regularDarkTarget =
      half(0.1275) +
        darkCurveIn * half(0.9936) -
        darkCurveIn * darkCurveIn * half(0.3994);
    half darkTarget = clamp(regularDarkTarget, half(0.0), half(1.0));
    half foldChromaRetention = min(half(2.5 * iChromaticAberration), half(0.35));
    half darkChromaGain =
      half(1.3) - half(0.4) * darkCurveIn + foldChromaRetention * half(reflectMix);
    half3 darkBody = clamp(
      half3(darkTarget + bodyLift.y) +
        (bgColor - half3(darkLuma)) * darkChromaGain * bodyLiftChroma.y,
      half3(0.0),
      half3(1.0)
    );
    finalColor = mix(finalColor, darkBody, half(iMeasuredTransfer));
  }
  half tintPivot = mix(half(0.176), half(0.965), half(lightScheme));
  half tintGain = mix(half(iTintBody.z), half(iTintBody.y), half(lightScheme));
  finalColor = clamp(
    half3(tintPivot) + (finalColor - half3(tintPivot)) * tintGain,
    half3(0.0),
    half3(1.0)
  );
  half clearLuma = dot(bgColor, half3(0.2126, 0.7152, 0.0722));
  half3 clearBody = clamp(
    half3(clearLuma * half(0.954) + half(0.1255)) + (bgColor - half3(clearLuma)) * half(1.06),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, clearBody, half(iMeasuredTransfer * (1.0 - iAdaptiveContrast)));
  half3 accessCurve = half3(mix(iAccessDark, iAccessLight, lightScheme));
  half accessLevel = accessCurve.x + clearLuma * (accessCurve.y + clearLuma * accessCurve.z);
  finalColor = mix(
    finalColor,
    clamp(
      half3(accessLevel) + (bgColor - half3(clearLuma)) * max(accessCurve.y, half(0.0)),
      half3(0.0),
      half3(1.0)
    ),
    half(iAccessBody)
  );
  half tintedFrom = dot(finalColor, half3(0.2126, 0.7152, 0.0722));
  half3 tintedColor = clamp(
    half3(iSurfaceTint.rgb) +
      (tintedFrom - half(mix(0.145, 1.0, lightScheme))) *
      half(mix(0.2111, 0.2473, lightScheme)),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, tintedColor, half(iSurfaceTint.a * (1.0 - iBodyTint.a)));
)glassprogram"
  // an opaque swiftui tint shows at its own colour, moved by the refracted
  // backdrop's luma and shaded over a dark one (glass-tint, ios 27: systemRed
  // on .clear reads 234 to 255 red over saturated bands, never absorbed)
R"glassprogram(
  if (iBodyTint.a >= 1.0) {
    float swiftTintLight = mix(
      max(lightScheme, 0.25 * smoothstep(0.70, 0.90, float(backdropLuma))),
      1.0,
      1.0 - iAdaptiveContrast
    );
    half3 swiftTintColor = clamp(
      half3(iBodyTint.rgb) +
        (tintedFrom - half(mix(0.145, 1.0, swiftTintLight))) *
        half(mix(0.2111, 0.2473, swiftTintLight)),
      half3(0.0),
      half3(1.0)
    );
    float shadeDepth = clamp((0.55 - float(backdropLuma)) / 0.55, 0.0, 1.0) *
      (1.0 - iAdaptiveContrast + iAdaptiveContrast * lightScheme * 0.65);
    swiftTintColor *= half(1.0 - 0.10 * shadeDepth);
    half peak = max(max(swiftTintColor.r, swiftTintColor.g), swiftTintColor.b);
    finalColor = mix(swiftTintColor, half3(peak, peak, peak), half(0.14 * shadeDepth));
  } else if (iBodyTint.a > 0.0) {
    half maxT = max(max(half(iBodyTint.r), half(iBodyTint.g)), half(iBodyTint.b));
    if (maxT > half(0.001)) {
      half3 relT = half3(iBodyTint.rgb) / maxT;
      half isRed = half(iBodyTint.r > iBodyTint.b ? 1.0 : 0.0);
      half clearBlackPeak = mix(half(115.0 / 255.0), half(147.0 / 255.0), isRed);
      half blackPeak = mix(clearBlackPeak, mix(half(155.0 / 255.0), half(173.0 / 255.0), isRed), half(iAdaptiveContrast));
      half3 tLin = pow(half3(iBodyTint.rgb), half3(2.2));
      half3 targetBlack = blackPeak * tLin;
      half3 targetWhite = pow(half3(iBodyTint.rgb), half3(1.6)) * half(0.80);
      half3 targetA1 = mix(targetBlack, targetWhite, half(backdropLuma));
      half slope = half(1.25 + 0.5 * (1.0 - float(backdropLuma)));
      half3 absorption = pow(half3(1.0) - relT, half3(1.2)) * slope;
      half a = half(iBodyTint.a);
      half3 baseA0 = finalColor * half(0.80);
      half3 transmitted = max(half3(0.0), baseA0 * (half3(1.0) - absorption * a));
      half3 reflected = (targetA1 - baseA0 * max(half3(0.0), half3(1.0) - absorption)) * a * relT;
      half darkBlend = smoothstep(half(0.20), half(0.0), half(backdropLuma));
      half3 darkResult = targetBlack * half(pow(float(a), 1.25));
      if (iAdaptiveContrast > 0.5) {
        half3 regAmbientBody = isRed > 0.5 ? half3(105.0 / 255.0, 55.0 / 255.0, 54.0 / 255.0) : half3(49.0 / 255.0, 73.0 / 255.0, 101.0 / 255.0);
        darkResult = mix(regAmbientBody, darkResult, a);
      }
      half3 tintedResult = mix(transmitted + max(half3(0.0), reflected), darkResult, darkBlend);
      finalColor = clamp(tintedResult, half3(0.0), half3(1.0));
    }
  }
  half3 clearSurfaceColor = finalColor;
  if (iBodyCurveChroma.y == 0.0) {
    finalColor = mix(finalColor, half3(0.0), half(brightBackdrop * borderMask * 0.12));
    finalColor += rimColor * half(rimMask) * half(mix(0.3, 0.85, lightSurface)) *
        half(1.0 - brightBackdrop * 0.72);
  }
  float2 shadeNormal = edgeLen > 0.001
      ? surfaceNormal
      : (q.x > q.y ? float2(sign(p.x), 0.0) : float2(0.0, sign(p.y)));
  float sideShade = shadeNormal.x * shadeNormal.x *
    (1.0 - smoothstep(iLobeEnd.x, iLobeEnd.y, distFromEdge));
  finalColor -= half(iBevelShade.y * (
    max(-shadeNormal.y, 0.0) *
      smoothstep(iLobeTop.x, iLobeTop.y, distFromEdge) * (1.0 - smoothstep(iLobeTop.z, iLobeTop.w, distFromEdge)) +
    iLobeBody.y * sideShade
  )) * mix(half3(1.0), finalColor, half(iLobeBody.x));
  finalColor += half3(1.0) * half(fresnel * 0.04 * (1.0 - iAdaptiveContrast));
  finalColor = mix(
    finalColor,
    mix(clearSurfaceColor, half3(1.0), half(liquidGlassClearRimOpacity(
      distFromEdge, pixelWidth, iLightAppearance
    ))),
    half(iMeasuredTransfer * (1.0 - iAdaptiveContrast))
  );
  finalColor = min(finalColor, half3(1.3));

  float alpha = mix(
    mask,
    clamp(0.5 - dist / pixelWidth, 0.0, 1.0),
    iMeasuredTransfer * (1.0 - iAdaptiveContrast)
  );
  return half4(finalColor * half(alpha), half(alpha));
}
)glassprogram"));
        if (!made) {
            SkDebugf("peach: refractionLensEffect did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

// javascript supplies uniforms and children; this module owns the program.
// the held lens composes material background, foreground and the final
// key-fill highlight above the selected-content portal. the body below the
// portal supplies only the separately scaled backdrop. background lookup
// runs at each foreground tap, so the two displacement fields compose in
// native order. inner refraction follows the signed-distance normal around
// the whole shape.
// - scale: where iRimFold.z > 0, the walls' lens and the body beneath it
//   draw the page in by the same length on both axes, the minor axis's
//   share of iMagnification. on the ios 27 light oracle held on Library the
//   bar's left end shows 11px inside its own place, 0.93 across the 116pt
//   lens against 0.89 down it. 0.89 both ways put it 18px in and lifted the
//   right cap 10 to 18 levels with the bright bar beyond the rim; no
//   horizontal scale smeared the end into the rim.
// - no fresnel: the walls' lens takes no edge lift. on that oracle the page
//   in the bottom band reads its own level, 244 to 246 in green, where the
//   lift added 2 to 3 levels in each of the two passes.
// - highlights: the held lens has its own mounted recipe.
//   glassBackground has one colour-bias highlight; the separate key-fill
//   layer uses the vibrant matrix and the full band coverage.
//   foreground aberration supplies the chromatic fringe.
inline sk_sp<SkRuntimeEffect> refractionEndsEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(
            std::string(peach_uikit_glass::kContinuousSdf) + R"glassprogram(

uniform shader bg;
uniform shader sharpBg;
uniform shader materialProbeBg;
uniform shader narrowBg;
uniform float2 iSize;
uniform float iRadius;
uniform float4 iCornerRadii;
uniform float4 iGlassColor;
uniform float4 iDarkGlassColor;
uniform float iBodyOpacity;
uniform float iThickness;
uniform float2 iLightDir;
uniform float iLightIntensity;
uniform float iAmbientStrength;
uniform float iInteractionIntensity;
uniform float iChromaticAberration;
uniform float iRefractionInset;
uniform float iLensStrength;
uniform float iRefractionExponent;
uniform float iMagnification;
uniform float2 iMagnifyCentre;
uniform float2 iScreenPixelPos;
uniform float2 iForegroundSize;
uniform float2 iLocalToPixelX;
uniform float2 iLocalToPixelY;
uniform float iPixelsPerPoint;
uniform float2 iVisibleMin;
uniform float2 iVisibleMax;
uniform float iVibrancy;
uniform float iCapturePadding;
uniform float iAdaptiveContrast;
uniform float iLightAppearance;
uniform float iMeasuredTransfer;
uniform float iEdgeAmbient;
uniform float4 iGlassColorDark;
uniform float4 iDarkGlassColorDark;
uniform float4 iSurfaceTint;
uniform float4 iBodyTint;
uniform float iHasSharedMaterialProbe;
uniform float2 iSharedMaterialProbeSize;
uniform float2 iBodyLift;
uniform float iVibrancyRec709;
uniform float4 iRimLighting;
uniform float iRimWidth;
uniform float4 iBevelShade;
uniform float iRimChroma;
uniform float2 iLobeBody;
uniform float2 iLobeEnd;
uniform float4 iLobeTop;
uniform float iContinuousCorners;
uniform float4 iContourRing;
uniform float iContourSlope;
uniform float2 iContourKnee;
uniform float4 iContourHighlight;
uniform float2 iContourHighlightAxis;
uniform float2 iRefractionSampleOffset;
uniform float4 iLensOptics;
uniform float iReflectionPersistence;
uniform float iReflectionDirection;
uniform float iReflectionOpacity;
uniform float iDarkContextLean;
uniform float iDetailLift;
uniform float3 iTintBody;
uniform float3 iAccessLight;
uniform float3 iAccessDark;
uniform float iAccessBody;
uniform float2 iBodyLiftOutside;
uniform float4 iBodyLiftExcludedRect;
uniform float iBodyLiftExcludedRadius;
uniform float2 iBodyLiftExcludedScale;
uniform float3 iRimFold;
uniform float2 iBodyLiftChroma;
uniform float4 iBodyCurve;
uniform float2 iBodyCurveChroma;
uniform float4 iBodyCurveRim;
uniform float4 iBodyCurveRimShape;
uniform float4 iBodyCurveRimRamp;
uniform float4 iBodyCurveRimWrap;
uniform float2 iRefractionAnisotropy;
uniform float iRefractionZone;
uniform float iRefractionSharpShare;
uniform float4 iSoftFold;
uniform float4 iTintShade;
uniform float iMergeCount;
uniform float iMergeSpacing;
uniform float4 iMergeRect[8];
uniform float4 iMergeInfo[8];
uniform float4 iMergeContour[3];


float cornerRadiusAt(float2 p) {
  return p.x < 0.0 ? (p.y < 0.0 ? iCornerRadii.x : iCornerRadii.w)
    : (p.y < 0.0 ? iCornerRadii.y : iCornerRadii.z);
}


const float LIQUID_GLASS_DEFAULT_EDGE_AMBIENT = 0.1;
float liquidGlassEdgeFade(float progress) {
return 1.0 - smoothstep(0.0, 0.65, progress);
}
float liquidGlassLightAxisAlignment(float2 lightSign) {
return abs(abs(lightSign.x) - abs(lightSign.y));
}
float liquidGlassEdgeAmbient(float2 surfaceNormal, float2 lightDir, float edgeAmbient) {
float2 lightAxis = lightDir / max(length(lightDir), 0.0001);
float2 lightSign = lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float parallel = 1.0 - abs(dot(surfaceNormal, lightAxis));
return edgeAmbient * mix(1.0, parallel, liquidGlassLightAxisAlignment(lightSign));
}
float2 liquidGlassEdgeHighlights(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir
) {
float2 uv = clamp(localCoord / size, float2(0.0), float2(1.0));
float2 lightCorner = step(float2(0.0), lightDir);
float2 lightSign =
lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float2 cornerProgress = mix(uv, float2(1.0) - uv, lightCorner);
float2 keyProgress = cornerProgress * abs(lightSign);
float axisAligned = liquidGlassLightAxisAlignment(lightSign);
float facingStart = mix(0.15, 0.58, axisAligned);
float facingEnd = mix(0.65, 1.0, axisAligned);
float2 keyFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
surfaceNormal * lightSign
);
float2 kickFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
-surfaceNormal * lightSign
);
float keyHighlight = max(
keyFacing.y * liquidGlassEdgeFade(keyProgress.x),
keyFacing.x * liquidGlassEdgeFade(keyProgress.y)
);
float2 kickProgress = (float2(1.0) - cornerProgress) * abs(lightSign);
float kickHighlight = max(
kickFacing.y * liquidGlassEdgeFade(kickProgress.x),
kickFacing.x * liquidGlassEdgeFade(kickProgress.y)
);
return float2(keyHighlight, kickHighlight);
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float keyIntensity,
float kickIntensity,
float edgeAmbient
) {
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * keyIntensity + highlights.y * kickIntensity;
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float lightIntensity,
float edgeAmbient
) {
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * lightIntensity + highlights.y * lightIntensity * 0.3;
}
float liquidGlassClearRimOpacity(
float distanceFromEdge, float pixelWidth, float lightAppearance
) {
float distance = clamp(distanceFromEdge, 0.0, 1.0);
float coverage = clamp((1.0 - distanceFromEdge) / pixelWidth + 0.5, 0.0, 1.0);
return mix(0.145, 0.64, lightAppearance) * (1.0 - 0.7 * distance) * coverage;
}
float liquidGlassBorderMask(float distanceFromEdge, float pixelWidth) {
return 1.0 - smoothstep(
0.0,
2.0 * pixelWidth,
distanceFromEdge - 1.35 * pixelWidth
);
}


half3 sampleBackdrop(float2 sampleCoord) {
  float2 outsideVec = max(max(iVisibleMin - sampleCoord, sampleCoord - iVisibleMax), float2(0.0));
  float outsideDist = length(outsideVec);
  half3 sampled = bg.eval(sampleCoord).rgb;
  if (outsideDist <= 0.0) {
    return sampled;
  }

  float outsideWeight = 1.0 - smoothstep(0.0, max(iCapturePadding, 1.0), outsideDist) * 0.65;
  half3 clamped = bg.eval(clamp(sampleCoord, iVisibleMin, iVisibleMax)).rgb;
  return mix(clamped, sampled, half(outsideWeight));
}


half3 sampleHeldLensBackground(float2 at) {
  float2 halfSize = iSize * 0.5;
  float2 p = at - halfSize;
  float radius = cornerRadiusAt(p);
  float2 q = abs(p) - halfSize + float2(radius);
  float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
  float2 edge = p - clamp(p, -halfSize + float2(radius), halfSize - float2(radius));
  float2 normal = length(edge) > 0.001 ? normalize(edge) : float2(0.0);
  if (iContinuousCorners > 0.5) {
    float3 shape = continuousShapeSdf(p, halfSize, radius);
    d = shape.x;
    normal = shape.yz;
  }
  float depth = clamp(-d / max(iRimFold.z, 0.001), 0.0, 1.0);
  float pull = iRimFold.y * (1.0 - sqrt((2.0 - depth) * depth)) * iInteractionIntensity;
  float2 sampleAt = at - normal * pull;
  half3 face = sampleBackdrop(iScreenPixelPos +
      sampleAt.x * iLocalToPixelX + sampleAt.y * iLocalToPixelY);
  float pixelWidth = 1.0 / max(iPixelsPerPoint, 0.001);
  float hlE = d - 2.0 / 3.0;
  float hlDepth = -hlE;
  if (hlE < 0.5 * pixelWidth && hlDepth < 1.0 + 0.5 * pixelWidth) {
    float h = clamp(hlDepth, 0.0, 1.0);
    float profile = (h < 1.0 ? 0.25 : 0.0) + 0.75 * (1.0 - h);
    float band = profile * clamp((hlE + 1.0) / pixelWidth + 0.5, 0.0, 1.0) *
        clamp(hlDepth / pixelWidth + 0.5, 0.0, 1.0);
    float highlight = clamp((normal.x + 0.5) / 1.5, 0.0, 1.0) * band;
    face = (half(-0.3 * highlight) * (half3(3.0) - 2.0 * face) + half3(1.0)) * face;
  }
  half3 source = sampleBackdrop(iScreenPixelPos +
      at.x * iLocalToPixelX + at.y * iLocalToPixelY);
  return mix(source, face, half(clamp(0.5 - d / pixelWidth, 0.0, 1.0)));
}


half4 liquidGlassBackdropScheme(
  float2 size,
  float2 screenPixelPos,
  float2 localToPixelX,
  float2 localToPixelY,
  float lightAppearance
) {
  half3 surfaceTotal = half3(0.0);
  for (int sy = 0; sy < 3; sy++) {
    for (int sx = 0; sx < 3; sx++) {
      float2 grid = float2(float(sx), float(sy)) * 0.3183 + float2(0.1147, 0.2371);
      float2 local = fract(grid) * size;
      if (iHasSharedMaterialProbe > 0.5) {
        surfaceTotal += materialProbeBg.eval(
          fract(grid) * iSharedMaterialProbeSize
        ).rgb;
      } else {
        surfaceTotal += sampleBackdrop(
          screenPixelPos + local.x * localToPixelX + local.y * localToPixelY
        );
      }
    }
  }
  half3 mean = surfaceTotal * half(1.0 / 9.0);
  return half4(mean, half(1.0));
}


half4 main(float2 fragCoord) {
  float2 halfSize = iSize * 0.5;
  float2 localCoord = fragCoord;

  float cornerR = cornerRadiusAt(localCoord - halfSize);
  float2 q = abs(localCoord - halfSize) - halfSize + float2(cornerR);
  float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - cornerR;
  float3 continuousShape = float3(dist, 0, 0);
  if (iContinuousCorners > 0.5) {
    continuousShape = continuousShapeSdf(localCoord - halfSize, halfSize, cornerR);
    dist = continuousShape.x;
  }
  float pixelWidth = 1.0 / max(iPixelsPerPoint, 0.001);
  float mask = 1.0 - smoothstep(-0.5 * pixelWidth, 0.5 * pixelWidth, dist);
  if (mask <= 0.0) return half4(0.0);

  float2 innerHalfSize = halfSize - float2(cornerR);
  float2 p = localCoord - halfSize;
  float2 closest = clamp(p, -innerHalfSize, innerHalfSize);
  float2 toEdge = p - closest;
  float edgeLen = length(toEdge);
  float2 surfaceNormal = (edgeLen > 0.001) ? normalize(toEdge) : float2(0.0);
  if (iContinuousCorners > 0.5) surfaceNormal = continuousShape.yz;

  half4 surfaceProbe = liquidGlassBackdropScheme(
    iSize,
    iScreenPixelPos,
    iLocalToPixelX,
    iLocalToPixelY,
    iLightAppearance
  );
  float lightScheme = iLightAppearance;
  float lightMaterial = iAdaptiveContrast * iMeasuredTransfer * lightScheme;
  float lightSurface = lightMaterial * smoothstep(
    0.65,
    0.9,
    float(max(max(surfaceProbe.r, surfaceProbe.g), surfaceProbe.b))
  );

  float distFromEdge = abs(dist);
  float edgeZone = iRefractionZone;
  float edgeInfluence = smoothstep(edgeZone, 0.0, distFromEdge);
  float refractionFeather = min(iRefractionZone, 12.0);
  float refractionVisible = 1.0 - smoothstep(
    iRefractionInset,
    iRefractionInset + refractionFeather,
    distFromEdge
  );
  float edgeSq =
      pow(edgeInfluence, max(iRefractionExponent, 0.25031)) * refractionVisible;
  float strength = iInteractionIntensity * refractionVisible * iLensStrength;

  float2 magAxes = float2(iMagnification);
  if (iRimFold.z > 0.0) magAxes = 1.0 - (1.0 - iMagnification) * min(iSize.x, iSize.y) / iSize;
  float2 magnifyShift = (localCoord - iMagnifyCentre) * (1.0 - 1.0 / max(magAxes, 0.01));
  float2 pixelCoord =
      iScreenPixelPos + fragCoord.x * iLocalToPixelX + fragCoord.y * iLocalToPixelY -
      (magnifyShift.x * iLocalToPixelX + magnifyShift.y * iLocalToPixelY);
  float refScale = min(iSize.x, iSize.y) * 0.05;

  float2 capInner = max(halfSize - float2(cornerR), 0.0);
  float capCentre = capInner.x;
  float2 capQ = abs(p) - capInner;
  float2 capVec = float2(max(capQ.x, 0.0), sign(p.y) * max(capQ.y, 0.0));
  float capLen = length(capVec) + min(max(capQ.x, capQ.y), 0.0);
  float2 capDir = (capLen > 0.001) ? capVec / capLen : float2(1.0, 0.0);
  float minorAxis = 2.0 * min(halfSize.x, halfSize.y);
  float foldBand = max(minorAxis * iSoftFold.w, 0.001);
  float rimT = clamp(1.0 - max(cornerR - capLen, 0.0) / foldBand, 0.0, 1.0);
  float runFade = clamp(1.0 - max(capCentre - abs(p.x), 0.0) / max(cornerR * 0.5, 0.001), 0.0, 1.0);
  float foldCurve = pow(rimT, max(iRefractionExponent, 0.25031)) * runFade;
  float2 refractOffset = float2(sign(p.x) * capDir.x, capDir.y) * foldCurve *
      min(minorAxis * iLensStrength, iSoftFold.z) * iInteractionIntensity * iLensOptics.x;
  refractOffset *= iRefractionAnisotropy;
  float refractionSampleShift = 0.0;
  float foldMix = foldCurve * 0.3;
  float2 refractedPixel = pixelCoord +
      ((iRefractionSampleOffset.x * refractionSampleShift - refractOffset.x) * iLocalToPixelX +
       (iRefractionSampleOffset.y * refractionSampleShift - refractOffset.y) * iLocalToPixelY);

  float2 reflectOffset = surfaceNormal * edgeSq * strength * refScale * 1.16;
  reflectOffset.x *= 1.3 * iLensOptics.y;
  float2 reflectedPixel = pixelCoord +
      iReflectionDirection *
      (reflectOffset.x * iLocalToPixelX + reflectOffset.y * iLocalToPixelY);

  float reflectionPresence = mix(
      min(1.0, strength), 1.0, iReflectionPersistence
  );
  float reflectMix =
      smoothstep(0.18, iLensOptics.z, edgeInfluence) *
      reflectionPresence * iReflectionOpacity;

  float2 chromShift = surfaceNormal * edgeSq * iChromaticAberration;
  chromShift.x *= 1.4;
  chromShift = chromShift.x * iLocalToPixelX + chromShift.y * iLocalToPixelY;

  half3 refractColor = iRimFold.y > 0.0
      ? sampleHeldLensBackground(localCoord)
      : sampleBackdrop(refractedPixel);
)glassprogram"
  // glassForeground:
  // inside the edge gate, red, green and blue read the image along the
  // aberration vector at seven taps; deeper than 0.2h the image
  // is untouched, so the face and its text stay legible.
R"glassprogram(
  float fgGate = clamp(1.0 + dist / (0.2 * min(iSize.x, iSize.y)), 0.0, 1.0);
  if (fgGate > 0.0 && iChromaticAberration > 0.0) {
)glassprogram"
    // native swaps the rotated normal lanes after scaling source UVs.
R"glassprogram(
    float2 fgDir = iForegroundSize * float2(
        -0.258819 * surfaceNormal.x + 0.9659258 * surfaceNormal.y,
        0.9659258 * surfaceNormal.x + 0.258819 * surfaceNormal.y);
    float2 fgShift = fgDir * iChromaticAberration;
    float2 fgStep = fgShift / 3.0;
    half3 fg = half3(
      0.5 * sampleHeldLensBackground(localCoord + 3.0 * fgStep).r +
        0.3333333 * sampleHeldLensBackground(localCoord + 2.0 * fgStep).r +
        0.1666667 * sampleHeldLensBackground(localCoord + fgStep).r,
      0.1111111 * sampleHeldLensBackground(localCoord + 2.0 * fgStep).g +
        0.2222222 * sampleHeldLensBackground(localCoord + fgStep).g +
        0.3333333 * refractColor.g +
        0.2222222 * sampleHeldLensBackground(localCoord - fgStep).g +
        0.1111111 * sampleHeldLensBackground(localCoord - 2.0 * fgStep).g,
      0.1666667 * sampleHeldLensBackground(localCoord - fgStep).b +
        0.3333333 * sampleHeldLensBackground(localCoord - 2.0 * fgStep).b +
        0.5 * sampleHeldLensBackground(localCoord - 3.0 * fgStep).b
    );
    refractColor = mix(refractColor, fg, half(fgGate));
  }

  half3 sharpReflR = sharpBg.eval(reflectedPixel + chromShift).rgb;
  half3 sharpReflG = sharpBg.eval(reflectedPixel).rgb;
  half3 sharpReflB = sharpBg.eval(reflectedPixel - chromShift).rgb;
  half3 reflR = mix(
      sampleBackdrop(reflectedPixel + chromShift),
      sharpReflR,
      half(iLensOptics.w)
  );
  half3 reflG = mix(
      sampleBackdrop(reflectedPixel),
      sharpReflG,
      half(iLensOptics.w)
  );
  half3 reflB = mix(
      sampleBackdrop(reflectedPixel - chromShift),
      sharpReflB,
      half(iLensOptics.w)
  );
  half3 reflectColor = half3(reflR.r, reflG.g, reflB.b);

  half3 bgColor = mix(refractColor, reflectColor, half(reflectMix));
  half3 sharpColor = sharpBg.eval(pixelCoord).rgb;
  bgColor = mix(
    bgColor,
    sharpColor,
    half(edgeSq * iRefractionSharpShare / max(iRefractionExponent, 1.0))
  );
  float rimBrightness = liquidGlassRimBrightness(
    surfaceNormal,
    localCoord,
    iSize,
    iLightDir,
    iLightIntensity,
    iEdgeAmbient
  );


  float borderMask = liquidGlassBorderMask(distFromEdge, pixelWidth);
  float regularRimMask =
      1.0 - smoothstep(0.0, 3.4 * pixelWidth, distFromEdge - 0.6 * pixelWidth);
  float configuredRimMask = 1.0 - smoothstep(
    0.0, max(iRimWidth, pixelWidth), distFromEdge - 0.6 * pixelWidth
  );
  float clearRimMask = mix(borderMask, configuredRimMask, step(0.001, iRimWidth));
  float rimMask = mix(clearRimMask, regularRimMask, iAdaptiveContrast);
  float bevelBrightness = mix(rimBrightness, iEdgeAmbient, iAdaptiveContrast);
  float directionalBrightness = liquidGlassRimBrightness(
    surfaceNormal, localCoord, iSize, iLightDir,
    iRimLighting.y, iRimLighting.z, iRimLighting.x
  );
  half3 rimColor = half3(1.0) * half(mix(
    bevelBrightness, directionalBrightness, iRimLighting.w
  ));

  float schemeMix = lightScheme;
  half3 tintRgb = mix(half3(iGlassColorDark.rgb), half3(iGlassColor.rgb), half(schemeMix));
  float tintA = mix(iGlassColorDark.a, iGlassColor.a, schemeMix);
  half3 darkTintRgb =
      mix(half3(iDarkGlassColorDark.rgb), half3(iDarkGlassColor.rgb), half(schemeMix));
  float darkTintA = mix(iDarkGlassColorDark.a, iDarkGlassColor.a, schemeMix);
  const half3 LUMA = half3(0.299, 0.587, 0.114);
  const half3 LUMA709 = half3(0.2126, 0.7152, 0.0722);
  half backdropLuma = dot(bgColor, LUMA);
  float brightBackdrop = smoothstep(0.82, 0.98, float(backdropLuma)) * iAdaptiveContrast;
  half3 finalColor = bgColor;
  finalColor = mix(finalColor, darkTintRgb, half(darkTintA * iBodyOpacity * 0.5));
  finalColor = mix(finalColor, tintRgb, half(tintA * iBodyOpacity));
  half curveLuma = dot(bgColor, LUMA709);
  half curveLevel = half(iBodyCurve.x) +
    curveLuma * (half(iBodyCurve.y) + curveLuma * (half(iBodyCurve.z) + curveLuma * half(iBodyCurve.w)));
  half3 curveBody = clamp(
    half3(curveLevel) + (bgColor - half3(curveLuma)) * half(iBodyCurveChroma.x),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, curveBody, half(iBodyCurveChroma.y * iBodyOpacity));
  half unresolvedContrast = abs(dot(sharpColor, LUMA709) - curveLuma);
  half darkShare = max(half(1.0) - curveLuma, half(0.0));
  finalColor += half3(half(iDetailLift * lightScheme) * unresolvedContrast *
    abs(curveLuma - half(0.5)) * darkShare * sqrt(darkShare));
)glassprogram"
  // the rim reflects the blurred backdrop 6pt outside the edge, so content
  // under the glass near the edge reaches it through the blur as well as the
  // page beyond it.
R"glassprogram(
  float2 rimProbePixel = pixelCoord +
    (surfaceNormal.x * iLocalToPixelX + surfaceNormal.y * iLocalToPixelY) * (6.0 * iPixelsPerPoint);
  half rimLuma = dot(bg.eval(rimProbePixel).rgb, LUMA709);
  half rimLevel = half(iBodyCurve.x) +
    rimLuma * (half(iBodyCurve.y) + rimLuma * (half(iBodyCurve.z) + rimLuma * half(iBodyCurve.w)));
  half curveRim = half(iBodyCurveRim.x) + rimLuma * half(iBodyCurveRim.y) + rimLevel * half(iBodyCurveRim.z) +
    curveLevel * half(iBodyCurveRimShape.y);
  float horizontalEdge = step(
    min(localCoord.y, iSize.y - localCoord.y),
    min(localCoord.x, iSize.x - localCoord.x)
  );
  float2 edgeAlong = abs(localCoord - iSize * 0.5) / max(iSize * 0.5, float2(0.001));
  float centreAlong = mix(edgeAlong.y, edgeAlong.x, horizontalEdge);
  curveRim += half(iBodyCurveRimShape.z *
    exp(-centreAlong * centreAlong / max(2.0 * iBodyCurveRimShape.w * iBodyCurveRimShape.w, 0.0001)));
  float2 rimEdgePoint = localCoord + surfaceNormal * distFromEdge;
  float2 rimEdgeGap = min(rimEdgePoint, iSize - rimEdgePoint);
  float rimWrap = mix(
    iBodyCurveRimWrap.x * exp(-rimEdgeGap.y / max(iBodyCurveRimWrap.y, 0.001)) *
      (1.0 - smoothstep(iBodyCurveRimWrap.z, iBodyCurveRimWrap.w, rimEdgeGap.y)),
    1.0,
    smoothstep(1.528 * iRadius - 2.0, 1.528 * iRadius, rimEdgeGap.x)
  );
  curveRim *= half(mix(
    1.0,
    iBodyCurveRimWrap.x > 0.0 ? rimWrap : horizontalEdge,
    iBodyCurveRimShape.x
  ));
  float curveRimDepth = max(distFromEdge - mix(1.5, 0.5, iBodyCurveRimRamp.x) * pixelWidth, 0.0);
  float curveRimFall = mix(
    iBodyCurveRimRamp.x > 0.5
      ? clamp(1.0 - curveRimDepth / max(iBodyCurveRim.w, 0.001), 0.0, 1.0)
      : exp(-curveRimDepth / max(iBodyCurveRim.w, 0.001)),
    exp(-curveRimDepth / max(iBodyCurveRimRamp.z, 0.001)),
    iBodyCurveRimRamp.y
  );
  half3 curveRimLift = half3(max(curveRim, half(0.0)) * half(curveRimFall) * half(iBodyCurveChroma.y));
  half3 curveRimRoom = max(half3(1.0) - finalColor, half3(0.001));
  finalColor = mix(
    finalColor + curveRimLift,
    half3(1.0) - curveRimRoom * exp(-curveRimLift / curveRimRoom),
    half(iBodyCurveRimRamp.w)
  );
  half luma = dot(finalColor, mix(LUMA, half3(0.2126, 0.7152, 0.0722), half(iVibrancyRec709)));
  finalColor = mix(half3(luma), finalColor, half(iVibrancy));
  half darkLuma = dot(bgColor, LUMA709);
  half darkSurfaceLuma = darkLuma;
  if (iDarkContextLean > 0.0) {
    half3 leanTotal = half3(0.0);
    for (int sy = 0; sy < 3; sy++) {
      for (int sx = 0; sx < 3; sx++) {
        float2 leanLocal =
          fract(float2(float(sx), float(sy)) * 0.3183 + float2(0.1147, 0.2371)) * iSize;
        leanTotal += sampleBackdrop(
          iScreenPixelPos + leanLocal.x * iLocalToPixelX + leanLocal.y * iLocalToPixelY
        );
      }
    }
    darkSurfaceLuma = dot(leanTotal * half(1.0 / 9.0), LUMA709);
  }
  half lightLuma = darkLuma;
  half lightCurveIn =
    lightLuma + half(iDarkContextLean) * (half(1.0) - half(foldMix)) *
    max(half(0.0), darkSurfaceLuma - lightLuma) *
    half(smoothstep(
      0.08, 0.2,
      max(max(bgColor.r, bgColor.g), bgColor.b) - min(min(bgColor.r, bgColor.g), bgColor.b)
    ));
  half lightLevel =
    half(0.5199) + lightCurveIn * (half(0.4992) - half(0.0266) * lightCurveIn);
  half lightChromaGain = half(0.96) - half(0.04) * lightLuma;
  float2 liftHoleScale = max(iBodyLiftExcludedScale, float2(0.001));
  float2 liftHoleQ =
    abs(localCoord - iBodyLiftExcludedRect.xy) / liftHoleScale -
    iBodyLiftExcludedRect.zw + float2(iBodyLiftExcludedRadius);
  float liftHoleDist =
    (length(max(liftHoleQ, 0.0)) + min(max(liftHoleQ.x, liftHoleQ.y), 0.0) -
     iBodyLiftExcludedRadius) * min(liftHoleScale.x, liftHoleScale.y);
  float liftHoleMask = smoothstep(-pixelWidth, pixelWidth, liftHoleDist);
  half2 bodyLift = half2(iBodyLift + iBodyLiftOutside * liftHoleMask);
  half2 bodyLiftChroma = half2(1.0) + half2(iBodyLiftChroma * liftHoleMask);
  half3 lightBody = clamp(
    half3(lightLevel + bodyLift.x) +
      (bgColor - half3(lightLuma)) * lightChromaGain * bodyLiftChroma.x,
    half3(0.0),
    half3(1.0)
  );
  lightBody = clamp(
    lightBody +
      half(
        0.01294 * (1.0 - exp(-float(lightLuma) / 0.2)) *
          (1.0 - smoothstep(0.9, 1.0, float(lightLuma))) *
          smoothstep(62.0, 108.0, min(iSize.x, iSize.y)) *
          smoothstep(0.5, 1.0, lightScheme)
      ),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, lightBody, half(lightMaterial));
  half darkCurveIn =
    darkLuma - half(iDarkContextLean) * (half(1.0) - half(foldMix)) *
    max(half(0.0), darkLuma - darkSurfaceLuma) *
    half(smoothstep(
      0.08, 0.2,
      max(max(bgColor.r, bgColor.g), bgColor.b) - min(min(bgColor.r, bgColor.g), bgColor.b)
    ));
  half regularDarkTarget =
    half(0.1275) +
      darkCurveIn * half(0.9936) -
      darkCurveIn * darkCurveIn * half(0.3994);
  half darkTarget = clamp(regularDarkTarget, half(0.0), half(1.0));
  half foldChromaRetention = min(half(2.5 * iChromaticAberration), half(0.35));
  half darkChromaGain =
    half(1.3) - half(0.4) * darkCurveIn + foldChromaRetention * half(reflectMix);
  half3 darkBody = clamp(
    half3(darkTarget + bodyLift.y) +
      (bgColor - half3(darkLuma)) * darkChromaGain * bodyLiftChroma.y,
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(
    finalColor,
    darkBody,
    half(iAdaptiveContrast * iMeasuredTransfer * (1.0 - lightScheme))
  );
  half tintPivot = mix(half(0.176), half(0.965), half(lightScheme));
  half tintGain = mix(half(iTintBody.z), half(iTintBody.y), half(lightScheme));
  finalColor = clamp(
    half3(tintPivot) + (finalColor - half3(tintPivot)) * tintGain,
    half3(0.0),
    half3(1.0)
  );
  half clearLuma = dot(bgColor, half3(0.2126, 0.7152, 0.0722));
  half3 clearBody = clamp(
    half3(clearLuma * half(0.954) + half(0.1255)) + (bgColor - half3(clearLuma)) * half(1.06),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, clearBody, half(iMeasuredTransfer * (1.0 - iAdaptiveContrast)));
  half3 accessCurve = half3(mix(iAccessDark, iAccessLight, lightScheme));
  half accessLevel = accessCurve.x + clearLuma * (accessCurve.y + clearLuma * accessCurve.z);
  finalColor = mix(
    finalColor,
    clamp(
      half3(accessLevel) + (bgColor - half3(clearLuma)) * max(accessCurve.y, half(0.0)),
      half3(0.0),
      half3(1.0)
    ),
    half(iAccessBody)
  );
  half tintedFrom = dot(finalColor, half3(0.2126, 0.7152, 0.0722));
  half3 tintedColor = clamp(
    half3(iSurfaceTint.rgb) +
      (tintedFrom - half(mix(0.145, 1.0, lightScheme))) *
      half(mix(0.2111, 0.2473, lightScheme)),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, tintedColor, half(iSurfaceTint.a * (1.0 - iBodyTint.a)));
)glassprogram"
  // an opaque swiftui tint shows at its own colour, moved by the refracted
  // backdrop's luma and shaded over a dark one (glass-tint, ios 27: systemRed
  // on .clear reads 234 to 255 red over saturated bands, never absorbed)
R"glassprogram(
  if (iBodyTint.a >= 1.0) {
    float swiftTintLight = mix(
      max(lightScheme, 0.25 * smoothstep(0.70, 0.90, float(backdropLuma))),
      1.0,
      1.0 - iAdaptiveContrast
    );
    half3 swiftTintColor = clamp(
      half3(iBodyTint.rgb) +
        (tintedFrom - half(mix(0.145, 1.0, swiftTintLight))) *
        half(mix(0.2111, 0.2473, swiftTintLight)),
      half3(0.0),
      half3(1.0)
    );
    float shadeDepth = clamp((0.55 - float(backdropLuma)) / 0.55, 0.0, 1.0) *
      (1.0 - iAdaptiveContrast + iAdaptiveContrast * lightScheme * 0.65);
    swiftTintColor *= half(1.0 - 0.10 * shadeDepth);
    half peak = max(max(swiftTintColor.r, swiftTintColor.g), swiftTintColor.b);
    finalColor = mix(swiftTintColor, half3(peak, peak, peak), half(0.14 * shadeDepth));
  } else if (iBodyTint.a > 0.0) {
    half maxT = max(max(half(iBodyTint.r), half(iBodyTint.g)), half(iBodyTint.b));
    if (maxT > half(0.001)) {
      half3 relT = half3(iBodyTint.rgb) / maxT;
      half isRed = half(iBodyTint.r > iBodyTint.b ? 1.0 : 0.0);
      half clearBlackPeak = mix(half(115.0 / 255.0), half(147.0 / 255.0), isRed);
      half blackPeak = mix(clearBlackPeak, mix(half(155.0 / 255.0), half(173.0 / 255.0), isRed), half(iAdaptiveContrast));
      half3 tLin = pow(half3(iBodyTint.rgb), half3(2.2));
      half3 targetBlack = blackPeak * tLin;
      half3 targetWhite = pow(half3(iBodyTint.rgb), half3(1.6)) * half(0.80);
      half3 targetA1 = mix(targetBlack, targetWhite, half(backdropLuma));
      half slope = half(1.25 + 0.5 * (1.0 - float(backdropLuma)));
      half3 absorption = pow(half3(1.0) - relT, half3(1.2)) * slope;
      half a = half(iBodyTint.a);
      half3 baseA0 = finalColor * half(0.80);
      half3 transmitted = max(half3(0.0), baseA0 * (half3(1.0) - absorption * a));
      half3 reflected = (targetA1 - baseA0 * max(half3(0.0), half3(1.0) - absorption)) * a * relT;
      half darkBlend = smoothstep(half(0.20), half(0.0), half(backdropLuma));
      half3 darkResult = targetBlack * half(pow(float(a), 1.25));
      if (iAdaptiveContrast > 0.5) {
        half3 regAmbientBody = isRed > 0.5 ? half3(105.0 / 255.0, 55.0 / 255.0, 54.0 / 255.0) : half3(49.0 / 255.0, 73.0 / 255.0, 101.0 / 255.0);
        darkResult = mix(regAmbientBody, darkResult, a);
      }
      half3 tintedResult = mix(transmitted + max(half3(0.0), reflected), darkResult, darkBlend);
      finalColor = clamp(tintedResult, half3(0.0), half3(1.0));
    }
  }
  half3 clearSurfaceColor = finalColor;
  if (iBodyCurveChroma.y == 0.0) {
    finalColor = mix(finalColor, half3(0.0), half(brightBackdrop * borderMask * 0.12));
    finalColor += rimColor * half(rimMask) * half(mix(0.3, 0.85, lightSurface)) *
        half(1.0 - brightBackdrop * 0.72);
  }
  float2 shadeNormal = edgeLen > 0.001
      ? surfaceNormal
      : (q.x > q.y ? float2(sign(p.x), 0.0) : float2(0.0, sign(p.y)));
  float sideShade = shadeNormal.x * shadeNormal.x *
    (1.0 - smoothstep(iLobeEnd.x, iLobeEnd.y, distFromEdge));
  finalColor -= half(iBevelShade.y * (
    max(-shadeNormal.y, 0.0) *
      smoothstep(iLobeTop.x, iLobeTop.y, distFromEdge) * (1.0 - smoothstep(iLobeTop.z, iLobeTop.w, distFromEdge)) +
    iLobeBody.y * sideShade
  )) * mix(half3(1.0), finalColor, half(iLobeBody.x));
  finalColor = mix(
    finalColor,
    mix(clearSurfaceColor, half3(1.0), half(liquidGlassClearRimOpacity(
      distFromEdge, pixelWidth, iLightAppearance
    ))),
    half(iMeasuredTransfer * (1.0 - iAdaptiveContrast))
  );
  if (iRimFold.y > 0.0) {
    float kfE = -dist;
    if (kfE >= -5.0) {
      float kfT = -surfaceNormal.y;
      float kfIn = clamp(kfE / pixelWidth + 0.5, 0.0, 1.0);
      float kfS = clamp(kfE, 0.0, 1.0);
      float kfStep = kfS < 1.0 ? 1.0 : 0.0;
      float kfProf = (kfStep + ((1.0 - kfS) - kfStep) * 0.75) * kfIn *
          clamp((1.0 - kfE) / pixelWidth + 0.5, 0.0, 1.0);
      float kfDiffuse = (1.0 - clamp(kfE / 8.0, 0.0, 1.0)) * kfIn *
          clamp((8.0 - kfE) / pixelWidth + 0.5, 0.0, 1.0);
      float kfDKey = kfDiffuse * clamp((kfT - 0.61566) / 0.38434, 0.0, 1.0);
      float kfDFill = kfDiffuse * clamp((-kfT - 0.61566) / 0.38434, 0.0, 1.0);
      float kfH = kfProf * (clamp((kfT - 0.17365) / 0.82635, 0.0, 1.0) +
          clamp((-kfT - 0.17365) / 0.82635, 0.0, 1.0)) +
          kfDKey / (12.3333 - 11.3333 * kfDKey) +
          kfDFill / (12.3333 - 11.3333 * kfDFill);
      half3 vib = clamp(half3(
        1.1202 * finalColor.r - 0.1894 * finalColor.g - 0.0190 * finalColor.b,
        -0.0563 * finalColor.r + 0.9871 * finalColor.g - 0.0191 * finalColor.b,
        -0.0563 * finalColor.r - 0.1893 * finalColor.g + 1.1574 * finalColor.b
      ) + half3(0.1471), half3(0.0), half3(1.0));
      finalColor = mix(finalColor, vib, half(kfH));
    }
  }
  finalColor = min(finalColor, half3(1.3));

  float alpha = mix(
    mask,
    clamp(0.5 - dist / pixelWidth, 0.0, 1.0),
    iMeasuredTransfer * (1.0 - iAdaptiveContrast)
  );
  return half4(finalColor * half(alpha), half(alpha));
}
)glassprogram"));
        if (!made) {
            SkDebugf("peach: refractionEndsEffect did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

// javascript supplies uniforms and children; this module owns the program.
inline sk_sp<SkRuntimeEffect> lensFoldEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = [] {
        auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(R"glassprogram(
uniform shader content;
uniform float2 iSize;
uniform float iRadius;
uniform float iLensStrength;
uniform float4 iSoftFold;
uniform float iRefractionExponent;
uniform float2 iRefractionAnisotropy;
uniform float iInteractionIntensity;
uniform float4 iLensOptics;
uniform float3 iRimFold;

half4 main(float2 fragCoord) {
  float2 halfSize = iSize * 0.5;
  float2 p = fragCoord - halfSize;
  float cornerR = iRadius;
  float2 innerHalfSize = halfSize - float2(cornerR);
  float2 toEdge = p - clamp(p, -innerHalfSize, innerHalfSize);
  float2 surfaceNormal = (length(toEdge) > 0.001) ? normalize(toEdge) : float2(0.0);
  float2 capInner = max(halfSize - float2(cornerR), 0.0);
  float capCentre = capInner.x;
  float2 capQ = abs(p) - capInner;
  float endT = clamp((abs(p.x) - capCentre) / max(cornerR, 0.001), 0.0, 1.0);
  float2 capVec = float2(max(capQ.x, 0.0), sign(p.y) * max(capQ.y, 0.0));
  float capLen = length(capVec) + min(max(capQ.x, capQ.y), 0.0);
  float2 capDir = (capLen > 0.001) ? capVec / capLen : float2(1.0, 0.0);
  float minorAxis = 2.0 * min(halfSize.x, halfSize.y);
  float foldBand = max(minorAxis * iSoftFold.w, 0.001);
  float rimT = clamp(1.0 - max(cornerR - capLen, 0.0) / foldBand, 0.0, 1.0);
  float runFade = clamp(1.0 - max(capCentre - abs(p.x), 0.0) / max(cornerR * 0.5, 0.001), 0.0, 1.0);
  float foldCurve = pow(rimT, max(iRefractionExponent, 0.25031)) * runFade;
  float2 refractOffset = float2(sign(p.x) * capDir.x, capDir.y) * foldCurve *
      min(minorAxis * iLensStrength, iSoftFold.z) * iInteractionIntensity * iLensOptics.x;
  refractOffset *= iRefractionAnisotropy;
  float refractionSampleShift = 0.0;
  float foldMix = foldCurve * 0.3;
  float capPrism = foldMix * endT;
  float2 refractedPixel = fragCoord - refractOffset;
  half4 color = content.eval(refractedPixel);
  if (foldCurve > 0.0) {
    float2 radial = surfaceNormal * foldCurve * iRimFold.x;
    float2 tangent = float2(-radial.y, radial.x);
    for (int i = 0; i < 4; i++) {
      float2 o = (i < 2 ? radial : tangent) * (i == 0 || i == 2 ? 0.5 : -0.5);
      color += content.eval(refractedPixel + o);
      color += content.eval(refractedPixel + 2.0 * o);
    }
    color /= 9.0;
  }
  return color;
}
)glassprogram"));
        if (!made) {
            SkDebugf("peach: lensFoldEffect did not compile: %s\n", error.c_str());
        }
        return made;
    }();
    return compiled;
}

// a glass's adaptive foreground: the sharp backdrop, effect and published
// material uniforms. each leaf supplies only its offset in the glass
struct Ink {
    sk_sp<SkImage> backdrop;
    sk_sp<SkRuntimeEffect> effect;
    float uniforms[15];
    SkIRect crop = SkIRect::MakeEmpty();

    sk_sp<SkShader> shader(double offsetX, double offsetY) const {
        if (!backdrop || !effect) return nullptr;
        float values[15];
        std::copy(uniforms, uniforms + 15, values);
        values[2] = static_cast<float>(offsetX);
        values[3] = static_cast<float>(offsetY);
        sk_sp<SkShader> children[] = {glassSample(backdrop.get(), crop.size(), SkFilterMode::kLinear)};
        if (!children[0]) return nullptr;
        return effect->makeShader(SkData::MakeWithCopy(values, sizeof(values)), children, 1);
    }
};

// software material programs specialize configuration, retaining geometry
// uniforms and their ABI so one compiled program serves every atlas position.
inline sk_sp<SkRuntimeEffect> rasterRefraction(const sk_sp<SkRuntimeEffect>& effect,
                                             const float* values,
                                             const sk_sp<SkImage>* children) {
    if (effect != refractionLensEffect() && effect != refractionEndsEffect()) return effect;
    SkPixmap pixels;
    if (!children[0]->peekPixels(&pixels)) return effect;
    std::string key(1, effect == refractionEndsEffect() ? 'e' : 'l');
    std::vector<std::pair<std::string, std::string>> literals;
    const char* types[] = {"float", "float2", "float3", "float4"};
    for (const auto& uniform : effect->uniforms()) {
        const int type = static_cast<int>(uniform.type);
        // geometry and capture coordinates change independently of the material.
        // retaining their uniforms lets one program serve every atlas position.
        const std::string name(uniform.name);
        if (uniform.isArray() || type < 0 || type > 3 ||
            name == "iSize" || name == "iRadius" || name == "iCornerRadii" ||
            name == "iMagnifyCentre" || name == "iScreenPixelPos" || name == "iImgSize" ||
            name == "iForegroundSize" ||
            name == "iLocalToPixelX" || name == "iLocalToPixelY" ||
            name == "iPixelsPerPoint" || name == "iVisibleMin" || name == "iVisibleMax" ||
            name == "iCapturePadding" || name == "iSharedMaterialProbeSize" ||
            name == "iBodyLiftExcludedRect" || name == "iBodyLiftExcludedRadius" ||
            name == "iBodyLiftExcludedScale" || name == "iMergeCount" ||
            name == "iMergeSpacing") continue;
        const int count = type + 1;
        const float* input = values + uniform.offset / sizeof(float);
        bool finite = true;
        for (int i = 0; i < count; i++) finite &= std::isfinite(input[i]);
        key.append(reinterpret_cast<const char*>(input), count * sizeof(float));
        if (!finite) continue;
        std::string literal = std::string(types[type]) + "(";
        for (int i = 0; i < count; i++) {
            char number[48];
            std::snprintf(number, sizeof(number), "%.9g", static_cast<double>(input[i]));
            if (i) literal += ",";
            literal += number;
            if (input[i] == 0 && std::signbit(input[i])) literal += ".0";
        }
        literal += ")";
        literals.emplace_back(name, std::move(literal));
    }
    static std::unordered_map<std::string, sk_sp<SkRuntimeEffect>> compiled;
    const auto cached = compiled.find(key);
    if (cached != compiled.end()) return cached->second;
    std::string source = effect->source();
    const size_t body = source.find(';', source.rfind("uniform ")) + 1;
    for (const auto& [name, literal] : literals) {
        size_t at = body;
        const auto identifier = [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '_';
        };
        while ((at = source.find(name, at)) != std::string::npos) {
            const size_t end = at + name.size();
            if ((at == 0 || !identifier(source[at - 1])) &&
                (end == source.size() || !identifier(source[end]))) {
                source.replace(at, name.size(), literal);
                at += literal.size();
            } else {
                at = end;
            }
        }
    }
    auto [made, error] = SkRuntimeEffect::MakeForShader(SkString(source.c_str()));
    if (!made) SkDebugf("peach: raster refraction did not compile: %s\n", error.c_str());
    // bound programs retained by changing app configurations and animations.
    if (compiled.size() >= 32) compiled.clear();
    compiled.emplace(std::move(key), made);
    return made;
}

// settled glass at its device rect, or the effect over its children
struct Material {
    sk_sp<SkRuntimeEffect> effect;
    sk_sp<SkImage> children[4];
    SkISize sizes[4];
    // each child's pixel at the origin of the coordinates the effect samples
    float origins[4][2] = {};
    bool sampled = false;
    float sampleMatrix[9] = {};
    sk_sp<SkImage> composite;
    double output[4] = {};
    double ring = 0;
    std::vector<float> uniforms;

    // the composite blit, under the inverse of the canvas matrix as
    // CanvasKit.Matrix.invert computes it; false when the matrix inverts to
    // nothing
    bool blit(SkCanvas* canvas) const {
        double m[9];
        totalMatrix(canvas, m);
        double inverse[9];
        if (!invertMatrix(m, inverse)) return false;
        SkPaint paint;
        paint.setBlendMode(SkBlendMode::kSrc);
        canvas->save();
        concat(canvas, inverse);
        const double x = output[0];
        const double y = output[1];
        const double w = output[2];
        const double h = output[3];
        canvas->drawImageRect(
                composite.get(),
                SkRect::MakeLTRB(0, 0, static_cast<float>(w), static_cast<float>(h)),
                SkRect::MakeLTRB(static_cast<float>(x), static_cast<float>(y),
                                 static_cast<float>(x + w), static_cast<float>(y + h)),
                SkSamplingOptions(SkFilterMode::kNearest, SkMipmapMode::kNone), &paint,
                SkCanvas::kFast_SrcRectConstraint);
        canvas->restore();
        return true;
    }

    // the effect over its children across the rect grown by the ring, at the
    // glass origin; false when a shader could not be made
    bool shade(SkCanvas* canvas, const float* values, double x, double y, double w,
               double h) const {
        if (!effect) return false;
        SkMatrix local;
        if (sampled) local.set9(sampleMatrix);
        sk_sp<SkShader> shaders[4];
        for (int i = 0; i < 4; i++) {
            if (!children[i]) return false;
            const SkMatrix shift = SkMatrix::Translate(-origins[i][0], -origins[i][1]);
            const bool shifted = origins[i][0] != 0 || origins[i][1] != 0;
            shaders[i] = glassSample(children[i].get(), sizes[i], SkFilterMode::kLinear,
                                     i == 0 && sampled ? &local : shifted ? &shift : nullptr);
            if (!shaders[i]) return false;
        }
        const sk_sp<SkRuntimeEffect> specialized = rasterRefraction(effect, values, children);
        if (!specialized) return false;
        const sk_sp<SkShader> shader = specialized->makeShader(
                SkData::MakeWithCopy(values, uniforms.size() * sizeof(float)), shaders, 4);
        if (!shader) return false;
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setShader(shader);
        canvas->save();
        canvas->translate(static_cast<float>(x), static_cast<float>(y));
        const double left = -ring;
        canvas->drawRect(SkRect::MakeLTRB(static_cast<float>(left), static_cast<float>(left),
                                          static_cast<float>(left + (w + 2 * ring)),
                                          static_cast<float>(left + (h + 2 * ring))),
                         paint);
        canvas->restore();
        return true;
    }

    bool draw(SkCanvas* canvas, const float* values, double x, double y, double w,
              double h) const {
        return composite ? blit(canvas) : shade(canvas, values, x, y, w, h);
    }
};

// the live visit, including the frame surface, authored tag, density, opacity,
// portal and layer context, matrix and box.
enum BackdropCensus {
    kUIKitDraws, kUIKitLevels, kUIKitCropPixels,
    kRefractDraws, kRefractLevels, kRefractCropPixels,
    kMaterialDraws, kMaterialCropPixels, kBackdropCensusCount
};

struct Key {
    double* census = nullptr;
    int slot = -1;
    size_t operation = 0;
    double surface = 0;
    double epoch = 0;
    double gen = 0;
    double tag = 0;
    double dpr = 0;
    double paintEpoch = 0;
    double opacity = 0;
    double portal = 0;
    double layered = 0;
    double w = 0;
    double h = 0;
    double matrix[9] = {};
    double x = 0;
    double y = 0;
    // the walk repaints a damage region from the bottom up, which the source
    // proof checks covers the crop
    bool damaged = false;
    bool appMotion = false;
    // content that never classified may hold the glass's first ink reader
    bool contentUnclassified = false;
};

// frame state belongs to the surface; authored glass programs own no images.
class GlassTable {
public:
    void frame(double surface, double width, double height, double epoch) {
        surface_ = surface;
        epoch_ = epoch;
        inks_.clear();
        samples_.clear();
        sampleReaches_.clear();
        movedBounds_.clear();
    }
    double surface() const { return surface_; }
    double epoch() const { return epoch_; }
    std::unordered_map<double, Ink>& inks() { return inks_; }
    void setInk(double id, const Ink& ink) { inks_[id] = ink; }
    // each replayed glass's backdrop sample bounds, kept apart: a union across
    // unrelated glasses would grow a clip that slices one of them over all
    void sample(const peach_damage::Rect& bounds) {
        samples_.push_back(bounds);
        sampleReaches_.push_back(INFINITY);
    }
    void setSampleReach(size_t index, double reach) {
        if (index < sampleReaches_.size()) sampleReaches_[index] = reach;
    }
    void moved(const peach_damage::Rect& bounds) { movedBounds_.push_back(bounds); }
    const std::vector<peach_damage::Rect>& samples() const { return samples_; }
    const std::vector<double>& sampleReaches() const { return sampleReaches_; }
    const std::vector<peach_damage::Rect>& movedBounds() const { return movedBounds_; }
private:
    double surface_ = 0, epoch_ = 0;
    std::unordered_map<double, Ink> inks_;
    std::vector<peach_damage::Rect> samples_;
    std::vector<double> sampleReaches_;
    std::vector<peach_damage::Rect> movedBounds_;
};

struct GlassPyramid {
    sk_sp<SkImage> level0;
    sk_sp<SkImage> atlas;
    std::vector<double> rects;
    int depth = 0;
};

struct GlassPyramidKey {
    uint32_t image;
    std::array<double, 4> capture;
    int width, height, sampledDepth;
    const SkRuntimeEffect* outerWarpEffect;
    std::vector<double> outerWarp;
    bool operator==(const GlassPyramidKey&) const = default;
};

// persistent backdrop captures own images, damage invalidation and the byte
// budget. authored programs survive an image's eviction.
class GlassBackdropCache {
public:
    void setConstrainedMemory(bool constrained) {
        maxBytes_ = constrained ? kConstrainedBackdropBytes : kBackdropBytes;
        prune();
    }

    int frame(double surface, double dpr, const peach_damage::Damage* source,
              const peach_damage::Damage* portal,
              const std::vector<peach_damage::Rect>* sourceBoxes = nullptr,
              const std::vector<peach_damage::Rect>* portalBoxes = nullptr) {
        auto found = surfaces_.find(surface);
        if (found == surfaces_.end()) return 0;
        Surface& cache = found->second;
        cache.used = ++tick_;
        cache.paint++;
        for (auto it = cache.moving.begin(); it != cache.moving.end();) {
            if (it->second.paint < cache.paint - 1) {
                releaseMotion(cache, it->second);
                it = cache.moving.erase(it);
            } else ++it;
        }
        int invalidated = 0;
        for (auto it = cache.entries.begin(); it != cache.entries.end();) {
            const Entry& entry = it->second;
            const bool sourceHits = sourceBoxes ? touchesAny(*sourceBoxes, entry, dpr)
                                                : (!source || touches(*source, entry, dpr));
            const bool portalHits = entry.portal &&
                                    (portalBoxes ? touchesAny(*portalBoxes, entry, dpr)
                                                 : (portal && touches(*portal, entry, dpr)));
            if (sourceHits || portalHits) {
                if (entry.inputs.empty()) it = erase(cache, it);
                else { it->second.pending = true; ++it; }
                invalidated++;
            } else {
                ++it;
            }
        }
        return invalidated;
    }

    int contentDamage(double surface, double glassId, bool portal,
                      const peach_damage::Damage& damage, double dpr) {
        auto found = surfaces_.find(surface);
        if (found == surfaces_.end()) return 0;
        Surface& cache = found->second;
        const int64_t selfTag = static_cast<int64_t>(glassId);
        const std::string self = "number:" + std::to_string(selfTag);
        int invalidated = 0;
        for (auto it = cache.entries.begin(); it != cache.entries.end();) {
            const Entry& entry = it->second;
            if (it->first != self && !(selfTag != 0 && entry.ownerTag == selfTag) &&
                (entry.portal || !portal) && touches(damage, entry, dpr)) {
                if (entry.inputs.empty()) it = erase(cache, it);
                else { it->second.pending = true; ++it; }
                invalidated++;
            } else {
                ++it;
            }
        }
        return invalidated;
    }

    sk_sp<SkImage> get(double surface, const std::string& key,
                       const std::string& snapshot, bool layered,
                       const std::vector<double>* inputs = nullptr, bool requireProof = false) {
        refused_ = false;
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return nullptr;
        Surface& cache = owner->second;
        cache.used = ++tick_;
        auto found = cache.entries.find(key);
        if (found == cache.entries.end()) return nullptr;
        Entry& entry = found->second;
        // damage reaching an entry's crop erases it or marks it pending, so an
        // untouched entry still holds; a pending one needs an unchanged source
        // proof, which this frame's proof then replaces
        if (entry.snapshot != snapshot || entry.layered != layered ||
            ((entry.pending || requireProof) &&
             (!inputs || entry.inputs.size() != inputs->size() ||
              !prefixMatches(entry.inputs, *inputs)))) {
            erase(cache, found);
            refused_ = true;
            return nullptr;
        }
        if (inputs && !entry.pending && !requireProof) entry.inputs = *inputs;
        entry.pending = false;
        entry.used = ++tick_;
        lastScale_ = entry.scale;
        return entry.image;
    }

    // an entry whose snapshot rect already changed (the glass moved or resized)
    bool snapshotMismatch(double surface, const std::string& key,
                          const std::string& snapshot) const {
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return false;
        auto found = owner->second.entries.find(key);
        return found != owner->second.entries.end() && found->second.snapshot != snapshot;
    }

    // a padded backdrop entry covering a slightly moving/stretching glass on the same texel grid
    bool paddedRect(double surface, const std::string& key, int64_t tag, double f,
                    double x0, double y0, double x1, double y1,
                    double& outX0, double& outY0, double& outX1, double& outY1) const {
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return false;
        auto found = owner->second.entries.find(key);
        if (found == owner->second.entries.end()) return false;
        const Entry& entry = found->second;
        if (entry.ownerTag != tag || entry.padF != f || !(entry.padF > 0)) return false;
        if (entry.padX0 > x0 || entry.padY0 > y0 || entry.padX1 < x1 || entry.padY1 < y1)
            return false;
        outX0 = entry.padX0;
        outY0 = entry.padY0;
        outX1 = entry.padX1;
        outY1 = entry.padY1;
        return true;
    }

    void setPaddedRect(double surface, const std::string& key, double f,
                       double x0, double y0, double x1, double y1) {
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return;
        auto found = owner->second.entries.find(key);
        if (found == owner->second.entries.end()) return;
        Entry& entry = found->second;
        entry.padF = f;
        entry.padX0 = x0;
        entry.padY0 = y0;
        entry.padX1 = x1;
        entry.padY1 = y1;
    }

    // an entry no damage reached since its image was proven, which replays
    // without reading its source again
    bool clean(double surface, const std::string& key, const std::string& snapshot,
               bool layered, const std::vector<double>* prefix = nullptr) const {
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return false;
        auto found = owner->second.entries.find(key);
        return found != owner->second.entries.end() && !found->second.pending &&
               !found->second.inputs.empty() && found->second.snapshot == snapshot &&
               found->second.layered == layered &&
               (!prefix || prefixMatches(found->second.inputs, *prefix));
    }

    struct UIKitPyramid {
        GlassPyramidKey key;
        GlassPyramid pyramid;
    };

    sk_sp<SkImage> uikitAlias(double surface, const std::string& key,
                              const std::string& snapshot, const std::vector<double>& inputs,
                              std::shared_ptr<const UIKitPyramid>& pyramid) const {
        const auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return nullptr;
        const auto found = owner->second.entries.find(key);
        if (found == owner->second.entries.end() || found->second.snapshot != snapshot ||
            found->second.alternateInputs != inputs) return nullptr;
        pyramid = found->second.pyramid;
        return found->second.image;
    }

    void noteUIKitAlias(double surface, const std::string& key, std::vector<double> inputs) {
        const auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return;
        const auto found = owner->second.entries.find(key);
        if (found != owner->second.entries.end()) found->second.alternateInputs = std::move(inputs);
    }

    double lastScale() const { return lastScale_; }
    // the last get found an entry for the key and discarded it
    bool refused() const { return refused_; }

    sk_sp<SkImage> motion(double surface, const std::string& key,
                          const std::string& snapshot, int sigmaPx, bool staticBackdrop) {
        motionOut_[0] = 0;
        motionOut_[1] = 0;
        Surface& cache = owner(surface);
        auto found = cache.moving.find(key);
        if (found != cache.moving.end() && found->second.paint == cache.paint) {
            motionOut_[0] = found->second.held < settledPaints_ ? 1 : 0;
            return nullptr;
        }
        const bool consecutive = found != cache.moving.end() &&
                                 found->second.paint == cache.paint - 1;
        const int held = !consecutive ? settledPaints_ : found->second.snapshot == snapshot
                ? std::min(found->second.held + 1, settledPaints_) : 0;
        const bool moving = held < settledPaints_;
        motionOut_[0] = moving ? 1 : 0;
        const bool frozen = staticBackdrop && moving && found != cache.moving.end() &&
                            found->second.sigmaPx == sigmaPx &&
                            (held == 0 || found->second.image);
        Moving& record = cache.moving[key];
        record.paint = cache.paint;
        record.snapshot = snapshot;
        record.sigmaPx = sigmaPx;
        record.held = held;
        if (frozen) {
            record.used = cache.used;
            if (record.image) return record.image;
            motionOut_[1] = 1;
        } else releaseMotion(cache, record);
        return nullptr;
    }

    void storeMotion(double surface, const std::string& key, const sk_sp<SkImage>& image) {
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return;
        Surface& cache = owner->second;
        auto found = cache.moving.find(key);
        if (found == cache.moving.end()) return;
        releaseMotion(cache, found->second);
        if (!image || imageBytes(image) > maxBytes_) return;
        ++cache.frozen;
        bytes_ += imageBytes(image);
        found->second.image = image;
        prune(&cache, &found->second);
    }

    double* motionStatus() { return motionOut_; }

    bool store(double surface, const std::string& key, const std::string& snapshot,
               double imageHandle, double scale, int cropX, int cropY, int cropW, int cropH,
               bool portal, bool layered, const std::vector<double>* inputs = nullptr,
               int64_t ownerTag = 0) {
        const sk_sp<SkImage> image = imageRef(imageHandle);
        if (!image || imageBytes(image) > maxBytes_) return false;
        Surface& cache = owner(surface);
        if (auto previous = cache.entries.find(key); previous != cache.entries.end()) {
            erase(cache, previous);
        }
        Entry entry;
        entry.image = image;
        if (inputs) entry.inputs = *inputs;
        entry.ownerTag = ownerTag;
        entry.snapshot = snapshot;
        entry.scale = scale;
        entry.cropX = cropX;
        entry.cropY = cropY;
        entry.cropW = cropW;
        entry.cropH = cropH;
        entry.portal = portal;
        entry.layered = layered;
        entry.used = ++tick_;
        bytes_ += imageBytes(image);
        cache.entries.emplace(key, std::move(entry));
        prune(&cache);
        return cache.entries.find(key) != cache.entries.end();
    }

    std::shared_ptr<const UIKitPyramid> pyramid(double surface, const std::string& key) const {
        const auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return nullptr;
        const auto found = owner->second.entries.find(key);
        return found == owner->second.entries.end() || found->second.pending
                       ? nullptr : found->second.pyramid;
    }

    void setPyramid(double surface, const std::string& key,
                    std::shared_ptr<const UIKitPyramid> pyramid) {
        const auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return;
        Surface& cache = owner->second;
        const auto found = cache.entries.find(key);
        if (found == cache.entries.end() || found->second.pending) return;
        Entry& entry = found->second;
        bytes_ -= pyramidBytes(entry.pyramid);
        entry.pyramid = std::move(pyramid);
        bytes_ += pyramidBytes(entry.pyramid);
        prune();
    }

    sk_sp<SkImage> source(double surface, const std::string& key) {
        const auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return nullptr;
        const auto found = owner->second.entries.find(key);
        return found == owner->second.entries.end() || found->second.pending
                       ? nullptr : found->second.source;
    }

    sk_sp<SkImage> narrow(double surface, const std::string& key, double sigma) {
        const auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return nullptr;
        const auto found = owner->second.entries.find(key);
        return found == owner->second.entries.end() || found->second.pending ||
                       found->second.narrowSigma != sigma ? nullptr : found->second.narrow;
    }

    void sources(double surface, const std::string& key, sk_sp<SkImage> source,
                  sk_sp<SkImage> narrow, double sigma) {
        const auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return;
        Surface& cache = owner->second;
        const auto found = cache.entries.find(key);
        if (found == cache.entries.end() || found->second.inputs.empty()) return;
        Entry& entry = found->second;
        bytes_ -= imageBytes(entry.source) + imageBytes(entry.narrow);
        entry.source = std::move(source);
        entry.narrow = narrow == entry.source ? nullptr : std::move(narrow);
        entry.narrowSigma = sigma;
        bytes_ += imageBytes(entry.source) + imageBytes(entry.narrow);
        prune();
    }

    sk_sp<SkImage> composite(double surface, const std::string& key,
                             const std::string& compositeKey, int width, int height) {
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return nullptr;
        auto found = owner->second.entries.find(key);
        if (found == owner->second.entries.end()) return nullptr;
        const Entry& entry = found->second;
        if (!entry.composite || entry.compositeKey != compositeKey ||
            entry.composite->width() != width || entry.composite->height() != height)
            return nullptr;
        return entry.composite;
    }

    bool setComposite(double surface, const std::string& key,
                      const std::string& compositeKey, double imageHandle) {
        auto owner = surfaces_.find(surface);
        if (owner == surfaces_.end()) return false;
        Surface& cache = owner->second;
        auto found = cache.entries.find(key);
        if (found == cache.entries.end()) return false;
        sk_sp<SkImage> image = imageRef(imageHandle);
        if (!image) return false;
        Entry& entry = found->second;
        bytes_ -= imageBytes(entry.composite);
        entry.composite = std::move(image);
        entry.compositeKey = compositeKey;
        entry.used = ++tick_;
        bytes_ += imageBytes(entry.composite);
        prune();
        return cache.entries.find(key) != cache.entries.end();
    }

    void dispose(double surface) {
        auto found = surfaces_.find(surface);
        if (found == surfaces_.end()) return;
        clear(found->second);
        surfaces_.erase(found);
    }

    void clear() {
        for (auto& [id, surface] : surfaces_) clear(surface);
        surfaces_.clear();
        bytes_ = 0;
        tick_ = 0;
    }

private:
    struct Entry {
        sk_sp<SkImage> image;
        sk_sp<SkImage> composite;
        sk_sp<SkImage> source, narrow;
        std::shared_ptr<const UIKitPyramid> pyramid;
        std::vector<double> alternateInputs;
        double narrowSigma = 0;
        std::vector<double> inputs;
        int64_t ownerTag = 0;
        bool pending = false;
        std::string snapshot;
        std::string compositeKey;
        double scale = 1;
        int cropX = 0;
        int cropY = 0;
        int cropW = 0;
        int cropH = 0;
        double padX0 = 0;
        double padY0 = 0;
        double padX1 = 0;
        double padY1 = 0;
        double padF = 0;
        bool portal = false;
        bool layered = false;
        uint64_t used = 0;
    };

    struct Moving {
        int64_t paint = 0;
        uint64_t used = 0;
        std::string snapshot;
        sk_sp<SkImage> image;
        int sigmaPx = 0;
        int held = 0;
    };

    struct Surface {
        std::unordered_map<std::string, Entry> entries;
        std::unordered_map<std::string, Moving> moving;
        size_t frozen = 0;
        int64_t paint = 0;
        uint64_t used = 0;
    };

    static bool prefixMatches(const std::vector<double>& held, const std::vector<double>& prefix) {
        const size_t n = prefix.size();
        if (held.size() < n) return false;
        const double* a = held.data();
        const double* b = prefix.data();
        for (size_t i = 0; i < n; ++i) {
            uint64_t ua, ub;
            std::memcpy(&ua, a + i, 8);
            std::memcpy(&ub, b + i, 8);
            if (ua != ub) return false;
        }
        return true;
    }

    static size_t imageBytes(const sk_sp<SkImage>& image) {
        return image ? static_cast<size_t>(image->width()) * image->height() * 4 : 0;
    }

    static size_t pyramidBytes(const std::shared_ptr<const UIKitPyramid>& pyramid) {
        return pyramid ? imageBytes(pyramid->pyramid.level0) + imageBytes(pyramid->pyramid.atlas)
                       : 0;
    }

    static bool touches(const peach_damage::Damage& damage, const Entry& entry, double dpr) {
        if (damage.none) return false;
        if (damage.full) return true;
        return damage.right * dpr > entry.cropX && damage.left * dpr < entry.cropX + entry.cropW &&
               damage.bottom * dpr > entry.cropY && damage.top * dpr < entry.cropY + entry.cropH;
    }

    static bool touchesRect(const peach_damage::Rect& r, const Entry& entry, double dpr) {
        if (!r.has || peach_damage::isEmpty(r)) return false;
        if (peach_damage::isFull(r)) return true;
        return r.right * dpr > entry.cropX && r.left * dpr < entry.cropX + entry.cropW &&
               r.bottom * dpr > entry.cropY && r.top * dpr < entry.cropY + entry.cropH;
    }

    static bool touchesAny(const std::vector<peach_damage::Rect>& boxes, const Entry& entry,
                           double dpr) {
        for (const auto& box : boxes)
            if (touchesRect(box, entry, dpr)) return true;
        return false;
    }

    Surface& owner(double id) {
        if (auto found = surfaces_.find(id); found != surfaces_.end()) {
            found->second.used = ++tick_;
            return found->second;
        }
        if (surfaces_.size() >= maxSurfaces_) {
            const auto oldest = std::min_element(surfaces_.begin(), surfaces_.end(),
                    [](const auto& a, const auto& b) { return a.second.used < b.second.used; });
            clear(oldest->second);
            surfaces_.erase(oldest);
        }
        Surface& created = surfaces_[id];
        created.used = ++tick_;
        return created;
    }

    std::unordered_map<std::string, Entry>::iterator erase(
            Surface& cache, std::unordered_map<std::string, Entry>::iterator it) {
        Entry& entry = it->second;
        bytes_ -= imageBytes(entry.image) + imageBytes(entry.composite) +
                  imageBytes(entry.source) + imageBytes(entry.narrow) + pyramidBytes(entry.pyramid);
        return cache.entries.erase(it);
    }

    void releaseMotion(Surface& cache, Moving& record) {
        if (!record.image) return;
        bytes_ -= imageBytes(record.image);
        --cache.frozen;
        record.image.reset();
    }

    void clear(Surface& cache) {
        for (auto& [key, record] : cache.moving) releaseMotion(cache, record);
        for (auto it = cache.entries.begin(); it != cache.entries.end();) it = erase(cache, it);
    }

    void prune(const Surface* cache = nullptr, const Moving* incoming = nullptr) {
        for (;;) {
            const bool local = cache && cache->entries.size() + cache->frozen > maxEntries_;
            if (!local && bytes_ <= maxBytes_) return;
            Surface* oldestSurface = nullptr;
            std::unordered_map<std::string, Entry>::iterator oldestEntry;
            Moving* oldestMotion = nullptr;
            uint64_t oldestTick = UINT64_MAX;
            for (auto& [id, candidate] : surfaces_) {
                if (local && &candidate != cache) continue;
                for (auto it = candidate.entries.begin(); it != candidate.entries.end(); ++it) {
                    if (it->second.used < oldestTick) {
                        oldestSurface = &candidate;
                        oldestEntry = it;
                        oldestMotion = nullptr;
                        oldestTick = it->second.used;
                    }
                }
                if (!candidate.frozen) continue;
                for (auto& [key, record] : candidate.moving) {
                    // cycling through more moving panels than fit must not recapture every panel.
                    if (incoming && cache == &candidate && &record != incoming) continue;
                    if (record.image && record.used < oldestTick) {
                        oldestSurface = &candidate;
                        oldestMotion = &record;
                        oldestTick = record.used;
                    }
                }
            }
            if (!oldestSurface) break;
            if (oldestMotion) releaseMotion(*oldestSurface, *oldestMotion);
            else erase(*oldestSurface, oldestEntry);
        }
    }

    std::unordered_map<double, Surface> surfaces_;
    size_t bytes_ = 0;
    uint64_t tick_ = 0;
    double motionOut_[2] = {};
    double lastScale_ = 1;
    bool refused_ = false;
    const size_t maxSurfaces_ = kBackdropSurfaces;
    const size_t maxEntries_ = kBackdropEntries;
    size_t maxBytes_ = kBackdropBytes;
    const int settledPaints_ = kBackdropSettledPaints;
};

}  // namespace peach_glass

#endif  // PEACH_PAINT_GLASS_H_
