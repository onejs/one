#include "text_decoration.h"

#include "../pointer_lane.h"
#include "../text/attributed_paragraph.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkDashPathEffect.h"
#include "modules/skparagraph/include/Paragraph.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace peach_text_decoration {
namespace {
namespace para = skia::textlayout;

struct ShapedRun {
    SkFont font;
    std::vector<SkGlyphID> glyphs;
    // one origin per glyph, then the run's end
    std::vector<SkPoint> positions;
};
struct ShapedLine {
    double top = 0, bottom = 0, baseline = 0;
    std::vector<ShapedRun> runs;
};
struct Box { double left, top, right, bottom; };

struct Text {
    para::Paragraph* ordinary;
    peach_text::AttributedParagraph* rich;

    Text(uintptr_t pointer, bool attributed)
            : ordinary(attributed ? nullptr : reinterpret_cast<para::Paragraph*>(pointer)),
              rich(attributed ? reinterpret_cast<peach_text::AttributedParagraph*>(pointer)
                              : nullptr) {}

    std::vector<para::LineMetrics> lines() const {
        if (rich) return rich->lines();
        if (!ordinary) return {};
        std::vector<para::LineMetrics> result;
        ordinary->getLineMetrics(result);
        return result;
    }
    std::vector<Box> rects(uint32_t start, uint32_t end, para::RectHeightStyle height) const {
        std::vector<Box> result;
        if (rich) {
            for (const auto& box : rich->rects(start, end, height, para::RectWidthStyle::kTight))
                result.push_back({box.left, box.top, box.right, box.bottom});
            return result;
        }
        if (!ordinary) return result;
        for (const auto& box :
                ordinary->getRectsForRange(start, end, height, para::RectWidthStyle::kTight))
            result.push_back({box.rect.left(), box.rect.top(), box.rect.right(), box.rect.bottom()});
        return result;
    }
    void draw(SkCanvas* canvas, double scale) const {
        if (!canvas) return;
        if (rich) rich->draw(canvas, 0, 0, scale);
        else if (ordinary) ordinary->paint(canvas, 0, 0, static_cast<float>(scale));
    }
    std::vector<ShapedLine> shaped() const {
        std::vector<ShapedLine> result;
        if (!rich) {
            if (ordinary) shape(*ordinary, 0, 0, result);
            return result;
        }
        for (const auto& fragment : rich->fragments())
            if (fragment.paragraph) shape(*fragment.paragraph, fragment.x, fragment.y, result);
        return result;
    }

