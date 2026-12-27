#pragma once

#include "layer_curve.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace peach {

// path coverage for bitmap fills and clips. the arithmetic follows CoreGraphics' own scanline
// renderer as measured on iOS 27 (docs/coregraphics-coverage-residuals.md): edges are clipped to
// the bitmap in exact arithmetic, their vertices round to 1/4096, slopes truncate toward zero,
// each row splits at vertex heights and edge crossings, and every slice adds integer area terms
// into 32-bit pixel words where a whole pixel is 1 << 28. spans are (x, y, width, height,
// alpha) in memory-down rows.
struct CoverageSpan {
    int32_t x, y, width, height, alpha;
};

namespace coverage {

using Point = peach_layer_curve::ArcPoint;

constexpr int64_t kUnit = 4096;

// one clipped edge in 1/4096 fixed point: it runs from (x0, y0) down the row axis to y1. slope
// is dx/dy and inverse is dy/dx, both scaled by 4096 and truncated toward zero.
struct Edge {
    int64_t x0, y0, y1, minX, maxX, slope, inverse, x;
    int direction;
};

struct SliceEdge {
    int index;
    int64_t key;
    int64_t slope;
};

struct RowEdge {
    int index;
    int64_t minX;
    int64_t maxX;
};

struct RowDelta {
    int32_t x;
    int64_t delta;
};

constexpr size_t kMaxSparseDeltas = 256;

struct RasterizerScratch {
    std::vector<peach_layer_curve::ArcPiece> arcs;
    std::vector<Edge> edges;
    std::vector<int64_t> pixels;
    std::vector<RowDelta> deltas;
    std::vector<int> active;
    std::vector<RowEdge> rowEdges;
    std::vector<SliceEdge> slice;
    std::vector<int64_t> cuts;
};

inline RasterizerScratch& rasterizerScratch() {
    static thread_local RasterizerScratch scratch;
    return scratch;
}

inline int64_t floorDiv(int64_t n, int64_t d) {
    int64_t q = n / d;
    if ((n % d != 0) && ((n < 0) != (d < 0))) q--;
    return q;
}

inline int64_t quantize(double v) { return static_cast<int64_t>(std::floor(v * kUnit + 0.5)); }

class Rasterizer {
public:
    Rasterizer(int width, int height, double flatness, bool evenOdd, bool imageQuad,
               bool shapeLayer = false)
        : width_(width), height_(height), flatnessThreshold_(std::max(0.25, flatness) / 3.75),
          shapeLayer_(shapeLayer), evenOdd_(evenOdd),
          imageQuad_(imageQuad), scratch_(rasterizerScratch()) {
        scratch_.edges.clear();
    }

    // false when the commands are malformed. calls emitSpan(x, y, spanWidth, alpha) directly per row.
    template<typename EmitSpan>
    bool runDirect(const double* commands, int count, EmitSpan&& emitSpan) {
        if (!parseCommands(commands, count)) return false;
        scan(std::forward<EmitSpan>(emitSpan));
        return true;
    }

    // false when the commands are malformed.
    bool run(const double* commands, int count) {
        spans_.clear();
        return runDirect(commands, count, [this](int x, int y, int spanWidth, int alpha) {
            emit(x, y, spanWidth, alpha);
        });
    }

    std::vector<CoverageSpan>& spans() { return spans_; }

private:
    int width_, height_;
    double flatnessThreshold_;
    bool shapeLayer_, evenOdd_;
    // an axis-aligned image quad quantizes its edge to 255 levels, a bitmap path to 256
    bool imageQuad_;
    RasterizerScratch& scratch_;
    bool dense_ = false;
    int low_ = 0, high_ = -1;
    std::vector<CoverageSpan> spans_;

