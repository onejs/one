#ifndef PEACH_PAINT_ANDROID_STRETCH_H_
#define PEACH_PAINT_ANDROID_STRETCH_H_
#include "include/core/SkRefCnt.h"
#include <functional>
class SkCanvas;
class SkRuntimeEffect;
class SkSurface;
namespace peach::stretch {
sk_sp<SkRuntimeEffect> effect();
// the children drawn once into a sibling of the frame surface at device
// pixels, then through the api 31 stretch shader over the box. false when
// nothing stretches
bool paint(SkCanvas* canvas, SkSurface* parent, double x, double y, double w, double h, double dpr, double ox,
           double oy, const std::function<void(SkCanvas*)>& children);
}
#endif
