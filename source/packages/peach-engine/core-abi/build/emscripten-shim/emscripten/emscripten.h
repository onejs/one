#ifndef PEACH_DESKTOP_EMSCRIPTEN_SHIM_H_
#define PEACH_DESKTOP_EMSCRIPTEN_SHIM_H_

// the engine's shared native sources built into dawn.node for the render thread
// (plans/peach/perf/gpu-render-server-mac-thread.md): an EM_JS import becomes a native function
// that motion-math.cpp defines, and nothing is exported to javascript
#define EM_JS(ret, name, params, ...) extern "C" ret name params;
#include "em_macros.h"

#endif  // PEACH_DESKTOP_EMSCRIPTEN_SHIM_H_
