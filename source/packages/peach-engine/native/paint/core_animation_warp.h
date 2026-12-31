#ifndef PEACH_PAINT_CORE_ANIMATION_WARP_H_
#define PEACH_PAINT_CORE_ANIMATION_WARP_H_

#include "../fatal.h"
#include "paint_values.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPath.h"
#include "include/core/SkVertices.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkRuntimeEffect.h"
#include "src/core/SkBase64.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace peach_core_animation_warp {

inline constexpr SkSamplingOptions kLinear(SkFilterMode::kLinear);

inline sk_sp<SkImage> displacementImage(const peach_paint::PaintValue& warp) {
    const double width = warp.get("width").number, height = warp.get("height").number;
    const auto& bytes = warp.get("bytes").text;
    if (!(width > 0 && height > 0 && width <= std::numeric_limits<int>::max() / 4 &&
          height <= std::numeric_limits<int>::max() && width * height * 4 <= bytes.size()))
        peach_fatal("invalid Core Animation displacement image size");
    const size_t capacity = (bytes.size() + 3) / 4 * 3;
    auto data = SkData::MakeUninitialized(capacity);
    size_t decoded = 0;
    if (SkBase64::Decode(bytes.data(), bytes.size(), data->writable_data(), &decoded) !=
            SkBase64::kNoError || decoded != width * height * 4)
        peach_fatal("invalid Core Animation displacement pixels");
    return SkImages::RasterFromData(
            SkImageInfo::Make(width, height, kRGBA_8888_SkColorType, kPremul_SkAlphaType,
                              SkColorSpace::MakeSRGB()),
            std::move(data), static_cast<size_t>(width) * 4);
}