    static void shape(para::Paragraph& paragraph, double x, double y,
                      std::vector<ShapedLine>& result) {
        int current = -1;
        float minAscent = 0, maxDescent = 0, baseline = 0;
        paragraph.visit([&](int number, const para::Paragraph::VisitorInfo* info) {
            if (!info) {
                if (current < 0) return;
                ShapedLine& line = result.back();
                line.top = baseline + minAscent + y;
                line.bottom = baseline + maxDescent + y;
                line.baseline = baseline + y;
                return;
            }
            if (number != current) {
                current = number;
                minAscent = maxDescent = baseline = 0;
                result.emplace_back();
            }
            if (!info->count || !info->glyphs || !info->positions) return;
            ShapedRun run{SkFont(info->font.refTypeface(), info->font.getSize()),
                          {info->glyphs, info->glyphs + info->count}, {}};
            run.positions.reserve(info->count + 1);
            for (int index = 0; index < info->count; ++index)
                run.positions.push_back(info->positions[index] + info->origin);
            run.positions.push_back({info->advanceX, run.positions[info->count - 1].fY});
            for (auto& position : run.positions) position += {float(x), float(y)};
            result.back().runs.push_back(std::move(run));
            SkFontMetrics metrics;
            info->font.getMetrics(&metrics);
            minAscent = std::min(minAscent, metrics.fAscent);
            maxDescent = std::max(maxDescent, metrics.fDescent);
            baseline = info->origin.fY;
        });
    }
};

// the line a decoration rect belongs to: the one it overlaps most, the nearer
// centre deciding a tie
template <class Line, class Top, class Bottom>
const Line* lineFor(const Box& rect, const std::vector<Line>& lines, Top top, Bottom bottom) {
    const Line* best = nullptr;
    double overlap = 0, distance = std::numeric_limits<double>::infinity();
    for (const Line& line : lines) {
        const double lineTop = top(line), lineBottom = bottom(line);
        const double intersection =
                std::min(rect.bottom, lineBottom) - std::max(rect.top, lineTop);
        const double centre = std::abs(rect.top + rect.bottom - lineTop - lineBottom);
        if (intersection > overlap ||
                (intersection > 0 && intersection == overlap && centre < distance)) {
            best = &line;
            overlap = intersection;
            distance = centre;
        }
    }
    return best;
}
const ShapedLine* shapedFor(const Box& rect, const std::vector<ShapedLine>& lines) {
    return lineFor(rect, lines, [](const ShapedLine& line) { return line.top; },
                   [](const ShapedLine& line) { return line.bottom; });
}
const para::LineMetrics* metricFor(const Box& rect, const std::vector<para::LineMetrics>& lines) {
    return lineFor(rect, lines,
                   [](const para::LineMetrics& line) { return line.fBaseline - line.fAscent; },
                   [](const para::LineMetrics& line) { return line.fBaseline + line.fDescent; });
}

SkColor4f color(const double* lanes) {
    return {float(lanes[0]), float(lanes[1]), float(lanes[2]), float(lanes[3])};
}
SkRect ltrb(double left, double top, double right, double bottom) {
    return SkRect::MakeLTRB(float(left), float(top), float(right), float(bottom));
}

// coretext's solid underline centres on the font's underline position and its
// strike's top edge sits at the strikeout position, each the font's thickness
// rounded to whole device pixels. swiftui rounds the line's baseline to the
// device pixel, as its glyphs show, and each stroke sits a whole number of
// pixels from it, rounded; along the line the stroke spans its run's advances
// from the line's own origin, both ends floored like the glyphs (RAN on ios
// 27.0, iPhone 16: 17pt SwiftUI Text underline and strike fill exactly rows
// 6..8 below and 15..13 above the painted baseline row and their run's whole
// pixel span). an aliased rect fills the pixels whose centres it covers, so a
// top edge at the unrounded baseline rounds with it, and each end carries half
// a pixel
void drawSolid(SkCanvas* canvas, const Text& text, const Overlay& overlay, const double* run,
               const std::vector<ShapedLine>& lines) {
    if (!canvas || !std::isfinite(overlay.rasterScale) || !(overlay.rasterScale > 0)) return;
    const bool textKit = static_cast<int>(run[kKind]) == kTextKitUnderline;
    const int decoration = static_cast<int>(run[kLine]);
    const double scale = overlay.rasterScale, pixel = 1 / scale, lead = 0.5 * pixel;
    const auto lineMetrics = textKit ? text.lines() : std::vector<para::LineMetrics>{};
    SkPaint paint;
    paint.setAntiAlias(false);
    paint.setColor4f(color(run + kColor));
    paint.setStyle(SkPaint::kFill_Style);
    for (const Box& rect : text.rects(run[kStart], run[kEnd], para::RectHeightStyle::kTight)) {
        if (rect.right <= rect.left) continue;
        const ShapedLine* shaped = shapedFor(rect, lines);
        if (!shaped) continue;
        // shaped offsets are utf8 clusters in visual order, which descends for
        // rtl text. select the font from the decoration's visual span instead.
        const double middle = (rect.left + rect.right) / 2;
        const auto glyphRun = std::find_if(
                shaped->runs.begin(), shaped->runs.end(), [&](const ShapedRun& candidate) {
                    return candidate.positions.front().fX <= middle &&
                           middle < candidate.positions.back().fX;
                });
        if (glyphRun == shaped->runs.end()) continue;
        SkFontMetrics metrics;
        glyphRun->font.getMetrics(&metrics);
        SkScalar underlineThickness = 0, underlinePosition = 0;
        SkScalar strikeThickness = 0, strikePosition = 0;
        if (!metrics.hasUnderlineThickness(&underlineThickness)) underlineThickness = 0;
        if (!metrics.hasUnderlinePosition(&underlinePosition)) underlinePosition = 0;
        if (!metrics.hasStrikeoutThickness(&strikeThickness)) strikeThickness = 0;
        if (!metrics.hasStrikeoutPosition(&strikePosition)) strikePosition = 0;
        if (textKit) {
            const para::LineMetrics* metric = metricFor(rect, lineMetrics);
            if (!metric) continue;
            // textkit subtracts its integral baseline adjustment from the line
            // fragment bottom and the font's descent. these are font metrics,
            // not the line's half-leading ascent and descent.
            const double descent = metrics.fDescent;
            const double fragmentBottom = metric->fBaseline + metric->fHeight - metric->fAscent;
            const double base = fragmentBottom - descent -
                    std::floor(fragmentBottom - shaped->baseline - descent + 0.5);
            // NSLayoutManager's cached underline position is derived from its
            // rounded descender plus leading, then scaled by these native factors.
            const double position = std::ceil(-descent - double(metrics.fLeading)) *
                    5.3636991028295373 * 0.08805546253922189;
            const double descentPixels = descent * scale;
            double rows = underlineThickness * scale;
            double shift = -position * scale;
            if (descentPixels >= 2 && rows > 0.35) {
                rows = std::ceil(rows);
                if (rows >= descentPixels || (descentPixels <= 4 && rows >= 3) ||
                        (descentPixels <= 2.5 && rows >= 2))
                    rows -= 1;
                const double origin = -base * scale;
                shift = (std::fmod(rows, 2) == 0 ? std::floor(shift + 0.5)
                                                 : std::floor(shift) + 0.5) +
                        origin - std::floor(origin);
                if (shift < 1.5 || (shift == 1.5 && descentPixels > 4)) shift += 1;
            }
            const double centre = base + std::max(std::floor(rows / 2), shift) * pixel;
            const double top = centre - rows * pixel / 2, bottom = centre + rows * pixel / 2;
            const double right = rect.right - 1;
            double left = rect.left;
            // intercepts use paragraph coordinates, including the glyph baseline.
            // textkit breaks its stroke around descenders instead of overpainting.
            for (const ShapedRun& segment : shaped->runs) {
                const auto intercepts = segment.font.getIntercepts(
                        segment.glyphs, {segment.positions.data(), segment.glyphs.size()},
                        float(top), float(bottom));
                for (size_t index = 0; index + 1 < intercepts.size(); index += 2) {
                    const double start = intercepts[index], end = intercepts[index + 1];
                    if (end <= left) continue;
                    if (start >= right) break;
                    if (start > left)
                        canvas->drawRect(ltrb(left, top, std::min(start, right), bottom), paint);
                    left = std::max(left, end);
                }
            }
            if (left < right) canvas->drawRect(ltrb(left, top, right, bottom), paint);
            continue;
        }
        // the paint offset already moves the run rect onto its coretext span less
        // the floor lead, for left-aligned and centred lines alike, so the stroke
        // spans the rect plus that lead at each end
        const double left = rect.left, right = rect.right + 2 * lead;
        // offsets from the baseline, in device pixels
        const auto stroke = [&](double offset, double thickness) {
            const double top = shaped->baseline + std::floor(offset * scale + 0.5) * pixel;
            const double rows = std::max(1.0, std::floor(thickness * scale + 0.5));
            canvas->drawRect(ltrb(left, top, right, top + rows * pixel), paint);
        };
        if (decoration & kUnderline)
            stroke(double(underlinePosition) - double(underlineThickness) / 2, underlineThickness);
        if (decoration & kStrike) stroke(strikePosition, strikeThickness);
    }
}

// rn paints dashed decorations after glyphs with a 2:1 dash/gap at the font's
// underline and strike positions. textkit's double underline uses two
// one-point strokes separated by one point; skparagraph's decoration geometry
// and dash period differ at the same font size.
void drawDecorations(SkCanvas* canvas, const Text& text, const Overlay& overlay) {
    if (!canvas || !overlay.runs || overlay.count <= 0 ||
        !std::isfinite(overlay.rasterScale) || !(overlay.rasterScale > 0))
        return;
    const double scale = overlay.rasterScale, pixel = 1 / scale;
    std::vector<para::LineMetrics> lineMetrics;
    std::vector<ShapedLine> shaped;
    bool measured = false, shapedLive = false;
    for (int index = 0; index < overlay.count; ++index) {
        const double* run = overlay.runs + index * kRunLanes;
        const int kind = static_cast<int>(run[kKind]);
        if (kind == kNone) continue;
        if (kind == kSwiftUISolid || kind == kTextKitUnderline) {
            if (!shapedLive) shaped = text.shaped();
            shapedLive = true;
            drawSolid(canvas, text, overlay, run, shaped);
            continue;
        }
        if (!measured) lineMetrics = text.lines();
        measured = true;
        const bool dashed = kind == kDashed;
        const int decoration = static_cast<int>(run[kLine]);
        const double fontSize = std::isfinite(run[kFontSize]) && run[kFontSize] > 0 ? run[kFontSize] : 0.0;
        const double thickness = std::max(fontSize / 12, 1.5);
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setColor4f(color(run + kColor));
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeCap(SkPaint::kButt_Cap);
        paint.setStrokeWidth(dashed ? float(thickness) : 1);
        if (dashed) {
            const SkScalar intervals[] = {float(thickness * 2), float(thickness)};
            paint.setPathEffect(SkDashPathEffect::Make(intervals, 0));
        }
        for (const Box& rect : text.rects(run[kStart], run[kEnd], para::RectHeightStyle::kTight)) {
            if (rect.right <= rect.left) continue;
            const para::LineMetrics* metric = metricFor(rect, lineMetrics);
            if (!metric) continue;
            // ios strokes hang off the device pixel its glyphs landed on, one
            // raster pixel up, which is where the offsets below put textkit's
            // dashed and double underline and its strike (RAN on ios 27.0). the
            // overlay sits at the paragraph's paint origin, and yoga puts the box
            // itself on the device pixel grid
            const double baseline = overlay.snapBias
                    ? std::floor((overlay.origin + metric->fBaseline) * scale + 0.5) / scale -
                              pixel - overlay.origin
                    : metric->fBaseline;
            const auto line = [&](double y) {
                canvas->drawLine(float(rect.left), float(y), float(rect.right), float(y), paint);
            };
            if (decoration & kUnderline) {
                if (dashed) line(baseline + thickness + 1 + pixel);
                else {
                    // a one-point stroke stays crisp when its centre sits mid-pixel
                    // on an odd raster scale and on a pixel edge on an even one
                    const double centre = overlay.snapBias ? std::fmod(scale, 2) / 2 * pixel
                                                           : pixel / 2;
                    line(baseline + 2 + centre);
                    line(baseline + 2 + centre + 2);
                }
            }
            if (decoration & kStrike)
                line(baseline - (metric->fAscent - metric->fDescent) / 2 + 1 + pixel);
        }
    }
}

// react-native-enriched-markdown's CodeBackground. per line it takes
// boundingRectForGlyphRange, which TextKit builds from the font box at each
// glyph origin (Menlo at 13pt reaches 7.3pt before its first origin and 1.5pt
// past its last advance), united with the line fragment and raised to the
// block font's line height. the span's ends round at 2pt, and a border color
// strokes it at 0.5pt, open where it wraps. textkit draws it under the glyphs;
// the overlay comes after them, so the glyphs it covers paint again on top.
void drawCodeBackgrounds(SkCanvas* canvas, const Text& text, const Overlay& overlay) {
    if (!canvas || !overlay.runs || overlay.count <= 0 || !std::isfinite(overlay.snapBias)) return;
    const auto lines = text.shaped();
    std::vector<SkRRect> covered;
    SkPaint paint;
    paint.setAntiAlias(true);
    canvas->save();
    canvas->translate(0, float(-overlay.snapBias));
    for (int at = 0; at < overlay.count; ++at) {
        const double* run = overlay.runs + at * kRunLanes;
        if (!run[kCode]) continue;
        const auto rects = text.rects(run[kStart], run[kEnd], para::RectHeightStyle::kMax);
        for (size_t index = 0; index < rects.size(); ++index) {
            const Box& rect = rects[index];
            const bool first = index == 0, last = index == rects.size() - 1;
            const double middle = (rect.top + rect.bottom) / 2;
            const auto shaped = std::find_if(lines.begin(), lines.end(), [&](const ShapedLine& l) {
                return l.top <= middle && middle < l.bottom;
            });
            if (shaped == lines.end()) continue;
            const auto glyphRun = std::find_if(
                    shaped->runs.begin(), shaped->runs.end(), [&](const ShapedRun& candidate) {
                        return candidate.positions.front().fX < rect.right &&
                               rect.left < candidate.positions.back().fX;
                    });
            if (glyphRun == shaped->runs.end()) continue;
            SkFontMetrics box;
            glyphRun->font.getMetrics(&box);
            if (!box.hasBounds()) continue;
            // the last glyph's origin: the greatest one short of the run's right edge
            double lastOrigin = rect.left;
            for (size_t i = 0; i + 1 < glyphRun->positions.size(); ++i) {
                const double origin = glyphRun->positions[i].fX;
                if (origin < rect.right - 0.01 && origin > lastOrigin) lastOrigin = origin;
            }
            const double left = first ? rect.left + box.fXMin : rect.left;
            const double right = last ? lastOrigin + box.fXMax : rect.right;
            const double top = std::min(rect.top, shaped->baseline + box.fTop);
            const double bottom = std::max(
                    {rect.bottom, shaped->baseline + box.fBottom, top + overlay.referenceHeight});
            const float start = first ? 2 : 0, end = last ? 2 : 0;
            const SkVector radii[4] = {{start, start}, {end, end}, {end, end}, {start, start}};
            SkRRect shape;
            shape.setRectRadii(ltrb(left, top, right, bottom), radii);
            paint.setStyle(SkPaint::kFill_Style);
            paint.setColor4f(color(run + kBackground));
            canvas->drawRRect(shape, paint);
            covered.push_back(shape);
            if (!run[kBorder]) continue;
            const double inset = 0.25;
            shape.setRectRadii(ltrb(left + inset, top + inset, right - inset, bottom - inset), radii);
            paint.setStyle(SkPaint::kStroke_Style);
            paint.setStrokeWidth(0.5);
            paint.setColor4f(color(run + kBorderColor));
            canvas->save();
            canvas->clipRect(ltrb(first ? left - 1 : left, top - 1, last ? right + 1 : right,
                                  bottom + 1),
                             SkClipOp::kIntersect, true);
            canvas->drawRRect(shape, paint);
            canvas->restore();
        }
    }
    for (const SkRRect& shape : covered) {
        canvas->save();
        canvas->clipRRect(shape, SkClipOp::kIntersect, true);
        text.draw(canvas, overlay.dpr);
        canvas->restore();
    }
    canvas->restore();
}

}  // namespace

void draw(const double* data) {
    const Overlay overlay{peach::lanePointer<SkCanvas>(data[0]), static_cast<uintptr_t>(data[1]),
                          data[2] != 0, data[3], data[4], data[5], data[6], data[7],
                          peach::lanePointer<const double>(data[8]), static_cast<int>(data[9])};
    const Text text(overlay.paragraph, overlay.attributed);
    bool code = false;
    for (int index = 0; index < overlay.count; ++index)
        code = code || overlay.runs[index * kRunLanes + kCode] != 0;
    if (code) drawCodeBackgrounds(overlay.canvas, text, overlay);
    drawDecorations(overlay.canvas, text, overlay);
}

}  // namespace peach_text_decoration
