#pragma once

#include "include/core/SkMatrix.h"
#include "include/core/SkPathBuilder.h"
#include "include/pathops/SkPathOps.h"
#include "src/core/SkGlyph.h"

#include "hb.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace peach_text {

// core graphics flattens glyph curves before integrating 12-bit edge coverage.
// keep variable outlines in font units until this transform; device-sized
// freetype outlines have lost the fractions needed at shallow curve edges.
inline float quantizeCoord(float value) {
    return static_cast<float>(std::trunc(static_cast<double>(value) * 4096.0 + 0.5) / 4096.0);
}

template <typename Sink>
struct Flattener {
    SkMatrix matrix;
    Sink sink;
    SkPoint current{};
    bool open = false;

    SkPoint point(float x, float y) const {
        return matrix.mapPoint({x / 64.0f, -y / 64.0f});
    }

    void line(SkPoint p) {
        sink.lineTo(quantizeCoord(p.x()), quantizeCoord(p.y()));
    }

    void quadratic(SkPoint a, SkPoint b, SkPoint c) {
        const double x = static_cast<double>(a.x()) + c.x() - 2.0 * b.x();
        const double y = static_cast<double>(a.y()) + c.y() - 2.0 * b.y();
        if (x * x <= 0.64 && y * y <= 0.64) {
            line(c);
            return;
        }
        const SkPoint ab = (a + b) * 0.5f, bc = (b + c) * 0.5f;
        const SkPoint middle = (ab + bc) * 0.5f;
        quadratic(a, ab, middle);
        quadratic(middle, bc, c);
    }

    // cubic (cff) outlines span whole arcs, so every piece flattened at the
    // quadratic 0.8px second difference would sit near its chord bound and
    // drop about 1.7% of the ink core graphics draws. 0.05px keeps the loss
    // at the 4096 grid floor.
    void cubic(SkPoint a, SkPoint b, SkPoint c, SkPoint d) {
        const SkPoint first = a + c - b * 2, second = b + d - c * 2;
        if (first.x() * first.x() <= 0.0025 && first.y() * first.y() <= 0.0025 &&
            second.x() * second.x() <= 0.0025 && second.y() * second.y() <= 0.0025) {
            line(d);
            return;
        }
        const SkPoint ab = (a + b) * 0.5f, bc = (b + c) * 0.5f, cd = (c + d) * 0.5f;
        const SkPoint abc = (ab + bc) * 0.5f, bcd = (bc + cd) * 0.5f;
        const SkPoint middle = (abc + bcd) * 0.5f;
        cubic(a, ab, abc, middle);
        cubic(middle, bcd, cd, d);
    }

    static void move(hb_draw_funcs_t*, void* context, hb_draw_state_t*,
                     float x, float y, void*) {
        auto& self = *static_cast<Flattener*>(context);
        if (self.open) self.sink.close();
        self.current = self.point(x, y);
        self.sink.moveTo(quantizeCoord(self.current.x()), quantizeCoord(self.current.y()));
        self.open = true;
    }

    static void lineTo(hb_draw_funcs_t*, void* context, hb_draw_state_t*,
                       float x, float y, void*) {
        auto& self = *static_cast<Flattener*>(context);
        self.current = self.point(x, y);
        self.line(self.current);
    }

    static void conicTo(hb_draw_funcs_t*, void* context, hb_draw_state_t*,
                        float x, float y, float endX, float endY, void*) {
        auto& self = *static_cast<Flattener*>(context);
        const SkPoint p = self.point(endX, endY);
        self.quadratic(self.current, self.point(x, y), p);
        self.current = p;
    }

    static void cubicTo(hb_draw_funcs_t*, void* context, hb_draw_state_t*,
                        float x1, float y1, float x2, float y2,
                        float endX, float endY, void*) {
        auto& self = *static_cast<Flattener*>(context);
        const SkPoint p = self.point(endX, endY);
        self.cubic(self.current, self.point(x1, y1), self.point(x2, y2), p);
        self.current = p;
    }

    static void close(hb_draw_funcs_t*, void* context, hb_draw_state_t*, void*) {
        auto& self = *static_cast<Flattener*>(context);
        self.sink.close();
        self.open = false;
    }

