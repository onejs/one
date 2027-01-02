#include "image_paint.h"
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
#include "../gif/abi.h"
#endif
#include "wireframe.h"
#include "decoded_resource.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <emscripten/emscripten.h>

#include "../core/image_record.h"
#include "../core/scene_stream.h"
#include "../core/sha256.h"
#include "../image/image_geometry.h"
#include "../image/image_paint_host.h"
#include "../pointer_lane.h"
#include "include/codec/SkCodec.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkImageGenerator.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkShader.h"
#include "include/core/SkVertices.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/encode/SkWebpEncoder.h"
#include "src/core/SkChecksum.h"

extern "C" void peach_box_clip(SkCanvas* canvas, double x, double y, double w, double h,
                               double tl, double tr, double br, double bl, double squircle);

namespace peach_image_paint {
namespace {

using peach_image::kNone;
using peach_image::kRepeat;
using peach_image::kStretch;

constexpr double kBlurEpsilon = 1.1920928955078125e-7;

bool axisAligned(const SkMatrix& m) {
    return m.getSkewX() == 0 && m.getSkewY() == 0 && m.getPerspX() == 0 && m.getPerspY() == 0;
}

int layerFilter(int filter, bool downscale) {
    switch (filter) {
        case kNearestMagnification: return downscale ? kSampleLinear : kSampleNearest;
        case kNearestMinification: return downscale ? kSampleNearest : kSampleLinear;
        case kTrilinear: return downscale ? kSampleMipmapped : kSampleLinear;
        case kTrilinearNearest: return downscale ? kSampleMipmapped : kSampleNearest;
        default: return filter == kSampleNearest ? kSampleNearest : kSampleLinear;
    }
}

// the sampling a draw takes: an explicit filter, an unscaled pixel copy, or
// the device footprint's mipmaps against cubic
int samplingMode(const SkMatrix& m, const double* in, bool rn) {
    if (in[8] == 1 || in[8] == 2) return static_cast<int>(in[8]);
    if (in[9] != 0) return kSampleNearest;
    const double pending = in[11];
    if (in[10] != 0 && axisAligned(m) && m[8] == 1 &&
        std::abs((in[6] - in[4]) * std::abs(m[0]) * pending - in[15]) < 0.5 &&
        std::abs((in[7] - in[5]) * std::abs(m[4]) * pending - in[16]) < 0.5) return kSampleExact;
    const double deviceW = in[12] * std::hypot(double(m[0]), double(m[3])) * pending;
    const double deviceH = in[13] * std::hypot(double(m[1]), double(m[4])) * pending;
    const bool downscale = deviceW + 0.5 < in[2] - in[0] || deviceH + 0.5 < in[3] - in[1];
    if (in[8] >= kNearestMagnification) return layerFilter(static_cast<int>(in[8]), downscale);
    // uiimageview's linear magnification preserves the value at each source texel center.
    if (rn && !downscale) return kSampleLinear;
    return in[14] != 0 && downscale ? kSampleMipmapped : kSampleCubic;
}

SkSamplingOptions samplingOptions(int mode) {
    if (mode == kSampleLinear) return SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone);
    if (mode == kSampleNearest || mode == kSampleExact)
        return SkSamplingOptions(SkFilterMode::kNearest, SkMipmapMode::kNone);
    if (mode == kSampleMipmapped) return SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear);
    return SkSamplingOptions(SkCubicResampler::Mitchell());
}

double deviceScale(const SkMatrix& m, double pending) {
    const double scale = (std::hypot(double(m[0]), double(m[3])) +
                          std::hypot(double(m[1]), double(m[4]))) / 2;
    return std::max(1e-6, scale * pending);
}

sk_sp<SkRuntimeEffect> clampedTileEffect() {
    static const sk_sp<SkRuntimeEffect> effect = SkRuntimeEffect::MakeForShader(SkString(R"(
      uniform shader image;
      uniform float2 size;
      half4 main(float2 p) {
        return image.eval(p - floor(p / size) * size);
      }
    )")).effect;
    return effect;
}

// marr-hildreth contours: two gaussian scales approximate the laplacian.
// distance to a zero crossing gives an antialiased line of constant width;
// scale-normalized contrast rejects texture without changing the line weight.
// luminance and alpha supply edges, so transparent artwork keeps its silhouette.
sk_sp<SkRuntimeEffect> contourEffect() {
    static const sk_sp<SkRuntimeEffect> effect = SkRuntimeEffect::MakeForShader(SkString(R"(
uniform shader original;
uniform shader fine;
uniform shader coarse;
uniform half4 ink;
uniform half4 paper;
uniform float4 sourceMap;
uniform float sigma;
uniform float lineWidth;
uniform float tinted;
uniform float tintAlpha;
float2 signal(half4 c) {
  float l = dot(float3(c.rgb), float3(0.299, 0.587, 0.114));
  return float2(tinted > 0.5 ? float(c.a) : l, float(c.a));
}
)"
#ifdef SK_GRAPHITE
// the wider gradient makes WebKit's first Graphite pipeline compile slower.
R"(float2 dog(float2 p) {
  return signal(fine.eval(p)) - signal(coarse.eval(p));
}
half4 main(float2 p) {
  float2 center = dog(p);
  float2 dx = (dog(p + float2(1,0)) - dog(p - float2(1,0))) * 0.5;
  float2 dy = (dog(p + float2(0,1)) - dog(p - float2(0,1))) * 0.5;
  float2 distance = abs(center) / max(sqrt(dx*dx + dy*dy), float2(0.000001));
  float2 fx = (signal(fine.eval(p + float2(1,0))) - signal(fine.eval(p - float2(1,0)))) * 0.5;
  float2 fy = (signal(fine.eval(p + float2(0,1))) - signal(fine.eval(p - float2(0,1)))) * 0.5;
  float2 strength = sqrt(fx*fx + fy*fy) * sigma;
)"
#else
// share the fine samples between gradients in the raster interpreter.
R"(float4 signals(float2 p) {
  float2 f = signal(fine.eval(p));
  return float4(f - signal(coarse.eval(p)), f);
}
half4 main(float2 p) {
  float2 center = signals(p).xy;
  float4 dx = (signals(p + float2(1,0)) - signals(p - float2(1,0))) * 0.5;
  float4 dy = (signals(p + float2(0,1)) - signals(p - float2(0,1))) * 0.5;
  float4 slope = sqrt(dx*dx + dy*dy);
  float2 distance = abs(center) / max(slope.xy, float2(0.000001));
  float2 strength = slope.zw * sigma;
)"
#endif
R"(  float2 edge = (1.0 - smoothstep(float2(lineWidth*0.5 - 0.5), float2(lineWidth*0.5 + 0.5), distance))
    * smoothstep(float2(0.02, 0.012), float2(0.055, 0.028), strength);
  // the silhouette stroke straddles the source edge; only the paper uses source coverage.
  half strokeAlpha = ink.a * half(max(edge.x, edge.y));
  half fillAlpha = paper.a * original.eval(p * sourceMap.xy + sourceMap.zw).a;
  return (half4(ink.rgb * strokeAlpha, strokeAlpha) +
    half4(paper.rgb * fillAlpha, fillAlpha) * (1.0 - strokeAlpha)) * half(tintAlpha);
}
)")).effect;
    return effect;
}

// the contour targets, sibling surfaces of the surface drawn, reused by size
struct ContourTarget {
    SkSurface* parent;
    sk_sp<SkSurface> surface;
    int width, height;
    uint64_t used;
};
std::vector<ContourTarget> contourTargets;
uint64_t contourTick = 0;

SkSurface* contourTarget(SkSurface* parent, int width, int height) {
    ++contourTick;
    for (auto& target : contourTargets) {
        if (target.parent == parent && target.width == width && target.height == height) {
            target.used = contourTick;
            return target.surface.get();
        }
    }
    auto surface = parent->makeSurface(SkImageInfo::Make(
            width, height, kRGBA_F16_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
    if (!surface) return nullptr;
    contourTargets.push_back({parent, surface, width, height, contourTick});
    while (contourTargets.size() > 4) {
        size_t oldest = 0;
        for (size_t i = 1; i < contourTargets.size(); ++i)
            if (contourTargets[i].used < contourTargets[oldest].used) oldest = i;
        if (contourTargets[oldest].surface.get() == surface.get()) break;
        contourTargets.erase(contourTargets.begin() + oldest);
    }
    return surface.get();
}

// the wireframe's contour shader over `source` within `bounds`
sk_sp<SkShader> contourShader(SkSurface* parent, sk_sp<SkShader> source, const SkRect& bounds,
                              double density, double dpr, const double* ink,
                              const double* paper, const float* tint) {
    const auto effect = contourEffect();
    if (!parent || !source || !effect || !bounds.isFinite() || !std::isfinite(density) ||
        !(density > 0) || !std::isfinite(dpr) || !(dpr > 0))
        return nullptr;
    const double sigma = 0.65 * dpr;
    const double radius = std::ceil(4 * sigma);
    const double originX = bounds.left() - radius / density;
    const double originY = bounds.top() - radius / density;
    const double rawWidth = std::ceil((bounds.right() - bounds.left()) * density) + 2 * radius;
    const double rawHeight = std::ceil((bounds.bottom() - bounds.top()) * density) + 2 * radius;
    if (!std::isfinite(rawWidth) || !std::isfinite(rawHeight) || rawWidth < 1 || rawHeight < 1 ||
        rawWidth > 16384 || rawHeight > 16384)
        return nullptr;
    const int width = static_cast<int>(rawWidth);
    const int height = static_cast<int>(rawHeight);
    sk_sp<SkShader> children[3] = {source};
    const double scales[2] = {1, 1.6};
    for (int i = 0; i < 2; ++i) {
        // half-float blur targets keep small derivatives out of 8-bit banding.
        // the extra row and column force the subrect snapshot to copy, so a
        // retained shader cannot sample a pooled target's next contents.
        SkSurface* target = contourTarget(parent, width + 1, height + 1);
        if (!target) return nullptr;
        SkCanvas* canvas = target->getCanvas();
        canvas->save();
        canvas->clear(SK_ColorTRANSPARENT);
        canvas->scale(static_cast<float>(density), static_cast<float>(density));
        canvas->translate(static_cast<float>(-originX), static_cast<float>(-originY));
        const float blur = static_cast<float>(sigma * scales[i] / density);
        SkPaint paint;
        paint.setShader(source);
        paint.setImageFilter(SkImageFilters::Blur(blur, blur, SkTileMode::kDecal, nullptr));
        canvas->drawRect(SkRect::MakeXYWH(static_cast<float>(originX), static_cast<float>(originY),
                                          static_cast<float>(width / density),
                                          static_cast<float>(height / density)),
                         paint);
        auto image = target->makeImageSnapshot(SkIRect::MakeWH(width, height));
        canvas->restore();
        if (!image) return nullptr;
        children[i + 1] = image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone));
    }
    const float uniforms[16] = {
        float(ink[0]), float(ink[1]), float(ink[2]), float(ink[3]),
        float(paper[0]), float(paper[1]), float(paper[2]), float(paper[3]),
        float(1 / density), float(1 / density), float(originX), float(originY),
        float(sigma), float(peach_wireframe::lineDevicePx(dpr, true)),
        tint ? 1.f : 0.f, tint ? tint[3] : 1.f,
    };
    const SkMatrix local = SkMatrix::MakeAll(float(1 / density), 0, float(originX),
                                             0, float(1 / density), float(originY), 0, 0, 1);
    SkRuntimeEffect::ChildPtr childPtrs[3] = {children[0], children[1], children[2]};
    return effect->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)),
                              SkSpan(childPtrs, 3), &local);
}

