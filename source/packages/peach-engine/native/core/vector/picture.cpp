#include "picture.h"
#include "vector.h"
#include "../peach_core_paint.h"
#include "../../paint/css_clip.h"
#include "../../paint/filter_ops.h"
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
#include "../../gif/abi.h"
#include "../../paint/image_paint.h"
#endif
#include "include/core/SkBBHFactory.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPathMeasure.h"
#include "include/core/SkPathUtils.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkRegion.h"
#include "include/core/SkShader.h"
#include "include/core/SkString.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkLumaColorFilter.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/utils/SkPaintFilterCanvas.h"
#include "include/utils/SkParsePath.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <list>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
SkMatrix affine(const double* values) {
  return SkMatrix::MakeAll(values[0], values[2], values[4], values[1], values[3], values[5], 0, 0, 1);
}

sk_sp<SkRuntimeEffect> runtimeShader(const double* words, size_t size) {
  const auto bytes = peach_vector::unpackBytes(words, size);
  const std::string source(bytes.begin(), bytes.end());
  thread_local std::list<std::pair<std::string, sk_sp<SkRuntimeEffect>>> cache;
  for (auto entry = cache.begin(); entry != cache.end(); ++entry) {
    if (entry->first == source) {
      cache.splice(cache.begin(), cache, entry);
      return cache.front().second;
    }
  }
  auto effect = SkRuntimeEffect::MakeForShader(SkString(source.data(), source.size())).effect;
  cache.emplace_front(source, effect);
  if (cache.size() > 16) cache.pop_back();
  return effect;
}

void brush(SkPaint& paint, const double* a, int op, const SkPath& path, double opacity) {
  if (!a) return;
  if (op == PEACH_VECTOR_SOLID) {
    paint.setColor4f({float(a[0]),float(a[1]),float(a[2]),float(a[3] * opacity)}, SkColorSpace::MakeSRGB().get());
    return;
  }
  const SkPoint points[] = {{float(a[1]),float(a[2])},{float(a[3]),float(a[4])}};
  const bool radial = op == PEACH_VECTOR_RADIAL;
  const double* m = a + (radial ? 7 : 5);
  SkMatrix matrix = affine(m);
  if (!a[0]) {
    const SkRect bounds = path.computeTightBounds();
    SkMatrix bbox = SkMatrix::Scale(bounds.width(),bounds.height());
    bbox.postTranslate(bounds.x(),bounds.y());
    matrix = SkMatrix::Concat(bbox,matrix);
  }
  const int count = int(m[6]);
  if (count <= 0) return;
  std::vector<SkColor4f> colors(count); std::vector<SkScalar> offsets(count);
  for (int i = 0; i < count; ++i) {
    const double* stop = m + 7 + 5 * i;
    offsets[i] = stop[0]; colors[i] = {float(stop[1]),float(stop[2]),float(stop[3]),float(stop[4])};
  }
  // core graphics interpolates stop colors before premultiplying by alpha.
  const SkGradient gradientSpec(
    SkGradient::Colors({colors.data(),colors.size()},{offsets.data(),offsets.size()},SkTileMode::kClamp,SkColorSpace::MakeSRGB()),
    {SkGradient::Interpolation::InPremul::kNo});
  paint.setShader(radial
    ? SkShaders::TwoPointConicalGradient(points[0], a[5], points[1], a[6], gradientSpec, &matrix)
    : SkShaders::LinearGradient(points, gradientSpec, &matrix));
  paint.setAlphaf(opacity);
}

enum class BoundsMode { Paint, Fill, Stroke };

