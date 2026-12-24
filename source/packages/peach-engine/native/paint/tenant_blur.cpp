#ifndef PEACH_GUEST
#include "tenant_blur.h"
#include "boundary_policy.h"
#include "../fatal.h"
#include "../pointer_lane.h"

#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkImageFilters.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace {
sk_sp<SkImage> gTenantBlurImage;
double gTenantBlurScale = 0;
}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE void peach_tenant_blur_set_source(double imagePtr, double scale) {
    SkImage* image = imagePtr ? peach::lanePointer<SkImage>(imagePtr) : nullptr;
    gTenantBlurImage = image ? sk_ref_sp(image) : nullptr;
    gTenantBlurScale = image && std::isfinite(scale) && scale > 0 ? scale : 0;
}

double peach_tenant_snapshot(double* scale) {
    if (!gTenantBlurImage) return 0;
    if (scale) *scale = gTenantBlurScale;
    return peach::pointerLane(gTenantBlurImage.get());
}

namespace peach_tenant_blur {
namespace {

struct Record {
    bool active = false;
    bool matrix = false;
    double sigma = 0;
    float colorMatrix[20] = {};
};
std::vector<Record> records;

// the sigma in eighths of a point below four points and whole points above,
// at full resolution: the snapshot is already reduced to logical pixels
sk_sp<SkImageFilter> blurFilter(double sigma) {
    static std::unordered_map<int, sk_sp<SkImageFilter>> cache;
    const double clamped = std::isfinite(sigma) ? std::clamp(sigma, 0.01, 1000.0) : 0.01;
    const int key = static_cast<int>(clamped < 4 ? std::floor(clamped * 8 + 0.5)
                                                 : std::floor(clamped + 0.5) * 8);
    if (auto found = cache.find(key); found != cache.end()) return found->second;
    if (cache.size() >= 1024) cache.clear();
    const float quantized = static_cast<float>(std::max(0.01, key / 8.0));
    return cache[key] = SkImageFilters::Blur(quantized, quantized, SkTileMode::kClamp, nullptr);
}

void draw(SkCanvas* canvas, SkImage* snapshot, double x, double y, double w, double h,
          double sigma, double radius, double scale, const float* colorMatrix) {
    if (!canvas || !snapshot || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
        !std::isfinite(h) || !(w > 0) || !(h > 0) || !std::isfinite(sigma) || !(sigma > 0) ||
        !std::isfinite(scale) || !(scale > 0))
        return;
    sk_sp<SkImageFilter> blur = blurFilter(sigma);
    if (!blur) return;
    // the blur reaches 3 sigma past the rect, so draw that margin of real
    // backdrop around it for the clip to trim: whether skia samples past the
    // source rect otherwise depends on its pixel alignment. the margin stops
    // at the image bounds, past which it reads transparent
    const double reach = sigma * 3;
    const double left = std::max(0.0, x - reach);
    const double top = std::max(0.0, y - reach);
    const double right = std::min(snapshot->width() / scale, x + w + reach);
    const double bottom = std::min(snapshot->height() / scale, y + h + reach);
    if (!(right > left) || !(bottom > top)) return;
    const auto f = [](double v) { return static_cast<float>(v); };
    const SkRect rect = SkRect::MakeXYWH(f(x), f(y), f(w), f(h));
    canvas->save();
    if (std::isfinite(radius) && radius > 0)
        canvas->clipRRect(SkRRect::MakeRectXY(rect, f(radius), f(radius)), true);
    else canvas->clipRect(rect, true);
    SkPaint paint;
    // blurred first, as the ios material's width is, then colour mapped
    paint.setImageFilter(
            colorMatrix ? SkImageFilters::Compose(
                                  SkImageFilters::ColorFilter(
                                          SkColorFilters::Matrix(colorMatrix), nullptr),
                                  std::move(blur))
                        : std::move(blur));
    canvas->drawImageRect(snapshot,
                          SkRect::MakeLTRB(f(left * scale), f(top * scale), f(right * scale),
                                           f(bottom * scale)),
                          SkRect::MakeLTRB(f(left), f(top), f(right), f(bottom)),
                          SkSamplingOptions(), &paint, SkCanvas::kStrict_SrcRectConstraint);
    canvas->restore();
}

}  // namespace

bool read(int slot) {
    if (slot < 0) return false;
    using namespace peach_paint;
    const auto& blur = policyStyle(slot, "_tenantBlur");
    const double sigma = blur.truthy() ? blur.get("sigma").numericValue() : 0;
    const bool active = std::isfinite(sigma) && sigma > 0;
    if (slot >= static_cast<int>(records.size())) {
        if (!active) return false;
        records.resize(slot + 1);
    }
    Record& record = records[slot];
    record.active = active;
    if (!record.active) return false;
    record.sigma = sigma;
    const auto& matrix = blur.get("colorMatrix");
    record.matrix = matrix.truthy() && matrix.kind == kArray && matrix.elements.size() == 20;
    for (int i = 0; record.matrix && i < 20; i++) {
        const double value = matrix.elements[i].numericValue();
        record.colorMatrix[i] = std::isfinite(value) ? static_cast<float>(value) : 0.0f;
    }
    return true;
}

bool paint(SkCanvas* canvas, int slot, double x, double y, double w, double h, double radius) {
    if (slot < 0 || slot >= static_cast<int>(records.size()) || !records[slot].active) return false;
    double scale = 0;
    SkImage* snapshot = peach::lanePointer<SkImage>(peach_tenant_snapshot(&scale));
    if (!snapshot) return false;
    const Record& record = records[slot];
    draw(canvas, snapshot, x, y, w, h, record.sigma, radius, scale,
         record.matrix ? record.colorMatrix : nullptr);
    return true;
}

}  // namespace peach_tenant_blur

// the slot's blur over `image` for the javascript per-node draw of a node the
// walk refused. slot -1 is the gpu program prewarm's keyboard material: the
// clamped two pass kernel and its saturation matrix under a rounded clip
extern "C" EMSCRIPTEN_KEEPALIVE void peach_tenant_blur_paint(SkCanvas* canvas, double image,
                                                            double scale, int slot, double x,
                                                            double y, double w, double h,
                                                            double radius) {
    SkImage* snapshot = peach::lanePointer<SkImage>(image);
    if (!canvas || !snapshot) return;
    if (slot >= 0) {
        if (!peach_tenant_blur::read(slot)) return;
        const auto& record = peach_tenant_blur::records[slot];
        peach_tenant_blur::draw(canvas, snapshot, x, y, w, h, record.sigma, radius, scale,
                                record.matrix ? record.colorMatrix : nullptr);
        return;
    }
    const double s = 1.5, r = 0.213, g = 0.715, b = 0.072;
    const float saturate[20] = {
            float(r + (1 - r) * s), float(g - g * s), float(b - b * s), 0, 0,
            float(r - r * s), float(g + (1 - g) * s), float(b - b * s), 0, 0,
            float(r - r * s), float(g - g * s), float(b + (1 - b) * s), 0, 0,
            0, 0, 0, 1, 0,
    };
    peach_tenant_blur::draw(canvas, snapshot, x, y, w, h, 7.5, radius, scale, saturate);
}
#endif
