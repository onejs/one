#pragma once

#include "layer_curve.h"
#include <algorithm>
#include <bit>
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
    int64_t x0, y0, y1, slope, inverse, x;
    int direction;
};

struct SliceEdge {
    Edge* edge;
    int64_t key;

    bool operator<(const SliceEdge& other) const {
        return key != other.key ? key < other.key : edge->slope < other.edge->slope;
    }
};

struct RowEdge {
    Edge* edge;
    int64_t minX;
    int64_t maxX;
};

struct RasterizerScratch {
    std::vector<peach_layer_curve::ArcPiece> arcs;
    std::vector<Edge> edges;
    std::vector<int64_t> deltas;
    std::vector<uint64_t> touched, groups;
    std::vector<int> active;
    std::vector<RowEdge> rowEdges;
    std::vector<SliceEdge> slice;
    uint64_t cuts[64]{};
    uint8_t changed[kUnit]{};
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
        scratch_.edges.push_back({ax, ay, by, slope, run ? dy * kUnit / run : 0, ax, direction});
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

    // mark changed positions so long flat spans never need a per-pixel pass.
    void addDelta(int x, int64_t delta) {
        auto& word = scratch_.deltas[x];
        const bool marked = word != 0;
        word += delta;
        if (marked) return;
        const int block = x >> 6;
        // a second bitset skips untouched blocks even on wide, sparse rows.
        auto& bits = scratch_.touched[block];
        if (!bits) scratch_.groups[block >> 6] |= uint64_t{1} << (block & 63);
        bits |= uint64_t{1} << (x & 63);
    }

    void touch(int64_t pixel, int64_t amount, int64_t before = 0, int64_t after = 0) {
        if (pixel < 0 || pixel >= width_) return;
        const int x = static_cast<int>(pixel);
        if (amount != before) addDelta(x, amount - before);
        if (amount != after && x + 1 < width_) addDelta(x + 1, after - amount);
    }

    // one edge over one slice [ys, ye): the corner-triangle area terms for the pixels it passes
    // through, signed by whether the edge opens (+1), closes (-1) or stays inside the filled
    // region (0). keep single-column triangles with the partial pixel at xe.
    static int64_t sameColumn(int64_t xs, int64_t xe, int64_t h, int sign) {
        return xe < 0 ? 0 : sign * (((xe - xs) * h) << 3);
    }

    int64_t crossColumns(const Edge& e, int64_t xs, int64_t ys, int64_t h, int sign) {
        const int64_t xe = e.x;
        const int64_t x0 = e.x0, y0 = e.y0, f = e.inverse;
        const auto endTriangle = [&](int64_t p, int64_t wl, int64_t yb) -> int64_t {
            const int64_t area = sign * (((xe - wl) * (h + yb - ys)) << 3);
            if (p >= 0 && p == (xe >> 12)) return area;
            touch(p, area);
            return 0;
        };
        if (f >= 1) {
            const int64_t xb = (xs & ~0xfffLL) + kUnit;
            if (xb >= xe) {
                touch(xs >> 12, sign * (((xe - xs) * h) << 3));
                return 0;
            }
            int64_t yb = y0 + (((xb - x0) * f) >> 12), p = xs >> 12, wl = xb;
            touch(p++, sign * (((xb - xs) * (yb - ys)) << 3));
            while (wl + kUnit < xe) {
                touch(p++, sign * ((f + 2 * yb - 2 * ys) << 15));
                yb += f;
                wl += kUnit;
            }
            return endTriangle(p, wl, yb);
        } else {
            const int64_t px = xs & ~0xfffLL;
            int64_t yb = y0 + (((px - x0) * f) >> 12), p = xs >> 12, wl = px;
            touch(p--, sign * (((px - xs) * (yb - ys)) << 3));
            while (wl - kUnit > xe) {
                touch(p--, -sign * ((2 * (yb - ys) - f) << 15));
                yb -= f;
                wl -= kUnit;
            }
            return endTriangle(p, wl, yb);
        }
    }

