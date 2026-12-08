#pragma once
#include <cstdint>
inline uintptr_t emscripten_stack_get_current() {
  return reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
}
