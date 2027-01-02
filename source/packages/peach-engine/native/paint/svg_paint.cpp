#include "svg_client_wasm.h"
#include "../core/value_codec.h"
#include "../core/json_value.h"
#include "../core/scene_text.h"
#include "../core/scene_slots.h"
#include "../core/uikit_commit.h"
#include "../core/one_surface.h"
#include "text_transport.h"
#include "svg_paint.h"
#include "svg_geometry.h"

#include "../scene_table.h"
#include "paint_facts.h"
#include "boundary_policy.h"
#include "image_paint.h"
#include "paint_values.h"
#include "symbol_image.h"
#include "wireframe.h"
#include "../text/attributed_paragraph.h"
#include "../text/font_extras.h"
#include "../text/paragraph_program_writer.h"
#include "../image/image_geometry.h"
#include "../pointer_lane.h"

#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkContourMeasure.h"
#include "include/core/SkFont.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkBBHFactory.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRSXform.h"
#include "include/core/SkShader.h"
#include "include/core/SkStrokeRec.h"
#include "include/core/SkTextBlob.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkLumaColorFilter.h"
#include "include/utils/SkParsePath.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "src/core/SkPathPriv.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// box.cpp: react-native-svg's source-over color boundary and FeComposite arithmetic
extern "C" void peach_svg_source_color(SkPaint* paint, int ios);
namespace peach_svg_effects {
sk_sp<SkImageFilter> arithmetic(float k1, float k2, float k3, float k4, bool android,
                                sk_sp<SkImageFilter> in1, sk_sp<SkImageFilter> in2);
}


static peach_status pathPicture(std::span<const uint8_t> payload, sk_sp<SkPicture>& drawing) {
  if (payload.empty()) return PEACH_OK;
  struct Request {
    uint32_t rgba, mode;
  } request;
  if (payload.size() <= sizeof(request)) return PEACH_E_SCHEMA;
  std::memcpy(&request, payload.data(), sizeof(request));
  if (request.mode > 4) return PEACH_E_SCHEMA;

  SkPath path;
  SkPaint paint;
  paint.setAntiAlias(true);
  const auto rgba = request.rgba;
  paint.setColor(SkColorSetARGB(rgba & 255, rgba >> 24, (rgba >> 16) & 255, (rgba >> 8) & 255));
  SkRect recordBounds = SkRect::MakeEmpty();

  if (request.mode <= 1) {
    const std::string svg(payload.begin() + sizeof(request), payload.end());
    if (svg.find('\0') != std::string::npos) return PEACH_E_SCHEMA;
    auto parsed = SkParsePath::FromSVGString(svg.c_str());
    if (!parsed || !parsed->isFinite()) return PEACH_E_SCHEMA;
    path = std::move(*parsed);
    if (path.isEmpty() || path.getBounds().isEmpty()) return PEACH_OK;
    path.setFillType(request.mode ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
    recordBounds = path.getBounds();
  } else {
    size_t offset = sizeof(request);
    struct StrokeHeader {
      float lineWidth, miterLimit, strokeStart, strokeEnd, dashPhase;
      uint32_t cap, join, dashCount;
    } sh{};
    std::vector<float> dashes;
    if (request.mode == 4) {
      if (offset + sizeof(sh) > payload.size()) return PEACH_E_SCHEMA;
      std::memcpy(&sh, payload.data() + offset, sizeof(sh));
      offset += sizeof(sh);
      if (sh.cap > 2 || sh.join > 2) return PEACH_E_SCHEMA;
      if (size_t(sh.dashCount) > (payload.size() - offset) / sizeof(float)) return PEACH_E_SCHEMA;
      if (sh.dashCount > 0) {
        dashes.resize(sh.dashCount);
        std::memcpy(dashes.data(), payload.data() + offset, size_t(sh.dashCount) * sizeof(float));
        offset += size_t(sh.dashCount) * sizeof(float);
      }
    }
    if (offset + sizeof(uint32_t) > payload.size()) return PEACH_E_SCHEMA;
    uint32_t verbCount = 0;
    std::memcpy(&verbCount, payload.data() + offset, sizeof(verbCount));
    offset += sizeof(verbCount);
    const size_t paddedVerbs = (size_t(verbCount) + 3u) & ~size_t(3u);
    if (offset + paddedVerbs > payload.size()) return PEACH_E_SCHEMA;
    const uint8_t* verbs = payload.data() + offset;
    offset += paddedVerbs;
    size_t coordCount = 0;
    for (uint32_t i = 0; i < verbCount; ++i) {
      switch (verbs[i]) {
        case 0: case 1: coordCount += 2; break;
        case 2: coordCount += 4; break;
        case 3: coordCount += 6; break;
        case 4: break;
        default: return PEACH_E_SCHEMA;
      }
    }
    if (offset + coordCount * sizeof(float) != payload.size()) return PEACH_E_SCHEMA;
    const uint8_t* coordBytes = payload.data() + offset;
    auto readFloat = [&](size_t index) {
      float v = 0;
      std::memcpy(&v, coordBytes + index * sizeof(float), sizeof(float));
      return v;
    };
    SkPathBuilder builder;
    size_t c = 0;
    for (uint32_t i = 0; i < verbCount; ++i) {
      switch (verbs[i]) {
        case 0: {
          const float x = readFloat(c), y = readFloat(c + 1);
          c += 2;
          if (!std::isfinite(x) || !std::isfinite(y)) return PEACH_E_SCHEMA;
          builder.moveTo(x, y);
          break;
        }
        case 1: {
          const float x = readFloat(c), y = readFloat(c + 1);
          c += 2;
          if (!std::isfinite(x) || !std::isfinite(y)) return PEACH_E_SCHEMA;
          builder.lineTo(x, y);
          break;
        }
        case 2: {
          const float cx = readFloat(c), cy = readFloat(c + 1);
          const float x = readFloat(c + 2), y = readFloat(c + 3);
          c += 4;
          if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(x) || !std::isfinite(y))
            return PEACH_E_SCHEMA;
          builder.quadTo(cx, cy, x, y);
          break;
        }
        case 3: {
          const float c1x = readFloat(c), c1y = readFloat(c + 1);
          const float c2x = readFloat(c + 2), c2y = readFloat(c + 3);
          const float x = readFloat(c + 4), y = readFloat(c + 5);
          c += 6;
          if (!std::isfinite(c1x) || !std::isfinite(c1y) || !std::isfinite(c2x) ||
              !std::isfinite(c2y) || !std::isfinite(x) || !std::isfinite(y))
            return PEACH_E_SCHEMA;
          builder.cubicTo(c1x, c1y, c2x, c2y, x, y);
          break;
        }
        case 4: builder.close(); break;
      }
    }
    path = builder.detach();
    if (!path.isFinite()) return PEACH_E_SCHEMA;
    if (path.isEmpty()) return PEACH_OK;

    if (request.mode == 4) {
      if (!std::isfinite(sh.lineWidth) || sh.lineWidth <= 0.f || !std::isfinite(sh.strokeStart) ||
          !std::isfinite(sh.strokeEnd))
        return PEACH_OK;
      const float trimStart = std::clamp(sh.strokeStart, 0.f, 1.f);
      const float trimEnd = std::clamp(sh.strokeEnd, 0.f, 1.f);
      if (trimStart >= trimEnd) return PEACH_OK;
      if (trimStart > 0.f || trimEnd < 1.f) {
        SkContourMeasureIter iter(path, false);
        std::vector<sk_sp<SkContourMeasure>> contours;
        float totalLen = 0.f;
        while (auto contour = iter.next()) {
          totalLen += contour->length();
          contours.push_back(std::move(contour));
        }
        if (totalLen <= 0.f) return PEACH_OK;
        const float first = trimStart * totalLen;
        const float last = trimEnd * totalLen;
        SkPathBuilder trimmed;
        float cursor = 0.f;
        for (const auto& contour : contours) {
          const float len = contour->length();
          const float next = cursor + len;
          if (len > 0.f && next > first && cursor < last) {
            const float s = std::max(0.f, first - cursor);
            const float e = std::min(len, last - cursor);
            if (s < e && contour->getSegment(s, e, &trimmed, true) &&
                s <= 0.f && e >= len && contour->isClosed()) {
              trimmed.close();
            }
          }
          cursor = next;
        }
        path = trimmed.detach();
      }
      if (!dashes.empty()) {
        float sum = 0.f;
        bool valid = true;
        for (float d : dashes) {
          if (!std::isfinite(d) || d < 0.f) { valid = false; break; }
          sum += d;
        }
        if (valid && sum > 0.f) {
          if (dashes.size() & 1u) {
            const size_t n = dashes.size();
            dashes.resize(n * 2);
            std::copy_n(dashes.begin(), n, dashes.begin() + n);
          }
          const float phase = std::isfinite(sh.dashPhase) ? sh.dashPhase : 0.f;
          if (auto dash = SkDashPathEffect::Make(dashes, phase)) {
            SkPathBuilder dashed;
            SkStrokeRec rec(SkStrokeRec::kHairline_InitStyle);
            if (dash->filterPath(&dashed, path, &rec)) path = dashed.detach();
          }
        }
      }
      if (path.isEmpty()) return PEACH_OK;
      paint.setStyle(SkPaint::kStroke_Style);
      paint.setStrokeWidth(sh.lineWidth);
      paint.setStrokeCap(sh.cap == 1 ? SkPaint::kRound_Cap
                         : sh.cap == 2 ? SkPaint::kSquare_Cap : SkPaint::kButt_Cap);
      paint.setStrokeJoin(sh.join == 1 ? SkPaint::kRound_Join
                          : sh.join == 2 ? SkPaint::kBevel_Join : SkPaint::kMiter_Join);
      const float miter = std::isfinite(sh.miterLimit) && sh.miterLimit > 0.f ? sh.miterLimit : 10.f;
      paint.setStrokeMiter(miter);
      float padScale = sh.cap == 2 ? 1.4142136f : 1.f;
      if (sh.join == 0 && miter > padScale) {
        auto unitVec = [](SkPoint a, SkPoint b, SkPoint& out) -> bool {
          const float dx = b.fX - a.fX, dy = b.fY - a.fY;
          const float len = std::hypot(dx, dy);
          if (len <= 1e-6f) return false;
          out = {dx / len, dy / len};
          return true;
        };
        auto joinScale = [&](SkPoint u, SkPoint v) {
          const float dot = std::clamp(u.fX * v.fX + u.fY * v.fY, -1.f, 1.f);
          if (dot >= 0.9999f) return;
          const float denom = 1.f + dot;
          const float s = denom <= 1e-6f ? miter : std::min(miter, std::sqrt(2.f / denom));
          if (s > padScale) padScale = s;
        };
        bool hasFirst = false, hasPrev = false;
        SkPoint firstIn{}, prevOut{}, subStart{}, cur{};
        for (auto [verb, pts, w] : SkPathPriv::Iterate(path)) {
          (void)w;
          if (verb == SkPathVerb::kMove) {
            hasFirst = hasPrev = false;
            subStart = cur = pts[0];
            continue;
          }
          SkPoint in{}, out{};
          bool okIn = false, okOut = false;
          if (verb == SkPathVerb::kLine) {
            okIn = okOut = unitVec(pts[0], pts[1], in);
            out = in;
            cur = pts[1];
          } else if (verb == SkPathVerb::kQuad || verb == SkPathVerb::kConic) {
            okIn = unitVec(pts[0], pts[1], in) || unitVec(pts[0], pts[2], in);
            okOut = unitVec(pts[1], pts[2], out) || unitVec(pts[0], pts[2], out);
            cur = pts[2];
          } else if (verb == SkPathVerb::kCubic) {
            okIn = unitVec(pts[0], pts[1], in) || unitVec(pts[0], pts[2], in) || unitVec(pts[0], pts[3], in);
            okOut = unitVec(pts[2], pts[3], out) || unitVec(pts[1], pts[3], out) || unitVec(pts[0], pts[3], out);
            cur = pts[3];
          } else if (verb == SkPathVerb::kClose) {
            SkPoint closeDir{};
            if (unitVec(cur, subStart, closeDir)) {
              if (hasPrev) joinScale(prevOut, closeDir);
              if (hasFirst) joinScale(closeDir, firstIn);
            } else if (hasPrev && hasFirst) {
              joinScale(prevOut, firstIn);
            }
            hasFirst = hasPrev = false;
            cur = subStart;
            continue;
          }
          if (okIn) {
            if (hasPrev) joinScale(prevOut, in);
            if (!hasFirst) { firstIn = in; hasFirst = true; }
          }
          if (okOut) { prevOut = out; hasPrev = true; }
        }
      }
      const float pad = 0.5f * sh.lineWidth * padScale + 1.f;
      recordBounds = path.getBounds();
      recordBounds.outset(pad, pad);
    } else {
      if (path.getBounds().isEmpty()) return PEACH_OK;
      path.setFillType(request.mode == 3 ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
      recordBounds = path.getBounds();
    }
  }

  SkPictureRecorder recording;
  recording.beginRecording(recordBounds)->drawPath(path, paint);
  drawing = recording.finishRecordingAsPicture();
  return drawing ? PEACH_OK : PEACH_E_SCHEMA;
}

peach_status peach_uikit::stagePath(peach_txn* txn, peach_node node, std::span<const uint8_t> payload) {
  sk_sp<SkPicture> drawing;
  const auto status = pathPicture(payload, drawing);
  if (status != PEACH_OK) return status;
  if (!drawing) return peach_core_scene::stageControllerVector(txn, node, {});
  const auto picture = peach_text_transport::picture(drawing);
  if (picture.empty()) return PEACH_E_SCHEMA;
  const peach_scene_svg_picture_record header{1, uint32_t(picture.size()), 1, 0, 0};
  std::vector<uint8_t> bytes(sizeof(header) + picture.size());
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::copy(picture.begin(), picture.end(), bytes.begin() + sizeof(header));
  return peach_core_scene::stageControllerVector(txn, node, bytes);
}

void peach_uikit::presentPath(int slot, std::span<const uint8_t> payload) {
  sk_sp<SkPicture> drawing;
  pathPicture(payload, drawing);
  peach::one::publishPicture(slot, drawing);
}

namespace peach_svg {
namespace {

using peach_paint::PaintValue;
using peach_paint::paintField;
namespace pv = peach_paint;
uint64_t sampledImages = 0;

// ---------------------------------------------------------------- values

const PaintValue& props(int slot) { return pv::nodeProps(slot); }
const std::string& typeOf(int slot) { return props(slot).get("__type").text; }

template <class F>
void eachChild(int slot, F&& visit) {
    using namespace peach_scene;
    for (int child = scene_integers[slot * kI32Stride + kFirstChild]; child >= 0;
         child = scene_integers[child * kI32Stride + kNextSibling])
        if (scene_integers[child * kI32Stride + kTextRole] != kTextFragment) visit(child);
}

bool isType(int slot, const char* name) { return typeOf(slot) == name; }

std::string trim(const std::string& text) {
    size_t start = 0, end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(start, end - start);
}

bool endsWithPercent(const std::string& text) {
    const std::string t = trim(text);
    return !t.empty() && t.back() == '%';
}

// javascript's parseFloat(value)
double parseFloatOf(const PaintValue& value) { return value.floatValue(); }

// javascript's Number(value)
double numberOf(const PaintValue& value) { return value.numericValue(); }

// parseSvgLength: a number, a percentage of `relative`, or `fallback`
double svgLength(const PaintValue& value, double relative, double fallback = 0) {
    if (value.kind == pv::kNumber) return std::isfinite(value.number) ? value.number : fallback;
    if (value.kind != pv::kString) return fallback;
    const std::string t = trim(value.text);
    if (t.empty()) return fallback;
    PaintValue trimmed;
    trimmed.kind = pv::kString;
    trimmed.text = t;
    if (t.back() == '%') {
        const double percent = trimmed.floatValue();
        return std::isfinite(percent) ? percent / 100 * relative : fallback;
    }
    const double parsed = trimmed.floatValue();
    return std::isfinite(parsed) ? parsed : fallback;
}

// parseSvgBoundingBoxLength: a fraction (or percentage) of `relative`
double boxLength(const PaintValue& value, double relative, double fraction) {
    if (value.kind == pv::kNumber)
        return std::isfinite(value.number) ? value.number * relative : fraction * relative;
    if (value.kind == pv::kString) {
        const double parsed = value.floatValue();
        if (!std::isfinite(parsed)) return fraction * relative;
        return (endsWithPercent(value.text) ? parsed / 100 : parsed) * relative;
    }
    return fraction * relative;
}

std::optional<double> firstTextLength(const PaintValue& value, double relative) {
    const PaintValue& first = value.kind == pv::kArray
                                      ? (value.elements.empty() ? PaintValue() : value.elements[0])
                                      : value;
    if (first.kind == pv::kUndefined || first.kind == pv::kNull ||
        (first.kind == pv::kString && first.text.empty()))
        return std::nullopt;
    const double parsed = svgLength(first, relative, NAN);
    if (!std::isfinite(parsed)) return std::nullopt;
    return parsed;
}

bool explicitProp(const PaintValue& p, const char* name) {
    const PaintValue& list = p.get("propList");
    if (list.kind == pv::kArray) {
        for (const auto& entry : list.elements)
            if (entry.kind == pv::kString && entry.text == name) return true;
        return false;
    }
    if (std::strcmp(name, "fill") == 0) {
        const PaintValue& fill = p.get("fill");
        if (fill.kind == pv::kObject && fill.get("type").kind == pv::kNumber &&
            fill.get("type").number == 0)
            return false;
    }
    return p.get(name).defined();
}

// svgReferenceId: `url(#name)`, `#name` or `name`
std::string referenceId(const PaintValue& value) {
    if (value.kind != pv::kString || value.text.empty()) return "";
    const std::string& v = value.text;
    if (v.rfind("url(", 0) == 0 && v.back() == ')') {
        std::string inner = v.substr(4, v.size() - 5);
        size_t start = 0, end = inner.size();
        while (start < end && std::isspace(static_cast<unsigned char>(inner[start]))) ++start;
        while (end > start && std::isspace(static_cast<unsigned char>(inner[end - 1]))) --end;
        inner = inner.substr(start, end - start);
        if (!inner.empty() && (inner.front() == '\'' || inner.front() == '"')) inner.erase(0, 1);
        if (!inner.empty() && (inner.back() == '\'' || inner.back() == '"')) inner.pop_back();
        if (!inner.empty() && inner.front() == '#') inner.erase(0, 1);
        bool plain = !inner.empty();
        for (char c : inner)
            if (c == ')' || c == '\'' || c == '"' || std::isspace(static_cast<unsigned char>(c)))
                plain = false;
        if (plain) return inner;
    }
    std::string clean = v.front() == '#' ? v.substr(1) : v;
    if (!clean.empty() && (clean.front() == '\'' || clean.front() == '"')) clean.erase(0, 1);
    if (!clean.empty() && (clean.back() == '\'' || clean.back() == '"')) clean.pop_back();
    return clean;
}

// a template's name: props.name ?? props.id
std::string templateName(const PaintValue& p) {
    const PaintValue& name = p.get("name");
    const PaintValue& chosen = name.kind == pv::kUndefined || name.kind == pv::kNull ? p.get("id") : name;
    return chosen.kind == pv::kString ? chosen.text : "";
}

// javascript's text.split(/[\s,]+/).map(Number): empty tokens are 0
std::vector<double> splitNumbers(const std::string& text) {
    std::vector<double> out;
    std::string current;
    bool separator = false;
    const auto flush = [&] {
        PaintValue token;
        token.kind = pv::kString;
        token.text = current;
        out.push_back(token.numericValue());
        current.clear();
    };
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) || c == ',') {
            if (!separator) flush();
            separator = true;
        } else {
            current += c;
            separator = false;
        }
    }
    flush();
    return out;
}

std::vector<double> withoutNaN(std::vector<double> values) {
    values.erase(std::remove_if(values.begin(), values.end(), [](double v) { return std::isnan(v); }),
                 values.end());
    return values;
}

// parsePoints
std::vector<double> numberList(const std::string& text) {
    if (text.empty()) return {};
    return withoutNaN(splitNumbers(trim(text)));
}

// ---------------------------------------------------------------- matrices

// a row-major 3x3, as canvaskit's Matrix helpers compute in doubles
using Mat = std::array<double, 9>;

constexpr Mat kIdentity{1, 0, 0, 0, 1, 0, 0, 0, 1};

Mat multiply(const Mat& a, const Mat& b) {
    Mat out{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            double sum = 0;
            for (int k = 0; k < 3; ++k) sum += a[r * 3 + k] * b[k * 3 + c];
            out[r * 3 + c] = sum;
        }
    return out;
}

std::optional<Mat> invert(const Mat& m) {
    const double det = m[0] * m[4] * m[8] + m[1] * m[5] * m[6] + m[2] * m[3] * m[7] -
                       m[2] * m[4] * m[6] - m[1] * m[3] * m[8] - m[0] * m[5] * m[7];
    if (det == 0 || std::isnan(det)) return std::nullopt;
    return Mat{(m[4] * m[8] - m[5] * m[7]) / det, (m[2] * m[7] - m[1] * m[8]) / det,
               (m[1] * m[5] - m[2] * m[4]) / det, (m[5] * m[6] - m[3] * m[8]) / det,
               (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
               (m[3] * m[7] - m[4] * m[6]) / det, (m[1] * m[6] - m[0] * m[7]) / det,
               (m[0] * m[4] - m[1] * m[3]) / det};
}

Mat translated(double x, double y) { return {1, 0, x, 0, 1, y, 0, 0, 1}; }
Mat scaled(double x, double y) { return {x, 0, 0, 0, y, 0, 0, 0, 1}; }

Mat totalOf(const SkCanvas* canvas) {
    const SkMatrix m = canvas->getLocalToDeviceAs3x3();
    Mat out;
    for (int i = 0; i < 9; ++i) out[i] = m.get(i);
    return out;
}

SkMatrix skMatrix(const Mat& m) {
    return SkMatrix::MakeAll(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]);
}

void mapPoint(const Mat& m, double& x, double& y) {
    const double denom = m[6] * x + m[7] * y + m[8];
    const double tx = m[0] * x + m[1] * y + m[2];
    const double ty = m[3] * x + m[4] * y + m[5];
    x = tx / denom;
    y = ty / denom;
}

SkPath transformedPath(const SkPath& path, const Mat& m) {
    SkPathBuilder builder;
    builder.addPath(path, skMatrix(m));
    return builder.detach();
}

struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
};

Rect mapRect(const Mat& m, const Rect& r) {
    double xs[4] = {r.x, r.x + r.w, r.x, r.x + r.w};
    double ys[4] = {r.y, r.y, r.y + r.h, r.y + r.h};
    for (int i = 0; i < 4; ++i) mapPoint(m, xs[i], ys[i]);
    const double left = std::min({xs[0], xs[1], xs[2], xs[3]});
    const double top = std::min({ys[0], ys[1], ys[2], ys[3]});
    return {left, top, std::max({xs[0], xs[1], xs[2], xs[3]}) - left,
            std::max({ys[0], ys[1], ys[2], ys[3]}) - top};
}

SkRect xywh(double x, double y, double w, double h) {
    return SkRect::MakeXYWH(x, y, w, h);
}

// ---------------------------------------------------------------- viewBox
using geometry::ViewBox;
using geometry::fitViewBox;
using geometry::normalizeZero;

bool finiteNumber(const PaintValue& v) { return v.kind == pv::kNumber && std::isfinite(v.number); }