    // the filled box between two edges at the slice end.
    void fillBetween(int64_t xl, int64_t xr, int64_t h, int64_t left, int64_t right) {
        xr = std::min<int64_t>(xr, static_cast<int64_t>(width_) << 12);
        xl = std::max<int64_t>(xl, 0);
        const int64_t first = xl >> 12, last = xr >> 12;
        if (last <= first) {
            touch(first, (h << 4) * (xr - xl) + left + right);
            return;
        }
        // the partial pixels step directly into and out of the flat interior.
        const int64_t full = h << 16;
        touch(first, ((h - (((xl & 0xfff) * h) >> 12)) << 16) + left, 0, full);
        touch(last, (h << 4) * (xr & 0xfff) + right, full, 0);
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
        if (edges.empty() || width_ <= 0) return;
        const size_t width = static_cast<size_t>(width_);
        if (scratch_.deltas.size() < width) {
            scratch_.deltas.resize(width);
            scratch_.touched.resize((width + 63) / 64);
            scratch_.groups.resize((width + 4095) / 4096);
        }
        std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.y0 < b.y0; });
        auto& active = scratch_.active;
        auto& slice = scratch_.slice;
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
            scanRow(row, ys, active, slice, emitSpan);
            ++row;
        }
    }

    template<typename EmitSpan>
    void scanRow(int64_t row, int64_t ys, const std::vector<int>& active, std::vector<SliceEdge>& slice,
            EmitSpan&& emitSpan) {
        auto& edges = scratch_.edges;
        auto& rowEdges = scratch_.rowEdges;
        const int64_t rowEnd = ys + kUnit;
        const size_t nActive = active.size();
        // row cuts lie on the 4096 subpixel boundaries after ys. enumerate each height once.
        auto& cuts = scratch_.cuts;
        uint64_t groups = 0;
        const auto cut = [&](int64_t y) {
            const int offset = static_cast<int>(y - ys - 1);
            cuts[offset >> 6] |= uint64_t{1} << (offset & 63);
            groups |= uint64_t{1} << (offset >> 6);
        };
        cut(rowEnd);
        rowEdges.clear();
        if (nActive >= 2) rowEdges.reserve(nActive);
        bool rowOrdered = nActive >= 2;
        bool rowNeedsSort = false;
        for (const int i : active) {
            Edge& e = edges[i];
            if (nActive >= 2) {
                const int64_t hi = e.y1 < rowEnd ? e.y1 : rowEnd;
                const int64_t x0 = e.x;
                const int64_t x1 = e.slope == 0 ? x0 : edgeX(e, hi);
                const int64_t rMin = (x0 < x1 ? x0 : x1) - 1;
                rowNeedsSort |= !rowEdges.empty() && rowEdges.back().minX > rMin;
                rowEdges.push_back({&e, rMin, (x0 > x1 ? x0 : x1) + 1});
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
                const Edge& p = *ra.edge;
                for (size_t b = a + 1; b < nActive; ++b) {
                    const RowEdge& rb = rowEdges[b];
                    if (rb.minX >= ra.maxX) break;
                    const Edge& q = *rb.edge;
                    const int64_t lo = std::max({p.y0, q.y0, ys}), hi = std::min({p.y1, q.y1, rowEnd});
                    if (lo >= hi) continue;
                    const int64_t dl = edgeX(p, lo) - edgeX(q, lo);
                    const int64_t dh = edgeX(p, hi) - edgeX(q, hi);
                    // only reuse the row order when the quantized midpoints cannot tie.
                    if (rowOrdered && (dl >= -1 || dh >= -1)) {
                        const bool opening = p.slope < q.slope;
                        const int64_t y = opening ? lo : hi;
                        const int64_t dx = (p.x0 - q.x0) * kUnit +
                            (y - p.y0) * p.slope - (y - q.y0) * q.slope;
                        rowOrdered = dx <= (opening ? 0 : -kUnit);
                    }
                    if ((dl == 0) || (dh == 0) || ((dl < 0) == (dh < 0))) continue;
                    // a crossing event lands one past the floor of the lines' intersection
                    const int64_t crossing = floorDiv(((q.x0 - p.x0) << 12) + p.y0 * p.slope - q.y0 * q.slope,
                        p.slope - q.slope) + 1;
                    if (crossing > lo && crossing < hi) cut(crossing);
                }
            }
        }
        const auto byIndex = [&](size_t i) -> Edge& {
            return rowOrdered ? *rowEdges[i].edge : edges[active[i]];
        };
        // up to 64 edges can enter or leave at most twice each within this row.
        auto& changed = scratch_.changed;
        uint8_t links[128];
        uint64_t mask = 0;
        const bool indexed = nActive <= 64;
        const auto boundary = [&](int64_t y, size_t index) {
            cut(y);
            if (!indexed) return;
            auto& head = changed[y - ys];
            links[index] = head;
            head = static_cast<uint8_t>(index + 1);
        };
        for (size_t i = 0; i < nActive; ++i) {
            const auto& e = byIndex(i);
            if (e.y0 > ys) boundary(e.y0, 2 * i);
            else if (indexed) mask |= uint64_t{1} << i;
            if (e.y1 < rowEnd) boundary(e.y1, 2 * i + 1);
        }
        int64_t cursor = ys;
        while (groups) {
            const int i = std::countr_zero(groups);
            auto& bits = cuts[i];
            const int64_t end = ys + i * 64 + std::countr_zero(bits) + 1;
            bits &= bits - 1;
            if (!bits) groups &= groups - 1;
            int winding = 0;
            int64_t previous = 0, carry = 0;
            const auto accumulate = [&](Edge& e) {
                const int before = coverageWeight(winding);
                winding += e.direction;
                const int sign = coverageWeight(winding) - before;
                const int64_t xs = e.x;
                e.x = edgeX(e, end);
                const int64_t triangle = !sign ? 0 : (xs >> 12) == (e.x >> 12)
                    ? sameColumn(xs, e.x, end - cursor, sign) : crossColumns(e, xs, cursor, end - cursor, sign);
                if (before && e.x > previous) {
                    fillBetween(previous, e.x, before * (end - cursor), carry, triangle);
                    carry = 0;
                } else {
                    if (carry) touch(previous >> 12, carry);
                    carry = triangle;
                }
                previous = e.x;
            };
            auto& head = changed[cursor - ys];
            while (head) {
                const unsigned entry = head - 1;
                mask ^= uint64_t{1} << (entry >> 1);
                head = links[entry];
            }
            slice.clear();
            const auto visit = [&](Edge& e) {
                if (rowOrdered) accumulate(e);
                else {
                    const int64_t key = e.x0 + (((cursor + end - 2 * e.y0) * e.slope) >> 13);
                    slice.push_back({&e, key});
                }
            };
            if (indexed) {
                for (auto bits = mask; bits; bits &= bits - 1)
                    visit(byIndex(std::countr_zero(bits)));
            } else {
                for (size_t j = 0; j < nActive; ++j) {
                    auto& e = byIndex(j);
                    if (e.y0 <= cursor && cursor < e.y1) visit(e);
                }
            }
            const size_t nSlice = slice.size();
            if (nSlice <= 16) {
                for (size_t i = 1; i < nSlice; ++i) {
                    const SliceEdge v = slice[i];
                    size_t j = i;
                    while (j > 0 && v < slice[j - 1]) {
                        slice[j] = slice[j - 1];
                        --j;
                    }
                    slice[j] = v;
                }
            } else {
                std::sort(slice.begin(), slice.end());
            }
            for (const auto& entry : slice) accumulate(*entry.edge);
            if (carry) touch(previous >> 12, carry);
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
        int runAlpha = 0, runStart = 0;
        int64_t word = 0;
        const int groups = (width_ - 1) / 4096 + 1;
        for (int group = 0; group < groups; ++group) {
            uint64_t blocks = scratch_.groups[group];
            scratch_.groups[group] = 0;
            while (blocks) {
                const int i = group * 64 + std::countr_zero(blocks);
                blocks &= blocks - 1;
                uint64_t bits = scratch_.touched[i];
                scratch_.touched[i] = 0;
                while (bits) {
                    const int x = i * 64 + std::countr_zero(bits);
                    bits &= bits - 1;
                    word += scratch_.deltas[x];
                    scratch_.deltas[x] = 0;
                    const int alpha = alphaFromWord(word);
                    if (alpha == runAlpha) continue;
                    if (runAlpha) emitSpan(runStart, y, x - runStart, runAlpha);
                    runStart = x;
                    runAlpha = alpha;
                }
            }
        }
        if (runAlpha) emitSpan(runStart, y, width_ - runStart, runAlpha);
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
