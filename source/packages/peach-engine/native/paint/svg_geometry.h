#pragma once

#include "svg_path_data.h"
#include <string_view>

namespace peach_svg::geometry {

struct ViewBox {
    double translateX = 0, translateY = 0, scaleX = 1, scaleY = 1;
    double viewBoxWidth = 0, viewBoxHeight = 0;
};

inline std::string spaces(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        size_t bytes = 1;
        const auto c = path_data::codePointAt(text, i, bytes);
        if (c != 0x180e && path_data::jsSpace(c)) result.push_back(' ');
        else result.append(text, i, bytes);
        i += bytes;
    }
    return result;
}

inline std::vector<std::string> terms(const std::string& text) {
    std::vector<std::string> out;
    size_t i = text.find_first_not_of(" ,");
    while (i != std::string::npos) {
        const size_t end = text.find_first_of(" ,", i);
        out.emplace_back(text.substr(i, end - i));
        if (end == std::string::npos) break;
        i = text.find_first_not_of(" ,", end);
    }
    return out;
}

inline double normalizeZero(double v) { return v == 0 ? 0 : v; }

// resolveSvgViewBoxTransform
inline ViewBox fitViewBox(double vw, double vh, double bx, double by, double bw, double bh,
                   const std::string& aspect) {
    ViewBox out;
    if (bw == 0 || bh == 0 || !std::isfinite(vw) || !std::isfinite(vh) || !std::isfinite(bw) ||
        !std::isfinite(bh))
        return out;
    auto parts = terms(spaces(aspect));
    if (!parts.empty() && parts[0] == "defer") parts.erase(parts.begin());
    const std::string align = parts.empty() ? "xMidYMid" : parts[0];
    const double sx = vw / bw, sy = vh / bh;
    if (align == "none") {
        out.translateX = normalizeZero(-bx * sx);
        out.translateY = normalizeZero(-by * sy);
        out.scaleX = sx;
        out.scaleY = sy;
        return out;
    }
    const bool slice = parts.size() > 1 && parts[1] == "slice";
    const double scale = slice ? std::max(sx, sy) : std::min(sx, sy);
    const double extraX = vw - bw * scale, extraY = vh - bh * scale;
    double alignX = 0, alignY = 0;
    if (align.rfind("xMid", 0) == 0) alignX = extraX / 2;
    else if (align.rfind("xMax", 0) == 0) alignX = extraX;
    if (align.find("YMid") != std::string::npos) alignY = extraY / 2;
    else if (align.find("YMax") != std::string::npos) alignY = extraY;
    out.translateX = normalizeZero(alignX - bx * scale);
    out.translateY = normalizeZero(alignY - by * scale);
    out.scaleX = scale;
    out.scaleY = scale;
    return out;
}

inline std::array<double, 2> aspectRatio(std::string_view text) {
    constexpr std::string_view codes[] = {"xMinYMin", "xMidYMin", "xMaxYMin",
        "xMinYMid", "xMidYMid", "xMaxYMid", "xMinYMax", "xMidYMax", "xMaxYMax"};
    double align = 5;
    if (text.find("none") != text.npos) align = 0;
    else for (size_t i = 0; i < std::size(codes); ++i) {
        if (text.find(codes[i]) != text.npos) { align = double(i + 1); break; }
    }
    return {align, double(text.find("slice") != text.npos)};
}

using Matrix = std::array<double, 6>;
constexpr Matrix identity = {1, 0, 0, 1, 0, 0};
inline Matrix multiply(const Matrix& a, const Matrix& b) {
    return {a[0]*b[0] + a[2]*b[1], a[1]*b[0] + a[3]*b[1],
            a[0]*b[2] + a[2]*b[3], a[1]*b[2] + a[3]*b[3],
            a[0]*b[4] + a[2]*b[5] + a[4], a[1]*b[4] + a[3]*b[5] + a[5]};
}
}