// resolveSvgRootViewBoxTransform
ViewBox rootViewBox(const PaintValue& p, double vw, double vh) {
    double bx = 0, by = 0, bw = vw, bh = vh;
    if (finiteNumber(p.get("minX")) && finiteNumber(p.get("minY")) &&
        finiteNumber(p.get("vbWidth")) && finiteNumber(p.get("vbHeight"))) {
        bx = p.get("minX").number;
        by = p.get("minY").number;
        bw = p.get("vbWidth").number;
        bh = p.get("vbHeight").number;
    } else if (p.get("viewBox").kind == pv::kString) {
        const std::vector<double> parts = splitNumbers(p.get("viewBox").text);
        if (parts.size() == 4 && std::all_of(parts.begin(), parts.end(),
                                             [](double v) { return std::isfinite(v); })) {
            bx = parts[0];
            by = parts[1];
            bw = parts[2];
            bh = parts[3];
        }
    }
    std::string aspect;
    if (p.get("minX").defined()) {
        const PaintValue& meet = p.get("meetOrSlice");
        if (meet.kind == pv::kNumber && meet.number == 2) aspect = "none";
        else {
            const PaintValue& align = p.get("align");
            aspect = (align.kind == pv::kString ? align.text : std::string("xMidYMid")) +
                     (meet.kind == pv::kNumber && meet.number == 1 ? " slice" : " meet");
        }
    } else if (p.get("preserveAspectRatio").kind == pv::kString)
        aspect = p.get("preserveAspectRatio").text;
    ViewBox out = fitViewBox(vw, vh, bx, by, bw, bh, aspect);
    out.viewBoxWidth = bw;
    out.viewBoxHeight = bh;
    return out;
}

// ---------------------------------------------------------------- colors and brushes

// a color in both schemes, as the props writer resolved it; `falsy` marks a
// value javascript treats as no brush (a processed 0 or an empty string)
struct Color {
    float rgba[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    bool falsy = false;
};

const Color& black() {
    static const Color c = [] {
        Color out;
        out.rgba[3] = out.rgba[7] = 1;
        return out;
    }();
    return c;
}

std::optional<Color> colorOf(const PaintValue& v) {
    if (v.kind == pv::kArray && v.elements.size() == 8) {
        Color c;
        for (int i = 0; i < 8; ++i) c.rgba[i] = static_cast<float>(v.elements[i].number);
        return c;
    }
    if (v.kind == pv::kNumber && v.number == 0) {
        Color c;
        c.falsy = true;
        return c;
    }
    return std::nullopt;
}

struct Brush {
    enum Kind : uint8_t { kUnset, kNone, kUrl, kColor } kind = kUnset;
    std::string url;
    Color color;
    // the javascript value is truthy
    bool truthy() const { return kind == kNone || kind == kUrl || (kind == kColor && !color.falsy); }
};

Brush noneBrush() {
    Brush b;
    b.kind = Brush::kNone;
    return b;
}

Brush colorBrush(const Color& c) {
    Brush b;
    b.kind = Brush::kColor;
    b.color = c;
    return b;
}

// a raw brush value: 'none', 'currentColor', a url string or a color
Brush rawBrush(const PaintValue& v, const Brush& current) {
    if (v.kind == pv::kNull) return noneBrush();
    if (v.kind == pv::kString) {
        if (v.text == "currentColor") return current;
        if (v.text == "none") return noneBrush();
        Brush b;
        b.kind = Brush::kUrl;
        b.url = v.text;
        return b;
    }
    if (const auto c = colorOf(v)) return colorBrush(*c);
    return Brush();
}

// resolveSvgBrush over react-native-svg's extractBrush structs
Brush resolveBrush(const PaintValue& v, const Brush& current, const Brush* contextFill,
                   const Brush* contextStroke) {
    if (v.kind != pv::kObject) return rawBrush(v, current);
    const PaintValue& type = v.get("type");
    if (type.kind == pv::kNumber) {
        switch (static_cast<int>(type.number)) {
            case 0: return rawBrush(v.get("payload"), current);
            case 1: {
                const PaintValue& ref = v.get("brushRef");
                if (ref.kind != pv::kString) return noneBrush();
                Brush b;
                b.kind = Brush::kUrl;
                b.url = "url(#" + ref.text + ")";
                return b;
            }
            case 2: return current;
            case 3: return contextFill ? *contextFill : Brush();
            case 4: return contextStroke ? *contextStroke : Brush();
        }
    }
    return colorBrush(Color());
}

// the color parseColor reads from a resolved brush, `fallback` for unset
Color brushColor(const Brush& b, const Color& fallback) {
    if (b.kind == Brush::kColor) return b.color;
    if (b.kind == Brush::kUnset) return fallback;
    return Color();
}

// ---------------------------------------------------------------- definitions

struct Length {
    double value = 0;
    bool percentage = true;
};

Length gradientLength(const PaintValue& v, double fallback) {
    if (v.kind == pv::kNumber)
        return {std::isfinite(v.number) ? v.number : fallback, !std::isfinite(v.number)};
    if (v.kind != pv::kString) return {fallback, true};
    const double parsed = v.floatValue();
    if (!std::isfinite(parsed)) return {fallback, true};
    const bool percentage = endsWithPercent(v.text);
    return {percentage ? parsed / 100 : parsed, percentage};
}

double resolveLength(const Length& l, double relative) {
    return l.percentage ? l.value * relative : l.value;
}

struct Stop {
    double offset = 0;
    Color color;
    std::optional<double> opacity;
};

struct Gradient {
    bool linear = true;
    bool userSpace = false;
    std::optional<Mat> matrix;
    Length x1, y1, x2, y2, cx, cy, rx, ry;
    std::optional<Length> fx, fy;
    std::vector<Stop> stops;
};

// svgColumnMatrixToCanvasKit
std::optional<Mat> columnMatrix(const PaintValue& v) {
    if (v.kind != pv::kArray || v.elements.size() != 6) return std::nullopt;
    double m[6];
    for (int i = 0; i < 6; ++i) {
        m[i] = numberOf(v.elements[i]);
        if (!std::isfinite(m[i])) return std::nullopt;
    }
    return Mat{m[0], m[2], m[4], m[1], m[3], m[5], 0, 0, 1};
}

struct Defs {
    std::unordered_map<std::string, Gradient> gradients;
    std::unordered_map<std::string, int> templates;
    std::unordered_map<std::string, std::optional<SkPath>> clipPaths;
    std::unordered_set<std::string> active;
};

std::vector<Stop> gradientStops(int slot) {
    std::vector<Stop> stops;
    const PaintValue& gradient = props(slot).get("gradient");
    if (gradient.kind == pv::kArray) {
        for (size_t i = 0; i + 1 < gradient.elements.size(); i += 2) {
            const double offset = numberOf(gradient.elements[i]);
            if (!std::isfinite(offset)) continue;
            Stop stop;
            stop.offset = offset;
            stop.color = colorOf(gradient.elements[i + 1]).value_or(Color());
            stops.push_back(stop);
        }
    }
    if (!stops.empty()) return stops;
    eachChild(slot, [&](int child) {
        if (!isType(child, "svg-stop")) return;
        const PaintValue& p = props(child);
        Stop stop;
        const double offset = parseFloatOf(p.get("offset"));
        stop.offset = std::isnan(offset) || offset == 0 ? 0 : offset;
        stop.color = colorOf(p.get("stopColor")).value_or(black());
        if (p.get("stopOpacity").defined()) stop.opacity = parseFloatOf(p.get("stopOpacity"));
        stops.push_back(stop);
    });
    return stops;
}

void collectDefinitions(int slot, std::optional<Defs>& defs) {
    eachChild(slot, [&](int child) {
        const PaintValue& p = props(child);
        const std::string name = templateName(p);
        if (!name.empty()) {
            if (!defs) defs.emplace();
            defs->templates[name] = child;
        }
        const std::string& type = typeOf(child);
        if (type == "svg-defs" || type == "svg-g" || type == "svg-mask" || type == "svg-clippath") {
            collectDefinitions(child, defs);
        } else if (type == "svg-lineargradient" || type == "svg-radialgradient") {
            if (name.empty()) return;
            Gradient g;
            g.linear = type == "svg-lineargradient";
            const PaintValue& units = p.get("gradientUnits");
            g.userSpace = (units.kind == pv::kNumber && units.number == 1) ||
                          (units.kind == pv::kString && units.text == "userSpaceOnUse");
            g.matrix = columnMatrix(p.get("gradientTransform"));
            g.stops = gradientStops(child);
            if (g.linear) {
                g.x1 = gradientLength(p.get("x1"), 0);
                g.y1 = gradientLength(p.get("y1"), 0);
                g.x2 = gradientLength(p.get("x2"), 1);
                g.y2 = gradientLength(p.get("y2"), 0);
            } else {
                g.cx = gradientLength(p.get("cx"), 0.5);
                g.cy = gradientLength(p.get("cy"), 0.5);
                const PaintValue& r = p.get("r");
                const PaintValue& rx = p.get("rx");
                const PaintValue& ry = p.get("ry");
                g.rx = gradientLength(rx.kind == pv::kUndefined || rx.kind == pv::kNull ? r : rx, 0.5);
                g.ry = gradientLength(ry.kind == pv::kUndefined || ry.kind == pv::kNull ? r : ry, 0.5);
                if (p.get("fx").defined()) g.fx = gradientLength(p.get("fx"), 0.5);
                if (p.get("fy").defined()) g.fy = gradientLength(p.get("fy"), 0.5);
            }
            if (!defs) defs.emplace();
            defs->gradients[name] = std::move(g);
        }
    });
}

// ---------------------------------------------------------------- context

struct Dash {
    enum Kind : uint8_t { kNone, kNumber, kArray } kind = kNone;
    double number = 0;
    std::vector<double> values;
};

struct FillRule {
    bool truthy = false, evenodd = false;
};

// the inherited svg context passed from parent to children
struct Ctx {
    Brush fill, stroke, color;
    bool fillCurrent = false, strokeCurrent = false, currentUsesOpacity = false;
    std::optional<double> strokeWidth;
    int linecap = -1, linejoin = -1;
    Dash dash;
    std::optional<double> dashOffset;
    FillRule fillRule;
    std::optional<double> opacity, paintOpacity, fillOpacity, strokeOpacity;
    bool strokeAntialias = true;
    Defs* defs = nullptr;
    std::optional<double> viewportWidth, viewportHeight;
    std::optional<double> textX, textY, textRotate, textFontSize;
    std::optional<std::string> fontFamily, textAnchor;
    const PaintValue* fontWeight = nullptr;
    std::optional<Mat> rootMatrix, rootUserMatrix;
    std::optional<double> viewportPointWidth, viewportPointHeight;
    std::optional<double> wireframeWidth;
    std::optional<ViewBox> symbolViewBox;