    static hb_draw_funcs_t* drawFuncs() {
        static hb_draw_funcs_t* funcs = [] {
            auto* result = hb_draw_funcs_create();
            hb_draw_funcs_set_move_to_func(result, move, nullptr, nullptr);
            hb_draw_funcs_set_line_to_func(result, lineTo, nullptr, nullptr);
            hb_draw_funcs_set_quadratic_to_func(result, conicTo, nullptr, nullptr);
            hb_draw_funcs_set_cubic_to_func(result, cubicTo, nullptr, nullptr);
            hb_draw_funcs_set_close_path_func(result, close, nullptr, nullptr);
            hb_draw_funcs_make_immutable(result);
            return result;
        }();
        return funcs;
    }
};

struct Point {
    int32_t x, y;
};
struct Edge {
    Point a, b;
    int32_t slope, inverse;
};

struct PathSink {
    SkPathBuilder path;
    void moveTo(float x, float y) { path.moveTo(x, y); }
    void lineTo(float x, float y) { path.lineTo(x, y); }
    void close() { path.close(); }
};

struct BoundsSink {
    float left = 0, top = 0, right = 0, bottom = 0;
    bool any = false;
    void add(float x, float y) {
        if (!any) {
            left = right = x;
            top = bottom = y;
            any = true;
            return;
        }
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
    }
    void moveTo(float x, float y) { add(x, y); }
    void lineTo(float x, float y) { add(x, y); }
    void close() {}
};

inline SkPath outline(hb_font_t* font, SkGlyphID glyphID, SkMatrix matrix) {
    Flattener<PathSink> builder{matrix, {}};
    hb_font_draw_glyph(font, glyphID, Flattener<PathSink>::drawFuncs(), &builder);
    if (builder.open) builder.sink.close();
    return builder.sink.path.detach();
}

inline SkRect outlineBounds(hb_font_t* font, SkGlyphID glyphID, SkMatrix matrix) {
    Flattener<BoundsSink> builder{matrix, {}};
    hb_font_draw_glyph(font, glyphID, Flattener<BoundsSink>::drawFuncs(), &builder);
    return builder.sink.any
        ? SkRect::MakeLTRB(builder.sink.left, builder.sink.top,
                           builder.sink.right, builder.sink.bottom)
        : SkRect::MakeEmpty();
}

using Contours = std::vector<std::vector<Point>>;

struct ContourSink {
    Contours& contours;
    size_t& contourCount;
    static Point fixed(float x, float y) {
        return {static_cast<int32_t>(std::round(static_cast<double>(x) * 4096.0)),
                static_cast<int32_t>(std::round(static_cast<double>(y) * 4096.0))};
    }
    void moveTo(float x, float y) {
        if (contourCount == contours.size()) contours.emplace_back();
        else contours[contourCount].clear();
        contours[contourCount].push_back(fixed(x, y));
        ++contourCount;
    }
    void lineTo(float x, float y) {
        if (contourCount == 0) moveTo(0, 0);
        contours[contourCount - 1].push_back(fixed(x, y));
    }
    void close() {
        if (contourCount == 0) return;
        auto& c = contours[contourCount - 1];
        // match SkPath::Iter(path, /*forceClose=*/true): append closing point when open
        if (!c.empty() && (c.back().x != c.front().x || c.back().y != c.front().y))
            c.push_back(c.front());
    }
};

struct RasterScratch {
    struct Span {
        Point a, b;
        int32_t low, high;
        size_t previous, next;
    };
    Contours contours;
    std::vector<Span> spans;
    std::vector<size_t> order;
    std::vector<std::vector<Edge>> bands;
    std::vector<int32_t> delta;
};

inline RasterScratch& rasterScratch() {
    static thread_local RasterScratch scratch;
    return scratch;
}

