#pragma once
#include "style_policy.h"
#include "../node_input_records.h"
#include "../value_codec.h"
#include <emscripten/emscripten.h>

// 1 rgba of a packed color, 10 its css channels, 11 the alpha byte of any color
// input, 12 rgba of css text, 14 an image's resize mode; undefined otherwise
extern "C" EMSCRIPTEN_KEEPALIVE const uint8_t* peach_style_policy_apply(int operation, const uint8_t* bytes) {
  using namespace peach_style_policy;
  const auto input = peach::value::decode(bytes);
  if (operation == 1) return peach::value::result(rgba(input.number));
  if (operation == 10) return peach::value::result(processedColor(input.number));
  if (operation == 11) return peach::value::result(colorAlpha(input));
  if (operation == 12) return peach::value::result(cssColor(input.text));
  if (operation == 14) return peach::value::result(imageResizeMode(input));
  return peach::value::result({});
}

extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_style_wire_buffer(unsigned words) {
  static std::vector<double> buffer;
  buffer.resize(words);
  return reinterpret_cast<uintptr_t>(buffer.data());
}

extern "C" EMSCRIPTEN_KEEPALIVE bool peach_style_wire_equal(const double* input, int left, int right) {
  return peach_node_wire::NodeInputRecords(input).wireEqual(left, right);
}
