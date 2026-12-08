/*
 * Copyright 2016 Google Inc.
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef PEACH_PAINT_ANDROID_ELEVATION_H_
#define PEACH_PAINT_ANDROID_ELEVATION_H_

#include "include/core/SkBitmap.h"
#include "include/core/SkImage.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkTileMode.h"
#include "include/core/SkVertices.h"
#include "include/effects/SkRuntimeEffect.h"
#include "src/core/SkDrawShadowInfo.h"
#include "src/core/SkRRectPriv.h"

#include <algorithm>
#include <cmath>
#include <iterator>

// android hwui's ganesh shadow geometry (SurfaceDrawContext::drawFastShadow,
// ShadowRRectOp and GrShadowGeoProc). graphite's generic tessellator changes
// corner coverage, even when both backends use the same gaussian function.
namespace peach_android_elevation {

inline sk_sp<SkRuntimeEffect> effect() {
    static const auto compiled = SkRuntimeEffect::MakeForShader(SkString(R"(
uniform float correction;
layout(color) uniform float4 color;
uniform shader falloff;
half4 main(float2 p) {
    float4 premul = float4(color.rgb * color.a, color.a);
    premul = floor(premul * 255 + 0.5) / 255;
    return half4(premul * falloff.eval(float2(correction * (1 - length(p)) * 128, 0.5)).a);
})"));
    return compiled.effect;
}

inline sk_sp<SkShader> falloff() {
    static const sk_sp<SkShader> shader = [] {
        SkBitmap bitmap;
        bitmap.allocPixels(SkImageInfo::MakeA8(128, 1), 128);
        auto* values = static_cast<uint8_t*>(bitmap.getPixels());
        for (int i = 0; i < 128; ++i) {
            const float d = 1 - i / 127.0f;
            values[i] = SkScalarRoundToInt((SkScalarExp(-4 * d * d) - 0.018f) * 255);
        }
        bitmap.setImmutable();
        return SkImages::RasterFromBitmap(bitmap)->makeShader(
                SkTileMode::kClamp, SkTileMode::kClamp, SkSamplingOptions(SkFilterMode::kLinear));
    }();
    return shader;
}

// the first 24 indices extend an overstroked ring; the final six fill it.
constexpr uint16_t kRRectIndices[] = {
    0, 6, 25, 0, 25, 24, 6, 18, 27, 6, 27, 25,
    18, 12, 26, 18, 26, 27, 12, 0, 24, 12, 24, 26,
    0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5,
    6, 11, 10, 6, 10, 9, 6, 9, 8, 6, 8, 7,
    12, 17, 16, 12, 16, 15, 12, 15, 14, 12, 14, 13,
    18, 19, 20, 18, 20, 21, 18, 21, 22, 18, 22, 23,
    0, 5, 11, 0, 11, 6, 6, 7, 19, 6, 19, 18,
    18, 23, 17, 18, 17, 12, 12, 13, 1, 12, 1, 0,
    0, 6, 18, 0, 18, 12,
};
constexpr uint16_t kCircleFillIndices[] = {
    0, 1, 8, 1, 2, 8, 2, 3, 8, 3, 4, 8,
    4, 5, 8, 5, 6, 8, 6, 7, 8, 7, 0, 8,
};
constexpr uint16_t kCircleStrokeIndices[] = {
    0, 1, 9, 0, 9, 8, 1, 2, 10, 1, 10, 9,
    2, 3, 11, 2, 11, 10, 3, 4, 12, 3, 12, 11,
    4, 5, 13, 4, 13, 12, 5, 6, 14, 5, 14, 13,
    6, 7, 15, 6, 15, 14, 7, 0, 8, 7, 8, 15,
};

template <typename Draw>
inline void drawRRect(const Draw& draw, SkColor color, const SkMatrix& matrix,
                      const SkRRect& rrect, float blur, float inset) {
    SkRect bounds;
    matrix.mapRect(&bounds, rrect.rect());
    const float matrixFactor = matrix.getScaleX() + matrix.getSkewX();
    const float radius = std::abs(rrect.getSimpleRadii().fX * matrixFactor);
    inset = std::abs(inset * matrixFactor);
    if (inset <= 0) return;

    SkPoint positions[28];
    SkPoint coords[28];
    const uint16_t* indices;
    int vertexCount;
    int indexCount;
    float correction;
    if (rrect.isOval()) {
        const float inner = radius - inset;
        const bool stroked = inner > 0;
        const SkPoint center = bounds.center();
        const float halfWidth = 0.5f * bounds.width();
        constexpr float oct = 0.41421356237f;
        constexpr SkPoint offsets[] = {
            {-oct, -1}, {oct, -1}, {1, -oct}, {1, oct},
            {oct, 1}, {-oct, 1}, {-1, oct}, {-1, -oct},
        };
        for (int i = 0; i < 8; ++i) {
            positions[i] = center + offsets[i] * halfWidth;
            coords[i] = offsets[i];
        }
        if (stroked) {
            constexpr float c = 0.923579533f;
            constexpr float s = 0.382683432f;
            constexpr SkPoint innerOffsets[] = {
                {-s, -c}, {s, -c}, {c, -s}, {c, s},
                {s, c}, {-s, c}, {-c, s}, {-c, -s},
            };
            for (int i = 0; i < 8; ++i) {
                positions[i + 8] = center + innerOffsets[i] * inner;
                coords[i + 8] = innerOffsets[i] * (inner / radius);
            }
            indices = kCircleStrokeIndices;
            vertexCount = 16;
            indexCount = std::size(kCircleStrokeIndices);
        } else {
            positions[8] = center;
            coords[8] = {0, 0};
            indices = kCircleFillIndices;
            vertexCount = 9;
            indexCount = std::size(kCircleFillIndices);
        }
        correction = radius / blur;
    } else {
        const float minDim = 0.5f * std::min(bounds.width(), bounds.height());
        const float umbra = std::min(std::max(radius, blur), minDim);
        const bool filled = inset > minDim;
        const float inner = std::max(inset - std::max(radius, blur), 0.0f);
        const bool overstroke = !filled && inner > 0;
        const float xi[] = {bounds.fLeft + umbra, bounds.fRight - umbra,
                            bounds.fLeft + umbra, bounds.fRight - umbra};
        const float xm[] = {bounds.fLeft + radius, bounds.fRight - radius,
                            bounds.fLeft + radius, bounds.fRight - radius};
        const float xo[] = {bounds.fLeft, bounds.fRight, bounds.fLeft, bounds.fRight};
        const float yi[] = {bounds.fTop + umbra, bounds.fTop + umbra,
                            bounds.fBottom - umbra, bounds.fBottom - umbra};
        const float ym[] = {bounds.fTop + radius, bounds.fTop + radius,
                            bounds.fBottom - radius, bounds.fBottom - radius};
        const float yo[] = {bounds.fTop, bounds.fTop, bounds.fBottom, bounds.fBottom};
        SkVector outer = {radius - umbra, -radius - umbra};
        outer.normalize();
        const float diagonal = umbra / (SK_ScalarSqrt2 * (radius - umbra) - radius);
        for (int i = 0; i < 4; ++i) {
            const int v = i * 6;
            positions[v] = {xi[i], yi[i]}; coords[v] = {0, 0};
            positions[v + 1] = {xo[i], yi[i]}; coords[v + 1] = {0, -1};
            positions[v + 2] = {xo[i], ym[i]}; coords[v + 2] = outer;
            positions[v + 3] = {xo[i], yo[i]}; coords[v + 3] = {diagonal, diagonal};
            positions[v + 4] = {xm[i], yo[i]}; coords[v + 4] = outer;
            positions[v + 5] = {xi[i], yo[i]}; coords[v + 5] = {0, -1};
        }
        if (overstroke) {
            const float offset = umbra + inner;
            positions[24] = {bounds.fLeft + offset, bounds.fTop + offset};
            positions[25] = {bounds.fRight - offset, bounds.fTop + offset};
            positions[26] = {bounds.fLeft + offset, bounds.fBottom - offset};
            positions[27] = {bounds.fRight - offset, bounds.fBottom - offset};
            for (int i = 24; i < 28; ++i) coords[i] = {0, 0};
        }
        indices = kRRectIndices + (overstroke ? 0 : 24);
        vertexCount = overstroke ? 28 : 24;
        indexCount = std::size(kRRectIndices) - (overstroke ? 0 : 24) - (filled ? 0 : 6);
        correction = umbra / blur;
    }
    auto vertices = SkVertices::MakeCopy(SkVertices::kTriangles_VertexMode, vertexCount,
                                          positions, coords, nullptr, indexCount, indices);
    SkRuntimeShaderBuilder builder(effect());
    builder.uniform("correction") = correction;
    builder.uniform("color") = SkColor4f::FromColor(color);
    builder.child("falloff") = falloff();
    SkPaint paint;
    paint.setShader(builder.makeShader());
    draw(vertices.get(), paint);
}

// the same shape and transform classification as ganesh. other paths retain
// SkShadowUtils' general tessellation, including continuous and unequal corners.
template <typename Draw>
inline bool draw(const Draw& drawVertices, const SkMatrix& matrix, const SkPath& path, float height,
                  const SkPoint3& light, float lightRadius, SkColor ambient, SkColor spot) {
    if (!matrix.rectStaysRect() || !matrix.isSimilarity()) return false;
    SkRRect rrect;
    SkRect rect;
    bool supported = path.isRRect(&rrect) && SkRRectPriv::IsNearlySimpleCircular(rrect) &&
                     rrect.getSimpleRadii().fX > SK_ScalarNearlyZero;
    if (!supported && path.isOval(&rect) && SkScalarNearlyEqual(rect.width(), rect.height()) &&
        rect.width() > SK_ScalarNearlyZero) {
        rrect.setOval(rect);
        supported = true;
    }
    if (!supported && path.isRect(&rect)) {
        rrect.setRect(rect);
        supported = true;
    }
    if (!supported) return false;
    if (rrect.isEmpty()) return true;
    const auto inverse = matrix.invert();
    if (!inverse) return true;
    const float devToSrc = matrix.isScaleTranslate()
            ? 1 / std::abs(matrix.getScaleX())
            : sk_float_rsqrt(matrix.getScaleX() * matrix.getScaleX() +
                             matrix.getSkewX() * matrix.getSkewX());
    if (SkColorGetA(ambient) > 0) {
        const float inset = SkDrawShadowMetrics::AmbientBlurRadius(height);
        const float blur = inset * SkDrawShadowMetrics::AmbientRecipAlpha(height);
        const float outset = inset * devToSrc;
        const SkRect bounds = rrect.rect().makeOutset(outset, outset);
        const SkRRect shadow = rrect.isOval() ? SkRRect::MakeOval(bounds)
                : SkRRect::MakeRectXY(bounds, rrect.getSimpleRadii().fX + outset,
                                             rrect.getSimpleRadii().fX + outset);
        drawRRect(drawVertices, ambient, matrix, shadow, blur, inset);
    }
    if (SkColorGetA(spot) > 0) {
        float blur;
        float scale;
        SkVector offset;
        SkDrawShadowMetrics::GetSpotParams(height, light.fX, light.fY, light.fZ, lightRadius,
                                            &blur, &scale, &offset);
        const float outset = blur * devToSrc;
        offset.fX += scale * matrix.getTranslateX();
        offset.fY += scale * matrix.getTranslateY();
        offset = inverse->mapPoint(offset);
        SkMatrix projection;
        projection.setScaleTranslate(scale, scale, offset.fX, offset.fY);
        SkRRect shadow = rrect.transform(projection).value_or(SkRRect());
        const float radius = shadow.getSimpleRadii().fX;
        float maxOffset;
        if (rrect.isRect()) {
            maxOffset = std::max({std::abs(shadow.rect().fLeft - rrect.rect().fLeft),
                                  std::abs(shadow.rect().fTop - rrect.rect().fTop),
                                  std::abs(shadow.rect().fRight - rrect.rect().fRight),
                                  std::abs(shadow.rect().fBottom - rrect.rect().fBottom)});
        } else {
            const float dr = radius - rrect.getSimpleRadii().fX;
            const SkPoint upper = {shadow.rect().fLeft - rrect.rect().fLeft + dr,
                                    shadow.rect().fTop - rrect.rect().fTop + dr};
            const SkPoint lower = {shadow.rect().fRight - rrect.rect().fRight - dr,
                                    shadow.rect().fBottom - rrect.rect().fBottom - dr};
            maxOffset = std::sqrt(std::max(upper.fX * upper.fX + upper.fY * upper.fY,
                                           lower.fX * lower.fX + lower.fY * lower.fY)) + dr;
        }
        const float inset = outset + std::max(outset, maxOffset);
        const SkRect bounds = shadow.rect().makeOutset(outset, outset);
        shadow = shadow.isOval() ? SkRRect::MakeOval(bounds)
                : SkRRect::MakeRectXY(bounds, radius + outset, radius + outset);
        drawRRect(drawVertices, spot, matrix, shadow, 2 * blur, inset);
    }
    return true;
}

}  // namespace peach_android_elevation

#endif