// a flattened outline needs pathops only where its winding regions overlap.
// edges sorted by their lowest y meet only the edges that start below their top.
// touching or collinear edges also go through pathops, which can split or merge
// them before band clipping.
inline bool separateEdges(const Contours& contours, size_t contourCount, RasterScratch& scratch) {
    const auto apart = [](int64_t u, int64_t v) {
        return (u < 0 && v < 0) || (u > 0 && v > 0);
    };
    const auto side = [](Point a, Point b, Point p) {
        return int64_t(b.x - a.x) * (p.y - a.y) - int64_t(b.y - a.y) * (p.x - a.x);
    };
    auto& spans = scratch.spans;
    spans.clear();
    for (size_t ci = 0; ci < contourCount; ++ci) {
        const auto& loop = contours[ci];
        if (loop.size() < 4 || loop.front().x != loop.back().x || loop.front().y != loop.back().y)
            return false;
        const size_t base = spans.size(), count = loop.size() - 1;
        for (size_t i = 0; i < count; ++i) {
            const Point a = loop[i], b = loop[i + 1];
            const Point c = i + 1 == count ? loop[1] : loop[i + 2];
            if (float(b.x - a.x) * (c.y - b.y) == float(b.y - a.y) * (c.x - b.x)) return false;
            spans.push_back({a, b, std::min(a.y, b.y), std::max(a.y, b.y),
                             base + (i + count - 1) % count, base + (i + 1) % count});
        }
    }
    auto& order = scratch.order;
    order.resize(spans.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(),
              [&](size_t u, size_t v) { return spans[u].low < spans[v].low; });
    for (size_t i = 0; i < order.size(); ++i) {
        const auto& [a, b, low, high, previous, next] = spans[order[i]];
        for (size_t j = i + 1; j < order.size() && spans[order[j]].low <= high; ++j) {
            if (order[j] == previous || order[j] == next) continue;
            const Point p = spans[order[j]].a, q = spans[order[j]].b;
            if (std::max(a.x, b.x) < std::min(p.x, q.x) || std::min(a.x, b.x) > std::max(p.x, q.x)) continue;
            if (!apart(side(a, b, p), side(a, b, q)) &&
                !apart(side(p, q, a), side(p, q, b))) return false;
        }
    }
    return true;
}

inline bool orientContours(Contours& contours, size_t contourCount,
                           bool original, RasterScratch& scratch) {
    if (original && !separateEdges(contours, contourCount, scratch)) return false;
    // nonzero winding and even-odd coverage agree when directions alternate
    // with nesting. simplify returns even-odd contours in arbitrary directions.
    bool reversed = false;
    bool anyValid = false;
    for (size_t ci = 0; ci < contourCount; ++ci) {
        auto& contour = contours[ci];
        if (contour.size() < 2) continue;
        int64_t area = 0;
        size_t edge = 0;
        int64_t longest = 0;
        for (size_t i = 0; i < contour.size(); ++i) {
            const Point a = contour[i], b = contour[(i + 1) % contour.size()];
            area += static_cast<int64_t>(a.x) * b.y - static_cast<int64_t>(b.x) * a.y;
            const int64_t dx = b.x - a.x, dy = b.y - a.y;
            const int64_t length = dx * dx + dy * dy;
            if (length > longest) {
                longest = length;
                edge = i;
            }
        }
        // pathops splits touching boundaries at their intersections, so an
        // edge midpoint is off every other contour's boundary. count its
        // containers with a half-open horizontal ray, without nudging points.
        const Point a = contour[edge], b = contour[(edge + 1) % contour.size()];
        const double x = (static_cast<double>(a.x) + b.x) / 2;
        const double y = (static_cast<double>(a.y) + b.y) / 2;
        bool hole = false;
        for (size_t oi = 0; oi < contourCount; ++oi) {
            if (oi == ci) continue;
            const auto& other = contours[oi];
            for (size_t i = 0; i < other.size(); ++i) {
                const Point p = other[i], q = other[(i + 1) % other.size()];
                if ((p.y > y) != (q.y > y) &&
                    x < p.x + (y - p.y) * (static_cast<double>(q.x) - p.x) / (q.y - p.y)) {
                    hole = !hole;
                }
            }
        }
        const bool reverse = (area < 0) != hole;
        if (original) {
            if (anyValid && reverse != reversed) return false;
            reversed = reverse;
            anyValid = true;
        } else if (reverse) {
            std::reverse(contour.begin(), contour.end());
        }
    }
    if (original && reversed) {
        for (size_t ci = 0; ci < contourCount; ++ci)
            if (contours[ci].size() >= 2) std::reverse(contours[ci].begin(), contours[ci].end());
    }
    return true;
}

