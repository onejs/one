#include "../frame-breakdown.h"
// the box painter: a node's background fill, borders, outline, shadows,
// padding-edge clip, and the rect / rrect / continuous-corner geometry every
// other painter (images, lottie, gradients, wireframe) draws and clips with.
//
// called straight from the renderer through raw wasm exports
// (ck._peach_box_*), with the canvas and paint as the raw Skia pointers their
// wrappers hold (`ptr`) and every other argument a scalar, so a call costs
// one wasm transition and no heap traffic.
//
// geometry is computed in double, in the same operation order the renderer
// used, and narrowed to float exactly where the old code narrowed (a
// Float32Array store, or a float argument), so the Skia calls and
// their arguments are the ones the JavaScript painter made, bit for bit.
//
// shape arguments: `squircle` < 0 is a plain box (rect when every radius is
// under 0.001, rrect otherwise); >= 0 is the continuous corner with that
// smoothing amount in [0, 1], or kMaskedContinuous for masked layer corners.

#include "include/core/SkBlender.h"
#include "include/core/SkBlurTypes.h"
#include "android_ripple.h"
#include "android_switch.h"
#include "android_switch_size.h"
#include "box_geometry.h"
#include "continuous_shape.h"
#include "css_rounded_box.h"
#include "layer_curve.h"
#include "path_coverage.h"

#include "include/core/SkCanvas.h"
#include "include/core/SkClipOp.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkM44.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPathEffect.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkRuntimeEffect.h"
#include "src/core/SkPathPriv.h"
#include "include/utils/SkShadowUtils.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace peach_walk {
void noteMotion(SkCanvas* canvas, int damageId, double dpr, double x, double y, double w, double h);
}

namespace peach_box {
bool gForceAnalyticSquircle = false;
bool gMotionClipActive = false;
bool gTrackRecordedSquircle = false;
double gRecordingBaseScale = 1;
double gRecordedMaxSquircleRadius = 0;

#ifdef SK_GRAPHITE
bool ClipEntry::sameSize(const ClipEntry& b) const {
    // a whole mask serves one exact size, so only float noise may differ
    constexpr double tolerance = 1.0 / 256;
    return std::fabs(dw - b.dw) <= tolerance && std::fabs(dh - b.dh) <= tolerance &&
           std::fabs(dtl - b.dtl) <= tolerance && std::fabs(dtr - b.dtr) <= tolerance &&
           std::fabs(dbr - b.dbr) <= tolerance && std::fabs(dbl - b.dbl) <= tolerance &&
           squircle == b.squircle;
}

bool ClipEntry::stationary(const ClipEntry& b) const {
    return std::fabs(cx - b.cx) <= 0.5 && std::fabs(cy - b.cy) <= 0.5 && sameSize(b);
}

bool ClipHistory::record(ClipEntry entry, bool motion) {
    if (!std::isfinite(entry.cx) || !std::isfinite(entry.cy)) return motion;
    // the paint order usually holds across frames. compare in place before
    // searching for a stationary match after an insertion or a partial walk.
    const auto index = current.size();
    const auto keep = [&](int still) {
        entry.still = std::min(still, kSettledFrames);
        current.push_back(entry);
        return entry.still < kSettledFrames;
    };
    if (index < previous.size() && previous[index].stationary(entry)) return keep(previous[index].still + 1);
    if (!sorted) {
        std::sort(previous.begin(), previous.end(), [](const auto& a, const auto& b) { return a.cx < b.cx; });
        sorted = true;
    }
    auto it = std::lower_bound(previous.begin(), previous.end(), entry.cx - 0.5,
                               [](const auto& clip, double x) { return clip.cx < x; });
    for (; it != previous.end() && it->cx <= entry.cx + 0.5; ++it)
        if (it->stationary(entry)) return keep(it->still + 1);
    if (motion) return keep(0);
    for (const auto& prev : previous) {
        const bool translating = prev.sameSize(entry);
        const double reachX = translating ? entry.dw * 0.5 + 128 : std::max(prev.dw, entry.dw) * 0.5 + 64;
        const double reachY = translating ? entry.dh * 0.5 + 128 : std::max(prev.dh, entry.dh) * 0.5 + 64;
        if (std::fabs(prev.cx - entry.cx) <= reachX && std::fabs(prev.cy - entry.cy) <= reachY) return keep(0);
    }
    return keep(kSettledFrames);
}

bool clipActivelyResizing(SkCanvas* canvas, double x, double y, double w, double h,
                          double tl, double tr, double br, double bl, double squircle) {
    const SkMatrix& m = canvas->getTotalMatrix();
    const double sx = std::hypot(static_cast<double>(m.getScaleX()), static_cast<double>(m.getSkewY()));
    const double sy = std::hypot(static_cast<double>(m.getSkewX()), static_cast<double>(m.getScaleY()));
    const double sr = std::max(sx, sy);
    const SkPoint center = m.mapPoint({static_cast<float>(x + w * 0.5), static_cast<float>(y + h * 0.5)});
    const ClipEntry entry = {center.x(), center.y(), w * sx, h * sy,
                             tl * sr, tr * sr, br * sr, bl * sr, squircle};
    const ClipFrame* frame = ClipFrame::active;
    if (!(frame ? frame->history->record(entry, gMotionClipActive) : gMotionClipActive)) return false;
    // repaints until the shape has settled into its exact corner
    if (frame) peach_walk::noteMotion(canvas, frame->damageId, frame->dpr, x, y, w, h);
    return true;
}
#endif
}

extern "C" EMSCRIPTEN_KEEPALIVE SkData* peach_skpicture_serialize(const SkPicture* picture) {
    return picture->serialize().release();
}

extern "C" EMSCRIPTEN_KEEPALIVE size_t peach_skdata_size(const SkData* data) {
    return data->size();
}

