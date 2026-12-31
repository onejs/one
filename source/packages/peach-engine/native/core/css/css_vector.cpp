#include "css_vector.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "../style/cascade/computed_style.h"
#include "../style/style_entries.h"
#include "../style/transform_matrix.h"
#include "css_host.h"
#include "../vector/drawing_commands.h"
#include "../style/peach_core_closure_fields.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <ranges>
#include <cstring>

namespace peach_core_impl {
namespace {

using namespace peach::css;

double pathLength(std::span<const double> commands) {
  double length = 0, x = 0, y = 0, startX = 0, startY = 0;
  const auto to = [&](double nextX, double nextY) {
    length += std::hypot(nextX - x, nextY - y);
    x = nextX;
    y = nextY;
  };
  for (size_t i = 0; i + 2 <= commands.size(); i += 2 + size_t(commands[i + 1])) {
    const auto* a = commands.data() + i + 2;
    const int op = int(commands[i]);
    if (op == PEACH_VECTOR_MOVE) startX = x = a[0], startY = y = a[1];
    else if (op == PEACH_VECTOR_LINE) to(a[0], a[1]);
    else if (op == PEACH_VECTOR_CLOSE) to(startX, startY);
    else if (op == PEACH_VECTOR_CUBIC || op == PEACH_VECTOR_QUAD) {
      const bool cubic = op == PEACH_VECTOR_CUBIC;
      const double x0 = x, y0 = y;
      constexpr int steps = 64;
      for (int step = 1; step <= steps; ++step) {
        const double t = double(step) / steps, u = 1 - t;
        const auto at = [&](double from, int axis) {
          return cubic ? u * u * u * from + 3 * u * u * t * a[axis] + 3 * u * t * t * a[2 + axis] + t * t * t * a[4 + axis]
                       : u * u * from + 2 * u * t * a[axis] + t * t * a[2 + axis];
        };
        to(at(x0, 0), at(y0, 1));
      }
    }
  }
  return length;
}

void applyVectorTransform(const ComputedStyle& style, std::span<const double> geometry, double* save,
                          const VectorPresentation* live) {
  static const VectorPresentation still;
  const auto& moving = live ? *live : still;
  const auto& motion = moving.transforms;
  const auto* origin = style.entry(StyleGroup::Rare, PEACH_FIELD_transformOrigin);
  if (!origin && moving.empty() && std::ranges::none_of(style.transforms, [](const auto& value) { return bool(value); })) return;
  const auto* mode = style.entry(StyleGroup::Rare, PEACH_FIELD_transformBox);
  double x = 0, y = 0, width = geometry[1], height = geometry[2];
  if (mode && mode->value[0] != PEACH_ENUM_transformBox_view_box) {
    if (geometry.size() != 8) return;
    double inset = 0;
    if (mode->value[0] == PEACH_ENUM_transformBox_stroke_box || mode->value[0] == PEACH_ENUM_transformBox_border_box) {
      inset = geometry[7];
      if (const auto& paint = style.svgPaint; paint && paint->stroke) {
        if (paint->stroke->color[3] == 0) inset = 0;
        else if (paint->strokeWidth)
          inset = std::max(0.0, paint->strokeWidth->points +
              paint->strokeWidth->percent * std::hypot(width, height) / std::sqrt(2.0) / 100);
        else if (inset == 0) inset = 1;
      }
      inset *= 0.5;
    }
    x = geometry[3] - inset;
    y = geometry[4] - inset;
    width = geometry[5] + inset * 2;
    height = geometry[6] + inset * 2;
  }
  Records entries;
  for (size_t group = 0; group < style.transforms.size(); ++group) {
    const auto& animated = moving.animatedTransforms[group];
    const auto operations = animated.empty() ? transformEntries(style.transforms[group]) : TransformRecords(animated);
    entries.insert(entries.end(), operations.begin(), operations.end());
  }
  if (!style.transforms.back() && moving.animatedTransforms.back().empty()) {
    entries.insert(entries.end(), {
      {PEACH_FIELD_transform, PEACH_TRANSFORM_MATRIX_0, {save[1], save[2], 0, 0}},
      {PEACH_FIELD_transform, PEACH_TRANSFORM_MATRIX_1, {save[3], save[4], 0, 0}},
      {PEACH_FIELD_transform, PEACH_TRANSFORM_MATRIX_2, {0, 0, 1, 0}},
      {PEACH_FIELD_transform, PEACH_TRANSFORM_MATRIX_3, {save[5], save[6], 0, 1}},
    });
  }
  entries.insert(entries.end(), motion.begin(), motion.end());
  const auto matrix = peach_transform::operationsMatrix(std::span<const peach_style_entry>(entries), width, height);
  if (matrix[3] || matrix[7] || matrix[15] != 1) return;
  if (origin) {
    x += origin->value[0] * (origin->value[2] == 2 ? width / 100 : 1);
    y += origin->value[1] * (origin->value[3] == 2 ? height / 100 : 1);
    const auto& records = style.group(StyleGroup::Rare).entries;
    if (origin + 1 < records.data() + records.size() && origin[1].field == PEACH_FIELD_transformOrigin) {
      x += origin[1].value[1];
      y += origin[1].value[2];
    }
  }
  save[1] = matrix[0]; save[2] = matrix[1]; save[3] = matrix[4]; save[4] = matrix[5];
  save[5] = matrix[12] + x - matrix[0] * x - matrix[4] * y;
  save[6] = matrix[13] + y - matrix[1] * x - matrix[5] * y;
}

using peach_vector::ViewBox;
using Words = std::span<const double>;

struct SvgSourceNode {
  Words words;
  const Element* element;

