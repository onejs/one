#pragma once

#include "dom_source.h"
#include "glyph-outline.h"
#include "../../native/text/font_policy.h"
#include "../../native/core/style/color_parse.h"
#include <functional>
#include <unordered_set>

namespace peach_vector::svg {
template<class Host>
class PropRenderer : private DrawingCommands {
  using Value = typename Host::Value;
  using Box = peach_vector::ViewBox;
  using Color = std::array<double, 4>;
  static constexpr size_t none = size_t(-1);

  struct Node {
    std::string kind;
    Value props;
    size_t parent;
    std::vector<size_t> children;
  };
  // references inherit from the use site; definitions inherit from their authored ancestors.
  struct Scope { size_t index = none; bool authored = false; };
  struct Layer { size_t node; Scope parent; };
  enum class Group { normal, viewport, effect };

  Host& host;
  PathCommands& paths;
  std::string& error;
  std::vector<Node> nodes;
  std::unordered_map<std::string, size_t> definitions;
  std::unordered_set<size_t> activeEffects, activeUses;
  std::vector<Layer> layers;
  std::vector<std::function<void()>> pending;
  double dark = 0;
  bool hasPatterns = false;

  bool failed() const { return !error.empty() || host.failed(); }
  bool missing(Value v) { return host.isNull(v) || host.isUndefined(v); }
  std::string str(Value v) { return text(host, v); }
  bool is(Value v, std::string_view literal) { return host.isString(v) && host.string(v) == literal; }

  Value inherited(Scope scope, const char* key) {
    while (scope.index != none && !failed()) {
      const auto index = scope.authored ? scope.index : layers[scope.index].node;
      const auto& node = nodes[index];
      const auto v = node.props[key];
      if (!host.isUndefined(v)) return v;
      scope = scope.authored ? Scope{node.parent, true} : layers[scope.index].parent;
    }
    return host.undefined();
  }

  void collect(Value props, Value list) {
    nodes.push_back({"g", props, none, {}});
    struct Frame { size_t node; Value list; uint32_t index, size; };
    std::vector<Frame> stack{{0, list, 0, host.arrayLength(list)}};
    while (!stack.empty() && !failed()) {
      auto& frame = stack.back();
      if (frame.index == frame.size) { stack.pop_back(); continue; }
      const auto child = frame.list[frame.index++];
      const auto props = child["props"];
      const auto index = nodes.size(), parent = frame.node;
      nodes[parent].children.push_back(index);
      nodes.push_back({str(child["kind"]), props, parent, {}});
      if (nodes.back().kind == "pattern") hasPatterns = true;
      const auto id = props["id"];
      if (host.isString(id)) definitions.try_emplace(str(id), index);
      const auto children = child["children"];
      const auto size = host.arrayLength(children);
      if (size == 0) continue;
      if (std::any_of(stack.begin(), stack.end(), [&](auto& ancestor) { return ancestor.list == children; })) {
        error = "cyclic vector children";
        return;
      }
      stack.push_back({index, children, 0, size});
    }
  }

  static std::string fragment(std::string_view ref) {
    if (!ref.starts_with("url(#") || !ref.ends_with(')') || ref.size() <= 6 ||
        ref.find_first_of("\r\n") != ref.npos || ref.find("\xe2\x80\xa8") != ref.npos ||
        ref.find("\xe2\x80\xa9") != ref.npos) return {};
    return std::string(ref.substr(5, ref.size() - 6));
  }
  size_t resource(Value v, std::string_view kind) {
    const auto id = fragment(str(v));
    const auto it = definitions.find(id);
    return !id.empty() && it != definitions.end() && nodes[it->second].kind == kind ? it->second : none;
  }