    bool parseCommands(const double* commands, int count) {
        Point current{0, 0}, first{0, 0};
        bool open = false;
        const auto line = [&](Point end) { addLine(current, end); current = end; };
        for (int at = 0; at < count;) {
            const int verb = static_cast<int>(commands[at++]);
            if (commands[at - 1] != verb) return false;
            const int points = verb == 0 || verb == 1 ? 1 : verb == 2 ? 2 : verb == 4 ? 3 : verb == 5 ? 0 : -1;
            if (points < 0 || at + points * 2 > count) return false;
            Point p[3];
            for (int i = 0; i < points; ++i, at += 2) p[i] = {commands[at], commands[at + 1]};
            if (verb == 0) {
                if (open) line(first);
                current = first = p[0];
                open = true;
            } else if (!open) {
                return false;
            } else if (verb == 1) {
                line(p[0]);
            } else if (verb == 2) {
                const Point c = p[0], d = p[1];
                cubic(current,
                    {current.x + ((c.x - current.x) * 2) / 3, current.y + ((c.y - current.y) * 2) / 3},
                    {d.x + ((c.x - d.x) * 2) / 3, d.y + ((c.y - d.y) * 2) / 3}, d, 0);
                current = d;
            } else if (verb == 4) {
                cubic(current, p[0], p[1], p[2], 0);
                current = p[2];
            } else {
                line(first);
            }
        }
        if (open) line(first);
        return true;
    }

    // an edge piece that crosses the bitmap boundary is cut in exact arithmetic. a piece past a
    // side stays as a vertical edge on that side so its winding still reaches the pixels.
    void addLine(Point from, Point to) {
        if (from.y == to.y) return;
        const double limitX = width_, limitY = height_;
        if (std::max(from.y, to.y) <= 0 || std::min(from.y, to.y) >= limitY) return;
        // fast path: segment completely inside the bitmap bounds needs no boundary clipping.
        if (from.y >= 0 && from.y <= limitY && to.y >= 0 && to.y <= limitY &&
            from.x >= 0 && from.x <= limitX && to.x >= 0 && to.x <= limitX) {
            push(quantize(from.x), quantize(from.y), quantize(to.x), quantize(to.y));
            return;
        }
        double stops[6] = {0, 1};
        int stopCount = 2;
        const auto cross = [&](double a, double b, double limit) {
            if (a == b) return;
            const double t = (limit - a) / (b - a);
            if (t > 0 && t < 1) stops[stopCount++] = t;
        };
        cross(from.y, to.y, 0);
        cross(from.y, to.y, limitY);
        cross(from.x, to.x, 0);
        cross(from.x, to.x, limitX);
        std::sort(stops, stops + stopCount);
        const auto at = [&](double t) { return Point{from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t}; };
        for (int i = 0; i + 1 < stopCount; ++i) {
            if (stops[i] == stops[i + 1]) continue;
            Point a = at(stops[i]), b = at(stops[i + 1]);
            const Point mid = at((stops[i] + stops[i + 1]) / 2);
            if (mid.y <= 0 || mid.y >= limitY) continue;
            if (mid.x <= 0) a.x = b.x = 0;
            else if (mid.x >= limitX) a.x = b.x = limitX;
            push(quantize(a.x), quantize(a.y), quantize(b.x), quantize(b.y));
        }
    }

    void push(int64_t ax, int64_t ay, int64_t bx, int64_t by) {
        if (ay == by) return;
        const int direction = ay < by ? 1 : -1;
        if (ay > by) {
            std::swap(ax, bx);
            std::swap(ay, by);
        }
        const int64_t dx = bx - ax, dy = by - ay;
        // an edge more than 4096 times wider than tall has no inverse. CoreGraphics measures it
        // as a flat run that steps at its half way point, which is a vertical edge there.
        if (dx && dy * kUnit / dx == 0) bx = ax = (ax + bx) >> 1;
        const int64_t run = bx - ax;
        const int64_t slope = run * kUnit / dy;
        const int64_t endX = ax + (((by - ay) * slope) >> 12);
        const int64_t minX = std::min(ax, endX) - 1;
        const int64_t maxX = std::max(ax, endX) + 1;
        scratch_.edges.push_back({ax, ay, by, minX, maxX, slope, run ? dy * kUnit / run : 0, ax, direction});
    }

    static Point midpoint(Point a, Point b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }

