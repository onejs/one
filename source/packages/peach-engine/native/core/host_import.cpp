#include "host_import.h"

#if !defined(PEACH_GUEST) && !defined(__EMSCRIPTEN__) && !defined(PEACH_HOST_NO_JS)
#include <cstdio>
#include <cstdlib>

// a library linked without a host; the host's definition replaces this one
extern "C" __attribute__((weak)) double peach_host_invoke(const char* name, const double*, int) {
  std::fprintf(stderr, "engine host import with no host: %s\n", name);
  std::abort();
}
#endif