  size_t payloadCount() const {
    if (words.size() < peach_vector::kSvgNodeHeader) return 0;
    const double raw = words[21];
    if (!std::isfinite(raw) || raw <= 0) return 0;
    const size_t maxCount = words.size() - peach_vector::kSvgNodeHeader;
    return raw >= double(maxCount) ? maxCount : size_t(raw);
  }
  Words payload() const {
    if (words.size() < peach_vector::kSvgNodeHeader) return {};
    return words.subspan(peach_vector::kSvgNodeHeader, payloadCount());
  }
  Words children() const {
    if (words.size() < peach_vector::kSvgNodeHeader) return {};
    return words.subspan(peach_vector::kSvgNodeHeader + payloadCount());
  }
};

struct PresentedStroke {
  const LengthPair* offset = nullptr;
  const double *width = nullptr, *fillOpacity = nullptr, *strokeOpacity = nullptr;
};

class SvgRenderer : private peach_vector::DrawingCommands {
 public:
  SvgRenderer(const StyleDocument& document, const std::unordered_map<uint32_t, Node>& references,
              Words source, std::vector<double>& output,
              const std::unordered_map<int, VectorPresentation>* presentations = nullptr)
      : DrawingCommands(output), document(document), references(references), source(source), presentations(presentations),
        viewport(source.size() >= peach_vector::kSvgSourceHeader
            ? ViewBox{source[1], source[2], source[3] ? source[3] : source[8], source[4] ? source[4] : source[9]}
            : ViewBox{}) {
    if (source.size() >= peach_vector::kSvgSourceHeader)
      collect(source.subspan(peach_vector::kSvgSourceHeader));
  }

  void render(const Element* root) {
    if (source.size() < peach_vector::kSvgSourceHeader) return;
    output.assign(source.begin(), source.begin() + 8);
    output[0] = 1;
    const auto* style = root ? root->computed.get() : nullptr;
    const auto mask = style ? beginMask(*style, viewport) : Mask{};
    const auto stroke = style && style->svgPaint ? presentedStroke(*style->svgPaint, presentation(*root), {}) : PresentedStroke{};
    draw(source.subspan(peach_vector::kSvgSourceHeader), viewport, false, 0, nullptr, stroke);
    finishMask(mask, viewport, 0);
  }

  void collectClips(std::unordered_map<std::string, std::string>& clips);

 private:
  const StyleDocument& document;
  const std::unordered_map<uint32_t, Node>& references;
  Words source;
  const std::unordered_map<int, VectorPresentation>* presentations;
  ViewBox viewport;

  const VectorPresentation* presentation(const Element& element) const {
    if (!presentations || presentations->empty()) return nullptr;
    const auto found = presentations->find(element.node.slot);
    return found == presentations->end() ? nullptr : &found->second;
  }
  static PresentedStroke presentedStroke(const SvgPaint& paint, const VectorPresentation* live,
                                          PresentedStroke inherited) {
    if (!live && !inherited.offset && !inherited.width && !inherited.fillOpacity && !inherited.strokeOpacity)
      return {};
    if (paint.specified & (1u << SvgPaint::StrokeDashoffset)) inherited.offset = nullptr;
    if (paint.specified & (1u << SvgPaint::StrokeWidth)) inherited.width = nullptr;
    if (paint.specified & (1u << SvgPaint::FillOpacity)) inherited.fillOpacity = nullptr;
    if (paint.specified & (1u << SvgPaint::StrokeOpacity)) inherited.strokeOpacity = nullptr;
    if (live) {
      if (live->transition) inherited.offset = &*live->transition;
      else if (live->animation) inherited.offset = &*live->animation;
      else if (live->dashOffset) inherited.offset = &*live->dashOffset;
      if (live->strokeWidth) inherited.width = &*live->strokeWidth;
      if (live->fillOpacity) inherited.fillOpacity = &*live->fillOpacity;
      if (live->strokeOpacity) inherited.strokeOpacity = &*live->strokeOpacity;
    }
    return inherited;
  }
  std::unordered_map<std::string_view, SvgSourceNode> definitions;
  std::unordered_set<const double*> active;

  template <typename Function> void visit(Words nodes, Function&& function) {
    while (nodes.size() >= peach_vector::kSvgNodeHeader) {
      const double rawSize = nodes[0];
      if (!std::isfinite(rawSize) || rawSize < double(peach_vector::kSvgNodeHeader) ||
          rawSize > double(nodes.size()))
        break;
      const size_t size = size_t(rawSize);
      const auto ref = references.find(uint32_t(nodes[1]));
      if (ref != references.end()) {
        const auto* element = document.element(ref->second);
        if (element && element->computed && element->computed->svgPaint)
          function(SvgSourceNode{nodes.first(size), element});
      }
      nodes = nodes.subspan(size);
    }
  }

  std::string_view tag(const SvgSourceNode& node) const { return document.atoms().text(node.element->tag); }
  std::string_view attr(const SvgSourceNode& node, std::string_view name) const {
    for (const auto& attr : node.element->attributes)
      if (document.atoms().text(attr.name) == name) return attr.text();
    return {};
  }
  void collect(Words nodes) {
    visit(nodes, [&](const SvgSourceNode& node) {
      if (node.element->id) definitions.try_emplace(document.atoms().text(node.element->id), node);
      collect(node.children());
    });
  }
  const SvgSourceNode* resource(std::string_view ref, std::string_view kind = {}) const {
    if (!ref.starts_with('#')) return nullptr;
    const auto entry = definitions.find(ref.substr(1));
    return entry != definitions.end() && (kind.empty() || tag(entry->second) == kind) ? &entry->second : nullptr;
  }

