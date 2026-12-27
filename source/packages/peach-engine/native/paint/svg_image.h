#pragma once

#include "../core/style/image_intrinsic_size.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageGenerator.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkSurface.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>

namespace peach_paint {

inline void drawSvg(SkCanvas& canvas, const sk_sp<SkPicture>& commands, SkSize viewport, SkISize pixels) {
    canvas.scale(pixels.width() / viewport.width(), pixels.height() / viewport.height());
    canvas.drawPicture(commands);
}

class SvgDrawing final : public SkImageGenerator {
 public:
    SvgDrawing(const SkImageInfo& info, sk_sp<SkPicture> commands, SkSize viewport)
        : SkImageGenerator(info), commands_(std::move(commands)), viewport_(viewport) {}

 private:
    bool onGetPixels(const SkImageInfo& info, void* pixels, size_t stride, const Options&) override {
        const auto surface = SkSurfaces::WrapPixels(info, pixels, stride);
        if (!surface) return false;
        surface->getCanvas()->clear(SK_ColorTRANSPARENT);
        drawSvg(*surface->getCanvas(), commands_, viewport_, info.dimensions());
        return true;
    }

    sk_sp<SkPicture> commands_;
    SkSize viewport_;
};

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

    // the raster at scale 1, drawn only once something shows it
    sk_sp<SkImage> undrawn(SkSize viewport) {
        const auto pixels = pixelsAt(viewport, 1);
        if (pixels.isEmpty()) return {};
        std::lock_guard<std::mutex> guard(rasterLock_);
        auto commands = picture(viewport);
        if (!commands) return {};
        return SkImages::DeferredFromGenerator(
            std::make_unique<SvgDrawing>(rasterInfo(pixels), std::move(commands), viewport));
    }

    sk_sp<SkImage> raster(SkSize viewport, double scale) {
        const auto pixels = pixelsAt(viewport, scale);
        if (pixels.isEmpty()) return {};
        std::lock_guard<std::mutex> guard(rasterLock_);
        if (raster_ && viewport == rasterViewport_ && pixels == rasterPixels_) return raster_;
        const auto commands = picture(viewport);
        if (!commands) return {};
        auto surface = SkSurfaces::Raster(rasterInfo(pixels));
        if (!surface) return {};
        drawSvg(*surface->getCanvas(), commands, viewport, pixels);
        rasterViewport_ = viewport;
        rasterPixels_ = pixels;
        raster_ = surface->makeImageSnapshot();
        return raster_;
    }

 private:
    static SkISize pixelsAt(SkSize viewport, double scale) {
        constexpr double maxPixels = 4096;
        if (viewport.isEmpty() || !std::isfinite(viewport.width() + viewport.height())) return {};
        scale = std::min(scale, maxPixels / std::max(viewport.width(), viewport.height()));
        return SkISize::Make(std::max(1.0, std::ceil(viewport.width() * scale)),
                             std::max(1.0, std::ceil(viewport.height() * scale)));
    }

    static SkImageInfo rasterInfo(SkISize pixels) {
        return SkImageInfo::Make(pixels, kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    }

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
