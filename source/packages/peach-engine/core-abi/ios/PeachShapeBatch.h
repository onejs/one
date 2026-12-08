#pragma once

#include "include/core/SkCanvas.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "include/core/SkShader.h"
#include "include/core/SkSurface.h"
#include "include/core/SkVertices.h"
#include "include/effects/SkRuntimeEffect.h"
#include <vector>

struct PeachShapeBatch {
  struct Circle {
    float x, y;
    SkColor color;
  };
  struct RoundedFill {
    SkRRect shape;
    SkMatrix transform;
    SkColor4f color;
  };
  std::vector<Circle> circles;
  std::vector<RoundedFill> roundedFills;
  SkIRect pixels;
  SkRect clip;
  float radius = 0;
  static constexpr size_t maxShapes = 16384;

  static const sk_sp<SkRuntimeEffect>& effect() {
    static const auto result = SkRuntimeEffect::MakeForShader(SkString(R"(
      uniform float radius;
      half4 main(float2 point) {
        float distance = length(point);
        if (distance <= radius - 1.0) return half4(1.0);
        if (distance == 0.0) return half4(clamp(radius + 0.5, 0.0, 1.0));
        float pixel = (abs(point.x) + abs(point.y)) / distance;
        return half4(half(clamp(0.5 - (distance - radius) / pixel, 0.0, 1.0)));
      }
    )"));
    return result.effect;
  }

  static void draw(void* user, SkSurface* target) {
    const auto& batch = *static_cast<const PeachShapeBatch*>(user);
    if (!batch.roundedFills.empty()) {
      auto* canvas = target->getCanvas();
      canvas->clear(SK_ColorTRANSPARENT);
      canvas->clipRect(batch.clip);
      SkPaint paint;
      paint.setAntiAlias(true);
      for (const auto& [shape, transform, color] : batch.roundedFills) {
        SkAutoCanvasRestore save(canvas, true);
        canvas->concat(transform);
        paint.setColor4f(color);
        canvas->drawRRect(shape, paint);
      }
      return;
    }
    SkRuntimeShaderBuilder coverage(effect());
    coverage.uniform("radius") = batch.radius;
    SkPaint paint;
    paint.setShader(coverage.makeShader());
    auto* canvas = target->getCanvas();
    canvas->clear(SK_ColorTRANSPARENT);
    canvas->clipRect(batch.clip);
    const auto count = batch.circles.size();
    const auto edge = batch.radius + 1;
    SkVertices::Builder vertices(SkVertices::kTriangles_VertexMode, 4 * count, 6 * count,
        SkVertices::kHasTexCoords_BuilderFlag | SkVertices::kHasColors_BuilderFlag);
    auto* positions = vertices.positions();
    auto* texels = vertices.texCoords();
    auto* colors = vertices.colors();
    auto* indices = vertices.indices();
    const SkPoint corners[]{{-edge, -edge}, {edge, -edge}, {edge, edge}, {-edge, edge}};
    constexpr unsigned triangle[]{0, 1, 2, 0, 2, 3};
    for (size_t i = 0; i < count; ++i) {
      const auto& [x, y, color] = batch.circles[i];
      const size_t base = i * 4;
      for (size_t corner = 0; corner < 4; ++corner) {
        positions[base + corner] = corners[corner] + SkVector{x, y};
        texels[base + corner] = corners[corner];
        colors[base + corner] = color;
      }
      for (size_t vertex = 0; vertex < 6; ++vertex)
        indices[i * 6 + vertex] = base + triangle[vertex];
    }
    canvas->drawVertices(vertices.detach(), SkBlendMode::kModulate, paint);
  }
};
