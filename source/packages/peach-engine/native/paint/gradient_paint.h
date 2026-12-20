#ifndef PEACH_PAINT_GRADIENT_PAINT_H_
#define PEACH_PAINT_GRADIENT_PAINT_H_

#include "../core/style/gradient_mesh.h"
#include "../core/style/gradient_style.h"
#include "../core/style/visual_style.h"
#include "svg_image.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImage.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkShader.h"
#include "include/core/SkVertices.h"
#include "include/effects/SkGradient.h"
#include "src/core/SkColorSpaceXformSteps.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace peach_gradient {

[[clang::noinline]] inline sk_sp<SkShader> recordedTiles(
    const peach_style_store::GradientTilePlan& plan, const SkPaint& paint, SkFilterMode filter) {
  SkPictureRecorder recorder;
  recorder.beginRecording(SkRect::MakeWH(plan.stepX, plan.stepY))
      ->drawRect(SkRect::MakeWH(plan.tileW, plan.tileH), paint);
  const SkMatrix origin = SkMatrix::Translate(plan.firstX, plan.firstY);
  return recorder.finishRecordingAsPicture()->makeShader(
      plan.countX > 1 ? SkTileMode::kRepeat : SkTileMode::kDecal,
      plan.countY > 1 ? SkTileMode::kRepeat : SkTileMode::kDecal, filter, &origin, nullptr);
}

inline sk_sp<SkVertices> meshVertices(const peach_style_store::GradientPaint& s, double x, double y,
                                      double w, double h) {
  const auto mesh = peach_style_store::gradientMesh(s, x, y, w, h);
  const int count = static_cast<int>(mesh.positions.size() / 2);
  if (!count) return nullptr;
  std::vector<SkPoint> points(count);
  std::vector<SkColor> vertexColors(count);
  for (int i = 0; i < count; ++i) {
    points[i] = {mesh.positions[i * 2], mesh.positions[i * 2 + 1]};
    const float* c = mesh.colors.data() + i * 4;
    const auto channel = [](float value) {
      return static_cast<uint8_t>(std::floor(std::clamp(double(value) * 255, 0.0, 255.0) + 0.5));
    };
    vertexColors[i] = SkColorSetARGB(channel(c[3]), channel(c[0]), channel(c[1]), channel(c[2]));
  }
  return SkVertices::MakeCopy(SkVertices::kTriangles_VertexMode, count, points.data(),
                                 nullptr, vertexColors.data(), mesh.indices.size(),
                                 mesh.indices.data());
}

inline void drawMesh(SkCanvas* canvas, const sk_sp<SkVertices>& vertices) {
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setColor(SK_ColorBLACK);
  canvas->drawVertices(vertices, SkBlendMode::kDst, paint);
}

struct Layer {
  bool tileStops;
  peach_style_store::GradientPaint style;
  std::vector<SkColor4f> colors;
  std::vector<float> locations;
  sk_sp<SkShader> shader;
  sk_sp<SkVertices> vertices;
  std::array<double, 4> key = {};
  bool built = false;

  Layer() : tileStops(true) {}

  explicit Layer(peach_style_store::GradientPaint paint) : tileStops(false), style(std::move(paint)) {
    loadStops();
  }

  Layer(int source, bool scheme, size_t layer)
      : tileStops(peach_style_store::gradientUsesTileStops(source, layer)),
        style(peach_style_store::gradientPaint(source, scheme, layer)) {
    loadStops();
  }

  void loadStops() {
    colors.clear();
    locations.clear();
    for (size_t i = 0; i < style.locations.size(); ++i) {
      const float* c = style.rgba.data() + i * 4;
      colors.push_back({c[0], c[1], c[2], c[3]});
      locations.push_back(static_cast<float>(style.locations[i]));
    }
  }