// where an image's two fixed edges end in a view. in one too small for both they are squeezed
// to meet halfway between where each would end (iOS 27 UIImageView, stretched and tiled)
std::pair<double, double> fixedEdges(double leading, double trailing, double span) {
    const double first = std::min(leading, span), second = std::max(span - trailing, 0.0);
    if (first <= second) return {first, second};
    return {(first + second) / 2, (first + second) / 2};
}

struct ContentsCenterAxis {
    double source[4];
    double destination[4];
};

ContentsCenterAxis contentsCenterAxis(double extent, double origin, double length,
                                     double start, double end, double sourceScale, double pixel,
                                     bool ownScale) {
    const double scale = std::isfinite(sourceScale) && sourceScale > 0 ? sourceScale : 1.0;
    const double first = std::clamp(origin * extent, 0.0, extent);
    const double second = std::clamp((origin + length) * extent, 0.0, extent);
    // the mesh covers pixel centers, which a fixed edge thinner than `pixel` can miss
    const auto fixed = [&](double edge) { return edge > 0 ? std::max(edge / scale, pixel) : 0; };
    const double leading = fixed(first), trailing = fixed(extent - second);
    const double span = std::max(0.0, end - start);
    const auto edges = fixedEdges(leading, trailing, span);
    ContentsCenterAxis axis{{0, first, second, extent},
                            {start, start + edges.first, start + edges.second, end}};
    if (ownScale && leading + trailing <= span) {
        // a widened edge shows more of the bitmap, so its line is as strong as one in a wide edge
        axis.source[1] = std::max(first, leading * scale);
        axis.source[2] = std::min(second, extent - trailing * scale);
    }
    return axis;
}

int drawContentsCenter(SkCanvas* canvas, SkImage* image, const float* dst,
                       const double* center, double sourceScale, int filter,
                       double pending, bool shrunk, SkPaint paint) {
    const auto& matrix = canvas->getTotalMatrix();
    const double deviceX = std::hypot(double(matrix[0]), double(matrix[3])) * pending;
    const double deviceY = std::hypot(double(matrix[1]), double(matrix[4])) * pending;
    // a border drawn with fewer pixels than its bitmap has is minified along its straight runs too
    const bool ownScale = shrunk && filter == kNearestMagnification && deviceX * 2 >= sourceScale &&
        deviceY * 2 >= sourceScale;
    const auto x = contentsCenterAxis(image->width(), center[0], center[2], dst[0], dst[2], sourceScale,
                                      shrunk && deviceX > 0 ? 1 / deviceX : 0, ownScale);
    const auto y = contentsCenterAxis(image->height(), center[1], center[3], dst[1], dst[3], sourceScale,
                                      shrunk && deviceY > 0 ? 1 / deviceY : 0, ownScale);
    SkPoint positions[36]{}, coordinates[36]{};
    uint16_t indices[2][54];
    int counts[2] = {};
    const bool mixed = filter >= kNearestMagnification;
    // linear would spread the corner's last pixel over half of a stretched one
    const auto sourceAt = [&](const ContentsCenterAxis& axis, int cell, int edge) {
        const double at = axis.source[cell + edge];
        if (!ownScale || cell != 1) return float(at);
        const double half = std::min(0.5, (axis.source[2] - axis.source[1]) / 2);
        return float(edge ? at - half : at + half);
    };
    for (int row = 0; row < 3; ++row) {
        if (y.destination[row] >= y.destination[row + 1]) continue;
        for (int column = 0; column < 3; ++column) {
            if (x.destination[column] >= x.destination[column + 1]) continue;
            const bool magnified = mixed && !ownScale &&
                (x.destination[column + 1] - x.destination[column]) * deviceX + 0.5 >=
                    x.source[column + 1] - x.source[column] &&
                (y.destination[row + 1] - y.destination[row]) * deviceY + 0.5 >=
                    y.source[row + 1] - y.source[row];

            const int bucket = mixed && !magnified ? 1 : 0;
            auto& count = counts[bucket];
            // tiles that meet use the same position, so fractional edges stay coincident
            // through the layer transform.
            const int upperLeft = (row * 3 + column) * 4;
            for (int corner = 0; corner < 4; ++corner) {
                const int right = corner & 1, below = corner >> 1;
                positions[upperLeft + corner] = {float(x.destination[column + right]),
                                                 float(y.destination[row + below])};
                coordinates[upperLeft + corner] = {sourceAt(x, column, right), sourceAt(y, row, below)};
            }
            indices[bucket][count++] = upperLeft;
            indices[bucket][count++] = upperLeft + 1;
            indices[bucket][count++] = upperLeft + 2;
            indices[bucket][count++] = upperLeft + 1;
            indices[bucket][count++] = upperLeft + 3;
            indices[bucket][count++] = upperLeft + 2;
        }
    }
    for (int bucket = 0; bucket < 2; ++bucket) {
        if (!counts[bucket]) continue;
        const auto mesh = SkVertices::MakeCopy(SkVertices::kTriangles_VertexMode, 36, positions,
                coordinates, nullptr, counts[bucket], indices[bucket]);
        paint.setShader(image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                samplingOptions(layerFilter(filter, bucket == 1))));
        canvas->drawVertices(mesh, SkBlendMode::kSrc, paint);
    }
    return layerFilter(filter, counts[1] != 0);
}

double jsRound(double value) { return std::floor(value + 0.5); }

}  // namespace

void drawPictureContours(SkCanvas* canvas, SkSurface* surface, const SkPicture& picture,
                         double pending, double dpr) {
    const auto cull = picture.cullRect();
    const double density = deviceScale(canvas->getTotalMatrix(), pending);
    const float outset = static_cast<float>((peach_wireframe::lineDevicePx(dpr, true) + 1) / (2 * density));
    SkRect bounds = cull.makeOutset(outset, outset);
    if (!bounds.intersect(canvas->getLocalClipBounds())) return;
    const auto ink = peach_wireframe::ink();
    const auto paper = peach_wireframe::state().ground;
    const double inkLanes[] = {ink.fR, ink.fG, ink.fB, ink.fA};
    const double paperLanes[] = {paper.fR, paper.fG, paper.fB, paper.fA};
    auto source = picture.makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                      SkFilterMode::kLinear, nullptr, &cull);
    auto shader = contourShader(surface, std::move(source), bounds, density, dpr,
                                inkLanes, paperLanes, nullptr);
    if (!shader) return;
    SkPaint paint;
    paint.setShader(std::move(shader));
    canvas->drawRect(bounds, paint);
}

sk_sp<SkShader> tiledImageShader(SkImage* image, SkSize size, const SkRect& tile, SkPoint origin) {
    if (!image || !std::isfinite(size.width()) || !std::isfinite(size.height()) ||
        size.isEmpty() || !tile.isFinite() || tile.isEmpty())
        return nullptr;
    SkPictureRecorder recorder;
    const auto bounds = SkRect::MakeSize(size);
    SkCanvas* canvas = recorder.beginRecording(bounds);
    if (!canvas) return nullptr;
    canvas->drawImageRect(image, bounds, SkSamplingOptions(SkFilterMode::kLinear));
    auto picture = recorder.finishRecordingAsPicture();
    if (!picture) return nullptr;
    const auto matrix = SkMatrix::Translate(origin.x(), origin.y());
    return picture->makeShader(
        SkTileMode::kRepeat, SkTileMode::kRepeat, SkFilterMode::kLinear, &matrix, &tile);
}