inline bool readContours(const SkPath& path, Contours& contours, size_t& contourCount,
                         bool original, RasterScratch& scratch) {
    contourCount = 0;
    SkPath::Iter iter(path, true);
    SkPoint points[4];
    for (auto verb = iter.next(points); verb != SkPath::kDone_Verb; verb = iter.next(points)) {
        if (verb == SkPath::kMove_Verb) {
            if (contourCount == contours.size()) contours.emplace_back();
            else contours[contourCount].clear();
            ++contourCount;
        }
        if (verb == SkPath::kMove_Verb || verb == SkPath::kLine_Verb) {
            const SkPoint p = points[verb == SkPath::kMove_Verb ? 0 : 1];
            contours[contourCount - 1].push_back({static_cast<int32_t>(std::round(p.x() * 4096.0)),
                                                  static_cast<int32_t>(std::round(p.y() * 4096.0))});
        }
    }
    return orientContours(contours, contourCount, original, scratch);
}

inline SkPath contoursToPath(const Contours& contours, size_t contourCount) {
    SkPathBuilder pb;
    for (size_t ci = 0; ci < contourCount; ++ci) {
        const auto& c = contours[ci];
        if (c.empty()) continue;
        pb.moveTo(c[0].x / 4096.0f, c[0].y / 4096.0f);
        size_t end = c.size();
        if (end > 1 && c.back().x == c.front().x && c.back().y == c.front().y) --end;
        for (size_t i = 1; i < end; ++i) pb.lineTo(c[i].x / 4096.0f, c[i].y / 4096.0f);
        pb.close();
    }
    return pb.detach();
}

