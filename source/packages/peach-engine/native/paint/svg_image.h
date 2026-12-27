#pragma once

#include "../core/style/image_intrinsic_size.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImage.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkSurface.h"
#include <algorithm>
#include <cmath>
#include <mutex>

namespace peach_paint {

struct SvgImage {
    virtual ~SvgImage() = default;
    virtual sk_sp<SkPicture> picture(SkSize viewport) = 0;
    virtual sk_sp<SkPicture> maskPicture(SkSize viewport) = 0;
    bool hasMaskSource = false;
    bool alphaMaskSource = false;
    peach_style_store::ImageIntrinsicSize intrinsic;

    SkSize size() const {
        const auto [width, height] = intrinsic.imageSize();
        return SkSize::Make(width, height);
    }

    sk_sp<SkImage> raster(SkSize viewport, double scale, bool defer = false) {
        constexpr double maxPixels = 4096;
        if (viewport.isEmpty() || !std::isfinite(viewport.width() + viewport.height())) return {};
        scale = std::min(scale, maxPixels / std::max(viewport.width(), viewport.height()));
        const auto pixels = SkISize::Make(std::max(1.0, std::ceil(viewport.width() * scale)),
                                         std::max(1.0, std::ceil(viewport.height() * scale)));
        std::lock_guard<std::mutex> guard(rasterLock_);
        if (raster_ && viewport == rasterViewport_ && pixels == rasterPixels_) return raster_;
        const auto commands = picture(viewport);
        if (!commands) return {};
        const auto matrix = SkMatrix::Scale(pixels.width() / viewport.width(), pixels.height() / viewport.height());
        if (defer)
            return SkImages::DeferredFromPicture(commands, pixels, &matrix, nullptr, SkImages::BitDepth::kU8,
                                                  SkColorSpace::MakeSRGB());
        auto surface = SkSurfaces::Raster(SkImageInfo::Make(pixels.width(), pixels.height(),
            kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
        if (!surface) return {};
        surface->getCanvas()->drawPicture(commands, &matrix, nullptr);
        rasterViewport_ = viewport;
        rasterPixels_ = pixels;
        raster_ = surface->makeImageSnapshot();
        return raster_;
    }

 private:
    std::mutex rasterLock_;
    SkSize rasterViewport_{};
    SkISize rasterPixels_{};
    sk_sp<SkImage> raster_;
};

// an svg its host drew to pixels. it still sizes and places as the svg
struct DrawnSvg final : SvgImage {
    explicit DrawnSvg(peach_style_store::ImageIntrinsicSize size) { intrinsic = size; }
    sk_sp<SkImage> pixels;

    sk_sp<SkPicture> picture(SkSize viewport) override {
        if (!pixels || viewport.isEmpty()) return {};
        const auto bounds = SkRect::MakeSize(viewport);
        SkPictureRecorder recorder;
        recorder.beginRecording(bounds)->drawImageRect(pixels, bounds,
            SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear));
        return recorder.finishRecordingAsPicture();
    }
    sk_sp<SkPicture> maskPicture(SkSize) override { return {}; }
};

}  // namespace peach_paint