int draw(SkCanvas* canvas, SkSurface* surface, const double* in, SkImage* image,
         SkImage* const patches[9], double x, double y, double w, double h,
         const double* radii, double* out) {
    if (!canvas || !in || !image || image->width() <= 0 || image->height() <= 0) return kSampleNone;
    const int flags = static_cast<int>(in[kFlags]);
    const bool rn = flags & kRN, pointScale = flags & kPointScale, blurred = flags & kBlurred;
    const double sourceScale = std::isfinite(in[kSourceScale]) && in[kSourceScale] > 0
                                       ? in[kSourceScale] : 1.0;
    const int mode = static_cast<int>(in[kMode]);
    const double* slices = in + kSlices;
    const bool contentsCenter = flags & kContentsCenter;
    const bool hasCaps = !blurred && !contentsCenter &&
            std::any_of(slices, slices + 4, [](double inset) { return inset > 0; });
    const bool cappedRepeat = rn && hasCaps && mode == kRepeat;
    if (cappedRepeat && !(flags & kCapPatches)) return kSampleNone;
    const double imgW = image->width(), imgH = image->height();
    if (flags & kIntrinsic) {
        if (w == 0) w = imgW;
        if (h == 0) h = imgH;
    }
    const double boxX = x, boxW = w;
    x += in[kPad];
    y += in[kPad + 1];
    w -= in[kPad] + in[kPad + 2];
    h -= in[kPad + 1] + in[kPad + 3];
    if (w <= 0 || h <= 0) return kSampleNone;
    const double pending = in[kPending];

    const bool mirrored = (flags & kMirrored) != 0;
    bool saved = false;
    if (mirrored) {
        canvas->save();
        saved = true;
        canvas->translate(static_cast<float>(2 * boxX + boxW), 0);
        canvas->scale(-1, 1);
    }
    if (pointScale && cappedRepeat) {
        const SkMatrix& m = canvas->getTotalMatrix();
        const double sx = m.getScaleX() * pending, sy = m.getScaleY() * pending;
        if (axisAligned(m) && sx != 0 && sy != 0) {
            const double px = (m.getScaleX() * x + m.getTranslateX()) * pending;
            const double py = (m.getScaleY() * y + m.getTranslateY()) * pending;
            // yoga positions are float32, so a half pixel can arrive just below its tie.
            x += (jsRound(px + std::abs(px) * 0x1p-24) - px) / sx;
            y += (jsRound(py + std::abs(py) * 0x1p-24) - py) / sy;
        }
    }

    double placed[14];
    if (flags & kPlaced) {
        std::copy_n(in + kPlacement, 10, placed);
    } else {
        double place[26];
        std::copy_n(in + kPlacement, 26, place);
        place[0] = mode;
        place[2] = imgW;
        place[3] = imgH;
        place[4] = w;
        place[5] = h;
        peach_image::place(place, placed);
    }
    float src[4] = {float(placed[0]), float(placed[1]), float(placed[2]), float(placed[3])};
    const double placeW = placed[8], placeH = placed[9];
    double dx = x + placed[4], dy = y + placed[6];
    dx += placed[5];
    dy += placed[7];
    if (flags & kSwiftSnap) {
        const SkMatrix& m = canvas->getTotalMatrix();
        const double sx = m.getScaleX() * pending, sy = m.getScaleY() * pending;
        if (axisAligned(m) && sx != 0 && sy != 0) {
            const double px = (m.getScaleX() * dx + m.getTranslateX()) * pending;
            const double py = (m.getScaleY() * dy + m.getTranslateY()) * pending;
            dx += (std::floor(px + 0.5 + std::abs(px) * 0x1p-24) - px) / sx;
            dy += (std::floor(py + 0.5 + std::abs(py) * 0x1p-24) - py) / sy;
        }
    }
    float dst[4] = {float(dx), float(dy), float(dx + placeW), float(dy + placeH)};
    // skia caches mipmaps for static raster images on demand; only texture-backed
    // images need pre-uploaded mipmaps to sample them.
    const bool canMipmap = ((flags & kGpu) && image->isTextureBacked())
                               ? (flags & kMipmaps) != 0
                               : (flags & kLive) == 0 || (flags & kMipmaps) != 0;
    double sample[17] = {src[0], src[1], src[2], src[3], dst[0], dst[1], dst[2], dst[3], 0, 0, 0,
                         pending, placeW, placeH, double(canMipmap), imgW, imgH};

    const bool wireframe = flags & kWireframe;
    const float* tint = nullptr;
    float tintColor[4];
    if (in[kTint + 3] >= 0) {
        for (int i = 0; i < 4; ++i) tintColor[i] = static_cast<float>(in[kTint + i]);
        tint = tintColor;
    }
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setAlphaf(static_cast<float>(in[kAlpha]));
    if (!wireframe && !blurred) {
        if (flags & kMultiply) {
            const float matrix[20] = {
                float(in[kMultiplier]), 0, 0, 0, 0,
                0, float(in[kMultiplier + 1]), 0, 0, 0,
                0, 0, float(in[kMultiplier + 2]), 0, 0,
                0, 0, 0, 1, 0,
            };
            paint.setColorFilter(SkColorFilters::Matrix(matrix));
        } else if (tint) {
            paint.setColorFilter(SkColorFilters::Blend(
                    SkColor4f{tint[0], tint[1], tint[2], tint[3]}, SkColorSpace::MakeSRGB(),
                    SkBlendMode::kSrcIn));
        }
    }

    const bool simpleRectDraw = !wireframe && !cappedRepeat && !(contentsCenter && !blurred) &&
                                !(mode == kStretch && rn && hasCaps) && mode != kRepeat;
    const bool squareClip =
            !radii || (radii[0] <= 0 && radii[1] <= 0 && radii[2] <= 0 && radii[3] <= 0);
    bool needsClip = true;
    if (simpleRectDraw && squareClip &&
        dst[0] >= float(x) && dst[1] >= float(y) &&
        dst[2] <= float(x + w) && dst[3] <= float(y + h)) {
        if (dst[0] >= float(x + 1) && dst[1] >= float(y + 1) &&
            dst[2] <= float(x + w - 1) && dst[3] <= float(y + h - 1)) {
            needsClip = false;
        } else if (pending == 1) {
            const SkMatrix& m = canvas->getTotalMatrix();
            if (axisAligned(m) && m[8] == 1) {
                const auto whole = [](double v) { return std::isfinite(v) && std::floor(v) == v; };
                const double sx = m.getScaleX(), sy = m.getScaleY();
                const double tx = m.getTranslateX(), ty = m.getTranslateY();
                if (whole(sx * x + tx) && whole(sy * y + ty) &&
                    whole(sx * (x + w) + tx) && whole(sy * (y + h) + ty) &&
                    whole(sx * dst[0] + tx) && whole(sy * dst[1] + ty) &&
                    whole(sx * dst[2] + tx) && whole(sy * dst[3] + ty)) {
                    needsClip = false;
                }
            }
        }
    }
    if (needsClip) {
        if (!saved) {
            canvas->save();
            saved = true;
        }
        peach_box_clip(canvas, x, y, w, h, radii ? radii[0] : 0, radii ? radii[1] : 0,
                       radii ? radii[2] : 0, radii ? radii[3] : 0, in[kShape]);
    }
    int sampling = kSampleNone;
    const bool croppedRepeat = mode == kRepeat && !cappedRepeat &&
        (src[0] != 0 || src[1] != 0 || src[2] != imgW || src[3] != imgH);
    const auto repeatedCrop = [&]() {
        const float sx = placeW / imgW, sy = placeH / imgH;
        const auto tile = SkRect::MakeLTRB(src[0] * sx, src[1] * sy, src[2] * sx, src[3] * sy);
        return tiledImageShader(image, SkSize::Make(placeW, placeH), tile, {float(x), float(y)});
    };
    if (wireframe) {
        sk_sp<SkShader> source;
        SkRect bounds;
        if (mode == kRepeat) {
            const SkMatrix local = SkMatrix::MakeAll(float(placeW / imgW), 0, float(x),
                                                     0, float(placeH / imgH), float(y), 0, 0, 1);
            source = croppedRepeat ? repeatedCrop() : image->makeShader(SkTileMode::kRepeat, SkTileMode::kRepeat,
                    SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &local);
            sampling = kSampleRepeat;
            bounds = SkRect::MakeXYWH(float(x), float(y), float(w), float(h));
        } else if (src[2] > src[0] && src[3] > src[1]) {
            const double scaleX = double(dst[2] - dst[0]) / double(src[2] - src[0]);
            const double scaleY = double(dst[3] - dst[1]) / double(src[3] - src[1]);
            const SkMatrix local = SkMatrix::MakeAll(
                    float(scaleX), 0, float(dst[0] - src[0] * scaleX),
                    0, float(scaleY), float(dst[1] - src[1] * scaleY), 0, 0, 1);
            const bool mipmapped = samplingMode(canvas->getTotalMatrix(), sample, rn) == kSampleMipmapped;
            source = image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                    mipmapped ? SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear)
                              : SkSamplingOptions(SkCubicResampler{1 / 3.f, 1 / 3.f}),
                    &local);
            sampling = mipmapped ? kSampleMipmapped : kSampleCubic;
            bounds = SkRect::MakeLTRB(dst[0], dst[1], dst[2], dst[3]);
        }
        auto shader = contourShader(surface, source, bounds,
                deviceScale(canvas->getTotalMatrix(), pending), in[kDpr], in + kWireInk,
                in + kWirePaper, tint);
        if (shader) {
            paint.setShader(shader);
            paint.setStyle(SkPaint::kFill_Style);
            paint.setAntiAlias(false);
            canvas->drawRect(bounds, paint);
        }
    } else if (cappedRepeat) {
        static const SkTileMode tiles[9][2] = {
            {SkTileMode::kClamp, SkTileMode::kClamp}, {SkTileMode::kRepeat, SkTileMode::kClamp},
            {SkTileMode::kClamp, SkTileMode::kClamp}, {SkTileMode::kClamp, SkTileMode::kRepeat},
            {SkTileMode::kRepeat, SkTileMode::kRepeat}, {SkTileMode::kClamp, SkTileMode::kRepeat},
            {SkTileMode::kClamp, SkTileMode::kClamp}, {SkTileMode::kRepeat, SkTileMode::kClamp},
            {SkTileMode::kClamp, SkTileMode::kClamp},
        };
        // patches are drawn without antialiasing, so squeezed ones meet on a device pixel
        const double density = deviceScale(canvas->getTotalMatrix(), pending);
        const auto meet = [&](double leading, double trailing, double span) {
            auto edges = fixedEdges(leading, trailing, span);
            if (leading + trailing > span && density > 0)
                edges.first = edges.second = std::round(edges.first * density) / density;
            return edges;
        };
        const auto across = meet(slices[0], slices[2], w);
        const double xEdges[4] = {0, across.first, across.second, w};
        // react native shortens a positive bottom cap by one device pixel.
        // swiftui caps stay the authored points.
        const double bottom = slices[3] - (slices[3] > 0 && !pointScale ? 1 / sourceScale : 0);
        const auto down = meet(slices[1], std::max(0.0, bottom), h);
        const double yEdges[4] = {0, down.first, down.second, h};
        const auto squeeze = [](double shown, double edge) {
            return edge > 0 && shown < edge ? shown / edge : 1.0;
        };
        const double xSqueeze[3] = {squeeze(xEdges[1], slices[0]), 1, squeeze(w - xEdges[2], slices[2])};
        const double ySqueeze[3] = {squeeze(yEdges[1], slices[1]), 1, squeeze(h - yEdges[2], bottom)};
        const auto linear = SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                const int index = row * 3 + column;
                const double tileW = xEdges[column + 1] - xEdges[column];
                const double tileH = yEdges[row + 1] - yEdges[row];
                if (tileW <= 0 || tileH <= 0) continue;
                SkImage* patch = patches[index];
                if (!patch) continue;
                canvas->save();
                canvas->translate(float(x + xEdges[column]), float(y + yEdges[row]));
                canvas->scale(float(xSqueeze[column] / sourceScale), float(ySqueeze[row] / sourceScale));
                const SkRect rect = SkRect::MakeXYWH(0, 0, float(tileW * sourceScale / xSqueeze[column]),
                                                     float(tileH * sourceScale / ySqueeze[row]));
                if (pointScale) {
                    auto shader = patch->makeShader(SkTileMode::kClamp, SkTileMode::kClamp, linear);
                    const float size[2] = {float(patch->width()), float(patch->height())};
                    SkRuntimeEffect::ChildPtr child[1] = {shader};
                    if (auto effect = clampedTileEffect())
                        paint.setShader(effect->makeShader(
                                SkData::MakeWithCopy(size, sizeof(size)), SkSpan(child, 1)));
                    paint.setStyle(SkPaint::kFill_Style);
                    paint.setAntiAlias(false);
                } else {
                    paint.setShader(patch->makeShader(tiles[index][0], tiles[index][1], linear));
                    paint.setStyle(SkPaint::kFill_Style);
                }
                canvas->drawRect(rect, paint);
                paint.setShader(nullptr);
                canvas->restore();
            }
        }
        sampling = kSampleRepeat;
    } else if (contentsCenter && !blurred) {
        sampling = drawContentsCenter(canvas, image, dst, slices, sourceScale,
                static_cast<int>(in[kSampling]), pending, flags & kShrunkSurface, paint);
    } else if (mode == kStretch && rn && hasCaps) {
        const double left = jsRound(slices[0] * sourceScale), top = jsRound(slices[1] * sourceScale);
        const double right = jsRound(slices[2] * sourceScale), bottom = jsRound(slices[3] * sourceScale);
        if (left + right < imgW && top + bottom < imgH) {
            // skia sizes nine-patch corners in destination units; draw in image
            // pixels so caps keep their point size
            canvas->save();
            canvas->scale(float(1 / sourceScale), float(1 / sourceScale));
            canvas->drawImageNine(image,
                    SkIRect::MakeLTRB(int(left), int(top), int(imgW - right), int(imgH - bottom)),
                    SkRect::MakeLTRB(float(dst[0] * sourceScale), float(dst[1] * sourceScale),
                                     float(dst[2] * sourceScale), float(dst[3] * sourceScale)),
                    SkFilterMode::kLinear, &paint);
            canvas->restore();
            sampling = kSampleLinear;
        }
    }
    if (sampling == kSampleNone && croppedRepeat) {
        paint.setShader(repeatedCrop());
        canvas->drawRect(SkRect::MakeXYWH(x, y, w, h), paint);
        sampling = kSampleRepeat;
    } else if (sampling == kSampleNone && mode == kRepeat && !cappedRepeat) {
        const auto filter = in[kSampling] == double(kSampleNearest) ? kSampleNearest : kSampleLinear;
        const double tileScaleX = placeW / imgW, tileScaleY = placeH / imgH;
        if (tileScaleX > 0 && tileScaleY > 0) {
            paint.setShader(image->makeShader(SkTileMode::kRepeat, SkTileMode::kRepeat,
                    samplingOptions(filter)));
            paint.setStyle(SkPaint::kFill_Style);
            // the shader tiles in image pixels; scale them to the tile's points
            canvas->translate(float(x), float(y));
            canvas->scale(float(tileScaleX), float(tileScaleY));
            dst[0] = dst[1] = 0;
            dst[2] = float(w / tileScaleX);
            dst[3] = float(h / tileScaleY);
            canvas->drawRect(SkRect::MakeLTRB(dst[0], dst[1], dst[2], dst[3]), paint);
        }
        sampling = kSampleRepeat;
    } else if (sampling == kSampleNone) {
        sample[8] = in[kSampling];
        sample[9] = rn && mode == kNone;
        sample[10] = (flags & kLive) != 0;
        sampling = samplingMode(canvas->getTotalMatrix(), sample, rn);
        canvas->drawImageRect(image, SkRect::MakeLTRB(src[0], src[1], src[2], src[3]),
                              SkRect::MakeLTRB(dst[0], dst[1], dst[2], dst[3]),
                              samplingOptions(sampling), &paint,
                              SkCanvas::kFast_SrcRectConstraint);
    }
    if (out) {
        for (int i = 0; i < 4; ++i) {
            out[i] = src[i];
            out[4 + i] = dst[i];
        }
        out[8] = deviceScale(canvas->getTotalMatrix(), pending);
    }
    if (saved) canvas->restore();
    return sampling;
}