    double vw() const { return viewportWidth.value_or(0); }
    double vh() const { return viewportHeight.value_or(0); }
};

// a definition's own context: definitions and currentColor, none of the
// paint state of the element it serves
Ctx definitionCtx(const Ctx& from) {
    Ctx out;
    out.color = from.color;
    out.defs = from.defs;
    out.viewportWidth = from.viewportWidth;
    out.viewportHeight = from.viewportHeight;
    out.rootMatrix = from.rootMatrix;
    out.rootUserMatrix = from.rootUserMatrix;
    out.wireframeWidth = from.wireframeWidth;
    return out;
}

const char* const kLinecaps[] = {"butt", "round", "square"};
const char* const kLinejoins[] = {"miter", "round", "bevel"};

int namedIndex(const PaintValue& v, const char* const names[3]) {
    if (v.kind != pv::kString) return -1;
    for (int i = 0; i < 3; ++i)
        if (v.text == names[i]) return i;
    return -1;
}

bool isColorValue(const PaintValue& v) { return v.kind == pv::kArray && v.elements.size() == 8; }

// brush type 2 is currentColor; 3 and 4 cite the context element's brush
bool brushIsCurrent(const PaintValue& v, const Ctx* parent) {
    if (v.kind == pv::kString && v.text == "currentColor") return true;
    if (v.kind != pv::kObject) return false;
    const PaintValue& type = v.get("type");
    if (type.kind != pv::kNumber) return false;
    if (type.number == 2) return true;
    if (!parent) return false;
    if (type.number == 3) return parent->fillCurrent;
    if (type.number == 4) return parent->strokeCurrent;
    return false;
}

Dash dashOf(const PaintValue& v) {
    Dash dash;
    if (v.kind == pv::kString) {
        dash.kind = Dash::kArray;
        dash.values = withoutNaN(splitNumbers(v.text));
    } else if (v.kind == pv::kArray) {
        dash.kind = Dash::kArray;
        for (const auto& entry : v.elements) dash.values.push_back(numberOf(entry));
    } else if (v.kind == pv::kNumber) {
        dash.kind = Dash::kNumber;
        dash.number = v.number;
    }
    return dash;
}

Ctx derive(int slot, const Ctx& parent) {
    const PaintValue& p = props(slot);
    const std::string& type = typeOf(slot);
    Ctx ctx = parent;
    if (isColorValue(p.get("__color"))) ctx.color = colorBrush(*colorOf(p.get("__color")));
    const PaintValue& font = p.get("font");
    const bool hasFont = font.kind == pv::kObject;
    const auto fontField = [&](const char* name) -> const PaintValue& {
        return hasFont ? font.get(name) : p.get(name);
    };
    if (const auto size = firstTextLength(fontField("fontSize"), ctx.vh())) ctx.textFontSize = size;
    const PaintValue& family = fontField("fontFamily");
    if (family.kind == pv::kString && !family.text.empty()) ctx.fontFamily = family.text;
    const PaintValue& weight = fontField("fontWeight");
    if (weight.kind != pv::kUndefined && weight.kind != pv::kNull) ctx.fontWeight = &weight;
    const PaintValue& anchor = fontField("textAnchor");
    if (anchor.kind == pv::kString && !anchor.text.empty()) ctx.textAnchor = anchor.text;
    if (type == "svg-text" || type == "svg-tspan") {
        const auto x = firstTextLength(p.get("x"), ctx.vw());
        const auto y = firstTextLength(p.get("y"), ctx.vh());
        const auto dx = firstTextLength(p.get("dx"), ctx.vw());
        const auto dy = firstTextLength(p.get("dy"), ctx.vh());
        const auto rotate = firstTextLength(p.get("rotate"), 0);
        if (x) ctx.textX = x;
        if (y) ctx.textY = y;
        if (dx) ctx.textX = ctx.textX.value_or(0) + *dx;
        if (dy) ctx.textY = ctx.textY.value_or(0) + *dy;
        if (rotate) ctx.textRotate = rotate;
    }
    if (explicitProp(p, "fill")) {
        ctx.fillCurrent = brushIsCurrent(p.get("fill"), &parent);
        ctx.fill = resolveBrush(p.get("fill"), ctx.color, &parent.fill, &parent.stroke);
    }
    if (explicitProp(p, "stroke")) {
        ctx.strokeCurrent = brushIsCurrent(p.get("stroke"), &parent);
        ctx.stroke = resolveBrush(p.get("stroke"), ctx.color, &parent.fill, &parent.stroke);
    }
    if (explicitProp(p, "strokeWidth")) ctx.strokeWidth = parseFloatOf(p.get("strokeWidth"));
    if (explicitProp(p, "strokeLinecap")) {
        const PaintValue& v = p.get("strokeLinecap");
        ctx.linecap = v.kind == pv::kNumber
                              ? (v.number >= 0 && v.number < 3 && v.number == std::floor(v.number)
                                         ? static_cast<int>(v.number)
                                         : 0)
                              : namedIndex(v, kLinecaps);
    }
    if (explicitProp(p, "strokeLinejoin")) {
        const PaintValue& v = p.get("strokeLinejoin");
        ctx.linejoin = v.kind == pv::kNumber
                               ? (v.number >= 0 && v.number < 3 && v.number == std::floor(v.number)
                                          ? static_cast<int>(v.number)
                                          : 0)
                               : namedIndex(v, kLinejoins);
    }
    if (explicitProp(p, "fillRule")) {
        const PaintValue& v = p.get("fillRule");
        ctx.fillRule = {true, v.kind == pv::kNumber && v.number == 0};
    }
    if (explicitProp(p, "fillOpacity")) ctx.fillOpacity = parseFloatOf(p.get("fillOpacity"));
    if (explicitProp(p, "strokeOpacity")) ctx.strokeOpacity = parseFloatOf(p.get("strokeOpacity"));
    const PaintValue& dash =
            explicitProp(p, "strokeDasharray") ? p.get("strokeDasharray") : p.get("__styleDasharray");
    if (dash.defined()) ctx.dash = dashOf(dash);
    const PaintValue& offset = explicitProp(p, "strokeDashoffset") ? p.get("strokeDashoffset")
                                                                     : p.get("__styleDashoffset");
    if (offset.defined()) ctx.dashOffset = parseFloatOf(offset);
    // opacity is applied per element as a layer, never inherited
    if (p.get("opacity").defined()) ctx.opacity = parseFloatOf(p.get("opacity"));
    else ctx.opacity.reset();
    ctx.paintOpacity.reset();
    return ctx;
}

// ---------------------------------------------------------------- the draw

struct Draw {
    SkCanvas* canvas;
    const Frame& frame;
    int drawn = 0;
};

void drawChild(Draw& d, int slot, const Ctx& parent, bool renderDefinition = false);
void drawChildContent(Draw& d, int slot, Ctx& ctx);
std::optional<SkPath> clipGeometry(Draw& d, int slot, Ctx& ctx, bool applyOwnTransform = true);

// ios paints a currentColor brush with getCurrentColor; releases from 15.15.5
// multiply its alpha by fillOpacity or strokeOpacity and earlier ones do not.
// android multiplies both.
double authoredOpacity(const Draw& d, const Ctx& ctx, bool fill) {
    const bool current = fill ? ctx.fillCurrent : ctx.strokeCurrent;
    if (current && !ctx.currentUsesOpacity && !d.frame.android) return 1;
    return (fill ? ctx.fillOpacity : ctx.strokeOpacity).value_or(1);
}

void sourceOver(const Draw& d, SkPaint& paint) {
    peach_svg_source_color(&paint, d.frame.android ? 0 : 1);
}

SkColor4f pick(const Draw& d, const Color& c) {
    const float* v = c.rgba + (d.frame.dark ? 4 : 0);
    return {v[0], v[1], v[2], v[3]};
}

// ---------------------------------------------------------------- paths

struct PathCache {
    std::string data;
    std::optional<SkPath> path;
    Rect bounds;
    std::optional<SkRect> tight;
};

constexpr size_t kParsedPathCacheMax = 1024;
std::list<PathCache> parsedPathLru;
std::unordered_map<std::string_view, std::list<PathCache>::iterator> parsedPathIndex;
std::vector<uint8_t> svgSlotPresent;
constexpr uint8_t kSvgHasShapeRegion = 2;
inline void markSvgSlot(int slot, uint8_t bit) {
    if (slot < 0) return;
    if (static_cast<size_t>(slot) >= svgSlotPresent.size())
        svgSlotPresent.resize(static_cast<size_t>(slot) + 1, 0);
    svgSlotPresent[slot] |= bit;
}

// content-addressed parsed `d`, shared across identical icon paths and tiles
PathCache* nodePath(int slot) {
    const PaintValue& d = props(slot).get("d");
    if (d.kind != pv::kString || d.text.empty()) return nullptr;
    if (const auto found = parsedPathIndex.find(d.text); found != parsedPathIndex.end()) {
        parsedPathLru.splice(parsedPathLru.end(), parsedPathLru, found->second);
        return found->second->path ? &*found->second : nullptr;
    }
    PathCache entry;
    entry.data = d.text;
    entry.path = SkParsePath::FromSVGString(d.text.c_str());
    if (entry.path) {
        const SkRect b = entry.path->getBounds();
        entry.bounds = {b.left(), b.top(), static_cast<double>(b.right()) - b.left(),
                        static_cast<double>(b.bottom()) - b.top()};
    }
    parsedPathLru.push_back(std::move(entry));
    auto it = std::prev(parsedPathLru.end());
    parsedPathIndex.emplace(std::string_view(it->data), it);
    while (parsedPathLru.size() > kParsedPathCacheMax) {
        parsedPathIndex.erase(std::string_view(parsedPathLru.front().data));
        parsedPathLru.pop_front();
    }
    return it->path ? &*it : nullptr;
}

// ---------------------------------------------------------------- wireframe

double deviceScaleOf(const Draw& d) {
    const Mat m = totalOf(d.canvas);
    const double scale = (std::hypot(m[0], m[3]) + std::hypot(m[1], m[4])) / 2;
    return std::max(1e-6, scale * (d.frame.recording ? d.frame.dpr : 1));
}

double wireframeDevicePx(const Draw& d, bool full) {
    return std::max(1.0, std::floor((full ? 1.0 : 0.5) * d.frame.dpr + 0.5));
}

double wireframeLineWidth(const Draw& d) { return wireframeDevicePx(d, true) / deviceScaleOf(d); }

Mat deviceMatrix(const Draw& d) {
    const Mat m = totalOf(d.canvas);
    return d.frame.recording ? multiply(scaled(d.frame.dpr, d.frame.dpr), m) : m;
}

SkColor4f wireframeInk(const Draw& d, int level) {
    const float* ink = d.frame.ink;
    if (level == 0) return {ink[0], ink[1], ink[2], ink[3]};
    const float* paper = d.frame.paper;
    const double t = level == 1 ? 0.48 : 0.18;
    return {static_cast<float>(paper[0] + (ink[0] - paper[0]) * t),
            static_cast<float>(paper[1] + (ink[1] - paper[1]) * t),
            static_cast<float>(paper[2] + (ink[2] - paper[2]) * t), 1};
}

constexpr double kWireframeDecorationMinAlpha = 0.25;

double wireframeBrushAlpha(const Draw& d, const Brush& b) {
    if (!b.truthy() || b.kind == Brush::kNone) return 1;
    if (b.kind == Brush::kUrl && b.url.rfind("url(", 0) == 0) return 1;
    return pick(d, brushColor(b, Color())).fA;
}

// /url\(#([^)]+)\)/
std::string urlHashId(const std::string& text) {
    const size_t start = text.find("url(#");
    if (start == std::string::npos) return "";
    const size_t end = text.find(')', start + 5);
    if (end == std::string::npos || end == start + 5) return "";
    return text.substr(start + 5, end - start - 5);
}

bool wireframeFillOccludes(const Draw& d, const Ctx& ctx) {
    const Brush& fill = ctx.fill;
    if (fill.kind == Brush::kNone) return false;
    const double opacity = ctx.opacity.value_or(1) * authoredOpacity(d, ctx, true);
    if (opacity < 0.95) return false;
    if (fill.kind == Brush::kUrl && fill.url.rfind("url(", 0) == 0) {
        if (!ctx.defs) return true;
        const std::string id = urlHashId(fill.url);
        const auto found = id.empty() ? ctx.defs->gradients.end() : ctx.defs->gradients.find(id);
        if (found == ctx.defs->gradients.end() || found->second.stops.empty()) return true;
        for (const auto& stop : found->second.stops)
            if (pick(d, stop.color).fA * stop.opacity.value_or(1) * opacity < 0.95) return false;
        return true;
    }
    return pick(d, brushColor(fill, black())).fA * opacity >= 0.95;
}

void applyStrokeGeometry(SkPaint& paint, const Ctx& ctx, double unitScale = 1);

bool drawWireframe(Draw& d, const SkPath& path, const Ctx& ctx) {
    if (!ctx.wireframeWidth) return false;
    const bool hasFill = ctx.fill.kind != Brush::kNone;
    const bool hasStroke = ctx.stroke.truthy() && ctx.stroke.kind != Brush::kNone;
    if (!hasFill && !hasStroke) return true;
    const double fillAlpha = ctx.opacity.value_or(1) * authoredOpacity(d, ctx, true) *
                             wireframeBrushAlpha(d, ctx.fill);
    if (!hasStroke && fillAlpha < kWireframeDecorationMinAlpha) return true;
    if (hasFill && wireframeFillOccludes(d, ctx)) {
        SkPaint fillPaint;
        fillPaint.setStyle(SkPaint::kFill_Style);
        const float* paper = d.frame.paper;
        fillPaint.setColor4f({paper[0], paper[1], paper[2], paper[3]}, nullptr);
        fillPaint.setAntiAlias(true);
        d.canvas->drawPath(path, fillPaint);
    }
    const double sourceAlpha = hasStroke ? ctx.opacity.value_or(1) * authoredOpacity(d, ctx, false) *
                                                   wireframeBrushAlpha(d, ctx.stroke)
                                         : fillAlpha;
    const bool half = hasStroke &&
                      (ctx.strokeWidth.value_or(1) * deviceScaleOf(d)) / d.frame.dpr < 0.75;
    const int ink = half && sourceAlpha < 0.75 ? 2 : sourceAlpha < 0.85 ? 1 : 0;
    const double deviceLine = wireframeDevicePx(d, !half);
    SkPaint stroke;
    stroke.setColor4f(wireframeInk(d, ink), nullptr);
    if (hasStroke) applyStrokeGeometry(stroke, ctx, deviceScaleOf(d));
    else stroke.setStrokeJoin(SkPaint::kRound_Join);
    stroke.setStyle(SkPaint::kStroke_Style);
    stroke.setAntiAlias(true);
    const Mat matrix = deviceMatrix(d);
    const auto inverse = invert(matrix);
    if (!inverse) {
        stroke.setStrokeWidth(deviceLine / deviceScaleOf(d));
        d.canvas->drawPath(path, stroke);
    } else {
        const SkPath devicePath = transformedPath(path, matrix);
        stroke.setStrokeWidth(deviceLine);
        d.canvas->save();
        d.canvas->concat(skMatrix(*inverse));
        d.canvas->drawPath(devicePath, stroke);
        d.canvas->restore();
    }
    return true;
}

// ---------------------------------------------------------------- paints

struct Box {
    double x = 0, y = 0, w = 0, h = 0;
};

SkColor4f stopColor(const Draw& d, const Stop& stop) {
    SkColor4f c = pick(d, stop.color);
    if (stop.opacity && *stop.opacity < 1)
        c.fA = static_cast<float>(static_cast<double>(c.fA) * *stop.opacity);
    return c;
}

// a gradient shader from a url(#id) reference; false when it names none
bool gradientShader(const Draw& d, SkPaint& paint, const Brush& ref, const Ctx& ctx,
                    const Box* box) {
    if (!ctx.defs || ref.kind != Brush::kUrl || ref.url.rfind("url(#", 0) != 0) return false;
    const std::string id = ref.url.substr(5, ref.url.size() - 6);
    const auto found = ctx.defs->gradients.find(id);
    if (found == ctx.defs->gradients.end() || found->second.stops.size() < 2) return false;
    const Gradient& g = found->second;
    std::vector<SkColor4f> colors;
    std::vector<float> positions;
    bool translucent = false;
    for (const auto& stop : g.stops) {
        colors.push_back(stopColor(d, stop));
        if (colors.back().fA < 1) translucent = true;
        positions.push_back(static_cast<float>(stop.offset));
    }
    const double bx = box ? box->x : 0, by = box ? box->y : 0;
    const double bw = box ? box->w : 100, bh = box ? box->h : 100;
    const SkGradient grad({{colors.data(), colors.size()}, {positions.data(), positions.size()},
                           SkTileMode::kClamp, nullptr},
                          {SkGradient::Interpolation::InPremul::kYes});
    sk_sp<SkShader> shader;
    if (g.linear) {
        const double vw = ctx.viewportWidth.value_or(bw), vh = ctx.viewportHeight.value_or(bh);
        const SkPoint points[2] = {
                g.userSpace ? SkPoint::Make(resolveLength(g.x1, vw), resolveLength(g.y1, vh))
                            : SkPoint::Make(bx + g.x1.value * bw, by + g.y1.value * bh),
                g.userSpace ? SkPoint::Make(resolveLength(g.x2, vw), resolveLength(g.y2, vh))
                            : SkPoint::Make(bx + g.x2.value * bw, by + g.y2.value * bh)};
        const SkMatrix local = g.matrix ? skMatrix(*g.matrix) : SkMatrix();
        shader = SkShaders::LinearGradient(points, grad, g.matrix ? &local : nullptr);
    } else {
        const double vw = ctx.viewportWidth.value_or(bw), vh = ctx.viewportHeight.value_or(bh);
        const Length fxl = g.fx.value_or(g.cx), fyl = g.fy.value_or(g.cy);
        const double cx = g.userSpace ? resolveLength(g.cx, vw) : bx + g.cx.value * bw;
        const double cy = g.userSpace ? resolveLength(g.cy, vh) : by + g.cy.value * bh;
        const double fx = g.userSpace ? resolveLength(fxl, vw) : bx + fxl.value * bw;
        const double fy = g.userSpace ? resolveLength(fyl, vh) : by + fyl.value * bh;
        const double radiusX = g.userSpace ? resolveLength(g.rx, vw) : g.rx.value * bw;
        const double radiusY = g.userSpace ? resolveLength(g.ry, vh) : g.ry.value * bh;
        const double ratio = radiusX > 0 && radiusY > 0 ? radiusY / radiusX : 1;
        // react-native-svg draws a circular shader in y-normalized coordinates,
        // then scales it from the origin before applying gradientTransform
        std::optional<Mat> local;
        if (ratio != 1) local = g.matrix ? multiply(*g.matrix, scaled(1, ratio)) : scaled(1, ratio);
        else local = g.matrix;
        const SkMatrix lm = local ? skMatrix(*local) : SkMatrix();
        shader = SkShaders::TwoPointConicalGradient({static_cast<float>(fx), static_cast<float>(fy / ratio)},
                                                    0,
                                                    {static_cast<float>(cx), static_cast<float>(cy / ratio)},
                                                    radiusX, grad, local ? &lm : nullptr);
    }
    if (shader) {
        paint.setShader(shader);
        if (translucent) sourceOver(d, paint);
    }
    return true;
}

bool patternShader(Draw& d, SkPaint& paint, const Brush& ref, Ctx& ctx,
                   std::optional<double> opacity, const Box* box);

std::optional<SkPaint> fillPaint(Draw& d, Ctx& ctx, const Box* box) {
    const Brush& fill = ctx.fill;
    if (fill.kind == Brush::kNone) return std::nullopt;
    SkPaint paint;
    paint.setStyle(SkPaint::kFill_Style);
    paint.setAntiAlias(true);
    if (fill.kind == Brush::kUrl && fill.url.rfind("url(#", 0) == 0) {
        if (gradientShader(d, paint, fill, ctx, box)) {
            const double opacity = authoredOpacity(d, ctx, true) * ctx.paintOpacity.value_or(1);
            if (opacity < 1) {
                paint.setAlphaf(static_cast<float>(opacity));
                sourceOver(d, paint);
            }
            return paint;
        }
        if (patternShader(d, paint, fill, ctx, ctx.fillOpacity, box)) return paint;
    }
    const SkColor4f color = pick(d, brushColor(fill, black()));
    const double opacity = authoredOpacity(d, ctx, true) * ctx.paintOpacity.value_or(1);
    paint.setColor4f(color, nullptr);
    if (opacity < 1 || color.fA < 1) {
        paint.setAlphaf(static_cast<float>(color.fA * opacity));
        sourceOver(d, paint);
    }
    return paint;
}

void applyStrokeGeometry(SkPaint& paint, const Ctx& ctx, double unitScale) {
    if (ctx.linecap >= 0)
        paint.setStrokeCap(ctx.linecap == 0   ? SkPaint::kButt_Cap
                           : ctx.linecap == 1 ? SkPaint::kRound_Cap
                                              : SkPaint::kSquare_Cap);
    if (ctx.linejoin >= 0)
        paint.setStrokeJoin(ctx.linejoin == 0   ? SkPaint::kMiter_Join
                            : ctx.linejoin == 1 ? SkPaint::kRound_Join
                                                : SkPaint::kBevel_Join);
    std::vector<float> intervals;
    if (ctx.dash.kind == Dash::kNumber && ctx.dash.number > 0) {
        const float v = static_cast<float>(ctx.dash.number * unitScale);
        intervals = {v, v};
    } else if (ctx.dash.kind == Dash::kArray && !ctx.dash.values.empty()) {
        intervals.reserve(ctx.dash.values.size() * (ctx.dash.values.size() % 2 == 1 ? 2 : 1));
        for (double v : ctx.dash.values) intervals.push_back(static_cast<float>(v * unitScale));
        if (intervals.size() % 2 == 1) {
            const size_t n = intervals.size();
            for (size_t i = 0; i < n; ++i) intervals.push_back(intervals[i]);
        }
    }
    if (intervals.size() >= 2) {
        double sum = 0;
        for (float v : intervals) sum += v;
        if (sum > 0) {
            const double offset =
                ctx.dashOffset && !std::isnan(*ctx.dashOffset) ? *ctx.dashOffset : 0;
            if (auto effect = SkDashPathEffect::Make({intervals.data(), intervals.size()},
                                                     static_cast<float>(offset * unitScale)))
                paint.setPathEffect(effect);
        }
    }
}

std::optional<SkPaint> strokePaint(Draw& d, Ctx& ctx, const Box* box) {
    const Brush& stroke = ctx.stroke;
    if (!stroke.truthy() || stroke.kind == Brush::kNone) return std::nullopt;
    SkPaint paint;
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(static_cast<float>(ctx.strokeWidth.value_or(1)));
    paint.setAntiAlias(ctx.strokeAntialias);
    if (stroke.kind == Brush::kUrl && stroke.url.rfind("url(#", 0) == 0) {
        if (gradientShader(d, paint, stroke, ctx, box)) {
            const double opacity = authoredOpacity(d, ctx, false) * ctx.paintOpacity.value_or(1);
            if (opacity < 1) {
                paint.setAlphaf(static_cast<float>(opacity));
                sourceOver(d, paint);
            }
        } else if (!patternShader(d, paint, stroke, ctx, ctx.strokeOpacity, box)) {
            paint.setColor4f(pick(d, Color()), nullptr);
        }
    } else {
        const SkColor4f color = pick(d, brushColor(stroke, Color()));
        const double opacity = authoredOpacity(d, ctx, false) * ctx.paintOpacity.value_or(1);
        paint.setColor4f(color, nullptr);
        if (opacity < 1 || color.fA < 1) {
            paint.setAlphaf(static_cast<float>(color.fA * opacity));
            sourceOver(d, paint);
        }
    }
    applyStrokeGeometry(paint, ctx);
    return paint;
}

// ---------------------------------------------------------------- shapes

void drawPathShape(Draw& d, int slot, Ctx& ctx) {
    PathCache* cache = nodePath(slot);
    if (!cache) return;
    SkPath& path = *cache->path;
    const PaintValue& own = props(slot).get("fillRule");
    const bool evenodd = ctx.fillRule.truthy ? ctx.fillRule.evenodd
                                             : own.kind == pv::kString && own.text == "evenodd";
    path.setFillType(evenodd ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
    if (drawWireframe(d, path, ctx)) return;
    const Box box{cache->bounds.x, cache->bounds.y, cache->bounds.w, cache->bounds.h};
    if (auto paint = fillPaint(d, ctx, &box)) d.canvas->drawPath(path, *paint);
    if (auto paint = strokePaint(d, ctx, &box)) {
        const PaintValue& effect = props(slot).get("vectorEffect");
        const bool nonScaling = (effect.kind == pv::kString && effect.text == "non-scaling-stroke") ||
                                (effect.kind == pv::kNumber && effect.number == 1);
        // the stroke ignores the transform to the shape: the geometry carries
        // the svg-internal transform, then strokes unscaled in viewport units
        std::optional<Mat> inner, innerInverse;
        if (nonScaling && ctx.rootMatrix) {
            if (const auto rootInverse = invert(*ctx.rootMatrix)) {
                inner = multiply(*rootInverse, totalOf(d.canvas));
                innerInverse = invert(*inner);
            }
        }
        if (inner && innerInverse) {
            const SkPath strokeSpace = transformedPath(path, *inner);
            d.canvas->save();
            d.canvas->concat(skMatrix(*innerInverse));
            d.canvas->drawPath(strokeSpace, *paint);
            d.canvas->restore();
        } else d.canvas->drawPath(path, *paint);
    }
}

void drawCircle(Draw& d, int slot, Ctx& ctx) {
    const PaintValue& p = props(slot);
    const auto num = [](double v) { return std::isnan(v) ? 0.0 : v; };
    const double cx = num(parseFloatOf(p.get("cx"))), cy = num(parseFloatOf(p.get("cy")));
    const double r = num(parseFloatOf(p.get("r")));
    if (r <= 0) return;
    const Box box{cx - r, cy - r, r * 2, r * 2};
    if (ctx.wireframeWidth) {
        SkPathBuilder builder;
        builder.addRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(cx - r, cy - r, cx + r, cy + r), r, r));
        drawWireframe(d, builder.detach(), ctx);
        return;
    }
    if (auto paint = fillPaint(d, ctx, &box)) d.canvas->drawCircle(cx, cy, r, *paint);
    if (auto paint = strokePaint(d, ctx, &box)) {
        if (ctx.dash.kind == Dash::kNumber) {
            const double circumference = 2 * M_PI * r;
            const double dash = std::max(0.001, ctx.dash.number);
            const double offset = ctx.dashOffset && !std::isnan(*ctx.dashOffset) ? *ctx.dashOffset : 0;
            const double start = (-offset / circumference) * 360;
            const double sweep = std::max(0.0, std::min(360.0, (dash / circumference) * 360));
            d.canvas->drawArc(SkRect::MakeLTRB(cx - r, cy - r, cx + r, cy + r), start, sweep, false,
                              *paint);
        } else d.canvas->drawCircle(cx, cy, r, *paint);
    }
}

// cgpath's rounded rectangle, which begins at the right edge's midpoint
SkPath cgRoundedRect(double x, double y, double w, double h, double rx, double ry) {
    const double k = 0.5522847498307936;
    const double right = x + w, bottom = y + h;
    SkPathBuilder b;
    b.moveTo(right, y + h / 2);
    b.lineTo(right, bottom - ry);
    b.cubicTo(right, bottom - ry + ry * k, right - rx + rx * k, bottom, right - rx, bottom);
    b.lineTo(x + rx, bottom);
    b.cubicTo(x + rx - rx * k, bottom, x, bottom - ry + ry * k, x, bottom - ry);
    b.lineTo(x, y + ry);
    b.cubicTo(x, y + ry - ry * k, x + rx - rx * k, y, x + rx, y);
    b.lineTo(right - rx, y);
    b.cubicTo(right - rx + rx * k, y, right, y + ry - ry * k, right, y + ry);
    b.close();
    return b.detach();
}

void drawRect(Draw& d, int slot, Ctx& ctx) {
    const PaintValue& p = props(slot);
    const double vw = ctx.vw(), vh = ctx.vh();
    const double x = svgLength(p.get("x"), vw), y = svgLength(p.get("y"), vh);
    const double w = svgLength(p.get("width"), vw), h = svgLength(p.get("height"), vh);
    if (w <= 0 || h <= 0) return;
    const double cornerX = std::min(svgLength(p.get("rx"), vw), w / 2);
    const double cornerY = std::min(svgLength(p.get("ry"), vh, cornerX), h / 2);
    const Box box{x, y, w, h};
    const bool rounded = cornerX > 0 || cornerY > 0;
    const SkRect rect = SkRect::MakeLTRB(x, y, x + w, y + h);
    if (ctx.wireframeWidth) {
        SkPathBuilder builder;
        if (rounded) builder.addRRect(SkRRect::MakeRectXY(rect, cornerX, cornerY));
        else builder.addRect(xywh(x, y, w, h));
        drawWireframe(d, builder.detach(), ctx);
        return;
    }
    if (auto paint = fillPaint(d, ctx, &box)) {
        if (rounded) d.canvas->drawRRect(SkRRect::MakeRectXY(rect, cornerX, cornerY), *paint);
        else d.canvas->drawRect(xywh(x, y, w, h), *paint);
    }
    if (auto paint = strokePaint(d, ctx, &box)) {
        if (rounded && ctx.dash.kind == Dash::kArray && ctx.dash.values.size() >= 2)
            d.canvas->drawPath(cgRoundedRect(x, y, w, h, cornerX, cornerY), *paint);
        else if (rounded) d.canvas->drawRRect(SkRRect::MakeRectXY(rect, cornerX, cornerY), *paint);
        else d.canvas->drawRect(xywh(x, y, w, h), *paint);
    }
}

void drawLine(Draw& d, int slot, Ctx& ctx) {
    const PaintValue& p = props(slot);
    const auto num = [](double v) { return std::isnan(v) ? 0.0 : v; };
    const double x1 = num(parseFloatOf(p.get("x1"))), y1 = num(parseFloatOf(p.get("y1")));
    const double x2 = num(parseFloatOf(p.get("x2"))), y2 = num(parseFloatOf(p.get("y2")));
    const Box box{std::min(x1, x2), std::min(y1, y2), std::abs(x2 - x1), std::abs(y2 - y1)};
    if (ctx.wireframeWidth) {
        SkPathBuilder builder;
        builder.moveTo(x1, y1);
        builder.lineTo(x2, y2);
        drawWireframe(d, builder.detach(), ctx);
        return;
    }
    if (auto paint = strokePaint(d, ctx, &box)) d.canvas->drawLine(x1, y1, x2, y2, *paint);
}

void drawEllipse(Draw& d, int slot, Ctx& ctx) {
    const PaintValue& p = props(slot);
    const auto num = [](double v) { return std::isnan(v) ? 0.0 : v; };
    const double cx = num(parseFloatOf(p.get("cx"))), cy = num(parseFloatOf(p.get("cy")));
    const double rx = num(parseFloatOf(p.get("rx"))), ry = num(parseFloatOf(p.get("ry")));
    if (rx <= 0 || ry <= 0) return;
    const SkRect oval = SkRect::MakeLTRB(cx - rx, cy - ry, cx + rx, cy + ry);
    const Box box{cx - rx, cy - ry, rx * 2, ry * 2};
    if (ctx.wireframeWidth) {
        SkPathBuilder builder;
        builder.addRRect(SkRRect::MakeRectXY(oval, rx, ry));
        drawWireframe(d, builder.detach(), ctx);
        return;
    }
    if (auto paint = fillPaint(d, ctx, &box)) d.canvas->drawOval(oval, *paint);
    if (auto paint = strokePaint(d, ctx, &box)) d.canvas->drawOval(oval, *paint);
}

std::optional<SkPath> pointsPath(int slot, bool close) {
    const PaintValue& points = props(slot).get("points");
    if (points.kind != pv::kString) return std::nullopt;
    const std::vector<double> n = numberList(points.text);
    if (n.size() < 4) return std::nullopt;
    SkPathBuilder b;
    b.moveTo(n[0], n[1]);
    for (size_t i = 2; i < n.size(); i += 2) b.lineTo(n[i], i + 1 < n.size() ? n[i + 1] : NAN);
    if (close) b.close();
    return b.detach();
}

void drawPoly(Draw& d, int slot, Ctx& ctx, bool close) {
    const auto path = pointsPath(slot, close);
    if (!path) return;
    const SkRect b = path->getBounds();
    const Box box{b.left(), b.top(), b.width(), b.height()};
    if (drawWireframe(d, *path, ctx)) return;
    if (auto paint = fillPaint(d, ctx, &box)) d.canvas->drawPath(*path, *paint);
    if (auto paint = strokePaint(d, ctx, &box)) d.canvas->drawPath(*path, *paint);
}

// ---------------------------------------------------------------- text

// svgTextNodeContent: the content prop, then the text children, then the
// node's own text
std::string textOf(int slot) {
    const PaintValue& content = props(slot).get("content");
    std::string text = content.kind == pv::kString ? content.text : "";
    using namespace peach_scene;
    for (int child = scene_integers[slot * kI32Stride + kFirstChild]; child >= 0;
         child = scene_integers[child * kI32Stride + kNextSibling])
        if (scene_integers[child * kI32Stride + kTextRole] == kTextFragment) text += peach_core_scene::sceneText(child);
    text += peach_core_scene::sceneText(slot);
    return text;
}

// the paragraphs a root's draw shaped, alive until that draw ends
std::vector<std::shared_ptr<skia::textlayout::Paragraph>> heldParagraphs;

// a run laid out on one line: the family resolved for its weight, with that
// family's variation axes and the platform's raster settings
skia::textlayout::Paragraph* paragraphFor(const Frame& frame, const std::string& text,
                                          const Ctx& ctx, const SkColor4f& color) {
    const std::string family =
            ctx.fontFamily && !ctx.fontFamily->empty() ? *ctx.fontFamily : "SF Pro";
    double weight = 400;
    std::optional<double> namedWeight;
    if (ctx.fontWeight && (ctx.fontWeight->kind == pv::kNumber || ctx.fontWeight->kind == pv::kString)) {
        const PaintValue& value = *ctx.fontWeight;
        const double parsed = value.numericValue();
        weight = value.kind == pv::kNumber ? value.number
                 : value.text == "bold"    ? 700
                 : value.text == "normal"  ? 400
                 : std::isfinite(parsed)   ? parsed
                                           : 400;
        namedWeight = weight;
    }
    const double fontSize = ctx.textFontSize.value_or(12);
    auto& registry = peach_text::fontRegistry();
    peach_paragraph_program::ParagraphStyle style;
    style.disableSubpixel = true;
    if (frame.android) style.advanceRoundingScale = static_cast<float>(frame.deviceScale);
    else style.disableHinting = style.deferOverlongWords = true;
    style.textStyle.color = {color.fR, color.fG, color.fB, color.fA};
    style.textStyle.fontSize = static_cast<float>(fontSize);
    style.textStyle.families =
            registry.resolve(family, weight, false, namedWeight, std::nullopt, {}, false, frame.android);
    if (const auto axes = registry.variations(family, fontSize, weight, false, namedWeight, std::nullopt,
                                              std::nullopt, frame.android))
        for (const auto& axis : *axes)
            style.textStyle.variations.push_back({axis.axis, static_cast<float>(axis.value)});
    peach_paragraph_program::Writer writer(style);
    writer.addText(text);
    const auto& bytes = writer.finish();
    auto paragraph = peach_text::buildProgram(sk_ref_sp(frame.fonts), bytes.data(), bytes.size());
    if (!paragraph) return nullptr;
    paragraph->layout(99999);
    heldParagraphs.push_back(paragraph);
    return paragraph.get();
}

void drawText(Draw& d, int slot, Ctx& ctx) {
    const std::string text = textOf(slot);
    if (text.empty()) return;
    const double tx = ctx.textX.value_or(0), ty = ctx.textY.value_or(0);
    const double fontSize = ctx.textFontSize.value_or(12);
    skia::textlayout::Paragraph* paragraph =
            paragraphFor(d.frame, text, ctx, pick(d, brushColor(ctx.fill, black())));
    if (!paragraph) return;
    std::vector<skia::textlayout::LineMetrics> metrics;
    paragraph->getLineMetrics(metrics);
    const double ascent = !metrics.empty()
                                  ? std::abs(metrics[0].fAscent ? metrics[0].fAscent : fontSize * 0.8)
                                  : fontSize * 0.8;
    const double width = paragraph->getLongestLine();
    const std::string anchor = ctx.textAnchor.value_or("");
    const double drawX = anchor == "middle" ? tx - width / 2 : anchor == "end" ? tx - width : tx;
    if (d.frame.suppressText) return;
    if (ctx.textRotate && *ctx.textRotate != 0 && !std::isnan(*ctx.textRotate)) {
        d.canvas->save();
        d.canvas->translate(tx, ty);
        d.canvas->rotate(*ctx.textRotate, 0, 0);
        paragraph->paint(d.canvas, drawX - tx, -ascent);
        d.canvas->restore();
    } else paragraph->paint(d.canvas, drawX, ty - ascent);
}

