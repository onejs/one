#pragma once
#include "../core/style/layout_style.h"
#include "../core/style/style_store.h"
#include "../scene_table.h"
#include "../layout/layout.h"
#include "../text/attributed_paragraph.h"
#include "../text/text_measurements.h"
#include "../text/metric_policy.h"
#include "modules/skparagraph/include/Paragraph.h"
#include <emscripten/emscripten.h>
#include <algorithm>
#include <cmath>

namespace peach_text_paint {
namespace para = skia::textlayout;
enum Flag {
    kCoreText = 1, kSwiftUI = 2, kBacking = 4, kPicker = 8, kCoreGlyphs = 16,
    kRtl = 32, kText = 64, kClipLine = 128, kField = 256, kInputPadding = 512,
    kMultiline = 1024, kInput = 2048, kTextView = 4096, kFit = 8192,
    kCompressed = 16384, kHostClip = 32768, kOverflowLines = 65536, kSwiftPlaceholder = 131072,
    kLabel = 262144, kTextKitLine = 524288,
};
enum Lane {
    kFlags, kWidth, kHeight, kLayoutWidth, kDpr, kPadLeft, kPadTop, kOffsetY,
    kKern, kAlign, kShiftX, kShiftY, kClipOffset, kClips, kFittedHeight, kLanes,
};
}

extern "C" uintptr_t peach_scene_slots_lanes(int);

