#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace peach_layer_curve {

// quartz core scan-converts y-monotone cubic arcs as pieces whose x is a
// quadratic of y. each texel row sees the chord between the top and bottom.
// a piece through the cubic's ends takes the leading coefficient 0.9 * S / dy^3,
// S being cross terms of the control points; the cubic splits at t = 0.5 until
// the area between it and the quadratic over each third of t is at most 0.125
// texels per texel of chord
struct ArcPoint {
    double x, y;
};

using ArcCubic = std::array<ArcPoint, 4>;

struct ArcPiece {
    double lo, hi, a, b, c;
    double xAt(double y) const { return (a * y + b) * y + c; }
};

inline ArcPoint arcAt(const ArcCubic& p, double t) {
    const double u = 1 - t;
    const double w0 = u * u * u, w1 = 3 * t * u * u, w2 = 3 * t * t * u, w3 = t * t * t;
    return {w0 * p[0].x + w1 * p[1].x + w2 * p[2].x + w3 * p[3].x,
            w0 * p[0].y + w1 * p[1].y + w2 * p[2].y + w3 * p[3].y};
}

// the integral of x dy along the cubic from t0 to t1; the integrand has degree
// five, which three gauss points integrate exactly
inline double arcAreaX(const ArcCubic& p, double t0, double t1) {
    static const double nodes[3] = {-0.7745966692414834, 0, 0.7745966692414834};
    static const double weights[3] = {5.0 / 9, 8.0 / 9, 5.0 / 9};
    double sum = 0;
    for (int i = 0; i < 3; i++) {
        const double t = (t0 + t1) / 2 + (t1 - t0) / 2 * nodes[i];
        const double u = 1 - t;
        const double dy = 3 * u * u * (p[1].y - p[0].y) + 6 * u * t * (p[2].y - p[1].y) +
                          3 * t * t * (p[3].y - p[2].y);
        sum += weights[i] * arcAt(p, t).x * dy;
    }
    return sum * (t1 - t0) / 2;
}

inline void arcPieces(const ArcCubic& p, int depth, std::vector<ArcPiece>& out) {
    const double inv = 1 / (p[0].y - p[3].y);
    const double s = p[2].y * (p[1].x + p[0].x - 2 * p[3].x) +
                     p[3].y * (2 * p[2].x + p[1].x - 3 * p[0].x) +
                     p[0].y * (3 * p[3].x - 2 * p[1].x - p[2].x) +
                     p[1].y * (2 * p[0].x - p[2].x - p[3].x);
    const double a = inv * inv * inv * 0.9 * s;
    const double b = ((p[0].x - p[3].x) + (p[3].y * p[3].y - p[0].y * p[0].y) * a) * inv;
    const double c = p[0].x - p[0].y * (b + p[0].y * a);
    bool fits = true;
    for (int i = 0; i < 3 && fits; i++) {
        const ArcPoint q0 = arcAt(p, i / 3.0), q1 = arcAt(p, (i + 1) / 3.0);
        const double quad = c * (q1.y - q0.y) + b / 2 * (q1.y * q1.y - q0.y * q0.y) +
                            a / 3 * (q1.y * q1.y * q1.y - q0.y * q0.y * q0.y);
        fits = std::abs(arcAreaX(p, i / 3.0, (i + 1) / 3.0) - quad) <=
               0.125 * std::hypot(q1.x - q0.x, q1.y - q0.y);
    }
    if (fits || depth <= 1) {
        out.push_back({std::min(p[0].y, p[3].y), std::max(p[0].y, p[3].y), a, b, c});
        return;
    }
    const ArcPoint m01 = {(p[0].x + p[1].x) / 2, (p[0].y + p[1].y) / 2};
    const ArcPoint m12 = {(p[1].x + p[2].x) / 2, (p[1].y + p[2].y) / 2};
    const ArcPoint m23 = {(p[2].x + p[3].x) / 2, (p[2].y + p[3].y) / 2};
    const ArcPoint l = {(m01.x + m12.x) / 2, (m01.y + m12.y) / 2};
    const ArcPoint r = {(m12.x + m23.x) / 2, (m12.y + m23.y) / 2};
    const ArcPoint mid = {(l.x + r.x) / 2, (l.y + r.y) / 2};
    arcPieces({p[0], m01, l, mid}, depth - 1, out);
    arcPieces({mid, r, m23, p[3]}, depth - 1, out);
}

}  // namespace peach_layer_curve
