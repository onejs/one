#pragma once

#include "../peach_core_image.h"
#include "include/core/SkImage.h"
#include <optional>
#include <vector>

namespace peach_core_impl {

std::vector<peach_resource> painterMissingPaintImages(peach_core* core, int slot, bool background);
std::optional<bool> painterPaintImageReady(peach_core* core, peach_resource id);
void painterInstallPaintImage(peach_core* core, peach_resource id, sk_sp<SkImage> image);

}