  double scalar(Value v, double fallback = 0) {
    double n = fallback;
    if (host.isNumber(v)) n = host.number(v);
    else if (host.isString(v)) {
      const auto normalized = spaces(str(v));
      const auto token = trim(normalized);
      size_t i = !token.empty() && (token.front() == '+' || token.front() == '-');
      const auto digits = [&] {
        const auto start = i;
        while (i < token.size() && token[i] >= '0' && token[i] <= '9') ++i;
        return i != start;
      };
      const bool integer = digits();
      bool fraction = false;
      if (i < token.size() && token[i] == '.') { ++i; fraction = digits(); }
      if (!integer && !fraction) n = NAN;
      else {
        if (i < token.size() && (token[i] == 'e' || token[i] == 'E')) {
          const auto start = i++;
          if (i < token.size() && (token[i] == '+' || token[i] == '-')) ++i;
          if (!digits()) i = start;
        }
        n = std::strtod(std::string(token.substr(0, i)).c_str(), nullptr);
      }
    }
    if (!std::isfinite(n) && error.empty()) error = "vector length must be finite";
    return n;
  }
  double length(Value v, double basis, double fallback = 0) {
    const double n = scalar(v, fallback);
    return host.isString(v) && str(v).ends_with('%') ? n * basis / 100 : n;
  }
  Matrix matrix(Value v) {
    return readTransform(host, v, false, error).value_or(identity);
  }
  Color color(Value v) {
    if (missing(v) || is(v, "black")) return {0, 0, 0, 1};
    if (host.object(v) && host.hasProperty(v, "dynamic")) {
      const auto traits = v["dynamic"];
      if (!host.object(traits)) {
        error = "vector dynamic colors require light and dark values";
        return {};
      }
      if (!missing(traits["highContrastLight"]) || !missing(traits["highContrastDark"])) {
        error = "high-contrast dynamic colors require a core contrast value";
        return {};
      }
      v = traits[dark ? "dark" : "light"];
    }
    if (host.object(v) && host.hasProperty(v, "semantic")) {
      const auto channels = host.semantic(v, dark);
      if (host.failed()) return {};
      if (!missing(channels))
        return {host.number(channels[0]), host.number(channels[1]), host.number(channels[2]), host.number(channels[3])};
    }
    const double n = host.isNumber(v) ? peach_style_store::normalizeReactColor(host.number(v))
        : host.isString(v) ? peach_style_store::normalizeReactColor(str(v)) : NAN;
    if (!std::isfinite(n)) { error = "unsupported vector color " + host.describe(v); return {}; }
    const auto packed = uint32_t(n);
    return {double(packed >> 24) / 255, double((packed >> 16) & 255) / 255,
        double((packed >> 8) & 255) / 255, double(packed & 255) / 255};
  }

  bool brush(Value v, Scope scope, Box box) {
    if (is(v, "none")) return false;
    if (is(v, "currentColor")) v = inherited(scope, "color");
    const auto id = fragment(str(v));
    if (id.empty()) {
      const auto c = color(v);
      emit(PEACH_VECTOR_SOLID, {c[0], c[1], c[2], c[3]});
      return true;
    }
    const auto it = definitions.find(id);
    const bool radial = it != definitions.end() && nodes[it->second].kind == "radialGradient";
    if (!radial && (it == definitions.end() || nodes[it->second].kind != "linearGradient")) {
      error = "unsupported vector brush " + id;
      return false;
    }
    const auto& def = nodes[it->second];
    std::vector<std::array<double, 5>> stops;
    for (auto i : def.children) {
      const auto& stop = nodes[i];
      if (stop.kind != "stop") continue;
      const auto p = stop.props;
      const double offset = std::clamp(length(p["offset"], 1), 0., 1.);
      const auto c = color(p["stopColor"]);
      stops.push_back({offset, c[0], c[1], c[2], c[3] * scalar(p["stopOpacity"], 1)});
      if (failed()) return false;
    }
    if (stops.empty()) return false;
    std::stable_sort(stops.begin(), stops.end(), [](auto& a, auto& b) { return a[0] < b[0]; });
    const auto p = def.props;
    const bool user = is(p["gradientUnits"], "userSpaceOnUse");
    const double w = user ? box.width : 1, h = user ? box.height : 1;
    size_t at;
    if (radial) {
      const double cx = length(p["cx"], w, w / 2), cy = length(p["cy"], h, h / 2);
      const double basis = std::hypot(w, h) / std::sqrt(2.);
      at = emit(PEACH_VECTOR_RADIAL, {double(user), length(p["fx"], w, cx),
          length(p["fy"], h, cy), cx, cy, length(p["fr"], basis), length(p["r"], basis, basis / 2)});
    } else {
      at = emit(PEACH_VECTOR_LINEAR, {double(user), length(p["x1"], w), length(p["y1"], h),
          length(p["x2"], w, w), length(p["y2"], h)});
    }
    const auto m = matrix(p["gradientTransform"]);
    output.insert(output.end(), m.begin(), m.end());
    output.push_back(double(stops.size()));
    for (auto& stop : stops) output.insert(output.end(), stop.begin(), stop.end());
    finish(at);
    return true;
  }