void drawCommands(SkCanvas* canvas, const double* words, size_t count, SkRect* bounds = nullptr,
                  BoundsMode mode = BoundsMode::Paint) {
  if (!canvas || !words || !count) return;
  SkMatrix toStart;
  const bool measure = bounds && canvas->getTotalMatrix().invert(&toStart);
  const bool geometryOnly = mode != BoundsMode::Paint;
  const auto include = [&](const SkRect& rect) {
    if (measure)
      bounds->join(SkMatrix::Concat(toStart, canvas->getTotalMatrix()).mapRect(rect));
  };
  SkPathBuilder path;
  const double* source = nullptr; int brushOp = PEACH_VECTOR_SOLID;
  std::vector<bool> groups;
  for (size_t at = 0; at + 2 <= count;) {
    const int op = int(words[at]), n = int(words[at + 1]);
    if (n < 0 || static_cast<size_t>(n) > count - at - 2) break;
    const double* a = words + at + 2;
    switch(op) {
      case PEACH_VECTOR_SAVE: {
        canvas->save();
        canvas->concat(affine(a + 1));
        sk_sp<SkImageFilter> filter;
        if (!geometryOnly && n > 7) {
          const auto bytes = peach_vector::unpackBytes(a + 8, size_t(a[7]));
          const std::string source(bytes.begin(), bytes.end());
          std::array<double, peach_filter_ops::kMaxOps * peach_filter_ops::kStride> ops;
          const int count = peach_filter_ops::readCssFilter(source, ops.data());
          for (int i = 0; i < count; ++i)
            filter = peach_filter_ops::filter(ops.data() + i * peach_filter_ops::kStride,
                                              std::move(filter), 1, 1, 0);
        }
        groups.push_back(!geometryOnly && (filter || a[0] < 1));
        if (filter) {
          SkPaint paint;
          paint.setImageFilter(std::move(filter));
          paint.setAlphaf(a[0]);
          canvas->saveLayer(nullptr, &paint);
        } else if (groups.back()) canvas->saveLayerAlphaf(nullptr, a[0]);
        break;
      }
      case PEACH_VECTOR_RESTORE:
        if (groups.empty()) break;
        if (groups.back()) canvas->restore();
        groups.pop_back();
        canvas->restore();
        break;
      case PEACH_VECTOR_BEGIN: path.reset(); break;
      case PEACH_VECTOR_MOVE: path.moveTo(a[0],a[1]); break;
      case PEACH_VECTOR_LINE: path.lineTo(a[0],a[1]); break;
      case PEACH_VECTOR_CUBIC: path.cubicTo(a[0],a[1],a[2],a[3],a[4],a[5]); break;
      case PEACH_VECTOR_QUAD: path.quadTo(a[0],a[1],a[2],a[3]); break;
      case PEACH_VECTOR_CLOSE: path.close(); break;
      case PEACH_VECTOR_SOLID:
      case PEACH_VECTOR_LINEAR:
      case PEACH_VECTOR_RADIAL: source = a; brushOp = op; break;
      case PEACH_VECTOR_IMAGE: {
        if (geometryOnly) {
          include(SkRect::MakeXYWH(a[0], a[1], a[2], a[3]));
          break;
        }
        auto bytes = SkData::MakeUninitialized(size_t(a[6]));
        if (!bytes) break;
        peach_vector::unpackBytes(a + 7, {static_cast<uint8_t*>(bytes->writable_data()), bytes->size()});
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
        // defer decode until compositor paint so PEACH_VECTOR_IMAGE never invokes
        // SkCodec before the demand-loaded codec module installs.
        auto image = peach_image_paint::encodedCanvasImage(
            bytes->data(), bytes->size(), SkISize{1 << 16, 1 << 16});
        if (!image && peach_gif_ready()) image = SkImages::DeferredFromEncodedData(std::move(bytes));
#else
        auto image = SkImages::DeferredFromEncodedData(std::move(bytes));
#endif
        if (!image) break;
        const auto box = peach_vector::imageBox(a, image->width(), image->height());
        include(SkRect::MakeXYWH(a[0], a[1], a[2], a[3]));
        canvas->save();
        canvas->clipRect(SkRect::MakeXYWH(a[0], a[1], a[2], a[3]));
        canvas->drawImageRect(image.get(), SkRect::MakeXYWH(box.x, box.y, box.width, box.height),
                              SkSamplingOptions(SkFilterMode::kLinear));
        canvas->restore();
        break;
      }
      case PEACH_VECTOR_SHADER:
        if (geometryOnly || peachDrawVectorShader(canvas, a))
          include(SkRect::MakeXYWH(a[0], a[1], a[2], a[3]));
        break;
      case PEACH_VECTOR_FILL: case PEACH_VECTOR_STROKE: {
        const bool stroke = op == PEACH_VECTOR_STROKE;
        if (stroke && !a[0]) break;
        SkPath geometry = path.snapshot();
        const bool measureStroke = measure && stroke && mode == BoundsMode::Stroke;
        if (measure && !measureStroke) include(geometry.computeTightBounds());
        if (geometryOnly && !measureStroke) break;
        geometry.setFillType(!stroke && a[0] ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
        SkPaint paint; paint.setAntiAlias(true);
        if (stroke) {
          paint.setStyle(SkPaint::kStroke_Style); paint.setStrokeWidth(a[0]);
          paint.setStrokeCap(static_cast<SkPaint::Cap>(int(a[1])));
          paint.setStrokeJoin(static_cast<SkPaint::Join>(int(a[2]))); paint.setStrokeMiter(a[3]);
          if (measureStroke) {
            include(skpathutils::FillPathWithPaint(geometry, paint).computeTightBounds());
            break;
          }
          if (n > 6) { std::vector<SkScalar> dash(a + 6,a + n); paint.setPathEffect(SkDashPathEffect::Make({dash.data(),dash.size()},a[5])); }
        }
        if (!source) break;
        brush(paint,source,brushOp,geometry,stroke ? a[4] : a[1]);
        canvas->drawPath(geometry,paint); break;
      }
      case PEACH_VECTOR_MASK: {
        if (n < 8 || a[7] < 0) break;
        const size_t targetWords = size_t(a[7]);
        if (targetWords > static_cast<size_t>(n - 8)) break;
        const double* target = a + 8;
        if (geometryOnly || a[1] == peach_vector::kBasicShapeRegion) {
          canvas->save();
          if (!geometryOnly)
            if (const auto path = peachVectorBasicClip(a)) canvas->clipPath(*path, true);
          SkRect targetBounds = SkRect::MakeEmpty();
          drawCommands(canvas, target, targetWords, measure ? &targetBounds : nullptr, mode);
          canvas->restore();
          include(targetBounds);
          break;
        }
        const bool needsBounds = measure || a[1] == peach_vector::kObjectRegion || a[2];
        SkRect targetBounds = SkRect::MakeEmpty();
        canvas->saveLayer(nullptr, nullptr);
        drawCommands(canvas, target, targetWords, needsBounds ? &targetBounds : nullptr);
        SkPaint paint;
        paint.setBlendMode(SkBlendMode::kDstIn);
        if (!a[0]) paint.setColorFilter(SkLumaColorFilter::Make());
        canvas->saveLayer(nullptr, &paint);
        if (a[1] != peach_vector::kUnboundedRegion) {
          const auto box = peach_vector::maskBox(a, {
            targetBounds.x(), targetBounds.y(), targetBounds.width(), targetBounds.height(),
          });
          canvas->clipRect(SkRect::MakeXYWH(box.x, box.y, box.width, box.height), true);
        }
        const double* mask = target + targetWords;
        if (a[2] == double(peach_vector::kTransformedObjectContent)) {
          if (mask + 6 > a + n) { canvas->restore(); canvas->restore(); break; }
          canvas->concat(affine(mask));
          mask += 6;
        }
        if (a[2]) {
          canvas->translate(targetBounds.x(), targetBounds.y());
          canvas->scale(targetBounds.width(), targetBounds.height());
        }
        if (mask <= a + n) drawCommands(canvas, mask, static_cast<size_t>(a + n - mask));
        canvas->restore();
        canvas->restore();
        include(targetBounds);
        break;
      }
    }
    at += 2 + n;
  }
}
}