struct TextPathRun {
    skia::textlayout::Paragraph* paragraph;
    Ctx ctx;
    double advanceOffset, crossOffset, width;
};

void collectTextPathRuns(const Frame& frame, int slot, const Ctx& ctx,
                         std::vector<TextPathRun>& runs) {
    eachChild(slot, [&](int child) {
        const std::string& type = typeOf(child);
        if (type != "svg-tspan" && type != "svg-text") return;
        Ctx childCtx = derive(child, ctx);
        const std::string text = textOf(child);
        if (!text.empty()) {
            skia::textlayout::Paragraph* paragraph =
                    paragraphFor(frame, text, childCtx, {0, 0, 0, 1});
            if (paragraph) {
                const PaintValue& p = props(child);
                runs.push_back({paragraph, childCtx,
                                firstTextLength(p.get("dx"), ctx.vw()).value_or(0),
                                firstTextLength(p.get("dy"), ctx.vh()).value_or(0),
                                paragraph->getLongestLine()});
            }
        }
        collectTextPathRuns(frame, child, childCtx, runs);
    });
}

struct ShapedRun {
    SkFont font;
    std::vector<SkGlyphID> glyphs;
    std::vector<SkPoint> positions;
};

struct ShapedLine {
    std::vector<ShapedRun> runs;
    float baseline = 0;
};

// the paragraph's shaped lines, as canvaskit's getShapedLines reports them
std::vector<ShapedLine> shapedLines(skia::textlayout::Paragraph* paragraph) {
    std::vector<ShapedLine> lines;
    int current = -1;
    paragraph->visit([&](int line, const skia::textlayout::Paragraph::VisitorInfo* info) {
        if (!info) return;
        if (line != current) {
            lines.emplace_back();
            current = line;
        }
        ShapedRun run{info->font, {}, {}};
        const int n = info->count;
        run.glyphs.assign(info->glyphs, info->glyphs + n);
        for (int i = 0; i < n; ++i) run.positions.push_back(info->positions[i] + info->origin);
        run.positions.push_back({info->advanceX, n ? run.positions[n - 1].fY : 0});
        lines.back().runs.push_back(std::move(run));
        lines.back().baseline = info->origin.fY;
    });
    return lines;
}

void drawTextPath(Draw& d, int slot, Ctx& ctx) {
    if (d.frame.suppressText || !ctx.defs) return;
    const PaintValue& hrefValue = props(slot).get("href");
    std::string href = hrefValue.kind == pv::kString ? hrefValue.text : "";
    if (!href.empty() && href.front() == '#') href.erase(0, 1);
    if (href.empty() || ctx.defs->active.count(href)) return;
    const auto found = ctx.defs->templates.find(href);
    if (found == ctx.defs->templates.end()) return;
    ctx.defs->active.insert(href);
    const auto geometry = clipGeometry(d, found->second, ctx, true);
    ctx.defs->active.erase(href);
    if (!geometry) return;
    SkContourMeasureIter iter(*geometry, false, 1);
    std::vector<sk_sp<SkContourMeasure>> contours;
    std::vector<double> starts;
    double length = 0;
    bool closed = false;
    while (auto contour = iter.next()) {
        starts.push_back(length);
        length += contour->length();
        if (contour->isClosed()) closed = true;
        contours.push_back(contour);
    }
    if (!(length > 0)) return;
    std::vector<TextPathRun> runs;
    collectTextPathRuns(d.frame, slot, ctx, runs);
    if (runs.empty()) return;
    double total = 0;
    for (const auto& run : runs) total += run.advanceOffset + run.width;
    const std::string anchor = ctx.textAnchor.value_or("");
    const double anchorOffset = anchor == "middle" ? -total / 2 : anchor == "end" ? -total : 0;
    const double startOffset = svgLength(props(slot).get("startOffset"), length);
    const double startOfRendering = closed ? startOffset + (anchor == "middle" ? -length / 2 : 0) : 0;
    const double endOfRendering = closed ? startOfRendering + length : length;
    const double offset = anchorOffset + startOffset;
    double cursor = 0;
    for (auto& run : runs) {
        cursor += run.advanceOffset;
        auto fill = fillPaint(d, run.ctx, nullptr);
        auto stroke = strokePaint(d, run.ctx, nullptr);
        if (fill || stroke) {
            for (const auto& line : shapedLines(run.paragraph)) {
                for (const auto& glyphRun : line.runs) {
                    const size_t count = glyphRun.glyphs.size();
                    if (!count) continue;
                    std::vector<SkGlyphID> placed;
                    std::vector<SkRSXform> xforms;
                    for (size_t i = 0; i < count; ++i) {
                        const double shapedX = glyphRun.positions[i].fX;
                        const double advance = glyphRun.positions[i + 1].fX - shapedX;
                        const double across = glyphRun.positions[i].fY - line.baseline + run.crossOffset;
                        const double mid = offset + cursor + shapedX + advance / 2;
                        if (mid < startOfRendering || mid > endOfRendering) continue;
                        double distance = mid;
                        if (closed) {
                            distance = std::fmod(distance, length);
                            if (distance < 0) distance += length;
                        }
                        size_t index = contours.size() - 1;
                        while (index > 0 && distance < starts[index]) --index;
                        SkPoint pos{0, 0};
                        SkVector tan{0, 0};
                        (void)contours[index]->getPosTan(
                                static_cast<float>(distance - starts[index]), &pos, &tan);
                        const double cos = tan.fX, sin = tan.fY, half = advance / 2;
                        placed.push_back(glyphRun.glyphs[i]);
                        xforms.push_back(SkRSXform::Make(
                                static_cast<float>(cos), static_cast<float>(sin),
                                static_cast<float>(pos.fX - cos * half - sin * across),
                                static_cast<float>(pos.fY - sin * half + cos * across)));
                    }
                    if (placed.empty()) continue;
                    const SkFont font(glyphRun.font.refTypeface(), glyphRun.font.getSize());
                    if (auto blob = SkTextBlob::MakeFromRSXformGlyphs(
                                {placed.data(), placed.size()}, {xforms.data(), xforms.size()}, font)) {
                        if (fill) d.canvas->drawTextBlob(blob, 0, 0, *fill);
                        if (stroke) d.canvas->drawTextBlob(blob, 0, 0, *stroke);
                    }
                }
            }
        }
        cursor += run.width;
    }
}

// ---------------------------------------------------------------- images

void drawImage(Draw& d, int slot, Ctx& ctx) {
    const PaintValue& p = props(slot);
    const double x = svgLength(p.get("x"), ctx.vw()), y = svgLength(p.get("y"), ctx.vh());
    const double w = svgLength(p.get("width"), ctx.vw()), h = svgLength(p.get("height"), ctx.vh());
    // RNSVGImage lays its source out by preserveAspectRatio's align and
    // meetOrSlice over the image's intrinsic size
    const PaintValue& authoredAlign = p.get("align");
    const std::string align =
            authoredAlign.kind == pv::kString ? authoredAlign.text : std::string("xMidYMid");
    const PaintValue& meetOrSlice = p.get("meetOrSlice");
    const bool sized = meetOrSlice.kind == pv::kNumber;
    const int mode = (sized && meetOrSlice.number == 2) || align == "none" ? peach_image::kStretch
                     : sized && meetOrSlice.number == 1                     ? peach_image::kCover
                                                                            : peach_image::kContain;
    const auto ends = [&](const char* suffix) {
        const size_t n = std::strlen(suffix);
        return align.size() >= n && align.compare(align.size() - n, n, suffix) == 0;
    };
    const double horizontal = align.rfind("xMin", 0) == 0 ? 0 : align.rfind("xMax", 0) == 0 ? 1 : 0.5;
    const double vertical = ends("YMin") ? 0 : ends("YMax") ? 1 : 0.5;
#ifndef PEACH_GUEST
    if (!peach_svg::bindGuestImage(slot)) return;
#endif
    const bool recording = d.frame.recording && !d.canvas->getSurface();
    auto* surface = d.frame.wireframe ? peach_wireframe::state().surface : d.frame.surface;
    const int result = peach_image_paint::drawEmbedded(
        slot, d.canvas, surface, x, y, w, h, mode, horizontal, vertical, recording, d.frame.dpr);
#ifndef PEACH_GUEST
    peach_svg::guestImageDrawn(slot, result);
#endif
    if (result > peach_image_paint::kSampleNone) ++sampledImages;
}

// ---------------------------------------------------------------- patterns

// a few sibling targets per parent surface (or shared GPU context), reused by size
class SiblingPool {
  public:
    explicit SiblingPool(size_t capacity) : capacity_(capacity) {}
    SkSurface* acquire(SkSurface* parent, int w, int h) {
        if (!parent || w < 1 || h < 1) return nullptr;
        ++tick_;
        for (auto& e : entries_)
            if (!e.inUse && e.parent == parent && e.w == w && e.h == h) {
                e.inUse = true;
                e.last = tick_;
                return e.surface.get();
            }
        const SkImageInfo info = SkImageInfo::Make(w, h, parent->imageInfo().colorType(),
                                                   kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
        sk_sp<SkSurface> surface = parent->makeSurface(info);
        if (!surface) return nullptr;
        entries_.push_back({parent, nullptr, info.colorType(), surface, w, h, true, tick_});
        return entries_.back().surface.get();
    }
    // bucketed reuse for scratch targets whose callers clip/snapshot to the exact [0,w)x[0,h) subrect.
    SkSurface* acquireAtLeast(SkSurface* parent, int w, int h) {
        if (!parent || w < 1 || h < 1) return nullptr;
        ++tick_;
        const void* ctx = peach_symbol::imageContext(parent);
        const SkColorType colorType = parent->imageInfo().colorType();
        const int bw = bucketSize(w);
        const int bh = bucketSize(h);
        Entry* best = nullptr;
        int64_t bestArea = 0;
        for (auto& e : entries_) {
            if (e.inUse || e.colorType != colorType) continue;
            if (ctx ? (e.context != ctx) : (e.parent != parent)) continue;
            if (e.w < w || e.h < h || e.w > bw * 2 || e.h > bh * 2) continue;
            const int64_t area = static_cast<int64_t>(e.w) * e.h;
            if (!best || area < bestArea) {
                best = &e;
                bestArea = area;
            }
        }
        if (best) {
            best->inUse = true;
            best->last = tick_;
            return best->surface.get();
        }
        const SkImageInfo info = SkImageInfo::Make(bw, bh, colorType,
                                                   kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
        sk_sp<SkSurface> surface = parent->makeSurface(info);
        if (!surface) return nullptr;
        // shared targets outlive their first parent, whose address can be reused by a raster surface.
        entries_.push_back({ctx ? nullptr : parent, ctx, colorType, surface, bw, bh, true, tick_});
        return entries_.back().surface.get();
    }
    void release(SkSurface* surface) {
        for (auto& e : entries_)
            if (e.surface.get() == surface) e.inUse = false;
        while (entries_.size() > capacity_) {
            auto oldest = entries_.end();
            for (auto it = entries_.begin(); it != entries_.end(); ++it)
                if (!it->inUse && (oldest == entries_.end() || it->last < oldest->last)) oldest = it;
            if (oldest == entries_.end()) break;
            entries_.erase(oldest);
        }
    }
    void dispose(SkSurface* parent) {
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                      [&](const Entry& e) { return !e.context && e.parent == parent; }),
                       entries_.end());
    }
    void disposeContext(const void* context) {
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                      [&](const Entry& e) { return e.context == context; }),
                       entries_.end());
    }

  private:
    static int bucketSize(int n) {
        int b = 64;
        while (b < n && b < 4096) b <<= 1;
        return std::max(b, n);
    }
    struct Entry {
        SkSurface* parent;
        const void* context;
        SkColorType colorType;
        sk_sp<SkSurface> surface;
        int w, h;
        bool inUse;
        uint64_t last;
    };
    size_t capacity_;
    uint64_t tick_ = 0;
    std::vector<Entry> entries_;
};

SiblingPool patternTiles(3);
SiblingPool symbolTargets(8);

constexpr double kMaxPatternTilePixels = 1024;

// whether the recording in progress rasterized a pattern tile at its device scale
bool recordedPattern = false;

// react-native-svg paints a <Pattern> through CGPatternCreate with the root
// viewBox transform, so tiles anchor in svg user space. one tile rasterizes
// into a sibling surface and repeats through an image shader.
bool patternShader(Draw& d, SkPaint& paint, const Brush& ref, Ctx& ctx,
                   std::optional<double> opacity, const Box* box) {
    if (!ctx.defs || ref.kind != Brush::kUrl) return false;
    PaintValue refValue;
    refValue.kind = pv::kString;
    refValue.text = ref.url;
    const std::string id = referenceId(refValue);
    if (id.empty() || ctx.defs->active.count(id)) return false;
    const auto found = ctx.defs->templates.find(id);
    if (found == ctx.defs->templates.end() || !isType(found->second, "svg-pattern")) return false;
    const int pattern = found->second;
    const PaintValue& p = props(pattern);
    if (!ctx.rootUserMatrix) return false;
    const Mat& rootUser = *ctx.rootUserMatrix;
    const PaintValue& units = p.get("patternUnits");
    const bool objectBox = !(units.kind == pv::kNumber && units.number == 1);
    const Rect rect = objectBox && box ? Rect{box->x, box->y, box->w, box->h}
                                       : Rect{0, 0, ctx.vw(), ctx.vh()};
    if (!(rect.w > 0) || !(rect.h > 0)) return false;
    const double tileX = objectBox ? boxLength(p.get("x"), rect.w, 0) : svgLength(p.get("x"), rect.w);
    const double tileY = objectBox ? boxLength(p.get("y"), rect.h, 0) : svgLength(p.get("y"), rect.h);
    const double tileW = objectBox ? boxLength(p.get("width"), rect.w, 1)
                                   : svgLength(p.get("width"), rect.w, rect.w);
    const double tileH = objectBox ? boxLength(p.get("height"), rect.h, 1)
                                   : svgLength(p.get("height"), rect.h, rect.h);
    if (!(tileW > 0) || !(tileH > 0)) return false;
    const auto jsRound = [](double v) { return std::floor(v + 0.5); };
    const double scale = d.frame.recording ? d.frame.dpr : 1;
    const int pixelW = static_cast<int>(std::min(
            kMaxPatternTilePixels, std::max(1.0, jsRound(tileW * scale * std::hypot(rootUser[0], rootUser[3])))));
    const int pixelH = static_cast<int>(std::min(
            kMaxPatternTilePixels, std::max(1.0, jsRound(tileH * scale * std::hypot(rootUser[1], rootUser[4])))));
    const auto currentInverse = invert(totalOf(d.canvas));
    if (!currentInverse) return false;
    SkSurface* tile = patternTiles.acquire(d.frame.surface, pixelW, pixelH);
    if (!tile) return false;
    SkCanvas* tileCanvas = tile->getCanvas();
    tileCanvas->clear(SK_ColorTRANSPARENT);
    tileCanvas->save();
    tileCanvas->scale(pixelW / tileW, pixelH / tileH);
    tileCanvas->translate(-tileX, -tileY);
    const Mat tileMatrix = totalOf(tileCanvas);
    const PaintValue& vbw = p.get("vbWidth");
    const PaintValue& vbh = p.get("vbHeight");
    if (vbw.kind == pv::kNumber && vbw.number > 0 && vbh.kind == pv::kNumber && vbh.number > 0) {
        const ViewBox viewBox = rootViewBox(p, tileW, tileH);
        tileCanvas->translate(tileX + viewBox.translateX, tileY + viewBox.translateY);
        tileCanvas->scale(viewBox.scaleX, viewBox.scaleY);
    }
    const PaintValue& contentUnits = p.get("patternContentUnits");
    if (contentUnits.kind == pv::kNumber && contentUnits.number == 0)
        tileCanvas->scale(rect.w, rect.h);
    Ctx tileCtx = definitionCtx(ctx);
    tileCtx.rootMatrix = tileMatrix;
    tileCtx.rootUserMatrix = totalOf(tileCanvas);
    ctx.defs->active.insert(id);
    Draw tileDraw{tileCanvas, d.frame, 0};
    drawChild(tileDraw, pattern, tileCtx, true);
    d.drawn += tileDraw.drawn;
    ctx.defs->active.erase(id);
    tileCanvas->restore();
    sk_sp<SkImage> snapshot = tile->makeImageSnapshot();
    patternTiles.release(tile);
    if (!snapshot) return false;
    recordedPattern = recordedPattern || d.frame.recording;
    const SkMatrix local = skMatrix(multiply(multiply(multiply(*currentInverse, rootUser),
                                                      translated(tileX, tileY)),
                                             scaled(tileW / pixelW, tileH / pixelH)));
    sk_sp<SkShader> shader = snapshot->makeShader(SkTileMode::kRepeat, SkTileMode::kRepeat,
                                                  SkSamplingOptions(SkFilterMode::kLinear,
                                                                    SkMipmapMode::kNone),
                                                  &local);
    if (!shader) return false;
    paint.setShader(shader);
    if (opacity && *opacity < 1) paint.setAlphaf(static_cast<float>(*opacity));
    sourceOver(d, paint);
    return true;
}

// ---------------------------------------------------------------- filters

struct FilterSpace {
    bool android;
    double pixelScale;
    Mat toViewport;
    double unitsPerPointX, unitsPerPointY;
    double viewportPointWidth, viewportPointHeight;
};

FilterSpace filterSpace(const Draw& d, const Ctx& ctx) {
    const Mat total = totalOf(d.canvas);
    const auto rootInverse = ctx.rootMatrix ? invert(*ctx.rootMatrix) : std::nullopt;
    const Mat toViewport = rootInverse ? multiply(*rootInverse, total) : total;
    return {d.frame.android,
            d.frame.deviceScale,
            toViewport,
            1 / std::max(1e-6, std::hypot(toViewport[0], toViewport[3])),
            1 / std::max(1e-6, std::hypot(toViewport[1], toViewport[4])),
            ctx.viewportPointWidth.value_or(0),
            ctx.viewportPointHeight.value_or(0)};
}

Rect scaleRect(const Rect& r, double s) { return {r.x * s, r.y * s, r.w * s, r.h * s}; }

bool isFilterPrimitive(const std::string& type) { return type.rfind("svg-fe", 0) == 0; }

// FilterRegion.java getCropRect, in svg canvas pixels truncated to whole pixels
Rect androidCropRect(const PaintValue& p, bool objectBox, const Rect& bounds, const FilterSpace& space) {
    double x, y, w, h;
    if (objectBox) {
        x = bounds.x + boxLength(p.get("x"), bounds.w, 0);
        y = bounds.y + boxLength(p.get("y"), bounds.h, 0);
        w = boxLength(p.get("width"), bounds.w, 0);
        h = boxLength(p.get("height"), bounds.h, 0);
    } else {
        const double canvasW = std::trunc(space.viewportPointWidth * space.pixelScale);
        const double canvasH = std::trunc(space.viewportPointHeight * space.pixelScale);
        const auto length = [&](const PaintValue& v, double relative, double fallback) {
            if (v.kind == pv::kUndefined || v.kind == pv::kNull ||
                (v.kind == pv::kString && v.text.empty()))
                return fallback;
            if (v.kind == pv::kString && endsWithPercent(v.text)) return svgLength(v, relative, fallback);
            const double parsed = svgLength(v, 0, NAN);
            return std::isnan(parsed) ? fallback : parsed * space.pixelScale;
        };
        x = length(p.get("x"), canvasW, bounds.x);
        y = length(p.get("y"), canvasH, bounds.y);
        w = length(p.get("width"), canvasW, bounds.w);
        h = length(p.get("height"), canvasH, bounds.h);
    }
    const double left = std::trunc(x), top = std::trunc(y);
    return {left, top, std::trunc(x + w) - left, std::trunc(y + h) - top};
}

// RNSVGFilterRegion.mm getCropRect
Rect regionRect(const PaintValue& p, bool objectBox, const Rect& bounds, const Ctx& ctx) {
    if (objectBox)
        return {bounds.x + boxLength(p.get("x"), bounds.w, 0), bounds.y + boxLength(p.get("y"), bounds.h, 0),
                boxLength(p.get("width"), bounds.w, 0), boxLength(p.get("height"), bounds.h, 0)};
    const double w = ctx.vw(), h = ctx.vh();
    return {p.get("x").defined() ? svgLength(p.get("x"), w, bounds.x) : bounds.x,
            p.get("y").defined() ? svgLength(p.get("y"), h, bounds.y) : bounds.y,
            p.get("width").defined() ? svgLength(p.get("width"), w, bounds.w) : bounds.w,
            p.get("height").defined() ? svgLength(p.get("height"), h, bounds.h) : bounds.h};
}

std::optional<std::array<float, 20>> colorMatrix(const PaintValue& type, const PaintValue& values,
                                                 bool android) {
    std::vector<double> v;
    if (values.kind == pv::kArray)
        for (const auto& e : values.elements) v.push_back(numberOf(e));
    const std::string t = type.kind == pv::kUndefined || type.kind == pv::kNull
                                  ? "matrix"
                                  : (type.kind == pv::kString ? type.text : "");
    std::array<float, 20> out{};
    const auto fill = [&](std::initializer_list<double> list) {
        int i = 0;
        for (double x : list) out[i++] = static_cast<float>(x);
        return out;
    };
    if (t == "matrix") {
        if (android ? v.size() < 20 : v.size() != 20) return std::nullopt;
        for (int i = 0; i < 20; ++i) out[i] = static_cast<float>(v[i]);
        return out;
    }
    if (t == "saturate") {
        if (v.size() != 1) return std::nullopt;
        const double s = v[0];
        const double r = android ? 0.213 : 0.2125, g = android ? 0.715 : 0.7154,
                     b = android ? 0.072 : 0.0721;
        return fill({r + (1 - r) * s, g - g * s, b - b * s, 0, 0, r - r * s, g + (1 - g) * s, b - b * s,
                     0, 0, r - r * s, g - g * s, b + (1 - b) * s, 0, 0, 0, 0, 0, 1, 0});
    }
    if (t == "hueRotate") {
        if (v.size() != 1) return std::nullopt;
        const double c = std::cos((v[0] * M_PI) / 180), s = std::sin((v[0] * M_PI) / 180);
        return fill({0.213 + c * 0.787 - s * 0.213, 0.715 - c * 0.715 - s * 0.715,
                     0.072 - c * 0.072 + s * 0.928, 0, 0, 0.213 - c * 0.213 + s * 0.143,
                     0.715 + c * 0.285 + s * 0.14, 0.072 - c * 0.072 - s * 0.283, 0, 0,
                     0.213 - c * 0.213 - s * 0.787, 0.715 - c * 0.715 + s * 0.715,
                     0.072 + c * 0.928 + s * 0.072, 0, 0, 0, 0, 0, 1, 0});
    }
    if (t == "luminanceToAlpha") {
        if (!android && !v.empty()) return std::nullopt;
        return fill({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.2125, 0.7154, 0.0721, 0, 0});
    }
    return std::nullopt;
}

constexpr float kSourceAlphaMatrix[20] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                          0, 0, 0, 0, 0, 0, 0, 0, 1, 0};

sk_sp<SkImageFilter> emptyFilterImage() {
    return SkImageFilters::Shader(SkShaders::Color(SkColors::kTransparent, SkColorSpace::MakeSRGB()));
}

