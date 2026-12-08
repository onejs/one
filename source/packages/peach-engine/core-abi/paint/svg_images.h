#pragma once

#include "../../native/core/peach_core.h"
#include "include/core/SkImage.h"

namespace peach_core_impl {

sk_sp<SkImage> painterSvgRaster(peach_core* core, peach_resource id, SkSize viewport, double scale);

}  // namespace peach_core_impl
