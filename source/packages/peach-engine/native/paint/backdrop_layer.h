#ifndef PEACH_PAINT_BACKDROP_LAYER_H_
#define PEACH_PAINT_BACKDROP_LAYER_H_

#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPicture.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/effects/SkRuntimeEffect.h"
#include "../fatal.h"

namespace peach_backdrop {

inline void maskClip(SkCanvas* canvas, SkPicture* mask) {
    SkRect bounds = mask->cullRect();
    if (!bounds.intersect(canvas->getLocalClipBounds())) {
        canvas->clipRect(SkRect::MakeEmpty());
        return;
    }
    // picture shader crops rebase to zero; retain the mask's local origin.
    const auto placement = SkMatrix::Translate(bounds.left(), bounds.top());
    canvas->clipShader(mask->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                       SkFilterMode::kLinear, &placement, &bounds));
}

// the source already contains the destination; opacity interpolates it once.
inline const sk_sp<SkRuntimeEffect>& opacityEffect() {
    static const auto effect = [] {
        auto [effect, error] = SkRuntimeEffect::MakeForBlender(SkString(R"(
uniform float opacity;
half4 main(half4 src, half4 dst) {
    return mix(dst, src, half(opacity));
}
)"));
        if (!effect) peach_fatal("backdrop opacity blender did not compile");
        return effect;
    }();
    return effect;
}

inline void opacityPaint(SkPaint& paint, float opacity) {
    paint.setAlphaf(1);
    paint.setBlender(opacityEffect()->makeBlender(SkData::MakeWithCopy(&opacity, sizeof(opacity))));
}

}
#endif