inline sk_sp<SkShader> displacementShader(const sk_sp<SkImage>& scene,
                                          const peach_paint::PaintValue& warp,
                                          double x, double y, double w, double h,
                                          double density, double left, double top) {
    static const auto effect = SkRuntimeEffect::MakeForShader(SkString(R"(
uniform shader scene;
uniform shader displacement;
uniform float2 origin;
uniform float2 mapScale;
uniform float2 captureOrigin;
uniform float density;
uniform float amount;
uniform float2 offset;
half4 main(float2 p) {
  half4 value = displacement.eval((p - origin) * mapScale);
  float2 delta = (float2(value.rg) - offset) * amount;
  return scene.eval((p + delta) * density - captureOrigin);
})")).effect;
    if (!effect) peach_fatal("could not compile Core Animation displacement");
    const auto map = displacementImage(warp);
    if (!map) peach_fatal("could not read Core Animation displacement pixels");
    SkRuntimeShaderBuilder builder(effect);
    builder.child("scene") = scene->makeShader(SkTileMode::kDecal, SkTileMode::kDecal, kLinear);
    builder.child("displacement") = map->makeShader(SkTileMode::kClamp, SkTileMode::kClamp, kLinear);
    builder.uniform("origin") = SkV2{static_cast<float>(x), static_cast<float>(y)};
    builder.uniform("mapScale") = SkV2{static_cast<float>(map->width() / w),
                                     static_cast<float>(map->height() / h)};
    builder.uniform("captureOrigin") = SkV2{static_cast<float>(left), static_cast<float>(top)};
    builder.uniform("density") = static_cast<float>(density);
    builder.uniform("amount") = static_cast<float>(warp.get("amount").number);
    builder.uniform("offset") = SkV2{static_cast<float>(warp.get("offsetX").number),
                                    static_cast<float>(warp.get("offsetY").number)};
    return builder.makeShader();
}

// ios 27 curls the bottom right corner around a moving diagonal cylinder.
// its radius and travel fit projected texture coordinates from 80x62 through
// 360x736 point sheets. each strip runs along a generator of the cylinder.
struct Curl {
    static constexpr double radius = 160, rear = 141;
    static constexpr double fold = 1.5707963267948966 * radius, arc = fold + 1.5707963267948966 * rear;
    double nx, ny, span, lift;

    Curl(double p, double w, double h) {
        const double angle = 0.7853981633974483 * std::exp(-1.23 * p);
        nx = std::sin(angle);
        ny = std::cos(angle);
        span = w * nx + h * ny;
        const double remaining = 1 - p;
        lift = p * radius - remaining * span + 32 * remaining * remaining * remaining + 6 * p * remaining;
    }

    static double bend(double d) {
        if (d > arc) return 2 * d - arc - radius + rear;
        if (d > fold) return d - radius + rear * (1 - std::cos((d - fold) / rear));
        return d <= 0 ? 0 : d - radius * std::sin(d / radius);
    }

    // the bend is convex, so the farthest left and top lie at corners.
    std::array<double, 4> outsets(double w, double h) const {
        const double pad = 0.175 * radius * (1 - std::cos(std::min(fold, lift + span) / radius));
        const double corner = bend(lift + span);
        return {pad + std::max(nx * bend(lift + ny * h), nx * corner - w),
                pad + std::max(ny * bend(lift + nx * w), ny * corner - h),
                pad, pad};
    }
};

inline void curl(SkCanvas* canvas, const sk_sp<SkImage>& image, double p,
                 double x, double y, double w, double h, double density, double left, double top) {
    if (!(w > 0 && h > 0)) return;
    const auto [nx, ny, span, lift] = Curl(p, w, h);
    constexpr double fold = Curl::fold, arc = Curl::arc;
    const double alpha = std::min(1.0, (1 - p) / 0.15);
    const auto texture = image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp, kLinear);
    SkPath front;
    for (bool back : {false, true}) {
        const double start = back ? std::max(lift, fold) : lift;
        const double end = back ? lift + span : std::min(lift + span, fold);
        if (end <= start) continue;
        constexpr int steps = 32;
        std::array<double, steps + 5> cuts{start, end};
        int count = 2;
        const auto cut = [&](double d) {
            if (d > start && d < end) cuts[count++] = d;
        };
        cut(lift + nx * w);
        cut(lift + ny * h);
        for (int i = 0; i <= steps; ++i) cut((back ? fold : 0) + i * (back ? arc - fold : fold) / steps);
        std::sort(cuts.begin(), cuts.begin() + count);

        SkVertices::Builder strip(SkVertices::kTriangleStrip_VertexMode, count * 2, 0,
                SkVertices::kHasTexCoords_BuilderFlag | SkVertices::kHasColors_BuilderFlag);
        std::array<SkPoint, 2 * (steps + 5)> shadow, penumbra, outline;
        const double height = Curl::radius * (1 - std::cos(std::max(0.0, end) / Curl::radius));
        for (int i = 0; i < count; ++i) {
            const double d = cuts[i], along = d - lift;
            const double t = back ? 1.5707963267948966 + (std::min(d, arc) - fold) / Curl::rear
                                  : std::max(0.0, d) / Curl::radius;
            const double bend = Curl::bend(d);
            const double cosT = std::cos(t);
            const int white = std::lround(255 * std::min(1.0, 0.27 + 0.89 * std::abs(cosT)));
            for (int side = 0; side < 2; ++side) {
                const int k = i * 2 + side;
                const double u = side ? std::min(w, along / nx) : std::max(0.0, (along - h * ny) / nx);
                const double v = (along - nx * u) / ny;
                strip.positions()[k].set(x + u - nx * bend, y + v - ny * bend);
                strip.texCoords()[k].set((x + u) * density - left, (y + v) * density - top);
                const int edge = side ? 2 * count - 1 - i : i;
                const double z = back ? 0 : Curl::radius * (1 - cosT);
                const auto pos = strip.positions()[k];
                outline[edge] = pos;
                shadow[edge].set(pos.x() + nx * z * 0.06, pos.y() + ny * z * 0.09);
                penumbra[edge].set(x + u + (u / w - 0.5) * z * 0.35,
                                  y + v + (v / h - 0.5) * z * 0.35);
                strip.colors()[k] = back ? SkColorSetARGB(223, white, white, white) : SK_ColorWHITE;
            }
        }
        const auto points = static_cast<size_t>(2 * count);
        if (!back) front = SkPath::Polygon({outline.data(), points}, true);
        if (back || height > 0) {
            SkPaint shade;
            shade.setAlphaf((back ? 0.8 : 0.60) * alpha);
            shade.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, back ? 20 : height * 0.14));
            canvas->save();
            // the underside casts onto the face, which casts onto the underlying page.
            canvas->clipPath(back ? front : SkPath::Polygon({penumbra.data(), points}, true));
            canvas->drawPath(SkPath::Polygon({shadow.data(), points}, true), shade);
            canvas->restore();
        }

        SkPaint paint;
        paint.setAlphaf(alpha);
        paint.setShader(texture);
        canvas->drawVertices(strip.detach(), back ? SkBlendMode::kDstOver : SkBlendMode::kSrc, paint);
    }
}

