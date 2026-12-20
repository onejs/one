#ifndef PEACH_GUEST
// a captured web view's page, a normal node image under its descendants and
// clip. the page's pixels land one to one on the device grid, as the live web
// view draws them; a fractional origin or size would resample every glyph into
// a half-pixel smear

#include "webview_frame.h"

#include "../image/image_frames.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkMatrix.h"

#include <algorithm>
#include <cmath>
#include <emscripten/emscripten.h>

namespace {

double jsRound(double value) { return std::floor(value + 0.5); }

void drawFrame(SkCanvas* canvas, SkImage* image, double contentWidth, double contentHeight,
               double x, double y, double w, double h, double recordingDpr) {
    if (!canvas || !image || image->width() <= 0 || image->height() <= 0 ||
        !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
        !std::isfinite(h) || !std::isfinite(contentWidth) || !std::isfinite(contentHeight) ||
        !(contentWidth > 0 && contentHeight > 0))
        return;
    const double destWidth = std::min(w, contentWidth);
    const double destHeight = std::min(h, contentHeight);
    if (!(destWidth > 0 && destHeight > 0)) return;
    const double srcWidth = destWidth / contentWidth * image->width();
    const double srcHeight = destHeight / contentHeight * image->height();
    SkRect dest = SkRect::MakeXYWH(x, y, destWidth, destHeight);
    SkMatrix m = canvas->getTotalMatrix();
    if (std::isfinite(recordingDpr) && recordingDpr > 0) m.postScale(recordingDpr, recordingDpr);
    if (m.getSkewX() == 0 && m.getSkewY() == 0 && m.getPerspX() == 0 && m.getPerspY() == 0 &&
        std::isfinite(m.getScaleX()) && std::isfinite(m.getScaleY()) &&
        m.getScaleX() > 0 && m.getScaleY() > 0) {
        const double scaleX = m.getScaleX(), scaleY = m.getScaleY();
        const double transX = m.getTranslateX(), transY = m.getTranslateY();
        const double deviceWidth = scaleX * destWidth;
        const double deviceHeight = scaleY * destHeight;
        const double width = std::abs(deviceWidth - srcWidth) <= 1 ? jsRound(srcWidth) : jsRound(deviceWidth);
        const double height = std::abs(deviceHeight - srcHeight) <= 1 ? jsRound(srcHeight) : jsRound(deviceHeight);
        if (width > 0 && height > 0) {
            const double left = jsRound(scaleX * x + transX);
            const double top = jsRound(scaleY * y + transY);
            dest = SkRect::MakeXYWH((left - transX) / scaleX, (top - transY) / scaleY, width / scaleX,
                                    height / scaleY);
        }
    }
    canvas->drawImageRect(image, SkRect::MakeWH(srcWidth, srcHeight), dest,
                          SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), nullptr,
                          SkCanvas::kStrict_SrcRectConstraint);
}

}  // namespace

namespace peach_webview_frame {

void draw(SkCanvas* canvas, int slot, double x, double y, double w, double h, double recordingDpr) {
    SkImage* image = nullptr;
    double contentWidth = 0;
    double contentHeight = 0;
    if (!peach_image::readWebViewFrame(slot, &image, &contentWidth, &contentHeight) || !image)
        return;
    drawFrame(canvas, image, contentWidth, contentHeight, x, y, w, h, recordingDpr);
}

}  // namespace peach_webview_frame

#endif
