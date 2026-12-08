#include "style_policy.h"
#include "edge_cascade.h"

namespace {
double geometry[24]{};
}
extern "C" uintptr_t peach_style_geometry(int operation) {
  if (operation == 0) return reinterpret_cast<uintptr_t>(geometry);
  if (operation == 3 || operation == 4) {
    const bool rtl = geometry[11] == 1 || (geometry[11] != 0 && geometry[16]);
    peach_style_store::resolveEdges(geometry, rtl, geometry + 20);
    if (operation == 4)
      for (int edge = 0; edge < 4; ++edge) geometry[20 + edge] += geometry[12 + edge];
    return reinterpret_cast<uintptr_t>(geometry + 20);
  }
  return peach_style_policy::project(geometry, geometry[9], geometry[10], geometry[11], geometry[12], operation == 2, geometry + 13)
      ? reinterpret_cast<uintptr_t>(geometry + 13) : 0;
}
#include "style_policy_wasm.h"
