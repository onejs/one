#ifndef PEACH_PAINT_GLASS_CONTENT_H_
#define PEACH_PAINT_GLASS_CONTENT_H_

#include "../core/js_math.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkImageFilters.h"
#include <cmath>

namespace peach_glass_content {

struct Pose {
    double x, y, width, height, radius;
    SkRRect rrect() const {
        return SkRRect::MakeRectXY(SkRect::MakeLTRB(x, y, x + width, y + height), radius, radius);
    }
};

struct Picture {
    const SkPicture* picture;
    double width, height;
    bool motion, blends;
};

template <typename Motion>
void picture(SkCanvas* canvas, const Picture& content, const Pose& pose,
             double blur, double opacity, const Motion& motion) {
    if (opacity <= 0 || pose.width < 0.5 || pose.height < 0.5) return;
    const double sx = pose.width / content.width, sy = pose.height / content.height;
    canvas->save();
    canvas->translate(pose.x, pose.y);
    const auto cull = content.picture->cullRect();
    const double left = cull.left() * sx - blur * 3;
    const double top = cull.top() * sy - blur * 3;
    const double right = cull.right() * sx + blur * 3;
    const double bottom = cull.bottom() * sy + blur * 3;
    if (content.motion) motion(canvas, left, top, right - left, bottom - top);
    const bool layered = blur > 0 || opacity < 1;
    if (layered) {
        SkPaint paint;
        paint.setAlphaf(opacity);
        if (blur > 0)
            paint.setImageFilter(SkImageFilters::Blur(blur, blur, SkTileMode::kDecal, nullptr));
        const auto bounds = SkRect::MakeLTRB(left, top, right, bottom);
        if (content.blends) {
            canvas->clipRRect(Pose{0, 0, pose.width, pose.height, pose.radius}.rrect(), true);
            canvas->saveLayer(SkCanvas::SaveLayerRec(&bounds, &paint,
                SkCanvas::kInitWithPrevious_SaveLayerFlag));
        } else {
            canvas->saveLayer(&bounds, &paint);
        }
    }
    canvas->scale(sx, sy);
    canvas->drawPicture(content.picture);
    if (layered) canvas->restore();
    canvas->restore();
}

template <typename Motion>
void draw(SkCanvas* canvas, const Picture& current, const SkPicture* layers,
          const Picture& outgoing, const double* input, const Motion& motion) {
    using peach_js::max;
    using peach_js::min;
    const double x = input[0], y = input[1];
    const Pose pose{input[6], input[7], input[8], input[9], input[10]};
    const double blur = input[11], opacity = input[12];
    const Pose glass{input[13], input[14], input[15], input[16], input[17]};
    const double sx = pose.width / current.width, sy = pose.height / current.height;
    if (layers && opacity > 0) {
        canvas->save();
        canvas->translate(x + glass.x, y + glass.y);
        if (current.motion) motion(canvas, 0, 0, glass.width, glass.height);
        canvas->clipRRect(Pose{0, 0, glass.width, glass.height, glass.radius}.rrect(), true);
        canvas->scale(glass.width / current.width, glass.height / current.height);
        canvas->drawPicture(layers);
        canvas->restore();
    }
    const double progress = outgoing.picture ? min(1, max(0, input[18])) : 1;
    const bool fold = outgoing.picture && input[19] != 0;
    if (fold) {
        canvas->save();
        canvas->clipRRect(Pose{x + glass.x, y + glass.y, glass.width, glass.height,
                               glass.radius}.rrect(), true);
        picture(canvas, outgoing,
            {x + max(glass.x, input[20]), y + glass.y + glass.height / 2 - outgoing.height / 2,
             outgoing.width, outgoing.height, pose.radius}, 0, opacity * input[21], motion);
        picture(canvas, current, {x + pose.x, y + pose.y, pose.width, pose.height, pose.radius},
                10 * (1 - progress), opacity * progress, motion);
        canvas->restore();
        return;
    }
    if (outgoing.picture) {
        const double shrink = std::pow(1 - progress, 0.75);
        const double anchorX = x + pose.x + 0.4 * pose.height;
        const double anchorY = y + pose.y + pose.height / 2;
        const double width = outgoing.width * sx * shrink;
        const double height = outgoing.height * sy * shrink;
        picture(canvas, outgoing,
            {anchorX + (x + pose.x - anchorX) * shrink, anchorY - height / 2,
             width, height, pose.radius}, 10 * progress * shrink, opacity * (1 - progress), motion);
    }
    picture(canvas, current, {x + pose.x, y + pose.y, pose.width, pose.height, pose.radius},
            outgoing.picture ? 10 * (1 - progress) : blur, opacity * progress, motion);
}

}  // namespace peach_glass_content

#endif