std::optional<SkPath> peachVectorBasicClip(const double* args) {
  namespace clip = peach_paint::css_clip;
  const auto bytes = peach_vector::unpackBytes(args + 8 + size_t(args[7]), size_t(args[2]));
  clip::Shape shape{0, 'n'};
  if (!clip::readShape(std::string(bytes.begin(), bytes.end()), shape) || shape.legacy) return {};
  auto box = SkRect::MakeEmpty();
  if (shape.box == 4) box = SkRect::MakeXYWH(args[3], args[4], args[5], args[6]);
  else {
    SkCanvas measure(1, 1);
    drawCommands(&measure, args + 8, size_t(args[7]), &box,
                 shape.box == 0 || shape.box == 3 ? BoundsMode::Stroke : BoundsMode::Fill);
  }
  return clip::resolveShape(shape, box);
}

bool peachDrawVectorShader(SkCanvas* canvas, const double* a) {
  const size_t sourceSize = size_t(a[4]);
  const auto effect = runtimeShader(a + 6, sourceSize);
  const size_t count = size_t(a[5]);
  if (!effect || effect->uniforms().size() != count || !effect->children().empty()) return false;
  auto uniforms = SkData::MakeZeroInitialized(effect->uniformSize());
  auto* data = count ? static_cast<uint8_t*>(uniforms->writable_data()) : nullptr;
  const double* field = a + 6 + (sourceSize + 3) / 4;
  std::unordered_set<std::string_view> seen;
  for (size_t i = 0; i < count; ++i) {
    const size_t bytes = size_t(field[0]), length = size_t(field[1]);
    const auto name = peach_vector::unpackBytes(field + 2, bytes);
    const auto* uniform = effect->findUniform({
      reinterpret_cast<const char*>(name.data()), name.size(),
    });
    using UniformType = SkRuntimeEffect::Uniform::Type;
    if (!uniform || !seen.insert(uniform->name).second || uniform->type >= UniformType::kInt ||
        uniform->sizeInBytes() != length * sizeof(float)) return false;
    field += 2 + (bytes + 3) / 4;
    for (size_t j = 0; j < length; ++j) {
      const float value = float(field[j]);
      std::memcpy(data + uniform->offset + j * sizeof(value), &value, sizeof(value));
    }
    field += length;
  }
  auto shader = effect->makeShader(std::move(uniforms), {});
  if (!shader) return false;
  SkPaint paint;
  paint.setShader(std::move(shader));
  paint.setAntiAlias(true);
  canvas->drawRect(SkRect::MakeXYWH(a[0], a[1], a[2], a[3]), paint);
  return true;
}