  [[clang::noinline]] void prepare(double x, double y, double w, double h, int slot, bool dark,
                                  size_t index, bool mask = false) {
    const std::array<double, 4> geometry = {x, y, w, h};
    if (built && geometry == key) return;
    built = true;
    key = geometry;
    shader = nullptr;
    vertices = nullptr;
    if (tileStops) {
      style = peach_style_store::gradientPaintForTile(slot, dark, index, w, h, mask);
      loadStops();
    }
    const auto& s = style;
    if (s.bounds[2] > 0 && s.bounds[3] > 0) {
      x += s.bounds[0];
      y += s.bounds[1];
      w = s.bounds[2];
      h = s.bounds[3];
    }
    if (s.type == peach_style_store::kGradMesh) {
      vertices = meshVertices(s, x, y, w, h);
      return;
    }
    if (colors.size() < 2) return;
    sk_sp<SkColorSpace> workingSpace;
    std::vector<SkColor4f> workingColors;
    if (s.genericRGB) {
      // the Core Graphics Generic RGB ICC profile's D50 primaries and transfer curve.
      static const auto generic = SkColorSpace::MakeRGB(
          {0x1cd / 256.0f, 1, 0, 0, 0, 0, 0},
          {{{SkFixedToFloat(0x744d), SkFixedToFloat(0x5a75), SkFixedToFloat(0x281a)},
            {SkFixedToFloat(0x3dee), SkFixedToFloat(0xac73), SkFixedToFloat(0x159f)},
            {SkFixedToFloat(0x03d0), SkFixedToFloat(0x1734), SkFixedToFloat(0xb836)}}});
      static const SkColorSpaceXformSteps convert(SkColorSpace::MakeSRGB().get(), kUnpremul_SkAlphaType,
                                                 generic.get(), kUnpremul_SkAlphaType);
      workingSpace = generic;
      workingColors = colors;
      for (auto& stop : workingColors) {
        convert.apply(stop.vec());
        for (int channel = 0; channel < 3; ++channel) {
          stop[channel] = std::clamp(stop[channel], 0.0f, 1.0f);
        }
      }
    }
    const auto& stops = workingSpace ? workingColors : colors;
    const SkGradient gradient({{stops.data(), stops.size()}, {locations.data(), locations.size()},
                               SkTileMode::kClamp, workingSpace},
                              {s.unpremultiplied ? SkGradient::Interpolation::InPremul::kNo
                                                : SkGradient::Interpolation::InPremul::kYes});
    if (s.type == peach_style_store::kGradLinear) {
      const auto points = peach_style_store::gradientLinearPoints(s, w, h);
      const SkPoint endpoints[2] = {{float(x + points[0]), float(y + points[1])},
                                    {float(x + points[2]), float(y + points[3])}};
      shader = SkShaders::LinearGradient(endpoints, gradient, nullptr);
      if (shader && workingSpace) shader = shader->makeWithWorkingColorSpace(workingSpace);
      return;
    }
    if (s.type == peach_style_store::kGradSweep) {
      const double px = x + peach_style_store::gradientCenterOffset(s.cx, s.cxUnit, w);
      const double py = y + peach_style_store::gradientCenterOffset(s.cy, s.cyUnit, h);
      const SkPoint center = {float(px), float(py)};
      if (s.hasCssAngle) {
        const SkMatrix rotate = SkMatrix::RotateDeg(-90, center);
        shader = SkShaders::SweepGradient(center, 0, 360, gradient, &rotate);
        return;
      }
      const double scale = h / w;
      const float values[9] = {1, 0, float(px - px), 0, float(scale), float(py - scale * py), 0, 0, 1};
      SkMatrix matrix;
      matrix.set9(values);
      shader = SkShaders::SweepGradient(center, 0, 360, gradient,
                                        s.unitAngles && w > 0 ? &matrix : nullptr);
      return;
    }
    const auto [cx, cy, rx, ry] = peach_style_store::gradientRadialGeometry(s, w, h);
    if (!(rx > 0 && ry > 0)) return;
    const double px = x + cx, py = y + cy;
    const SkPoint center = {float(px), float(py)};
    const double scale = ry / rx;
    const float values[9] = {1, 0, float(px - px), 0, float(scale), float(py - scale * py), 0, 0, 1};
    SkMatrix matrix;
    matrix.set9(values);
    shader = SkShaders::RadialGradient(center, float(rx), gradient,
                                       s.shape != 0 && rx != ry ? &matrix : nullptr);
  }