    void cubic(Point a, Point b, Point c, Point d, int depth) {
        if (shapeLayer_ && ((a.y <= b.y && b.y <= c.y && c.y <= d.y) ||
                            (a.y >= b.y && b.y >= c.y && c.y >= d.y))) {
            if (std::abs(a.y - d.y) < 1.0 / kUnit) return addLine(a, d);
            const bool reverse = a.y > d.y;
            if (reverse) {
                std::swap(a, d);
                std::swap(b, c);
            }
            auto& arcs = scratch_.arcs;
            arcs.clear();
            peach_layer_curve::arcPieces({a, b, c, d}, 8, arcs);
            const auto line = [&](Point next) {
                if (reverse) addLine(next, a);
                else addLine(a, next);
                a = next;
            };
            // a shape layer also keeps the vertex between pieces in the same row.
            for (const auto& arc : arcs) {
                for (double y = std::max(0.0, std::floor(arc.lo) + 1); y < arc.hi && y <= height_; ++y)
                    line({arc.xAt(y), y});
                if (arc.hi < d.y) line({arc.xAt(arc.hi), arc.hi});
            }
            return line(d);
        }
        const double deviation = std::max(
            std::max(std::fabs(a.x - 2 * b.x + c.x), std::fabs(a.y - 2 * b.y + c.y)),
            std::max(std::fabs(b.x - 2 * c.x + d.x), std::fabs(b.y - 2 * c.y + d.y)));
        if (deviation <= flatnessThreshold_ || depth == 24) {
            addLine(a, d);
            return;
        }
        const Point ab = midpoint(a, b), bc = midpoint(b, c), cd = midpoint(c, d);
        const Point abc = midpoint(ab, bc), bcd = midpoint(bc, cd), m = midpoint(abc, bcd);
        cubic(a, ab, abc, m, depth + 1);
        cubic(m, bcd, cd, d, depth + 1);
    }

    static int64_t edgeX(const Edge& e, int64_t y) { return e.x0 + (((y - e.y0) * e.slope) >> 12); }

    static void sortDeltas(std::vector<RowDelta>& deltas) {
        const size_t n = deltas.size();
        if (n <= 32) {
            for (size_t i = 1; i < n; ++i) {
                const RowDelta v = deltas[i];
                size_t j = i;
                while (j > 0 && deltas[j - 1].x > v.x) {
                    deltas[j] = deltas[j - 1];
                    --j;
                }
                deltas[j] = v;
            }
        } else {
            std::sort(deltas.begin(), deltas.end(),
                [](const RowDelta& a, const RowDelta& b) { return a.x < b.x; });
        }
    }

    void pushDelta(int32_t x, int64_t delta) {
        auto& deltas = scratch_.deltas;
        if (!deltas.empty() && deltas.back().x == x) {
            deltas.back().delta += delta;
            if (deltas.back().delta == 0) deltas.pop_back();
            return;
        }
        deltas.push_back({x, delta});
    }

    void spillToDense() {
        const size_t pixNeeded = static_cast<size_t>(width_) + 2;
        if (scratch_.pixels.size() < pixNeeded) scratch_.pixels.assign(pixNeeded, 0);
        dense_ = true;
        auto& deltas = scratch_.deltas;
        if (deltas.empty()) return;
        sortDeltas(deltas);
        auto* pix = scratch_.pixels.data();
        int64_t word = 0;
        int firstNonZero = width_ + 1;
        int lastNonZero = -1;
        const size_t n = deltas.size();
        size_t i = 0;
        while (i < n) {
            const int x = deltas[i].x;
            if (x >= width_) break;
            do {
                word += deltas[i].delta;
                ++i;
            } while (i < n && deltas[i].x == x);
            const int nextX = i < n ? std::min(deltas[i].x, width_) : width_;
            if (word != 0) {
                for (int p = x; p < nextX; ++p) pix[p] += word;
                if (x < firstNonZero) firstNonZero = x;
                if (nextX - 1 > lastNonZero) lastNonZero = nextX - 1;
            }
        }
        if (firstNonZero <= lastNonZero) {
            if (firstNonZero < low_) low_ = firstNonZero;
            if (lastNonZero > high_) high_ = lastNonZero;
        }
        deltas.clear();
    }

    void addRange(int64_t x0, int64_t x1, int64_t amount) {
        if (amount == 0) return;
        x0 = std::max<int64_t>(x0, 0);
        x1 = std::min<int64_t>(x1, width_);
        if (x0 >= x1) return;
        if (!dense_) {
            if (scratch_.deltas.size() + 2 > coverage::kMaxSparseDeltas) {
                spillToDense();
            } else {
                pushDelta(static_cast<int32_t>(x0), amount);
                if (x1 < width_) pushDelta(static_cast<int32_t>(x1), -amount);
                return;
            }
        }
        auto* pix = scratch_.pixels.data();
        const int start = static_cast<int>(x0);
        const int end = static_cast<int>(x1);
        for (int p = start; p < end; ++p) pix[p] += amount;
        if (start < low_) low_ = start;
        if (end - 1 > high_) high_ = end - 1;
    }

