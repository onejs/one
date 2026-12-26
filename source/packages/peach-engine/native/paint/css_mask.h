#pragma once

#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkShader.h"

class SkCanvas;

namespace peach_paint {

SkRect clipCssMask(SkCanvas& canvas, int slot, double x, double y, double width, double height);

struct CssMaskRaster {
    sk_sp<SkShader> shader;
    sk_sp<SkImage> image;
    SkIRect pixels{};
    double scale = 0;
};

bool cssForegroundExtent(int slot, double scale, SkIRect& localPixels);
bool rasterCssMask(int slot, double scale, CssMaskRaster& raster);
sk_sp<SkImage> rasterCssBorderArea(int slot, double scale, bool text);
sk_sp<SkImage> rasterCssBackground(int slot, double scale, bool dark);

}