  SkColor4f sample(double t) const {
    if (t <= style.locations.front()) return colors.front();
    if (t >= style.locations.back()) return colors.back();
    for (size_t i = 0; i + 1 < colors.size(); ++i) {
      const double left = style.locations[i], right = style.locations[i + 1];
      if (t > right) continue;
      const double mix = (t - left) / (right - left != 0 ? right - left : 1);
      const auto& a = colors[i]; const auto& b = colors[i + 1];
      return {float(a.fR + (double(b.fR) - a.fR) * mix),
              float(a.fG + (double(b.fG) - a.fG) * mix),
              float(a.fB + (double(b.fB) - a.fB) * mix),
              float(a.fA + (double(b.fA) - a.fA) * mix)};
    }
    return colors.back();
  }
};

struct Mask {
  std::vector<Layer> layers;
  std::vector<sk_sp<SkImage>> images;
  std::vector<std::shared_ptr<peach_paint::SvgImage>> vectors;
  std::array<SkRect, 4> boxes{};
  sk_sp<SkShader> shader;
  bool valid = false;
};

struct Background {
  int styleSlot = -1;
  uint64_t revision = 0;
  bool dark = false, initialized = false;
  bool tiled = false, hasBoxes = false, hasTextClip = false;
  SkPath textClip;
  std::vector<Layer> layers;
  std::vector<sk_sp<SkImage>> images;
  std::vector<std::shared_ptr<peach_paint::SvgImage>> vectors;

  void set(int slot, bool scheme) {
    const auto current = peach_style_store::gradientRevision(slot);
    if (initialized && styleSlot == slot && dark == scheme && revision == current) return;
    initialized = true;
    revision = current;
    dark = scheme;
    styleSlot = slot;
    layers.clear();
    const size_t count = peach_style_store::gradientLayerCount(slot);
    hasBoxes = peach_style_store::gradientHasBackgroundBoxes(slot);
    hasTextClip = peach_style_store::backgroundHasTextClip(slot);
    if (!hasTextClip) textClip = {};
    tiled = count > 1 || peach_style_store::gradientUsesPositionedBackground(slot);
    for (size_t i = 0; i < count; ++i)
      layers.emplace_back(slot, scheme, i);
  }

  [[clang::noinline]] void clipGlyphs(SkCanvas* canvas, double x, double y, const double* scroll) const {
    canvas->clipPath(textClip.makeOffset(x - scroll[0], y - scroll[1]), SkClipOp::kIntersect, true);
  }

  template <typename Clip, typename Fill, typename Finish = std::nullptr_t>
  void draw(SkCanvas* canvas, bool gpu, double x, double y, double w, double h,
            const double* widths, const double* content, const SkColor4f& background,
            const double* scrollOffset,
            const peach_style_store::BackgroundViewport& viewport,
            Clip&& clip, Fill&& fill,
            bool firstOnly = false, Finish&& finish = nullptr) {
    struct Callbacks { const Clip& clip; const Fill& fill; const Finish& finish; } calls{clip, fill, finish};
    drawWithCallbacks(canvas, gpu, x, y, w, h, widths, content, background, scrollOffset, viewport, firstOnly,
        &calls,
        [](const void* user, const double* edges, peach_style_store::BackgroundBox box) {
          static_cast<const Callbacks*>(user)->clip(edges, box);
        },
        [](const void* user, const SkColor4f& color, SkShader* shader) {
          static_cast<const Callbacks*>(user)->fill(color, shader);
        },
        [](const void* user) {
          if constexpr (requires(Finish callback) { callback(); })
            static_cast<const Callbacks*>(user)->finish();
        });
  }