static void drawVector(SkCanvas* canvas, const double* words, size_t count, double width, double height,
                       bool useViewportClip) {
  if (!canvas || !words || count < 8) return;
  const auto viewport = peach_vector::viewport(words,width,height);
  canvas->save();
  if (useViewportClip) canvas->clipRect(SkRect::MakeWH(width,height));
  canvas->translate(viewport.x,viewport.y); canvas->scale(viewport.width,viewport.height);
  drawCommands(canvas, words + 8, count - 8);
  canvas->restore();
}

void peachDrawVector(SkCanvas* canvas, const double* words, size_t count, double width, double height) {
  drawVector(canvas, words, count, width, height, true);
}

namespace {
using peach::services::Value;

class CaptureVectorPaths final : public SkPaintFilterCanvas {
public:
  CaptureVectorPaths(SkCanvas* target, SkRect viewport)
      : SkPaintFilterCanvas(target), viewport_(viewport) {}

  Value take() { return supported_ ? std::move(paths_) : Value(); }

private:
  bool onFilter(SkPaint&) const override {
    supported_ = false;
    return false;
  }

  void onDrawPath(const SkPath& path, const SkPaint& paint) override {
    if (!supported_ || path.isEmpty() || !paint.getAlphaf()) return;
    const auto matrix = getTotalMatrix();
    if (matrix.hasPerspective() || path.isInverseFillType() || !paint.isAntiAlias() ||
        paint.asBlendMode() != SkBlendMode::kSrcOver || paint.getShader() ||
        paint.getImageFilter() || paint.getColorFilter() || paint.getMaskFilter()) {
      supported_ = false;
      return;
    }
    SkPathBuilder outline;
    if (!skpathutils::FillPathWithPaint(path, paint, &outline, nullptr, matrix)) {
      supported_ = false;
      return;
    }
    const auto transformed = outline.detach().tryMakeTransform(matrix);
    if (!transformed || transformed->isEmpty()) return;
    const auto commands = SkParsePath::ToSVGString(*transformed);
    const auto color = paint.getColor();
    char fill[10];
    std::snprintf(fill, sizeof fill, "#%08x", (color << 8) | (color >> 24));
    auto props = Value::object();
    props.set("d", commands.c_str());
    props.set("fill", fill);
    props.set("stroke", "none");
    if (transformed->getFillType() == SkPathFillType::kEvenOdd) props.set("fillRule", "evenodd");
    paths_.items.push_back(std::move(props));
  }

  void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix, const SkPaint* paint) override {
    if (paint) {
      supported_ = false;
      return;
    }
    SkAutoCanvasRestore restore(this, true);
    if (matrix) concat(*matrix);
    picture->playback(this);
  }

  SaveLayerStrategy getSaveLayerStrategy(const SaveLayerRec&) override {
    supported_ = false;
    return kNoLayer_SaveLayerStrategy;
  }
  void onDrawShadowRec(const SkPath&, const SkDrawShadowRec&) override { supported_ = false; }
  void onClipRect(const SkRect& rect, SkClipOp op, ClipEdgeStyle edge) override {
    if (rect != viewport_ || op != SkClipOp::kIntersect || !getTotalMatrix().isIdentity())
      supported_ = false;
    SkPaintFilterCanvas::onClipRect(rect, op, edge);
  }
  void onClipRRect(const SkRRect&, SkClipOp, ClipEdgeStyle) override { supported_ = false; }
  void onClipPath(const SkPath&, SkClipOp, ClipEdgeStyle) override { supported_ = false; }
  void onClipRegion(const SkRegion&, SkClipOp) override { supported_ = false; }
  void onClipShader(sk_sp<SkShader>, SkClipOp) override { supported_ = false; }

  SkRect viewport_;
  mutable bool supported_ = true;
  Value paths_ = Value::array();
};

