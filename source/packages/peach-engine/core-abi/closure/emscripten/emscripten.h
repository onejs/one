#pragma once

#include <cstdint>

// the isolated target resolves every import in native code; no js bodies survive.
#define PEACH_CLOSURE_EMSCRIPTEN_SHIM
#define EM_JS(ret, name, params, ...) extern "C" ret name params;
#ifdef __EMSCRIPTEN__
#define PEACH_HOST_IMPORT(ret, name, params, args) \
  static ret name params { __builtin_trap(); }
#endif
#define EMSCRIPTEN_KEEPALIVE
#define EM_ASM(...) ((void)0)
#define EM_ASM_DOUBLE(...) (-1.0)

extern "C" double emscripten_get_now();

// the simulator library keeps every export, so an inline one is still emitted
#ifdef PEACH_KEEP_EXPORTS
#undef EMSCRIPTEN_KEEPALIVE
#define EMSCRIPTEN_KEEPALIVE __attribute__((used))
#endif
