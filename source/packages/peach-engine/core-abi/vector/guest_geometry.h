#pragma once

#include "svg_attributes.h"
#include <span>

namespace peach_vector::svg {
template<class Host>
inline double numeric(Host& h, typename Host::Value v) {
  return h.isNumber(v) ? h.number(v) : NAN;
}

template<class Host>
inline std::string text(Host& h, typename Host::Value v) {
  return h.isString(v) ? h.string(v) : std::string{};
}

template<class Host>
std::optional<Matrix> readTransform(Host& h, typename Host::Value v, bool strict, std::string& error) {
  if (h.isNull(v) || h.isUndefined(v)) return identity;
  if (h.isString(v)) return transform(h.string(v), strict, error);
  if (h.isArray(v) && h.number(v["length"]) == 6) {
    Matrix result;
    for (unsigned i = 0; i < result.size(); ++i) result[i] = numeric(h, v[i]);
    if (std::all_of(result.begin(), result.end(), [](double n) { return std::isfinite(n); })) return result;
  }
  error = "vector transform requires an SVG transform or affine matrix";
  return {};
}

template<class Host>
std::array<double, 8> rootGeometry(Host& h, typename Host::Value input, double w, double height) {
  const auto minX = input["minX"];
  std::array<double, 4> dims{numeric(h, minX), numeric(h, input["minY"]),
      numeric(h, input["vbWidth"]), numeric(h, input["vbHeight"])};
  if (!std::all_of(dims.begin(), dims.end(), [](double n) { return std::isfinite(n); }))
    dims = viewBox(text(h, input["viewBox"])).value_or(std::array{0., 0., w, height});
  std::string aspect;
  if (h.isUndefined(minX)) aspect = text(h, input["preserveAspectRatio"]);
  else {
    const double meet = numeric(h, input["meetOrSlice"]);
    const auto align = input["align"];
    aspect = meet == 2 ? "none" : (h.isString(align) ? h.string(align) : "xMidYMid") +
        (meet == 1 ? " slice" : " meet");
  }
  const auto box = fitViewBox(w, height, dims[0], dims[1], dims[2], dims[3], aspect);
  return std::array{box.translateX, box.translateY, box.scaleX, box.scaleY,
      dims[0], dims[1], dims[2], dims[3]};
}

template<class Host>
auto guestGeometry(Host& h, const std::string& op, std::span<const typename Host::Value> args) {
  const auto input = args[0];
  if (op == "kind") {
    constexpr std::string_view tags[] = {"path", "circle", "rect", "ellipse", "line", "polyline",
        "polygon", "svg", "g", "defs", "linearGradient", "radialGradient", "stop", "image", "mask",
        "clipPath", "use", "symbol", "pattern"};
    const auto kind = text(h, input);
    return std::find(std::begin(tags), std::end(tags), kind) != std::end(tags) ? input : h.value("defs");
  }
  if (op == "aspect") return h.numbers(aspectRatio(text(h, input)));
  if (op == "transform" && args.size() == 2) {
    const bool strict = h.number(args[1]) == 1;
    std::string message;
    if (auto matrix = readTransform(h, input, strict, message)) return h.numbers(*matrix);
    return strict ? h.undefined() : h.value(message.c_str());
  }
  if (op == "box") {
    if (auto box = viewBox(text(h, input))) return h.numbers(*box);
    return h.undefined();
  }
  if (op == "dimension") {
    if (!h.isString(input)) return input;
    const auto source = spaces(h.string(input));
    const auto token = trim(source);
    if (!decimal(token)) return input;
    const double n = number(token, true);
    return n >= 0 && std::isfinite(n) ? h.value(n) : h.undefined();
  }
  if (op == "fit" && args.size() == 7) {
    const auto box = fitViewBox(h.number(args[1]), h.number(args[2]), h.number(args[3]),
        h.number(args[4]), h.number(args[5]), h.number(args[6]), text(h, input));
    return h.numbers(std::array{box.translateX, box.translateY, box.scaleX, box.scaleY});
  }
  if (op == "root" && args.size() == 3) {
    const double w = h.number(args[1]), height = h.number(args[2]);
    return h.numbers(rootGeometry(h, input, w, height));
  }
  if (op == "multiply" && args.size() == 2) {
    Matrix a, b;
    for (unsigned i = 0; i < a.size(); ++i) {
      a[i] = h.number(input[i]);
      b[i] = h.number(args[1][i]);
    }
    return h.numbers(multiply(a, b));
  }
  return h.undefined();
}
}
