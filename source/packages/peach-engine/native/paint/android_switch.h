/*
 * Copyright (C) 2014 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// react native's android Switch (ReactSwitch, an androidx SwitchCompat from
// appcompat 1.7.0) painting its default track and thumb, derived from
// SwitchCompat's onMeasure, onLayout, draw and onDraw, frameworks/base
// NinePatchDrawable's density scaling and hwui's SkiaCanvas::drawNinePatch
// with NinePatchUtils. the pixels are appcompat's own compiled nine-patches
// (switch_compat_resources.h), picked by android's density rule and drawn as
// skia lattices. javascript owns the parameters: the view box, the thumb
// position SwitchCompat animates, the checked state that selects the thumb
// resource, and the two colours ReactSwitch (PorterDuff.MULTIPLY colour
// filters) or appcompat's tint lists resolve for the current state.

#ifndef PEACH_PAINT_ANDROID_SWITCH_H_
#define PEACH_PAINT_ANDROID_SWITCH_H_

#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkSize.h"
#include "switch_compat_resources.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <zlib.h>

namespace peach_android_switch {

namespace res = peach_switch_compat_resources;

// a compiled nine-patch's bitmap at its resource's density, with the
// resource's divs, colours, padding and optical insets
struct NinePatch {
    sk_sp<SkImage> image;
    const res::Resource* resource = nullptr;
};

inline SkIRect ltrb(const int (&edges)[4]) {
    return SkIRect::MakeLTRB(edges[0], edges[1], edges[2], edges[3]);
}

// the premultiplied n32 bitmap BitmapFactory decodes from the gray and alpha
// png, which carries no colour space
inline sk_sp<SkImage> image(const res::Resource& resource) {
    SkBitmap bitmap;
    if (!bitmap.tryAllocPixels(SkImageInfo::MakeN32Premul(resource.width, resource.height))) {
        return nullptr;
    }
    std::vector<uint8_t> pixels(2 * resource.width * resource.height);
    uLongf decodedSize = pixels.size();
    if (uncompress(pixels.data(), &decodedSize, resource.pixels, resource.compressedSize) != Z_OK ||
        decodedSize != pixels.size()) {
        return nullptr;
    }
    for (int y = 0; y < resource.height; y++) {
        uint32_t* row = bitmap.getAddr32(0, y);
        const uint8_t* source = pixels.data() + 2 * y * resource.width;
        for (int x = 0; x < resource.width; x++) {
            const U8CPU gray = source[2 * x], alpha = source[2 * x + 1];
            row[x] = SkPreMultiplyARGB(alpha, gray, gray, gray);
        }
    }
    bitmap.setImmutable();
    return bitmap.asImage();
}

// ResTable_config::isBetterThan's density rule: the nearest bucket at or
// above the screen, unless a lower one is close enough to scale up from
inline int pick(const res::Resource (&table)[5], int dpi) {
    int best = 0;
    for (int i = 1; i < 5; i++) {
        int h = table[i].dpi, l = table[best].dpi;
        bool mine = true;
        if (l > h) std::swap(l, h), mine = false;
        bool better;
        if (dpi >= h) better = mine;
        else if (l >= dpi) better = !mine;
        else better = int64_t(2 * l - dpi) * h > int64_t(dpi) * dpi ? !mine : mine;
        if (better) best = i;
    }
    return best;
}

// the track, the unchecked thumb and the checked thumb
enum Drawable { kTrack, kThumbOff, kThumbOn };

// one bitmap per drawable and bucket for the life of the module
inline const NinePatch* load(Drawable drawable, int dpi) {
    static const res::Resource (*const tables[])[5] = {&res::kTrack, &res::kThumbOff,
                                                       &res::kThumbOn};
    static NinePatch cache[3][5];
    const res::Resource (&table)[5] = *tables[drawable];
    const int bucket = pick(table, dpi);
    NinePatch& patch = cache[drawable][bucket];
    if (!patch.image) patch = {image(table[bucket]), &table[bucket]};
    return patch.image ? &patch : nullptr;
}

// Drawable.scaleFromDensity(pixels, source, target, true)
inline int scaled(int pixels, int source, int target) {
    if (pixels == 0) return 0;
    const int rounded = static_cast<int>(std::floor(pixels * target / float(source) + 0.5f));
    return rounded != 0 ? rounded : pixels > 0 ? 1 : -1;
}

inline SkIRect scaled(const SkIRect& r, int source, int target) {
    return SkIRect::MakeLTRB(scaled(r.fLeft, source, target), scaled(r.fTop, source, target),
                             scaled(r.fRight, source, target), scaled(r.fBottom, source, target));
}

// onMeasure with no text and no minimum width, in pixels at dpi; the checked
// and unchecked thumbs share one geometry
inline SkISize measure(int dpi) {
    const res::Resource& track = res::kTrack[pick(res::kTrack, dpi)];
    const res::Resource& thumb = res::kThumbOff[pick(res::kThumbOff, dpi)];
    const SkIRect trackPad = scaled(ltrb(track.padding), track.dpi, dpi);
    const SkIRect thumbPad = scaled(ltrb(thumb.padding), thumb.dpi, dpi);
    const SkIRect insets = scaled(ltrb(thumb.insets), thumb.dpi, dpi);
    const int thumbWidth = scaled(thumb.width, thumb.dpi, dpi) - thumbPad.fLeft - thumbPad.fRight;
    return SkISize::Make(2 * thumbWidth + std::max(trackPad.fLeft, insets.fLeft) +
                                 std::max(trackPad.fRight, insets.fRight),
                         std::max(scaled(track.height, track.dpi, dpi),
                                  scaled(thumb.height, thumb.dpi, dpi)));
}

// NinePatchDrawable.draw at its target density: the canvas scales about the
// bounds' corner and the patch fills bounds sized back into bitmap pixels,
// drawn the way SkiaCanvas::drawNinePatch does
inline void drawPatch(SkCanvas* canvas, const NinePatch& patch, int dpi, const SkIRect& bounds,
                      const SkPaint& paint) {
    const res::Resource& resource = *patch.resource;
    const float scale = dpi / float(resource.dpi);
    const int* xDivs = resource.xDivs;
    const int* yDivs = resource.yDivs;
    // NinePatchUtils::SetLatticeDivs: skia rejects a div at the far edge
    int xCount = resource.xDivCount, yCount = resource.yDivCount;
    if (xCount > 0 && xDivs[xCount - 1] == resource.width) xCount--;
    if (yCount > 0 && yDivs[yCount - 1] == resource.height) yCount--;
    SkCanvas::Lattice lattice{};
    lattice.fXDivs = xDivs;
    lattice.fYDivs = yDivs;
    lattice.fXCount = xCount;
    lattice.fYCount = yCount;
    // NinePatchUtils::SetLatticeFlags, when the chunk has a colour per
    // distinct rect: transparent rects skip, solid ones fill
    const bool padCol = xCount > 0 && xDivs[0] == 0;
    const bool padRow = yCount > 0 && yDivs[0] == 0;
    const int xRects = xCount > 0 ? (padCol ? xCount : xCount + 1) : 1;
    const int yRects = yCount > 0 ? (padRow ? yCount : yCount + 1) : 1;
    std::vector<SkCanvas::Lattice::RectType> types;
    std::vector<SkColor> fills;
    if (resource.colorCount > 0 && resource.colorCount == xRects * yRects) {
        const int count = (xCount + 1) * (yCount + 1);
        types.assign(count, SkCanvas::Lattice::kDefault);
        fills.assign(count, 0);
        bool any = false;
        int next = 0;
        for (int y = padRow ? 1 : 0; y <= yCount; y++) {
            for (int x = padCol ? 1 : 0; x <= xCount; x++) {
                const uint32_t color = resource.colors[next++];
                const int at = y * (xCount + 1) + x;
                if (color == 0) {  // Res_png_9patch::TRANSPARENT_COLOR
                    types[at] = SkCanvas::Lattice::kTransparent;
                    any = true;
                } else if (color != 1) {  // NO_COLOR
                    types[at] = SkCanvas::Lattice::kFixedColor;
                    fills[at] = color;
                    any = true;
                }
            }
        }
        if (any) {
            lattice.fRectTypes = types.data();
            lattice.fColors = fills.data();
        }
    }
    const SkRect dst = SkRect::MakeXYWH(
            bounds.fLeft, bounds.fTop, std::floor(bounds.width() / scale + 0.5f),
            std::floor(bounds.height() / scale + 0.5f));
    canvas->save();
    canvas->translate(bounds.fLeft, bounds.fTop);
    canvas->scale(scale, scale);
    canvas->translate(-bounds.fLeft, -bounds.fTop);
    canvas->drawImageLattice(patch.image.get(), lattice, dst, SkFilterMode::kLinear, &paint);
    canvas->restore();
}

inline SkColor color(float r, float g, float b, float a) {
    auto channel = [](float v) {
        return static_cast<U8CPU>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255));
    };
    return SkColorSetARGB(channel(a), channel(r), channel(g), channel(b));
}

// draw the switch for the view at (x, y), `w` by `h` units with `density`
// device pixels per unit, its thumb at `position` (0 off, 1 on) in a left to
// right or right to left layout. each colour
// (unpremultiplied srgb) multiplies its drawable. false when a resource could
// not be allocated and nothing drew
inline bool draw(SkCanvas* canvas, double x, double y, double w, double h, double position,
                 double density, bool checked, bool rtl, float trackR, float trackG, float trackB,
                 float trackA, float thumbR, float thumbG, float thumbB, float thumbA) {
    if (!canvas || !(w > 0) || !(h > 0) || !(density > 0)) return false;
    const int dpi = static_cast<int>(std::lround(density * 160));
    const NinePatch* track = load(kTrack, dpi);
    const NinePatch* thumb = load(checked ? kThumbOn : kThumbOff, dpi);
    if (!track || !thumb) return false;
    const int width = static_cast<int>(std::lround(w * density));
    const int height = static_cast<int>(std::lround(h * density));

    // the drawables' intrinsic metrics at the screen density
    const res::Resource& trackResource = *track->resource;
    const res::Resource& thumbResource = *thumb->resource;
    const SkIRect trackPad = scaled(ltrb(trackResource.padding), trackResource.dpi, dpi);
    const SkIRect thumbPad = scaled(ltrb(thumbResource.padding), thumbResource.dpi, dpi);
    const SkIRect insets = scaled(ltrb(thumbResource.insets), thumbResource.dpi, dpi);
    const int thumbWidth = scaled(thumbResource.width, thumbResource.dpi, dpi) - thumbPad.fLeft -
                           thumbPad.fRight;
    const SkISize measured = measure(dpi);
    const int switchWidth = measured.width();
    const int switchHeight = measured.height();

    // onLayout, gravity center_vertical (Widget.CompoundButton)
    const int opticalLeft = std::max(0, insets.fLeft - trackPad.fLeft);
    const int opticalRight = std::max(0, insets.fRight - trackPad.fRight);
    const int switchLeft =
            rtl ? opticalLeft : width - opticalRight - switchWidth + opticalLeft + opticalRight;
    const int switchRight =
            rtl ? switchLeft + switchWidth - opticalLeft - opticalRight : width - opticalRight;
    const int switchTop = height / 2 - switchHeight / 2;
    const int switchBottom = switchTop + switchHeight;

    // draw: getThumbOffset reads the position from the leading edge
    const float thumbPosition = static_cast<float>(rtl ? 1 - position : position);
    const int range = switchWidth - thumbWidth - trackPad.fLeft - trackPad.fRight -
                      insets.fLeft - insets.fRight;
    const int thumbOffset = static_cast<int>(thumbPosition * range + 0.5f);
    const int thumbInitialLeft = switchLeft + thumbOffset + trackPad.fLeft;
    const SkIRect trackBounds = SkIRect::MakeLTRB(
            switchLeft + std::max(0, insets.fLeft - trackPad.fLeft),
            switchTop + std::max(0, insets.fTop - trackPad.fTop),
            switchRight - std::max(0, insets.fRight - trackPad.fRight),
            switchBottom - std::max(0, insets.fBottom - trackPad.fBottom));
    const SkIRect thumbBounds = SkIRect::MakeLTRB(thumbInitialLeft - thumbPad.fLeft, switchTop,
                                                  thumbInitialLeft + thumbWidth + thumbPad.fRight,
                                                  switchBottom);

    // onDraw: the track, then the thumb, each through its colour filter
    SkPaint paint;
    paint.setAntiAlias(true);
    canvas->save();
    canvas->translate(static_cast<float>(x), static_cast<float>(y));
    canvas->scale(static_cast<float>(1 / density), static_cast<float>(1 / density));
    paint.setColorFilter(SkColorFilters::Blend(color(trackR, trackG, trackB, trackA),
                                               SkBlendMode::kModulate));
    drawPatch(canvas, *track, dpi, trackBounds, paint);
    paint.setColorFilter(SkColorFilters::Blend(color(thumbR, thumbG, thumbB, thumbA),
                                               SkBlendMode::kModulate));
    drawPatch(canvas, *thumb, dpi, thumbBounds, paint);
    canvas->restore();
    return true;
}

}  // namespace peach_android_switch

#endif  // PEACH_PAINT_ANDROID_SWITCH_H_