// a subregion other than the filter region masks the result with a decal rectangle
sk_sp<SkImageFilter> cropResult(sk_sp<SkImageFilter> result, const Rect& crop, const Rect& region) {
    if (crop.x <= region.x && crop.y <= region.y && crop.x + crop.w >= region.x + region.w &&
        crop.y + crop.h >= region.y + region.h)
        return result;
    if (crop.w <= 0 || crop.h <= 0) return emptyFilterImage();
    const SkColor4f white[2] = {SkColors::kWhite, SkColors::kWhite};
    const SkGradient grad({{white, 2}, {}, SkTileMode::kDecal, nullptr},
                          {SkGradient::Interpolation::InPremul::kNo});
    const SkPoint acrossPoints[2] = {{static_cast<float>(crop.x), 0},
                                     {static_cast<float>(crop.x + crop.w), 0}};
    const SkPoint downPoints[2] = {{0, static_cast<float>(crop.y)},
                                   {0, static_cast<float>(crop.y + crop.h)}};
    sk_sp<SkShader> rect = SkShaders::Blend(SkBlendMode::kDstIn,
                                            SkShaders::LinearGradient(acrossPoints, grad, nullptr),
                                            SkShaders::LinearGradient(downPoints, grad, nullptr));
    return SkImageFilters::Blend(SkBlendMode::kDstIn, std::move(result),
                                 SkImageFilters::Shader(std::move(rect)));
}

struct FilterImage {
    sk_sp<SkImageFilter> filter;
};

struct FilterDraw {
    sk_sp<SkImageFilter> filter;
    bool empty = true;
    Rect region;
};

const std::array<std::pair<const char*, SkBlendMode>, 5> kBlendModes{{
        {"normal", SkBlendMode::kSrcOver},
        {"multiply", SkBlendMode::kMultiply},
        {"screen", SkBlendMode::kScreen},
        {"darken", SkBlendMode::kDarken},
        {"lighten", SkBlendMode::kLighten},
}};
const std::array<std::pair<const char*, SkBlendMode>, 5> kCompositeModes{{
        {"over", SkBlendMode::kSrcOver},
        {"in", SkBlendMode::kSrcIn},
        {"out", SkBlendMode::kSrcOut},
        {"atop", SkBlendMode::kSrcATop},
        {"xor", SkBlendMode::kXor},
}};

std::string stringOf(const PaintValue& v, const char* fallback) {
    if (v.kind == pv::kUndefined || v.kind == pv::kNull) return fallback;
    if (v.kind == pv::kString) return v.text;
    if (v.kind == pv::kNumber) {
        char buffer[32];
        std::snprintf(buffer, sizeof buffer, "%g", v.number);
        return buffer;
    }
    return "";
}

// react-native-svg runs a filter as a chain of primitives over named results.
// iOS (RNSVGFilter.mm) runs core image in linear light with point-scaled
// blurs; Android (FilterView.java) draws each primitive into an sRGB bitmap of
// the svg canvas with pixel-sized blurs and regions truncated to whole pixels.
FilterDraw buildFilter(const Draw& d, int filter, const FilterSpace& space, const Ctx& ctx, const Rect& bbox,
                       const std::function<sk_sp<SkImageFilter>(const Rect&)>* source) {
    const bool android = space.android;
    const double pixelScale = space.pixelScale;
    const PaintValue& fp = props(filter);
    const bool objectBoxFilter = !(fp.get("filterUnits").kind == pv::kString &&
                                   fp.get("filterUnits").text == "userSpaceOnUse");
    const bool objectBoxPrimitives = fp.get("primitiveUnits").kind == pv::kString &&
                                     fp.get("primitiveUnits").text == "objectBoundingBox";
    const Rect pixelBounds = android ? scaleRect(mapRect(space.toViewport, bbox), pixelScale) : bbox;
    const auto regionIn = [&](const PaintValue& p, bool objectBox, const Rect& bounds) {
        return android ? androidCropRect(p, objectBox, bounds, space) : regionRect(p, objectBox, bounds, ctx);
    };
    const auto toLocal = [&](const Rect& r) {
        if (!android) return r;
        const auto inverse = invert(space.toViewport);
        return inverse ? mapRect(*inverse, scaleRect(r, 1 / pixelScale)) : Rect{};
    };
    const Rect filterRegion = regionIn(fp, objectBoxFilter, pixelBounds);
    const Rect region = toLocal(filterRegion);
    const auto enter = [&](sk_sp<SkImageFilter> made) {
        return FilterImage{android ? made
                                   : SkImageFilters::ColorFilter(SkColorFilters::SRGBToLinearGamma(),
                                                                 std::move(made))};
    };
    const auto alphaOf = [&](const FilterImage& made) {
        return FilterImage{SkImageFilters::ColorFilter(SkColorFilters::Matrix(kSourceAlphaMatrix),
                                                       made.filter)};
    };
    const FilterImage sourceGraphic = enter(source ? (*source)(region) : nullptr);
    std::unordered_map<std::string, std::optional<FilterImage>> results{
            {"SourceGraphic", sourceGraphic}, {"SourceAlpha", alphaOf(sourceGraphic)}};
    if (source) {
        const FilterImage background = enter(nullptr);
        results["BackgroundImage"] = background;
        results["BackgroundAlpha"] = alphaOf(background);
    }
    const auto input = [&](const PaintValue& name, const std::optional<FilterImage>& previous) {
        if (name.kind == pv::kString && !name.text.empty()) {
            const auto found = results.find(name.text);
            if (found != results.end()) return found->second;
        }
        return previous;
    };
    std::optional<FilterImage> result = sourceGraphic;
    eachChild(filter, [&](int primitive) {
        const std::string& type = typeOf(primitive);
        if (!isFilterPrimitive(type)) return;
        const PaintValue& p = props(primitive);
        const std::optional<FilterImage> previous = result;
        std::optional<FilterImage> output;
        if (type == "svg-fecolormatrix") {
            const auto src = input(p.get("in1"), previous);
            if (src) {
                if (const auto m = colorMatrix(p.get("type"), p.get("values"), android))
                    output = FilterImage{SkImageFilters::ColorFilter(SkColorFilters::Matrix(m->data()),
                                                                     src->filter)};
                else if (android) output = src;
            }
        } else if (type == "svg-fegaussianblur") {
            const auto src = input(p.get("in1"), previous);
            if (src) {
                const auto orZero = [](double v) { return std::isnan(v) ? 0.0 : v; };
                const double sx = orZero(numberOf(p.get("stdDeviationX")));
                const double sy = orZero(numberOf(p.get("stdDeviationY")));
                if (android) {
                    // one RenderScript radius of twice the larger deviation, capped at 25
                    const double radius = std::min(std::max(sx, sy) * 2, 25.0);
                    if (radius <= 0) output = src;
                    else {
                        const double sigma = (0.4 * radius + 0.6) / pixelScale;
                        output = FilterImage{SkImageFilters::Blur(sigma * space.unitsPerPointX,
                                                                  sigma * space.unitsPerPointY,
                                                                  SkTileMode::kDecal, src->filter)};
                    }
                } else
                    output = FilterImage{SkImageFilters::Blur(sx * space.unitsPerPointX,
                                                              sy * space.unitsPerPointY,
                                                              SkTileMode::kDecal, src->filter)};
            }
        } else if (type == "svg-feoffset") {
            const auto src = input(p.get("in1"), previous);
            if (src) {
                const double width = ctx.vw();
                const double dx = svgLength(p.get("dx"), width);
                const double dy = svgLength(p.get("dy"), android ? ctx.vh() : width);
                double x = dx, y = dy;
                if (android) {
                    // FeOffsetView.java maps dx and dy as a rect through the canvas matrix
                    const Rect frame = scaleRect(mapRect(space.toViewport, {0, 0, dx, dy}), pixelScale);
                    const double px = frame.x < 0 ? frame.x : frame.w;
                    const double py = frame.y < 0 ? frame.y : frame.h;
                    const auto inverse = invert(space.toViewport);
                    if (!inverse) x = y = 0;
                    else {
                        double ax = 0, ay = 0, bx = px / pixelScale, by = py / pixelScale;
                        mapPoint(*inverse, ax, ay);
                        mapPoint(*inverse, bx, by);
                        x = bx - ax;
                        y = by - ay;
                    }
                }
                output = FilterImage{SkImageFilters::Offset(x, y, src->filter)};
            }
        } else if (type == "svg-feflood") {
            const Brush current = ctx.color.kind == Brush::kUnset ? colorBrush(black()) : ctx.color;
            SkColor4f color = pick(d, brushColor(resolveBrush(p.get("floodColor"), current, nullptr, nullptr),
                                                 Color()));
            const PaintValue& floodOpacity = p.get("floodOpacity");
            if (floodOpacity.kind != pv::kUndefined)
                color.fA = static_cast<float>(color.fA * numberOf(floodOpacity));
            sk_sp<SkImageFilter> flood =
                    SkImageFilters::Shader(SkShaders::Color(color, SkColorSpace::MakeSRGB()));
            output = FilterImage{android ? flood
                                         : SkImageFilters::ColorFilter(SkColorFilters::SRGBToLinearGamma(),
                                                                       flood)};
        } else if (type == "svg-feblend" || type == "svg-fecomposite") {
            const bool blend = type == "svg-feblend";
            const std::string name = blend ? stringOf(p.get("mode"), "normal") : stringOf(p.get("operator1"), "over");
            std::optional<SkBlendMode> mode;
            for (const auto& [key, value] : blend ? kBlendModes : kCompositeModes)
                if (name == key) mode = value;
            const auto top = input(p.get("in1"), previous);
            const auto bottom = input(p.get("in2"), previous);
            if (!blend && p.get("operator1").kind == pv::kString && p.get("operator1").text == "arithmetic") {
                const auto k = [&](const char* field) {
                    const double v = numberOf(p.get(field));
                    return static_cast<float>(std::isnan(v) ? 0 : v);
                };
                if (top && bottom)
                    output = FilterImage{peach_svg_effects::arithmetic(k("k1"), k("k2"), k("k3"), k("k4"),
                                                                       android, top->filter, bottom->filter)};
            } else if (mode && top && bottom)
                output = FilterImage{SkImageFilters::Blend(*mode, bottom->filter, top->filter)};
        } else if (type == "svg-femerge") {
            const PaintValue& nodes = p.get("nodes");
            if (nodes.kind == pv::kArray)
                for (const auto& name : nodes.elements) {
                    std::optional<FilterImage> layer;
                    if (name.kind == pv::kString && name.text.empty()) layer = previous;
                    else {
                        const auto found = results.find(stringOf(name, ""));
                        if (found != results.end()) layer = found->second;
                    }
                    if (!layer) continue;
                    output = output ? FilterImage{SkImageFilters::Blend(SkBlendMode::kSrcOver,
                                                                        output->filter, layer->filter)}
                                    : layer;
                }
        }
        if (output) {
            const Rect subregion =
                    regionIn(p, objectBoxPrimitives, objectBoxPrimitives ? pixelBounds : filterRegion);
            result = FilterImage{cropResult(output->filter, toLocal(subregion), region)};
        } else result.reset();
        if (result && p.get("result").kind == pv::kString && !p.get("result").text.empty())
            results[p.get("result").text] = result;
    });
    FilterDraw out;
    out.region = region;
    if (!result) return out;
    out.empty = false;
    out.filter = android ? (result->filter ? result->filter : SkImageFilters::Offset(0, 0, nullptr))
                         : SkImageFilters::ColorFilter(SkColorFilters::LinearToSRGBGamma(),
                                                       result->filter);
    return out;
}

// ---------------------------------------------------------------- layers

int saveLayer(SkCanvas* canvas, const SkPaint* paint = nullptr,
              const SkImageFilter* backdrop = nullptr) {
    return canvas->saveLayer(
            SkCanvas::SaveLayerRec(nullptr, paint, backdrop, SkTileMode::kClamp, nullptr, 0));
}

// ---------------------------------------------------------------- transforms

bool wordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// an authored transform string: translate, rotate and scale, as the host renderer reads it
void applyTransform(SkCanvas* canvas, const PaintValue& value) {
    if (value.kind != pv::kString || value.text.empty()) return;
    const std::string& t = value.text;
    size_t i = 0;
    while (i < t.size()) {
        if (!wordChar(t[i])) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < t.size() && wordChar(t[j])) ++j;
        const size_t close = j < t.size() && t[j] == '(' ? t.find(')', j + 1) : std::string::npos;
        if (close == std::string::npos || close == j + 1) {
            i = j;
            continue;
        }
        const std::string fn = t.substr(i, j - i);
        const std::vector<double> args = splitNumbers(t.substr(j + 1, close - j - 1));
        const auto arg = [&](size_t index) { return index < args.size() ? args[index] : NAN; };
        const auto orElse = [](double v, double fallback) { return v == 0 || std::isnan(v) ? fallback : v; };
        if (fn == "translate") canvas->translate(orElse(arg(0), 0), orElse(arg(1), 0));
        else if (fn == "rotate") {
            if (args.size() >= 3) {
                canvas->translate(args[1], args[2]);
                canvas->rotate(args[0], 0, 0);
                canvas->translate(-args[1], -args[2]);
            } else canvas->rotate(arg(0), 0, 0);
        } else if (fn == "scale")
            canvas->scale(orElse(arg(0), 1), args.size() > 1 ? args[1] : args.empty() ? 1 : args[0]);
        i = close + 1;
    }
}

// ---------------------------------------------------------------- clip geometry

struct SymbolUse {
    double width, height;
    std::optional<ViewBox> transform;
};

SymbolUse symbolUse(int use, int symbol, const Ctx& ctx) {
    const PaintValue& p = props(use);
    const PaintValue& tp = props(symbol);
    SymbolUse out;
    out.width = p.get("width").defined() ? svgLength(p.get("width"), ctx.vw()) : ctx.vw();
    out.height = p.get("height").defined() ? svgLength(p.get("height"), ctx.vh()) : ctx.vh();
    const bool hasViewBox = tp.get("viewBox").defined() || tp.get("minX").defined();
    if (hasViewBox && out.width > 0 && out.height > 0)
        out.transform = rootViewBox(tp, out.width, out.height);
    return out;
}

void applySymbolViewport(Ctx& ctx, const SymbolUse& use) {
    if (use.transform && use.transform->viewBoxWidth > 0 && use.transform->viewBoxHeight > 0) {
        ctx.viewportWidth = use.transform->viewBoxWidth;
        ctx.viewportHeight = use.transform->viewBoxHeight;
    } else if (use.width > 0 && use.height > 0) {
        ctx.viewportWidth = use.width;
        ctx.viewportHeight = use.height;
    }
}

std::optional<SkPath> clipGeometry(Draw& d, int slot, Ctx& ctx, bool applyOwnTransform) {
    const PaintValue& p = props(slot);
    const std::string& type = typeOf(slot);
    const double vw = ctx.vw(), vh = ctx.vh();
    std::optional<SkPath> path;
    if (type == "svg-path") {
        if (PathCache* cache = nodePath(slot)) path = *cache->path;
    } else if (type == "svg-circle") {
        const double cx = svgLength(p.get("cx"), vw), cy = svgLength(p.get("cy"), vh);
        const double r = svgLength(p.get("r"), std::min(vw, vh));
        if (r > 0) {
            SkPathBuilder b;
            b.addCircle(cx, cy, r);
            path = b.detach();
        }
    } else if (type == "svg-ellipse") {
        const double cx = svgLength(p.get("cx"), vw), cy = svgLength(p.get("cy"), vh);
        const double rx = svgLength(p.get("rx"), vw), ry = svgLength(p.get("ry"), vh);
        if (rx > 0 && ry > 0) {
            SkPathBuilder b;
            b.addOval(SkRect::MakeLTRB(cx - rx, cy - ry, cx + rx, cy + ry), SkPathDirection::kCW, 1);
            path = b.detach();
        }
    } else if (type == "svg-rect" || type == "svg-image") {
        const double x = svgLength(p.get("x"), vw), y = svgLength(p.get("y"), vh);
        const double w = svgLength(p.get("width"), vw), h = svgLength(p.get("height"), vh);
        if (w > 0 && h > 0) {
            SkPathBuilder b;
            const double cornerX = type == "svg-rect" ? svgLength(p.get("rx"), vw) : 0;
            const double cornerY = type == "svg-rect" ? svgLength(p.get("ry"), vh, cornerX) : 0;
            if (cornerX > 0 || cornerY > 0)
                b.addRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(x, y, x + w, y + h), cornerX, cornerY));
            else b.addRect(xywh(x, y, w, h));
            path = b.detach();
        }
    } else if (type == "svg-line") {
        SkPathBuilder b;
        b.moveTo(svgLength(p.get("x1"), vw), svgLength(p.get("y1"), vh));
        b.lineTo(svgLength(p.get("x2"), vw), svgLength(p.get("y2"), vh));
        path = b.detach();
    } else if (type == "svg-polygon" || type == "svg-polyline") {
        path = pointsPath(slot, type == "svg-polygon");
    } else if (type == "svg-use") {
        if (!ctx.defs) return std::nullopt;
        const std::string id = referenceId(p.get("href"));
        const auto found = id.empty() ? ctx.defs->templates.end() : ctx.defs->templates.find(id);
        if (found != ctx.defs->templates.end() && !ctx.defs->active.count(id)) {
            const int symbol = found->second;
            ctx.defs->active.insert(id);
            if (isType(symbol, "svg-symbol")) {
                const SymbolUse use = symbolUse(slot, symbol, ctx);
                Ctx symbolCtx = derive(symbol, ctx);
                applySymbolViewport(symbolCtx, use);
                SkPathBuilder b;
                eachChild(symbol, [&](int child) {
                    if (auto childPath = clipGeometry(d, child, symbolCtx, true)) b.addPath(*childPath);
                });
                SkPath symbolPath = b.detach();
                path = use.transform ? transformedPath(symbolPath, {use.transform->scaleX, 0,
                                                                    use.transform->translateX, 0,
                                                                    use.transform->scaleY,
                                                                    use.transform->translateY, 0, 0, 1})
                                     : symbolPath;
            } else path = clipGeometry(d, symbol, ctx, true);
            ctx.defs->active.erase(id);
        }
    } else if (type == "svg-clippath" || type == "svg-g" || type == "svg-symbol") {
        SkPathBuilder b;
        eachChild(slot, [&](int child) {
            if (auto childPath = clipGeometry(d, child, ctx, true)) b.addPath(*childPath);
        });
        path = b.detach();
    }
    if (!path) return std::nullopt;
    if (applyOwnTransform && type == "svg-use") {
        const double x = svgLength(p.get("x"), vw), y = svgLength(p.get("y"), vh);
        if (x != 0 || y != 0) path = transformedPath(*path, translated(x, y));
    }
    if (applyOwnTransform)
        if (const auto matrix = columnMatrix(p.get("matrix"))) path = transformedPath(*path, *matrix);
    return path;
}

// the element's own geometry bounds in its user space (RNSVG pathBounds)
std::optional<Rect> targetBounds(Draw& d, int slot, Ctx& ctx) {
    const auto geometry = clipGeometry(d, slot, ctx, false);
    if (!geometry) return std::nullopt;
    const SkRect b = geometry->getBounds();
    if (!(b.right() > b.left() && b.bottom() > b.top())) return std::nullopt;
    return Rect{b.left(), b.top(), static_cast<double>(b.right()) - b.left(),
                static_cast<double>(b.bottom()) - b.top()};
}

// ---------------------------------------------------------------- filters, drawn

bool readsBackground(int filter) {
    const auto background = [](const PaintValue& v) {
        return v.kind == pv::kString && (v.text == "BackgroundImage" || v.text == "BackgroundAlpha");
    };
    bool reads = false;
    eachChild(filter, [&](int primitive) {
        const PaintValue& p = props(primitive);
        if (background(p.get("in1")) || background(p.get("in2"))) reads = true;
        const PaintValue& nodes = p.get("nodes");
        if (nodes.kind == pv::kArray)
            for (const auto& name : nodes.elements)
                if (background(name)) reads = true;
    });
    return reads;
}

bool definesBackgroundFilter(const Defs& defs) {
    for (const auto& [name, slot] : defs.templates)
        if (isType(slot, "svg-filter") && readsBackground(slot)) return true;
    return false;
}

// ---------------------------------------------------------------- markers

constexpr int kMarkerStart = 0, kMarkerMid = 1, kMarkerEnd = 2;

struct MarkerPosition {
    int type;
    double x, y, angle;
};

// RNSVGMarkerPosition, a port of WebKit's SVGMarkerData: tangents point
// backward along the path, which is why RNSVGMarker adds 180 degrees
std::vector<MarkerPosition> markerPositions(const SkPath& path) {
    std::vector<MarkerPosition> positions;
    double originX = 0, originY = 0, startX = 0, startY = 0;
    double inX = 0, inY = 0, outX = 0, outY = 0;
    int element = 0;
    const auto angleOf = [&](int type) {
        const double inAngle = std::atan2(inY, inX) * 180 / M_PI;
        const double outAngle = std::atan2(outY, outX) * 180 / M_PI;
        if (type == kMarkerStart) return outAngle;
        if (type == kMarkerEnd) return inAngle;
        const double continuous = std::abs(inAngle - outAngle) > 180 ? inAngle + 360 : inAngle;
        return (continuous + outAngle) / 2;
    };
    for (auto [verb, pts, w] : SkPathPriv::Iterate(path)) {
        double px = originX, py = originY;
        double sx = 0, sy = 0, ex = 0, ey = 0;
        bool move = false, close = false;
        switch (verb) {
            case SkPathVerb::kMove:
            case SkPathVerb::kLine: {
                const SkPoint end = verb == SkPathVerb::kMove ? pts[0] : pts[1];
                px = end.fX;
                py = end.fY;
                sx = ex = originX - px;
                sy = ey = originY - py;
                move = verb == SkPathVerb::kMove;
                break;
            }
            case SkPathVerb::kQuad:
            case SkPathVerb::kConic: {
                const double cx = pts[1].fX, cy = pts[1].fY;
                px = pts[2].fX;
                py = pts[2].fY;
                sx = originX - cx;
                sy = originY - cy;
                ex = cx - px;
                ey = cy - py;
                if (sx == 0 && sy == 0) {
                    sx = ex;
                    sy = ey;
                } else if (ex == 0 && ey == 0) {
                    ex = sx;
                    ey = sy;
                }
                break;
            }
            case SkPathVerb::kCubic: {
                const double fx = pts[1].fX, fy = pts[1].fY, gx = pts[2].fX, gy = pts[2].fY;
                px = pts[3].fX;
                py = pts[3].fY;
                sx = originX - fx;
                sy = originY - fy;
                ex = gx - px;
                ey = gy - py;
                if (sx == 0 && sy == 0) {
                    sx = fx - gx;
                    sy = fy - gy;
                    if (sx == 0 && sy == 0) {
                        sx = ex;
                        sy = ey;
                    }
                } else if (ex == 0 && ey == 0) {
                    ex = fx - gx;
                    ey = fy - gy;
                    if (ex == 0 && ey == 0) {
                        ex = sx;
                        ey = sy;
                    }
                }
                break;
            }
            case SkPathVerb::kClose:
                px = startX;
                py = startY;
                sx = ex = originX - px;
                sy = ey = originY - py;
                close = true;
                break;
        }
        outX = sx;
        outY = sy;
        if (element > 0) {
            const int type = element == 1 ? kMarkerStart : kMarkerMid;
            positions.push_back({type, originX, originY, angleOf(type)});
        }
        inX = ex;
        inY = ey;
        originX = px;
        originY = py;
        if (move) {
            startX = px;
            startY = py;
        } else if (close) {
            startX = startY = 0;
        }
        ++element;
    }
    positions.push_back({kMarkerEnd, originX, originY, angleOf(kMarkerEnd)});
    return positions;
}