  bool path(const std::string& data) {
    if (data.empty()) return false;
    const auto commands = paths.get(data);
    if (!commands) { error = "unexpanded vector path command"; return false; }
    emit(PEACH_VECTOR_BEGIN);
    output.insert(output.end(), commands->begin(), commands->end());
    return true;
  }

  bool geometry(const Node& node, Scope scope, Box box) {
    const auto p = node.props;
    const auto x = [&](const char* key) { return length(p[key], box.width); };
    const auto y = [&](const char* key) { return length(p[key], box.height); };
    const auto& kind = node.kind;
    if (kind == "path") return path(str(p["d"]));
    if (kind == "line") {
      emit(PEACH_VECTOR_BEGIN);
      emit(PEACH_VECTOR_MOVE, {x("x1"), y("y1")});
      emit(PEACH_VECTOR_LINE, {x("x2"), y("y2")});
      return true;
    }
    if (kind == "rect") {
      const auto rx = p["rx"], ry = p["ry"];
      return rectangle(x("x"), y("y"), x("width"), y("height"),
          length(missing(rx) ? ry : rx, box.width), length(missing(ry) ? rx : ry, box.height));
    }
    if (kind == "circle" || kind == "ellipse") {
      const double r = length(p["r"], std::hypot(box.width, box.height) / std::sqrt(2.));
      return ellipse(x("cx"), y("cy"), kind == "circle" ? r : x("rx"),
          kind == "circle" ? r : y("ry"), false);
    }
    if (kind == "polyline" || kind == "polygon") {
      const auto v = p["points"];
      std::vector<double> points;
      if (host.isString(v) && !numberList(spaces(str(v)), false, points))
        error = "invalid vector points";
      if (host.isArray(v)) {
        for (uint32_t i = 0, n = host.arrayLength(v); i < n && !failed(); ++i)
          points.push_back(host.coerceNumber(v[i]));
      }
      if (points.size() % 2 || !std::all_of(points.begin(), points.end(), [](double v) { return std::isfinite(v); }))
        error = "invalid vector points";
      if (points.empty() || failed()) return false;
      emit(PEACH_VECTOR_BEGIN);
      for (size_t i = 0; i < points.size(); i += 2)
        emit(i ? PEACH_VECTOR_LINE : PEACH_VECTOR_MOVE, {points[i], points[i + 1]});
      if (kind == "polygon") emit(PEACH_VECTOR_CLOSE);
      return true;
    }
    if (kind == "text") {
      const auto value = p["value"];
      const double size = scalar(inherited(scope, "fontSize"), 12);
      if (size <= 0 || str(value).empty()) return false;
      const auto family = inherited(scope, "fontFamily");
      const auto style = str(inherited(scope, "fontStyle")), anchor = str(inherited(scope, "textAnchor"));
      const auto weightProp = inherited(scope, "fontWeight");
      const double weight = host.isNumber(weightProp) ? host.number(weightProp)
          : host.isString(weightProp) ? peach_text::fontWeightFromText(str(weightProp)) : 400;
      if (!std::isfinite(weight)) { error = "text outline requires a positive size and numeric weight"; return false; }
      const VectorText run{str(value), str(family), x("x") + x("dx"), y("y") + y("dy"), size,
          scalar(inherited(scope, "letterSpacing")), anchor == "middle" ? .5 : anchor == "end" ? 1. : 0.,
          uint32_t(std::clamp(weight, 100., 900.)), style == "italic" || style == "oblique"};
      GlyphOutline outline(output);
      if (!failed() && !host.outline(run, outline)) error = "text outlines are unavailable on this host";
      return !outline.empty();
    }
    return false;
  }

