#pragma once

#include "../../native/core/peach_core.h"
#include "../../native/paint/svg_image.h"
#include "include/core/SkImage.h"
#include <memory>
#include <string_view>

namespace peach_core_impl {

// parses an svg on any thread, null for other bytes. set as a loading resource's svg, it
// spares peach_core_resource_ready the parse
std::shared_ptr<peach_paint::SvgImage> decodeSvg(const uint8_t* bytes, size_t length, std::string_view url);
sk_sp<SkImage> painterSvgRaster(peach_core* core, peach_resource id, SkSize viewport, double scale);

}  // namespace peach_core_impl