class PictureInk final : public SkPaintFilterCanvas {
public:
  static constexpr float kScale = 3;
  explicit PictureInk(SkCanvas* target) : SkPaintFilterCanvas(target) {}

  SkRegion region;
  mutable bool pathsOnly = true;

private:
  bool onFilter(SkPaint&) const override {
    pathsOnly = false;
    return false;
  }

  void onDrawPath(const SkPath& path, const SkPaint& paint) override {
    if (path.isEmpty() || !paint.getAlphaf()) return;
    const auto matrix = getTotalMatrix();
    SkPathBuilder outline;
    if (matrix.hasPerspective() || path.isInverseFillType() ||
        !skpathutils::FillPathWithPaint(path, paint, &outline, nullptr, matrix)) {
      pathsOnly = false;
      return;
    }
    const auto drawn = outline.detach().tryMakeTransform(SkMatrix::Concat(SkMatrix::Scale(kScale, kScale), matrix));
    if (!drawn) return;
    SkRegion ink;
    if (ink.setPath(*drawn, SkRegion(drawn->getBounds().roundOut()))) region.op(ink, SkRegion::kUnion_Op);
  }

  void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix, const SkPaint*) override {
    SkAutoCanvasRestore restore(this, true);
    if (matrix) concat(*matrix);
    picture->playback(this);
  }
};
}  // namespace

std::vector<SkRect> peachPictureInk(const SkPicture& picture, size_t limit) {
  SkNoDrawCanvas target(SkIRect::MakeLTRB(-1048576, -1048576, 1048576, 1048576));
  PictureInk ink(&target);
  picture.playback(&ink);
  if (!ink.pathsOnly) return {picture.cullRect()};
  const auto back = [](const SkIRect& box) {
    return SkRect::MakeLTRB(box.fLeft / PictureInk::kScale, box.fTop / PictureInk::kScale,
                            box.fRight / PictureInk::kScale, box.fBottom / PictureInk::kScale);
  };
  std::vector<SkRect> boxes;
  for (SkRegion::Iterator at(ink.region); !at.done(); at.next()) {
    if (boxes.size() == limit) return {back(ink.region.getBounds())};
    boxes.push_back(back(at.rect()));
  }
  return boxes;
}

Value peachCaptureVectorPaths(const SkPicture& picture, double width, double height) {
  SkNoDrawCanvas target(SkIRect::MakeLTRB(-1048576, -1048576, 1048576, 1048576));
  CaptureVectorPaths capture(&target, SkRect::MakeWH(width, height));
  picture.playback(&capture);
  return capture.take();
}

sk_sp<SkPicture> peachVectorPicture(const uint8_t* bytes, size_t length, double width, double height,
                                  bool useViewportClip) {
  SkPictureRecorder recorder;
  SkRTreeFactory bounds;
  constexpr auto limit = SK_ScalarMax / 2;
  SkCanvas* canvas = useViewportClip ? recorder.beginRecording(SkRect::MakeWH(width, height))
      : recorder.beginRecording(SkRect::MakeLTRB(-limit, -limit, limit, limit), &bounds);
  if (!length) return recorder.finishRecordingAsPicture();
  std::vector<double> record(length / 8);
  std::memcpy(record.data(),bytes,length);
  drawVector(canvas, record.data(), record.size(), width, height, useViewportClip);
  return recorder.finishRecordingAsPicture();
}

sk_sp<SkPicture> peachPolylinePicture(const peach_polyline& line) {
  SkPathBuilder builder;
  builder.moveTo(line.points[0].x, line.points[0].y);
  for (size_t point = 1; point < line.count; ++point) builder.lineTo(line.points[point].x, line.points[point].y);
  SkPath path = builder.detach();
  if (line.trim_start != 0 || line.trim_end != 1) {
    SkPathMeasure measure(path, false);
    SkPathBuilder trimmed;
    measure.getSegment(line.trim_start * measure.getLength(), line.trim_end * measure.getLength(), &trimmed, true);
    path = trimmed.detach();
  }
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setColor4f({float(line.color[0]), float(line.color[1]), float(line.color[2]), float(line.color[3])});
  paint.setStrokeWidth(line.width);
  paint.setStrokeCap(static_cast<SkPaint::Cap>(line.cap));
  paint.setStrokeJoin(static_cast<SkPaint::Join>(line.join));
  paint.setStrokeMiter(line.miter_limit);
  SkPictureRecorder recorder;
  const auto outset = line.width * line.miter_limit;
  SkCanvas* canvas = recorder.beginRecording(path.getBounds().makeOutset(outset, outset));
  if (line.width > 0) canvas->drawPath(path, paint);
  return recorder.finishRecordingAsPicture();
}