    void touch(int64_t pixel, int64_t amount) {
        if (pixel < 0 || pixel >= width_ || amount == 0) return;
        addRange(pixel, pixel + 1, amount);
    }

    // one edge over one slice [ys, ye): the corner-triangle area terms for the pixels it passes
    // through, signed by whether the edge opens (+1), closes (-1) or stays inside the filled
    // region (0). returns the edge's x at ye.
    int64_t contribute(Edge& e, int64_t ys, int64_t ye, int sign) {
        const int64_t h = ye - ys, xs = e.x, xe = edgeX(e, ye);
        e.x = xe;
        if (!sign) return xe;
        const int64_t x0 = e.x0, y0 = e.y0, f = e.inverse;
        if (f >= 1) {
            const int64_t xb = (xs & ~0xfffLL) + kUnit;
            if (xb >= xe) {
                touch(xs >> 12, sign * (((xe - xs) * h) << 3));
                return xe;
            }
            int64_t yb = y0 + (((xb - x0) * f) >> 12), p = xs >> 12, wl = xb;
            touch(p++, sign * (((xb - xs) * (yb - ys)) << 3));
            while (wl + kUnit < xe) {
                touch(p++, sign * ((f + 2 * yb - 2 * ys) << 15));
                yb += f;
                wl += kUnit;
            }
            touch(p, sign * (((xe - wl) * (h + yb - ys)) << 3));
        } else {
            const int64_t px = xs & ~0xfffLL;
            if (px <= xe) {
                touch(xs >> 12, sign * (((xe - xs) * h) << 3));
                return xe;
            }
            int64_t yb = y0 + (((px - x0) * f) >> 12), p = xs >> 12, wl = px;
            touch(p--, sign * (((px - xs) * (yb - ys)) << 3));
            while (wl - kUnit > xe) {
                touch(p--, -sign * ((2 * (yb - ys) - f) << 15));
                yb -= f;
                wl -= kUnit;
            }
            touch(p, sign * (((xe - wl) * (h + yb - ys)) << 3));
        }
        return xe;
    }

    // the filled box between two edges at the slice end.
    void fillBetween(int64_t xl, int64_t xr, int64_t h) {
        xr = std::min<int64_t>(xr, static_cast<int64_t>(width_) << 12);
        xl = std::max<int64_t>(xl, 0);
        const int64_t first = xl >> 12, inner = (xr >> 12) - first - 1;
        if (inner < 0) {
            touch(first, (h << 4) * (xr - xl));
            return;
        }
        touch(first, (h - (((xl & 0xfff) * h) >> 12)) << 16);
        if (inner > 0) {
            const int64_t full = h << 16;
            const int64_t start = first + 1;
            const int64_t end = std::min<int64_t>(start + inner, static_cast<int64_t>(width_));
            if (start < end) addRange(start, end, full);
        }
        touch(first + 1 + inner, (h << 4) * (xr - ((xr >> 12) << 12)));
    }

    // shape layers sum signed areas before saturating the pixel. bitmap
    // fills resolve the winding rule before accumulating each slice.
    int coverageWeight(int winding) const {
        if (evenOdd_) return winding & 1;
        return shapeLayer_ ? winding : winding != 0;
    }