void drawPreplacedUnclipped(SkCanvas* canvas, const double* in, SkImage* image,
                            double x, double y, const double placed[10]) {
    if (!canvas || !in || !image || image->width() <= 0 || image->height() <= 0) return;
    const float src[4] = {float(placed[0]), float(placed[1]), float(placed[2]), float(placed[3])};
    const double placeW = placed[8], placeH = placed[9];
    const double dx = x + placed[4] + placed[5], dy = y + placed[6] + placed[7];
    const float dst[4] = {float(dx), float(dy), float(dx + placeW), float(dy + placeH)};
    const int flags = static_cast<int>(in[kFlags]);
    const bool canMipmap = ((flags & kGpu) && image->isTextureBacked())
                               ? (flags & kMipmaps) != 0
                               : (flags & kLive) == 0 || (flags & kMipmaps) != 0;
    const int mode = static_cast<int>(in[kMode]);
    double sample[17] = {
        src[0], src[1], src[2], src[3], dst[0], dst[1], dst[2], dst[3],
        in[kSampling],
        double((flags & kRN) != 0 && mode == kNone),
        double((flags & kLive) != 0),
        1.0, placeW, placeH, double(canMipmap),
        double(image->width()), double(image->height()),
    };
    const SkMatrix& m = canvas->getTotalMatrix();
    int sampling = samplingMode(m, sample, flags & kRN);
    if (sampling == kSampleCubic && (flags & kLive) && !canMipmap && in[kSampling] == 0) {
        const double deviceW = placeW * std::hypot(double(m[0]), double(m[3]));
        const double deviceH = placeH * std::hypot(double(m[1]), double(m[4]));
        // canvas live tiles without mipmaps gain no antialiasing from 16-tap
        // Mitchell cubic past 2x shrink
        if (deviceW * 2.0 <= double(src[2] - src[0]) ||
            deviceH * 2.0 <= double(src[3] - src[1])) {
            sampling = kSampleLinear;
        }
    }
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setAlphaf(static_cast<float>(in[kAlpha]));
    canvas->drawImageRect(image, SkRect::MakeLTRB(src[0], src[1], src[2], src[3]),
                          SkRect::MakeLTRB(dst[0], dst[1], dst[2], dst[3]),
                          samplingOptions(sampling), &paint,
                          SkCanvas::kFast_SrcRectConstraint);
}