  void filter(const ComputedStyle& style) {
    const auto* entry = style.entry(StyleGroup::Rare, PEACH_FIELD_filter);
    if (!entry || entry->unit == PEACH_STYLE_UNSET) return;
    const auto text = peach_style_store::styleText(*entry);
    if (text.empty()) return;
    const size_t count = output.size() - 8;
    output.push_back(text.size());
    packed(text);
    output[count] = output.size() - count - 1;
  }
  static double points(const LengthPair& length, double basis) {
    return length.points + length.percent * basis / 100;
  }
  static double size(const SvgPaint& paint, SvgPaint::Geometry key, double basis, double fallback = 0) {
    return paint.geometry[key] ? points(*paint.geometry[key], basis) : fallback;
  }
  static double diagonal(const ViewBox& box) { return std::hypot(box.width, box.height) / std::sqrt(2.0); }
  static bool displayed(const ComputedStyle& style) {
    const auto* value = style.entry(StyleGroup::Box, PEACH_FIELD_display);
    return !value || value->value[0] != PEACH_ENUM_display_none;
  }
  void draw(Words nodes, ViewBox box, bool clipping, unsigned depth = 0, const SvgPaint* instance = nullptr,
            PresentedStroke stroke = {});
  void drawNode(const SvgSourceNode& node, ViewBox box, bool clipping, unsigned depth,
                const SvgPaint* instance, PresentedStroke stroke, bool referenced = false);
  void geometry(const SvgSourceNode&, const ViewBox&);
  void brush(const SvgPaint& paint, bool stroke, const ViewBox& box);
  struct Mask {
    const SvgSourceNode* node = nullptr;
    size_t position = 0;
  };
  Mask beginMask(const ComputedStyle&, const ViewBox&);
  void finishMask(Mask, const ViewBox&, unsigned depth);
  size_t effect(const SvgSourceNode&, bool clip, std::string_view mode, const ViewBox& box);
  void finishEffect(size_t, const SvgSourceNode&, bool clip, const ViewBox& box, unsigned depth);
  void foldOpacity(size_t save);
};

// group opacity over one visible paint equals that paint at the product alpha,
// so the element needs no layer in either renderer.
void SvgRenderer::foldOpacity(size_t save) {
  if (output[save + 1] != 7 || output[save + 2] >= 1) return;
  double* alpha = nullptr;
  bool clear = false;
  for (size_t at = save + 9; at < output.size(); at += 2 + size_t(output[at + 1])) {
    double* a = output.data() + at + 2;
    switch (int(output[at])) {
      case PEACH_VECTOR_SAVE:
      case PEACH_VECTOR_IMAGE:
      case PEACH_VECTOR_MASK:
      case PEACH_VECTOR_SHADER: return;
      case PEACH_VECTOR_SOLID: clear = a[3] == 0; break;
      case PEACH_VECTOR_LINEAR:
      case PEACH_VECTOR_RADIAL: clear = false; break;
      case PEACH_VECTOR_FILL:
      case PEACH_VECTOR_STROKE: {
        const bool fill = int(output[at]) == PEACH_VECTOR_FILL;
        double* paint = fill ? a + 1 : a + 4;
        if (clear || *paint == 0 || (!fill && a[0] == 0)) break;
        if (alpha) return;
        alpha = paint;
        break;
      }
      default: break;
    }
  }
  if (!alpha) return;
  *alpha *= output[save + 2];
  output[save + 2] = 1;
}

void SvgRenderer::geometry(const SvgSourceNode& node, const ViewBox& box) {
  const auto kind = tag(node);
  const auto& paint = *node.element->computed->svgPaint;
  const auto x = [&](SvgPaint::Geometry key, double fallback = 0) { return size(paint, key, box.width, fallback); };
  const auto y = [&](SvgPaint::Geometry key, double fallback = 0) { return size(paint, key, box.height, fallback); };
  if (kind == "rect") {
    rectangle(x(SvgPaint::X), y(SvgPaint::Y), x(SvgPaint::Width), y(SvgPaint::Height),
              x(SvgPaint::Rx, x(SvgPaint::Ry)), y(SvgPaint::Ry, y(SvgPaint::Rx)));
  } else if (kind == "circle" || kind == "ellipse") {
    const double r = size(paint, SvgPaint::R, diagonal(box));
    ellipse(x(SvgPaint::Cx), y(SvgPaint::Cy),
            kind == "circle" ? r : x(SvgPaint::Rx, x(SvgPaint::Ry)),
            kind == "circle" ? r : y(SvgPaint::Ry, y(SvgPaint::Rx)), true);
  } else if (kind == "line") {
    emit(PEACH_VECTOR_BEGIN);
    emit(PEACH_VECTOR_MOVE, {x(SvgPaint::X1), y(SvgPaint::Y1)});
    emit(PEACH_VECTOR_LINE, {x(SvgPaint::X2), y(SvgPaint::Y2)});
  } else if ((kind == "path" || kind == "polyline" || kind == "polygon") && !node.words[20] && !node.payload().empty()) {
    emit(PEACH_VECTOR_BEGIN);
    output.insert(output.end(), node.payload().begin(), node.payload().end());
  }
}

void SvgRenderer::brush(const SvgPaint& paint, bool stroke, const ViewBox& box) {
  const auto* gradient = resource(stroke ? paint.strokeResource : paint.fillResource);
  const auto& value = stroke ? paint.stroke : paint.fill;
  const auto kind = gradient ? tag(*gradient) : std::string_view{};
  const bool radial = kind == "radialGradient";
  if (radial || kind == "linearGradient") {
    const auto& values = *gradient->element->computed->svgPaint;
    const bool user = attr(*gradient, "gradientUnits") == "userSpaceOnUse";
    const double width = user ? box.width : 1, height = user ? box.height : 1;
    const double radiusBasis = user ? diagonal(box) : 1;
    const double radius = size(values, SvgPaint::R, radiusBasis, radiusBasis * .5);
    size_t start;
    if (radial) {
      const double cx = size(values, SvgPaint::Cx, width, width * .5);
      const double cy = size(values, SvgPaint::Cy, height, height * .5);
      start = emit(PEACH_VECTOR_RADIAL, {double(user), size(values, SvgPaint::Fx, width, cx),
          size(values, SvgPaint::Fy, height, cy), cx, cy,
          size(values, SvgPaint::Fr, radiusBasis), radius});
    } else {
      start = emit(PEACH_VECTOR_LINEAR, {double(user), size(values, SvgPaint::X1, width),
          size(values, SvgPaint::Y1, height), size(values, SvgPaint::X2, width, width),
          size(values, SvgPaint::Y2, height)});
    }
    output.insert(output.end(), gradient->words.begin() + 8, gradient->words.begin() + 14);
    const size_t stopCount = output.size();
    output.push_back(0);
    double offset = 0;
    visit(gradient->children(), [&](const SvgSourceNode& stop) {
      if (tag(stop) != "stop") return;
      const auto& style = *stop.element->computed->svgPaint;
      offset = std::clamp(size(style, SvgPaint::Offset, 1), offset, 1.0);
      const auto& color = style.stopColor;
      output.insert(output.end(), {offset, color[0], color[1], color[2], color[3] * style.stopOpacity});
      ++output[stopCount];
    });
    if (output[stopCount]) {
      if (radial && radius == 0) {
        const auto last = output.size() - 4;
        const Color color{output[last], output[last + 1], output[last + 2], output[last + 3]};
        output.resize(start);
        emit(PEACH_VECTOR_SOLID, {color[0], color[1], color[2], color[3]});
      } else {
        finish(start);
      }
      return;
    }
    output.resize(start);
  }
  const Color color = value ? value->color : Color{0, 0, 0, stroke ? 0.0 : 1.0};
  emit(PEACH_VECTOR_SOLID, {color[0], color[1], color[2], color[3]});
}

SvgRenderer::Mask SvgRenderer::beginMask(const ComputedStyle& style, const ViewBox& box) {
  if (!style.paint || active.size() >= 64) return {};
  const auto* mask = resource(style.paint->fragmentMask(), "mask");
  if (!mask || !active.insert(mask->words.data()).second) return {};
  const auto& modes = style.paint->mask[ComputedPaint::MaskMode];
  return {mask, effect(*mask, false, modes.size() == 1 ? modes.front() : std::string_view{}, box)};
}

void SvgRenderer::finishMask(Mask mask, const ViewBox& box, unsigned depth) {
  if (!mask.node) return;
  finishEffect(mask.position, *mask.node, false, box, depth);
  active.erase(mask.node->words.data());
}

size_t SvgRenderer::effect(const SvgSourceNode& def, bool clip, std::string_view mode, const ViewBox& box) {
  const auto& paint = *def.element->computed->svgPaint;
  const bool object = !clip && attr(def, "maskUnits") != "userSpaceOnUse";
  const bool content = attr(def, clip ? "clipPathUnits" : "maskContentUnits") == "objectBoundingBox";
  const double w = object ? 1 : box.width, h = object ? 1 : box.height;
  const auto start = output.size();
  emit(PEACH_VECTOR_MASK, {double(clip || mode == "alpha" || (mode != "luminance" && paint.alphaMask.value_or(false))),
    double(clip ? peach_vector::kUnboundedRegion : object ? peach_vector::kObjectRegion : peach_vector::kUserRegion),
    double(content ? (clip ? peach_vector::kTransformedObjectContent : peach_vector::kObjectContent) : peach_vector::kUserContent),
    size(paint, SvgPaint::X, w, -.1 * w), size(paint, SvgPaint::Y, h, -.1 * h),
    size(paint, SvgPaint::Width, w, 1.2 * w), size(paint, SvgPaint::Height, h, 1.2 * h), 0});
  return start;
}

void SvgRenderer::finishEffect(size_t start, const SvgSourceNode& def, bool clip, const ViewBox& box, unsigned depth) {
  output[start + 9] = output.size() - start - 10;
  const auto content = int(output[start + 4]);
  const auto matrix = def.words.subspan(2, 6);
  if (content == peach_vector::kTransformedObjectContent) output.insert(output.end(), matrix.begin(), matrix.end());
  else save(1, matrix);
  draw(def.children(), content ? ViewBox{0, 0, 1, 1} : box, clip, depth + 1);
  if (content != peach_vector::kTransformedObjectContent) emit(PEACH_VECTOR_RESTORE);
  output[start + 1] = output.size() - start - 2;
}

void SvgRenderer::draw(Words nodes, ViewBox box, bool clipping, unsigned depth, const SvgPaint* instance,
                       PresentedStroke stroke) {
  visit(nodes, [&](const SvgSourceNode& node) { drawNode(node, box, clipping, depth, instance, stroke); });
}

void SvgRenderer::drawNode(const SvgSourceNode& node, ViewBox box, bool clipping, unsigned depth,
                           const SvgPaint* instance, PresentedStroke inherited, bool referenced) {
  if (depth >= 64 || output.size() >= 2 * 1024 * 1024) return;
  const auto kind = tag(node);
  const auto& style = *node.element->computed;
  if (!displayed(style) || kind == "defs" || kind == "linearGradient" || kind == "radialGradient" ||
      kind == "stop" || (kind == "symbol" && !referenced) ||
      kind == "clipPath" || kind == "mask" || (clipping && (kind == "image" || kind == "g"))) return;
  const auto* live = presentation(*node.element);
  std::optional<SvgPaint> clonePaint;
  if (instance || (live && live->color)) {
    auto& clone = clonePaint.emplace(*style.svgPaint);
    const auto inherit = [&](SvgPaint::Inherited property, auto... members) {
      if (instance && !(clone.specified & (1u << property))) ((clone.*members = instance->*members), ...);
    };
    inherit(SvgPaint::Fill, &SvgPaint::fill, &SvgPaint::fillResource);
    inherit(SvgPaint::Stroke, &SvgPaint::stroke, &SvgPaint::strokeResource);
    inherit(SvgPaint::StrokeWidth, &SvgPaint::strokeWidth);
    inherit(SvgPaint::StrokeDasharray, &SvgPaint::dashes);
    inherit(SvgPaint::StrokeDashoffset, &SvgPaint::dashOffset);
    inherit(SvgPaint::FillOpacity, &SvgPaint::fillOpacity);
    inherit(SvgPaint::StrokeOpacity, &SvgPaint::strokeOpacity);
    inherit(SvgPaint::StrokeLinecap, &SvgPaint::lineCap);
    inherit(SvgPaint::StrokeLinejoin, &SvgPaint::lineJoin);
    inherit(SvgPaint::StrokeMiterlimit, &SvgPaint::miterLimit);
    inherit(SvgPaint::FillRule, &SvgPaint::evenOddFill);
    inherit(SvgPaint::ClipRule, &SvgPaint::evenOddClip);
    inherit(SvgPaint::Visibility, &SvgPaint::hidden);
    if (instance && !style.declaresColor) clone.color = instance->color;
    if (live && live->color) clone.color = *live->color;
    for (auto* value : {&clone.fill, &clone.stroke}) {
      uint32_t reads = 0;
      if (*value && !(*value)->currentColorExpression.empty())
        (*value)->color = resolveColor((*value)->currentColorExpression, clone.color, clone.dark, reads).value_or(clone.color);
    }
  }
  const auto* shadow = clonePaint ? &*clonePaint : nullptr;
  const auto& paint = shadow ? *shadow : *style.svgPaint;
  const auto stroke = presentedStroke(paint, live, inherited);

  const double x = size(paint, SvgPaint::X, box.width), y = size(paint, SvgPaint::Y, box.height);
  const bool nested = kind == "svg" || kind == "symbol";
  double width = size(paint, SvgPaint::Width, box.width, nested ? box.width : 0);
  double height = size(paint, SvgPaint::Height, box.height, nested ? box.height : 0);
  if (nested && referenced) {
    width = size(*instance, SvgPaint::Width, box.width, width);
    height = size(*instance, SvgPaint::Height, box.height, height);
  }
  if (nested && (width <= 0 || height <= 0)) return;
  const auto* opacity = style.entry(StyleGroup::Paint, PEACH_FIELD_opacity);
  const auto* overflow = style.entry(StyleGroup::Box, PEACH_FIELD_overflow);
  const bool rect = kind == "rect" || kind == "image";
  const auto start = output.size();
  const auto alpha = live && live->opacity ? *live->opacity :
      live && live->animatedOpacity ? *live->animatedOpacity : opacity ? opacity->value[0] : 1;
  save(clipping ? 1 : alpha, node.words.subspan(2, 6));
  const double strokeWidth = std::max(0.0,
      stroke.width ? *stroke.width : paint.strokeWidth ? points(*paint.strokeWidth, diagonal(box)) : 1);
  const double basis[] = {0, box.width, box.height, x, y, std::max(0.0, width), std::max(0.0, height),
      (paint.stroke && paint.stroke->color[3]) || !paint.strokeResource.empty() ? strokeWidth : 0};
  applyVectorTransform(style, std::span(basis, rect ? 8 : 3), output.data() + start + 2, live);
  if (!clipping) filter(style);

  const auto& clip = style.clipPath.value_or("");
  const auto mask = clipping ? Mask{} : beginMask(style, box);

  std::vector<std::pair<size_t, const SvgSourceNode*>> clips;
  auto* clipNode = resource(clip, "clipPath");
  while (clipNode && active.size() < 64 && active.insert(clipNode->words.data()).second) {
    clips.emplace_back(effect(*clipNode, true, {}, box), clipNode);
    clipNode = resource(clipNode->element->computed->clipPath.value_or(""), "clipPath");
  }
  if (clipNode) {
    for (const auto& [position, def] : clips) active.erase(def->words.data());
    if (mask.node) active.erase(mask.node->words.data());
    output.resize(start);
    return;
  }
  const bool basic = !clip.empty() && !clip.starts_with('#');
  const std::string_view shape = basic ? std::string_view(clip)
      : nested && !mask.node && clips.empty() && (!overflow || overflow->value[0] != PEACH_ENUM_overflow_visible)
        ? std::string_view("4 b") : std::string_view{};
  const auto shapeStart = shape.empty() ? 0 : basicClip(shape, nested ? ViewBox{x, y, width, height} : box);

  if (nested) {
    const double header[]{1, node.words[14], node.words[15], node.words[16], node.words[17],
                          node.words[18], node.words[19], 0};
    const auto frame = peach_vector::viewport(header, width, height);
    emit(PEACH_VECTOR_SAVE, {1, frame.width, 0, 0, frame.height, x + frame.x, y + frame.y});
    draw(node.children(), header[3] && header[4] ? ViewBox{header[1], header[2], header[3], header[4]}
                                               : ViewBox{0, 0, width, height}, clipping, depth + 1, shadow, stroke);
    emit(PEACH_VECTOR_RESTORE);
  } else if (kind == "g") {
    draw(node.children(), box, clipping, depth + 1, shadow, stroke);
  } else if (kind == "use") {
    const auto href = attr(node, "href");
    const auto* target = resource(href.empty() ? attr(node, "xlinkHref") : href);
    if (target && active.insert(target->words.data()).second) {
      emit(PEACH_VECTOR_SAVE, {1, 1, 0, 0, 1, x, y});
      drawNode(*target, box, clipping, depth + 1, &paint, stroke, true);
      emit(PEACH_VECTOR_RESTORE);
      active.erase(target->words.data());
    }
  } else if (!paint.hidden) {
    if (kind == "image" && width > 0 && height > 0 && node.words[20]) {
      emit(PEACH_VECTOR_IMAGE, {x, y, width, height, node.words[18], node.words[19], node.words[20]});
      output[output.size() - 8] += node.payload().size();
      output.insert(output.end(), node.payload().begin(), node.payload().end());
    } else {
      const auto start = output.size();
      geometry(node, box);
      if (output.size() != start) {
        double dashScale = 1;
        if (const auto text = attr(node, "pathLength"); !clipping && !text.empty())
          if (const double authored = std::strtod(std::string(text).c_str(), nullptr); authored > 0)
            dashScale = pathLength(std::span(output).subspan(start)) / authored;
        if (clipping) emit(PEACH_VECTOR_SOLID, {0, 0, 0, 1});
        else brush(paint, false, box);
        emit(PEACH_VECTOR_FILL, {double(clipping ? paint.evenOddClip : paint.evenOddFill),
                                clipping ? 1 : stroke.fillOpacity ? *stroke.fillOpacity : paint.fillOpacity.value_or(1)});
        if (!clipping && strokeWidth > 0 && ((paint.stroke && paint.stroke->color[3]) || !paint.strokeResource.empty())) {
          brush(paint, true, box);
          const auto diag = diagonal(box);
          const auto record = output.size();
          const auto dashOffset = stroke.offset ? points(*stroke.offset, diag) : paint.dashOffset ? points(*paint.dashOffset, diag) : 0;
          emit(PEACH_VECTOR_STROKE, {strokeWidth, double(paint.lineCap), double(paint.lineJoin), paint.miterLimit,
                                    stroke.strokeOpacity ? *stroke.strokeOpacity : paint.strokeOpacity.value_or(1), dashOffset * dashScale});
          if (paint.dashes && std::ranges::any_of(*paint.dashes, [&](const auto& dash) { return points(dash, diag) > 0; })) {
            const auto& dashes = *paint.dashes;
            for (size_t index = 0; index < dashes.size() * (1 + dashes.size() % 2); ++index)
              output.push_back(std::max(0.0, points(dashes[index % dashes.size()], diag)) * dashScale);
            output[record + 1] = output.size() - record - 2;
          }
        }
      }
    }
  }
  if (shapeStart) finishClip(shapeStart, shape);
  for (const auto& [position, def] : clips | std::views::reverse) {
    finishEffect(position, *def, true, box, depth);
    active.erase(def->words.data());
  }
  finishMask(mask, box, depth);
  foldOpacity(start);
  emit(PEACH_VECTOR_RESTORE);
}

void SvgRenderer::collectClips(std::unordered_map<std::string, std::string>& clips) {
  using Matrix = std::array<double, 6>;
  const auto matrixText = [](std::string& text, double value) {
    text += ' ';
    text += cssNumber(value);
  };
  for (const auto& [id, def] : definitions) {
    if (tag(def) != "clipPath" || id.empty() || clips.contains(std::string(id))) continue;
    const auto& style = *def.element->computed;
    if (style.clipPath && !style.clipPath->empty()) continue;
    const bool object = attr(def, "clipPathUnits") == "objectBoundingBox";
    output.clear();
    draw(def.children(), object ? ViewBox{0, 0, 1, 1} : viewport, true);
    std::string text = object ? "0 v 1" : "0 v 0";
    for (const auto v : def.words.subspan(2, 6)) matrixText(text, v);
    std::vector<Matrix> matrices{{1, 0, 0, 1, 0, 0}};
    std::string path;
    for (Words words = output; words.size() >= 2;) {
      const int op = int(words[0]);
      const double rawArgCount = words[1];
      if (!std::isfinite(rawArgCount) || rawArgCount < 0 || rawArgCount > double(words.size() - 2))
        break;
      const auto args = words.subspan(2, size_t(rawArgCount));
      words = words.subspan(2 + args.size());
      const auto& matrix = matrices.back();
      if (op == PEACH_VECTOR_SAVE) {
        if (args.size() < 7) break;
        const auto [a, b, c, d, e, f] = matrix;
        matrices.push_back({a * args[1] + c * args[2], b * args[1] + d * args[2],
                            a * args[3] + c * args[4], b * args[3] + d * args[4],
                            a * args[5] + c * args[6] + e, b * args[5] + d * args[6] + f});
      } else if (op == PEACH_VECTOR_RESTORE) {
        if (matrices.size() > 1) matrices.pop_back();
      } else if (op == PEACH_VECTOR_MASK) {
        text.clear();
        break;
      } else if (op == PEACH_VECTOR_BEGIN) path.clear();
      else if (op == PEACH_VECTOR_FILL) {
        if (args.empty()) break;
        text += args[0] ? "\n1" : "\n0";
        text += path;
      } else if (op >= PEACH_VECTOR_MOVE && op <= PEACH_VECTOR_CLOSE) {
        matrixText(path, op - PEACH_VECTOR_MOVE);
        for (size_t i = 0; i + 1 < args.size(); i += 2) {
          matrixText(path, matrix[0] * args[i] + matrix[2] * args[i + 1] + matrix[4]);
          matrixText(path, matrix[1] * args[i] + matrix[3] * args[i + 1] + matrix[5]);
        }
      }
    }
    if (!text.empty() && text.size() <= 65536) clips.try_emplace(std::string(id), std::move(text));
  }
}

}  // namespace

void CssVectors::adopt(int slot, uint32_t reference, Node node, bool shape) {
  const auto existing = references_.find(reference);
  if (existing != references_.end() && existing->second != node) return;
  bySlot_.insert_or_assign(slot, reference);
  references_.insert_or_assign(reference, node);
  if (shape) shapes_.insert(slot);
}

void CssVectors::place(uint32_t reference, uint32_t parent, uint32_t order) {
  const auto node = references_.find(reference);
  if (node == references_.end() || !isShape(node->second.slot) || !references_.contains(parent)) return;
  const Place next{parent, order};
  auto [placement, added] = places_.try_emplace(reference, next);
  if (!added) {
    if (placement->second == next) return;
    removeChild(reference, placement->second);
    placement->second = next;
  }
  children_[parent].emplace(order, reference);
  dirtyParents_.insert(parent);
}

void CssVectors::removeChild(uint32_t reference, const Place& placement) {
  const auto siblings = children_.find(placement.parent);
  if (siblings == children_.end()) return;
  siblings->second.erase({placement.order, reference});
  if (siblings->second.empty()) children_.erase(siblings);
  dirtyParents_.insert(placement.parent);
}

void CssVectors::bindChildren(StyleDocument& document) {
  if (dirtyParents_.empty()) return;
  std::vector<Node> linked;
  for (const auto parent : dirtyParents_) {
    const auto node = references_.find(parent);
    if (node == references_.end()) continue;
    linked.clear();
    if (const auto children = children_.find(parent); children != children_.end())
      for (const auto& [order, reference] : children->second)
        if (const auto child = references_.find(reference); child != references_.end())
          linked.push_back(child->second);
    document.children(node->second, linked, false);
  }
  dirtyParents_.clear();
}

void CssVectors::retire(int slot) {
  if (!bySlot_.empty()) {
    if (auto found = bySlot_.find(slot); found != bySlot_.end()) {
      if (auto place = places_.find(found->second); place != places_.end()) {
        removeChild(found->second, place->second);
        places_.erase(place);
      }
      references_.erase(found->second);
      bySlot_.erase(found);
    }
  }
  if (!shapes_.empty()) shapes_.erase(slot);
  if (!presentations_.empty()) presentations_.erase(slot);
  if (!records_.empty()) clipsDirty_ |= records_.erase(slot) != 0;
  if (!clips_.empty()) clips_.erase(slot);
  if (!dirty_.empty()) dirty_.erase(slot);
}

void CssVectors::set(int slot, std::span<const uint8_t> bytes) {
  const size_t count = bytes.size() / sizeof(double);
  auto& authored = records_[slot];
  if (authored.size() == count && (!count || std::memcmp(authored.data(), bytes.data(), bytes.size()) == 0)) return;
  authored.resize(count);
  if (count) std::memcpy(authored.data(), bytes.data(), bytes.size());
  clipsDirty_ = true;
  dirty_.insert(slot);
}

std::optional<std::pair<double, double>> CssVectors::intrinsicSize(int slot) const {
  const auto found = records_.find(slot);
  if (found == records_.end() || found->second.size() < 8) return {};
  const auto& words = found->second;
  if (words[3] <= 0 || words[4] <= 0) return {};
  return std::pair{words[3], words[4]};
}

void CssVectors::setAnimatedDashOffset(int slot, const std::optional<LengthPair>& offset,
                                       std::optional<LengthPair> VectorPresentation::* channel) {
  if (!bySlot_.contains(slot)) return;
  if (!offset && !presentations_.contains(slot)) return;
  auto& live = presentations_[slot];
  if (live.*channel == offset) return;
  live.*channel = offset;
  invalidatePresentation(slot, live);
}

void CssVectors::setAnimatedColor(int slot, const std::optional<Color>& color) {
  if (!bySlot_.contains(slot) || (!color && !presentations_.contains(slot))) return;
  auto& live = presentations_[slot];
  if (live.color == color) return;
  live.color = color;
  invalidatePresentation(slot, live);
}

void CssVectors::setAnimatedOpacity(int slot, std::optional<double> opacity) {
  if (!opacity && !presentations_.contains(slot)) return;
  auto& live = presentations_[slot];
  if (live.animatedOpacity == opacity) return;
  live.animatedOpacity = opacity;
  invalidatePresentation(slot, live);
}

void CssVectors::setAnimatedTransforms(int slot,
    const std::array<std::optional<TransformRecords>, kTransformProperties.size()>& groups) {
  if (!presentations_.contains(slot) && std::ranges::none_of(groups, [](const auto& group) { return bool(group); })) return;
  auto& live = presentations_[slot];
  for (size_t group = 0; group < groups.size(); ++group) {
    const auto next = groups[group].value_or(TransformRecords{});
    live.animatedTransforms[group].assign(next.begin(), next.end());
  }
  invalidatePresentation(slot, live);
}

bool CssVectors::setMotion(int slot, uint32_t channel, uint32_t unit, std::optional<double> value) {
  if (!isShape(slot) || (!value && !presentations_.contains(slot))) return false;
  auto& live = presentations_[slot];
  if (channel < 128) {
    auto& list = live.transforms;
    auto at = std::ranges::lower_bound(list, channel, {}, &peach_style_entry::field);
    if (at != list.end() && at->field == channel) {
      if (!value) list.erase(at);
      else {
        if (at->unit == unit && at->value[0] == *value) return false;
        at->unit = unit;
        at->value[0] = *value;
      }
    } else if (value) list.insert(at, {channel, unit, {*value, 0, 0, 0}});
  } else {
    const auto opacity = [&]() -> std::optional<double> {
      return value ? std::optional(std::clamp(*value, 0.0, 1.0)) : std::nullopt;
    };
    switch (channel) {
      case 128: live.opacity = opacity(); break;
      case 129: live.dashOffset = value ? std::optional(LengthPair{*value, 0, false}) : std::nullopt; break;
      case 130: live.strokeWidth = value; break;
      case 131: live.fillOpacity = opacity(); break;
      case 132: live.strokeOpacity = opacity(); break;
    }
  }
  invalidatePresentation(slot, live);
  return true;
}

void CssVectors::invalidatePresentation(int slot, const VectorPresentation& live) {
  if (live.empty()) presentations_.erase(slot);
  auto reference = bySlot_.at(slot);
  size_t steps = 0;
  for (auto parent = places_.find(reference); parent != places_.end() && steps < places_.size();
       parent = places_.find(reference), ++steps)
    reference = parent->second.parent;
  if (const auto root = references_.find(reference); root != references_.end() && records_.contains(root->second.slot))
    dirty_.insert(root->second.slot);
}

void CssVectors::setClip(int slot, const ComputedStyle& style) {
  if (!style.clipPath || !style.clipPath->starts_with('#')) {
    clips_.erase(slot);
    return;
  }
  const auto* entry = style.entry(StyleGroup::Rare, PEACH_FIELD_clipPath);
  const auto text = entry ? peach_style_store::styleText(*entry) : std::string_view{};
  const auto prefix = text.ends_with(*style.clipPath) ? text.substr(0, text.size() - style.clipPath->size()) : text;
  auto& clip = clips_[slot];
  const auto fragment = std::string_view(*style.clipPath).substr(1);
  if (clip.fragment == fragment && clip.prefix == prefix) return;
  clip.fragment = fragment;
  clip.prefix = prefix;
  clip.rendered.reset();
  clipsDirty_ = true;
}

void CssVectors::resolveClips(CssHost& host, const StyleDocument& document, bool& layout, bool& transform) {
  if (!std::exchange(clipsDirty_, false) || clips_.empty()) return;
  std::unordered_map<std::string, std::string> definitions;
  std::vector<double> temporary;
  for (const auto& [slot, words] : records_)
    if (!words.empty()) SvgRenderer(document, references_, words, temporary).collectClips(definitions);
  for (auto& [slot, clip] : clips_) {
    std::string resolved = clip.prefix;
    const auto geometry = definitions.find(clip.fragment);
    if (geometry != definitions.end()) resolved += geometry->second;
    else if (!resolved.empty() && resolved.back() == '\n') resolved.pop_back();
    if (clip.rendered == resolved) continue;
    const auto entries = resolved.empty()
        ? Records{{PEACH_FIELD_clipPath, PEACH_STYLE_UNSET, {}}}
        : textRecord(PEACH_FIELD_clipPath, resolved);
    host.apply(slot, entries, layout, transform);
    clip.rendered = std::move(resolved);
  }
}

void CssVectors::apply(CssHost& host, const StyleDocument& document, bool& layout, bool& transform) {
  resolveClips(host, document, layout, transform);
  std::vector<double> resolved;
  for (const int slot : dirty_) {
    const auto found = records_.find(slot);
    if (found == records_.end()) continue;
    const auto& words = found->second;
    resolved.clear();
    if (!words.empty()) {
      const auto* root = document.elementAt(slot);
      SvgRenderer(document, references_, words, resolved, &presentations_).render(root);
    }
    host.setVector(slot, resolved);
  }
  dirty_.clear();
}

}  // namespace peach_core_impl
#endif