inline void resolveTextGeometry(int slot, uintptr_t pointer, bool attributed, double* data) {
    using namespace peach_text_paint;
    const auto* integers = reinterpret_cast<const int32_t*>(peach_scene_slots_lanes(1));
    const auto* doubles = reinterpret_cast<const double*>(peach_scene_slots_lanes(2));
    const int flags = static_cast<int>(data[kFlags]);
    auto* ordinary = reinterpret_cast<para::Paragraph*>(pointer);
    auto* rich = reinterpret_cast<peach_text::AttributedParagraph*>(pointer);
    const double height = attributed ? rich->height() : ordinary->getHeight();
    const double longest = attributed ? rich->longestLine() : ordinary->getLongestLine();
    const double width = data[kWidth], contentHeight = data[kHeight];
    double clipOffset = 0;
    const bool leadingClip = !(flags & kCoreText) && longest > width &&
            ((flags & kTextKitLine) || ((flags & kClipLine) && (flags & (kField | kLabel)) && !(flags & kRtl)));
    // skparagraph reports a negative longest line for empty text. selection places its caret.
    if (!attributed && longest >= 0) {
        double lineWidth = data[kLayoutWidth];
        // a rasterized line centers its whole tracked advance on the surface.
        if (flags & kCoreText)
            lineWidth = std::max(0.0, ordinary->getMaxIntrinsicWidth() -
                    ((flags & kText) && !(flags & kBacking) ? data[kKern] : 0));
        else if (flags & kClipLine) lineWidth = longest;
        if (((flags & (kCoreText | kClipLine)) || lineWidth < width) &&
                !leadingClip)
            clipOffset = peach_text::singleLineClipOffset(
                    data[kAlign], flags & kRtl, width, lineWidth);
    }
    // a left-aligned label already starts without skparagraph's half tracking; an overflowing one starts there too
    const int align = peach_text::physicalTextAlignment(data[kAlign], flags & kRtl);
    if (leadingClip && (flags & (kLabel | kTextKitLine)) && (align == 1 || align == 2)) clipOffset = -data[kKern] / 2;
    data[kClipOffset] = clipOffset;
    double x = data[kPadLeft] + ((flags & kCoreText) ? 0 : clipOffset);
    double y = data[kPadTop];
    data[kShiftX] = data[kShiftY] = 0;
    if ((flags & kCoreGlyphs) && (flags & (kCoreText | kSwiftUI))) {
        if (!(flags & kCoreText) || !(flags & kBacking)) {
            const double dpr = data[kDpr];
            for (int at = slot; at >= 0; at = integers[at * peach_scene::kI32Stride + peach_scene::kParent]) {
                // align swiftui glyphs on the backing grid before an ancestor transforms or fractionally positions it.
                if ((flags & kSwiftUI) && at != slot) {
                    if ((integers[at * peach_scene::kI32Stride + peach_scene::kFlags] & peach_scene::kTransform) &&
                        peach_style_store::transformSamplesTextBacking(at, true)) break;
                    if (dpr > 0 && peach_style_store::layoutStyleFlag(
                            at, peach_style_store::field("_uikitPresentationFrame"))) {
                        const double px = doubles[at * peach_scene::kF64Stride + peach_scene::kX] * dpr;
                        const double py = doubles[at * peach_scene::kF64Stride + peach_scene::kY] * dpr;
                        if (std::abs(px - std::round(px)) > 1e-3 || std::abs(py - std::round(py)) > 1e-3) break;
                    }
                }
                x += doubles[at * peach_scene::kF64Stride + peach_scene::kX];
                y += doubles[at * peach_scene::kF64Stride + peach_scene::kY];
            }
        }
        if (flags & kCoreText) data[kShiftX] = std::floor(x + 0.5 + 1.0 / 1024) - x;
        else {
            const double dpr = data[kDpr], pixel = 1.0 / dpr, tolerance = 1.0 / 1024;
            // swiftui adds half a pixel in points before dividing by the pixel length.
            data[kShiftX] = pixel * std::floor((x + pixel / 2) / pixel) - x;
            const double top = doubles[slot * peach_scene::kF64Stride + peach_scene::kY] +
                data[kPadTop];
            const auto cell = peach_layout::swiftUIListRenderFrameY(slot, top, top, pixel);
            data[kShiftY] = cell ? cell->top - top :
                (std::floor(y * dpr + 0.5 + tolerance) - y * dpr) / dpr;
        }
    }
    bool clips;
    if (!(flags & kInputPadding) && (flags & kInput) && (flags & kMultiline)) clips = false;
    else if (!(flags & kInputPadding) && (flags & kField)) clips = contentHeight < height;
    else if (flags & kTextView) clips = false;
    else clips = ((flags & (kSwiftUI | kTextKitLine)) && longest > width + 0.5) ||
            (flags & (kOverflowLines | kFit | kCompressed)) ||
            contentHeight < ((flags & kSwiftUI) ? peach_text::swiftTextHeight(height) : height);
    // an ios single-line field moves a rasterized line.
    // perf: keep multiline editors (including One DOM textareas marked _textKitLeadingAbove)
    // and overflowing editors live; skips a 3.5 MB CPU raster + GPU upload on Notes open
    // and cuts Notes -> note paintMs roughly in half (19.7 -> 9.4 ms in WebKit -Oz).
    const bool domTextarea = peach_style_store::layoutStyleFlag(
            slot, peach_style_store::field("_textKitLeadingAbove"));
    if ((flags & (kCoreGlyphs | kInput | kMultiline)) == (kCoreGlyphs | kInput) &&
            !domTextarea && longest <= width)
        data[kFlags] = flags | kBacking;
    data[kClips] = clips;
    data[kFittedHeight] = contentHeight;
    if ((flags & kHostClip) && height > contentHeight) {
        std::vector<para::LineMetrics> lines;
        if (attributed) lines = rich->lines();
        else ordinary->getLineMetrics(lines);
        double fitted = 0;
        for (size_t index = 0; index < lines.size(); ++index) {
            const double bottom = data[kOffsetY] + lines[index].fBaseline + lines[index].fDescent;
            if (bottom > contentHeight + 0.01) {
                data[kFittedHeight] = index == 0 ? contentHeight : fitted;
                return;
            }
            fitted = bottom;
        }
        data[kFittedHeight] = fitted;
    }
}