namespace {
constexpr uint32_t kColorSpaceBytes = (1u << 30) - 1;
constexpr uint32_t kIndexedRaster = 1u << 30;
constexpr uint32_t kSparseRaster = 1u << 31;
constexpr uint32_t kUniformAlphaRaster = 1u << 29;
constexpr uint32_t kPackedRasterMask = kIndexedRaster | kSparseRaster | kUniformAlphaRaster;
constexpr size_t kPixelBytes = 4;

size_t rasterMaskBytes(size_t pixels) {
    return (pixels + 7) / 8;
}

void appendVarint(std::vector<uint8_t>& out, size_t value) {
    while (value >= 0x80) {
        out.push_back(static_cast<uint8_t>((value & 0x7F) | 0x80));
        value >>= 7;
    }
    out.push_back(static_cast<uint8_t>(value));
}

bool readVarint(const uint8_t* data, size_t limit, size_t& cursor, size_t& out) {
    out = 0;
    unsigned shift = 0;
    while (cursor < limit) {
        const uint8_t byte = data[cursor++];
        if (shift >= 28 && (byte & 0x80)) return false;
        out |= static_cast<size_t>(byte & 0x7F) << shift;
        if (!(byte & 0x80)) return true;
        shift += 7;
    }
    return false;
}
sk_sp<const SkData> packIndexedPixels(const uint8_t* srcBase, int width, int height,
                                      size_t srcRowBytes, SkColorType colorType,
                                      const uint8_t* prefix, size_t prefixBytes,
                                      size_t maxPayloadBytes) {
    if (width <= 0 || height <= 0 || maxPayloadBytes < 2) return nullptr;
    const size_t pixelCount = size_t(width) * size_t(height);
    const bool isAlpha8 = colorType == kAlpha_8_SkColorType;
    const bool swapRB = colorType == kBGRA_8888_SkColorType;
    const size_t bpp = isAlpha8 ? 1u : kPixelBytes;
    const bool tight = srcRowBytes == size_t(width) * bpp;
    const auto loadPixel = [&](size_t index) -> uint32_t {
        const uint8_t* p = tight
            ? srcBase + index * bpp
            : srcBase + (index / size_t(width)) * srcRowBytes + (index % size_t(width)) * bpp;
        if (isAlpha8) return static_cast<uint32_t>(*p) << 24;
        uint32_t pixel;
        std::memcpy(&pixel, p, kPixelBytes);
        if (swapRB)
            pixel = (pixel & 0xFF00FF00u) | ((pixel & 0x00FF0000u) >> 16) |
                    ((pixel & 0x000000FFu) << 16);
        return pixel;
    };
    uint32_t palette[254];
    uint32_t hashKey[512] = {};
    uint8_t hashIdx[512] = {};
    size_t paletteCount = 0;
    std::vector<uint8_t> stream;
    stream.reserve(std::min<size_t>(pixelCount / 4 + 64, maxPayloadBytes));
    const auto lookupColor = [&](uint32_t pixel) -> uint8_t {
        uint32_t slot = (pixel * 2654435761u) >> 23;
        while (true) {
            const uint8_t idx = hashIdx[slot];
            if (!idx) break;
            if (hashKey[slot] == pixel) return idx;
            slot = (slot + 1u) & 511u;
        }
        if (paletteCount >= 254) return 0;
        palette[paletteCount] = pixel;
        const uint8_t idx = static_cast<uint8_t>(++paletteCount);
        hashKey[slot] = pixel;
        hashIdx[slot] = idx;
        return idx;
    };
    for (size_t i = 0; i < pixelCount;) {
        const uint32_t pixel = loadPixel(i);
        if (!pixel) {
            size_t run = 1;
            while (i + run < pixelCount && !loadPixel(i + run)) ++run;
            stream.push_back(0x00);
            appendVarint(stream, run);
            i += run;
        } else {
            const uint8_t idx = lookupColor(pixel);
            if (!idx) return nullptr;
            size_t run = 1;
            while (i + run < pixelCount && loadPixel(i + run) == pixel) ++run;
            if (run >= 4) {
                stream.push_back(0xFF);
                appendVarint(stream, run);
                stream.push_back(idx);
            } else {
                for (size_t k = 0; k < run; ++k) stream.push_back(idx);
            }
            i += run;
        }
        if (1 + paletteCount * kPixelBytes + stream.size() > maxPayloadBytes) return nullptr;
    }
    const size_t payloadBytes = 1 + paletteCount * kPixelBytes + stream.size();
    auto packed = SkData::MakeUninitialized(prefixBytes + payloadBytes);
    auto* dest = static_cast<uint8_t*>(packed->writable_data());
    std::memcpy(dest, prefix, prefixBytes);
    uint32_t packedWidth;
    std::memcpy(&packedWidth, prefix, sizeof packedWidth);
    packedWidth |= kIndexedRaster;
    std::memcpy(dest, &packedWidth, sizeof packedWidth);
    dest[prefixBytes] = static_cast<uint8_t>(paletteCount);
    if (paletteCount)
        std::memcpy(dest + prefixBytes + 1, palette, paletteCount * kPixelBytes);
    if (!stream.empty())
        std::memcpy(dest + prefixBytes + 1 + paletteCount * kPixelBytes, stream.data(), stream.size());
    return packed;
}

void copyRgbaPixels(const SkPixmap& pm, uint8_t* dst, size_t dstRowBytes) {
    const int width = pm.width();
    const int height = pm.height();
    const auto ct = pm.colorType();
    const bool isAlpha8 = ct == kAlpha_8_SkColorType;
    const bool swapRB = ct == kBGRA_8888_SkColorType;
    const auto* srcBase = static_cast<const uint8_t*>(pm.addr());
    const size_t srcRowBytes = pm.rowBytes();
    if (!isAlpha8 && !swapRB && srcRowBytes == dstRowBytes) {
        std::memcpy(dst, srcBase, dstRowBytes * size_t(height));
        return;
    }
    for (int y = 0; y < height; ++y) {
        const uint8_t* srcRow = srcBase + size_t(y) * srcRowBytes;
        uint8_t* dstRow = dst + size_t(y) * dstRowBytes;
        if (isAlpha8) {
            for (int x = 0; x < width; ++x) {
                const uint32_t pixel = static_cast<uint32_t>(srcRow[x]) << 24;
                std::memcpy(dstRow + size_t(x) * kPixelBytes, &pixel, kPixelBytes);
            }
        } else if (!swapRB) {
            std::memcpy(dstRow, srcRow, dstRowBytes);
        } else {
            for (int x = 0; x < width; ++x) {
                uint32_t pixel;
                std::memcpy(&pixel, srcRow + size_t(x) * kPixelBytes, kPixelBytes);
                pixel = (pixel & 0xFF00FF00u) | ((pixel & 0x00FF0000u) >> 16) |
                        ((pixel & 0x000000FFu) << 16);
                std::memcpy(dstRow + size_t(x) * kPixelBytes, &pixel, kPixelBytes);
            }
        }
    }
}
}

sk_sp<const SkData> tryIndexedRaster(const SkPixmap& pm, size_t maxBytes) {
    const auto ct = pm.colorType();
    if ((ct != kRGBA_8888_SkColorType && ct != kBGRA_8888_SkColorType &&
         ct != kAlpha_8_SkColorType) || !pm.addr())
        return nullptr;
    const size_t pixelBytes = size_t(pm.width()) * size_t(pm.height()) * kPixelBytes;
    if (pixelBytes < 256 || pixelBytes > peach_core_scene::SceneStream::kMaxBytes) return nullptr;
    const auto space = pm.refColorSpace();
    const auto encodedSpace = space ? space->serialize() : nullptr;
    const size_t spaceSize = encodedSpace ? encodedSpace->size() : 0;
    const size_t prefixBytes = 12 + spaceSize;
    if (maxBytes <= prefixBytes) return nullptr;
    const size_t maxPayloadBytes = std::min(pixelBytes - 1, maxBytes - prefixBytes);
    std::vector<uint8_t> prefix(prefixBytes);
    const uint32_t size[3] = {static_cast<uint32_t>(pm.width()), static_cast<uint32_t>(pm.height()),
        static_cast<uint32_t>(spaceSize) | (static_cast<uint32_t>(pm.alphaType()) << 30)};
    std::memcpy(prefix.data(), size, sizeof size);
    if (spaceSize) std::memcpy(prefix.data() + 12, encodedSpace->data(), spaceSize);
    return packIndexedPixels(static_cast<const uint8_t*>(pm.addr()), pm.width(), pm.height(),
                             pm.rowBytes(), ct, prefix.data(), prefixBytes, maxPayloadBytes);
}

sk_sp<const SkData> rasterImage(SkImage* image, bool pack) {
    if (!image || image->width() <= 0 || image->height() <= 0) return SkData::MakeEmpty();
    const auto space = image->refColorSpace();
    const auto encodedSpace = space ? space->serialize() : nullptr;
    const size_t spaceSize = encodedSpace ? encodedSpace->size() : 0;
    const auto info = SkImageInfo::Make(image->width(), image->height(), kRGBA_8888_SkColorType, image->alphaType(), space);
    const size_t row = info.minRowBytes();
    const size_t pixelBytes = info.computeByteSize(row);
    if (!pixelBytes || pixelBytes == SIZE_MAX) return SkData::MakeEmpty();
    const size_t prefixBytes = 12 + spaceSize;
    const uint32_t size[3] = {static_cast<uint32_t>(info.width()), static_cast<uint32_t>(info.height()),
        static_cast<uint32_t>(spaceSize) | (static_cast<uint32_t>(info.alphaType()) << 30)};
    const bool canPack = pack && pixelBytes >= 256 && pixelBytes <= peach_core_scene::SceneStream::kMaxBytes;
    SkPixmap peeked;
    const bool directPeek = image->peekPixels(&peeked) && peeked.addr() &&
        (peeked.colorType() == kRGBA_8888_SkColorType ||
         peeked.colorType() == kBGRA_8888_SkColorType ||
         peeked.colorType() == kAlpha_8_SkColorType);
    if (canPack && directPeek) {
        std::vector<uint8_t> prefix(prefixBytes);
        std::memcpy(prefix.data(), size, sizeof size);
        if (spaceSize) std::memcpy(prefix.data() + 12, encodedSpace->data(), spaceSize);
        if (auto indexed = packIndexedPixels(static_cast<const uint8_t*>(peeked.addr()),
                peeked.width(), peeked.height(), peeked.rowBytes(), peeked.colorType(),
                prefix.data(), prefixBytes, pixelBytes - 1))
            return indexed;
    }
    auto data = SkData::MakeUninitialized(prefixBytes + pixelBytes);
    auto* out = static_cast<uint8_t*>(data->writable_data());
    std::memcpy(out, size, sizeof size);
    if (spaceSize) std::memcpy(out + 12, encodedSpace->data(), spaceSize);
    if (directPeek) {
        copyRgbaPixels(peeked, out + prefixBytes, row);
    } else {
        if (!image->readPixels(nullptr, info, out + prefixBytes, row, 0, 0))
            return SkData::MakeEmpty();
    }
    if (!canPack) return data;
    if (!directPeek) {
        if (auto indexed = packIndexedPixels(out + prefixBytes, info.width(), info.height(), row,
                kRGBA_8888_SkColorType, out, prefixBytes, pixelBytes - 1))
            return indexed;
    }
    const auto packedRaster = [&](size_t payloadBytes, uint32_t packing) {
        auto packed = SkData::MakeUninitialized(prefixBytes + payloadBytes);
        auto* dest = static_cast<uint8_t*>(packed->writable_data());
        std::memcpy(dest, out, prefixBytes);
        const uint32_t packedWidth = size[0] | packing;
        std::memcpy(dest, &packedWidth, sizeof packedWidth);
        return packed;
    };
    const size_t pixelCount = pixelBytes / kPixelBytes;
    const uint8_t* src = out + prefixBytes;
    if (pixelBytes < 4096) return data;
    const uint8_t alpha = src[3];
    size_t uniform = 1;
    while (uniform < pixelCount && src[uniform * kPixelBytes + 3] == alpha) ++uniform;
    if (uniform == pixelCount) {
        auto packed = packedRaster(1 + pixelCount * 3, kUniformAlphaRaster);
        auto* dest = static_cast<uint8_t*>(packed->writable_data()) + prefixBytes;
        *dest++ = alpha;
        for (size_t i = 0; i < pixelCount; ++i)
            std::memcpy(dest + i * 3, src + i * kPixelBytes, 3);
        return packed;
    }
    if (info.isOpaque()) return data;
    // multi-color pictures (e.g. color emoji) fall back to a 1-bit transparency mask.
    const size_t maskBytes = rasterMaskBytes(pixelCount);
    auto packed = packedRaster(pixelBytes - 1, kSparseRaster);
    auto* dest = static_cast<uint8_t*>(packed->writable_data());
    auto* mask = dest + prefixBytes;
    std::memset(mask, 0, maskBytes);
    size_t end = prefixBytes + maskBytes;
    for (size_t i = 0; i < pixelCount; ++i) {
        uint32_t pixel;
        std::memcpy(&pixel, out + prefixBytes + i * kPixelBytes, kPixelBytes);
        if (!pixel) continue;
        if (end + kPixelBytes > packed->size()) return data;
        mask[i / 8] |= 1u << (i % 8);
        std::memcpy(dest + end, &pixel, kPixelBytes);
        end += kPixelBytes;
    }
    return packed->shareSubset(0, end);
}
namespace {
bool unpackRaster(uint32_t packing, size_t pixelCount, const uint8_t* pixels, size_t storedBytes,
                  uint8_t* output) {
    if (packing == kUniformAlphaRaster) {
        if (storedBytes != 1 + pixelCount * 3) return false;
        if (!output) return true;
        for (size_t i = 0; i < pixelCount; ++i) {
            auto* pixel = output + i * kPixelBytes;
            std::memcpy(pixel, pixels + 1 + i * 3, 3);
            pixel[3] = pixels[0];
        }
        return true;
    }
    if (packing == kIndexedRaster) {
        if (storedBytes < 1) return false;
        const size_t paletteCount = pixels[0];
        if (paletteCount > 254) return false;
        size_t read = 1 + paletteCount * kPixelBytes;
        if (read > storedBytes) return false;
        uint32_t palette[254];
        if (paletteCount) std::memcpy(palette, pixels + 1, paletteCount * kPixelBytes);

        size_t i = 0;
        while (read < storedBytes) {
            const uint8_t tag = pixels[read++];
            if (tag == 0x00) {
                size_t run = 0;
                if (!readVarint(pixels, storedBytes, read, run) || !run || run > pixelCount - i)
                    return false;
                if (output) std::memset(output + i * kPixelBytes, 0, run * kPixelBytes);
                i += run;
            } else if (tag == 0xFF) {
                size_t run = 0;
                if (!readVarint(pixels, storedBytes, read, run) || read >= storedBytes)
                    return false;
                const uint8_t idx = pixels[read++];
                if (!idx || idx > paletteCount || !run || run > pixelCount - i) return false;
                if (output) {
                    for (size_t k = 0; k < run; ++k)
                        std::memcpy(output + (i + k) * kPixelBytes, &palette[idx - 1], kPixelBytes);
                }
                i += run;
            } else {
                if (tag > paletteCount || i >= pixelCount) return false;
                if (output) std::memcpy(output + i * kPixelBytes, &palette[tag - 1], kPixelBytes);
                ++i;
            }
        }
        return i == pixelCount;
    }
    const size_t maskBytes = rasterMaskBytes(pixelCount);
    if (maskBytes > storedBytes) return false;
    size_t read = maskBytes;
    for (size_t i = 0; i < maskBytes; ++i) {
        const size_t count = std::min<size_t>(8, pixelCount - i * 8);
        const unsigned mask = pixels[i] & ((1u << count) - 1);
        const size_t bytes = std::popcount(mask) * kPixelBytes;
        if (bytes > storedBytes - read) return false;
        if (output) {
            for (size_t j = 0; j < count; ++j) {
                if (mask & (1u << j)) {
                    std::memcpy(output, pixels + read, kPixelBytes);
                    read += kPixelBytes;
                } else {
                    std::memset(output, 0, kPixelBytes);
                }
                output += kPixelBytes;
            }
        } else {
            read += bytes;
        }
    }
    return read == storedBytes;
}

// the lazy image borrows its generator's id until the last reference goes away.
std::unordered_set<uint32_t> transparentRasters;

class PackedRasterGenerator final : public SkImageGenerator {
public:
    PackedRasterGenerator(const SkImageInfo& info, uint32_t packing, sk_sp<SkData> data)
        : SkImageGenerator(info), packing_(packing), data_(std::move(data)) {
        // a validated indexed raster with no palette contains only transparent runs.
        if (packing_ == kIndexedRaster && !info.isOpaque() && !data_->bytes()[0])
            transparentRasters.insert(uniqueID());
    }

