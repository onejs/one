#include "../scene_table.h"
#include "paint_facts.h"
#include <emscripten/emscripten.h>

namespace peach_svg {
bool holdsText(int slot) {
  using namespace peach_scene;
  for (int child = scene_integers[slot * kI32Stride + kFirstChild]; child >= 0;
       child = scene_integers[child * kI32Stride + kNextSibling]) {
    if (scene_integers[child * kI32Stride + kTextRole] == kTextFragment) continue;
    const auto& type = peach_paint::nodeProps(child).get("__type").text;
    if (type == "svg-text" || type == "svg-tspan" || type == "svg-textpath" || holdsText(child)) return true;
  }
  return false;
}
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_svg_holds_text(int slot) { return peach_svg::holdsText(slot); }