inline void backgroundExtension(SkCanvas* canvas, const sk_sp<SkImage>& image,
                                const peach_paint::PaintValue& warp,
                                double x, double y, double w, double h,
                                double density, double left, double top,
                                double devW, double devH,
                                double devTop, double devLeft, double devBottom, double devRight) {
    if (!(w > 0 && h > 0 && density > 0)) return;
    const SkRect srcRect = SkRect::MakeXYWH(
        static_cast<float>(x * density - left), static_cast<float>(y * density - top),
        static_cast<float>(w * density), static_cast<float>(h * density));
    const SkRect dstRect = SkRect::MakeXYWH(
        static_cast<float>(x), static_cast<float>(y),
        static_cast<float>(w), static_cast<float>(h));

    // uikit gives the distance to its view's own edges (CR-27c9b8fb).
    const bool exact = warp.get("exact").truthy();
    // CR-7aea6ede: extend only edges with 0pt gap to an available safe-area inset (1pt gap extends nothing).
    const SkRect devRect = canvas->getTotalMatrix().mapRect(dstRect);
    const double sx0 = devRect.left() / density;
    const double sy0 = devRect.top() / density;
    const double sx1 = devRect.right() / density;
    const double sy1 = devRect.bottom() / density;
    const double inTop = std::max(devTop, warp.get("top").number);
    const double inLeft = std::max(devLeft, warp.get("left").number);
    const double inBottom = std::max(devBottom, warp.get("bottom").number);
    const double inRight = std::max(devRight, warp.get("right").number);
    const double extTop = exact ? warp.get("top").number : (inTop > 0.5 && std::abs(sy0 - inTop) <= 0.5) ? inTop : 0.0;
    const double extBottom = exact ? warp.get("bottom").number : (inBottom > 0.5 && std::abs((devH - inBottom) - sy1) <= 0.5) ? inBottom : 0.0;
    const double extLeft = exact ? warp.get("left").number : (inLeft > 0.5 && std::abs(sx0 - inLeft) <= 0.5) ? inLeft : 0.0;
    const double extRight = exact ? warp.get("right").number : (inRight > 0.5 && std::abs((devW - inRight) - sx1) <= 0.5) ? inRight : 0.0;

    if (extTop > 0 || extBottom > 0 || extLeft > 0 || extRight > 0) {
        const SkMatrix invScale = SkMatrix::Translate(static_cast<float>(x - srcRect.left() / density),
                                                      static_cast<float>(y - srcRect.top() / density))
                                * SkMatrix::Scale(static_cast<float>(1.0 / density),
                                                  static_cast<float>(1.0 / density));
        auto mirrorShader = image->makeShader(SkTileMode::kMirror, SkTileMode::kMirror, kLinear, &invScale);
        // CR-5ee5fce9: the blur grows with the distance from the seam, up to its full radius at a
        // tenth of the content's length. perf: four doubling radii blend into each other, and each
        // is drawn only where it shows.
        auto paintStrip = [&](SkRect strip, SkPoint seam, SkVector out, float ext, float length) {
            if (strip.isEmpty()) return;
            constexpr float kSigma = 10.1f;
            const float full = length * 0.1f;
            const auto between = [&](float from, float to) {
                SkRect band = strip;
                if (out.x() < 0) { band.fRight = seam.x() - from; band.fLeft = std::max(band.fLeft, seam.x() - to); }
                if (out.x() > 0) { band.fLeft = seam.x() + from; band.fRight = std::min(band.fRight, seam.x() + to); }
                if (out.y() < 0) { band.fBottom = seam.y() - from; band.fTop = std::max(band.fTop, seam.y() - to); }
                if (out.y() > 0) { band.fTop = seam.y() + from; band.fBottom = std::min(band.fBottom, seam.y() + to); }
                return band;
            };
            SkPaint paint;
            paint.setShader(mirrorShader);
            canvas->drawRect(between(0, full / 8), paint);
            float from = 0;
            for (float step : {0.125f, 0.25f, 0.5f, 1.0f}) {
                const float at = full * step, sigma = kSigma * step;
                if (from >= ext) break;
                const SkColor4f colors[2] = {SkColors::kTransparent, SkColors::kWhite};
                const SkPoint points[2] = {seam + out * from, seam + out * at};
                const SkGradient ramp({{colors, 2}, {}, SkTileMode::kClamp, nullptr}, {});
                // past the outermost edge the blur repeats it. toward the seam it reads the content.
                SkRect source = strip;
                source.join(strip.makeOffset(out * (-3 * sigma)));
                canvas->save();
                canvas->clipRect(between(from, step < 1 ? at * 2 : ext));
                canvas->clipShader(SkShaders::LinearGradient(points, ramp, nullptr));
                paint.setImageFilter(SkImageFilters::Blur(sigma, sigma, SkTileMode::kClamp, nullptr, source));
                canvas->drawRect(source, paint);
                canvas->restore();
                from = at;
            }
        };
        const float fx = static_cast<float>(x), fy = static_cast<float>(y);
        const float fw = static_cast<float>(w), fh = static_cast<float>(h);
        const float ft = static_cast<float>(extTop), fb = static_cast<float>(extBottom);
        const float fl = static_cast<float>(extLeft), fr = static_cast<float>(extRight);
        if (extTop > 0) paintStrip(SkRect::MakeXYWH(fx - fl, fy - ft, fw + fl + fr, ft), {fx, fy}, {0, -1}, ft, fh);
        if (extBottom > 0) paintStrip(SkRect::MakeXYWH(fx - fl, fy + fh, fw + fl + fr, fb), {fx, fy + fh}, {0, 1}, fb, fh);
        if (extLeft > 0) paintStrip(SkRect::MakeXYWH(fx - fl, fy, fl, fh), {fx, fy}, {-1, 0}, fl, fw);
        if (extRight > 0) paintStrip(SkRect::MakeXYWH(fx + fw, fy, fr, fh), {fx + fw, fy}, {1, 0}, fr, fw);
    }
    canvas->drawImageRect(image, srcRect, dstRect, kLinear, nullptr, SkCanvas::kFast_SrcRectConstraint);
}