    ~PackedRasterGenerator() override { transparentRasters.erase(uniqueID()); }

private:
    bool onGetPixels(const SkImageInfo& info, void* pixels, size_t rowBytes, const Options&) override {
        const auto& source = getInfo();
        if (info.dimensions() != source.dimensions()) return false;
        const size_t count = size_t(source.width()) * source.height();
        if (info == source && rowBytes == source.minRowBytes())
            return unpackRaster(packing_, count, data_->bytes(), data_->size(), static_cast<uint8_t*>(pixels));
        SkBitmap bitmap;
        return bitmap.tryAllocPixels(source) &&
            unpackRaster(packing_, count, data_->bytes(), data_->size(), static_cast<uint8_t*>(bitmap.getPixels())) &&
            bitmap.readPixels(info, pixels, rowBytes, 0, 0);
    }

    uint32_t packing_;
    sk_sp<SkData> data_;
};

sk_sp<SkImage> decodeRasterImage(const void* bytes, size_t length, bool deferred) {
    if (length < 12) return nullptr;
    uint32_t size[3];
    std::memcpy(size, bytes, sizeof size);
    const uint32_t packing = size[0] & kPackedRasterMask;
    if (packing && (packing & (packing - 1))) return nullptr;
    size[0] &= ~kPackedRasterMask;
    const size_t spaceSize = size[2] & kColorSpaceBytes;
    const auto alpha = static_cast<SkAlphaType>(size[2] >> 30);
    if (!size[0] || !size[1] || size[0] > 32768 || size[1] > 32768 || spaceSize > length - 12)
        return nullptr;
    const uint64_t pixelCount = uint64_t(size[0]) * size[1];
    const uint64_t pixelBytes = pixelCount * kPixelBytes;
    const size_t storedBytes = length - 12 - spaceSize;
    if (packing ? pixelBytes > peach_core_scene::SceneStream::kMaxBytes || storedBytes >= pixelBytes
                : storedBytes != pixelBytes) return nullptr;
    const auto* input = static_cast<const uint8_t*>(bytes);
    const auto space = spaceSize ? SkColorSpace::Deserialize(input + 12, spaceSize) : nullptr;
    if (spaceSize && !space) return nullptr;
    const auto info = SkImageInfo::Make(size[0], size[1], kRGBA_8888_SkColorType,
                                      alpha == kUnknown_SkAlphaType ? kPremul_SkAlphaType : alpha, space);
    const auto* pixels = input + 12 + spaceSize;
    if (!packing)
        return SkImages::RasterFromData(info, SkData::MakeWithCopy(pixels, storedBytes), info.minRowBytes());
    if (deferred) {
        if (!unpackRaster(packing, pixelCount, pixels, storedBytes, nullptr)) return nullptr;
        return SkImages::DeferredFromGenerator(std::make_unique<PackedRasterGenerator>(
            info, packing, SkData::MakeWithCopy(pixels, storedBytes)));
    }
    auto data = SkData::MakeUninitialized(pixelBytes);
    if (!unpackRaster(packing, pixelCount, pixels, storedBytes, static_cast<uint8_t*>(data->writable_data())))
        return nullptr;
    return SkImages::RasterFromData(info, std::move(data), info.minRowBytes());
}
}

sk_sp<SkImage> remoteRasterImage(const void* bytes, size_t length) {
    return decodeRasterImage(bytes, length, true);
}

sk_sp<SkImage> rasterImage(const void* bytes, size_t length) {
    return peach_decoded_resource::get<SkImage>(bytes, length, "peach scene bitmap",
        [&] { return decodeRasterImage(bytes, length, false); },
        [](const SkImage& image) { return image.imageInfo().computeMinByteSize(); });
}

namespace {
uint32_t be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }
uint32_t le16(const uint8_t* p) { return uint32_t(p[1]) << 8 | p[0]; }
uint32_t le24(const uint8_t* p) { return le16(p) | uint32_t(p[2]) << 16; }
uint32_t be32(const uint8_t* p) { return be16(p) << 16 | be16(p + 2); }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }

// the TIFF orientation in an Exif payload, as SkParseEncodedOrigin reads it.
bool exifSwapsAxes(const uint8_t* p, size_t n) {
    if (n < 8 || (std::memcmp(p, "II*\0", 4) && std::memcmp(p, "MM\0*", 4))) return false;
    const bool little = p[0] == 'I';
    const auto u16 = [&](size_t at) { return little ? le16(p + at) : be16(p + at); };
    const auto u32 = [&](size_t at) { return little ? le32(p + at) : be32(p + at); };
    const size_t ifd = u32(4);
    if (ifd > n - 2) return false;
    const size_t count = u16(ifd);
    for (size_t i = 0; i < count && i < (n - ifd - 2) / 12; ++i) {
        const size_t entry = ifd + 2 + i * 12;
        if (u16(entry) != 0x0112 || u16(entry + 2) != 3) continue;
        const uint32_t origin = u16(entry + 8);
        return origin >= 5 && origin <= 8;
    }
    return false;
}