// markers render after the element restores its own transform, opacity,
// clip and mask, at positions along its local path
void drawMarkers(Draw& d, int slot, Ctx& ctx) {
    if (!ctx.defs) return;
    const PaintValue& p = props(slot);
    const auto definition = [&](const char* field) -> std::pair<std::string, int> {
        const std::string id = referenceId(p.get(field));
        if (id.empty() || ctx.defs->active.count(id)) return {"", -1};
        const auto found = ctx.defs->templates.find(id);
        if (found == ctx.defs->templates.end() || !isType(found->second, "svg-marker")) return {"", -1};
        return {id, found->second};
    };
    const std::pair<std::string, int> markers[3] = {definition("markerStart"), definition("markerMid"),
                                                    definition("markerEnd")};
    if (markers[0].second < 0 && markers[1].second < 0 && markers[2].second < 0) return;
    const auto path = clipGeometry(d, slot, ctx, false);
    if (!path) return;
    const double strokeWidth = ctx.strokeWidth.value_or(1);
    const double vw = ctx.vw(), vh = ctx.vh();
    for (const auto& position : markerPositions(*path)) {
        const auto& [id, marker] = markers[position.type];
        if (marker < 0) continue;
        const PaintValue& mp = props(marker);
        d.canvas->save();
        d.canvas->translate(position.x, position.y);
        const PaintValue& orient = mp.get("orient");
        const std::string orientText = orient.kind == pv::kUndefined ? "0" : stringOf(orient, "");
        double angle = position.angle;
        if (orientText != "auto") {
            PaintValue text;
            text.kind = pv::kString;
            text.text = orientText;
            const double parsed = text.floatValue();
            angle = std::isnan(parsed) ? 0 : parsed;
        }
        d.canvas->rotate(180 + angle, 0, 0);
        if (mp.get("markerUnits").kind == pv::kString && mp.get("markerUnits").text == "strokeWidth")
            d.canvas->scale(strokeWidth, strokeWidth);
        const double markerWidth = svgLength(mp.get("markerWidth"), vw, 3);
        const double markerHeight = svgLength(mp.get("markerHeight"), vh, 3);
        if (mp.get("align").kind == pv::kString && markerWidth > 0 && markerHeight > 0) {
            const ViewBox viewBox = rootViewBox(mp, markerWidth, markerHeight);
            d.canvas->scale(viewBox.scaleX, viewBox.scaleY);
        }
        d.canvas->translate(-svgLength(mp.get("refX"), vw), -svgLength(mp.get("refY"), vh));
        Ctx markerCtx = definitionCtx(ctx);
        markerCtx.viewportWidth = vw;
        markerCtx.viewportHeight = vh;
        ctx.defs->active.insert(id);
        drawChild(d, marker, markerCtx, true);
        ctx.defs->active.erase(id);
        d.canvas->restore();
    }
}

// ---------------------------------------------------------------- elements

bool skipsDraw(const std::string& type, bool renderDefinition) {
    return type == "svg-defs" || type == "svg-clippath" || (type == "svg-mask" && !renderDefinition) ||
           type == "svg-lineargradient" || type == "svg-radialgradient" || type == "svg-stop" ||
           (type == "svg-symbol" && !renderDefinition) || (type == "svg-pattern" && !renderDefinition) ||
           (type == "svg-marker" && !renderDefinition) || type == "svg-foreignobject" ||
           type == "svg-filter" || isFilterPrimitive(type);
}

bool singlePaintShape(const std::string& type) {
    return type == "svg-path" || type == "svg-circle" || type == "svg-rect" || type == "svg-line" ||
           type == "svg-ellipse" || type == "svg-polygon" || type == "svg-polyline";
}

// a layer at alpha a over one solid draw equals that draw at alpha a
bool drawsOneSolidPaint(const Ctx& ctx, bool fills) {
    const bool fill = fills && ctx.fill.kind != Brush::kNone;
    const bool stroke = ctx.stroke.truthy() && ctx.stroke.kind != Brush::kNone;
    if (fill == stroke) return !fill;
    const Brush& brush = fill ? ctx.fill : ctx.stroke;
    return !(brush.kind == Brush::kUrl && brush.url.rfind("url(", 0) == 0);
}

struct FilterLayer {
    FilterDraw draw;
    sk_sp<SkImageFilter> backdrop;
};

// a background-reading filter takes the element recorded on its own as a
// picture shader, and starts its layer from what the svg drew so far
FilterLayer filterLayer(Draw& d, int slot, int filter, Ctx& ctx) {
    const FilterSpace space = filterSpace(d, ctx);
    const Rect bbox = targetBounds(d, slot, ctx).value_or(Rect{});
    if (!readsBackground(filter)) return {buildFilter(d, filter, space, ctx, bbox, nullptr), nullptr};
    const Mat total = totalOf(d.canvas);
    const Mat inverse = invert(total).value_or(kIdentity);
    SkPictureRecorder recorder;
    SkCanvas* recording = recorder.beginRecording(SkRect::MakeLTRB(-1e6, -1e6, 1e6, 1e6));
    recording->concat(skMatrix(total));
    SkCanvas* canvas = d.canvas;
    d.canvas = recording;
    drawChildContent(d, slot, ctx);
    d.canvas = canvas;
    sk_sp<SkPicture> picture = recorder.finishRecordingAsPicture();
    const std::function<sk_sp<SkImageFilter>(const Rect&)> source = [&](const Rect& region) {
        const Rect tile = mapRect(total, region);
        const SkMatrix local = skMatrix(multiply(inverse, translated(tile.x, tile.y)));
        const SkRect tileRect = xywh(tile.x, tile.y, tile.w, tile.h);
        return SkImageFilters::Shader(picture->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                                          SkFilterMode::kLinear, &local, &tileRect));
    };
    return {buildFilter(d, filter, space, ctx, bbox, &source), SkImageFilters::Offset(0, 0, nullptr)};
}

void drawChild(Draw& d, int slot, const Ctx& parent, bool renderDefinition) {
    const std::string& type = typeOf(slot);
    if (skipsDraw(type, renderDefinition)) return;
    ++d.drawn;
    SkCanvas* canvas = d.canvas;
    const PaintValue& p = props(slot);
    Ctx ctx = derive(slot, parent);

    std::string maskId;
    int mask = -1;
    if (ctx.defs) {
        maskId = referenceId(p.get("mask"));
        if (!maskId.empty() && !ctx.defs->active.count(maskId)) {
            const auto found = ctx.defs->templates.find(maskId);
            if (found != ctx.defs->templates.end() && isType(found->second, "svg-mask")) mask = found->second;
        }
    }
    if (mask >= 0) {
        ctx.defs->active.insert(maskId);
        saveLayer(canvas);
    }

    const std::optional<double> opacity =
            p.get("opacity").defined() ? std::optional<double>(parseFloatOf(p.get("opacity"))) : std::nullopt;
    bool opacityLayer = false;
    if (opacity && *opacity < 1 && mask < 0 && !p.get("filter").truthy() && !ctx.wireframeWidth &&
        singlePaintShape(type) && drawsOneSolidPaint(ctx, type != "svg-line")) {
        ctx.paintOpacity = opacity;
    } else if (opacity && *opacity < 1) {
        SkPaint layer;
        layer.setAlphaf(static_cast<float>(*opacity));
        sourceOver(d, layer);
        saveLayer(canvas, &layer);
        opacityLayer = true;
    }

    const double useX = type == "svg-use" ? svgLength(p.get("x"), ctx.vw()) : 0;
    const double useY = type == "svg-use" ? svgLength(p.get("y"), ctx.vh()) : 0;
    const bool localTransform =
            p.get("matrix").truthy() || p.get("transform").truthy() || useX != 0 || useY != 0;
    if (localTransform) {
        canvas->save();
        if (const auto matrix = columnMatrix(p.get("matrix"))) canvas->concat(skMatrix(*matrix));
        else applyTransform(canvas, p.get("transform"));
        if (useX != 0 || useY != 0) canvas->translate(useX, useY);
    }

    if (ctx.wireframeWidth) ctx.wireframeWidth = wireframeLineWidth(d);

    int filterSlot = -1;
    if (ctx.defs) {
        const std::string filterId = referenceId(p.get("filter"));
        if (!filterId.empty()) {
            const auto filterFound = ctx.defs->templates.find(filterId);
            if (filterFound != ctx.defs->templates.end() && isType(filterFound->second, "svg-filter"))
                filterSlot = filterFound->second;
        }
    }
    const bool filtered = filterSlot >= 0;
    bool recordedSource = false;
    if (filtered) {
        const FilterLayer layer = filterLayer(d, slot, filterSlot, ctx);
        recordedSource = layer.backdrop != nullptr;
        SkPaint filterPaint;
        if (layer.draw.filter) filterPaint.setImageFilter(layer.draw.filter);
        else filterPaint.setAlphaf(0);
        canvas->save();
        const Rect& region = layer.draw.region;
        canvas->clipRect(xywh(region.x, region.y, region.w, region.h), SkClipOp::kIntersect, true);
        saveLayer(canvas, &filterPaint, layer.backdrop.get());
    }
    if (!recordedSource) drawChildContent(d, slot, ctx);
    if (filtered) {
        canvas->restore();
        canvas->restore();
    }

    if (mask >= 0) {
        const PaintValue& mp = props(mask);
        const auto unitsZero = [&](const char* field) {
            return mp.get(field).kind == pv::kNumber && mp.get(field).number == 0;
        };
        const bool objectBox = unitsZero("maskUnits");
        const bool contentBox = unitsZero("maskContentUnits");
        const Rect target = (objectBox || contentBox ? targetBounds(d, slot, ctx) : std::nullopt)
                                    .value_or(Rect{0, 0, ctx.vw(), ctx.vh()});
        SkPaint maskPaint;
        maskPaint.setBlendMode(SkBlendMode::kDstIn);
        if (!(mp.get("maskType").kind == pv::kNumber && mp.get("maskType").number == 1))
            maskPaint.setColorFilter(SkLumaColorFilter::Make());
        saveLayer(canvas, &maskPaint);
        canvas->save();
        const double maskX = objectBox ? target.x + boxLength(mp.get("x"), target.w, 0) : svgLength(mp.get("x"), ctx.vw());
        const double maskY = objectBox ? target.y + boxLength(mp.get("y"), target.h, 0) : svgLength(mp.get("y"), ctx.vh());
        const double maskW = objectBox ? boxLength(mp.get("width"), target.w, 1)
                                       : svgLength(mp.get("width"), ctx.vw(), ctx.vw());
        const double maskH = objectBox ? boxLength(mp.get("height"), target.h, 1)
                                       : svgLength(mp.get("height"), ctx.vh(), ctx.vh());
        canvas->clipRect(xywh(maskX, maskY, maskW, maskH), SkClipOp::kIntersect, true);
        Ctx maskCtx = parent;
        if (contentBox) {
            canvas->translate(target.x, target.y);
            canvas->scale(target.w, target.h);
            maskCtx.viewportWidth = 1;
            maskCtx.viewportHeight = 1;
        }
        drawChild(d, mask, maskCtx, true);
        canvas->restore();
        canvas->restore();
    }

    if (localTransform) canvas->restore();
    if (opacityLayer) canvas->restore();
    ctx.paintOpacity.reset();
    if (mask >= 0) {
        canvas->restore();
        ctx.defs->active.erase(maskId);
    }

    if (ctx.defs &&
        (type == "svg-path" || type == "svg-line" || type == "svg-polyline" || type == "svg-polygon") &&
        (p.get("markerStart").defined() || p.get("markerMid").defined() || p.get("markerEnd").defined()))
        drawMarkers(d, slot, ctx);
}

void drawChildContent(Draw& d, int slot, Ctx& ctx) {
    SkCanvas* canvas = d.canvas;
    const PaintValue& p = props(slot);
    const std::string& type = typeOf(slot);
    bool clipped = false;
    if (ctx.defs) {
        const std::string clipId = referenceId(p.get("clipPath"));
        if (!clipId.empty() && !ctx.defs->active.count(clipId)) {
            auto& clipPaths = ctx.defs->clipPaths;
            if (!clipPaths.count(clipId)) {
                const auto found = ctx.defs->templates.find(clipId);
                ctx.defs->active.insert(clipId);
                clipPaths[clipId] = found != ctx.defs->templates.end() && isType(found->second, "svg-clippath")
                                            ? clipGeometry(d, found->second, ctx, true)
                                            : std::nullopt;
                ctx.defs->active.erase(clipId);
            }
            if (auto& clip = clipPaths[clipId]) {
                const PaintValue& rule = p.get("clipRule");
                clip->setFillType(rule.kind == pv::kNumber && rule.number == 1 ? SkPathFillType::kWinding
                                                                               : SkPathFillType::kEvenOdd);
                canvas->save();
                canvas->clipPath(*clip, SkClipOp::kIntersect, true);
                clipped = true;
            }
        }
    }

    if (type == "svg-path") drawPathShape(d, slot, ctx);
    else if (type == "svg-circle") drawCircle(d, slot, ctx);
    else if (type == "svg-rect") drawRect(d, slot, ctx);
    else if (type == "svg-line") drawLine(d, slot, ctx);
    else if (type == "svg-ellipse") drawEllipse(d, slot, ctx);
    else if (type == "svg-polygon") drawPoly(d, slot, ctx, true);
    else if (type == "svg-polyline") drawPoly(d, slot, ctx, false);
    else if (type == "svg-text" || type == "svg-tspan") drawText(d, slot, ctx);
    else if (type == "svg-textpath") drawTextPath(d, slot, ctx);
    else if (type == "svg-image") drawImage(d, slot, ctx);
    else if (type == "svg-use" && ctx.defs) {
        std::string href = p.get("href").kind == pv::kString ? p.get("href").text : "";
        if (!href.empty() && href.front() == '#') href.erase(0, 1);
        const auto found = href.empty() ? ctx.defs->templates.end() : ctx.defs->templates.find(href);
        if (found != ctx.defs->templates.end() && !ctx.defs->active.count(href)) {
            const int symbol = found->second;
            ctx.defs->active.insert(href);
            if (isType(symbol, "svg-symbol")) {
                const SymbolUse use = symbolUse(slot, symbol, ctx);
                Ctx symbolCtx = ctx;
                applySymbolViewport(symbolCtx, use);
                if (use.transform) symbolCtx.symbolViewBox = use.transform;
                drawChild(d, symbol, symbolCtx, true);
            } else drawChild(d, symbol, ctx);
            ctx.defs->active.erase(href);
        }
    }

    const bool symbolViewBox = type == "svg-symbol" && ctx.symbolViewBox;
    if (symbolViewBox) {
        canvas->save();
        canvas->translate(ctx.symbolViewBox->translateX, ctx.symbolViewBox->translateY);
        canvas->scale(ctx.symbolViewBox->scaleX, ctx.symbolViewBox->scaleY);
    }
    if (type != "svg-textpath") {
        Ctx childCtx = ctx;
        if (symbolViewBox) childCtx.symbolViewBox.reset();
        eachChild(slot, [&](int child) { drawChild(d, child, childCtx); });
    }
    if (symbolViewBox) canvas->restore();
    if (clipped) canvas->restore();
}

// ---------------------------------------------------------------- symbol images

struct SymbolDrawing {
    const PaintValue* drawing;
    bool rendition, mirrored;
};

bool rightToLeft(int slot) { return (pv::nodeFacts(slot).flags & pv::kNodeRtl) != 0; }

SymbolDrawing symbolDrawing(int slot) {
    const PaintValue& image = props(slot).get("sfSymbolImage");
    const PaintValue& rtl = image.get("rightToLeft");
    const bool reversed = rightToLeft(slot);
    const bool rendition = reversed && rtl.truthy();
    const PaintValue& drawing = rendition ? rtl : image;
    return {&drawing, rendition, reversed && drawing.get("flippable").truthy()};
}

std::optional<SymbolRect> symbolRectOf(int slot, double scale) {
    const PaintValue& p = props(slot);
    const PaintValue& drawing = *symbolDrawing(slot).drawing;
    const PaintValue& pointValue = p.get("sfSymbolPointSize");
    const double pointSize = pointValue.kind == pv::kNumber ? pointValue.number : NAN;
    const auto& box = p.get("sfSymbolImageBox").elements;
    const auto& canvasSize = drawing.get("referenceCanvasSize").elements;
    const auto& bearings = drawing.get("insets").elements;
    if (box.size() != 4 || !std::isfinite(pointSize) || pointSize <= 0 || canvasSize.size() != 2 ||
        bearings.size() != 4)
        return std::nullopt;
    peach_symbol_metrics::Drawing metrics{};
    metrics.referencePointSize = drawing.get("referencePointSize").number;
    metrics.basePointSize = drawing.get("basePointSize").number;
    metrics.canvasWidth = canvasSize[0].number;
    metrics.canvasHeight = canvasSize[1].number;
    for (int i = 0; i < 4; i++) metrics.insets[i] = bearings[i].number;
    double imageBox[4];
    for (int i = 0; i < 4; i++) imageBox[i] = box[i].number;
    SymbolRect r;
    r.referenceHeight = metrics.canvasHeight;
    if (p.get("sfSymbolContentFit").kind == pv::kBoolean && p.get("sfSymbolContentFit").truthy())
        r.fit = p.get("sfSymbolImageBitmapFit").kind == pv::kBoolean && p.get("sfSymbolImageBitmapFit").truthy()
            ? peach_symbol_metrics::Fit::bitmap : peach_symbol_metrics::Fit::content;
    static_cast<peach_symbol_metrics::Rect&>(r) =
        peach_symbol_metrics::imageRect(metrics, pointSize, scale, imageBox, r.fit);
    return r;
}

struct SymbolImageKey {
    const void* context;
    SkColorType colorType;
    std::vector<std::string> paths;
    std::vector<double> key;
    bool operator==(const SymbolImageKey&) const = default;
};

struct SymbolImageKeyPtrHash {
    size_t operator()(const SymbolImageKey* k) const {
        uint64_t h = 14695981039346656037ull;
        const auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        mix(reinterpret_cast<uintptr_t>(k->context));
        mix(static_cast<uint64_t>(k->colorType));
        for (double v : k->key) {
            const double canonical = v == 0.0 ? 0.0 : v;
            uint64_t bits = 0;
            std::memcpy(&bits, &canonical, sizeof bits);
            mix(bits);
        }
        for (const std::string& p : k->paths) {
            mix(p.size());
            mix(std::hash<std::string_view>{}(p));
        }
        return static_cast<size_t>(h ^ (h >> 33));
    }
};

struct SymbolImageKeyPtrEq {
    bool operator()(const SymbolImageKey* a, const SymbolImageKey* b) const { return *a == *b; }
};

struct SymbolImage {
    SymbolImageKey id;
    sk_sp<SkImage> image;
    double bytes;
};

std::list<SymbolImage> symbolImageLru;
std::unordered_map<const SymbolImageKey*, std::list<SymbolImage>::iterator,
                   SymbolImageKeyPtrHash, SymbolImageKeyPtrEq> symbolImageIndex;
std::unordered_map<const void*, std::unordered_set<SkSurface*>> symbolContextSurfaces;
double symbolImageBytes = 0;
constexpr double kSymbolImageMaxBytes = 8 * 1024 * 1024;
constexpr size_t kSymbolImageMaxCount = 256;

void dropSymbolImage(std::list<SymbolImage>::iterator it) {
    symbolImageBytes -= it->bytes;
    symbolImageIndex.erase(&it->id);
    symbolImageLru.erase(it);
}

void drawSymbolImage(Draw& d, int slot, const ViewBox& root) {
    const PaintValue& p = props(slot);
    const SymbolDrawing sd = symbolDrawing(slot);
    const PaintValue& drawing = *sd.drawing;
    const double scale = d.frame.deviceScale;
    const auto rect = symbolRectOf(slot, scale);
    if (!rect) return;
    std::vector<const PathCache*> paths;
    eachChild(slot, [&](int child) {
        if (!isType(child, "svg-path")) return;
        const PaintValue& flag = props(child).get("sfSymbolRightToLeft");
        if ((flag.kind == pv::kBoolean && flag.truthy()) != sd.rendition) return;
        paths.push_back(nodePath(child));
    });
    const auto& layers = drawing.get("layers").elements;
    if (paths.size() != layers.size() ||
        std::any_of(paths.begin(), paths.end(), [](const PathCache* c) { return !c; }))
        return;
    const auto& origin = p.get("sfSymbolImageOrigin").elements;
    const double transform[4] = {root.translateX, root.translateY, root.scaleX, root.scaleY};
    double originValues[2], drawn[2];
    if (origin.size() == 2) {
        originValues[0] = origin[0].number;
        originValues[1] = origin[1].number;
    }
    peach_symbol_metrics::drawOrigin(*rect, rect->fit, transform,
        origin.size() == 2 ? originValues : nullptr, scale, drawn);
    const double left = drawn[0], top = drawn[1];
    const double width = rect->packed.width, height = rect->packed.height, units = rect->units;
    SkCanvas* canvas = d.canvas;
    if (d.frame.wireframe) {
        canvas->save();
        canvas->translate(left, top);
        canvas->scale(units, units);
        canvas->translate(rect->packed.insets[0], height - rect->packed.insets[1] - rect->packed.glyphScale * rect->referenceHeight);
        canvas->scale(rect->packed.glyphScale * rect->stretchX, rect->packed.glyphScale);
        Ctx wire;
        wire.fill = p.get("fill").kind == pv::kObject ? colorBrush(Color()) : rawBrush(p.get("fill"), Brush());
        wire.wireframeWidth = wireframeLineWidth(d);
        for (const PathCache* path : paths) drawWireframe(d, *path->path, wire);
        canvas->restore();
        return;
    }
    std::vector<double> key;
    key.reserve(7 + layers.size() * 2);
    key.insert(key.end(), {width, height, rect->packed.glyphScale, rect->stretchX, rect->referenceHeight,
                           rect->packed.insets[0], rect->packed.insets[1]});
    for (const auto& layer : layers) {
        key.push_back(layer.get("opacity").number);
        key.push_back(layer.get("eraser").truthy() ? 1 : 0);
    }
    std::vector<std::string> pathData;
    pathData.reserve(paths.size());
    for (const PathCache* path : paths) pathData.push_back(path->data);
    const void* symbolContext = d.frame.surface ? peach_symbol::imageContext(d.frame.surface) : nullptr;
    if (symbolContext) symbolContextSurfaces[symbolContext].insert(d.frame.surface);
    const SkColorType symbolColorType =
        d.frame.surface ? d.frame.surface->imageInfo().colorType() : kUnknown_SkColorType;
    SymbolImageKey lookup{symbolContext, symbolColorType, std::move(pathData), std::move(key)};
    sk_sp<SkImage> image;
    if (const auto cached = symbolImageIndex.find(&lookup); cached != symbolImageIndex.end()) {
        symbolImageLru.splice(symbolImageLru.end(), symbolImageLru, cached->second);
        image = cached->second->image;
    } else {
        const int w = static_cast<int>(width), h = static_cast<int>(height);
        SkSurface* targets[4] = {symbolTargets.acquireAtLeast(d.frame.surface, w * 4, h * 4),
                                 symbolTargets.acquireAtLeast(d.frame.surface, w * 4, h * 4),
                                 symbolTargets.acquireAtLeast(d.frame.surface, w, h),
                                 symbolTargets.acquireAtLeast(d.frame.surface, w, h)};
        if (std::all_of(std::begin(targets), std::end(targets), [](SkSurface* s) { return s; })) {
            peach_symbol::input.assign(paths.size() * 3, 0);
            for (size_t i = 0; i < paths.size(); ++i) {
                peach_symbol::input[i * 3] = peach::pointerLane(&*paths[i]->path);
                peach_symbol::input[i * 3 + 1] = layers[i].get("opacity").number;
                peach_symbol::input[i * 3 + 2] = layers[i].get("eraser").truthy() ? 1 : 0;
            }
            image = peach_symbol::draw(targets[0], targets[1], targets[2], targets[3],
                                       static_cast<int>(paths.size()), w, h,
                                       {float(rect->packed.glyphScale * rect->stretchX), float(rect->packed.glyphScale)},
                                       rect->referenceHeight, static_cast<int>(rect->packed.insets[0]),
                                       static_cast<int>(rect->packed.insets[1]));
        }
        for (SkSurface* target : targets)
            if (target) symbolTargets.release(target);
        if (!image) return;
        const double bytes = width * height * 8;
        if (bytes <= kSymbolImageMaxBytes) {
            while (!symbolImageLru.empty() && (symbolImageLru.size() >= kSymbolImageMaxCount ||
                                               symbolImageBytes + bytes > kSymbolImageMaxBytes))
                dropSymbolImage(symbolImageLru.begin());
            symbolImageLru.push_back({std::move(lookup), image, bytes});
            auto it = std::prev(symbolImageLru.end());
            symbolImageIndex.emplace(&it->id, it);
            symbolImageBytes += bytes;
        }
    }
    SkPaint paint;
    const auto fill = colorOf(p.get("fill"));
    paint.setColorFilter(SkColorFilters::Blend(fill ? pick(d, *fill) : SkColors::kTransparent, nullptr,
                                               SkBlendMode::kSrcIn));
    if (sd.mirrored) {
        canvas->save();
        canvas->translate(2 * left + width * units, 0);
        canvas->scale(-1, 1);
    }
    canvas->drawImageRect(image, SkRect::MakeXYWH(0, 0, width, height),
                          xywh(left, top, width * units, height * units),
                          SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint,
                          SkCanvas::kFast_SrcRectConstraint);
    if (sd.mirrored) canvas->restore();
}

