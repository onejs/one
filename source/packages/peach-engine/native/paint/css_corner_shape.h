#pragma once

#include "include/core/SkPathBuilder.h"
#include "include/pathops/SkPathOps.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace peach_paint::css_corner {

using Curvatures = std::array<float, 4>;
inline constexpr Curvatures round{2, 2, 2, 2};

inline void append(SkPathBuilder& path, SkPoint start, SkPoint outer,
                   SkPoint end, SkPoint center, float power) {
    path.lineTo(start);
    if (power < 1) {
        std::swap(outer, center);
        power = 1 / std::max(power, 0.001f);
    }
    if (power >= 1000 || start == outer || end == outer) {
        path.lineTo(outer).lineTo(end);
        return;
    }
    if (power == 1) {
        path.lineTo(end);
        return;
    }
    if (power == 2) {
        path.conicTo(outer, end, std::numbers::sqrt2_v<float> / 2);
        return;
    }
    // match blink's cubic approximation to each half of the superellipse
    const float exponent = std::log2(power);
    constexpr double midpoint = 2.010479023614843;
    constexpr double slopeMin = 0.9106507102917086;
    constexpr double slopeMax = 1.2430920942724248;
    const float slope = std::lerp(slopeMax, slopeMin,
        (1 + std::tanh(2.9149468637949814 * (exponent - midpoint))) / 2);
    const auto logistic = [&](double position) -> float {
        return 1 / (1 + std::exp(-slope * (position - midpoint)));
    };
    const float base = logistic(0);
    const float first = (logistic(exponent) - base) / (1 - base);
    const float distance = 0.32922901179443753 *
        std::exp(-0.2823023142212073 * std::pow(exponent, 1.3473704261055421));
    const float diagonal = std::pow(0.5f, 1 / power);
    const auto u = outer - start;
    const auto v = outer - end;
    const auto point = [&](float x, float y) {
        return SkPoint{center.x() + u.x() * x + v.x() * y,
                       center.y() + u.y() * x + v.y() * y};
    };
    path.cubicTo(point(first, 1), point(diagonal - distance, diagonal + distance),
                 point(diagonal, diagonal));
    path.cubicTo(point(diagonal + distance, diagonal - distance), point(1, first), end);
}

template <typename Radius>
SkPath contour(const SkRect& rect, const std::array<Radius, 4>& radii, const Curvatures& curves) {
    if (rect.isEmpty()) return {};
    const std::array<SkPoint, 4> corners{{
        {rect.left(), rect.top()}, {rect.right(), rect.top()},
        {rect.right(), rect.bottom()}, {rect.left(), rect.bottom()},
    }};
    const std::array<SkVector, 4> starts{{
        {0, float(radii[0].height)}, {-float(radii[1].width), 0},
        {0, -float(radii[2].height)}, {float(radii[3].width), 0},
    }};
    const std::array<SkVector, 4> ends{{
        {float(radii[0].width), 0}, {0, float(radii[1].height)},
        {-float(radii[2].width), 0}, {0, -float(radii[3].height)},
    }};
    SkPathBuilder path;
    path.moveTo(corners[0] + starts[0]);
    for (size_t i = 0; i < corners.size(); ++i) {
        append(path, corners[i] + starts[i], corners[i], corners[i] + ends[i],
               corners[i] + starts[i] + ends[i], curves[i]);
    }
    return path.close().detach();
}

template <typename Radius>
SkPath insetContour(const SkRect& rect, const std::array<Radius, 4>& radii,
                    const Curvatures& curves, const std::array<double, 4>& insets) {
    if (rect.isEmpty()) return {};
    const std::array<SkPoint, 4> corners{{
        {rect.left(), rect.top()}, {rect.right(), rect.top()},
        {rect.right(), rect.bottom()}, {rect.left(), rect.bottom()},
    }};
    constexpr std::array<SkVector, 4> normals{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
    auto result = SkPath::Rect(rect);
    for (size_t i = 0; i < corners.size(); ++i) {
        const float power = curves[i];
        const float first = float(i % 2 ? radii[i].height : radii[i].width);
        const float last = float(i % 2 ? radii[i].width : radii[i].height);
        if (!(first > 0 && last > 0) || power >= 1000) continue;
        const float before = insets[(i + 3) % 4], after = insets[i];
        const float shift = std::clamp(after - before, -first, last);
        if (power <= 1 && (shift == -first || shift == last)) continue;
        const float diagonal = power < 1 ? 1 - std::pow(0.5f, power) : std::pow(0.5f, 1 / power);
        constexpr float root2 = std::numbers::sqrt2_v<float>;
        const float control = std::clamp(diagonal / (root2 - 1) - 1 / root2, 0.0f, 1.0f);
        float startControl = control;
        if (shift != 0 && control > 0 && control < 1) {
            const float neutral = std::sqrt(std::max(0.0f, first * first + last * last - shift * shift));
            const float u = first * neutral + last * shift, v = last * neutral - first * shift;
            const float bevel = first * v / (first * v + last * u);
            startControl = power < 1 ? 2 * bevel * control : 1 - 2 * (1 - bevel) * (1 - control);
        }
        const float endControl = 2 * control - startControl;
        const auto normalize = [](float x, float y) {
            const float length = std::hypot(x, y);
            return length > 0 ? SkVector{x / length, y / length} : SkVector{0, 0};
        };
        const auto startNormal = normalize(startControl * last, (1 - startControl) * first);
        const auto endNormal = normalize((1 - endControl) * last, endControl * first);
        const float startX = (startNormal.x() - 1) * before;
        const float startY = last - after + startNormal.y() * before;
        const float endX = first - before + endNormal.x() * after;
        const float endY = (endNormal.y() - 1) * after;
        if (!(endX > startX && startY > endY)) continue;
        const auto& n = normals[i];
        const auto& m = normals[(i + 1) % 4];
        const auto point = [&](float x, float y) {
            return SkPoint{corners[i].x() + n.x() * x + m.x() * y,
                           corners[i].y() + n.y() * x + m.y() * y};
        };
        const auto start = point(startX, startY);
        const auto end = point(endX, endY);
        SkPathBuilder cut;
        cut.moveTo(start);
        append(cut, start, point(startX, endY), end, point(endX, startY), power);
        cut.lineTo(corners[i]).close();
        if (const auto clipped = Op(result, cut.detach(), kDifference_SkPathOp)) result = *clipped;
    }
    return result;
}

}  // namespace peach_paint::css_corner