inline void raster(hb_font_t* font, SkMatrix matrix,
                   const SkGlyph& glyph, void* image) {
    matrix.postTranslate(-glyph.left(), -glyph.top());
    // quantize and integrate in the native upward coordinate system.
    // rounding a downward endpoint before reflection changes half-grid ties.
    matrix.postScale(1, -1);
    matrix.postTranslate(0, glyph.height());
    auto& scratch = rasterScratch();
    auto& contours = scratch.contours;
    size_t contourCount = 0;
    Flattener<ContourSink> builder{matrix, {contours, contourCount}};
    hb_font_draw_glyph(font, glyph.getGlyphID(), Flattener<ContourSink>::drawFuncs(), &builder);
    if (builder.open) builder.sink.close();
    if (!orientContours(contours, contourCount, true, scratch)) {
        const auto path = contoursToPath(contours, contourCount);
        const auto simplified = Simplify(path);
        if (!simplified) return;
        readContours(*simplified, contours, contourCount, false, scratch);
    }
    // core graphics clips the union into sixteen-row bands before deriving
    // scanline slopes; retain the fractional intersections until division.
    const size_t bandCount = static_cast<size_t>((glyph.height() + 15) / 16);
    auto& bands = scratch.bands;
    if (bands.size() < bandCount) bands.resize(bandCount);
    for (size_t i = 0; i < bandCount; ++i) bands[i].clear();
    for (size_t ci = 0; ci < contourCount; ++ci) {
        const auto& contour = contours[ci];
        const size_t n = contour.size();
        for (size_t i = 0; i < n; ++i) {
            const Point a = contour[i], b = contour[i + 1 == n ? 0 : i + 1];
            if (a.y == b.y) continue;
            const int first = std::max(0, std::min(a.y, b.y) / 65536);
            const int last = std::min(static_cast<int>(bandCount) - 1,
                                      (std::max(a.y, b.y) - 1) / 65536);
            if (first > last) continue;
            constexpr int64_t fraction = int64_t{1} << 32;
            const int64_t dx = static_cast<int64_t>(b.x) - a.x;
            const int64_t dy = static_cast<int64_t>(b.y) - a.y;
            for (int band = first; band <= last; ++band) {
                const int low = band * 65536, high = low + 65536;
                const int ay = std::clamp(a.y, low, high);
                const int by = std::clamp(b.y, low, high);
                if (ay == by) continue;
                Point start, end;
                int32_t slope, inverse;
                if (ay == a.y && by == b.y) {
                    start = a;
                    end = b;
                    slope = static_cast<int32_t>((dx * 4096) / dy);
                    if (!slope) {
                        start.x = end.x = (start.x + end.x) >> 1;
                        inverse = 0;
                    } else if (std::abs(dx) < 4090) {
                        inverse = 0;
                    } else {
                        inverse = static_cast<int32_t>((dy * 4096) / dx);
                    }
                } else {
                    const int64_t ax = ay == a.y ? (static_cast<int64_t>(a.x) * fraction)
                        : static_cast<int64_t>(a.x) * fraction +
                              static_cast<int64_t>((static_cast<__int128>(dx) *
                                                    (ay - a.y) * fraction) / dy);
                    const int64_t bx = by == b.y ? (static_cast<int64_t>(b.x) * fraction)
                        : static_cast<int64_t>(a.x) * fraction +
                              static_cast<int64_t>((static_cast<__int128>(dx) *
                                                    (by - a.y) * fraction) / dy);
                    slope = static_cast<int32_t>((static_cast<__int128>(bx - ax) *
                                                  4096) / (static_cast<int64_t>(by - ay) * fraction));
                    start = {static_cast<int32_t>(ax >> 32), ay};
                    end = {static_cast<int32_t>(bx >> 32), by};
                    if (!slope) {
                        start.x = end.x = (start.x + end.x) >> 1;
                        inverse = 0;
                    } else if (std::abs(end.x - start.x) < 4090) {
                        inverse = 0;
                    } else {
                        inverse = ax == bx ? 0 : static_cast<int32_t>(
                            (static_cast<__int128>(by - ay) * fraction * 4096) / (bx - ax));
                    }
                }
                bands[band].push_back({start, end, slope, inverse});
            }
        }
    }
    const size_t deltaSize = static_cast<size_t>(glyph.width() + 3);
    auto& delta = scratch.delta;
    if (delta.size() < deltaSize) delta.resize(deltaSize);
    for (int y = 0; y < glyph.height(); ++y) {
        std::memset(delta.data(), 0, deltaSize * sizeof(int32_t));
        const int row = y * 4096;
        auto add = [&](int x, int64_t value) {
            if (x >= 0 && x < static_cast<int>(deltaSize)) delta[x] += value;
        };
        for (const auto& edge : bands[y / 16]) {
            int x1 = edge.a.x, x2 = edge.b.x;
            int y1 = edge.a.y - row, y2 = edge.b.y - row;
            if (std::min(y1, y2) >= 4096 || std::max(y1, y2) <= 0) continue;
            if (x1 == x2) {
                const int height = std::clamp(y2, 0, 4095) - std::clamp(y1, 0, 4095);
                const int part = (height * (4096 - (x1 & 4095))) >> 12;
                add(x1 >> 12, part);
                add((x1 >> 12) + 1, height - part);
                continue;
            }
            const int clipped1 = std::clamp(y1, 0, 4096);
            const int clipped2 = std::clamp(y2, 0, 4096);
            x1 += (static_cast<int64_t>(clipped1 - y1) * edge.slope) >> 12;
            x2 += (static_cast<int64_t>(clipped2 - y2) * edge.slope) >> 12;
            const int height = clipped2 - clipped1;
            const int lo = std::min(x1, x2), hi = std::max(x1, x2);
            const int left = lo >> 12, right = hi >> 12;
            if (left == right) {
                const int64_t part = (static_cast<int64_t>(8192 - (hi - lo) -
                                            2 * (lo & 4095)) * height) >> 13;
                add(left, part);
                add(left + 1, height - part);
            } else if (right - left == 1) {
                const int64_t remain = 4096 - (lo & 4095), fraction = hi & 4095;
                const int64_t first = ((remain * height * remain) / (hi - lo)) >> 13;
                const int64_t last = (fraction * height -
                                     (remain * height * fraction) / (hi - lo)) >> 13;
                add(left, first);
                add(left + 1, height - first - last);
                add(left + 2, last);
            } else {
                const int64_t slope = x2 >= x1 ? edge.inverse : -edge.inverse;
                const int64_t remain = 4096 - (lo & 4095);
                const int64_t part = (remain * slope) >> 12;
                const int64_t first = (part * remain) >> 13;
                int64_t consumed = part + (slope >> 1);
                add(left, first);
                add(left + 1, consumed - first);
                for (int x = left + 2; x < right; ++x) {
                    add(x, slope);
                    consumed += slope;
                }
                const int64_t tail = 4096 - (hi & 4095);
                const int64_t last = slope - ((((tail * slope) >> 12) * tail) >> 13);
                add(right, last);
                add(right + 1, height - consumed - last);
            }
        }
        int coverage = 0;
        auto* output = static_cast<uint8_t*>(image) + (glyph.height() - 1 - y) * glyph.rowBytes();
        for (int x = 0; x < glyph.width(); ++x) {
            coverage += delta[x];
            output[x] = static_cast<uint8_t>(std::min(255, std::abs(coverage) >> 4));
        }
    }
}

}  // namespace peach_text