  void pattern(size_t index, const Node& node, Scope scope, Box box) {
    const auto p = nodes[index].props;
    if (!is(p["patternUnits"], "userSpaceOnUse") || is(p["patternContentUnits"], "objectBoundingBox") ||
        !missing(p["patternTransform"]) || !missing(p["viewBox"])) {
      error = "vector patterns require user-space tiles without a transform or viewBox";
      return;
    }
    const double w = length(p["width"], box.width), h = length(p["height"], box.height);
    if (w <= 0 || h <= 0 || box.width <= 0 || box.height <= 0 || failed()) return;
    const double x = length(p["x"], box.width), y = length(p["y"], box.height);
    const double left = x + std::floor((box.x - x) / w) * w;
    const double top = y + std::floor((box.y - y) / h) * h;
    const double cols = std::ceil((box.x + box.width - left) / w);
    const double rows = std::ceil((box.y + box.height - top) / h);
    if (activeEffects.size() >= 64 || !activeEffects.insert(index).second) {
      error = "cyclic or excessively nested vector effect";
      return;
    }
    // record the tile once and repeat its commands under the shape's alpha mask.
    const auto mask = emit(PEACH_VECTOR_MASK, {1, kUnboundedRegion, kUserContent, 0, 0, 0, 0, 0});
    const auto tile = basicClip("4 b", {0, 0, w, h});
    pending.push_back([=, this, &node] {
      activeEffects.erase(index);
      finishClip(tile, "4 b");
      const std::vector<double> commands(output.begin() + tile, output.end());
      output.resize(tile);
      constexpr auto limit = kMaxContentBytes / sizeof(double);
      if (!(rows > 0 && cols > 0 && tile + rows * cols * (commands.size() + 11) <= limit)) {
        error = "vector pattern exceeds the vector content limit";
        return;
      }
      for (size_t row = 0; row < rows; ++row) for (size_t col = 0; col < cols; ++col) {
        save(1, Matrix{1, 0, 0, 1, left + col * w, top + row * h});
        output.insert(output.end(), commands.begin(), commands.end());
        emit(PEACH_VECTOR_RESTORE);
      }
      output[mask + 9] = double(output.size() - tile);
      if (geometry(node, scope, box)) {
        emit(PEACH_VECTOR_SOLID, {0, 0, 0, 1});
        emit(PEACH_VECTOR_FILL, {double(is(inherited(scope, "fillRule"), "evenodd")),
            scalar(inherited(scope, "fillOpacity"), 1)});
      }
      finish(mask);
      if (!missing(inherited(scope, "stroke")) && geometry(node, scope, box)) strokeShape(scope, box);
    });
    draw(index, {nodes[index].parent, true}, box, false, box, Group::effect);
  }

  void paint(Scope scope, Box box, bool clip) {
    const auto prop = [&](const char* key) { return inherited(scope, key); };
    if (clip) {
      emit(PEACH_VECTOR_SOLID, {0, 0, 0, 1});
      emit(PEACH_VECTOR_FILL, {double(is(prop("clipRule"), "evenodd")), 1});
      return;
    }
    if (brush(prop("fill"), scope, box))
      emit(PEACH_VECTOR_FILL, {double(is(prop("fillRule"), "evenodd")), scalar(prop("fillOpacity"), 1)});
    strokeShape(scope, box);
  }

  void strokeShape(Scope scope, Box box) {
    const auto prop = [&](const char* key) { return inherited(scope, key); };
    const auto stroke = prop("stroke");
    if (missing(stroke) || failed() || !brush(stroke, scope, box)) return;
    const double diagonal = std::hypot(box.width, box.height) / std::sqrt(2.);
    const auto enumeration = [&](const char* key, std::array<std::string_view, 3> names) {
      const auto value = prop(key);
      if (missing(value)) return 0.;
      const auto s = str(value);
      const auto it = std::find(names.begin(), names.end(), s);
      return it == names.end() ? -1. : double(it - names.begin());
    };
    const auto at = emit(PEACH_VECTOR_STROKE, {length(prop("strokeWidth"), diagonal, 1),
        enumeration("strokeLinecap", {"butt", "round", "square"}),
        enumeration("strokeLinejoin", {"miter", "round", "bevel"}),
        scalar(prop("strokeMiterlimit"), 4), scalar(prop("strokeOpacity"), 1),
        length(prop("strokeDashoffset"), diagonal)});
    const auto dash = prop("strokeDasharray");
    const auto start = output.size();
    if (host.isArray(dash)) {
      for (uint32_t i = 0, count = host.arrayLength(dash); i < count && !failed(); ++i)
        output.push_back(length(dash[i], diagonal));
    } else if (host.isString(dash)) {
      const auto normalized = spaces(str(dash));
      auto s = trim(normalized);
      if (!s.empty() && s != "none") {
        for (;;) {
          const auto end = s.find_first_of(" ,");
          output.push_back(length(host.value(std::string(s.substr(0, end)).c_str()), diagonal));
          if (end == s.npos || failed()) break;
          const auto next = s.find_first_not_of(" ,", end);
          s.remove_prefix(next == s.npos ? s.size() : next);
        }
      }
    }
    const auto count = output.size() - start;
    if (count % 2) for (size_t i = 0; i < count; ++i) output.push_back(double(output[start + i]));
    finish(at);
  }

