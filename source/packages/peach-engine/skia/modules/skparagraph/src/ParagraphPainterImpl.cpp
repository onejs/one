// Copyright 2019 Google LLC

#include "include/core/SkBlurTypes.h"
#include "include/core/SkMaskFilter.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkDiscretePathEffect.h"
#include "modules/skparagraph/src/ParagraphPainterImpl.h"
#include "src/core/SkTextBlobPriv.h"

#include <array>
#include <algorithm>
#include <cmath>

namespace skia {
namespace textlayout {

ParagraphPainter::DashPathEffect::DashPathEffect(SkScalar onLength, SkScalar offLength)
    : fOnLength(onLength), fOffLength(offLength) {}

ParagraphPainter::DecorationStyle::DecorationStyle()
    : ParagraphPainter::DecorationStyle(SK_ColorTRANSPARENT, 0, std::nullopt) {}

ParagraphPainter::DecorationStyle::DecorationStyle(
    SkColor color, SkScalar strokeWidth,
    std::optional<DashPathEffect> dashPathEffect)
    : fColor(color), fStrokeWidth(strokeWidth), fDashPathEffect(dashPathEffect) {
    fPaint.setStyle(SkPaint::kStroke_Style);
    fPaint.setAntiAlias(true);
    fPaint.setColor(fColor);
    fPaint.setStrokeWidth(fStrokeWidth);

    if (fDashPathEffect) {
        const std::array<SkScalar, 4> intervals =
            {fDashPathEffect->fOnLength, fDashPathEffect->fOffLength,
             fDashPathEffect->fOnLength, fDashPathEffect->fOffLength};
        fPaint.setPathEffect(SkPathEffect::MakeCompose(
            SkDashPathEffect::Make(intervals, 0.0f),
            SkDiscretePathEffect::Make(0, 0)));
    }
}

CanvasParagraphPainter::CanvasParagraphPainter(SkCanvas* canvas, bool coreTextGlyphs,
                                               SkScalar pendingDeviceScale, SkScalar localBaselineScale,
                                               bool coreTextHorizontalPhases)
    : fCanvas(canvas), fCoreTextGlyphs(coreTextGlyphs),
      fCoreTextHorizontalPhases(coreTextHorizontalPhases), fPendingDeviceScale(pendingDeviceScale),
      fLocalBaselineScale(localBaselineScale) {}

static int core_text_horizontal_phases(const SkMatrix& matrix, SkScalar fontSize) {
    if (fontSize <= 0) {
        return 1;
    }
    const double a = matrix.getScaleX() * fontSize;
    const double b = matrix.getSkewY() * fontSize;
    const double c = matrix.getSkewX() * fontSize;
    const double d = matrix.getScaleY() * fontSize;
    // coregraphics uses this table for integer uniform sizes from 6 through 24.
    if (b == 0 && c == 0 && (a == d || a == -d) && a == std::floor(a) && a >= 6 && a <= 24) {
        return a <= 16 ? 3 : 2;
    }
    const double determinant = a * d - b * c;
    const double inverseLength = std::hypot(d, b) / std::abs(determinant);
    return std::clamp(static_cast<int>(std::ceil(inverseLength / 0.03)), 1, 3);
}

sk_sp<SkTextBlob> CanvasParagraphPainter::quantizedTextBlob(
        const sk_sp<SkTextBlob>& blob, SkScalar x, SkScalar y) {
    if ((!fCoreTextGlyphs && !fCoreTextHorizontalPhases && fLocalBaselineScale <= 0) || !blob) {
        return blob;
    }
    // a picture recorder omits the device scale until its picture replays.
    SkMatrix matrix = fCanvas->getTotalMatrix();
    matrix.postScale(fPendingDeviceScale, fPendingDeviceScale);
    SkMatrix inverse;
    if (!matrix.invert(&inverse)) {
        return blob;
    }
    SkTextBlobBuilder builder;
    for (SkTextBlobRunIterator run(blob.get()); !run.done(); run.next()) {
        SkASSERT(run.positioning() == SkTextBlobRunIterator::kFull_Positioning);
        const int phases = (fCoreTextGlyphs || fCoreTextHorizontalPhases)
                ? core_text_horizontal_phases(matrix, run.font().getSize()) : 1;
        SkFont font = run.font();
        if (phases > 1) {
            font.setSubpixel(true);
        }
        const auto& buffer = builder.allocRunPos(font, run.glyphCount());
        std::copy_n(run.glyphs(), run.glyphCount(), buffer.glyphs);
        for (int index = 0; index < run.glyphCount(); ++index) {
            SkPoint point = SkPoint::Make(run.pos()[index * 2] + x, run.pos()[index * 2 + 1] + y);
            if (fLocalBaselineScale > 0) {
                // local glyph baselines snap before the view transform. tolerate
                // only float roundoff around an already integral device origin.
                point.fY = std::ceil(point.fY * fLocalBaselineScale - 0.0001f) / fLocalBaselineScale;
            }
            point = matrix.mapPoint(point);
            if (phases > 1) {
                // the existing textkit origin carries whole-pixel floor bias.
                // retain that origin while reducing its bias to the native phase.
                point.fX += 0.5f * (1.0f - 1.0f / phases);
                point.fX = std::floor(point.fX * phases + 0.5f) / phases;
            }
            // textkit rounds vertical glyph origins up, including whole-phase fonts.
            // swiftui keeps its named-style or local baseline before the transform.
            if (fCoreTextGlyphs && fLocalBaselineScale <= 0) {
                point.fY = std::ceil(point.fY);
            }
            point = inverse.mapPoint(point);
            buffer.points()[index] = point - SkPoint::Make(x, y);
        }
    }
    return builder.make();
}

void CanvasParagraphPainter::drawTextBlob(const sk_sp<SkTextBlob>& blob, SkScalar x, SkScalar y, const SkPaintOrID& paint) {
    SkASSERT(std::holds_alternative<SkPaint>(paint));
    fCanvas->drawTextBlob(this->quantizedTextBlob(blob, x, y), x, y, std::get<SkPaint>(paint));
}

void CanvasParagraphPainter::drawTextShadow(const sk_sp<SkTextBlob>& blob, SkScalar x, SkScalar y, SkColor color, SkScalar blurSigma) {
    SkPaint paint;
    paint.setColor(color);
    if (blurSigma != 0.0f) {
        sk_sp<SkMaskFilter> filter = SkMaskFilter::MakeBlur(
            kNormal_SkBlurStyle, blurSigma, false);
        paint.setMaskFilter(filter);
    }
    fCanvas->drawTextBlob(this->quantizedTextBlob(blob, x, y), x, y, paint);
}

void CanvasParagraphPainter::drawRect(const SkRect& rect, const SkPaintOrID& paint) {
    SkASSERT(std::holds_alternative<SkPaint>(paint));
    fCanvas->drawRect(rect, std::get<SkPaint>(paint));
}

void CanvasParagraphPainter::drawFilledRect(const SkRect& rect, const DecorationStyle& decorStyle) {
    SkPaint p(decorStyle.skPaint());
    p.setStroke(false);
    fCanvas->drawRect(rect, p);
}

void CanvasParagraphPainter::drawPath(const SkPath& path, const DecorationStyle& decorStyle) {
    fCanvas->drawPath(path, decorStyle.skPaint());
}

void CanvasParagraphPainter::drawLine(SkScalar x0, SkScalar y0, SkScalar x1, SkScalar y1, const DecorationStyle& decorStyle) {
    fCanvas->drawLine(x0, y0, x1, y1, decorStyle.skPaint());
}

void CanvasParagraphPainter::clipRect(const SkRect& rect) {
    fCanvas->clipRect(rect);
}

void CanvasParagraphPainter::translate(SkScalar dx, SkScalar dy) {
    fCanvas->translate(dx, dy);
}

void CanvasParagraphPainter::save() {
    fCanvas->save();
}

void CanvasParagraphPainter::restore() {
    fCanvas->restore();
}

}  // namespace textlayout
}  // namespace skia
