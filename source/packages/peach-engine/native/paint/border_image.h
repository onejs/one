#pragma once

#include "../core/style/border_values.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace peach_paint {

struct SvgImage;

struct BorderImageTile {
    double first, size, step, count;
};

inline BorderImageTile borderImageTile(peach_style_store::border::ImageRepeat repeat,
                                      double extent, double natural) {
    using Repeat = peach_style_store::border::ImageRepeat;
    if (repeat == Repeat::Stretch) return {0, extent, extent, 1};
    if (repeat == Repeat::Round) {
        const double count = std::max(1.0, std::round(extent / natural));
        const double size = extent / count;
        return {0, size, size, count};
    }
    if (repeat == Repeat::Space) {
        const double count = std::floor(extent / natural);
        const double gap = (extent - count * natural) / (count + 1);
        return {gap, natural, natural + gap, count};
    }
    const double centered = (extent - natural) / 2;
    const double first = centered - std::ceil(centered / natural) * natural;
    return {first, natural, natural, std::ceil((extent - first) / natural)};
}

struct BorderImage {
    int slot;
    std::array<double, 4> slices;
    bool fill = false;
    uint32_t resource = 0;
    sk_sp<SkImage> image;
    std::shared_ptr<SvgImage> vector;
    std::string gradient;
    std::array<double, 3> rasterKey{};
    SkSize sourceSize{};
    std::array<peach_style_store::border::ImageWidth, 4> widths;
    std::array<peach_style_store::border::ImageOutset, 4> outsets;
    std::array<peach_style_store::border::ImageRepeat, 2> repeat{};

    double outset(int side, const double* border) const {
        const auto& edge = outsets[side];
        return edge.length ? edge.value : edge.value * border[side];
    }

    bool generated() const { return vector || !gradient.empty(); }

    SkRect area(const SkRect& box, const double* border) const {
        return SkRect::MakeLTRB(std::round(box.left() - outset(3, border)),
            std::round(box.top() - outset(0, border)), std::round(box.right() + outset(1, border)),
            std::round(box.bottom() + outset(2, border)));
    }

    template <typename Draw>
    void pieces(double imageWidth, double imageHeight, const SkRect& box,
                const double* border, Draw&& draw) const {
        using Repeat = peach_style_store::border::ImageRepeat;
        const auto bounds = area(box, border);
        const auto slice = [&](int side, double dimension) {
            const double value = slices[side];
            return std::min(value < 0 ? -dimension * value : value, dimension);
        };
        const double top = slice(0, imageHeight), right = slice(1, imageWidth);
        const double bottom = slice(2, imageHeight), left = slice(3, imageWidth);
        const auto sourceX = std::array<float, 4>{0.f, float(left), float(imageWidth - right), float(imageWidth)};
        const auto sourceY = std::array<float, 4>{0.f, float(top), float(imageHeight - bottom), float(imageHeight)};
        const auto width = [&](int side, double extent, double slice) {
            using Unit = peach_style_store::border::ImageWidth::Unit;
            const auto& width = widths[side];
            if (width.unit == Unit::Auto) return slice;
            if (width.unit == Unit::Border) return width.value * border[side];
            return std::max(0.0, width.value + width.fraction * extent);
        };
        const double topWidth = width(0, bounds.height(), top), rightWidth = width(1, bounds.width(), right);
        const double bottomWidth = width(2, bounds.height(), bottom), leftWidth = width(3, bounds.width(), left);
        const auto fit = [](double first, double second, double extent) {
            return first + second > extent ? extent / (first + second) : 1.0;
        };
        const double scale = std::min(fit(leftWidth, rightWidth, bounds.width()),
                                      fit(topWidth, bottomWidth, bounds.height()));
        const auto snap = [scale](double start, double end, double extent) {
            start *= scale;
            end *= scale;
            // abutting edges share any fractional pixel without leaving a gap
            if (extent - start - end <= 1.0 / 64) {
                start = std::round(start);
                return std::array{start, extent - start};
            }
            return std::array{std::floor(start), std::floor(end)};
        };
        const auto [snappedLeft, snappedRight] = snap(leftWidth, rightWidth, bounds.width());
        const auto [snappedTop, snappedBottom] = snap(topWidth, bottomWidth, bounds.height());
        const auto destX = std::array<float, 4>{bounds.left(), float(bounds.left() + snappedLeft),
            float(bounds.right() - snappedRight), bounds.right()};
        const auto destY = std::array<float, 4>{bounds.top(), float(bounds.top() + snappedTop),
            float(bounds.bottom() - snappedBottom), bounds.bottom()};
        const auto edgeScale = [](double first, double firstWidth, double last, double lastWidth) {
            if (first > 0 && firstWidth > 0) return firstWidth / first;
            if (last > 0 && lastWidth > 0) return lastWidth / last;
            return 1.0;
        };
        const double middleX = edgeScale(top, snappedTop, bottom, snappedBottom);
        const double middleY = edgeScale(left, snappedLeft, right, snappedRight);
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                if (col == 1 && row == 1 && !fill) continue;
                const auto source = SkRect::MakeLTRB(sourceX[col], sourceY[row], sourceX[col + 1], sourceY[row + 1]);
                const auto dest = SkRect::MakeLTRB(destX[col], destY[row], destX[col + 1], destY[row + 1]);
                if (source.isEmpty() || dest.isEmpty()) continue;
                const auto modeX = col == 1 ? repeat[0] : Repeat::Stretch;
                const auto modeY = row == 1 ? repeat[1] : Repeat::Stretch;
                const double imageScaleX = row == 1 ? middleX : dest.height() / source.height();
                const double imageScaleY = col == 1 ? middleY : dest.width() / source.width();
                const auto x = borderImageTile(modeX, dest.width(), source.width() * imageScaleX);
                const auto y = borderImageTile(modeY, dest.height(), source.height() * imageScaleY);
                if (x.count > 0 && y.count > 0) draw(source, dest, x, y);
            }
        }
    }
};

void resolveBorderImage(BorderImage& image, double width, double height, const double* border, double density);

inline std::vector<BorderImage> cssBorderImages;

[[clang::noinline]] inline auto cssBorderImagePosition(int slot) {
    return std::lower_bound(cssBorderImages.begin(), cssBorderImages.end(), slot,
        [](const BorderImage& image, int wanted) { return image.slot < wanted; });
}

}  // namespace peach_paint