    template<typename EmitSpan>
    void scan(EmitSpan&& emitSpan) {
        auto& edges = scratch_.edges;
        if (edges.empty()) return;
        dense_ = false;
        scratch_.deltas.clear();
        if (scratch_.deltas.capacity() < coverage::kMaxSparseDeltas) {
            scratch_.deltas.reserve(coverage::kMaxSparseDeltas);
        }
        low_ = width_ + 1;
        high_ = -1;
        std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.y0 < b.y0; });
        auto& active = scratch_.active;
        auto& slice = scratch_.slice;
        auto& cuts = scratch_.cuts;
        active.clear();
        size_t next = 0;
        int64_t row = edges.front().y0 >> 12;
        while (true) {
            const int64_t ys = row << 12, rowEnd = ys + kUnit;
            size_t write = 0;
            for (size_t i = 0; i < active.size(); ++i) {
                const int idx = active[i];
                if (edges[idx].y1 > ys) active[write++] = idx;
            }
            active.resize(write);
            while (next < edges.size() && edges[next].y0 < rowEnd) active.push_back(static_cast<int>(next++));
            if (active.empty()) {
                if (next == edges.size()) break;
                row = edges[next].y0 >> 12;
                continue;
            }
            if (row >= height_) break;
            scanRow(row, ys, active, slice, cuts, emitSpan);
            ++row;
        }
    }

    template<typename EmitSpan>
    void scanRow(int64_t row, int64_t ys, const std::vector<int>& active, std::vector<SliceEdge>& slice,
            std::vector<int64_t>& cuts, EmitSpan&& emitSpan) {
        auto& edges = scratch_.edges;
        auto& rowEdges = scratch_.rowEdges;
        const int64_t rowEnd = ys + kUnit;
        const size_t nActive = active.size();
        cuts.assign(1, rowEnd);
        rowEdges.clear();
        if (nActive >= 2) rowEdges.reserve(nActive);
        bool rowNeedsSort = false;
        for (const int i : active) {
            const Edge& e = edges[i];
            if (e.y0 > ys && e.y0 < rowEnd) cuts.push_back(e.y0);
            if (e.y1 > ys && e.y1 < rowEnd) cuts.push_back(e.y1);
            if (nActive >= 2) {
                const int64_t lo = e.y0 > ys ? e.y0 : ys;
                const int64_t hi = e.y1 < rowEnd ? e.y1 : rowEnd;
                const int64_t x0 = edgeX(e, lo);
                const int64_t x1 = e.slope == 0 ? x0 : edgeX(e, hi);
                const int64_t rMin = (x0 < x1 ? x0 : x1) - 1;
                rowNeedsSort |= !rowEdges.empty() && rowEdges.back().minX > rMin;
                rowEdges.push_back({i, rMin, (x0 > x1 ? x0 : x1) + 1});
            }
        }
        if (nActive >= 2) {
            // preserve slice input order for coincident edges with different winding contributions.
            if (rowNeedsSort) {
                std::sort(rowEdges.begin(), rowEdges.end(),
                    [](const RowEdge& a, const RowEdge& b) { return a.minX < b.minX; });
            }
            for (size_t a = 0; a < nActive; ++a) {
                const RowEdge& ra = rowEdges[a];
                const Edge& p = edges[ra.index];
                for (size_t b = a + 1; b < nActive; ++b) {
                    const RowEdge& rb = rowEdges[b];
                    if (rb.minX >= ra.maxX) break;
                    const Edge& q = edges[rb.index];
                    const int64_t lo = std::max({p.y0, q.y0, ys}), hi = std::min({p.y1, q.y1, rowEnd});
                    if (lo >= hi) continue;
                    const int64_t dl = edgeX(p, lo) - edgeX(q, lo);
                    const int64_t dh = edgeX(p, hi) - edgeX(q, hi);
                    if ((dl == 0) || (dh == 0) || ((dl < 0) == (dh < 0))) continue;
                    // a crossing event lands one past the floor of the lines' intersection
                    const int64_t crossing = floorDiv(((q.x0 - p.x0) << 12) + p.y0 * p.slope - q.y0 * q.slope,
                        p.slope - q.slope) + 1;
                    if (crossing > lo && crossing < hi) cuts.push_back(crossing);
                }
            }
        }
        if (cuts.size() > 1) {
            if (cuts.size() <= 16) {
                for (size_t i = 1; i < cuts.size(); ++i) {
                    const int64_t v = cuts[i];
                    size_t j = i;
                    while (j > 0 && cuts[j - 1] > v) { cuts[j] = cuts[j - 1]; --j; }
                    cuts[j] = v;
                }
            } else {
                std::sort(cuts.begin(), cuts.end());
            }
            size_t uniq = 1;
            for (size_t i = 1; i < cuts.size(); ++i) {
                if (cuts[i] != cuts[uniq - 1]) cuts[uniq++] = cuts[i];
            }
            cuts.resize(uniq);
        }
        int64_t cursor = ys;
        for (const int64_t end : cuts) {
            slice.clear();
            const int64_t sumY = cursor + end;
            for (const int i : active) {
                const Edge& e = edges[i];
                if (e.y0 <= cursor && cursor < e.y1) {
                    const int64_t key = e.x0 + (((sumY - 2 * e.y0) * e.slope) >> 13);
                    slice.push_back({i, key, e.slope});
                }
            }
            const size_t nSlice = slice.size();
            if (nSlice <= 16) {
                for (size_t i = 1; i < nSlice; ++i) {
                    const SliceEdge v = slice[i];
                    size_t j = i;
                    while (j > 0 && (slice[j - 1].key > v.key || (slice[j - 1].key == v.key && slice[j - 1].slope > v.slope))) {
                        slice[j] = slice[j - 1];
                        --j;
                    }
                    slice[j] = v;
                }
            } else {
                std::sort(slice.begin(), slice.end(), [](const SliceEdge& a, const SliceEdge& b) {
                    return a.key != b.key ? a.key < b.key : a.slope < b.slope;
                });
            }
            int winding = 0;
            int64_t previous = 0;
            for (const SliceEdge& se : slice) {
                Edge& e = edges[se.index];
                const int before = coverageWeight(winding);
                winding += e.direction;
                const int64_t x = contribute(e, cursor, end, coverageWeight(winding) - before);
                if (before && x > previous) fillBetween(previous, x, before * (end - cursor));
                previous = x;
            }
            cursor = end;
        }
        emitRow(static_cast<int>(row), emitSpan);
    }

    int alphaFromWord(int64_t word) const {
        return shapeLayer_ ? static_cast<int>(std::min<int64_t>(255,
                (std::abs(word) * 255 + (1 << 27)) >> 28))
            : word <= 0 ? 0
            : imageQuad_ ? static_cast<int>(std::min<int64_t>(255, (word * 255) >> 28))
            : static_cast<int>(std::min<int64_t>(255, word >> 20));
    }

    template<typename EmitSpan>
    void emitRow(int row, EmitSpan&& emitSpan) {
        const int y = height_ - 1 - row;
        int run = 0, runAlpha = 0, runStart = 0;
        const auto flush = [&](int end) {
            if (run && runAlpha) emitSpan(runStart, y, end - runStart, runAlpha);
            run = 0;
        };
        if (!dense_) {
            auto& deltas = scratch_.deltas;
            if (deltas.empty()) return;
            sortDeltas(deltas);
            int64_t word = 0;
            const size_t n = deltas.size();
            size_t i = 0;
            while (i < n) {
                const int x = deltas[i].x;
                if (x >= width_) break;
                do {
                    word += deltas[i].delta;
                    ++i;
                } while (i < n && deltas[i].x == x);
                const int alpha = alphaFromWord(word);
                if (!run || alpha != runAlpha) {
                    flush(x);
                    run = 1;
                    runAlpha = alpha;
                    runStart = x;
                }
            }
            flush(width_);
            deltas.clear();
            return;
        }
        if (low_ <= high_) {
            const int endX = std::min(high_ + 1, width_);
            auto* pix = scratch_.pixels.data();
            for (int x = low_; x < endX; ++x) {
                const int alpha = alphaFromWord(pix[x]);
                if (run && alpha == runAlpha) continue;
                flush(x);
                run = 1;
                runAlpha = alpha;
                runStart = x;
            }
            flush(endX);
            std::memset(pix + low_, 0, static_cast<size_t>(high_ - low_ + 1) * sizeof(int64_t));
        }
        low_ = width_ + 1;
        high_ = -1;
        dense_ = false;
    }

    void emit(int x, int y, int spanWidth, int alpha) {
        if (!spans_.empty()) {
            CoverageSpan& last = spans_.back();
            if (last.y == y && last.height == 1 && last.x + last.width == x && last.alpha == alpha) {
                last.width += spanWidth;
                if (spans_.size() >= 2) {
                    CoverageSpan& previous = spans_[spans_.size() - 2];
                    if (previous.x == last.x && previous.width == last.width &&
                            previous.alpha == alpha && y + 1 == previous.y) {
                        previous.y--;
                        previous.height++;
                        spans_.pop_back();
                    }
                }
                return;
            }
            if (last.x == x && last.width == spanWidth && last.alpha == alpha && y + 1 == last.y) {
                last.y--;
                last.height++;
                return;
            }
        }
        spans_.push_back({x, y, spanWidth, 1, alpha});
    }
};

} // namespace coverage