  void image(Value p, Box box) {
    const double w = length(p["width"], box.width), h = length(p["height"], box.height);
    const auto ref = p["href"];
    if (w <= 0 || h <= 0 || missing(ref)) return;
    const auto href = str(ref);
    std::string_view payload;
    if (!rasterSource(href, payload)) { error = "vector images require an embedded raster source"; return; }
    std::vector<uint8_t> bytes;
    if (!decodeRaster(payload, bytes)) { error = "invalid base64 image"; return; }
    const auto aspect = aspectRatio(str(p["preserveAspectRatio"]));
    const auto at = emit(PEACH_VECTOR_IMAGE, {length(p["x"], box.width), length(p["y"], box.height),
        w, h, aspect[0], aspect[1], double(bytes.size())});
    packed({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    finish(at);
  }

  void draw(size_t index, Scope parent, Box box, bool clipping, Box clipBox,
            Group group = Group::normal, bool omitTransform = false) {
    const auto& node = nodes[index];
    const auto p = node.props;
    const std::string_view kind = group == Group::normal ? std::string_view(node.kind) : "g";
    if (kind == "defs" || kind == "mask" || kind == "clipPath" || kind == "linearGradient" ||
        kind == "pattern" || kind == "radialGradient" ||
        kind == "stop" || (group != Group::effect && is(p["display"], "none")) || (clipping && kind == "image")) return;
    if (kind == "svg") {
      const Box nested{length(p["x"], box.width), length(p["y"], box.height),
          length(p["width"], box.width, box.width), length(p["height"], box.height, box.height)};
      if (nested.width <= 0 || nested.height <= 0) return;
      const auto m = rootGeometry(host, p, nested.width, nested.height);
      if (m[6] <= 0 || m[7] <= 0) return;
      save(1, matrix(p["transform"]));
      const bool crop = !is(p["overflow"], "visible") && !host.truthy(p["clipShape"]) &&
          resource(p["clipPath"], "clipPath") == none;
      const size_t at = crop ? basicClip("4 b", nested) : none;
      save(1, Matrix{m[2], 0, 0, m[3], nested.x + m[0], nested.y + m[1]});
      pending.push_back([=, this] {
        emit(PEACH_VECTOR_RESTORE);
        if (crop) finishClip(at, "4 b");
        emit(PEACH_VECTOR_RESTORE);
      });
      pending.push_back([=, this] {
        draw(index, parent, {m[4], m[5], m[6], m[7]}, clipping, box, Group::viewport, true);
      });
      return;
    }
    std::vector<size_t> effects;
    if (!clipping && group != Group::effect) {
      const auto mask = resource(p["mask"], "mask");
      if (mask != none) effects.push_back(mask);
    }
    const bool clipDefinition = group == Group::effect && node.kind == "clipPath";
    size_t ref = clipDefinition ? none : resource(p["clipPath"], "clipPath");
    size_t clipCount = 0;
    while (ref != none) {
      if (activeEffects.size() + ++clipCount > 64 || activeEffects.contains(ref) ||
          std::find(effects.begin(), effects.end(), ref) != effects.end()) return;
      effects.push_back(ref);
      ref = resource(nodes[ref].props["clipPath"], "clipPath");
    }
    const Scope scope{layers.size()};
    layers.push_back({index, parent});
    save(clipping ? 1 : scalar(p["opacity"], 1), omitTransform ? identity : matrix(p["transform"]));
    pending.push_back([this] { emit(PEACH_VECTOR_RESTORE); layers.pop_back(); });
    for (auto i : effects) {
      if (activeEffects.contains(i) || activeEffects.size() >= 64) {
        error = "cyclic or excessively nested vector effect";
        return;
      }
      const auto mp = nodes[i].props;
      const bool clip = nodes[i].kind == "clipPath";
      const bool relative = !clip && !is(mp["maskUnits"], "userSpaceOnUse");
      const bool object = is(mp[clip ? "clipPathUnits" : "maskContentUnits"], "objectBoundingBox");
      const auto transform = mp["transform"];
      std::optional<Matrix> affine;
      if (clip && object && host.truthy(transform))
        affine = matrix(transform);
      const double w = relative ? 1 : box.width, h = relative ? 1 : box.height;
      const auto mode = str(p["maskMode"]);
      const auto at = emit(PEACH_VECTOR_MASK, {double(clip || mode == "alpha" || (mode != "luminance" && is(mp["maskType"], "alpha"))),
          double(clip ? kUnboundedRegion : relative ? kObjectRegion : kUserRegion),
          double(affine ? kTransformedObjectContent : object ? kObjectContent : kUserContent),
          clip ? 0 : length(mp["x"], w, -.1*w), clip ? 0 : length(mp["y"], h, -.1*h),
          clip ? 0 : length(mp["width"], w, 1.2*w), clip ? 0 : length(mp["height"], h, 1.2*h), 0});
      pending.push_back([=, this] {
        output[at + 9] = double(output.size() - at - 10);
        if (affine) output.insert(output.end(), affine->begin(), affine->end());
        activeEffects.insert(i);
        pending.push_back([=, this] { finish(at); activeEffects.erase(i); });
        const auto target = object && !clip ? Box{0, 0, 1, 1} : box;
        draw(i, {nodes[i].parent, true}, target, clip, target, Group::effect, affine.has_value());
      });
    }
    auto shape = str(p["clipShape"]);
    if (!shape.empty() && shape.size() <= 65536) {
      const auto at = basicClip(shape, clipBox);
      pending.push_back([this, at, shape = std::move(shape)] { finishClip(at, shape); });
    }
    if (kind == "g") {
      for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
        const auto child = *it;
        if (clipDefinition && nodes[child].kind == "g") continue;
        pending.push_back([=, this] { draw(child, scope, box, clipping, box); });
      }
    } else if (kind == "use") {
      const auto href = str(p["href"]);
      if (href.size() < 2 || href.front() != '#') return;
      const auto it = definitions.find(href.substr(1));
      if (it == definitions.end() || activeUses.size() >= 64 || !activeUses.insert(it->second).second) return;
      const auto target = it->second;
      save(1, Matrix{1, 0, 0, 1, length(p["x"], box.width), length(p["y"], box.height)});
      pending.push_back([=, this] { emit(PEACH_VECTOR_RESTORE); activeUses.erase(target); });
      pending.push_back([=, this] { draw(target, scope, box, clipping, box); });
    } else {
      const auto visibility = str(inherited(scope, "visibility"));
      if (visibility == "hidden" || visibility == "collapse") return;
      if (kind == "image") image(p, box);
      else if (const auto fill = hasPatterns && !clipping ? resource(inherited(scope, "fill"), "pattern") : none; fill != none)
        pattern(fill, node, scope, box);
      else if (geometry(node, scope, box) && !failed()) paint(scope, box, clipping);
    }
  }

public:
  PropRenderer(Host& host, PathCommands& paths, std::vector<double>& words, std::string& error)
      : DrawingCommands(words), host(host), paths(paths), error(error) {}

  bool render(Value viewport, Value list) {
    const auto props = viewport["props"], raw = props["viewBox"];
    std::array<double, 4> dims{};
    if (host.isString(raw)) {
      const auto box = viewBox(str(raw));
      if (!box) { error = "invalid vector viewBox"; return false; }
      dims = *box;
    }
    dark = host.truthy(viewport["dark"]) ? 1 : 0;
    const auto aspect = aspectRatio(str(props["preserveAspectRatio"]));
    output = {1, dims[0], dims[1], dims[2], dims[3], aspect[0], aspect[1], 0};
    const Box box{dims[0], dims[1], dims[2] ? dims[2] : numeric(host, viewport["width"]),
        dims[3] ? dims[3] : numeric(host, viewport["height"])};
    collect(props, list);
    if (!failed()) draw(0, {}, box, false, box);
    while (!pending.empty() && !failed()) {
      auto next = std::move(pending.back());
      pending.pop_back();
      next();
    }
    if (!failed() && !std::all_of(output.begin(), output.end(), [](double n) { return std::isfinite(n); }))
      error = "vector content must be finite";
    return !failed();
  }
};
}