// the size SkCodec reports for an encoded image, read from its header so a
// commit can carry the image before the demand-loaded codec module arrives.
SkISize encodedSize(const uint8_t* p, size_t n) {
    if (n >= 24 && !std::memcmp(p, "\x89PNG\r\n\x1a\n", 8) && !std::memcmp(p + 12, "IHDR", 4))
        return {int(be32(p + 16)), int(be32(p + 20))};
    if (n >= 10 && !std::memcmp(p, "GIF8", 4)) return {int(le16(p + 6)), int(le16(p + 8))};
    if (n >= 26 && p[0] == 'B' && p[1] == 'M') {
        if (le32(p + 14) == 12) return {int(le16(p + 18)), int(le16(p + 20))};
        const int32_t height = int32_t(le32(p + 22));
        if (height == INT32_MIN) return {};
        return {int(int32_t(le32(p + 18))), height < 0 ? -height : height};
    }
    if (n >= 6 && !std::memcmp(p, "\0\0\1\0", 4)) {
        SkISize largest{0, 0};
        for (size_t i = 0, count = le16(p + 4); i < count && 6 + i * 16 + 16 <= n; ++i) {
            const uint8_t* entry = p + 6 + i * 16;
            const SkISize size{entry[0] ? entry[0] : 256, entry[1] ? entry[1] : 256};
            if (int64_t(size.width()) * size.height() > int64_t(largest.width()) * largest.height())
                largest = size;
        }
        return largest;
    }
    if (n >= 30 && !std::memcmp(p, "RIFF", 4) && !std::memcmp(p + 8, "WEBP", 4)) {
        if (!std::memcmp(p + 12, "VP8 ", 4)) return {int(le16(p + 26) & 0x3fff), int(le16(p + 28) & 0x3fff)};
        if (!std::memcmp(p + 12, "VP8L", 4) && p[20] == 0x2f) {
            const uint32_t bits = le32(p + 21);
            return {int((bits & 0x3fff) + 1), int((bits >> 14 & 0x3fff) + 1)};
        }
        if (!std::memcmp(p + 12, "VP8X", 4)) {
            SkISize size{int(le24(p + 24) + 1), int(le24(p + 27) + 1)};
            if (!(p[20] & 0x08)) return size;
            for (size_t at = 12; at + 8 <= n;) {
                const size_t length = le32(p + at + 4);
                if (length > n - at - 8) break;
                if (!std::memcmp(p + at, "EXIF", 4)) {
                    if (exifSwapsAxes(p + at + 8, length))
                        size = {size.height(), size.width()};
                    break;
                }
                at += 8 + length + (length & 1);
            }
            return size;
        }
        return {0, 0};
    }
    if (n >= 4 && p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff) {
        bool swaps = false;
        for (size_t at = 2; at + 4 <= n;) {
            if (p[at] != 0xff) return {0, 0};
            const uint8_t marker = p[at + 1];
            if (marker == 0xff) { ++at; continue; }
            if (marker == 0x01 || (marker >= 0xd0 && marker <= 0xd7)) { at += 2; continue; }
            const size_t length = be16(p + at + 2);
            if (marker == 0xe1 && length >= 8 && at + 2 + length <= n &&
                !std::memcmp(p + at + 4, "Exif\0\0", 6))
                swaps = exifSwapsAxes(p + at + 10, length - 8);
            const bool frame = marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 &&
                               marker != 0xc8 && marker != 0xcc;
            if (frame && at + 9 <= n) {
                const SkISize size{int(be16(p + at + 7)), int(be16(p + at + 5))};
                return swaps ? SkISize{size.height(), size.width()} : size;
            }
            if (marker == 0xda) return {0, 0};
            at += 2 + length;
        }
        return {0, 0};
    }
    if (n >= 4 && p[0] == 0 && p[1] == 0) {
        size_t at = 2;
        const auto multiByte = [&]() -> int {
            uint32_t value = 0;
            for (int i = 0; i < 4 && at < n; ++i) {
                value = value << 7 | (p[at] & 0x7f);
                if (!(p[at++] & 0x80)) return int(value);
            }
            return 0;
        };
        const int width = multiByte();
        return {width, multiByte()};
    }
    return {0, 0};
}

// a Canvas image drawn smaller than its source carries the device size it draws at,
// so the paint side keeps that raster instead of the full decode: magic, u32 width,
// u32 height, then the encoded bytes.
constexpr uint8_t kSizedMagic[4] = {'P', 'C', 'S', 'Z'};

// holds encoded bytes for a picture to serialize; the paint side decodes them.
class EncodedOnlyGenerator final : public SkImageGenerator {
public:
    EncodedOnlyGenerator(const SkImageInfo& info, sk_sp<const SkData> encoded)
        : SkImageGenerator(info), encoded(std::move(encoded)) {}

private:
    sk_sp<const SkData> onRefEncodedData() override { return encoded; }
    sk_sp<const SkData> encoded;
};
}  // namespace

sk_sp<SkImage> encodedCanvasImage(const void* bytes, size_t length, SkISize drawn) {
    const SkISize source = encodedSize(static_cast<const uint8_t*>(bytes), length);
    if (source.isEmpty() || SkImageInfo::MakeN32Premul(source).computeMinByteSize() >
                                peach_core_scene::SceneStream::kMaxBytes)
        return nullptr;
    // a power of two keeps an animating scale on one decode for most of its frames
    const auto bucket = [](int drawn, int source) {
        int size = 1;
        while (size < drawn && size < source) size <<= 1;
        return std::min(size, source);
    };
    const SkISize size{bucket(drawn.width(), source.width()), bucket(drawn.height(), source.height())};
    if (size == source)
        return SkImages::DeferredFromGenerator(std::make_unique<EncodedOnlyGenerator>(
            SkImageInfo::MakeN32Premul(size), SkData::MakeWithCopy(bytes, length)));
    auto sized = SkData::MakeUninitialized(12 + length);
    auto* out = static_cast<uint8_t*>(sized->writable_data());
    const uint32_t dimensions[2] = {uint32_t(size.width()), uint32_t(size.height())};
    std::memcpy(out, kSizedMagic, 4);
    std::memcpy(out + 4, dimensions, 8);
    std::memcpy(out + 12, bytes, length);
    return SkImages::DeferredFromGenerator(
        std::make_unique<EncodedOnlyGenerator>(SkImageInfo::MakeN32Premul(size), std::move(sized)));
}

bool validPictureImageSize(const void* bytes, size_t length) {
    const auto* data = static_cast<const uint8_t*>(bytes);
    if (length > 12 && !std::memcmp(data, kSizedMagic, 4)) {
        const SkISize target{int(le32(data + 4)), int(le32(data + 8))};
        if (target.isEmpty() || SkImageInfo::MakeN32Premul(target).computeMinByteSize() >
                                    peach_core_scene::SceneStream::kMaxBytes) return false;
        data += 12;
        length -= 12;
    }
    // allow a 48 MP photo before downsampling. leave unknown formats to the decoder.
    const auto source = encodedSize(data, length);
    return source == SkISize::MakeEmpty() ||
        (!source.isEmpty() && SkImageInfo::MakeN32Premul(source).computeMinByteSize() <= (256u << 20));
}

sk_sp<SkImage> encodedPictureImage(const void* bytes, size_t length) {
    const auto* sized = static_cast<const uint8_t*>(bytes);
    if (length > 12 && !std::memcmp(sized, kSizedMagic, 4)) {
        const SkISize size{int(le32(sized + 4)), int(le32(sized + 8))};
        return peach_decoded_resource::get<SkImage>(bytes, length, "peach sized picture image", [&] {
            auto codec = SkCodec::MakeFromData(SkData::MakeWithCopy(sized + 12, length - 12));
            SkBitmap bitmap;
            if (!codec || size.isEmpty() ||
                SkImageInfo::MakeN32Premul(size).computeMinByteSize() > peach_core_scene::SceneStream::kMaxBytes ||
                codec->getInfo().computeMinByteSize() > peach_core_scene::SceneStream::kMaxBytes ||
                !bitmap.tryAllocPixels(SkImageInfo::MakeN32Premul(size)) ||
                !SkCodecs::DeferredImage(std::move(codec))
                     ->scalePixels(bitmap.pixmap(),
                                   SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear)))
                return sk_sp<SkImage>{};
            bitmap.setImmutable();
            return bitmap.asImage();
        }, [](const SkImage& image) { return image.imageInfo().computeMinByteSize(); });
    }
    return peach_decoded_resource::get<SkImage>(bytes, length, "peach encoded picture image", [&] {
        auto codec = SkCodec::MakeFromData(SkData::MakeWithCopy(bytes, length));
        if (!codec || codec->getInfo().computeMinByteSize() > peach_core_scene::SceneStream::kMaxBytes)
            return sk_sp<SkImage>{};
        return SkCodecs::DeferredImage(std::move(codec));
    }, [length](const SkImage&) { return length; });
}

#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
sk_sp<SkImage> compositorPictureImage(const void* bytes, size_t length, int waitingSlot,
                                      bool& pending) {
    pending = false;
    auto image = peach_decoded_resource::get<SkImage>(bytes, length, "peach decoded picture image", [&] {
        const auto* data = static_cast<const uint8_t*>(bytes);
        const bool sized = length > 12 && !std::memcmp(data, kSizedMagic, 4);
        const SkISize size = sized ? SkISize{int(le32(data + 4)), int(le32(data + 8))} : SkISize{};
        return peach_image::offThreadDecodedImage(sized ? data + 12 : data,
                                                  sized ? length - 12 : length, size, waitingSlot,
                                                  pending);
    }, [](const SkImage& image) { return image.imageInfo().computeMinByteSize(); });
    if (image || pending) return image;
    if (!peach_gif_require_picture_decoder()) {
        pending = true;
        return nullptr;
    }
    return encodedPictureImage(bytes, length);
}
#endif

namespace {
constexpr uint8_t kReferenceMagic[4] = {'P', 'C', 'R', 'F'};

bool sizedPictureImage(const uint8_t* bytes, size_t length) {
    return length > 12 && !std::memcmp(bytes, kSizedMagic, 4);
}
}  // namespace

#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
// a source image and the variants its draws have named. variant step k shows the
// source at 2^(-k/2) of its edge. step 0 can share the source or hold a lossless WebP.
struct SharedPictureImage {
    sk_sp<const SkData> source;
    SkISize size;
    bool lossless = false;
    std::map<int, PictureVariant> variants;
    // the finest step a draw waits for, -1 for none, and steps that failed to encode
    int waiting = -1;
    std::vector<int> failed;
    uint64_t publish = 0;
};

namespace {
// smaller images cost less inline than as their own asset
constexpr size_t kSharedPictureImageMinimum = 16 << 10;
constexpr size_t kSharedPackedRasterMinimum = 4 << 10;
constexpr size_t kSharedPictureImageBytes = 64 << 20;
// the coarsest variant keeps at least this edge
constexpr int kCoarsestVariantEdge = 256;
constexpr int kVariantQuality = 80;
// a publish starts making waiting variants only within this many milliseconds
constexpr double kVariantBudgetMs = 24;
// the guest thread encodes each variant whole, so a draw shows at most this many pixels
// of a source larger than it, and a viewer decodes no more than that
constexpr int64_t kLargestVariantPixels = 640 * 640;
// by content hash; a publish never retires what it offered
std::unordered_map<uint64_t, SharedPictureImage> sharedPictureImages;
size_t sharedPictureImageBytes = 0;
uint64_t sharedPicturePublish = 1;
uint64_t pictureVariantsMade = 1;

SkISize variantSize(SkISize size, int step) {
    const double scale = std::exp2(-step / 2.0);
    return {std::max(1, int(std::ceil(size.width() * scale))),
            std::max(1, int(std::ceil(size.height() * scale)))};
}

int coarsestStep(SkISize size) {
    int step = 0;
    for (auto next = variantSize(size, 1); std::max(next.width(), next.height()) >= kCoarsestVariantEdge;
         next = variantSize(size, ++step + 1)) {}
    return step;
}

const PictureVariant* makeVariant(SharedPictureImage& image, int step) {
    if (const auto made = image.variants.find(step); made != image.variants.end())
        return &made->second;
    const auto size = variantSize(image.size, step);
    sk_sp<const SkData> bytes = image.source;
    if (step) {
        if (!peach_gif_ready()) return nullptr;
        // scaled from the host's own decode, which its resource cache keeps
        const auto decoded = encodedPictureImage(image.source->data(), image.source->size());
        SkBitmap scaled;
        if (!decoded || !scaled.tryAllocPixels(SkImageInfo::MakeN32Premul(size)) ||
            !decoded->scalePixels(scaled.pixmap(),
                                  SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear)))
            return nullptr;
        scaled.setImmutable();
        SkWebpEncoder::Options options;
        options.fCompression = SkWebpEncoder::Compression::kLossy;
        options.fQuality = kVariantQuality;
        bytes = SkWebpEncoder::Encode(nullptr, scaled.asImage().get(), options);
        if (!bytes) return nullptr;
    } else if (image.lossless && image.source->size() >= kSharedPackedRasterMinimum && peach_gif_ready()) {
        // packed picture bitmaps stay bit-exact while compressing as lossless WebP
        // so they travel smaller and decode off the compositor onto GPU textures
        if (const auto decoded = rasterImage(image.source->data(), image.source->size())) {
            SkWebpEncoder::Options options;
            options.fCompression = SkWebpEncoder::Compression::kLossless;
            options.fQuality = 10;
            if (auto webp = SkWebpEncoder::Encode(nullptr, decoded.get(), options);
                webp && webp->size() > 0 && webp->size() < image.source->size())
                bytes = std::move(webp);
        }
    }
    if (bytes != image.source) sharedPictureImageBytes += bytes->size();
    auto& variant = image.variants[step];
    variant.init(std::move(bytes), size);
    ++pictureVariantsMade;
    return &variant;
}
}  // namespace