// one axis-aligned rectangle: a move, three or four lines (a fourth returns to the start) and an
// optional close. iOS 27 reads such a clip at 255 levels where every other path reads 256.
inline bool isRectangleClip(const double* commands, int count) {
    double x[4], y[4];
    int points = 0, at = 0;
    if (count < 3 || commands[0] != 0) return false;
    x[0] = commands[1];
    y[0] = commands[2];
    points = 1;
    for (at = 3; at + 2 < count && commands[at] == 1; at += 3) {
        if (points == 4) {
            if (commands[at + 1] != x[0] || commands[at + 2] != y[0]) return false;
            points = 5;
            continue;
        }
        if (points > 4) return false;
        x[points] = commands[at + 1];
        y[points] = commands[at + 2];
        ++points;
    }
    if (points < 4) return false;
    if (at < count && !(at + 1 == count && commands[at] == 5)) return false;
    const bool horizontalFirst = y[0] == y[1] && x[1] == x[2] && y[2] == y[3] && x[3] == x[0];
    const bool verticalFirst = x[0] == x[1] && y[1] == y[2] && x[2] == x[3] && y[3] == y[0];
    return (horizontalFirst || verticalFirst) && x[0] != x[2] && y[0] != y[2];
}

// returns true when `commands` is an axis-aligned rectangle with exact integer pixel edges,
// writing clamped memory-down pixel bounds [col0, col1) x [row0, row1).
inline bool exactIntegerRect(const double* commands, int count, int width, int height,
        int& col0, int& col1, int& row0, int& row1) {
    double x[4], y[4];
    int points = 0, at = 0;
    if (count < 12 || commands[0] != 0) return false;
    x[0] = commands[1];
    y[0] = commands[2];
    points = 1;
    for (at = 3; at + 2 < count && commands[at] == 1; at += 3) {
        if (points == 4) {
            if (commands[at + 1] != x[0] || commands[at + 2] != y[0]) return false;
            points = 5;
            continue;
        }
        if (points > 4) return false;
        x[points] = commands[at + 1];
        y[points] = commands[at + 2];
        ++points;
    }
    if (points < 4) return false;
    if (at < count && !(at + 1 == count && commands[at] == 5)) return false;
    const bool horizontalFirst = y[0] == y[1] && x[1] == x[2] && y[2] == y[3] && x[3] == x[0];
    const bool verticalFirst = x[0] == x[1] && y[1] == y[2] && x[2] == x[3] && y[3] == y[0];
    if (!(horizontalFirst || verticalFirst)) return false;
    const double minX = std::min(x[0], x[2]), maxX = std::max(x[0], x[2]);
    const double minY = std::min(y[0], y[2]), maxY = std::max(y[0], y[2]);
    if (minX == maxX || minY == maxY) { col0 = col1 = row0 = row1 = 0; return true; }
    if (std::floor(minX) != minX || std::floor(maxX) != maxX ||
        std::floor(minY) != minY || std::floor(maxY) != maxY) return false;
    if (minX < -1e9 || maxX > 1e9 || minY < -1e9 || maxY > 1e9) return false;
    col0 = std::max(0, std::min(width, static_cast<int>(minX)));
    col1 = std::max(0, std::min(width, static_cast<int>(maxX)));
    row0 = std::max(0, std::min(height, height - static_cast<int>(maxY)));
    row1 = std::max(0, std::min(height, height - static_cast<int>(minY)));
    return true;
}

inline bool rasterizePathClip(const double* commands, int count, int width, int height,
        double flatness, int rule, uint8_t* mask, bool shapeLayer = false) {
    std::memset(mask, 0, static_cast<size_t>(width) * height);
    int col0, col1, row0, row1;
    if (exactIntegerRect(commands, count, width, height, col0, col1, row0, row1)) {
        for (int y = row0; y < row1; ++y)
            std::memset(mask + static_cast<size_t>(y) * width + col0, 255, col1 - col0);
        return true;
    }
    coverage::Rasterizer rasterizer(width, height, flatness, rule == 1,
        isRectangleClip(commands, count), shapeLayer);
    return rasterizer.runDirect(commands, count, [mask, width](int x, int y, int spanWidth, int alpha) {
        std::memset(mask + static_cast<size_t>(y) * width + x, alpha, spanWidth);
    });
}

} // namespace peach
