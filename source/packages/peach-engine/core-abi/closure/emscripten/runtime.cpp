#include <chrono>

// graphite ages its resource cache by this clock; the raster target never reads it
extern "C" double emscripten_get_now() {
#if defined(PEACH_CORE_GPU)
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
#else
  return 0;
#endif
}
