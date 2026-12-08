#ifndef PEACH_PAINT_CORE_ANIMATION_WARP_H_
#define PEACH_PAINT_CORE_ANIMATION_WARP_H_

#include "../fatal.h"
#include "paint_values.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkVertices.h"
#include "include/effects/SkRuntimeEffect.h"
#include "src/core/SkBase64.h"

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

inline void draw(SkCanvas* canvas, const sk_sp<SkImage>& image, const peach_paint::PaintValue& warp,
                 double x, double y, double w, double h, double density, double left, double top) {
    const auto& kind = warp.get("kind").text;
    if (kind == "backdrop") {
        canvas->drawImageRect(image, SkRect::MakeXYWH(x * density - left, y * density - top,
                                                      w * density, h * density),
                              SkRect::MakeXYWH(x, y, w, h), kLinear, nullptr,
                              SkCanvas::kFast_SrcRectConstraint);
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