// ---------------------------------------------------------------- roots

Ctx rootCtx(int slot, const Draw& d, double w, double h, const ViewBox& viewBox) {
    const PaintValue& p = props(slot);
    Ctx ctx;
    const PaintValue& color = p.get("__color");
    if (isColorValue(color)) ctx.color = colorBrush(*colorOf(color));
    ctx.fill = resolveBrush(p.get("fill"), ctx.color, nullptr, nullptr);
    ctx.stroke = resolveBrush(p.get("stroke"), ctx.color, nullptr, nullptr);
    ctx.currentUsesOpacity = p.get("__ccOpacity").truthy();
    ctx.fillCurrent = brushIsCurrent(p.get("fill"), nullptr);
    ctx.strokeCurrent = brushIsCurrent(p.get("stroke"), nullptr);
    const double strokeWidth = parseFloatOf(p.get("strokeWidth"));
    if (strokeWidth != 0 && !std::isnan(strokeWidth)) ctx.strokeWidth = strokeWidth;
    ctx.linecap = namedIndex(p.get("strokeLinecap"), kLinecaps);
    ctx.linejoin = namedIndex(p.get("strokeLinejoin"), kLinejoins);
    ctx.strokeAntialias = p.get("__strokeAntialias").kind != pv::kBoolean || p.get("__strokeAntialias").truthy();
    const PaintValue& rule = p.get("fillRule");
    ctx.fillRule = {rule.truthy(), rule.kind == pv::kString && rule.text == "evenodd"};
    if (p.get("opacity").defined()) ctx.opacity = parseFloatOf(p.get("opacity"));
    ctx.viewportWidth = viewBox.viewBoxWidth;
    ctx.viewportHeight = viewBox.viewBoxHeight;
    ctx.viewportPointWidth = w;
    ctx.viewportPointHeight = h;
    if (d.frame.wireframe) ctx.wireframeWidth = wireframeLineWidth(d);
    return ctx;
}

int drawRootIn(Draw& d, int slot, double x, double y, double w, double h) {
    SkCanvas* canvas = d.canvas;
    const PaintValue& p = props(slot);
    const ViewBox viewBox = rootViewBox(p, w, h);
    canvas->save();
    // a symbol glyph keeps its font bearings past the nominal icon slot
    if (p.get("sfSymbolName").kind != pv::kString)
        canvas->clipRect(xywh(x, y, w, h), SkClipOp::kIntersect, true);
    canvas->translate(x, y);
    if (p.get("sfSymbolControlImage").kind == pv::kBoolean && p.get("sfSymbolControlImage").truthy()) {
        double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
        eachChild(slot, [&](int child) {
            if (!isType(child, "svg-path")) return;
            PathCache* cache = nodePath(child);
            if (!cache) return;
            if (!cache->tight) cache->tight = cache->path->computeTightBounds();
            left = std::min(left, static_cast<double>(cache->tight->left()));
            top = std::min(top, static_cast<double>(cache->tight->top()));
            right = std::max(right, static_cast<double>(cache->tight->right()));
            bottom = std::max(bottom, static_cast<double>(cache->tight->bottom()));
        });
        if (right > left && bottom > top) {
            // uikit centers a pixel-ceiled glyph bitmap in the control image box,
            // its outline hugging the bitmap's left and bottom
            const double scale = d.frame.deviceScale;
            const double width = (right - left) * viewBox.scaleX * scale;
            const double height = (bottom - top) * viewBox.scaleY * scale;
            double offset[2];
            peach_symbol_metrics::controlImageOffset(width, height, scale, offset);
            canvas->translate(offset[0], offset[1]);
        }
    }
    const Mat rootMatrix = totalOf(canvas);
    canvas->translate(viewBox.translateX, viewBox.translateY);
    canvas->scale(viewBox.scaleX, viewBox.scaleY);
    if (p.get("sfSymbolImage").truthy()) {
        drawSymbolImage(d, slot, viewBox);
        canvas->restore();
        return d.drawn;
    }
    std::optional<Defs> defs;
    collectDefinitions(slot, defs);
    Ctx ctx = rootCtx(slot, d, w, h, viewBox);
    ctx.defs = defs ? &*defs : nullptr;
    ctx.rootMatrix = rootMatrix;
    ctx.rootUserMatrix = totalOf(canvas);
    // react-native-svg draws into a bitmap of its own, all a background filter sees
    const bool backgroundLayer = defs && definesBackgroundFilter(*defs);
    if (backgroundLayer) saveLayer(canvas);
    eachChild(slot, [&](int child) { drawChild(d, child, ctx); });
    if (backgroundLayer) canvas->restore();
    canvas->restore();
    return d.drawn;
}

}  // namespace

// ---------------------------------------------------------------- geometry

// RNSVGRenderableModule's path queries and the svg hit test. outlines follow
// svgpath (abs, unshort, unarc), lines follow RNSVGPathMeasure's flattening
namespace geo {
namespace {

struct Pt {
    double x = 0, y = 0;
};
struct Seg {
    Pt c1, c2, end, start;
};
struct Subpath {
    bool closed = false;
    std::vector<Seg> segments;
    Pt start;
};
struct Outline {
    Pt first;
    std::vector<Subpath> subpaths;
};
struct Line {
    Pt end;
    double length = 0;
    Pt start;
    double total = 0;
};
struct Metrics {
    Pt first;
    std::vector<Line> lines;
    double total = 0;
};
struct Mat {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
};
struct Box {
    double x = 0, y = 0, width = 0, height = 0;
};
using path_data::PathSegment;
using path_data::absolute;
using path_data::parsePath;
using path_data::unarc;
using path_data::unshort;
constexpr double kFlatness = 0.01;

// ------------------------------------------------ nodes

int parentOf(int slot) { return peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kParent]; }

double layoutLane(int slot, int lane) { return peach_scene::scene_doubles[slot * peach_scene::kF64Stride + lane]; }

bool startsWith(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }

bool isGeometryNode(int slot) {
    const std::string& type = typeOf(slot);
    return startsWith(type, "svg-") && type != "svg-root";
}

double finiteOr(double value, double fallback) { return std::isfinite(value) ? value : fallback; }

// text.trim().split(/[\s,]+/).map(Number).filter(Number.isFinite)
std::vector<double> finiteNumbers(const std::string& text) {
    std::vector<double> values = splitNumbers(trim(text));
    values.erase(std::remove_if(values.begin(), values.end(), [](double v) { return !std::isfinite(v); }),
                 values.end());
    return values;
}

// the root viewBox's size, which percentages of a shape resolve against
Pt metricViewport(int slot) {
    for (int current = slot; current >= 0; current = parentOf(current)) {
        if (typeOf(current) != "svg-root") continue;
        const ViewBox box = rootViewBox(props(current), finiteOr(layoutLane(current, peach_scene::kWidth), 0),
                                        finiteOr(layoutLane(current, peach_scene::kHeight), 0));
        return {box.viewBoxWidth, box.viewBoxHeight};
    }
    return {};
}

Mat matrixOf(const PaintValue& value) {
    if (value.kind != pv::kArray || value.elements.size() != 6) return {};
    double n[6];
    for (int i = 0; i < 6; ++i) {
        n[i] = value.elements[i].numericValue();
        if (!std::isfinite(n[i])) return {};
    }
    return {n[0], n[1], n[2], n[3], n[4], n[5]};
}

Mat multiply(const Mat& l, const Mat& r) {
    return {l.a * r.a + l.c * r.b, l.b * r.a + l.d * r.b, l.a * r.c + l.c * r.d,
            l.b * r.c + l.d * r.d, l.a * r.e + l.c * r.f + l.e, l.b * r.e + l.d * r.f + l.f};
}

Pt apply(const Mat& m, Pt p) { return {m.a * p.x + m.c * p.y + m.e, m.b * p.x + m.d * p.y + m.f}; }

std::optional<Mat> inverse(const Mat& m) {
    const double det = m.a * m.d - m.b * m.c;
    if (det == 0) return std::nullopt;
    return Mat{m.d / det, -m.b / det, -m.c / det, m.a / det, (m.c * m.f - m.d * m.e) / det,
               (m.b * m.e - m.a * m.f) / det};
}

// a shape's own path, as svgMetricPathData writes it: every number passes
// through its javascript string form, so -0 reads 0 and a non-finite one fails
std::optional<std::vector<PathSegment>> shapeSegments(int slot) {
    const PaintValue& p = props(slot);
    const std::string& type = typeOf(slot);
    if (type == "svg-path") {
        const PaintValue& d = p.get("d");
        if (d.kind != pv::kString) return std::nullopt;
        return parsePath(d.text);
    }
    const Pt viewport = metricViewport(slot);
    const auto x = [&](const char* name, double fallback = 0) { return svgLength(p.get(name), viewport.x, fallback); };
    const auto y = [&](const char* name, double fallback = 0) { return svgLength(p.get(name), viewport.y, fallback); };
    std::vector<PathSegment> out;
    bool ok = true;
    const auto add = [&](char cmd, std::initializer_list<double> values) {
        PathSegment s{cmd, {}};
        for (double v : values) {
            if (!std::isfinite(v)) ok = false;
            s.params.push_back(v == 0 ? 0 : v);
        }
        out.push_back(std::move(s));
    };
    if (type == "svg-line") {
        add('M', {x("x1"), y("y1")});
        add('L', {x("x2"), y("y2")});
    } else if (type == "svg-circle") {
        const double cx = x("cx"), cy = y("cy");
        const double r = svgLength(p.get("r"), std::hypot(viewport.x, viewport.y) / M_SQRT2);
        if (r <= 0) add('M', {cx, cy});
        else {
            add('M', {cx + r, cy});
            add('A', {r, r, 0, 0, 1, cx - r, cy});
            add('A', {r, r, 0, 0, 1, cx + r, cy});
            add('Z', {});
        }
    } else if (type == "svg-ellipse") {
        const double cx = x("cx"), cy = y("cy"), rx = x("rx"), ry = y("ry");
        if (rx <= 0 || ry <= 0) add('M', {cx, cy});
        else {
            add('M', {cx + rx, cy});
            add('A', {rx, ry, 0, 0, 1, cx - rx, cy});
            add('A', {rx, ry, 0, 0, 1, cx + rx, cy});
            add('Z', {});
        }
    } else if (type == "svg-rect") {
        const double left = x("x"), top = y("y"), width = x("width"), height = y("height");
        if (width <= 0 || height <= 0) add('M', {left, top});
        else {
            const PaintValue& rxv = p.get("rx");
            const PaintValue& ryv = p.get("ry");
            const bool hasX = rxv.defined() && rxv.kind != pv::kNull;
            const bool hasY = ryv.defined() && ryv.kind != pv::kNull;
            double rx = hasX ? x("rx") : hasY ? y("ry") : 0;
            double ry = hasY ? y("ry") : hasX ? x("rx") : 0;
            rx = std::max(0.0, std::min(rx, width / 2));
            ry = std::max(0.0, std::min(ry, height / 2));
            const double right = left + width, bottom = top + height;
            if (rx == 0 || ry == 0) {
                add('M', {left, top});
                add('H', {right});
                add('V', {bottom});
                add('H', {left});
                add('Z', {});
            } else {
                add('M', {right, top + height / 2});
                add('V', {bottom - ry});
                add('A', {rx, ry, 0, 0, 1, right - rx, bottom});
                add('H', {left + rx});
                add('A', {rx, ry, 0, 0, 1, left, bottom - ry});
                add('V', {top + ry});
                add('A', {rx, ry, 0, 0, 1, left + rx, top});
                add('H', {right - rx});
                add('A', {rx, ry, 0, 0, 1, right, top + ry});
                add('Z', {});
            }
        }
    } else if (type == "svg-polygon" || type == "svg-polyline") {
        std::vector<double> points;
        if (p.get("points").kind == pv::kString) points = finiteNumbers(p.get("points").text);
        if (points.size() < 2) add('M', {0, 0});
        else {
            add('M', {points[0], points[1]});
            for (size_t i = 2; i + 1 < points.size(); i += 2) add('L', {points[i], points[i + 1]});
            if (type == "svg-polygon") add('Z', {});
        }
    } else return std::nullopt;
    if (!ok) return std::nullopt;
    return out;
}

Outline transformed(const Outline& o, const Mat& m) {
    Outline out{apply(m, o.first), {}};
    for (const auto& sub : o.subpaths) {
        Subpath next{sub.closed, {}, apply(m, sub.start)};
        for (const auto& s : sub.segments) next.segments.push_back({apply(m, s.c1), apply(m, s.c2), apply(m, s.end), apply(m, s.start)});
        out.subpaths.push_back(std::move(next));
    }
    return out;
}

std::optional<Outline> pathOutline(std::vector<PathSegment> segments);

// a node's native path: RNSVGGroup getPath appends each child's path through
// the child's matrix, so groups, clip paths and symbols concatenate children
std::optional<Outline> outlineOf(int slot) {
    const std::string& type = typeOf(slot);
    if (type == "svg-g" || type == "svg-clippath" || type == "svg-symbol") {
        std::optional<Pt> first;
        std::vector<Subpath> subpaths;
        eachChild(slot, [&](int child) {
            const auto childOutline = outlineOf(child);
            if (!childOutline) return;
            Outline t = transformed(*childOutline, matrixOf(props(child).get("matrix")));
            if (!first) first = t.first;
            for (auto& sub : t.subpaths) subpaths.push_back(std::move(sub));
        });
        if (!first) return std::nullopt;
        return Outline{*first, std::move(subpaths)};
    }
    auto segments = shapeSegments(slot);
    if (!segments) return std::nullopt;
    return pathOutline(std::move(*segments));
}

std::optional<Outline> pathOutline(std::vector<PathSegment> segments) {
    absolute(segments);
    unshort(segments);
    unarc(segments);
    Outline out;
    std::optional<Pt> first;
    Pt current;
    int open = -1;
    bool finite = true;
    const auto append = [&](Pt c1, Pt c2, Pt end) {
        if (open < 0) {
            out.subpaths.push_back({false, {}, current});
            open = static_cast<int>(out.subpaths.size()) - 1;
        }
        out.subpaths[open].segments.push_back({c1, c2, end, current});
        for (const Pt& p : {c1, c2, end}) finite = finite && std::isfinite(p.x) && std::isfinite(p.y);
        current = end;
    };
    for (const auto& s : segments) {
        const auto& v = s.params;
        switch (s.cmd) {
            case 'M':
                current = {v[0], v[1]};
                if (!first) first = current;
                out.subpaths.push_back({false, {}, current});
                open = static_cast<int>(out.subpaths.size()) - 1;
                break;
            case 'L': append(current, {v[0], v[1]}, {v[0], v[1]}); break;
            case 'H': append(current, {v[0], current.y}, {v[0], current.y}); break;
            case 'V': append(current, {current.x, v[0]}, {current.x, v[0]}); break;
            case 'C': append({v[0], v[1]}, {v[2], v[3]}, {v[4], v[5]}); break;
            case 'Q':
                append({current.x + 2.0 / 3 * (v[0] - current.x), current.y + 2.0 / 3 * (v[1] - current.y)},
                       {v[2] + 2.0 / 3 * (v[0] - v[2]), v[3] + 2.0 / 3 * (v[1] - v[3])}, {v[2], v[3]});
                break;
            case 'Z':
                if (open >= 0) {
                    const int closing = open;
                    const Pt start = out.subpaths[closing].start;
                    append(current, start, start);
                    out.subpaths[closing].closed = true;
                    open = -1;
                }
                break;
            default: break;
        }
    }
    if (!finite) return std::nullopt;
    out.first = first.value_or(Pt{});
    return out;
}

std::optional<Metrics> metricsOf(const std::optional<Outline>& outline) {
    if (!outline) return std::nullopt;
    Metrics m{outline->first, {}, 0};
    for (const auto& sub : outline->subpaths)
        for (const auto& seg : sub.segments) {
            // RNSVGPathMeasure halves a curve until its control polygon is within the flatness
            std::vector<std::array<Pt, 4>> curves{{seg.start, seg.c1, seg.c2, seg.end}};
            while (!curves.empty()) {
                const auto [s, a, b, e] = curves.back();
                curves.pop_back();
                const double control = std::hypot(a.x - s.x, a.y - s.y) + std::hypot(b.x - a.x, b.y - a.y) +
                                       std::hypot(e.x - b.x, e.y - b.y);
                const double chord = std::hypot(e.x - s.x, e.y - s.y);
                if (control - chord <= kFlatness) {
                    m.total += chord;
                    m.lines.push_back({e, chord, s, m.total});
                    continue;
                }
                const Pt m1{(s.x + a.x) / 2, (s.y + a.y) / 2}, m2{(a.x + b.x) / 2, (a.y + b.y) / 2},
                    m3{(b.x + e.x) / 2, (b.y + e.y) / 2};
                const Pt c1{(m1.x + m2.x) / 2, (m1.y + m2.y) / 2}, c2{(m2.x + m3.x) / 2, (m2.y + m3.y) / 2};
                const Pt mid{(c1.x + c2.x) / 2, (c1.y + c2.y) / 2};
                curves.push_back({mid, c2, m3, e});
                curves.push_back({s, m1, c1, mid});
            }
        }
    return m;
}

bool onSegment(Pt p, const Line& line, double tolerance = 1e-7) {
    const double dx = line.end.x - line.start.x, dy = line.end.y - line.start.y;
    const double lengthSq = dx * dx + dy * dy;
    if (lengthSq == 0) return std::hypot(p.x - line.start.x, p.y - line.start.y) <= tolerance;
    const double t = std::max(0.0, std::min(1.0, ((p.x - line.start.x) * dx + (p.y - line.start.y) * dy) / lengthSq));
    return std::hypot(p.x - (line.start.x + t * dx), p.y - (line.start.y + t * dy)) <= tolerance;
}

bool inPath(const Metrics& m, Pt p, bool evenOdd) {
    int winding = 0;
    for (const auto& line : m.lines) {
        if (onSegment(p, line)) return true;
        const bool up = line.start.y <= p.y && line.end.y > p.y;
        const bool down = line.end.y <= p.y && line.start.y > p.y;
        if (!up && !down) continue;
        const double ix = line.start.x + ((p.y - line.start.y) * (line.end.x - line.start.x)) / (line.end.y - line.start.y);
        if (ix <= p.x) continue;
        winding += evenOdd ? 1 : up ? 1 : -1;
    }
    return evenOdd ? winding % 2 == 1 : winding != 0;
}

const PaintValue& inherited(int slot, const char* name) {
    for (int current = slot; current >= 0; current = parentOf(current)) {
        const PaintValue& value = props(current).get(name);
        if (value.defined()) return value;
    }
    return props(-1).get(name);
}

double strokeWidthOf(int slot) {
    const Pt viewport = metricViewport(slot);
    return svgLength(inherited(slot, "strokeWidth"), std::hypot(viewport.x, viewport.y) / M_SQRT2, 1);
}

bool hasStroke(int slot) {
    const PaintValue& stroke = inherited(slot, "stroke");
    return stroke.defined() && stroke.kind != pv::kNull && !(stroke.kind == pv::kString && stroke.text == "none");
}

bool strokeHolds(int slot, const Metrics& m, Pt p) {
    if (!hasStroke(slot)) return false;
    const double half = strokeWidthOf(slot) / 2;
    return std::any_of(m.lines.begin(), m.lines.end(), [&](const Line& line) { return onSegment(p, line, half); });
}

std::optional<Box> pointBounds(const std::vector<Pt>& points) {
    if (points.empty()) return std::nullopt;
    double minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
    for (const Pt& p : points) {
        minX = std::min(minX, p.x);
        minY = std::min(minY, p.y);
        maxX = std::max(maxX, p.x);
        maxY = std::max(maxY, p.y);
    }
    return Box{minX, minY, maxX - minX, maxY - minY};
}

double axis(Pt p, bool y) { return y ? p.y : p.x; }

// curve parameters in (0, 1) where the cubic's derivative along the axis is zero
std::vector<double> axisExtrema(const Seg& s, bool y) {
    const double a = -axis(s.start, y) + 3 * axis(s.c1, y) - 3 * axis(s.c2, y) + axis(s.end, y);
    const double b = 2 * (axis(s.start, y) - 2 * axis(s.c1, y) + axis(s.c2, y));
    const double c = axis(s.c1, y) - axis(s.start, y);
    const double disc = b * b - 4 * a * c;
    if (disc < 0) return {};
    const double sign = b > 0 ? 1 : b < 0 ? -1 : 1;
    const double q = -(b + sign * std::sqrt(disc)) / 2;
    std::vector<double> out;
    for (double t : {a == 0 ? NAN : q / a, q == 0 ? NAN : c / q})
        if (t > 0 && t < 1) out.push_back(t);
    return out;
}

Pt cubicAt(const Seg& s, double t) {
    const double r = 1 - t;
    const double w0 = r * r * r, w1 = 3 * r * r * t, w2 = 3 * r * t * t, w3 = t * t * t;
    return {w0 * s.start.x + w1 * s.c1.x + w2 * s.c2.x + w3 * s.end.x,
            w0 * s.start.y + w1 * s.c1.y + w2 * s.c2.y + w3 * s.end.y};
}

// CGPathGetPathBoundingBox: every point on the path, curve extremes included,
// and no control points
std::vector<Pt> fillPoints(const Outline& o) {
    std::vector<Pt> points;
    for (const auto& sub : o.subpaths) {
        points.push_back(sub.start);
        for (const auto& s : sub.segments) {
            points.push_back(s.end);
            for (bool y : {false, true})
                for (double t : axisExtrema(s, y)) points.push_back(cubicAt(s, t));
        }
    }
    return points;
}

std::optional<Pt> unit(double x, double y) {
    const double length = std::hypot(x, y);
    if (!(length > 0)) return std::nullopt;
    return Pt{x / length, y / length};
}

Pt offset(Pt p, Pt dir, double distance) { return {p.x + dir.x * distance, p.y + dir.y * distance}; }

// the extreme points of the outline CGPathCreateCopyByStrokingPath builds: both
// offset sides, the offset wherever a curve's tangent is axis-parallel, the join
// at each corner (react-native-svg join and cap enums: 0 miter or butt, 1 round,
// 2 bevel or square) and the caps of open subpaths
std::vector<Pt> strokePoints(const Outline& o, const PaintValue& cap, const PaintValue& join, double half,
                             double miterLimit) {
    std::vector<Pt> points;
    const auto is = [](const PaintValue& v, double n) { return v.kind == pv::kNumber && v.number == n; };
    // a stroke arc of at most a quarter turn only reaches past its end points where it crosses an axis
    const auto arc = [&](Pt center, Pt from, Pt to) {
        const double sweep = from.x * to.y - from.y * to.x;
        for (const Pt& ax : {Pt{1, 0}, Pt{-1, 0}, Pt{0, 1}, Pt{0, -1}}) {
            if ((from.x * ax.y - from.y * ax.x) * sweep < 0) continue;
            if ((ax.x * to.y - ax.y * to.x) * sweep < 0) continue;
            if (ax.x * (from.x + to.x) + ax.y * (from.y + to.y) <= 0) continue;
            points.push_back(offset(center, ax, half));
        }
    };
    struct Piece {
        Pt endTangent;
        const Seg* segment;
        Pt startTangent;
    };
    for (const auto& sub : o.subpaths) {
        std::vector<Piece> pieces;
        for (const auto& s : sub.segments) {
            auto st = unit(s.c1.x - s.start.x, s.c1.y - s.start.y);
            if (!st) st = unit(s.c2.x - s.start.x, s.c2.y - s.start.y);
            if (!st) st = unit(s.end.x - s.start.x, s.end.y - s.start.y);
            auto et = unit(s.end.x - s.c2.x, s.end.y - s.c2.y);
            if (!et) et = unit(s.end.x - s.c1.x, s.end.y - s.c1.y);
            if (!et) et = unit(s.end.x - s.start.x, s.end.y - s.start.y);
            if (st && et) pieces.push_back({*et, &s, *st});
        }
        if (pieces.empty()) continue;
        for (const auto& piece : pieces) {
            const Seg& s = *piece.segment;
            const Pt sn{-piece.startTangent.y, piece.startTangent.x}, en{-piece.endTangent.y, piece.endTangent.x};
            points.push_back(offset(s.start, sn, half));
            points.push_back(offset(s.start, sn, -half));
            points.push_back(offset(s.end, en, half));
            points.push_back(offset(s.end, en, -half));
            for (double t : axisExtrema(s, false)) {
                const Pt p = cubicAt(s, t);
                points.push_back({p.x - half, p.y});
                points.push_back({p.x + half, p.y});
            }
            for (double t : axisExtrema(s, true)) {
                const Pt p = cubicAt(s, t);
                points.push_back({p.x, p.y - half});
                points.push_back({p.x, p.y + half});
            }
        }
        const size_t joins = sub.closed ? pieces.size() : pieces.size() - 1;
        for (size_t i = 0; i < joins; i++) {
            const Piece& in = pieces[i];
            const Piece& out = pieces[(i + 1) % pieces.size()];
            const Pt vertex = in.segment->end;
            const double turn = in.endTangent.x * out.startTangent.y - in.endTangent.y * out.startTangent.x;
            const double side = turn > 0 ? -1 : 1;
            const Pt outerIn{-in.endTangent.y * side, in.endTangent.x * side};
            const Pt outerOut{-out.startTangent.y * side, out.startTangent.x * side};
            const double cosine = outerIn.x * outerOut.x + outerIn.y * outerOut.y;
            if (is(join, 1)) {
                if (turn != 0) arc(vertex, outerIn, outerOut);
                else if (cosine < 0) {
                    arc(vertex, outerIn, in.endTangent);
                    arc(vertex, in.endTangent, outerOut);
                }
            } else if (!is(join, 2) && cosine > -1 && std::sqrt(2 / (1 + cosine)) <= miterLimit) {
                points.push_back(offset(vertex, {outerIn.x + outerOut.x, outerIn.y + outerOut.y}, half / (1 + cosine)));
            }
        }
        if (sub.closed) continue;
        const Piece& first = pieces.front();
        const Piece& last = pieces.back();
        const Pt backward{-first.startTangent.x, -first.startTangent.y};
        const Pt sn{-first.startTangent.y, first.startTangent.x}, en{-last.endTangent.y, last.endTangent.x};
        if (is(cap, 1)) {
            arc(first.segment->start, sn, backward);
            arc(first.segment->start, backward, {-sn.x, -sn.y});
            arc(last.segment->end, en, last.endTangent);
            arc(last.segment->end, last.endTangent, {-en.x, -en.y});
        } else if (is(cap, 2)) {
            const Pt start = offset(first.segment->start, backward, half);
            const Pt end = offset(last.segment->end, last.endTangent, half);
            points.push_back(offset(start, sn, half));
            points.push_back(offset(start, sn, -half));
            points.push_back(offset(end, en, half));
            points.push_back(offset(end, en, -half));
        }
    }
    return points;
}

// the first node named `name` in the whole tree, searched depth first from
// the last child as findSvgNodeByName does
int findByName(int slot, const std::string& name) {
    int root = slot;
    while (parentOf(root) >= 0) root = parentOf(root);
    std::vector<int> pending{root};
    while (!pending.empty()) {
        const int node = pending.back();
        pending.pop_back();
        const PaintValue& n = props(node).get("name");
        if (n.kind == pv::kString && n.text == name) return node;
        eachChild(node, [&](int child) { pending.push_back(child); });
    }
    return -1;
}

// RNSVGNode getClipPath: the clip definition's path through the clip node's
// matrix. react-native-svg's extractProps already reduced `url(#id)` to the id
std::optional<Box> clipBounds(int slot) {
    const PaintValue& clip = props(slot).get("clipPath");
    if (clip.kind != pv::kString || clip.text.empty()) return std::nullopt;
    const int definition = findByName(slot, clip.text);
    if (definition < 0) return std::nullopt;
    const auto outline = outlineOf(definition);
    if (!outline) return std::nullopt;
    return pointBounds(fillPoints(transformed(*outline, matrixOf(props(definition).get("matrix")))));
}

double numberProp(const PaintValue& v) {
    if (v.kind == pv::kNumber) return std::isfinite(v.number) ? v.number : 0;
    if (v.kind == pv::kString) return finiteOr(v.floatValue(), 0);
    return 0;
}

// svgRenderableContainsPoint: a shape under the svg view at a point in the
// hit walk's space, with the svg view's origin
bool hitContains(int slot, double pointX, double pointY, double originX, double originY) {
    const std::string& type = typeOf(slot);
    if (type != "svg-circle" && type != "svg-ellipse" && type != "svg-rect" && type != "svg-path" &&
        type != "svg-line" && type != "svg-polygon" && type != "svg-polyline")
        return false;
    std::vector<int> chain;
    int root = slot;
    while (root >= 0 && typeOf(root) != "svg-root") {
        chain.insert(chain.begin(), root);
        root = parentOf(root);
    }
    if (root < 0) return false;
    // fabric's RNSVGSvgView leaves hitTest to UIKit, so a shape directly under
    // the svg view is its own hit view whether or not it is responsible.
    // RNSVGGroup.hitTest returns the group for a non-responsible leaf, so a
    // shape nested in a group needs a responsible node on the chain.
    // react-native-svg's implicit root group is not a user group
    const size_t skip = !chain.empty() && typeOf(chain[0]) == "svg-g" ? 1 : 0;
    if (chain.size() - skip > 1 &&
        std::none_of(chain.begin() + skip, chain.end(), [](int node) {
            const PaintValue& r = props(node).get("responsible");
            return r.kind == pv::kBoolean && r.number != 0;
        }))
        return false;
    const ViewBox box = rootViewBox(props(root), layoutLane(root, peach_scene::kWidth),
                                    layoutLane(root, peach_scene::kHeight));
    if (box.scaleX == 0 || box.scaleY == 0) return false;
    double x = (pointX - originX - box.translateX) / box.scaleX;
    double y = (pointY - originY - box.translateY) / box.scaleY;
    for (int node : chain) {
        const PaintValue& matrix = props(node).get("matrix");
        if (matrix.kind != pv::kArray || matrix.elements.size() != 6) continue;
        double m[6];
        for (int i = 0; i < 6; ++i) m[i] = matrix.elements[i].numericValue();
        const double det = m[0] * m[3] - m[1] * m[2];
        if (!std::all_of(m, m + 6, [](double v) { return std::isfinite(v); }) || !std::isfinite(det) || det == 0)
            return false;
        const double tx = x - m[4], ty = y - m[5];
        x = (m[3] * tx - m[2] * ty) / det;
        y = (-m[1] * tx + m[0] * ty) / det;
    }
    const PaintValue& p = props(slot);
    const auto num = [&](const char* name) { return numberProp(p.get(name)); };
    if (type == "svg-circle") {
        const double dx = x - num("cx"), dy = y - num("cy"), r = num("r");
        return r > 0 && dx * dx + dy * dy <= r * r;
    }
    if (type == "svg-ellipse") {
        const double rx = num("rx"), ry = num("ry");
        if (rx <= 0 || ry <= 0) return false;
        const double dx = (x - num("cx")) / rx, dy = (y - num("cy")) / ry;
        return dx * dx + dy * dy <= 1;
    }
    if (type == "svg-rect") {
        const double left = num("x"), top = num("y"), width = num("width"), height = num("height");
        return width > 0 && height > 0 && x >= left && x <= left + width && y >= top && y <= top + height;
    }
    if (type == "svg-path") {
        const PathCache* cache = nodePath(slot);
        return cache && cache->path->contains(static_cast<float>(x), static_cast<float>(y));
    }
    if (type == "svg-line") {
        const double x1 = num("x1"), y1 = num("y1"), dx = num("x2") - x1, dy = num("y2") - y1;
        const double lengthSq = dx * dx + dy * dy;
        if (lengthSq == 0) return false;
        const double t = std::max(0.0, std::min(1.0, ((x - x1) * dx + (y - y1) * dy) / lengthSq));
        const double ex = x - (x1 + t * dx), ey = y - (y1 + t * dy);
        const double width = std::max(1.0, num("strokeWidth"));
        return ex * ex + ey * ey <= (width / 2) * (width / 2);
    }
    const PaintValue& pointsValue = p.get("points");
    if (pointsValue.kind != pv::kString) return false;
    const std::vector<double> points = finiteNumbers(pointsValue.text);
    if (points.size() < 4) return false;
    const auto at = [&](size_t i) { return i < points.size() ? points[i] : NAN; };
    bool inside = false;
    for (size_t i = 0, prev = points.size() - 2; i < points.size(); i += 2) {
        const double px = at(i), py = at(i + 1), qx = at(prev), qy = at(prev + 1);
        if ((py > y) != (qy > y) && x < ((qx - px) * (y - py)) / (qy - py) + px) inside = !inside;
        prev = i;
    }
    return inside;
}

// each contentShape path's lines, kept until the slot's path changes
struct ShapeRegion {
    std::string path;
    std::optional<Metrics> metrics;
};
std::unordered_map<int, ShapeRegion> shapeRegions;

}  // namespace
}  // namespace geo

