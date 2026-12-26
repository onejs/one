#pragma once

#include "../paint/svg_images.h"
#include "../vector/prop-renderer.h"
#include "NapiMotion.h"

namespace peach {

template<class Call, class ShapeText>
std::optional<napi_value> napiDomSvg(napi_env env, std::string_view op, const Call& call,
    peach_vector::PathCommands& paths, const ShapeText& shapeText) {
  struct SvgHost : NapiValueHost {
    const ShapeText& shape;
    bool outline(const peach_vector::VectorText& text, peach_vector::GlyphOutline& path) {
      shape(text, path);
      return true;
    }
  } host{NapiValueHost(env), shapeText};
  if ((op == "domSvgContent" && call.size == 2) || (op == "svgContent" && call.size == 3)) {
    std::vector<double> words;
    std::string error;
    const bool encoded = op == "domSvgContent"
        ? peach_vector::svg::encodeSource(host, {env, call.args[1]}, paths, words, error)
        : peach_vector::svg::PropRenderer(host, paths, words, error)
              .render({env, call.args[1]}, {env, call.args[2]});
    if (!encoded) {
      if (host.failed()) return nullptr;
      napi_value result;
      napi_create_string_utf8(env, error.data(), error.size(), &result);
      return result;
    }
    return napi_worklet::typedArray<uint8_t>(env, napi_uint8_array,
        {reinterpret_cast<const uint8_t*>(words.data()), words.size() * sizeof(double)});
  }
  if (op == "svgGeometry" && call.size >= 3 && call.size <= 9) {
    std::array<NapiValueHost::Value, 7> values;
    for (size_t i = 2; i < call.size; ++i) values[i - 2] = {env, call.args[i]};
    return peach_vector::svg::guestGeometry(host, call.string(1), std::span(values).first(call.size - 2)).ref;
  }
  if (op == "svgImageSize" && call.size == 2) {
    const auto data = call.template array<uint8_t>(1, napi_uint8_array);
    auto svg = peach_core_impl::decodeSvg(data.data(), data.size(), {});
    if (!svg) return nullptr;
    return host.numbers(svg->intrinsic.imageSize()).ref;
  }
  if ((op == "validVector" || op == "packVector") && call.size == 2) {
    const auto data = call.template array<uint8_t>(1, napi_uint8_array);
    if (op == "packVector") return host.numbers(peach_vector::packBytes(data)).ref;
    napi_value result;
    napi_get_boolean(env, peach_vector::valid(data.data(), data.size()), &result);
    return result;
  }
  if (op == "svgPathCommands" && call.size == 2) {
    const auto words = paths.get(call.string(1));
    if (words) return host.numbers(*words).ref;
    napi_value result;
    napi_get_null(env, &result);
    return result;
  }
  return std::nullopt;
}

}  // namespace peach