inline void draw(SkCanvas* canvas, const sk_sp<SkImage>& image, const peach_paint::PaintValue& warp,
                 double x, double y, double w, double h, double density, double left, double top) {
    const auto& kind = warp.get("kind").text;
    if (kind == "backdrop") {
        canvas->drawImageRect(image, SkRect::MakeXYWH(x * density - left, y * density - top,
                                                      w * density, h * density),
                              SkRect::MakeXYWH(x, y, w, h), kLinear, nullptr,
                              SkCanvas::kFast_SrcRectConstraint);
    } else if (kind == "pageCurl") {
        curl(canvas, image, warp.get("progress").number, x, y, w, h, density, left, top);
    } else if (kind == "mesh") {
        const auto& vertices = warp.get("vertices").elements;
        const auto& faces = warp.get("indices").elements;
        if (vertices.empty() || faces.empty()) return;
        const size_t count = vertices.size() / 4;
        std::vector<SkPoint> positions(count), coordinates(count);
        for (size_t i = 0; i < count; ++i) {
            const auto* vertex = vertices.data() + i * 4;
            coordinates[i].set((x + vertex[0].number * w) * density - left,
                               (y + vertex[1].number * h) * density - top);
            positions[i].set(x + vertex[2].number * w, y + vertex[3].number * h);
        }
        std::vector<uint16_t> indices;
        indices.reserve(faces.size());
        for (const auto& face : faces) indices.push_back(static_cast<uint16_t>(static_cast<int>(face.number)));
        auto mesh = SkVertices::MakeCopy(SkVertices::kTriangles_VertexMode, count,
                                         positions.data(), coordinates.data(), nullptr,
                                         indices.size(), indices.data());
        SkPaint paint;
        paint.setShader(image->makeShader(SkTileMode::kDecal, SkTileMode::kDecal, kLinear));
        canvas->drawVertices(mesh, SkBlendMode::kSrc, paint);
    } else if (kind == "displacement") {
        SkPaint paint;
        paint.setShader(displacementShader(image, warp, x, y, w, h, density, left, top));
        canvas->drawRect(SkRect::MakeXYWH(x, y, w, h), paint);
    }
}

}  // namespace peach_core_animation_warp
#endif
