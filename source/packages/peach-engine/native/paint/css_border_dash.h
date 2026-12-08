#pragma once

#include <cmath>

namespace peach_paint {

inline constexpr int kCssDashedBorderStroke = 4;
inline constexpr int kCssDottedBorderStroke = 5;

struct BorderDash {
    double length;
    double gap;
};

inline double fitBorderGap(double extent, double dash, double gap) {
    const double count = std::floor((extent + gap) / (dash + gap));
    const double spaced = (extent - count * dash) / (count - 1);
    const double tighter = (extent - (count + 1) * dash) / count;
    return tighter > 0 && std::abs(tighter - gap) <= std::abs(spaced - gap) ? tighter : spaced;
}

inline BorderDash cssBorderDash(double extent, double width) {
    const double dash = (width < 3 ? 3 : 2) * width;
    const double gap = (width < 3 ? 2 : 1) * width;
    if (extent <= 2 * dash) return {extent, 0};
    if (extent <= 2 * dash + gap) {
        const double scale = extent / (2 * dash + gap);
        return {dash * scale, gap * scale};
    }
    // blink fits a full dash at each end of a straight box side.
    return {dash, fitBorderGap(extent, dash, gap)};
}

inline double cssBorderDotStep(double extent, double width) {
    if (extent <= 2 * width) return 2 * width;
    return width + fitBorderGap(extent, width, width) - 0.01;
}

inline int cssSquareBorderStroke(int stroke, const double* widths) {
    if (stroke == 1) return kCssDashedBorderStroke;
    if (stroke == 2 && widths[0] > 3) return kCssDottedBorderStroke;
    return stroke;
}

inline bool hasUniformSquareBorder(const double* widths, const double* radii) {
    return widths[0] > 0 && widths[0] == widths[1] && widths[0] == widths[2] &&
        widths[0] == widths[3] && radii[0] == 0 && radii[1] == 0 && radii[2] == 0 && radii[3] == 0;
}

}  // namespace peach_paint
