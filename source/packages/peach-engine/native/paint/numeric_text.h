#ifndef PEACH_NUMERIC_TEXT_PAINT_H_
#define PEACH_NUMERIC_TEXT_PAINT_H_

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPicture.h"
#include "include/effects/SkImageFilters.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace peach_numeric_text {

// parameter authority stays with the measured ios profile. the header carries
// opacity and roll responses, damping, delay, stagger, minimum scale, roll
// distance, blur sigma and direction. each glyph carries old/new clip left and
// width, old/new target left, unchanged, delay index, old/new line frame top
// and height, then old/new clip top and bottom, all in the recorded
// paragraph's coordinates. the frame places and pivots a glyph; the clip may
// extend past it where ink overflows a compact line.
constexpr int kHeader = 9;
constexpr int kGlyph = 16;

inline double response(double time, double period, double damping) {
    if (time <= 0) return 0;
    if (!(period > 0 && std::isfinite(period))) return 1;
    const double omega = 2 * M_PI / period;
    if (damping >= 1) return 1 - (1 + omega * time) * std::exp(-omega * time);
    const double damped = omega * std::sqrt(1 - damping * damping);
    return 1 - std::exp(-damping * omega * time) *
                       (std::cos(damped * time) + damping * omega / damped *
                                                              std::sin(damped * time));
}

struct Paint {
    sk_sp<SkPicture> from;
    sk_sp<SkPicture> to;
    std::vector<double> parameters;

    Paint(SkPicture* oldPicture, SkPicture* newPicture, int glyphs)
            : from(sk_ref_sp(oldPicture)), to(sk_ref_sp(newPicture)),
              parameters(kHeader + glyphs * kGlyph, 0) {}

    void glyph(SkCanvas* canvas, const SkPicture* picture, double clipLeft,
               double frameTop, double width, double height, double clipTop,
               double clipBottom, double left, double top, double scale,
               double dy, double opacity, double sigma) const {
        if (!picture || width <= 0 || height <= 0 || opacity <= 0) return;
        canvas->save();
        canvas->translate(left + width / 2, top + height / 2 + dy);
        canvas->scale(scale, scale);
        canvas->translate(-width / 2, -height / 2);
        SkPaint paint;
        paint.setAlphaf(opacity);
        if (sigma > 0)
            paint.setImageFilter(SkImageFilters::Blur(sigma, sigma, SkTileMode::kDecal, nullptr));
        canvas->saveLayer(nullptr, &paint);
        canvas->clipRect(SkRect::MakeLTRB(0, clipTop - frameTop, width, clipBottom - frameTop),
                         SkClipOp::kIntersect, false);
        canvas->translate(-clipLeft, -frameTop);
        canvas->drawPicture(picture);
        canvas->restore();
        canvas->restore();
    }

    void draw(SkCanvas* canvas, double x, double y, double elapsed) const {
        const double* p = parameters.data();
        canvas->save();
        canvas->translate(x, y);
        for (size_t at = kHeader; at < parameters.size(); at += kGlyph) {
            const double* g = p + at;
            const double time = elapsed - p[3] - g[7] * p[4];
            const double opacity = std::clamp(response(time, p[0], 1), 0.0, 1.0);
            const double roll = response(time, p[1], p[2]);
            const double left = g[4] + (g[5] - g[4]) * opacity;
            const double top = g[8] + (g[10] - g[8]) * opacity;
            if (g[6] != 0) {
                glyph(canvas, to.get(), g[2], g[10], g[3], g[11], g[14], g[15], left, top, 1,
                      0, 1, 0);
                continue;
            }
            const double oldScale = 1 - (1 - p[5]) * opacity;
            const double newScale = p[5] + (1 - p[5]) * opacity;
            glyph(canvas, from.get(), g[0], g[8], g[1], g[9], g[12], g[13], left, top,
                  oldScale, -p[8] * p[6] * roll, 1 - opacity, p[7] * opacity);
            glyph(canvas, to.get(), g[2], g[10], g[3], g[11], g[14], g[15], left, top,
                  newScale, p[8] * p[6] * (1 - roll), opacity, p[7] * (1 - opacity));
        }
        canvas->restore();
    }
};

// peach_scene_text operations 7 to 11: whether a text needs a new recording,
// its paint, its release, the frame's tick and the count mid transition. the
// per text state, glyph geometry and timing live with them
double operation(uint64_t node, int operation, double* data);
void retire(int slot);
double time();
uint64_t clockRevision();

}  // namespace peach_numeric_text

#endif  // PEACH_NUMERIC_TEXT_PAINT_H_