 private:
  [[clang::noinline]] void drawWithCallbacks(SkCanvas* canvas, bool gpu, double x, double y, double w, double h,
      const double* widths, const double* content, const SkColor4f& background, const double* scrollOffset,
      const peach_style_store::BackgroundViewport& viewport,
      bool firstOnly, const void* user,
      void (*applyClip)(const void*, const double*, peach_style_store::BackgroundBox),
      void (*applyFill)(const void*, const SkColor4f&, SkShader*),
      void (*finishComposite)(const void*)) {
    using namespace peach_style_store;
    const auto clip = [&](const double* edges, BackgroundBox box = BackgroundBox::Border) {
      applyClip(user, edges, box);
    };
    const auto fill = [&](const SkColor4f& color, SkShader* shader) { applyFill(user, color, shader); };
    const auto scroll = backgroundScroll(styleSlot, w, h, scrollOffset);
    const bool hasClips = hasBoxes || scroll.active();
    const auto blendModes = backgroundBlendModes(styleSlot);
    const auto fillBackground = [&] {
      if (background.fA <= 0) return;
      double adjusted[4];
      const auto* edges = hasClips ? backgroundLayerClip(styleSlot, -1, w, h, widths, content, scroll, adjusted) : nullptr;
      const auto box = backgroundClip(styleSlot);
      const bool glyphs = box == BackgroundBox::Text;
      const bool borderArea = backgroundClipsBorderArea(box);
      SkAutoCanvasRestore restore(canvas, edges || glyphs || borderArea);
      if (edges || borderArea) clip(edges, box);
      if (glyphs) clipGlyphs(canvas, x, y, scrollOffset);
      if (borderArea) {
        SkPaint paint;
        paint.setColor(background, nullptr);
        canvas->drawRect(SkRect::MakeXYWH(x, y, w, h), paint);
      } else fill(background, nullptr);
    };
    if (layers.empty()) {
      fillBackground();
      return;
    }
    Layer& first = layers.front();
    if (first.style.type == peach_style_store::kGradMesh) {
      if (first.colors.size() < 2) return;
      first.prepare(x, y, w, h, styleSlot, dark, 0);
      if (first.style.meshHasBackground) {
        const float* c = first.style.meshBackground;
        fill(SkColor4f{c[0], c[1], c[2], c[3]}, nullptr);
      }
      if (!first.vertices) return;
      canvas->save(); clip(nullptr);
      drawMesh(canvas, first.vertices);
      canvas->restore();
      return;
    }
    if ((tiled && !firstOnly) || hasClips || !images.empty() || !vectors.empty() || !blendModes.empty()) {
      const auto bounds = SkRect::MakeXYWH(x, y, w, h);
      const bool clipComposite = !hasClips && !blendModes.empty();
      SkAutoCanvasRestore isolation(canvas, clipComposite);
      // keep the rounded edge outside the layer so coverage applies to the finished blend.
      if (clipComposite) clip(nullptr);
      if (!blendModes.empty()) canvas->saveLayer(&bounds, nullptr);
      if (clipComposite) {
        SkPaint color;
        color.setColor(background, nullptr);
        canvas->drawRect(bounds, color);
      } else fillBackground();
      SkAutoCanvasRestore restore(canvas, !hasClips && !clipComposite);
      if (!hasClips && !clipComposite) clip(nullptr);
      SkPaint paint;
      paint.setAntiAlias(false);
      const SkSamplingOptions sampling(visualPixelatedImages(styleSlot)
          ? SkFilterMode::kNearest : SkFilterMode::kLinear);
      for (size_t i = firstOnly ? 1 : layers.size(); i-- > 0;) {
        Layer& layer = layers[i];
        const SkImage* image = i < images.size() ? images[i].get() : nullptr;
        auto* vector = i < vectors.size() ? vectors[i].get() : nullptr;
        peach_style_store::GradientTilePlan plan;
        if (layer.style.type == peach_style_store::kGradMesh || (!image && !vector && layer.colors.size() < 2) ||
            !peach_style_store::backgroundTilePlan(styleSlot, i, x, y, w, h, widths, content, plan,
                image ? image->width() : 0, image ? image->height() : 0, scroll,
                vector ? &vector->intrinsic : nullptr, viewport) ||
            !std::isfinite(plan.firstX + plan.stepX + plan.countX) ||
            !std::isfinite(plan.firstY + plan.stepY + plan.countY)) continue;
        if (!image && !vector) {
          layer.prepare(0, 0, plan.tileW, plan.tileH, styleSlot, dark, i);
          if (!layer.shader) continue;
          paint.setShader(layer.shader);
        }
        const auto mode = blendModes.empty() ? SkBlendMode::kSrcOver : blendModes[i % blendModes.size()];
        SkAutoCanvasRestore layerClip(canvas, hasClips);
        if (mode != SkBlendMode::kSrcOver) {
          SkPaint blend;
          blend.setBlendMode(mode);
          canvas->saveLayer(&bounds, &blend);
        }
        if (hasClips) {
          double adjusted[4];
          const auto box = backgroundClip(styleSlot, i);
          clip(backgroundLayerClip(styleSlot, i, w, h, widths, content, scroll, adjusted), box);
          if (box == BackgroundBox::Text) clipGlyphs(canvas, x, y, scrollOffset);
        }
        if (vector) {
          const SkSize viewport = SkSize::Make(std::round(plan.tileW), std::round(plan.tileH));
          if (viewport.isEmpty()) continue;
          auto picture = vector->picture(viewport);
          if (!picture) continue;
          if (plan.countX == 1 && plan.countY == 1) {
            const auto transform = SkMatrix::Translate(plan.firstX, plan.firstY);
            canvas->drawPicture(picture, &transform, nullptr);
          } else {
            const auto origin = SkMatrix::Translate(plan.firstX, plan.firstY);
            const SkRect period = SkRect::MakeWH(plan.stepX, plan.stepY);
            SkPaint pattern;
            pattern.setShader(picture->makeShader(
                plan.countX > 1 ? SkTileMode::kRepeat : SkTileMode::kDecal,
                plan.countY > 1 ? SkTileMode::kRepeat : SkTileMode::kDecal,
                SkFilterMode::kLinear, &origin, &period));
            if (pattern.getShader()) canvas->drawRect(SkRect::MakeLTRB(
                std::max(x, plan.firstX), std::max(y, plan.firstY),
                std::min(x + w, plan.firstX + plan.countX * plan.stepX),
                std::min(y + h, plan.firstY + plan.countY * plan.stepY)), pattern);
          }
          continue;
        }
        if (plan.stepX == plan.tileW && plan.stepY == plan.tileH &&
            (plan.countX > 1 || plan.countY > 1)) {
          if (!image) {
            paint.setAntiAlias(true);
            auto shader = recordedTiles(plan, paint, SkFilterMode::kLinear);
            paint.setAntiAlias(false);
            if (!shader) continue;
            paint.setShader(std::move(shader));
            canvas->drawRect(SkRect::MakeLTRB(
                std::max(x, plan.firstX), std::max(y, plan.firstY),
                std::min(x + w, plan.firstX + plan.countX * plan.stepX),
                std::min(y + h, plan.firstY + plan.countY * plan.stepY)), paint);
            continue;
          }
          // match the sampled extent to the pixel-aligned destination on a single-tile axis
          const auto sampleSize = [](double first, double size, int count, double start, double end) {
            const double snapped = std::round(size);
            return count == 1 && first == std::round(first) && first >= start &&
                first + std::max(size, snapped) <= end && snapped > 0 ? snapped : size;
          };
          const double tw = sampleSize(plan.firstX, plan.tileW, plan.countX, x, x + w);
          const double th = sampleSize(plan.firstY, plan.tileH, plan.countY, y, y + h);
          SkMatrix matrix = SkMatrix::Scale(tw / image->width(), th / image->height());
          matrix.postTranslate(plan.firstX, plan.firstY);
          const auto shader = image->makeShader(
              plan.countX > 1 ? SkTileMode::kRepeat : SkTileMode::kClamp,
              plan.countY > 1 ? SkTileMode::kRepeat : SkTileMode::kClamp,
              sampling, &matrix);
          if (!shader) continue;
          SkPaint tiledImage;
          tiledImage.setShader(shader);
          canvas->drawRect(SkRect::MakeLTRB(
              std::max(x, plan.firstX), std::max(y, plan.firstY),
              std::min(x + w, plan.firstX + plan.countX * tw),
              std::min(y + h, plan.firstY + plan.countY * th)), tiledImage);
          continue;
        }
        for (double ix = 0; ix < plan.countX; ++ix) {
          const double tx = plan.firstX + ix * plan.stepX;
          if (tx >= x + w || tx + plan.tileW <= x) continue;
          for (double iy = 0; iy < plan.countY; ++iy) {
            const double ty = plan.firstY + iy * plan.stepY;
            if (ty >= y + h || ty + plan.tileH <= y) continue;
            if (image) {
              canvas->drawImageRect(image, SkRect::MakeXYWH(tx, ty, plan.tileW, plan.tileH),
                                    sampling);
            } else {
              canvas->save(); canvas->translate(tx, ty);
              canvas->drawRect(SkRect::MakeWH(plan.tileW, plan.tileH), paint);
              canvas->restore();
            }
          }
        }
      }
      if (clipComposite) finishComposite(user);
      return;
    }
    if (background.fA > 0 && (first.colors.size() < 2 ||
        std::any_of(first.colors.begin(), first.colors.end(),
                    [](const SkColor4f& stop) { return stop.fA < 1; })))
      fillBackground();
    if (first.colors.size() < 2) return;
    const auto& s = first.style;
    const bool vertical = std::abs(s.startX - s.endX) < 0.0001 && std::abs(s.startY - s.endY) > 0.0001;
    const bool horizontal = std::abs(s.startY - s.endY) < 0.0001 && std::abs(s.startX - s.endX) > 0.0001;
    if (!gpu && s.type == peach_style_store::kGradLinear && (vertical || horizontal)) {
      if (first.tileStops) first.prepare(x, y, w, h, styleSlot, dark, 0);
      canvas->save(); clip(nullptr);
      SkPaint paint;
      paint.setAntiAlias(false);
      const double extent = vertical ? h : w;
      const int steps = std::isfinite(extent)
          ? int(std::clamp(std::ceil(extent * 2.0), 48.0, 256.0))
          : 48;
      const double start = vertical ? s.startY : s.startX;
      const double denom = (vertical ? s.endY : s.endX) - start;
      for (int i = 0; i < steps; ++i) {
        const double from = double(i) / steps, to = double(i + 1) / steps;
        const double t = denom == 0 ? 0 : ((from + to) * 0.5 - start) / denom;
        paint.setColor(first.sample(std::clamp(t, 0.0, 1.0)), nullptr);
        const double left = vertical ? x : x + from * w;
        const double top = vertical ? y + from * h : y;
        const double width = vertical ? w : std::max(1.0 / 256, w * (to - from));
        const double height = vertical ? std::max(1.0 / 256, h * (to - from)) : h;
        canvas->drawRect(SkRect::MakeLTRB(float(left), float(top), float(left + width), float(top + height)), paint);
      }
      canvas->restore();
      return;
    }
    first.prepare(x, y, w, h, styleSlot, dark, 0);
    if (first.shader) fill(SkColor4f{0, 0, 0, 1}, first.shader.get());
  }
};

}  // namespace peach_gradient

#endif