void PictureVariant::init(sk_sp<const SkData> encoded, SkISize size) {
    bytes = std::move(encoded);
    const auto digest = peach_hash::sha256(bytes->bytes(), bytes->size());
    constexpr char hex[] = "0123456789abcdef";
    uri = peach_image_record::kSharedRasterPrefix;
    for (const auto byte : digest) {
        uri += hex[byte >> 4];
        uri += hex[byte & 15];
    }
    auto data = SkData::MakeUninitialized(4 + uri.size());
    auto* out = static_cast<uint8_t*>(data->writable_data());
    std::memcpy(out, kReferenceMagic, 4);
    std::memcpy(out + 4, uri.data(), uri.size());
    reference = SkImages::DeferredFromGenerator(
        std::make_unique<EncodedOnlyGenerator>(SkImageInfo::MakeN32Premul(size), std::move(data)));
}

void PictureVariant::offer(std::vector<double>& offers) const {
    offers.insert(offers.end(), {double(reinterpret_cast<uintptr_t>(uri.data())), double(uri.size()),
                                 double(reinterpret_cast<uintptr_t>(bytes->data())), double(bytes->size())});
}

SkISize packedRasterSize(const uint8_t* bytes, size_t length) {
    if (length < 12) return {0, 0};
    const uint32_t head = le32(bytes);
    const uint32_t width = head & ~kPackedRasterMask;
    const uint32_t packing = head & kPackedRasterMask;
    const uint32_t height = le32(bytes + 4);
    const uint32_t spaceSize = le32(bytes + 8) & 0x3fffffffu;
    if (!width || !height || width > 8192 || height > 8192 ||
        (packing != 0 && packing != kUniformAlphaRaster && packing != kIndexedRaster &&
         packing != kSparseRaster) ||
        length <= 12u + spaceSize)
        return {0, 0};
    return {int(width), int(height)};
}

sk_sp<SkImage> RemotePictureImages::read(const void* bytes, size_t length) {
    const auto* data = static_cast<const uint8_t*>(bytes);
    bool lossless = false;
    SkISize size = sizedPictureImage(data, length)
                       ? SkISize{int(le32(data + 4)), int(le32(data + 8))}
                       : encodedSize(data, length);
    if (size.isEmpty()) {
        if (length >= kSharedPackedRasterMinimum) {
            size = packedRasterSize(data, length);
            lossless = !size.isEmpty();
        }
        if (size.isEmpty()) return rasterImage(bytes, length);
    }
    const auto proxy = [&](sk_sp<const SkData> encoded) {
        return SkImages::DeferredFromGenerator(
            std::make_unique<EncodedOnlyGenerator>(SkImageInfo::MakeN32Premul(size), std::move(encoded)));
    };
    if (length < (lossless ? kSharedPackedRasterMinimum : kSharedPictureImageMinimum))
        return proxy(SkData::MakeWithCopy(bytes, length));
    auto& image = sharedPictureImages[SkChecksum::Hash64(bytes, length) ^ length];
    if (!image.source) {
        image.source = SkData::MakeWithCopy(bytes, length);
        image.size = size;
        image.lossless = lossless;
        sharedPictureImageBytes += length;
    } else if (image.source->size() != length || std::memcmp(image.source->data(), bytes, length)) {
        return proxy(SkData::MakeWithCopy(bytes, length));
    }
    image.publish = sharedPicturePublish;
    auto source = proxy(image.source);
    if (source) sources_[source->uniqueID()] = &image;
    return source;
}

sk_sp<SkImage> RemotePictureImages::draw(const SkImage* proxy, float scale) {
    const auto found = sources_.find(proxy->uniqueID());
    if (found == sources_.end()) return nullptr;
    auto& image = *found->second;
    const PictureVariant* variant = nullptr;
    if (image.lossless) {
        // rasterized text and packed picture bitmaps stay bit-exact at step 0
        variant = makeVariant(image, 0);
    } else {
        // the coarsest step whose edge still covers what the draw shows
        const int coarsest = coarsestStep(image.size);
        int wanted = scale > 0 && std::isfinite(scale)
            ? std::clamp(int(std::floor(-2 * std::log2(scale))), 0, coarsest)
            : 0;
        while (wanted < coarsest && variantSize(image.size, wanted).area() > kLargestVariantPixels)
            ++wanted;
        if (const auto exact = image.variants.find(wanted); exact != image.variants.end()) {
            variant = &exact->second;
        } else if (!wanted) {
            variant = makeVariant(image, 0);
        } else if (const auto coarser = image.variants.lower_bound(wanted);
                   coarser != image.variants.begin()) {
            // a finer variant already made shows the draw sharply
            variant = &std::prev(coarser)->second;
        } else {
            // the finest coarser variant stands in, or the coarsest made now, while
            // the one the draw shows waits for a later publish
            const int step = coarser != image.variants.end() ? coarser->first : coarsest;
            variant = makeVariant(image, step);
            if (step != wanted &&
                std::find(image.failed.begin(), image.failed.end(), wanted) == image.failed.end()) {
                provisional_ = true;
                image.waiting = image.waiting < 0 ? wanted : std::min(image.waiting, wanted);
            }
        }
    }
    if (!variant) return nullptr;
    if (std::find(offered_.begin(), offered_.end(), variant) == offered_.end()) {
        offered_.push_back(variant);
        variant->offer(offers_);
    }
    return variant->reference;
}

void refineRemotePictureImages() {
    const double start = emscripten_get_now();
    for (auto& [hash, image] : sharedPictureImages) {
        if (image.waiting < 0) continue;
        if (emscripten_get_now() - start >= kVariantBudgetMs) return;
        if (!makeVariant(image, image.waiting)) image.failed.push_back(image.waiting);
        image.waiting = -1;
    }
}

bool remotePictureImagesWaiting() {
    return std::any_of(sharedPictureImages.begin(), sharedPictureImages.end(),
                       [](const auto& held) { return held.second.waiting >= 0; });
}

uint64_t remotePictureVariantsMade() {
    return pictureVariantsMade;
}

void retireRemotePictureImages() {
    ++sharedPicturePublish;
    if (sharedPictureImageBytes <= kSharedPictureImageBytes) return;
    std::erase_if(sharedPictureImages, [](const auto& held) {
        if (held.second.publish + 1 >= sharedPicturePublish) return false;
        sharedPictureImageBytes -= held.second.source->size();
        for (const auto& [_, variant] : held.second.variants)
            if (variant.bytes != held.second.source) sharedPictureImageBytes -= variant.bytes->size();
        return true;
    });
}
#endif

std::string_view pictureImageReference(const void* bytes, size_t length) {
    if (length <= 4 || std::memcmp(bytes, kReferenceMagic, 4)) return {};
    return {static_cast<const char*>(bytes) + 4, length - 4};
}

Record makeRecord(const double* in) {
    Record record;
    record.live = true;
    std::copy_n(in, kLanes, record.lanes);
    record.image = sk_ref_sp(peach::lanePointer<SkImage>(in[kImage]));
    if (record.image && record.image->isLazyGenerated() &&
        transparentRasters.contains(record.image->uniqueID())) {
        record.image.reset();
        record.lanes[kImage] = 0;
    }
    for (int i = 0; i < 9; ++i)
        record.patches[i] = sk_ref_sp(peach::lanePointer<SkImage>(in[kPatches + i]));
    return record;
}

Record placedRecord(SkImage* image, const double pad[4], const SkRect& src, double offsetX,
                    double offsetY, double width, double height, bool repeat,
                    const float tint[4], float alpha) {
    Record record;
    record.live = true;
    record.image = sk_ref_sp(image);
    double* in = record.lanes;
    in[kFlags] = kPlaced;
    std::copy_n(pad, 4, in + kPad);
    in[kShape] = -1;
    in[kSourceScale] = 1;
    in[kAlpha] = alpha;
    for (int i = 0; i < 4; ++i) in[kTint + i] = tint[i];
    in[kMode] = repeat ? peach_image::kRepeat : peach_image::kStretch;
    const double placed[10] = {src.left(), src.top(), src.right(), src.bottom(),
                               offsetX, 0, offsetY, 0, width, height};
    std::copy_n(placed, 10, in + kPlacement);
    return record;
}

void disposeContourTargets(SkSurface* surface) {
    contourTargets.erase(
            std::remove_if(contourTargets.begin(), contourTargets.end(),
                           [surface](const ContourTarget& t) { return t.parent == surface; }),
            contourTargets.end());
}

}  // namespace peach_image_paint

// the contour effect, for graphite's known runtime effect list, as one
// reference the caller adopts
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_image_contour_effect() {
    return sk_sp<SkRuntimeEffect>(peach_image_paint::contourEffect()).release();
}
