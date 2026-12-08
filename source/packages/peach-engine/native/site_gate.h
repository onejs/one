#ifndef PEACH_SITE_GATE_H_
#define PEACH_SITE_GATE_H_

#include <cstddef>

// canvaskit disables rtti; this must precede emscripten's binding headers
#ifndef EMSCRIPTEN_HAS_UNBOUND_TYPE_NAMES
#define EMSCRIPTEN_HAS_UNBOUND_TYPE_NAMES 0
#endif

namespace peach_site {
float unit();
int open(const char* license, size_t length);
void constrainLayout(float& width, float& height);
double frameScale(double dpr);
}

#endif