extern "C" EMSCRIPTEN_KEEPALIVE const void* peach_skdata_bytes(const SkData* data) {
    return data->data();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_skdata_unref(SkData* data) {
    data->unref();
}

// the picture serialized at `bytes`, as one reference the caller adopts; null
// when the bytes do not decode
extern "C" EMSCRIPTEN_KEEPALIVE SkPicture* peach_skpicture_make(const void* bytes, size_t size) {
    return SkPicture::MakeFromData(bytes, size).release();
}

namespace {

enum BorderStyle { kSolid = 0, kDashed = 1, kDotted = 2, kDouble = 3 };

struct Radii {
    double tl, tr, br, bl;
};

// core animation includes the near edge and excludes the far edge at pixel centers.
float layerEdge(double point) {
    return std::nextafter(static_cast<float>(point), -std::numeric_limits<float>::infinity());
}

void clipLayerBounds(SkCanvas* canvas, double x, double y, double w, double h) {
    canvas->clipRect(SkRect::MakeLTRB(layerEdge(x), layerEdge(y), layerEdge(x + w), layerEdge(y + h)));
}

bool isRectCorners(const Radii& r) {
    return r.tl <= 0.001 && r.tr <= 0.001 && r.br <= 0.001 && r.bl <= 0.001;
}

SkRect ltrb(double l, double t, double r, double b) {
    return SkRect::MakeLTRB(static_cast<float>(l), static_cast<float>(t), static_cast<float>(r),
                            static_cast<float>(b));
}

SkRect xywh(double x, double y, double w, double h) { return ltrb(x, y, x + w, y + h); }

// react native's ensureNoOverlap (BaseViewProps.cpp, BorderRadiusStyle.kt):
// each edge scales the corners on it by min(length / sum, 1), and a corner
// takes the tighter of its two edges, so one overflowing edge leaves the
// other corners as authored
Radii clampRadii(double w, double h, const Radii& r) {
    auto edge = [](double sum, double length) { return sum > 0 ? std::min(length / sum, 1.0) : 0.0; };
    const double top = edge(r.tl + r.tr, w);
    const double right = edge(r.tr + r.br, h);
    const double bottom = edge(r.bl + r.br, w);
    const double left = edge(r.tl + r.bl, h);
    return {std::max(0.0, r.tl * std::min(top, left)), std::max(0.0, r.tr * std::min(top, right)),
            std::max(0.0, r.br * std::min(bottom, right)),
            std::max(0.0, r.bl * std::min(bottom, left))};
}

// [l, t, r, b] then one (rx, ry) pair per corner, clockwise from top-left:
// the twelve floats CanvasKit reads into SkRRect::setRectRadii, clamped first
// so skia's own css scaling never applies
SkRRect rrect(double x, double y, double w, double h, const Radii& authored) {
    const Radii r = clampRadii(w, h, authored);
    const SkVector radii[4] = {
            {static_cast<float>(r.tl), static_cast<float>(r.tl)},
            {static_cast<float>(r.tr), static_cast<float>(r.tr)},
            {static_cast<float>(r.br), static_cast<float>(r.br)},
            {static_cast<float>(r.bl), static_cast<float>(r.bl)},
    };
    SkRRect out;
    out.setRectRadii(xywh(x, y, w, h), radii);
    return out;
}

SkPoint pt(double x, double y) { return {static_cast<float>(x), static_cast<float>(y)}; }

// javascript's Math.round: halves round toward positive infinity, where
// std::round rounds them away from zero
double jsRound(double v) {
    const double floor = std::floor(v);
    return v - floor >= 0.5 ? floor + 1 : floor;
}

struct Point {
    double x, y;
};

// ios continuous corners are what CALayer cornerCurve .continuous renders.
// a corner of radius r
// owns a zone reaching kZone * r along both edges. in the zone's frame, scaled
// so each edge sits at 1 and the zone's inner corner at the origin, the
// outline is the zero set of
//   (1 - t) * (|p| - 1 / (1 + rho^2 * P(rho)))  +  t * (arc distance)
// with rho = min / max of p's coordinates, P the shader's quartic, and the
// arc distance that of the plain borderRadius arc. t leans toward the arc as
// a corner's zone crosses its edge's midpoint, taken from the half length of
// the edge each octant of the zone runs along; the octants still meet on the
// diagonal when the sides differ. corners whose zones cross a midpoint are
// cut there, the way the shader folds the box into one quadrant.
constexpr double kZone = 1.52866495;
// where the arc leaves an edge, in zone units
constexpr double kArcStart = (kZone - 1) / kZone;
constexpr double kQuarterPi = 0.78539816339744831;
constexpr double kHalfPi = 1.5707963267948966;

// the arc weight for a corner of radius r on an edge of half length `half`,
// with the shader's constants
double arcWeight(double half, double r) {
    return std::clamp((1.52866 - half / r) / 0.52866, 0.0, 1.0);
}

// the outline's point at angle th from the zone origin, where 0 points at the
// vertical edge's (1, 0) and pi / 2 at the horizontal edge's (0, 1)
Point outlinePoint(double th, double t) {
    const double c = std::cos(th);
    const double s = std::sin(th);
    const double m = std::max(c, s);
    const double n = std::min(c, s);
    const double rho = n / m;
    const double poly = (((0.926054001 * rho - 3.15600991) * rho + 3.64122009) * rho -
                         1.26803005) * rho - 0.268530995;
    const double curve = 1 / (1 + rho * rho * poly);
    double d = curve;
    if (t > 0) {
        // only the major axis inside the arc's range: the arc term is linear
        d = ((1 - t) * curve + t) / (1 - t + t * m);
        if (d * n > kArcStart) {
            // both axes inside it: the blend squared into a quadratic in the
            // distance
            const double a = (1 - t) * curve + t / kZone;
            const double b = 1 - t;
            const double a2 = t * t - b * b;
            const double a1 = 2 * a * b - 2 * t * t * kArcStart * (m + n);
            const double a0 = 2 * t * t * kArcStart * kArcStart - a * a;
            if (std::abs(a2) < 1e-12) {
                d = -a0 / a1;
            } else {
                const double root = std::sqrt(std::max(0.0, a1 * a1 - 4 * a2 * a0));
                const double first = (-a1 + root) / (2 * a2);
                // the root inside the arc's range that keeps the squared side
                // non-negative
                d = first * n > kArcStart - 1e-9 && a - b * first >= -1e-9
                            ? first
                            : (-a1 - root) / (2 * a2);
            }
        }
    }
    return {d * c, d * s};
}

// f's zero on [lo, hi], f(lo) < 0 <= f(hi), by false position with the
// illinois step: a handful of evaluations where bisection needs forty
template <typename F>
double solveAngle(F f, double lo, double hi) {
    double fLo = f(lo);
    double fHi = f(hi);
    double mid = lo;
    int kept = 0;
    for (int i = 0; i < 30; i++) {
        mid = (lo * fHi - hi * fLo) / (fHi - fLo);
        const double fMid = f(mid);
        if (std::abs(fMid) < 1e-11) break;
        // an end kept twice running has its value halved
        if (fMid < 0) {
            lo = mid;
            fLo = fMid;
            if (kept == 1) fHi /= 2;
            kept = 1;
        } else {
            hi = mid;
            fHi = fMid;
            if (kept == -1) fLo /= 2;
            kept = -1;
        }
    }
    return mid;
}

// the angle in the vertical-edge octant where the arc term's minor axis
// switches on, a kink in the outline's curvature every fit has to split at.
// the pure curve (t 0) has none; 0.335 is where splitting it fits best.
double arcSwitchAngle(double t) {
    if (t <= 0) return 0.335;
    auto f = [t](double th) { return outlinePoint(th, t).y - kArcStart; };
    return f(kQuarterPi) <= 0 ? kQuarterPi : solveAngle(f, 0, kQuarterPi);
}

struct Cubic {
    Point p0, c1, c2, p3;
};

// a corner's outline in zone units between angles lo and hi, from the
// vertical edge toward the horizontal one. each octant splits where its
// curvature kinks, and three hermite cubics per piece hold the outline within
// 1e-4 zones. returns the cubic count.
int fitCorner(double weightH, double weightW, double lo, double hi, Cubic cubics[12]) {
    const double switchH = arcSwitchAngle(weightH);
    const double switchW = kHalfPi - arcSwitchAngle(weightW);
    const double pieces[4][3] = {{0, switchH, weightH},
                                 {switchH, kQuarterPi, weightH},
                                 {kQuarterPi, switchW, weightW},
                                 {switchW, kHalfPi, weightW}};
    constexpr int kSegments = 3;
    constexpr double kStep = 1e-7;
    int count = 0;
    for (const auto& piece : pieces) {
        const double a = std::max(piece[0], lo);
        const double b = std::min(piece[1], hi);
        const double t = piece[2];
        if (b - a <= 1e-9) continue;
        // each node's point and its tangent over a third of a segment, taken
        // one step inside the piece so a kink at its ends never leaks in
        const double scale = (b - a) / kSegments / 3 / kStep;
        Point p0 = outlinePoint(a, t);
        const Point q = outlinePoint(a + kStep, t);
        Point d0 = {(q.x - p0.x) * scale, (q.y - p0.y) * scale};
        for (int k = 1; k <= kSegments; k++) {
            const double ak = a + (b - a) * k / kSegments;
            const double sign = k == kSegments ? -1 : 1;
            const Point p3 = outlinePoint(ak, t);
            const Point q3 = outlinePoint(ak + sign * kStep, t);
            const Point d3 = {(q3.x - p3.x) * sign * scale, (q3.y - p3.y) * sign * scale};
            cubics[count++] = {p0, {p0.x + d0.x, p0.y + d0.y}, {p3.x - d3.x, p3.y - d3.y}, p3};
            p0 = p3;
            d0 = d3;
        }
    }
    return count;
}

// one corner's outline as cubics in clockwise order. (cx, cy) is the box
// corner, (sx, sy) the signs pointing into the box. `upward` walks from the
// vertical edge to the horizontal one. `ownW` and `ownH` are the lengths of
// the horizontal and vertical edges the corner owns, up to where it meets its
// neighbour on each. returns the outline's two ends, and whether each was cut
// at that split instead of reaching its edge.
struct CornerEnds {
    Point first, last;
    bool firstCut, lastCut;
};

CornerEnds cornerOutline(double cx, double cy, double sx, double sy, bool upward, double r,
                         double ownW, double ownH, double amount, Cubic cubics[12], int& count) {
    const double zone = kZone * r;
    // the octant along the horizontal edge takes its weight from the length
    // it owns there, the one along the vertical edge from its length there;
    // smoothing below 1 leans both to the arc
    const double weightW = 1 - amount * (1 - arcWeight(ownW, r));
    const double weightH = 1 - amount * (1 - arcWeight(ownH, r));
    // the splits in zone units, cutting the outline when positive. the
    // outline's y rises and its x falls from angle 0 to pi / 2, so a split
    // past the diagonal, which only an unclamped radius reaches, cuts the other
    // octant. the octants' diagonal points agree within 5e-6 zones, and only a
    // cut corner reads them.
    const double xCut = 1 - ownW / zone;
    const double yCut = 1 - ownH / zone;
    const bool cut = xCut > 0 || yCut > 0;
    const double diagonalH = cut ? outlinePoint(kQuarterPi, weightH).y : 0;
    const double diagonalW = cut ? outlinePoint(kQuarterPi, weightW).y : 0;
    auto yAt = [&](double t) { return [&, t](double a) { return outlinePoint(a, t).y - yCut; }; };
    auto xAt = [&](double t) { return [&, t](double a) { return xCut - outlinePoint(a, t).x; }; };
    const double lo = yCut <= 0            ? 0
                      : yCut < diagonalH   ? solveAngle(yAt(weightH), 0, kQuarterPi)
                      : yCut <= diagonalW  ? kQuarterPi
                                           : solveAngle(yAt(weightW), kQuarterPi, kHalfPi);
    const double hi = xCut <= 0            ? kHalfPi
                      : xCut < diagonalW   ? solveAngle(xAt(weightW), kQuarterPi, kHalfPi)
                      : xCut <= diagonalH  ? kQuarterPi
                                           : solveAngle(xAt(weightH), 0, kQuarterPi);
    if (lo >= hi) {
        // the splits' meeting point is outside the outline, so nothing of this
        // corner's quadrant is inside: the outline passes through that point
        count = 0;
        const Point center = {cx + sx * ownW, cy + sy * ownH};
        return {center, center, true, true};
    }
    Cubic fitted[12];
    const Cubic* fit = fitted;
    if (weightH <= 0 && weightW <= 0 && lo == 0 && hi == kHalfPi) {
        // the uncut pure curve is one shape in zone units for every box: fit it once
        static Cubic pure[12];
        static const int pureCount = fitCorner(0, 0, 0, kHalfPi, pure);
        fit = pure;
        count = pureCount;
    } else {
        count = fitCorner(weightH, weightW, lo, hi, fitted);
    }
    auto map = [&](Point p) { return Point{cx + sx * zone * (1 - p.x), cy + sy * zone * (1 - p.y)}; };
    for (int i = 0; i < count; i++) {
        const Cubic& c = fit[upward ? i : count - 1 - i];
        cubics[i] = upward ? Cubic{map(c.p0), map(c.c1), map(c.c2), map(c.p3)}
                           : Cubic{map(c.p3), map(c.c2), map(c.c1), map(c.p0)};
    }
    const bool loCut = lo > 0;
    const bool hiCut = hi < kHalfPi;
    return {cubics[0].p0, cubics[count - 1].p3, upward ? loCut : hiCut, upward ? hiCut : loCut};
}

// `amount` is expo-squircle-view's smoothing: 1 is iOS, 0 the plain arc. the
// radii are CALayer's, which CA never clamps; callers clamp them the way
// react native does before they reach the layer. unequal radii are
// CALayer.cornerRadii's: measured on iOS 27, each corner owns an edge up to
// the proportional split L * r / (r + n), n its neighbour's radius on it,
// which equal radii put at the half
SkPath buildSquirclePath(double x, double y, double w, double h, const Radii& r, double amount) {
    SkPathBuilder b;
    if (r.tl <= 0 && r.tr <= 0 && r.br <= 0 && r.bl <= 0) {
        b.addRect(xywh(x, y, w, h), SkPathDirection::kCW);
        return b.detach();
    }
    // clockwise from the top-left corner's end on the top edge
    const double cornerR[4] = {r.tr, r.br, r.bl, r.tl};
    const double cornerX[4] = {x + w, x + w, x, x};
    const double cornerY[4] = {y, y + h, y + h, y};
    // how much of an edge of length `length` a corner of radius `own` owns
    // against its neighbour's `other`
    const bool masked = amount == peach_box::kMaskedContinuous;
    if (masked) amount = 1;
    auto split = [masked](double length, double own, double other) {
        if (masked) return length / 2;
        return own + other > 0 ? length * own / (own + other) : length / 2;
    };
    // the split on the edge each corner's outline arrives along
    const Point mids[4] = {{x + split(w, r.tl, r.tr), y},
                           {x + w, y + split(h, r.tr, r.br)},
                           {x + w - split(w, r.br, r.bl), y + h},
                           {x, y + h - split(h, r.bl, r.tl)}};
    // the horizontal and vertical neighbour of each corner
    const double neighbourW[4] = {r.tl, r.bl, r.br, r.tr};
    const double neighbourH[4] = {r.br, r.tr, r.tl, r.bl};
    Cubic cubics[4][12];
    int counts[4];
    CornerEnds ends[4];
    for (int i = 0; i < 4; i++) {
        const double cx = cornerX[i];
        const double cy = cornerY[i];
        if (cornerR[i] <= 0) {
            counts[i] = 0;
            ends[i] = {{cx, cy}, {cx, cy}, false, false};
            continue;
        }
        // bottom-right and top-left walk up from their vertical edge,
        // top-right and bottom-left down from their horizontal one
        ends[i] = cornerOutline(cx, cy, cx > x ? -1 : 1, cy > y ? -1 : 1, i == 1 || i == 3,
                                cornerR[i], split(w, cornerR[i], neighbourW[i]),
                                split(h, cornerR[i], neighbourH[i]), amount, cubics[i],
                                counts[i]);
    }
    Point at = ends[3].last;
    b.moveTo(pt(at.x, at.y));
    auto lineTo = [&](Point p) {
        if (p.x == at.x && p.y == at.y) return;
        b.lineTo(pt(p.x, p.y));
        at = p;
    };
    // the outline is convex unless a cut outline meets, at a split, one that
    // does not mirror it
    bool convex = true;
    const CornerEnds* prev = &ends[3];
    double prevR = cornerR[3];
    for (int i = 0; i < 4; i++) {
        convex = convex && prev->lastCut == ends[i].firstCut && (!prev->lastCut || prevR == cornerR[i]);
        // an outline cut at a split meets its neighbour's there, or the
        // edge's split when the neighbour reaches the edge
        if (prev->lastCut != ends[i].firstCut) lineTo(mids[i]);
        lineTo(ends[i].first);
        for (int k = 0; k < counts[i]; k++) {
            const Cubic& c = cubics[i][k];
            b.cubicTo(pt(c.c1.x, c.c1.y), pt(c.c2.x, c.c2.y), pt(c.p3.x, c.p3.y));
            at = c.p3;
        }
        prev = &ends[i];
        prevR = cornerR[i];
    }
    b.close();
    SkPath path = b.detach();
    // skia's exact convexity test reads float noise at the cubics' smooth
    // joins as turns, so a convex outline is declared to keep the convex
    // fill renderers
    if (convex) SkPathPriv::SetConvexity(path, SkPathConvexity::kConvex_CW);
    return path;
}

// perf: graphite keys clip and fill masks by path generation id. reusing the
// same path avoids rasterizing stationary corners and inset shadows every frame.
struct BoxPathHash {
    template <size_t N>
    size_t operator()(const std::array<double, N>& key) const noexcept {
        uint64_t h = 14695981039346656037ull;
        for (double v : key) {
            uint64_t bits = 0;
            if (v != 0.0) std::memcpy(&bits, &v, sizeof bits);
            h ^= bits;
            h *= 1099511628211ull;
        }
        return static_cast<size_t>(h ^ (h >> 32));
    }
};

template <size_t N>
using BoxPaths = std::unordered_map<std::array<double, N>, SkPath, BoxPathHash>;

template <size_t N, typename Build>
SkPath cachedBoxPath(BoxPaths<N>& built, const std::array<double, N>& key, Build build) {
    const auto found = built.find(key);
    if (found != built.end()) return found->second;
    if (built.size() >= 512) built.clear();
    return built.emplace(key, build()).first->second;
}

BoxPaths<16> insetShadowPaths;

SkPath squirclePath(double x, double y, double w, double h, const Radii& r, double amount) {
    static BoxPaths<9> built;
    return cachedBoxPath(built, {x, y, w, h, r.tl, r.tr, r.br, r.bl, amount},
                         [&] { return buildSquirclePath(x, y, w, h, r, amount); });
}

// returns the number of path draws, for the render profile's counter
// a dash pattern runs from the path's start, so a dashed rounded box starts
// where ios starts it: the top of the left edge, clockwise into the top-left
// corner (RCTPathCreateWithRoundedRect). skia's rect and oval starts already
// match.
void drawRRect(SkCanvas* canvas, const SkRRect& box, const SkPaint& paint) {
    if (paint.getPathEffect()) {
        canvas->drawPath(SkPath::RRect(box, SkPathDirection::kCW, 7), paint);
        return;
    }
    canvas->drawRRect(box, paint);
}

// pure uncut uniform continuous corner max deviation from circular arc is 0.01713 * radius;
// restricted to scale/translate so max(|sx|, |sy|) is the exact maximal singular value
bool squircleFitsAnalyticRRect(const SkCanvas* canvas, double w, double h, const Radii& r,
                               double squircle, double pendingDeviceScale = 1) {
    if (!canvas || squircle < 0 || !(w > 0 && h > 0)) return false;
    const double radius = r.tl;
    if (!(radius > 0) || r.tr != radius || r.br != radius || r.bl != radius) return false;
    if (radius * kZone > std::min(w, h) * 0.5) return false;
    const SkMatrix m = canvas->getTotalMatrix();
    const double rawScale = m.isScaleTranslate()
            ? std::max(std::abs(static_cast<double>(m.getScaleX())),
                       std::abs(static_cast<double>(m.getScaleY())))
            : std::numeric_limits<double>::infinity();
    const bool safeScale = std::isfinite(rawScale) && std::isfinite(pendingDeviceScale) &&
                           pendingDeviceScale > 0;
    if (peach_box::gTrackRecordedSquircle) {
        const double pendingFactor = peach_box::gRecordingBaseScale > 0
                ? std::max(1.0, pendingDeviceScale / peach_box::gRecordingBaseScale)
                : pendingDeviceScale;
        const double effective = safeScale
                ? radius * rawScale * pendingFactor
                : std::numeric_limits<double>::infinity();
        if (effective > peach_box::gRecordedMaxSquircleRadius)
            peach_box::gRecordedMaxSquircleRadius = effective;
    }
    if (!safeScale) return false;
    if (peach_box::gForceAnalyticSquircle) return true;
#ifdef SK_GRAPHITE
    if (!canvas->recorder()) return false;
#else
    if (!canvas->getSurface()) return false;
#endif
    return peach_box::squircleFitsAnalyticScale(radius, rawScale * pendingDeviceScale);
}

int drawBox(SkCanvas* canvas, const SkPaint& paint, double x, double y, double w, double h,
            const Radii& r, double squircle) {
    if (squircle >= 0) {
        const Radii clamped = clampRadii(w, h, r);
        if (squircleFitsAnalyticRRect(canvas, w, h, clamped, squircle)) {
            drawRRect(canvas, rrect(x, y, w, h, clamped), paint);
            return 0;
        }
#ifdef SK_GRAPHITE
        if (canvas->recorder() &&
            peach_box::clipActivelyResizing(canvas, x, y, w, h, clamped.tl, clamped.tr,
                                            clamped.br, clamped.bl, squircle)) {
            drawRRect(canvas, rrect(x, y, w, h, clamped), paint);
            return 0;
        }
#endif
        // blur mask filters are translation-invariant, so translating the canvas
        // lets blurred squircle shadows keep a stable (0,0) SkPath generation id.
        const bool local = (x != 0 || y != 0) && paint.getStyle() == SkPaint::kFill_Style &&
                           !paint.getShader() && !paint.getImageFilter() && !paint.getPathEffect();
        SkAutoCanvasRestore placement(canvas, local);
        if (local) canvas->translate(static_cast<float>(x), static_cast<float>(y));
        canvas->drawPath(squirclePath(local ? 0 : x, local ? 0 : y, w, h,
                                      clamped, squircle), paint);
        return 1;
    }
    if (isRectCorners(r)) {
        canvas->drawRect(xywh(x, y, w, h), paint);
        return 0;
    }
    drawRRect(canvas, rrect(x, y, w, h, r), paint);
    return 0;
}

// store translation in the canvas transform so graphite can reuse the outline's mask
void clipContinuousBox(SkCanvas* canvas, double x, double y, double w, double h,
                       const Radii& r, double squircle, SkClipOp op) {
    const Radii clamped = clampRadii(w, h, r);
    // a side with no rounding ends on a whole pixel, as a plain clip does, so two
    // boxes that meet inside one leave no seam between them
    const bool squareTop = r.tl <= 0 && r.tr <= 0, squareBottom = r.bl <= 0 && r.br <= 0;
    if (op == SkClipOp::kIntersect && (squareTop || squareBottom)) {
        if (squareTop && squareBottom) {
            canvas->clipRect(xywh(x, y, w, h), op, false);
            return;
        }
        canvas->clipRect(xywh(x - 1, squareTop ? y : y - 1, w + 2, h + 1), op, false);
        if (squareTop) y -= 1;
        h += 1;
    }
    if (squircleFitsAnalyticRRect(canvas, w, h, clamped, squircle)) {
        canvas->clipRRect(rrect(x, y, w, h, clamped), op, true);
        return;
    }
#ifdef SK_GRAPHITE
    if (canvas->recorder()) {
        // resizing or scaling a squircle clip path every frame triggers full CPU mask
        // rasterization in graphite; use an analytic rrect clip while actively changing.
        if (peach_box::clipActivelyResizing(canvas, x, y, w, h, clamped.tl, clamped.tr,
                                            clamped.br, clamped.bl, squircle)) {
            canvas->clipRRect(rrect(x, y, w, h, clamped), op, true);
            return;
        }
    }
#endif
    const SkM44 matrix = canvas->getLocalToDevice();
    canvas->translate(static_cast<float>(x), static_cast<float>(y));
    canvas->clipPath(squirclePath(0, 0, w, h, clamped, squircle), op, true);
    canvas->setMatrix(matrix);
}

void clipBox(SkCanvas* canvas, double x, double y, double w, double h, const Radii& r,
             double squircle, SkClipOp op, bool alwaysRRect) {
    if (squircle >= 0) {
        clipContinuousBox(canvas, x, y, w, h, r, squircle, op);
        return;
    }
    if (!alwaysRRect && isRectCorners(r)) {
        canvas->clipRect(xywh(x, y, w, h), op, false);
        return;
    }
    canvas->clipRRect(rrect(x, y, w, h, r), op, true);
}

void setColor(SkPaint& paint, float r, float g, float b, float a) {
    paint.setColor(SkColor4f{r, g, b, a}, nullptr);
}

// react native's dash patterns, both platforms: dashed is three widths on
// and three off, dotted one on and one off, butt capped
// (RCTBorderDrawing.m, BorderDrawable.kt)
void applyStrokePattern(SkPaint& paint, double strokeWidth, int style) {
    if (style != kDashed && style != kDotted) return;
    const float on = static_cast<float>(strokeWidth * (style == kDashed ? 3 : 1));
    const float intervals[2] = {on, on};
    paint.setPathEffect(SkDashPathEffect::Make(intervals, 0));
}

struct Side {
    float r, g, b, a;
};

// the screen scale a border is drawn at, never below one
double pixelScale(double dpr) { return std::max(1.0, dpr != 0 && !std::isnan(dpr) ? dpr : 1.0); }

double roundBorderInsetToPixel(double value, double dpr) {
    if (value <= 0) return 0;
    const double scale = pixelScale(dpr);
    return std::max(1 / scale, jsRound(value * scale) / scale);
}

struct Corner {
    double width, height;
};

struct Corners {
    Corner tl, tr, br, bl;
};

Corners circularCorners(const Radii& r) {
    return {{r.tl, r.tl}, {r.tr, r.tr}, {r.br, r.br}, {r.bl, r.bl}};
}

SkRRect ellipticalRRect(double x, double y, double w, double h, const Corners& c) {
    const SkVector radii[4] = {
            {static_cast<float>(std::max(0.0, std::min(c.tl.width, w - c.tr.width))),
             static_cast<float>(std::max(0.0, std::min(c.tl.height, h - c.bl.height)))},
            {static_cast<float>(std::max(0.0, std::min(c.tr.width, w - c.tl.width))),
             static_cast<float>(std::max(0.0, std::min(c.tr.height, h - c.br.height)))},
            {static_cast<float>(std::max(0.0, std::min(c.br.width, w - c.bl.width))),
             static_cast<float>(std::max(0.0, std::min(c.br.height, h - c.tr.height)))},
            {static_cast<float>(std::max(0.0, std::min(c.bl.width, w - c.br.width))),
             static_cast<float>(std::max(0.0, std::min(c.bl.height, h - c.tl.height)))},
    };
    SkRRect out;
    out.setRectRadii(xywh(x, y, w, h), radii);
    return out;
}

// the two points where the line through `a` and `b` meets the ellipse
// inscribed in (ex, ey, ew, eh); false when the line is vertical or the
// ellipse is empty
bool ellipseLine(double ex, double ey, double ew, double eh, Point a, Point b, Point out[2]) {
    const double dx = b.x - a.x;
    if (std::abs(dx) < 0.0001 || ew <= 0 || eh <= 0) return false;
    const double centerX = ex + ew / 2;
    const double centerY = ey + eh / 2;
    const double x0 = a.x - centerX;
    const double y0 = a.y - centerY;
    const double x1 = b.x - centerX;
    const double y1 = b.y - centerY;
    const double m = (y1 - y0) / (x1 - x0);
    const double ra = ew / 2;
    const double rb = eh / 2;
    const double c = y0 - m * x0;
    const double denominator = rb * rb + ra * ra * m * m;
    if (denominator <= 0) return false;
    const double discriminant = (ra * ra * (rb * rb - c * c)) / denominator;
    const double midpoint = -((2 * ra * ra * c * m) / (2 * denominator));
    const double spread = std::sqrt(discriminant + midpoint * midpoint);
    const double ix1 = midpoint + spread;
    const double ix2 = midpoint - spread;
    const double iy1 = m * ix1 + c;
    const double iy2 = m * ix2 + c;
    if (!std::isfinite(ix1) || !std::isfinite(iy1) || !std::isfinite(ix2) || !std::isfinite(iy2)) {
        return false;
    }
    out[0] = {ix1 + centerX, iy1 + centerY};
    out[1] = {ix2 + centerX, iy2 + centerY};
    return true;
}

// solid borders whose sides differ: each side is a quad from the outer corner
// to where the corner's diagonal meets the inner curve, filled under an
// even-odd clip of the outer and inner rounded boxes, so adjacent colors meet
// on the corner diagonal the way UIKit and CSS join them
int drawRoundedPerSideBorderFill(SkCanvas* canvas, double x, double y, double w, double h,
                                 double dpr, double topW, double rightW, double bottomW,
                                 double leftW, const Side sides[4], const Corners& outer) {
    const double top = roundBorderInsetToPixel(topW, dpr);
    const double right = roundBorderInsetToPixel(rightW, dpr);
    const double bottom = roundBorderInsetToPixel(bottomW, dpr);
    const double left = roundBorderInsetToPixel(leftW, dpr);
    if (top <= 0 && right <= 0 && bottom <= 0 && left <= 0) return 0;

    const double innerX = x + left;
    const double innerY = y + top;
    const double innerW = w - left - right;
    const double innerH = h - top - bottom;
    const Corners inner = {
            {std::max(0.0, outer.tl.width - left), std::max(0.0, outer.tl.height - top)},
            {std::max(0.0, outer.tr.width - right), std::max(0.0, outer.tr.height - top)},
            {std::max(0.0, outer.br.width - right), std::max(0.0, outer.br.height - bottom)},
            {std::max(0.0, outer.bl.width - left), std::max(0.0, outer.bl.height - bottom)},
    };

    Point hit[2];
    Point topLeft = {left, top};
    if (inner.tl.width > 0 && inner.tl.height > 0 &&
        ellipseLine(topLeft.x, topLeft.y, 2 * inner.tl.width, 2 * inner.tl.height, {0, 0},
                    topLeft, hit)) {
        topLeft = hit[1];
    }
    Point bottomLeft = {left, h - bottom};
    if (inner.bl.width > 0 && inner.bl.height > 0 &&
        ellipseLine(bottomLeft.x, bottomLeft.y - 2 * inner.bl.height, 2 * inner.bl.width,
                    2 * inner.bl.height, {0, h}, bottomLeft, hit)) {
        bottomLeft = hit[1];
    }
    Point topRight = {w - right, top};
    if (inner.tr.width > 0 && inner.tr.height > 0 &&
        ellipseLine(topRight.x - 2 * inner.tr.width, topRight.y, 2 * inner.tr.width,
                    2 * inner.tr.height, {w, 0}, topRight, hit)) {
        topRight = hit[0];
    }
    Point bottomRight = {w - right, h - bottom};
    if (inner.br.width > 0 && inner.br.height > 0 &&
        ellipseLine(bottomRight.x - 2 * inner.br.width, bottomRight.y - 2 * inner.br.height,
                    2 * inner.br.width, 2 * inner.br.height, {w, h}, bottomRight, hit)) {
        bottomRight = hit[0];
    }

    SkPaint paint;
    paint.setStyle(SkPaint::kFill_Style);
    paint.setAntiAlias(true);
    int pathDraws = 0;
    auto drawSide = [&](const Side& color, Point a, Point b, Point c, Point d) {
        if (color.a <= 0.001f) return;
        SkPathBuilder quad;
        quad.moveTo(pt(x + a.x, y + a.y));
        quad.lineTo(pt(x + b.x, y + b.y));
        quad.lineTo(pt(x + c.x, y + c.y));
        quad.lineTo(pt(x + d.x, y + d.y));
        quad.close();
        setColor(paint, color.r, color.g, color.b, color.a);
        canvas->drawPath(quad.detach(), paint);
        pathDraws++;
    };

    // square corners leave each side's quad inside the ring, or inside the box
    // when the sides overlap, and an antialiased path clip costs a graphite
    // mask the size of the box
    const bool rounded = outer.tl.width > 0 || outer.tl.height > 0 || outer.tr.width > 0 ||
                         outer.tr.height > 0 || outer.br.width > 0 || outer.br.height > 0 ||
                         outer.bl.width > 0 || outer.bl.height > 0;
    canvas->save();
    if (rounded) {
        SkPathBuilder clip(SkPathFillType::kEvenOdd);
        clip.addRRect(ellipticalRRect(x, y, w, h, outer), SkPathDirection::kCW);
        if (innerW > 0 && innerH > 0) {
            clip.addRRect(ellipticalRRect(innerX, innerY, innerW, innerH, inner),
                          SkPathDirection::kCW);
        }
        canvas->clipPath(clip.detach(), SkClipOp::kIntersect, true);
    } else if (!(innerW > 0 && innerH > 0)) {
        canvas->clipRect(xywh(x, y, w, h), SkClipOp::kIntersect, true);
    }
    // sides: top, right, bottom, left
    if (right > 0) drawSide(sides[1], {w, 0}, topRight, bottomRight, {w, h});
    if (bottom > 0) drawSide(sides[2], {0, h}, bottomLeft, bottomRight, {w, h});
    if (left > 0) drawSide(sides[3], {0, 0}, topLeft, bottomLeft, {0, h});
    if (top > 0) drawSide(sides[0], {0, 0}, topLeft, topRight, {w, 0});
    canvas->restore();
    return pathDraws;
}

// equal-width dashed, dotted or continuous-corner borders whose sides
// differ in color: the whole stroked box, once per side, clipped to that
// side's half of the box
int drawRoundedPerSideBorderStroke(SkCanvas* canvas, double x, double y, double w, double h,
                                   double strokeW, const Side sides[4], const Radii& radii,
                                   double squircle, int style) {
    if (strokeW <= 0) return 0;
    const double inset = strokeW / 2;
    const double strokeBoxW = w - strokeW;
    const double strokeBoxH = h - strokeW;
    if (strokeBoxW <= 0 || strokeBoxH <= 0) return 0;
    const Radii strokeRadii = {std::max(0.0, radii.tl - inset), std::max(0.0, radii.tr - inset),
                               std::max(0.0, radii.br - inset), std::max(0.0, radii.bl - inset)};

    SkPaint paint;
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(static_cast<float>(strokeW));
    paint.setAntiAlias(squircle >= 0 || !isRectCorners(radii));
    applyStrokePattern(paint, strokeW, style);

    const double midX = x + w / 2;
    const double midY = y + h / 2;
    const SkRect rects[4] = {
            ltrb(x, y, x + w, midY),
            ltrb(midX, y, x + w, y + h),
            ltrb(x, midY, x + w, y + h),
            ltrb(x, y, midX, y + h),
    };
    int pathDraws = 0;
    for (int i = 0; i < 4; i++) {
        if (sides[i].a <= 0.001f) continue;
        setColor(paint, sides[i].r, sides[i].g, sides[i].b, sides[i].a);
        canvas->save();
        canvas->clipRect(rects[i], SkClipOp::kIntersect, true);
        pathDraws += drawBox(canvas, paint, x + inset, y + inset, strokeBoxW, strokeBoxH,
                             strokeRadii, squircle);
        canvas->restore();
    }
    return pathDraws;
}

// core animation renders a layer's shadow on the layer's own grid: the shadow
// shape rasterized with antialiasing at one texel per unit of the canvas the
// caller scales to the grid, blurred by a gaussian of `sigma` texels, then
// scaled up bilinearly, so a zero radius still ramps over a texel. the mask depends only on the geometry, and
// the paint colors it. a box whose straight edges outrun its corners and the
// blur has a middle band that repeats one texel along that axis, so the mask
// keeps the corners and one texel of the band and the draw stretches it: rows
// of any length with the same corners, blur and fractional size share one
// small mask and one upload.
struct ShadowMaskKey {
    double w, h, tl, tr, br, bl, sigma, squircle;
    double pointScale;
    double strokeWidth = 0;
    double strokeInset = 0;
    double ytl = -1, ytr = -1, ybr = -1, ybl = -1;
    bool inverted = false;
    uint32_t premulRgba = 0;  // non-zero (high bit set) => premultiplied RGBA_8888 mask
    bool operator==(const ShadowMaskKey&) const = default;
};

struct ShadowCoverage {
    sk_sp<SkImage> image;
    sk_sp<SkImage> caster;

    size_t bytes() const {
        const size_t bpp = image && image->colorType() == kAlpha_8_SkColorType ? 1 : 4;
        return static_cast<size_t>(image->width()) * image->height() * bpp +
               (caster && caster != image
                        ? static_cast<size_t>(caster->width()) * caster->height()
                        : 0);
    }
};

struct ShadowMask {
    ShadowMaskKey key;
    ShadowCoverage coverage;
};

// masks by recency, most recent first, within a byte budget
constexpr size_t kShadowMaskBudget = 4 << 20;
std::vector<ShadowMask> gShadowMasks;
size_t gShadowMaskBytes = 0;

// quartz core's mask blur while the sigma in texels is at most 8: a separable
// gaussian of kernel radius ceil(2.5 sigma) whose weights exp(-k^2 / (2 sigma^2))
// are 14-bit fixed point summing to 1, run on the 8-bit mask along x then y
// the caller halves the grid
// and sigma together so the sigma never exceeds 8
void gaussianBlurMask(uint8_t* texels, int width, int height, double sigma) {
    const int radius = static_cast<int>(std::ceil(2.5 * sigma));
    std::vector<int> weights(radius + 1);
    double total = 0;
    for (int k = 0; k <= radius; k++) {
        weights[k] = static_cast<int>(std::lround(16384 * std::exp(-k * k / (2 * sigma * sigma))));
        total += k == 0 ? weights[k] : 2 * weights[k];
    }
    const double norm = 16384 / total;
    int sum = 0;
    for (int k = radius; k >= 0; k--) {
        weights[k] = static_cast<int>(std::lround(weights[k] * norm));
        sum += k == 0 ? weights[k] : 2 * weights[k];
    }
    weights[0] += 16384 - sum;
    // box masks have long flat runs. convolve only the changes in coverage,
    // then integrate the blurred differences before rounding each pass.
    auto pass = [&]<bool rows, int lanes>(int begin, int end) {
        const int length = rows ? width : height;
        const size_t step = rows ? 1 : width, stride = rows ? width : 1;
        using Pixels = uint8_t __attribute__((vector_size(lanes)));
        using Sums = int32_t __attribute__((vector_size(lanes * 4)));
        std::vector<Sums> padded(length + 2 * radius + 1);
        Sums* changes = padded.data() + radius;
        for (int i = begin; i < end; i += lanes) {
            uint8_t* base = texels + i * stride;
            std::fill(padded.begin(), padded.end(), Sums{});
            Pixels previous{};
            for (int p = 0; p <= length; p++) {
                Pixels value{};
                if (p < length) {
                    for (int j = 0; j < lanes; ++j) value[j] = base[p * step + j * stride];
                }
                if (!std::memcmp(&value, &previous, lanes)) continue;
                const auto delta = __builtin_convertvector(value, Sums) -
                                   __builtin_convertvector(previous, Sums);
                previous = value;
                changes[p] += delta * weights[0];
                for (int k = 1; k <= radius; k++) {
                    const auto tap = delta * weights[k];
                    changes[p - k] += tap;
                    changes[p + k] += tap;
                }
            }
            Sums acc{};
            acc += 8192;
            for (int p = -radius; p < 0; p++) acc += changes[p];
            for (int p = 0; p < length; p++) {
                acc += changes[p];
                const auto bytes = __builtin_convertvector(acc >> 14, Pixels);
                for (int j = 0; j < lanes; ++j) base[p * step + j * stride] = bytes[j];
            }
        }
    };
    auto blur = [&]<bool rows>(int count) {
        const int full = count & ~3;
        pass.operator()<rows, 4>(0, full);
        if (full < count) pass.operator()<rows, 1>(full, count);
    };
    blur.operator()<true>(height);
    blur.operator()<false>(width);
}

using peach_layer_curve::ArcPiece;
using peach_layer_curve::ArcPoint;
using peach_layer_curve::arcPieces;

// how far a corner's arc sits in from the box side at distance v from the
// corner's edge, by the quadratic pieces
double arcInset(const std::vector<ArcPiece>& pieces, double radius, double v) {
    if (v <= 0) return radius;
    if (v >= radius) return 0;
    for (const ArcPiece& piece : pieces) {
        if (v <= piece.hi) return piece.xAt(v);
    }
    return 0;
}

// a rounded box's outline with each corner arc as the chords quartz core
// fills: one vertex at every whole texel row the corner spans, plus its ends
SkPath shadowOutline(double x, double y, double w, double h, const Radii& radii) {
    constexpr double kKappa = 0.5522847498307936;
    SkPathBuilder outline;
    // right, down: which sides the corner sits on; rows run along its vertical edge
    auto corner = [&](double radius, bool right, bool down) {
        const double edgeX = right ? x + w : x;
        const double edgeY = down ? y + h : y;
        auto vertex = [&](double v, double inset) {
            outline.lineTo(static_cast<float>(right ? edgeX - inset : edgeX + inset),
                           static_cast<float>(down ? edgeY - v : edgeY + v));
        };
        if (radius <= 0) {
            vertex(0, 0);
            return;
        }
        std::vector<ArcPiece> pieces;
        arcPieces({ArcPoint{radius, 0}, ArcPoint{radius * (1 - kKappa), 0},
                   ArcPoint{0, radius * (1 - kKappa)}, ArcPoint{0, radius}},
                  8, pieces);
        std::vector<double> rows = {0};
        for (double row = down ? std::floor(edgeY) : std::floor(edgeY) + 1;; row += down ? -1 : 1) {
            const double v = down ? edgeY - row : row - edgeY;
            if (v >= radius) break;
            if (v > 0) rows.push_back(v);
        }
        rows.push_back(radius);
        // the path runs clockwise: top-right and bottom-left climb away from
        // their edge, the other two walk back toward it
        const bool ascending = right != down;
        if (ascending) {
            for (const double v : rows) vertex(v, arcInset(pieces, radius, v));
        } else {
            for (size_t i = rows.size(); i-- > 0;) vertex(rows[i], arcInset(pieces, radius, rows[i]));
        }
    };
    outline.moveTo(static_cast<float>(x + radii.tl), static_cast<float>(y));
    corner(radii.tr, true, false);
    corner(radii.br, true, true);
    corner(radii.bl, false, true);
    corner(radii.tl, false, false);
    return outline.close().detach();
}

SkPath roundedRing(double x, double y, double w, double h, const Radii& radii, double squircle,
                   double width, double inset);

ShadowCoverage shadowMask(const ShadowMaskKey& key, double pad) {
    for (size_t i = 0; i < gShadowMasks.size(); i++) {
        if (gShadowMasks[i].key == key) {
            std::rotate(gShadowMasks.begin(), gShadowMasks.begin() + i,
                        gShadowMasks.begin() + i + 1);
            return gShadowMasks[0].coverage;
        }
    }
    peach_measure::Scope measure(peach_measure::kMask);
    measure.key("shadow", &key, sizeof(key));
    const int width = static_cast<int>(std::ceil(key.w + 2 * pad));
    const int height = static_cast<int>(std::ceil(key.h + 2 * pad));
    const Radii radii = clampRadii(key.w, key.h, {key.tl, key.tr, key.br, key.bl});
    const auto info = SkImageInfo::MakeA8(width, height);
    std::vector<uint8_t> texels(static_cast<size_t>(width) * height);
    ShadowCoverage coverage;
    if (key.pointScale) {
        // a layer's silhouette is scan-converted on its point grid, even
        // when the blur runs at a lower resolution.
        const auto path = squirclePath(pad, pad, key.w, key.h, radii, key.squircle);
        auto point = path.points().begin();
        std::vector<double> commands;
        commands.reserve(path.verbs().size() + 2 * path.points().size());
        for (auto verb : path.verbs()) {
            commands.push_back(static_cast<int>(verb));
            for (int count = SkPathPriv::PtsInVerb(verb); count > 0; --count, ++point) {
                commands.push_back(point->x() * key.pointScale);
                commands.push_back(point->y() * key.pointScale);
            }
        }
        const auto points = SkImageInfo::MakeA8(width * key.pointScale, height * key.pointScale);
        auto mask = SkData::MakeUninitialized(points.computeMinByteSize());
        auto* data = static_cast<uint8_t*>(mask->writable_data());
        if (!peach::rasterizePathClip(commands.data(), commands.size(), points.width(), points.height(),
                                      0.5, 0, data, true)) return {};
        if (key.pointScale == 1 && key.sigma > 0) std::copy_n(data, texels.size(), texels.data());
        coverage.caster = SkImages::RasterFromData(points, std::move(mask), points.width());
        if (!coverage.caster) return {};
    }
    if (key.pointScale != 1) {
        auto surface = SkSurfaces::WrapPixels(info, texels.data(), width);
        if (!surface) return {};
        SkPaint paint;
        paint.setAntiAlias(true);
        if (key.strokeWidth > 0 && key.strokeInset < 0) {
            paint.setStyle(SkPaint::kStroke_Style);
            paint.setStrokeWidth(static_cast<float>(key.strokeWidth));
            if (key.squircle < 0 && key.ytl >= 0) {
                const SkVector corners[4] = {
                    {static_cast<float>(key.tl), static_cast<float>(key.ytl)},
                    {static_cast<float>(key.tr), static_cast<float>(key.ytr)},
                    {static_cast<float>(key.br), static_cast<float>(key.ybr)},
                    {static_cast<float>(key.bl), static_cast<float>(key.ybl)},
                };
                SkRRect rr;
                rr.setRectRadii(xywh(pad, pad, key.w, key.h), corners);
                surface->getCanvas()->drawRRect(rr, paint);
            } else {
                drawBox(surface->getCanvas(), paint, pad, pad, key.w, key.h, radii, key.squircle);
            }
        } else if (key.strokeWidth > 0) {
            const double inset = key.strokeInset > 0 ? key.strokeInset : key.strokeWidth;
            surface->getCanvas()->drawPath(
                    roundedRing(pad, pad, key.w, key.h, radii, key.squircle, key.strokeWidth,
                                inset),
                    paint);
        } else if (key.squircle < 0 && key.ytl >= 0) {
            const SkVector corners[4] = {
                {static_cast<float>(key.tl), static_cast<float>(key.ytl)},
                {static_cast<float>(key.tr), static_cast<float>(key.ytr)},
                {static_cast<float>(key.br), static_cast<float>(key.ybr)},
                {static_cast<float>(key.bl), static_cast<float>(key.ybl)},
            };
            SkRRect rr;
            rr.setRectRadii(xywh(pad, pad, key.w, key.h), corners);
            surface->getCanvas()->drawRRect(rr, paint);
        } else if (key.squircle < 0 && !isRectCorners(radii)) {
            surface->getCanvas()->drawPath(shadowOutline(pad, pad, key.w, key.h, radii), paint);
        } else {
            drawBox(surface->getCanvas(), paint, pad, pad, key.w, key.h, radii, key.squircle);
        }
    }
    if (key.sigma > 0) gaussianBlurMask(texels.data(), width, height, key.sigma);
    if (key.inverted) {
        for (uint8_t& t : texels) t = static_cast<uint8_t>(255 - t);
    }
    if (key.premulRgba != 0) {
        const uint32_t cr = (key.premulRgba >> 16) & 0xffu;
        const uint32_t cg = (key.premulRgba >> 8) & 0xffu;
        const uint32_t cb = key.premulRgba & 0xffu;
        std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
        for (size_t i = 0; i < texels.size(); ++i) {
            const uint32_t a = texels[i];
            rgba[i * 4 + 0] = static_cast<uint8_t>((cr * a + 127) / 255);
            rgba[i * 4 + 1] = static_cast<uint8_t>((cg * a + 127) / 255);
            rgba[i * 4 + 2] = static_cast<uint8_t>((cb * a + 127) / 255);
            rgba[i * 4 + 3] = static_cast<uint8_t>(a);
        }
        const auto rgbaInfo = SkImageInfo::Make(width, height, kRGBA_8888_SkColorType,
                                                kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
        coverage.image = SkImages::RasterFromPixmapCopy(
                SkPixmap(rgbaInfo, rgba.data(), static_cast<size_t>(width) * 4));
    } else {
        coverage.image = key.sigma == 0 && coverage.caster ? coverage.caster
            : SkImages::RasterFromPixmapCopy(SkPixmap(info, texels.data(), width));
    }
    if (!coverage.image) return {};
    gShadowMasks.insert(gShadowMasks.begin(), {key, coverage});
    gShadowMaskBytes += coverage.bytes();
    while (gShadowMaskBytes > kShadowMaskBudget && gShadowMasks.size() > 1) {
        gShadowMaskBytes -= gShadowMasks.back().coverage.bytes();
        gShadowMasks.pop_back();
    }
    return coverage;
}

// a uniform solid rounded border: the box's outline less the outline of the
// box inset by `inset`, whose corners shrink by the exact `width` and are not
// clamped again (RCTGetCornerInsets)
SkPath roundedRing(double x, double y, double w, double h, const Radii& radii, double squircle,
                   double width, double inset) {
    const Radii inner = {std::max(0.0, radii.tl - width), std::max(0.0, radii.tr - width),
                         std::max(0.0, radii.br - width), std::max(0.0, radii.bl - width)};
    const bool hasInner = w > 2 * inset && h > 2 * inset;
    SkPathBuilder ring;
    if (squircle >= 0) {
        ring.addPath(squirclePath(x, y, w, h, radii, squircle));
        if (hasInner) {
            ring.addPath(squirclePath(x + inset, y + inset, w - 2 * inset, h - 2 * inset, inner,
                                      squircle));
        }
    } else {
        ring.addRRect(rrect(x, y, w, h, radii), SkPathDirection::kCW);
        if (hasInner) {
            // RCTPathCreateWithRoundedRect's clamp against the neighbours
            ring.addRRect(ellipticalRRect(x + inset, y + inset, w - 2 * inset, h - 2 * inset,
                                          {{inner.tl, inner.tl}, {inner.tr, inner.tr},
                                           {inner.br, inner.br}, {inner.bl, inner.bl}}),
                          SkPathDirection::kCW);
        }
    }
    ring.setFillType(SkPathFillType::kEvenOdd);
    return ring.detach();
}

// RCTGetSolidBorderImage rasterizes the border once, at the screen scale, as
// the border layer's contents, and core animation draws those contents under
// the layer's transform: an animated transform resamples the same bitmap and
// never redraws the border. the coverage depends only on the geometry, and the
// paint colors it, so borders of any color share one mask and one upload.
struct BorderImageKey {
    double w, h, tl, tr, br, bl, width, inset, scale;
    bool operator==(const BorderImageKey& o) const {
        return w == o.w && h == o.h && tl == o.tl && tr == o.tr && br == o.br && bl == o.bl &&
               width == o.width && inset == o.inset && scale == o.scale;
    }
};

struct BorderImage {
    BorderImageKey key;
    sk_sp<SkImage> image;
};

// images by recency, most recent first, within a byte budget
constexpr size_t kDefaultBorderImageBudget = 32 << 20;
size_t gBorderImageBudget = kDefaultBorderImageBudget;
std::vector<BorderImage> gBorderImages;
size_t gBorderImageBytes = 0;

extern "C" void peach_box_set_border_image_budget(size_t bytes) {
    gBorderImageBudget = bytes ? bytes : kDefaultBorderImageBudget;
    while (gBorderImageBytes > gBorderImageBudget && gBorderImages.size() > 1) {
        const SkImage* last = gBorderImages.back().image.get();
        gBorderImageBytes -= static_cast<size_t>(last->width()) * last->height();
        gBorderImages.pop_back();
    }
}

sk_sp<SkImage> borderImage(const BorderImageKey& key) {
    for (size_t i = 0; i < gBorderImages.size(); i++) {
        if (gBorderImages[i].key == key) {
            std::rotate(gBorderImages.begin(), gBorderImages.begin() + i,
                        gBorderImages.begin() + i + 1);
            return gBorderImages[0].image;
        }
    }
    peach_measure::Scope measure(peach_measure::kMask);
    measure.key("border", &key, sizeof(key));
    const int width = static_cast<int>(std::ceil(key.w * key.scale));
    const int height = static_cast<int>(std::ceil(key.h * key.scale));
    if (width <= 0 || height <= 0) return nullptr;
    sk_sp<SkSurface> surface = SkSurfaces::Raster(SkImageInfo::MakeA8(width, height));
    if (!surface) return nullptr;
    SkCanvas* canvas = surface->getCanvas();
    canvas->scale(static_cast<float>(key.scale), static_cast<float>(key.scale));
    SkPaint paint;
    paint.setAntiAlias(true);
    canvas->drawPath(roundedRing(0, 0, key.w, key.h, {key.tl, key.tr, key.br, key.bl}, -1,
                                 key.width, key.inset),
                     paint);
    sk_sp<SkImage> image = surface->makeImageSnapshot();
    gBorderImages.insert(gBorderImages.begin(), {key, image});
    gBorderImageBytes += static_cast<size_t>(width) * height;
    while (gBorderImageBytes > gBorderImageBudget && gBorderImages.size() > 1) {
        const SkImage* last = gBorderImages.back().image.get();
        gBorderImageBytes -= static_cast<size_t>(last->width()) * last->height();
        gBorderImages.pop_back();
    }
    return image;
}

// the border layer of RCTViewComponentView: RCTGetSolidBorderImage's image,
// shrunk to its corners and one stretchable point when the corners leave the
// edges room (its cap insets become the layer's contentsCenter), filling the
// box. the corner parts keep their size and the middle point stretches; parts
// longer than the box share it in proportion, as core animation shrinks them.
void drawBorderImage(SkCanvas* canvas, const SkPaint& paint, double scale, double x, double y,
                     double w, double h, const Radii& radii, double width, double inset) {
    const Radii inner = {std::max(0.0, radii.tl - width), std::max(0.0, radii.tr - width),
                         std::max(0.0, radii.br - width), std::max(0.0, radii.bl - width)};
    const bool stretchable = 2 * inset + inner.tl + inner.br <= w &&
                             2 * inset + inner.bl + inner.tr <= w &&
                             2 * inset + inner.tl + inner.br <= h &&
                             2 * inset + inner.tr + inner.bl <= h;
    const double top = inset + std::max(inner.tl, inner.tr);
    const double left = inset + std::max(inner.tl, inner.bl);
    const double bottom = inset + std::max(inner.bl, inner.br);
    const double right = inset + std::max(inner.br, inner.tr);
    const double imageW = stretchable ? std::ceil(left) + 1 + std::ceil(right) : w;
    const double imageH = stretchable ? std::ceil(top) + 1 + std::ceil(bottom) : h;
    const sk_sp<SkImage> image =
            borderImage({imageW, imageH, radii.tl, radii.tr, radii.br, radii.bl, width, inset,
                         scale});
    if (!image) return;
    // an axis's source edges in points, and each part's drawn length
    auto parts = [stretchable](double cap, double image, double box, double src[4],
                               double dst[3]) {
        if (!stretchable) {
            src[0] = 0;
            src[1] = image;
            dst[0] = box;
            return 1;
        }
        src[0] = 0;
        src[1] = cap;
        src[2] = cap + 1;
        src[3] = image;
        const double fixed = image - 1;
        const double shrink = fixed > box ? box / fixed : 1;
        dst[0] = cap * shrink;
        dst[1] = std::max(0.0, box - fixed);
        dst[2] = (image - cap - 1) * shrink;
        return 3;
    };
    double srcX[4], srcY[4], dstW[3], dstH[3];
    const int nx = parts(left, imageW, w, srcX, dstW);
    const int ny = parts(top, imageH, h, srcY, dstH);
    // the fast constraint samples each part's neighbours, so the parts meet
    // as the one image core animation stretches
    double partTop = y;
    for (int j = 0; j < ny; j++) {
        double partLeft = x;
        for (int i = 0; i < nx; i++) {
            if (dstW[i] > 0 && dstH[j] > 0) {
                canvas->drawImageRect(
                        image,
                        ltrb(srcX[i] * scale, srcY[j] * scale, srcX[i + 1] * scale,
                             srcY[j + 1] * scale),
                        xywh(partLeft, partTop, dstW[i], dstH[j]),
                        SkSamplingOptions(SkFilterMode::kLinear), &paint,
                        SkCanvas::kFast_SrcRectConstraint);
            }
            partLeft += dstW[i];
        }
        partTop += dstH[j];
    }
}

}  // namespace

bool peach_box::strokeContains(double x, double y, double w, double h, const double* radii,
                               double squircle, double width, double outset, bool ellipse) {
    if (width <= 0 || x < -outset || y < -outset || x > w + outset || y > h + outset) return false;
    const auto outer = clampRadii(w, h, {radii[0], radii[1], radii[2], radii[3]});
    w += 2 * outset;
    h += 2 * outset;
    x += outset;
    y += outset;
    if (ellipse) {
        const auto inside = [&](double inset) {
            const auto rx = w / 2 - inset, ry = h / 2 - inset;
            return rx > 0 && ry > 0 && std::hypot((x - w / 2) / rx, (y - h / 2) / ry) <= 1;
        };
        return inside(0) && !inside(width);
    }
    const auto grow = [outset](double r) { return r > 0 ? r + outset : 0; };
    const Radii corners{grow(outer.tl), grow(outer.tr), grow(outer.br), grow(outer.bl)};
    return roundedRing(0, 0, w, h, corners, squircle, width, width).contains(x, y);
}

void peach_paint::drawCssRoundedOutline(SkCanvas* canvas, const CssRoundedBox& box,
                                        const float* color, double width, double offset, int style) {
    if (style == kDouble && width >= 3) {
        const double stripe = peach_box::doubleStripeWidth(width);
        drawCssRoundedOutline(canvas, box, color, stripe, offset, kSolid);
        drawCssRoundedOutline(canvas, box, color, stripe, offset + width - stripe, kSolid);
        return;
    }
    const double growth = offset + width / 2;
    if (box.rect.width() + growth * 2 <= 0 || box.rect.height() + growth * 2 <= 0) return;
    SkPaint paint;
    setColor(paint, color[0], color[1], color[2], color[3]);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(static_cast<float>(width));
    paint.setAntiAlias(true);
    applyStrokePattern(paint, width, style);
    box.spread(growth, 0, 0).draw(canvas, paint);
}

void peach_paint::drawCssRoundedBorder(SkCanvas* canvas, const CssRoundedBox& box, double dpr,
                                      const double* widths, const float* colors, int style, bool uniform) {
    const Side sides[4] = {{colors[0], colors[1], colors[2], colors[3]},
                           {colors[4], colors[5], colors[6], colors[7]},
                           {colors[8], colors[9], colors[10], colors[11]},
                           {colors[12], colors[13], colors[14], colors[15]}};
    SkPaint paint;
    paint.setAntiAlias(true);
    const auto stripe = [&](const CssRoundedBox& outer, const double* edges) {
        if (outer.rect.isEmpty()) return;
        if (outer.curves) {
            const auto inner = outer.inset(edges);
            SkPathBuilder ring(SkPathFillType::kEvenOdd);
            ring.addPath(outer.path()).addPath(inner.path());
            const auto geometry = ring.detach();
            if (uniform) {
                setColor(paint, sides[0].r, sides[0].g, sides[0].b, sides[0].a);
                canvas->drawPath(geometry, paint);
                return;
            }
            const auto vertices = [](const SkRect& rect) {
                return std::array<SkPoint, 4>{{
                    {rect.left(), rect.top()}, {rect.right(), rect.top()},
                    {rect.right(), rect.bottom()}, {rect.left(), rect.bottom()},
                }};
            };
            const auto outside = vertices(outer.rect), inside = vertices(inner.rect);
            for (size_t side = 0; side < std::size(sides); ++side) {
                if (!(edges[side] > 0) || sides[side].a == 0) continue;
                const size_t next = (side + 1) % 4;
                SkPathBuilder sector;
                sector.moveTo(outside[side]).lineTo(outside[next]).lineTo(inside[next]).lineTo(inside[side]).close();
                SkAutoCanvasRestore restore(canvas, true);
                canvas->clipPath(sector.detach(), SkClipOp::kIntersect, true);
                setColor(paint, sides[side].r, sides[side].g, sides[side].b, sides[side].a);
                canvas->drawPath(geometry, paint);
            }
            return;
        }
        if (uniform) {
            setColor(paint, sides[0].r, sides[0].g, sides[0].b, sides[0].a);
            const auto inner = outer.inset(edges);
            if (inner.fits()) {
                canvas->drawDRRect(outer.rrect(), inner.rrect(), paint);
            } else {
                SkPathBuilder ring(SkPathFillType::kEvenOdd);
                ring.addRRect(outer.rrect()).addPath(inner.innerPath());
                canvas->drawPath(ring.detach(), paint);
            }
            return;
        }
        const auto& r = outer.corners;
        drawRoundedPerSideBorderFill(canvas, outer.rect.x(), outer.rect.y(),
            outer.rect.width(), outer.rect.height(), dpr, edges[0], edges[1], edges[2], edges[3],
            sides, {{r[0].width, r[0].height}, {r[1].width, r[1].height},
                    {r[2].width, r[2].height}, {r[3].width, r[3].height}});
    };
    if (style == kDouble) {
        double outer[4], inner[4], inset[4];
        for (int i = 0; i < 4; ++i) {
            outer[i] = peach_box::doubleStripeWidth(widths[i]);
            inner[i] = widths[i] < 3 ? 0 : outer[i];
            inset[i] = widths[i] - inner[i];
        }
        stripe(box, outer);
        stripe(box.inset(inset), inner);
    } else if (uniform && (style == kDashed || style == kDotted) && widths[0] > 0 &&
               std::all_of(widths + 1, widths + 4, [&](double width) { return width == widths[0]; })) {
        const double half = widths[0] / 2;
        const double inset[] = {half, half, half, half};
        setColor(paint, sides[0].r, sides[0].g, sides[0].b, sides[0].a);
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(widths[0]);
        applyStrokePattern(paint, widths[0], style);
        box.inset(inset).draw(canvas, paint);
    } else {
        stripe(box, widths);
    }
}

extern "C" {

// the box geometry filled or stroked with the caller's paint
EMSCRIPTEN_KEEPALIVE int peach_box_draw(SkCanvas* canvas, const SkPaint* paint, double x,
                                        double y, double w, double h, double tl, double tr,
                                        double br, double bl, double squircle) {
    return drawBox(canvas, *paint, x, y, w, h, {tl, tr, br, bl}, squircle);
}

// the box geometry as a clip; a square box clips as a hard-edged rect
EMSCRIPTEN_KEEPALIVE void peach_box_clip(SkCanvas* canvas, double x, double y, double w,
                                         double h, double tl, double tr, double br, double bl,
                                         double squircle) {
    clipBox(canvas, x, y, w, h, {tl, tr, br, bl}, squircle, SkClipOp::kIntersect, false);
}

// an outer shadow: the shadow box (sx, sy, sw, sh with its own radii) filled
// with the color through `blur` (null for a sharp shadow). `hole` first clips
// the caster's footprint (x, y, w, h with the footprint radii) out, as react
// native ios keeps a view's shadow outside its own bounds. `alwaysRRect`
// draws a square-cornered shadow box as an rrect.
// android projects a window-lit ambient and spot shadow from the outline.
// rootScale is the surface scale, or one while recording a replayed picture;
// transforms on the caster affect its outline without moving the light.
EMSCRIPTEN_KEEPALIVE void peach_box_elevation_shadow(
        SkCanvas* canvas, float r, float g, float b, float a, double rootScale,
        double elevation, double lightX, double lightZ, double lightRadius,
        double x, double y, double w, double h, double tl, double tr,
        double br, double bl, double squircle) {
    if (w <= 0 || h <= 0) return;
    SkPathBuilder builder;
    const Radii radii = clampRadii(w, h, {tl, tr, br, bl});
    if (squircle < 0) builder.addRRect(rrect(x, y, w, h, radii));
    else builder.addPath(squirclePath(x, y, w, h, radii, squircle));
    const SkPath path = builder.detach();
    const SkColor ambient = SkColor4f{r, g, b, a * (9.0f / 255)}.toSkColor();
    const SkColor spot = SkColor4f{r, g, b, a * (48.0f / 255)}.toSkColor();
    SkShadowUtils::DrawShadow(
            canvas, path, {0, 0, static_cast<float>(elevation * rootScale)},
            {static_cast<float>(lightX * rootScale), 0,
             static_cast<float>(lightZ * rootScale)},
            static_cast<float>(lightRadius * rootScale), ambient, spot, 0);
}

EMSCRIPTEN_KEEPALIVE int peach_box_shadow(SkCanvas* canvas, float r, float g, float b, float a,
                                          SkMaskFilter* blur, int antiAlias, double squircle,
                                          int hole, double x, double y, double w, double h,
                                          double tl, double tr, double br, double bl,
                                          int alwaysRRect, double sx, double sy, double sw,
                                          double sh, double stl, double str, double sbr,
                                          double sbl) {
    SkPaint paint;
    setColor(paint, r, g, b, a);
    paint.setStyle(SkPaint::kFill_Style);
    paint.setMaskFilter(sk_ref_sp(blur));
    paint.setAntiAlias(antiAlias != 0);
    if (hole) {
        canvas->save();
        clipBox(canvas, x, y, w, h, {tl, tr, br, bl}, squircle, SkClipOp::kDifference, true);
    }
    const Radii shadowRadii = {stl, str, sbr, sbl};
    int pathDraws = 0;
    if (squircle < 0 && alwaysRRect) {
        canvas->drawRRect(rrect(sx, sy, sw, sh, shadowRadii), paint);
    } else {
        pathDraws = drawBox(canvas, paint, sx, sy, sw, sh, shadowRadii, squircle);
    }
    if (hole) canvas->restore();
    return pathDraws;
}

// the rim's compact a8 layer has only scale and translation. fuse its four taps
// in skia's accumulation order, with one src-over rounding per layer.
static void compositeShadowPatch(const SkPixmap& dst, const SkPixmap& mask, float alpha,
                                 const SkMatrix& matrix, const SkRect& from, const SkRect& to) {
    SkIRect bounds = matrix.mapRect(to).round();
    if (!bounds.intersect(dst.bounds())) return;
    SkMatrix inverse;
    if (!SkMatrix::Concat(matrix, SkMatrix::RectToRectOrIdentity(from, to)).invert(&inverse))
        return;
    struct Sample {
        int lo, hi;
        float frac;
    };
    const auto tap = [](int p, float scale, float translate, int size) {
        const float t = (p + 0.5f) * scale + translate + 0.5f;
        const int i = static_cast<int>(std::floor(t));
        return Sample{std::clamp(i - 1, 0, size - 1), std::clamp(i, 0, size - 1), t - i};
    };
    using Bytes = uint8_t __attribute__((vector_size(4)));
    using Wide = int32_t __attribute__((vector_size(16)));
    using Weights = float __attribute__((vector_size(16)));
    struct Taps {
        Weights left, right;
    };
    struct Columns {
        Taps row[2];
        Weights frac;
        int lo[4], hi[4];
    };
    const int width = bounds.width();
    std::vector<Columns> columns((width + 3) / 4);
    for (int i = 0; i < width; ++i) {
        const auto col = tap(bounds.left() + i, inverse.getScaleX(), inverse.getTranslateX(),
                             mask.width());
        auto& group = columns[i / 4];
        group.lo[i % 4] = col.lo;
        group.hi[i % 4] = col.hi;
        group.frac[i % 4] = col.frac;
    }
    // adjacent rows occupy opposite slots. reuse their unweighted taps as the
    // compact layer scales up without changing the order of the four products.
    constexpr float unit = 1.0f / 255;
    int loaded[] = {-1, -1};
    const auto prepare = [&](int row) {
        const int slot = row % 2;
        if (loaded[slot] == row) return slot;
        loaded[slot] = row;
        const auto* p = mask.addr8(0, row);
        const auto gather = [&](const int* x) __attribute__((always_inline)) {
            const Bytes texels = {p[x[0]], p[x[1]], p[x[2]], p[x[3]]};
            return unit * __builtin_convertvector(texels, Weights);
        };
        for (auto& col : columns) col.row[slot] = {gather(col.lo), gather(col.hi)};
        return slot;
    };
    const int full = width & ~3;
    for (int y = bounds.top(); y < bounds.bottom(); ++y) {
        const auto row = tap(y, inverse.getScaleY(), inverse.getTranslateY(), mask.height());
        const int top = prepare(row.lo), bottom = prepare(row.hi);
        const float y0 = 1 - row.frac, y1 = row.frac;
        auto* out = dst.writable_addr8(bounds.left(), y);
        uint8_t tail[4]{};
        std::memcpy(tail, out + full, width - full);
        const auto* group = columns.data();
        for (int i = 0; i < width; i += 4) {
            const auto& col = *group++;
            const auto x0 = 1.0f - col.frac, x1 = col.frac;
            const auto coverage = x0 * y0 * col.row[top].left + x1 * y0 * col.row[top].right +
                                  x0 * y1 * col.row[bottom].left + x1 * y1 * col.row[bottom].right;
            const auto src = alpha * coverage;
            auto* dst4 = i < full ? out + i : tail;
            Bytes pixels;
            std::memcpy(&pixels, dst4, sizeof(pixels));
            const auto prior = unit * __builtin_convertvector(pixels, Weights);
            const auto over = src + prior * (1.0f - src);
            // narrow after conversion so wasm can truncate all four lanes together.
            const auto rounded = __builtin_convertvector(over * 255.0f + 0.5f, Wide);
            pixels = __builtin_convertvector(rounded, Bytes);
            std::memcpy(dst4, &pixels, sizeof(pixels));
        }
        std::memcpy(out + full, tail, width - full);
    }
}

static void drawShadowMask9Patch(SkCanvas* canvas, float r, float g, float b, float a,
                                 double squircle, double sigma, double x, double y, double w,
                                 double h, const Radii& radii, double offsetX, double offsetY,
                                 int motion, const SkPixmap* composite = nullptr, double pointScale = 0,
                                 double strokeWidth = 0, bool inverted = false,
                                 SkRect* outBounds = nullptr, double strokeInset = 0,
                                 const Radii* radiiY = nullptr) {
    if (w <= 0 || h <= 0) return;
    const bool elliptical = squircle < 0 && radiiY != nullptr;
    auto clampAxis = [](double length, double a0, double b0) {
        const double sum = a0 + b0;
        const double s = sum > 0 ? std::min(length / sum, 1.0) : 0.0;
        return std::pair<double, double>{std::max(0.0, a0 * s), std::max(0.0, b0 * s)};
    };
    Radii shape{};
    Radii shapeY{-1, -1, -1, -1};
    if (elliptical) {
        const auto [xtl, xtr] = clampAxis(w, radii.tl, radii.tr);
        const auto [xbl, xbr] = clampAxis(w, radii.bl, radii.br);
        const auto [ytl, ybl] = clampAxis(h, radiiY->tl, radiiY->bl);
        const auto [ytr, ybr] = clampAxis(h, radiiY->tr, radiiY->br);
        shape = motion ? Radii{std::round(xtl), std::round(xtr), std::round(xbr), std::round(xbl)}
                       : Radii{xtl, xtr, xbr, xbl};
        shapeY = motion ? Radii{std::round(ytl), std::round(ytr), std::round(ybr), std::round(ybl)}
                        : Radii{ytl, ytr, ybr, ybl};
        if (motion) {
            const auto [cxtl, cxtr] = clampAxis(w, shape.tl, shape.tr);
            const auto [cxbl, cxbr] = clampAxis(w, shape.bl, shape.br);
            const auto [cytl, cybl] = clampAxis(h, shapeY.tl, shapeY.bl);
            const auto [cytr, cybr] = clampAxis(h, shapeY.tr, shapeY.br);
            shape = {cxtl, cxtr, cxbr, cxbl};
            shapeY = {cytl, cytr, cybr, cybl};
        }
    } else {
        const Radii clamped = clampRadii(w, h, radii);
        shape = motion ? clampRadii(w, h, {std::round(clamped.tl), std::round(clamped.tr),
                                           std::round(clamped.br), std::round(clamped.bl)})
                       : clamped;
    }
    const double strokeOutset = strokeWidth > 0 && strokeInset < 0 ? strokeWidth * 0.5 : 0;
    const double pad = sigma > 0 ? std::ceil(3 * sigma + strokeOutset) + 1
                                 : std::ceil(strokeOutset) + 1;
    // how far a corner's curve reaches along its edges, and how far past it a
    // texel still sees the curve through the blur and its antialiased texel
    const double zone = squircle >= 0 ? kZone : 1;
    const double reach = (pointScale ? std::max({pad, std::abs(offsetX), std::abs(offsetY)}) : pad) + 1;
    // along an axis of length `len` whose ends' corners reach `lo` and `hi`:
    // the texels cut - 1 to cut + 1 sit in the band, and the mask drops
    // `stretch` texels, which the draw gives back by stretching texel `cut`
    // `fraction` is the part of the axis a motion draw stretches its band, or
    // a bandless axis's whole mask, over in place of the mask
    struct Band {
        int cut, stretch;
        double fraction;
    };
    const double strokeEdge = strokeInset < 0 ? strokeOutset : std::max(strokeWidth, strokeInset);
    auto band = [&](double len, double lo, double hi) {
        const double loEdge = std::max(lo * zone, strokeEdge);
        const double hiEdge = std::max(hi * zone, strokeEdge);
        const int cut = static_cast<int>(std::ceil(pad + loEdge + reach)) + 1;
        const int stretch = static_cast<int>(std::floor(pad + len - hiEdge - reach)) - cut - 1;
        if (stretch <= 0) return Band{cut, 0, motion ? len - std::floor(len) : 0};
        const double core = len - stretch;
        return Band{cut, stretch, motion ? core - std::floor(core) : 0};
    };
    const Radii& yRadii = elliptical ? shapeY : shape;
    const Band bx = band(w, std::max(shape.tl, shape.bl), std::max(shape.tr, shape.br));
    const Band by = band(h, std::max(yRadii.tl, yRadii.tr), std::max(yRadii.bl, yRadii.br));
    const bool useRgba = !composite && strokeWidth > 0 && strokeInset >= 0 && a >= 1.0f;
    const uint32_t premulRgba = useRgba
            ? (0x80000000u |
               (static_cast<uint32_t>(std::lround(std::clamp(r, 0.0f, 1.0f) * 255.0f)) << 16) |
               (static_cast<uint32_t>(std::lround(std::clamp(g, 0.0f, 1.0f) * 255.0f)) << 8) |
               static_cast<uint32_t>(std::lround(std::clamp(b, 0.0f, 1.0f) * 255.0f)))
            : 0u;
    const auto [mask, caster] =
            shadowMask({w - bx.stretch - bx.fraction, h - by.stretch - by.fraction, shape.tl,
                        shape.tr, shape.br, shape.bl, sigma, squircle, pointScale, strokeWidth,
                        strokeInset, shapeY.tl, shapeY.tr, shapeY.br, shapeY.bl, inverted,
                        premulRgba},
                       pad);
    if (!mask) return;
    // an axis's source spans, and each span's drawn length
    auto spans = [](const Band& band, int size, int src[4], double dst[3]) {
        if (band.stretch == 0) {
            src[0] = 0;
            src[1] = size;
            dst[0] = size + band.fraction;
            return 1;
        }
        src[0] = 0;
        src[1] = band.cut;
        src[2] = band.cut + 1;
        src[3] = size;
        dst[0] = band.cut;
        dst[1] = 1 + band.stretch + band.fraction;
        dst[2] = size - band.cut - 1;
        return 3;
    };
    int srcX[4], srcY[4];
    double dstW[3], dstH[3];
    const double casterScale = pointScale ? pointScale : 1;
    const double maskScale = (caster && mask == caster) ? casterScale : 1;
    const int nx = spans(bx, mask->width() / maskScale, srcX, dstW);
    const int ny = spans(by, mask->height() / maskScale, srcY, dstH);
    SkPaint paint;
    if (!useRgba) setColor(paint, r, g, b, a);
    // the fast constraint samples each span's neighbours in the small mask,
    // which hold the band's own values, so the pieces meet exactly as one
    // full mask would draw
    SkPixmap texels;
    if (composite && !mask->peekPixels(&texels)) return;
    double top = y + offsetY - pad;
    const double startLeft = x + offsetX - pad;
    const double startTop = top;
    double totalW = 0;
    for (int i = 0; i < nx; i++) totalW += dstW[i];
    double totalH = 0;
    for (int j = 0; j < ny; j++) totalH += dstH[j];
    if (outBounds) *outBounds = xywh(startLeft, startTop, totalW, totalH);
    for (int j = 0; j < ny; j++) {
        double left = startLeft;
        for (int i = 0; i < nx; i++) {
            const auto src = SkRect::MakeLTRB(srcX[i] * maskScale, srcY[j] * maskScale,
                                              srcX[i + 1] * maskScale, srcY[j + 1] * maskScale);
            const auto dst = xywh(left, top, dstW[i], dstH[j]);
            if (composite) {
                compositeShadowPatch(*composite, texels, paint.getAlphaf(),
                                     canvas->getTotalMatrix(), src, dst);
            } else {
                const SkSamplingOptions linear(SkFilterMode::kLinear);
                SkAutoCanvasRestore restore(canvas, caster != nullptr);
                if (caster) {
                    const auto casterSrc = SkRect::MakeLTRB(
                            srcX[i] * casterScale, srcY[j] * casterScale,
                            srcX[i + 1] * casterScale, srcY[j + 1] * casterScale);
                    const auto placement = SkMatrix::RectToRectOrIdentity(
                            casterSrc, dst.makeOffset(-offsetX, -offsetY));
                    canvas->clipShader(caster->makeShader(linear, placement), SkClipOp::kDifference);
                    // perf: keep the padded mask's non-AA rect. clipping the source to the image
                    // after pixel snapping creates an extra edge pipeline on first slider paint.
                    paint.setShader(mask->makeShader(linear, SkMatrix::RectToRectOrIdentity(src, dst)));
                    canvas->drawRect(dst, paint);
                } else {
                    canvas->drawImageRect(mask, src, dst, linear,
                                          &paint, SkCanvas::kFast_SrcRectConstraint);
                }
            }
            left += dstW[i];
        }
        top += dstH[j];
    }
}

// the shadow core animation casts for a layer's shadow* props from the
// shadowPath react native sets (the box itself), through shadowMask's point
// grid, anchored at the shadow box's origin. `hole` clips the caster's
// footprint out, which its opaque fill covers anyway. a `motion` draw (geometry
// changing under the caller's hold) rounds the mask's corner radii to whole
// texels and each axis's mask to a whole texel, stretching its band (or a
// bandless axis's whole mask) by the fraction, so a resize or corner morph reuses a few masks where
// every frame would rasterize its own; the frame after the hold draws it exact
EMSCRIPTEN_KEEPALIVE void peach_box_layer_shadow(SkCanvas* canvas, float r, float g, float b,
                                                 float a, double squircle, double sigma,
                                                 double x, double y, double w, double h,
                                                 double tl, double tr, double br, double bl,
                                                 double offsetX, double offsetY, int motion, double grid,
                                                 bool hole) {
    if (w <= 0 || h <= 0) return;
    const Radii radii = clampRadii(w, h, {tl, tr, br, bl});
    const double pad = std::ceil(3 * sigma) + 1;
    const bool pointMask = !motion && squircle == 1 && radii.tl > 0 && radii.tl == radii.tr &&
            radii.tl == radii.br && radii.tl == radii.bl &&
            2 * std::ceil(w + 2 * pad) * std::ceil(h + 2 * pad) <= kShadowMaskBudget * grid * grid;
    SkAutoCanvasRestore restore(canvas, hole && !pointMask);
    if (hole && !pointMask) clipBox(canvas, x, y, w, h, radii, squircle, SkClipOp::kDifference, true);
    drawShadowMask9Patch(canvas, r, g, b, a, squircle, sigma, x, y, w, h, radii, offsetX, offsetY,
                         motion, nullptr, pointMask ? 1 / grid : 0);
}

// an outer box shadow drawn from the local-space 9-patch shadowMask cache so
// identical artboards share masks across every frame and camera zoom scale
// without re-running per-frame device-space GPU blur passes. caller clips hole.
void peach_box_clip_difference(SkCanvas* canvas, double x, double y, double w, double h,
                               double tl, double tr, double br, double bl, double squircle) {
    clipBox(canvas, x, y, w, h, {tl, tr, br, bl}, squircle, SkClipOp::kDifference, true);
}

void peach_box_cached_outer_shadow(
        SkCanvas* canvas, float r, float g, float b, float a, double squircle, double sigma,
        double sx, double sy, double sw, double sh, double stl, double str, double sbr,
        double sbl, const SkPixmap* composite, int motion, double divisor) {
    if (sw <= 0 || sh <= 0) return;
    double grid = 1.0;
    if (motion && divisor > 0) {
        grid = 1.0 / std::max(1.0, divisor);
        sigma = std::round(sigma * grid * 2.0) / 2.0;
    } else {
        const double limit = sigma > 8 ? 8 : sigma > 4 ? 4 : 2;
        while (sigma > limit) {
            grid /= 2;
            sigma /= 2;
        }
    }
    if (static_cast<double>(static_cast<float>(sigma)) <= 0.6) sigma = 0;
    if (grid != 1.0) {
        canvas->save();
        canvas->scale(static_cast<float>(1 / grid), static_cast<float>(1 / grid));
    }
    drawShadowMask9Patch(canvas, r, g, b, a, squircle, sigma, sx * grid, sy * grid, sw * grid,
                         sh * grid, {stl * grid, str * grid, sbr * grid, sbl * grid},
                         0, 0, motion, composite);
    if (grid != 1.0) canvas->restore();
}

void peach_box_cached_outer_shadow_elliptical(
        SkCanvas* canvas, float r, float g, float b, float a, double sigma,
        double sx, double sy, double sw, double sh,
        double rxtl, double rxtr, double rxbr, double rxbl,
        double rytl, double rytr, double rybr, double rybl, int motion, double strokeWidth) {
    if (sw <= 0 || sh <= 0) return;
    double grid = 1.0;
    const double limit = sigma > 8 ? 8 : sigma > 4 ? 4 : 2;
    while (sigma > limit) {
        grid /= 2;
        sigma /= 2;
    }
    if (static_cast<double>(static_cast<float>(sigma)) <= 0.6) sigma = 0;
    if (grid != 1.0) {
        canvas->save();
        canvas->scale(static_cast<float>(1 / grid), static_cast<float>(1 / grid));
    }
    const Radii rx{rxtl * grid, rxtr * grid, rxbr * grid, rxbl * grid};
    const Radii ry{rytl * grid, rytr * grid, rybr * grid, rybl * grid};
    const double swGrid = strokeWidth > 0 ? strokeWidth * grid : 0;
    const double inset = strokeWidth > 0 ? -1.0 : 0.0;
    drawShadowMask9Patch(canvas, r, g, b, a, -1, sigma, sx * grid, sy * grid, sw * grid,
                         sh * grid, rx, 0, 0, motion, nullptr, 0, swGrid, false, nullptr, inset,
                         &ry);
    if (grid != 1.0) canvas->restore();
}

int peach_box_cached_inset_shadow(SkCanvas* canvas, float r, float g, float b, float a,
                                  double sigma, double squircle, double x, double y, double w,
                                  double h, double tl, double tr, double br, double bl,
                                  const double* widths, double offsetX, double offsetY,
                                  double spread, int motion) {
    if (!(sigma > 0)) return 0;
    const Radii outer = clampRadii(w, h, {tl, tr, br, bl});
    const auto paddingCorner = [](double radius, double width, double height) -> Corner {
        return {std::max(0.0, radius - width), std::max(0.0, radius - height)};
    };
    const Corners corners = {
        paddingCorner(outer.tl, widths[3], widths[0]),
        paddingCorner(outer.tr, widths[1], widths[0]),
        paddingCorner(outer.br, widths[1], widths[2]),
        paddingCorner(outer.bl, widths[3], widths[2]),
    };
    if (corners.tl.width != corners.tl.height || corners.tr.width != corners.tr.height ||
        corners.br.width != corners.br.height || corners.bl.width != corners.bl.height) {
        return 0;
    }
    x += widths[3];
    y += widths[0];
    w -= widths[3] + widths[1];
    h -= widths[0] + widths[2];
    if (!(w > 0 && h > 0)) return 1;
    canvas->save();
    if (squircle >= 0) {
        clipBox(canvas, x, y, w, h,
                {corners.tl.width, corners.tr.width, corners.br.width, corners.bl.width},
                squircle, SkClipOp::kIntersect, false);
    } else {
        canvas->clipRRect(ellipticalRRect(x, y, w, h, corners), SkClipOp::kIntersect, true);
    }
    const double innerX = x + offsetX + spread;
    const double innerY = y + offsetY + spread;
    const double innerW = std::max(0.0, w - spread * 2);
    const double innerH = std::max(0.0, h - spread * 2);
    SkPaint solid;
    setColor(solid, r, g, b, a);
    if (!(innerW > 0 && innerH > 0)) {
        canvas->drawRect(xywh(x, y, w, h), solid);
        canvas->restore();
        return 1;
    }
    const Radii innerRadii = {
        peach_box::spreadRadius(corners.tl.width, -spread),
        peach_box::spreadRadius(corners.tr.width, -spread),
        peach_box::spreadRadius(corners.br.width, -spread),
        peach_box::spreadRadius(corners.bl.width, -spread),
    };
    double grid = 1.0;
    const double limit = sigma > 8 ? 8 : 4;
    while (sigma > limit) {
        grid /= 2;
        sigma /= 2;
    }
    SkRect maskBounds = SkRect::MakeEmpty();
    if (grid != 1.0) {
        canvas->save();
        canvas->scale(static_cast<float>(1 / grid), static_cast<float>(1 / grid));
    }
    // inner hole matches peach_box_shadow_inset's ellipticalRRect (circular rrect, squircle = -1)
    drawShadowMask9Patch(canvas, r, g, b, a, -1, sigma, innerX * grid, innerY * grid,
                         innerW * grid, innerH * grid,
                         {innerRadii.tl * grid, innerRadii.tr * grid, innerRadii.br * grid,
                          innerRadii.bl * grid},
                         0, 0, motion, nullptr, 0, 0, true, &maskBounds);
    if (grid != 1.0) canvas->restore();
    const double ml = maskBounds.left() / grid;
    const double mt = maskBounds.top() / grid;
    const double mr = maskBounds.right() / grid;
    const double mb = maskBounds.bottom() / grid;
    const double yTop = std::clamp(mt, y, y + h);
    const double yBot = std::clamp(mb, yTop, y + h);
    const double xLeft = std::clamp(ml, x, x + w);
    const double xRight = std::clamp(mr, xLeft, x + w);
    if (yTop > y) canvas->drawRect(ltrb(x, y, x + w, yTop), solid);
    if (y + h > yBot) canvas->drawRect(ltrb(x, yBot, x + w, y + h), solid);
    if (yBot > yTop) {
        if (xLeft > x) canvas->drawRect(ltrb(x, yTop, xLeft, yBot), solid);
        if (x + w > xRight) canvas->drawRect(ltrb(xRight, yTop, x + w, yBot), solid);
    }
    canvas->restore();
    return 1;
}

void peach_box_cached_blurred_border(SkCanvas* canvas, float r, float g, float b, float a,
                                     double sigma, double squircle, double borderWidth,
                                     double x, double y, double w, double h,
                                     double tl, double tr, double br, double bl, int motion,
                                     int borderImage, double dpr) {
    if (!(w > 0 && h > 0 && borderWidth > 0 && sigma > 0)) return;
    const double inset = borderImage ? roundBorderInsetToPixel(borderWidth, dpr) : borderWidth;
    double grid = 1.0;
    const double limit = sigma > 8 ? 8 : 4;
    while (sigma > limit) {
        grid /= 2;
        sigma /= 2;
    }
    if (grid != 1.0) {
        canvas->save();
        canvas->scale(static_cast<float>(1 / grid), static_cast<float>(1 / grid));
    }
    drawShadowMask9Patch(canvas, r, g, b, a, squircle, sigma, x * grid, y * grid, w * grid,
                         h * grid, {tl * grid, tr * grid, br * grid, bl * grid}, 0, 0, motion,
                         nullptr, 0, borderWidth * grid, false, nullptr, inset * grid);
    if (grid != 1.0) canvas->restore();
}

// an inset box shadow: inside the footprint, the color through `blur` fills
// a ring from a rect well beyond the footprint in to the shadow's inner
// rrect (the footprint shifted by the offset, shrunk by the spread), so the
// blurred inner edge spills into the box
EMSCRIPTEN_KEEPALIVE void peach_box_shadow_inset(SkCanvas* canvas, float r, float g, float b,
                                                 float a, SkMaskFilter* blur, double squircle,
                                                 double x, double y, double w, double h,
                                                 double tl, double tr, double br, double bl,
                                                 const double* widths, double offsetX,
                                                 double offsetY, double spread, double blurRadius) {
    const Radii outer = clampRadii(w, h, {tl, tr, br, bl});
    const auto paddingCorner = [](double radius, double width, double height) -> Corner {
        return {std::max(0.0, radius - width), std::max(0.0, radius - height)};
    };
    const Corners corners = {
        paddingCorner(outer.tl, widths[3], widths[0]),
        paddingCorner(outer.tr, widths[1], widths[0]),
        paddingCorner(outer.br, widths[1], widths[2]),
        paddingCorner(outer.bl, widths[3], widths[2]),
    };
    x += widths[3];
    y += widths[0];
    w -= widths[3] + widths[1];
    h -= widths[0] + widths[2];
    if (!(w > 0 && h > 0)) return;
    SkPaint paint;
    setColor(paint, r, g, b, a);
    paint.setStyle(SkPaint::kFill_Style);
    paint.setAntiAlias(true);
    paint.setMaskFilter(sk_ref_sp(blur));
    canvas->save();
    if (squircle >= 0) {
        const auto radius = [](Corner corner) { return std::min(corner.width, corner.height); };
        clipBox(canvas, x, y, w, h, {radius(corners.tl), radius(corners.tr),
               radius(corners.br), radius(corners.bl)}, squircle, SkClipOp::kIntersect, false);
    } else {
        canvas->clipRRect(ellipticalRRect(x, y, w, h, corners), SkClipOp::kIntersect, true);
    }
    const double pad = std::max({blurRadius, std::abs(offsetX), std::abs(offsetY)}) * 3 + 50;
    const auto ring = cachedBoxPath(insetShadowPaths, {
        x, y, w, h, corners.tl.width, corners.tl.height, corners.tr.width, corners.tr.height,
        corners.br.width, corners.br.height, corners.bl.width, corners.bl.height,
        offsetX, offsetY, spread, pad,
    }, [&] {
        SkPathBuilder path(SkPathFillType::kEvenOdd);
        path.addRect(xywh(x - pad, y - pad, w + pad * 2, h + pad * 2), SkPathDirection::kCW);
        const double innerW = w - spread * 2, innerH = h - spread * 2;
        if (innerW > 0 && innerH > 0) {
            const auto spreadCorner = [spread](Corner corner) -> Corner {
                return {peach_box::spreadRadius(corner.width, -spread),
                        peach_box::spreadRadius(corner.height, -spread)};
            };
            path.addRRect(ellipticalRRect(x + offsetX + spread, y + offsetY + spread, innerW, innerH,
                {spreadCorner(corners.tl), spreadCorner(corners.tr),
                 spreadCorner(corners.br), spreadCorner(corners.bl)}), SkPathDirection::kCW);
        }
        return path.detach();
    });
    canvas->drawPath(ring, paint);
    canvas->restore();
}

// core animation evaluates continuous fills as a half-precision distance
// field with L1 coverage, rather than antialiasing the fitted outline. share
// its decoded profile with the liquid-glass material.
void drawContinuousFill(SkCanvas* canvas, SkPaint paint, double x, double y,
                        double w, double h, const Radii& radii, double pendingDeviceScale,
                        bool lower = false) {
    const SkMatrix matrix = canvas->getTotalMatrix();
    const bool split = radii.tl != radii.bl;
    const float corner = float(lower ? radii.bl : radii.tl);
    float mid = 0;
    if (split) {
        mid = layerEdge(y + h / 2);
        if (matrix.isScaleTranslate() && matrix.getScaleY() > 0 && pendingDeviceScale > 0) {
            // a pixel quad spanning the midpoint belongs to the curved end.
            const double scaleY = matrix.getScaleY() * pendingDeviceScale;
            const double origin = matrix.getTranslateY() * pendingDeviceScale;
            const double quad = ((y + h / 2) * scaleY + origin) / 2;
            const double edge = (radii.tl ? std::ceil(quad) : std::floor(quad)) * 2;
            mid = float(std::clamp((edge - origin) / scaleY, y, y + h));
            if (!corner) {
                canvas->drawRect(ltrb(x, lower ? mid : y, x + w, lower ? y + h : mid), paint);
                return;
            }
        }
    }
    SkRuntimeShaderBuilder builder(peach_uikit_glass::continuousFillEffect());
    builder.uniform("halfSize") = SkV2{float(w / 2), float(h / 2)};
    // a negative radius bounds derivative samples to a rounded row end.
    builder.uniform("radius") = split ? -corner : corner;
    // a boundary recording replays with the device scale its matrix lacks
    const float scale = std::hypot(matrix.getScaleX(), matrix.getSkewY()) * pendingDeviceScale;
    const float px = 1 / scale;
    builder.uniform("px") = px;
    // derivatives pair device pixels, even when the fill is drawn at a local origin.
    SkMatrix phase = SkMatrix::I();
    const bool aligned = matrix.isScaleTranslate() && matrix.getScaleX() > 0 &&
                         matrix.getScaleX() == matrix.getScaleY() && std::isfinite(px) && px > 0;
    const double tx = matrix.getTranslateX() * pendingDeviceScale;
    const double ty = matrix.getTranslateY() * pendingDeviceScale;
    if (!paint.getShader() && aligned) {
        phase.setTranslate(-std::remainder(tx, 2.0) * px, -std::remainder(ty, 2.0) * px);
    }
    builder.uniform("center") = SkV2{float(x + w / 2) - phase.getTranslateX(),
                                     float(y + h / 2) - phase.getTranslateY()};
    // keep partial pixels for the coverage ramp, but never shade a neighbouring
    // pixel that lies entirely outside an axis-aligned layer.
    auto bounds = xywh(x, y, w, h);
    if (paint.isSrcOver() && std::isfinite(px)) {
        if (aligned) {
            bounds = ltrb((std::floor(float(x * scale + tx)) - tx) / scale,
                          (std::floor(float(y * scale + ty)) - ty) / scale,
                          (std::ceil(float((x + w) * scale + tx)) - tx) / scale,
                          (std::ceil(float((y + h) * scale + ty)) - ty) / scale);
        } else {
            bounds.outset(px * 0.5f, px * 0.5f);
        }
    }
    // masked ends share the full box profile but own disjoint halves of its coverage.
    SkAutoCanvasRestore half(canvas, split);
    if (split) {
        canvas->clipRect(ltrb(bounds.left(), lower ? mid : bounds.top(),
                              bounds.right(), lower ? bounds.bottom() : mid));
    }
    SkPaint interiorPaint = paint;
    interiorPaint.setAntiAlias(false);
    builder.child("source") = paint.getShader() ? sk_ref_sp(paint.getShader())
        : SkShaders::Color(paint.getColor4f(), nullptr);
    if (!paint.getShader()) paint.setColor(SK_ColorWHITE);
    paint.setShader(builder.makeShader(&phase));
    paint.setAntiAlias(false);
#if !defined(SK_GRAPHITE) && !defined(PEACH_NO_CPU_GLASS_RASTER)
    // cpu raster runs continuousFillEffect per pixel in the SkRP interpreter;
    // split scale-translate boxes into disjoint solid interior rects (coverage
    // == 1) and shaded corner/edge strips so interior pixels skip the shader.
    if (matrix.isScaleTranslate() &&
        std::abs(std::abs(matrix.getScaleX()) - std::abs(matrix.getScaleY())) < 1e-4f &&
        std::isfinite(px) && px > 0) {
        const double edge = 2.0 * px;
        const double radius = std::max(radii.tl, radii.bl);
        const double rs = radius * kZone + edge;
        const double ox0 = bounds.left(), oy0 = bounds.top(), ox1 = bounds.right(), oy1 = bounds.bottom();
        const double ex0 = x + edge, ey0 = y + edge, ex1 = x + w - edge, ey1 = y + h - edge;
        const double cx0 = x + rs, cy0 = y + rs, cx1 = x + w - rs, cy1 = y + h - rs;
        const bool hasInnerX = cx1 > cx0 && ey1 > ey0;
        const bool hasInnerY = cy1 > cy0 && ex1 > ex0 && (!hasInnerX || !split);
        const double interiorArea =
            (hasInnerX && hasInnerY)
                ? (ex1 - ex0) * (cy1 - cy0) + (cx1 - cx0) * ((cy0 - ey0) + (ey1 - cy1))
            : hasInnerY ? (ex1 - ex0) * (cy1 - cy0)
            : hasInnerX ? (cx1 - cx0) * (ey1 - ey0)
                        : 0.0;
        if (interiorArea > w * h * 0.25) {
            // short sides blend toward the circular arc, inside the same band.
            // keep partial alpha and clip coverage on their original blending path.
            if ((hasInnerX && hasInnerY) ||
                (!split && !interiorPaint.getShader() && interiorPaint.getAlphaf() == 1 &&
                 interiorPaint.isSrcOver() && canvas->isClipRect())) {
                const double pad = edge + peach_box::kSquircleDeviation * radius;
                const auto arc = [&](double inset) {
                    return SkRRect::MakeRectXY(ltrb(x + inset, y + inset, x + w - inset,
                                                   y + h - inset),
                                               radius - inset, radius - inset);
                };
                const auto inner = arc(pad);
                canvas->save();
                canvas->clipRRect(inner, SkClipOp::kIntersect, false);
                canvas->drawRect(ltrb(ex0, ey0, ex1, ey1), interiorPaint);
                canvas->restore();
                SkAutoCanvasRestore restore(canvas, true);
                canvas->clipRRect(inner, SkClipOp::kDifference, false);
                if (paint.isSrcOver()) canvas->clipRRect(arc(-pad), SkClipOp::kIntersect, false);
                canvas->drawRect(ltrb(ox0, oy0, ox1, oy1), paint);
            } else if (hasInnerY) {
                canvas->drawRect(ltrb(ox0, oy0, ox1, cy0), paint);
                canvas->drawRect(ltrb(ox0, cy1, ox1, oy1), paint);
                canvas->drawRect(ltrb(ox0, cy0, ex0, cy1), paint);
                canvas->drawRect(ltrb(ex1, cy0, ox1, cy1), paint);
                canvas->drawRect(ltrb(ex0, cy0, ex1, cy1), interiorPaint);
            } else {
                canvas->drawRect(ltrb(ox0, oy0, cx0, oy1), paint);
                canvas->drawRect(ltrb(cx1, oy0, ox1, oy1), paint);
                canvas->drawRect(ltrb(cx0, oy0, cx1, ey0), paint);
                canvas->drawRect(ltrb(cx0, ey1, cx1, oy1), paint);
                canvas->drawRect(ltrb(cx0, ey0, cx1, ey1), interiorPaint);
            }
            return;
        }
    }
#endif
    canvas->drawRect(bounds, paint);
}

// a node's background fill. `blendMode` < 0 keeps SrcOver; `shader` is the
// material tint shader or null; `blender`, when set, blends in place of the
// mode. `caRounded` says core animation rounds the box
// itself (a layer's uniform cornerRadius), which ramps a curved edge's
// coverage over the L1 norm of its gradient. `pendingDeviceScale` is the dpr a
// boundary recording replays with, else 1.
EMSCRIPTEN_KEEPALIVE int peach_box_fill(SkCanvas* canvas, float r, float g, float b, float a,
                                        double x, double y, double w, double h, double tl,
                                        double tr, double br, double bl, double squircle,
                                        int antiAlias, int blendMode, SkShader* shader,
                                        SkBlender* blender, int caRounded,
                                        double pendingDeviceScale) {
    SkPaint paint;
    setColor(paint, r, g, b, a);
    paint.setStyle(SkPaint::kFill_Style);
    paint.setAntiAlias(antiAlias != 0);
    if (blendMode >= 0) paint.setBlendMode(static_cast<SkBlendMode>(blendMode));
    if (shader) paint.setShader(sk_ref_sp(shader));
    if (blender) paint.setBlender(sk_ref_sp(blender));
    paint.setRRectL1Coverage(caRounded != 0);
    const Radii radii = clampRadii(w, h, {tl, tr, br, bl});
    const bool clip = caRounded && squircle < 0 && !isRectCorners(radii) &&
                      canvas->getTotalMatrix().rectStaysRect();
    SkAutoCanvasRestore bounds(canvas, clip);
    if (clip) clipLayerBounds(canvas, x, y, w, h);
    // keep translucent continuous backgrounds at layer precision until edge coverage is applied.
    const bool translucentRect = squircle == 1 && isRectCorners(radii) && antiAlias &&
                                 a < 1 && !shader && !blender && blendMode < 0;
    if (translucentRect) paint.setAlphaf(peach_uikit_glass::toHalf(a));
    if ((squircle == peach_box::kMaskedContinuous || (squircle == 1 && radii.tl == radii.bl)) &&
        (translucentRect || radii.tl > 0 || radii.bl > 0) && radii.tl == radii.tr && radii.bl == radii.br &&
        !squircleFitsAnalyticRRect(canvas, w, h, radii, squircle, pendingDeviceScale)) {
        // cached host pictures place opaque fills locally. share that float
        // placement with fresh draws; translucent and shader fills keep their
        // authored blend and shader coordinates.
        const bool local = !shader && a == 1;
        SkAutoCanvasRestore placement(canvas, local);
        if (local) {
            canvas->translate(static_cast<float>(x), static_cast<float>(y));
            x = y = 0;
        }
        drawContinuousFill(canvas, paint, x, y, w, h, radii, pendingDeviceScale);
        if (radii.tl != radii.bl)
            drawContinuousFill(canvas, paint, x, y, w, h, radii, pendingDeviceScale, true);
        return 1;
    }
    return drawBox(canvas, paint, x, y, w, h, {tl, tr, br, bl}, squircle);
}

void peach_box_clip_background(SkCanvas* canvas, double x, double y, double w, double h,
                               const double* radii, const double* edges) {
    const auto outer = rrect(x, y, w, h, {radii[0], radii[1], radii[2], radii[3]});
    SkVector inner[4];
    for (int i = 0; i < 4; ++i) {
        const auto radius = outer.radii(static_cast<SkRRect::Corner>(i));
        inner[i] = {float(std::max(0.0, radius.x() - edges[i == 0 || i == 3 ? 3 : 1])),
                    float(std::max(0.0, radius.y() - edges[i < 2 ? 0 : 2]))};
    }
    SkRRect box;
    box.setRectRadii(xywh(x + edges[3], y + edges[0],
        std::max(0.0, w - edges[3] - edges[1]), std::max(0.0, h - edges[0] - edges[2])), inner);
    canvas->clipRRect(box, SkClipOp::kIntersect, !box.isRect());
}

// overflow clipping at the padding edge: the border box inset by the border
// widths, each corner shrunk by the wider of its two adjacent borders. ios
// clips at the border box, which is this with no widths.
EMSCRIPTEN_KEEPALIVE void peach_box_clip_padding(SkCanvas* canvas, double x, double y, double w,
                                                 double h, double tl, double tr, double br,
                                                 double bl, double squircle, double topBW,
                                                 double rightBW, double bottomBW,
                                                 double leftBW) {
    const double clipX = x + leftBW;
    const double clipY = y + topBW;
    const double clipW = std::max(0.0, w - leftBW - rightBW);
    const double clipH = std::max(0.0, h - topBW - bottomBW);
    const Radii outer = clampRadii(w, h, {tl, tr, br, bl});
    const Radii inner = {std::max(0.0, outer.tl - std::max(topBW, leftBW)),
                         std::max(0.0, outer.tr - std::max(topBW, rightBW)),
                         std::max(0.0, outer.br - std::max(bottomBW, rightBW)),
                         std::max(0.0, outer.bl - std::max(bottomBW, leftBW))};
    if (squircle >= 0) {
        clipContinuousBox(canvas, clipX, clipY, clipW, clipH, inner, squircle, SkClipOp::kIntersect);
        return;
    }
    canvas->clipRRect(rrect(clipX, clipY, clipW, clipH, inner), SkClipOp::kIntersect, true);
}

// a node's border. colors are straight rgba per side (top, right, bottom,
// left); a side with no color passes alpha 0. `uniformColor` says the four
// authored colors are the same value, which is what selects the single
// stroked box over per-side geometry. `caRounded` is peach_box_fill's.
EMSCRIPTEN_KEEPALIVE int peach_box_border(
        SkCanvas* canvas, double dpr, double x, double y, double w, double h, double tl,
        double tr, double br, double bl, double squircle, int style, int uniformColor,
        int borderImage, int caRounded, int android, double topW, double rightW, double bottomW, double leftW, float topR,
        float topG, float topB, float topA, float rightR, float rightG, float rightB,
        float rightA, float bottomR, float bottomG, float bottomB, float bottomA, float leftR,
        float leftG, float leftB, float leftA) {
    const bool hasPerSideBorder = topW > 0 || bottomW > 0 || leftW > 0 || rightW > 0;
    if (!hasPerSideBorder) return 0;
    const Radii radii = clampRadii(w, h, {tl, tr, br, bl});
    const Side sides[4] = {{topR, topG, topB, topA},
                           {rightR, rightG, rightB, rightA},
                           {bottomR, bottomG, bottomB, bottomA},
                           {leftR, leftG, leftB, leftA}};
    if (style == kDouble) {
        const double widths[] = {topW, rightW, bottomW, leftW};
        double outer[4], inner[4], inset[4];
        for (int side = 0; side < 4; ++side) {
            outer[side] = peach_box::doubleStripeWidth(widths[side]);
            inner[side] = widths[side] < 3 ? 0 : outer[side];
            inset[side] = widths[side] - inner[side];
        }
        const auto drawStripe = [&](double sx, double sy, double sw, double sh,
                                    const Radii& corners, const double* edges) {
            if (uniformColor && edges[0] == edges[1] && edges[0] == edges[2] && edges[0] == edges[3]) {
                if (edges[0] == 0) return 0;
                SkPaint paint;
                setColor(paint, topR, topG, topB, topA);
                paint.setAntiAlias(!isRectCorners(corners));
                canvas->drawPath(roundedRing(sx, sy, sw, sh, corners, -1, edges[0], edges[0]), paint);
                return 1;
            }
            return drawRoundedPerSideBorderFill(canvas, sx, sy, sw, sh, dpr,
                edges[0], edges[1], edges[2], edges[3], sides, circularCorners(clampRadii(sw, sh, corners)));
        };
        const int draws = drawStripe(x, y, w, h, radii, outer);
        const double innerW = w - inset[1] - inset[3], innerH = h - inset[0] - inset[2];
        if (innerW <= 0 || innerH <= 0) return draws;
        const Radii reduced = {
            std::max(0.0, radii.tl - std::max(inset[0], inset[3])),
            std::max(0.0, radii.tr - std::max(inset[0], inset[1])),
            std::max(0.0, radii.br - std::max(inset[2], inset[1])),
            std::max(0.0, radii.bl - std::max(inset[2], inset[3])),
        };
        return draws + drawStripe(x + inset[3], y + inset[0], innerW, innerH, reduced, inner);
    }
    if (android && squircle < 0 && isRectCorners(radii)) {
        // RN ReactAndroid/.../drawable/BorderDrawable.kt:drawRectangularBorders
        // rounds dp widths to pixels and uses integer width / 2 for each
        // antialiased stroke center. odd widths straddle the outer bound.
        // PixelUtil.toPixelFromDIP supplies the display density, not a
        // transform scale; canvas transforms still apply to the finished path.
        const double widths[4] = {jsRound(topW * dpr), jsRound(rightW * dpr),
                                   jsRound(bottomW * dpr), jsRound(leftW * dpr)};
        int colorSide = -1;
        bool fast = true;
        for (int i = 0; i < 4; ++i) {
            if (sides[i].a < 1) fast = false;
            if (widths[i] <= 0) continue;
            if (colorSide >= 0 &&
                (sides[i].r != sides[colorSide].r || sides[i].g != sides[colorSide].g ||
                 sides[i].b != sides[colorSide].b || sides[i].a != sides[colorSide].a)) {
                fast = false;
            }
            colorSide = i;
        }
        if (colorSide < 0) return 0;
        SkPaint paint;
        if (fast) {
            const Side& color = sides[colorSide];
            setColor(paint, color.r, color.g, color.b, color.a);
            paint.setStyle(SkPaint::kStroke_Style);
            paint.setAntiAlias(true);
            for (int i = 0; i < 4; ++i) {
                if (widths[i] <= 0) continue;
                const double width = widths[i] / dpr;
                const double inset = std::floor(widths[i] / 2) / dpr;
                paint.setStrokeWidth(static_cast<float>(width));
                applyStrokePattern(paint, width, style);
                switch (i) {
                    case 0: canvas->drawLine(x, y + inset, x + w, y + inset, paint); break;
                    case 1: canvas->drawLine(x + w - inset, y, x + w - inset, y + h, paint); break;
                    case 2: canvas->drawLine(x, y + h - inset, x + w, y + h - inset, paint); break;
                    case 3: canvas->drawLine(x + inset, y, x + inset, y + h, paint); break;
                }
            }
            return 0;
        }
        if (style == kSolid) {
            // the same upstream method disables AA for joined colored quads.
            paint.setAntiAlias(false);
            const double top = widths[0] / dpr, right = widths[1] / dpr;
            const double bottom = widths[2] / dpr, left = widths[3] / dpr;
            const Point corners[4] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
            const Point inner[4] = {{x + left, y + top}, {x + w - right, y + top},
                                     {x + w - right, y + h - bottom}, {x + left, y + h - bottom}};
            int paths = 0;
            for (int i = 0; i < 4; ++i) {
                if (widths[i] <= 0 || sides[i].a == 0) continue;
                const int next = (i + 1) % 4;
                SkPathBuilder quad;
                quad.moveTo(pt(corners[i].x, corners[i].y));
                quad.lineTo(pt(inner[i].x, inner[i].y));
                quad.lineTo(pt(inner[next].x, inner[next].y));
                quad.lineTo(pt(corners[next].x, corners[next].y));
                quad.close();
                setColor(paint, sides[i].r, sides[i].g, sides[i].b, sides[i].a);
                canvas->drawPath(quad.detach(), paint);
                ++paths;
            }
            return paths;
        }
    }
    const bool allWidthsEqual =
            topW > 0 && topW == bottomW && topW == leftW && topW == rightW;
    // solid square-or-rounded borders fill per side; dashed, dotted and
    // continuous-corner ones stroke, except a uniform solid rounded one
    const bool perSideFill = style == kSolid && squircle < 0;

    if (allWidthsEqual && uniformColor && style == kSolid && caRounded && !borderImage &&
        squircle < 0 && !isRectCorners(radii) && radii.tl >= topW / 2 && w > 2 * topW &&
        h > 2 * topW) {
        // core animation's own border round its one circular radius: inner
        // corners on the outer corners' centers, the radius less the width,
        // which is the box stroked along its centerline, and the edge
        // antialiased as core animation rounds it
        const double inset = topW / 2;
        const double centerline = radii.tl - inset;
        SkPaint paint;
        setColor(paint, topR, topG, topB, topA);
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(static_cast<float>(topW));
        paint.setAntiAlias(true);
        paint.setRRectL1Coverage(true);
        SkAutoCanvasRestore restore(canvas, true);
        clipLayerBounds(canvas, x, y, w, h);
        canvas->drawRRect(rrect(x + inset, y + inset, w - topW, h - topW,
                                {centerline, centerline, centerline, centerline}),
                          paint);
        return 0;
    }
    if (allWidthsEqual && uniformColor && style == kSolid &&
        (squircle >= 0 || !isRectCorners(radii))) {
        // a uniform solid rounded border, core animation's and
        // RCTGetSolidBorderImage's alike: the box's outline less the outline
        // of the box inset by the width, whose corners shrink by the width
        // and are not clamped again (RCTGetCornerInsets). core animation
        // insets by the exact width; the border image (`borderImage`) by the
        // width rounded to the device pixel grid, its corners still shrinking
        // by the exact width.
        const double inset = borderImage ? roundBorderInsetToPixel(topW, dpr) : topW;
        SkPaint paint;
        setColor(paint, topR, topG, topB, topA);
        if (borderImage && squircle < 0) {
            drawBorderImage(canvas, paint, pixelScale(dpr), x, y, w, h, radii, topW, inset);
            return 0;
        }
        paint.setAntiAlias(true);
        canvas->drawPath(roundedRing(x, y, w, h, radii, squircle, topW, inset), paint);
        return 1;
    }
    if (allWidthsEqual && uniformColor) {
        const double strokeW = topW;
        SkPaint paint;
        setColor(paint, topR, topG, topB, topA);
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(static_cast<float>(strokeW));
        paint.setAntiAlias(squircle >= 0 || !isRectCorners(radii));
        applyStrokePattern(paint, strokeW, style);
        const double inset = strokeW / 2;
        const Radii strokeRadii = clampRadii(w - strokeW, h - strokeW,
                                             {std::max(0.0, radii.tl - inset),
                                              std::max(0.0, radii.tr - inset),
                                              std::max(0.0, radii.br - inset),
                                              std::max(0.0, radii.bl - inset)});
        if (squircle >= 0) {
            canvas->drawPath(
                squirclePath(x + inset, y + inset, w - strokeW, h - strokeW, strokeRadii, squircle),
                paint);
            return 1;
        }
        return drawBox(canvas, paint, x + inset, y + inset, w - strokeW, h - strokeW, strokeRadii,
                       squircle);
    }
    if (perSideFill) {
        return drawRoundedPerSideBorderFill(canvas, x, y, w, h, dpr, topW, rightW, bottomW,
                                            leftW, sides, circularCorners(radii));
    }
    if (allWidthsEqual) {
        return drawRoundedPerSideBorderStroke(canvas, x, y, w, h, topW, sides, radii, squircle,
                                              style);
    }

    // unequal widths that cannot fill per side: each side a filled rect,
    // snapped to the device pixel grid and at least one device pixel thick so
    // hairlines render the same at every position
    SkPaint paint;
    paint.setStyle(SkPaint::kFill_Style);
    paint.setAntiAlias(true);
    auto snap = [dpr](double v) { return jsRound(v * dpr) / dpr; };
    auto snapW = [dpr](double v) { return std::max(1 / dpr, v); };
    if (topW > 0 && topA > 0.001f) {
        setColor(paint, topR, topG, topB, topA);
        const double sy = snap(y);
        canvas->drawRect(ltrb(x, sy, x + w, sy + snapW(topW)), paint);
    }
    if (bottomW > 0 && bottomA > 0.001f) {
        setColor(paint, bottomR, bottomG, bottomB, bottomA);
        const double sy = snap(y + h - bottomW);
        canvas->drawRect(ltrb(x, sy, x + w, sy + snapW(bottomW)), paint);
    }
    if (leftW > 0 && leftA > 0.001f) {
        setColor(paint, leftR, leftG, leftB, leftA);
        const double sx = snap(x);
        canvas->drawRect(ltrb(sx, y, sx + snapW(leftW), y + h), paint);
    }
    if (rightW > 0 && rightA > 0.001f) {
        setColor(paint, rightR, rightG, rightB, rightA);
        const double sx = snap(x + w - rightW);
        canvas->drawRect(ltrb(sx, y, sx + snapW(rightW), y + h), paint);
    }
    return 0;
}

// a css outline: a stroke centered outside the border edge by `offset`,
// whose rounded corners grow with it and whose square corners stay square
EMSCRIPTEN_KEEPALIVE void peach_box_outline(SkCanvas* canvas, float r, float g, float b, float a,
                                            double x, double y, double w, double h, double width,
                                            double offset, double tl, double tr, double br,
                                            double bl, double squircle, int style) {
    if (style == kDouble && width >= 3) {
        const double stripe = peach_box::doubleStripeWidth(width);
        peach_box_outline(canvas, r, g, b, a, x, y, w, h, stripe, offset, tl, tr, br, bl,
                          squircle, kSolid);
        peach_box_outline(canvas, r, g, b, a, x, y, w, h, stripe, offset + width - stripe,
                          tl, tr, br, bl, squircle, kSolid);
        return;
    }
    const double strokeInset = -offset - width / 2;
    const double sx = x + strokeInset;
    const double sy = y + strokeInset;
    const double sw = w - strokeInset * 2;
    const double sh = h - strokeInset * 2;
    if (sw <= 0 || sh <= 0) return;
    const double growth = -strokeInset;
    const Radii out = {tl > 0 ? std::max(0.0, tl + growth) : 0,
                       tr > 0 ? std::max(0.0, tr + growth) : 0,
                       br > 0 ? std::max(0.0, br + growth) : 0,
                       bl > 0 ? std::max(0.0, bl + growth) : 0};
    SkPaint paint;
    setColor(paint, r, g, b, a);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(static_cast<float>(width));
    paint.setAntiAlias(true);
    applyStrokePattern(paint, width, style);
    if (squircle >= 0) drawBox(canvas, paint, sx, sy, sw, sh, out, squircle);
    else drawRRect(canvas, rrect(sx, sy, sw, sh, out), paint);
}

// a scroll view's indicator: a capsule `thickness` wide, `margin` in
// from the box's bottom edge (horizontal) or right edge (left when `rtl`,
// vertical), `pos`
// along the track and `length` long
// the indicator's left, top, right, bottom over its scroll view's box
void peach_box_scroll_indicator_rect(double x, double y, double w, double h, int horizontal,
                                     double pos, double length, double thickness, double margin,
                                     int rtl, double* out) {
    if (horizontal) {
        out[0] = x + pos;
        out[1] = y + h - thickness - margin;
        out[2] = out[0] + length;
        out[3] = out[1] + thickness;
    } else {
        out[0] = rtl ? x + margin : x + w - thickness - margin;
        out[1] = y + pos;
        out[2] = out[0] + thickness;
        out[3] = out[1] + length;
    }
}

EMSCRIPTEN_KEEPALIVE void peach_box_scroll_indicator(SkCanvas* canvas, double x, double y,
                                                     double w, double h, int horizontal,
                                                     double pos, double length,
                                                     double thickness, double margin,
                                                     double radius, float alpha, int white, int rtl) {
    SkPaint paint;
    const float channel = white ? 1.0f : 0.0f;
    setColor(paint, channel, channel, channel, alpha);
    paint.setAntiAlias(true);
    const float r = static_cast<float>(radius);
    const SkVector radii[4] = {{r, r}, {r, r}, {r, r}, {r, r}};
    double rect[4];
    peach_box_scroll_indicator_rect(x, y, w, h, horizontal, pos, length, thickness, margin, rtl,
                                    rect);
    SkRRect box;
    box.setRectRadii(ltrb(rect[0], rect[1], rect[2], rect[3]), radii);
    canvas->drawRRect(box, paint);
}

// an android scroll view's fading edges, drawn over its children in the layer
// they paint into: each edge the content continues past (1 the start, 2 the
// end) erases it along a `length` ramp, opaque at the edge
EMSCRIPTEN_KEEPALIVE void peach_box_fading_edges(SkCanvas* canvas, double x, double y, double w,
                                                 double h, int horizontal, double length,
                                                 int edges) {
    SkPaint paint;
    paint.setBlendMode(SkBlendMode::kDstOut);
    const float positions[2] = {0, 1};
    const auto fade = [&](const SkRect& rect, SkPoint start, SkPoint end, float startAlpha,
                          float endAlpha) {
        const SkColor4f colors[2] = {{0, 0, 0, startAlpha}, {0, 0, 0, endAlpha}};
        const SkGradient grad({{colors, 2}, {positions, 2}, SkTileMode::kClamp, nullptr},
                              {SkGradient::Interpolation::InPremul::kYes});
        const SkPoint points[2] = {start, end};
        paint.setShader(SkShaders::LinearGradient(points, grad, nullptr));
        canvas->drawRect(rect, paint);
    };
    canvas->save();
    canvas->clipRect(xywh(x, y, w, h), SkClipOp::kIntersect, true);
    if (edges & 1) {
        if (horizontal) {
            fade(xywh(x, y, length, h), pt(x, y), pt(x + length, y), 1, 0);
        } else {
            fade(xywh(x, y, w, length), pt(x, y), pt(x, y + length), 1, 0);
        }
    }
    if (edges & 2) {
        if (horizontal) {
            fade(xywh(x + w - length, y, length, h), pt(x + w - length, y), pt(x + w, y), 0, 1);
        } else {
            fade(xywh(x, y + h - length, w, length), pt(x, y + h - length), pt(x, y + h), 0, 1);
        }
    }
    canvas->restore();
}

// android's patterned press ripple (android_ripple.h) for the view at (x, y),
// `w` by `h`: 1 when it drew
EMSCRIPTEN_KEEPALIVE int peach_box_android_ripple(SkCanvas* canvas, double x, double y, double w,
                                                  double h, double touchX, double touchY,
                                                  double radius, double progress, double phase,
                                                  double density, float r, float g, float b,
                                                  float a) {
    return peach_android_ripple::draw(canvas, x, y, w, h, touchX, touchY, radius, progress, phase,
                                      density, r, g, b, a)
                   ? 1
                   : 0;
}

// react native's android Switch (android_switch.h) for the view at (x, y),
// `w` by `h`: 1 when it drew
EMSCRIPTEN_KEEPALIVE int peach_box_android_switch(SkCanvas* canvas, double x, double y, double w,
                                                  double h, double position, double density,
                                                  int checked, int rtl, float trackR,
                                                  float trackG, float trackB, float trackA,
                                                  float thumbR, float thumbG, float thumbB,
                                                  float thumbA) {
    return peach_android_switch::draw(canvas, x, y, w, h, position, density, checked != 0,
                                      rtl != 0, trackR, trackG, trackB, trackA, thumbR, thumbG,
                                      thumbB, thumbA)
                   ? 1
                   : 0;
}

}  // extern "C"

// coregraphics rounds the premultiplied source into its rgba8 paint buffer
// before source-over. shader and transparency-layer colors need the same
// boundary as solid colors, independently of the gpu vertex-color format.
namespace {
sk_sp<SkRuntimeEffect> svgSourceColorEffect() {
    static const sk_sp<SkRuntimeEffect> effect = [] {
        auto [compiled, error] = SkRuntimeEffect::MakeForColorFilter(SkString(R"(
            half4 main(half4 color) {
                return half4(floor(float4(color) * 255.0 + 0.5) / 255.0);
            }
        )"));
        if (!compiled) SkDebugf("peach svg source color: %s\n", error.c_str());
        return compiled;
    }();
    return effect;
}
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_svg_source_color(SkPaint* paint, int ios) {
    paint->setBlendMode(SkBlendMode::kSrcOver);
    if (ios) {
        static const sk_sp<SkColorFilter> filter = svgSourceColorEffect()->makeColorFilter(nullptr);
        paint->setColorFilter(filter);
    }
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_skpaint_assign(SkPaint* target, const SkPaint* source) {
    *target = *source;
}

// the source color effect, for graphite's known runtime effect list, as one
// reference the caller adopts
extern "C" EMSCRIPTEN_KEEPALIVE SkRuntimeEffect* peach_svg_source_color_effect() {
    return sk_sp<SkRuntimeEffect>(svgSourceColorEffect()).release();
}

// react-native-svg's FeComposite arithmetic, k1*in1*in2 + k2*in1 + k3*in2 + k4
// per channel. iOS (RNSVGCompositeArithmetic.metal) evaluates it on the
// premultiplied samples and clamps each channel, which is skia's arithmetic
// filter without its premultiplied-color repair. Android (FeCompositeView.java)
// evaluates it on unpremultiplied 0-255 integers, truncates each channel and
// clamps it to 0-255: in unit channels that is k1 * 255 and k4 / 255, floored.
namespace {
sk_sp<SkRuntimeEffect> androidSvgArithmeticEffect() {
    static const sk_sp<SkRuntimeEffect> effect = [] {
        auto [compiled, error] = SkRuntimeEffect::MakeForBlender(SkString(R"(
            uniform float4 k;
            half4 main(half4 src, half4 dst) {
                float4 s = float4(unpremul(src));
                float4 d = float4(unpremul(dst));
                float4 v = k.x * s * d + k.y * s + k.z * d + k.w;
                v = floor(clamp(v * 255.0, 0.0, 255.0)) / 255.0;
                return half4(v.rgb * v.a, v.a);
            }
        )"));
        if (!compiled) SkDebugf("peach svg arithmetic: %s\n", error.c_str());
        return compiled;
    }();
    return effect;
}

}

namespace peach_svg_effects {
sk_sp<SkImageFilter> arithmetic(float k1,
                                         float k2,
                                         float k3,
                                         float k4,
                                         bool android,
                                         sk_sp<SkImageFilter> in1,
                                         sk_sp<SkImageFilter> in2) {
    if (!android) {
        return SkImageFilters::Arithmetic(k1, k2, k3, k4, false, std::move(in2), std::move(in1));
    }
    SkRuntimeBlendBuilder builder(androidSvgArithmeticEffect());
    builder.uniform("k") = SkV4{k1 * 255.0f, k2, k3, k4 / 255.0f};
    return SkImageFilters::Blend(builder.makeBlender(), std::move(in2), std::move(in1));
}
}

peach_android_switch::LayoutSize peach_android_switch::layoutSize(double density) {
    const SkISize pixels = measure(static_cast<int>(std::lround(density * 160)));
    return {pixels.width() / density, pixels.height() / density};
}

SkPath peach_box::continuousRect(const SkRect& box, double radius) {
    return continuousRect(box, {radius, radius, radius, radius});
}

SkPath peach_box::continuousRect(const SkRect& box, const std::array<double, 4>& radii) {
    return squirclePath(box.x(), box.y(), box.width(), box.height(), {radii[0], radii[1], radii[2], radii[3]}, 1);
}

void peach_box::clipContinuousDifference(SkCanvas* canvas, double x, double y, double w, double h,
                                         const std::array<double, 4>& radii) {
#ifdef SK_GRAPHITE
    if (canvas->recorder()) {
        // reveal difference clips exist only while a navigation screen is sliding
        const Radii clamped = clampRadii(w, h, {radii[0], radii[1], radii[2], radii[3]});
        canvas->clipRRect(rrect(x, y, w, h, clamped), SkClipOp::kDifference, true);
        return;
    }
#endif
    clipContinuousBox(canvas, x, y, w, h, {radii[0], radii[1], radii[2], radii[3]}, 1,
                      SkClipOp::kDifference);
}

extern "C" void peach_box_clear_shadow_masks() {
    insetShadowPaths.clear();
    gShadowMasks.clear();
    gShadowMaskBytes = 0;
}
