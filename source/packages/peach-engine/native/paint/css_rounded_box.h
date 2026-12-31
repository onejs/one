#ifndef PEACH_PAINT_CSS_ROUNDED_BOX_H_
#define PEACH_PAINT_CSS_ROUNDED_BOX_H_

#include "../core/style/border_style.h"
#include "../layout/layout.h"
#include "box_geometry.h"
#include "css_corner_shape.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPath.h"
#include "include/core/SkRRect.h"
#include "include/pathops/SkPathOps.h"

namespace peach_paint {

struct CssRoundedBox {
    SkRect rect;
    peach_style_store::CornerRadii corners;
    const css_corner::Curvatures* curves = nullptr;
    std::array<double, 4> contourInsets{};

    CssRoundedBox inset(const double* edges, bool spreadCorners = false) const {
        CssRoundedBox result = *this;
        result.rect = SkRect::MakeLTRB(rect.left() + edges[3], rect.top() + edges[0],
                                      rect.right() - edges[1], rect.bottom() - edges[2]);
        if (curves) {
            for (size_t i = 0; i < result.contourInsets.size(); ++i) result.contourInsets[i] += edges[i];
            return result;
        }
        const auto adjust = [spreadCorners](double radius, double inset, double coverage) {
            return spreadCorners && inset < 0 ? peach_box::cssSpreadRadius(radius, -inset, coverage)
                                              : radius - inset;
        };
        for (size_t i = 0; i < corners.size(); ++i) {
            auto& radius = result.corners[i];
            const double coverage = spreadCorners && !rect.isEmpty()
                ? 2 * std::min(radius.width / rect.width(), radius.height / rect.height()) : 0;
            radius.width = adjust(radius.width, edges[i == 0 || i == 3 ? 3 : 1], coverage);
            radius.height = adjust(radius.height, edges[i < 2 ? 0 : 2], coverage);
            if (radius.width <= 0 || radius.height <= 0) radius = {};
        }
        return result;
    }

    SkRRect rrect() const {
        SkVector radii[4];
        for (size_t i = 0; i < corners.size(); ++i)
            radii[i] = {float(corners[i].width), float(corners[i].height)};
        SkRRect result;
        result.setRectRadii(rect, radii);
        return result;
    }

    bool fits() const {
        const float width = rect.width(), height = rect.height();
        return rect.isEmpty() || (corners[0].width + corners[1].width <= width &&
            corners[3].width + corners[2].width <= width &&
            corners[0].height + corners[3].height <= height &&
            corners[1].height + corners[2].height <= height);
    }

    SkPath innerPath() const {
        // an inset can cut across the middle of a corner's arc.
        auto path = SkPath::Rect(rect);
        const float width = rect.width(), height = rect.height();
        for (size_t i = 0; i < corners.size(); ++i) {
            const auto& radius = corners[i];
            if (radius.width == 0 || radius.height == 0) continue;
            auto bounds = rect;
            const float extraWidth = std::max(0.0, radius.width - width);
            const float extraHeight = std::max(0.0, radius.height - height);
            if (i == 0 || i == 3) bounds.fRight += extraWidth;
            else bounds.fLeft -= extraWidth;
            if (i < 2) bounds.fBottom += extraHeight;
            else bounds.fTop -= extraHeight;
            CssRoundedBox corner{bounds, {}, curves};
            corner.corners[i] = radius;
            const auto arc = curves ? css_corner::contour(bounds, corner.corners, *curves)
                                    : SkPath::RRect(corner.rrect());
            const auto sliced = Op(path, arc, kIntersect_SkPathOp);
            if (!sliced) return {};
            path = *sliced;
        }
        return path;
    }

    SkPath path() const {
        if (curves && contourInsets != std::array<double, 4>{})
            return css_corner::insetContour(rect, corners, *curves, contourInsets);
        if (!fits()) return innerPath();
        return curves ? css_corner::contour(rect, corners, *curves) : SkPath::RRect(rrect());
    }

    void draw(SkCanvas* canvas, const SkPaint& paint) const {
        if (!curves && fits()) canvas->drawRRect(rrect(), paint);
        else canvas->drawPath(path(), paint);
    }

    void clip(SkCanvas* canvas, SkClipOp operation = SkClipOp::kIntersect) const {
        if (!curves && fits()) {
            const auto rounded = rrect();
            canvas->clipRRect(rounded, operation, !rounded.isRect());
        } else {
            canvas->clipPath(path(), operation, true);
        }
    }

    CssRoundedBox spread(double amount, double offsetX, double offsetY) const {
        CssRoundedBox result = *this;
        result.rect.outset(amount, amount);
        result.rect.offset(offsetX, offsetY);
        if (rect.isEmpty()) return result;
        if (curves && contourInsets != std::array<double, 4>{}) {
            for (double& inset : result.contourInsets) inset -= amount;
            return result;
        }
        for (auto& radius : result.corners) {
            const double coverage = 2 * std::min(radius.width / rect.width(), radius.height / rect.height());
            radius.width = peach_box::cssSpreadRadius(radius.width, amount, coverage);
            radius.height = peach_box::cssSpreadRadius(radius.height, amount, coverage);
        }
        return result;
    }
};

inline std::optional<CssRoundedBox> cssRoundedBox(int slot, double x, double y,
                                                 double width, double height) {
    if (const auto corners = peach_style_store::cssCornerRadii(slot, width, height,
                                                               peach_layout::usesCssLayout(slot)))
        return CssRoundedBox{SkRect::MakeXYWH(x, y, width, height), *corners,
                             peach_style_store::cssCornerCurvatures(slot)};
    return {};
}

void drawCssRoundedBorder(SkCanvas* canvas, const CssRoundedBox& box, double dpr,
                          const double* widths, const float* colors, int style, bool uniform);
void drawCssRoundedOutline(SkCanvas* canvas, const CssRoundedBox& box, const float* color,
                           double width, double offset, int style);

}  // namespace peach_paint

#endif
