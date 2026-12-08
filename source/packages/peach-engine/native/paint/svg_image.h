#pragma once

#include "../core/style/image_intrinsic_size.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImage.h"
#include "include/core/SkPicture.h"
#include "include/core/SkSurface.h"
#include <algorithm>
#include <cmath>

namespace peach_paint {

struct SvgImage {
    virtual ~SvgImage() = default;
    virtual sk_sp<SkPicture> picture(SkSize viewport) = 0;
    virtual sk_sp<SkPicture> maskPicture(SkSize viewport) = 0;
    bool hasMaskSource = false;
    bool alphaMaskSource = false;
    peach_style_store::ImageIntrinsicSize intrinsic;

    sk_sp<SkImage> raster(SkSize viewport, double scale) {
        constexpr double maxPixels = 4096;
        if (viewport.isEmpty() || !std::isfinite(viewport.width() + viewport.height())) return {};
        scale = std::min(scale, maxPixels / std::max(viewport.width(), viewport.height()));
        const auto pixels = SkISize::Make(std::max(1.0, std::ceil(viewport.width() * scale)),
                                         std::max(1.0, std::ceil(viewport.height() * scale)));
        if (raster_ && viewport == rasterViewport_ && pixels == rasterPixels_) return raster_;
        const auto commands = picture(viewport);
        if (!commands) return {};
        auto surface = SkSurfaces::Raster(SkImageInfo::Make(pixels.width(), pixels.height(),
            kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
        if (!surface) return {};
        auto* canvas = surface->getCanvas();
        canvas->scale(pixels.width() / viewport.width(), pixels.height() / viewport.height());
        canvas->drawPicture(commands);
        rasterViewport_ = viewport;
        rasterPixels_ = pixels;
        raster_ = surface->makeImageSnapshot();
        return raster_;
    }

 private:
    SkSize rasterViewport_{};
    SkISize rasterPixels_{};
    sk_sp<SkImage> raster_;
};

}  // namespace peach_paint