int drawRoot(SkCanvas* canvas, const Frame& frame, int slot, double x, double y, double w, double h) {
    Draw d{canvas, frame, 0};
    const int drawn = drawRootIn(d, slot, x, y, w, h);
    heldParagraphs.clear();
    return drawn;
}

bool hitContains(int slot, double x, double y, double originX, double originY) {
    return geo::hitContains(slot, x, y, originX, originY);
}

std::optional<std::array<double, 4>> symbolContent(int slot, double scale, double x, double y) {
    const auto rect = symbolRectOf(slot, scale);
    if (!rect) return std::nullopt;
    const ViewBox t = rootViewBox(props(slot), geo::layoutLane(slot, peach_scene::kWidth),
                                  geo::layoutLane(slot, peach_scene::kHeight));
    const auto& insets = rect->packed.insets;
    return std::array<double, 4>{x + t.translateX + (rect->left + insets[0] * rect->units) * t.scaleX,
                                 y + t.translateY + (rect->top + insets[1] * rect->units) * t.scaleY,
                                 (rect->width - (insets[0] + insets[2]) * rect->units) * t.scaleX,
                                 (rect->height - (insets[1] + insets[3]) * rect->units) * t.scaleY};
}

void markShapeRegionSlot(int slot) { markSvgSlot(slot, kSvgHasShapeRegion); }

void retire(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= svgSlotPresent.size()) return;
    const uint8_t mask = svgSlotPresent[slot];
    if (!mask) return;
    svgSlotPresent[slot] = 0;
    if (mask & kSvgHasShapeRegion) geo::shapeRegions.erase(slot);
}
bool hasAny() { return !geo::shapeRegions.empty(); }

void disposeSurface(SkSurface* surface) {
    patternTiles.dispose(surface);
    symbolTargets.dispose(surface);
    if (!surface) return;
    const void* ctx = peach_symbol::imageContext(surface);
    if (!ctx) return;
    const auto found = symbolContextSurfaces.find(ctx);
    if (found != symbolContextSurfaces.end()) {
        found->second.erase(surface);
        if (!found->second.empty()) return;
        symbolContextSurfaces.erase(found);
    }
    symbolTargets.disposeContext(ctx);
    for (auto it = symbolImageLru.begin(); it != symbolImageLru.end();) {
        if (it->id.context == ctx) {
            auto next = std::next(it);
            dropSymbolImage(it);
            it = next;
        } else ++it;
    }
}

}  // namespace peach_svg

namespace {

using namespace peach_svg;

peach_svg::Frame frameOf(double surface, int flags, double dpr, double deviceScale, double fonts) {
    peach_svg::Frame frame;
    frame.surface = peach::lanePointer<SkSurface>(surface);
    frame.fonts = peach::lanePointer<skia::textlayout::FontCollection>(fonts);
    frame.android = flags & kFrameAndroid;
    frame.dark = flags & kFrameDark;
    frame.recording = flags & kFrameRecording;
    frame.suppressText = flags & kFrameSuppressText;
    frame.wireframe = flags & kFrameWireframe;
    frame.dpr = dpr;
    frame.deviceScale = deviceScale;
    const auto& wireframe = peach_wireframe::state();
    frame.ink[0] = wireframe.ink.fR, frame.ink[1] = wireframe.ink.fG;
    frame.ink[2] = wireframe.ink.fB, frame.ink[3] = wireframe.ink.fA;
    frame.paper[0] = wireframe.ground.fR, frame.paper[1] = wireframe.ground.fG;
    frame.paper[2] = wireframe.ground.fB, frame.paper[3] = wireframe.ground.fA;
    return frame;
}

}  // namespace

extern "C" void peach_scene_set_picture(int slot, double picture, double fontGeneration,
                                        int drawnNodes, double dpr);

void peach_scene_archive_svg_picture(int slot, bool sampledImage);

// an svg root's record at its box origin, published as its leaf picture with
// the generation its text shaped under; returns the svg nodes it drew
extern "C" EMSCRIPTEN_KEEPALIVE int peach_svg_record(int slot, double w, double h, double surface,
                                                      int flags, double dpr, double deviceScale,
                                                      double fontGeneration, double fonts) {
    static SkRTreeFactory bounds;
    SkPictureRecorder recorder;
    SkCanvas* canvas = recorder.beginRecording(SkRect::MakeLTRB(-1e6, -1e6, 1e6, 1e6), &bounds);
    peach_svg::recordedPattern = false;
    const auto before = peach_svg::sampledImages;
    const int drawn = peach_svg::drawRoot(canvas, frameOf(surface, flags | kFrameRecording, dpr, deviceScale, fonts),
                                          slot, 0, 0, w, h);
    const sk_sp<SkPicture> picture = recorder.finishRecordingAsPicture();
    peach_scene_set_picture(slot, peach::pointerLane(picture.get()),
                            peach_svg::holdsText(slot) ? fontGeneration : -1, drawn,
                            peach_svg::recordedPattern ? dpr : 0);
    if (!peach_core_scene::sceneImported(slot))
        peach_scene_archive_svg_picture(slot, peach_svg::sampledImages != before);
    return drawn;
}

// an svg root drawn live into `canvas` at x, y in its w by h box
extern "C" EMSCRIPTEN_KEEPALIVE int peach_svg_draw(double canvas, double surface, int slot, double x,
                                                   double y, double w, double h, int flags, double dpr,
                                                   double deviceScale, double fonts) {
    return peach_svg::drawRoot(peach::lanePointer<SkCanvas>(canvas),
                               frameOf(surface, flags, dpr, deviceScale, fonts), slot, x, y, w, h);
}

extern "C" void peach_svg_dispose_surface(double surface) {
    peach_svg::disposeSurface(peach::lanePointer<SkSurface>(surface));
}

// whether an svg-path's geometry holds the point, in its own user space
// RNSVGRenderableModule: isPointInFill, isPointInStroke, getTotalLength,
// getPointAtLength, getBBox and getCTM over a live svg node

int peach_svg::geo::pointInFill(int slot, double x, double y) {
    if (!isGeometryNode(slot) || !std::isfinite(x) || !std::isfinite(y)) return 0;
    const auto metrics = metricsOf(outlineOf(slot));
    if (!metrics) return 0;
    const auto inverted = inverse(matrixOf(peach_svg::props(slot).get("matrix")));
    if (!inverted) return 0;
    const Pt local = apply(*inverted, {x, y});
    if (const auto clip = clipBounds(slot);
        clip && (local.x < clip->x || local.x > clip->x + clip->width || local.y < clip->y ||
                 local.y > clip->y + clip->height))
        return 0;
    const peach_paint::PaintValue& rule = inherited(slot, "fillRule");
    return inPath(*metrics, local, rule.kind == peach_paint::kNumber && rule.number == 0) ||
           strokeHolds(slot, *metrics, local);
}

int peach_svg::geo::pointInStroke(int slot, double x, double y) {
    if (!isGeometryNode(slot) || !std::isfinite(x) || !std::isfinite(y)) return 0;
    const auto metrics = metricsOf(outlineOf(slot));
    return metrics && strokeHolds(slot, *metrics, {x, y});
}

double peach_svg::geo::totalLength(int slot) {
    const auto metrics = metricsOf(outlineOf(slot));
    return metrics && std::isfinite(metrics->total) ? peach_svg::normalizeZero(metrics->total) : 0;
}

void peach_svg::geo::pointAtLength(int slot, double distance, double* out) {
    const auto metrics = metricsOf(outlineOf(slot));
    // RNSVGPathMeasure interpolates over zero lines when a path's data did not parse
    if (!metrics) {
        const bool path = isGeometryNode(slot) && peach_svg::typeOf(slot) == "svg-path";
        out[0] = out[1] = path ? NAN : 0;
        return;
    }
    if (metrics->total == 0) {
        out[0] = out[1] = NAN;
        return;
    }
    const double clamped = std::isnan(distance) ? metrics->total : std::max(0.0, std::min(distance, metrics->total));
    for (const Line& line : metrics->lines) {
        if (clamped > line.total || line.length == 0) continue;
        const double t = (clamped - (line.total - line.length)) / line.length;
        out[0] = peach_svg::normalizeZero(line.start.x + (line.end.x - line.start.x) * t);
        out[1] = peach_svg::normalizeZero(line.start.y + (line.end.y - line.start.y) * t);
        return;
    }
    const Pt end = metrics->lines.empty() ? metrics->first : metrics->lines.back().end;
    out[0] = peach_svg::normalizeZero(end.x);
    out[1] = peach_svg::normalizeZero(end.y);
}

// flags: 1 fill, 2 stroke, 4 clipped; markers add nothing, as their geometry
// is not modeled. RNSVGRenderableModule getBBox unions the non-empty fill and
// stroke bounds, then intersects the clip path bounds
int peach_svg::geo::boundingBox(int slot, int flags, double* out) {
    if (!isGeometryNode(slot)) return 0;
    const auto outline = outlineOf(slot);
    std::optional<Box> fill, stroke;
    if (outline && (flags & 1)) fill = pointBounds(fillPoints(*outline));
    if (outline && (flags & 2) && hasStroke(slot)) {
        const peach_paint::PaintValue& limit = inherited(slot, "strokeMiterlimit");
        // the native miter limit is 0 until the prop is set, which bevels every join
        const double miter = limit.defined() && limit.kind != peach_paint::kNull ? limit.numericValue() : 0;
        stroke = pointBounds(strokePoints(*outline, inherited(slot, "strokeLinecap"),
                                          inherited(slot, "strokeLinejoin"), strokeWidthOf(slot) / 2, miter));
    }
    std::optional<Box> bounds;
    for (const auto& rect : {fill, stroke}) {
        if (!rect || !(rect->width > 0) || !(rect->height > 0)) continue;
        if (!bounds) {
            bounds = rect;
            continue;
        }
        const double x = std::min(bounds->x, rect->x), y = std::min(bounds->y, rect->y);
        bounds = Box{x, y, std::max(bounds->x + bounds->width, rect->x + rect->width) - x,
                     std::max(bounds->y + bounds->height, rect->y + rect->height) - y};
    }
    const auto clip = (flags & 4) ? clipBounds(slot) : std::nullopt;
    if (bounds && clip && clip->width > 0 && clip->height > 0) {
        const double x = std::max(bounds->x, clip->x), y = std::max(bounds->y, clip->y);
        const double right = std::min(bounds->x + bounds->width, clip->x + clip->width);
        const double bottom = std::min(bounds->y + bounds->height, clip->y + clip->height);
        bounds = right > x && bottom > y ? std::optional<Box>(Box{x, y, right - x, bottom - y}) : std::nullopt;
    }
    const Box result = bounds.value_or(Box{});
    out[0] = result.x;
    out[1] = result.y;
    out[2] = result.width;
    out[3] = result.height;
    return 1;
}

int peach_svg::geo::transformMatrix(int slot, double* out) {
    if (!isGeometryNode(slot)) return 0;
    std::vector<int> chain;
    int current = slot;
    while (current >= 0 && peach_svg::typeOf(current) != "svg-root") {
        chain.insert(chain.begin(), current);
        current = parentOf(current);
    }
    if (current < 0) return 0;
    const peach_svg::ViewBox box =
        peach_svg::rootViewBox(peach_svg::props(current), finiteOr(layoutLane(current, peach_scene::kWidth), 0),
                               finiteOr(layoutLane(current, peach_scene::kHeight), 0));
    Mat result{box.scaleX, 0, 0, box.scaleY, box.translateX, box.translateY};
    for (int node : chain) result = multiply(result, matrixOf(peach_svg::props(node).get("matrix")));
    const double values[6] = {result.a, result.b, result.c, result.d, result.e, result.f};
    std::copy(values, values + 6, out);
    return 1;
}

// svg_client_wasm.h geometry(): query 0 length, 1 fill, 2 stroke, 3 matrix,
// 4 bounds, 5 point; the record of seven doubles it documents
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_svg_geometry(int query, int slot, double x, double y, int flags) {
    return peach_svg::queryGeometry(static_cast<peach_svg::Geometry>(query), slot, x, y, flags);
}

bool peach_svg::shapeContains(int slot, const std::string& path, double x, double y) {
    using namespace peach_svg::geo;
    auto found = shapeRegions.find(slot);
    if (found == shapeRegions.end() || found->second.path != path) {
        ShapeRegion region{path, std::nullopt};
        if (auto segments = parsePath(region.path)) region.metrics = metricsOf(pathOutline(std::move(*segments)));
        peach_svg::markShapeRegionSlot(slot);
        found = shapeRegions.insert_or_assign(slot, std::move(region)).first;
    }
    return found->second.metrics && inPath(*found->second.metrics, {x, y}, false);
}
