#ifndef PEACH_SCENE_GEOMETRY_H_
#define PEACH_SCENE_GEOMETRY_H_

#include <array>
#include <cmath>
#include <unordered_map>
#include "scene_bounds.h"
#include "paint/walk_order.h"
#include "scene_transform.h"
#include "core/input/scroll_sticky.h"
#include "core/style/transform_style.h"

namespace peach_scene {

inline const int32_t* geometryInts(int slot) { return scene_integers + slot * kI32Stride; }
inline const double* geometryDoubles(int slot) { return scene_doubles + slot * kF64Stride; }
inline double minimum(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    if (a == 0 && b == 0) return std::signbit(a) || std::signbit(b) ? -0.0 : 0.0;
    return a < b ? a : b;
}
inline double maximum(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return NAN;
    if (a == 0 && b == 0) return std::signbit(a) && std::signbit(b) ? -0.0 : 0.0;
    return a > b ? a : b;
}

// ties toward +infinity, including negative halves.
inline double jsRound(double v) {
    const double floor = std::floor(v);
    return v - floor >= 0.5 ? floor + 1 : floor;
}

inline bool hasFlexPose(int slot) {
    return (geometryInts(slot)[kFlags] & kTransform) &&
        peach_style_store::flexTransform(slot).has_value();
}

using ScreenQuad = std::array<ScreenPoint, 4>;

inline bool projectPoint(const double m[9], double x, double y, ScreenPoint& out, double near = 0) {
    const double z = m[6] * x + m[7] * y + m[8];
    if (z <= near || !std::isfinite(z)) return false;
    out.x = (m[0] * x + m[1] * y + m[2]) / z;
    out.y = (m[3] * x + m[4] * y + m[5]) / z;
    return std::isfinite(out.x) && std::isfinite(out.y);
}

inline ScreenPoint unprojectPoint(const double m[9], double x, double y) {
    const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5];
    const double g = m[6], h = m[7], i = m[8];
    const double A = e * i - f * h, B = f * g - d * i, C = d * h - e * g;
    const double determinant = a * A + b * B + c * C;
    if (!std::isfinite(determinant) || std::fabs(determinant) < 1e-12) return {NAN, NAN};
    const double inverse[] = {
        A / determinant, (c * h - b * i) / determinant, (b * f - c * e) / determinant,
        B / determinant, (a * i - c * g) / determinant, (c * d - a * f) / determinant,
        C / determinant, (b * g - a * h) / determinant, (a * e - b * d) / determinant,
    };
    ScreenPoint point;
    if (!projectPoint(inverse, x, y, point) || g * point.x + h * point.y + i <= 0)
        return {NAN, NAN};
    return point;
}

template <typename Rect>
inline bool projectedBounds(const double m[9], double x, double y, double w, double h, Rect& out) {
    double minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
    for (int corner = 0; corner < 4; corner++) {
        const double px = x + ((corner & 1) ? w : 0);
        const double py = y + ((corner & 2) ? h : 0);
        ScreenPoint point;
        if (!projectPoint(m, px, py, point, 1e-8)) return false;
        minX = minimum(minX, point.x);
        minY = minimum(minY, point.y);
        maxX = maximum(maxX, point.x);
        maxY = maximum(maxY, point.y);
    }
    out = {minX, minY, maxX - minX, maxY - minY};
    return true;
}

// the scroll view a section header pins in, the offset it starts at and how far it can travel. it stops at the bar's
// edge until its section's footer, the next header or the end of its stack pushes it out (RAN, iOS 27.0). a footer mirrors it: it rests
// on the bottom edge while its place is below, travels up and has a negative travel
struct StickySection { int scroll = -1; double start = 0, travel = 0; bool across = false, far = false; };
struct StickyPlace { double rest; bool footer, still, across; };
inline StickyPlace stickyPlace(int slot) {
    const double hidden = geometryDoubles(slot)[kStickyHidden];
    const int marks = static_cast<int>(std::floor(hidden / kStickyFooter + 0.5));
    return {hidden - marks * kStickyFooter, (marks & 1) != 0, (marks & 2) != 0, (marks & 4) != 0};
}
inline StickySection stickySection(int slot, const StickyPlace& place) {
    const int stack = geometryInts(slot)[kParent];
    if (stack < 0 || place.still) return {};
    const int origin = place.across ? kX : kY, extent = place.across ? kWidth : kHeight;
    const double y = geometryDoubles(slot)[origin], height = geometryDoubles(slot)[extent];
    // read from right to left, a stack's first view is its rightmost
    bool far = place.footer;
    if (place.across) {
        const int first = geometryInts(stack)[kFirstChild], next = geometryInts(slot)[kNextSibling];
        far ^= first != slot ? geometryDoubles(first)[kX] > y : next >= 0 && geometryDoubles(next)[kX] < y;
    }
    // a header stops at its section's footer or the next header, a footer at its section's header or the footer before,
    // the stack's spacing short of it (RAN, iOS 27.0)
    int stop = -1, beside = slot;
    if (place.footer) {
        for (int at = geometryInts(stack)[kFirstChild]; at >= 0 && at != slot; at = geometryInts(at)[kNextSibling])
            if (geometryInts(at)[kFlags] & kStickyHeader) stop = at;
        if (stop >= 0) beside = geometryInts(stop)[kNextSibling];
    } else {
        stop = geometryInts(slot)[kNextSibling];
        while (stop >= 0 && !(geometryInts(stop)[kFlags] & kStickyHeader)) {
            beside = stop;
            stop = geometryInts(stop)[kNextSibling];
        }
    }
    const double end = stop < 0 ? (far ? 0 : geometryDoubles(stack)[extent])
        : far ? geometryDoubles(stop)[origin] + geometryDoubles(stop)[extent] +
              maximum(0, geometryDoubles(beside)[origin] - geometryDoubles(stop)[origin] - geometryDoubles(stop)[extent])
        : geometryDoubles(stop)[origin] -
              maximum(0, geometryDoubles(stop)[origin] - geometryDoubles(beside)[origin] - geometryDoubles(beside)[extent]);
    double top = y;
    for (int at = stack; at >= 0; at = geometryInts(at)[kParent]) {
        if (place.across ? peach_paint::nodeFacts(at).kind == peach_paint::paintField("scrollview")
                : (geometryInts(at)[kFlags] & kVerticalScroll) != 0) {
            if (far) return {at, top + height + place.rest - geometryDoubles(at)[extent], minimum(0, end - y), place.across, true};
            return {at, top - place.rest, maximum(0, end - height - y), place.across, false};
        }
        top += geometryDoubles(at)[origin];
    }
    return {};
}
inline StickySection stickySection(int slot) { return stickySection(slot, stickyPlace(slot)); }
inline double stickySectionTranslate(const StickySection& section, double offset) {
    if (section.scroll < 0) return 0;
    const double moved = offset - section.start;
    return section.far ? minimum(0, maximum(moved, section.travel)) : maximum(0, minimum(moved, section.travel));
}

// a later header pushes the pinned header out of the viewport.
inline ScreenPoint stickyTranslate(int slot) {
    if (geometryInts(slot)[kFlags] & kStickySection) {
        const auto section = stickySection(slot);
        if (section.scroll < 0) return {};
        const double moved = stickySectionTranslate(section, geometryDoubles(section.scroll)[section.across ? kScrollX : kScrollY]);
        return section.across ? ScreenPoint{moved, 0} : ScreenPoint{0, moved};
    }
    const int content = geometryInts(slot)[kParent];
    const int scroll = content >= 0 ? geometryInts(content)[kParent] : -1;
    if (scroll < 0 || !(geometryInts(scroll)[kFlags] & kVerticalScroll)) return {};
    int next = geometryInts(slot)[kNextSibling];
    while (next >= 0 && !(geometryInts(next)[kFlags] & kStickyHeader)) next = geometryInts(next)[kNextSibling];
    return {0, peach::scroll::sticky_translation(geometryInts(scroll)[kFlags] & kStickyInverted,
        geometryDoubles(scroll)[kScrollY], geometryDoubles(slot)[kY], geometryDoubles(slot)[kHeight],
        geometryDoubles(scroll)[kHeight], next >= 0, next >= 0 ? geometryDoubles(next)[kY] : 0,
        geometryDoubles(slot)[kStickyHidden])};
}


// one synchronous scene read; layout queries deliberately exclude presented box sizing.
class ScreenGeometry {
    struct PosEntry { uint32_t stamp = 0; ScreenPoint value{}; };
    struct SizedEntry { uint32_t stamp = 0; bool value = false; };
    struct QuadEntry { uint32_t stamp = 0; ScreenQuad value{}; };
    uint32_t epoch = 1;
    std::vector<PosEntry> positions;
    std::vector<SizedEntry> sized;
    std::vector<QuadEntry> plainQuads;
    std::unordered_map<int, ScreenQuad> rareQuads;

    int parent(int slot) const {
        return geometryInts(slot)[kFlags] & kPortalView ? -1 : peach_paint::parentSlot(slot);
    }
    ScreenPoint position(int slot) {
        if (static_cast<size_t>(slot) < positions.size() && positions[slot].stamp == epoch)
            return positions[slot].value;
        const double* d = geometryDoubles(slot);
        ScreenPoint p{d[kX], d[kY]};
        if (geometryInts(slot)[kFlags] & kStickyHeader) {
            const auto pinned = stickyTranslate(slot);
            p.x += pinned.x;
            p.y += pinned.y;
        }
        const int above = parent(slot);
        if (above >= 0) {
            const auto a = position(above);
            p.x += a.x - geometryDoubles(above)[kScrollX];
            p.y += a.y - geometryDoubles(above)[kScrollY];
        }
        if (static_cast<size_t>(slot) >= positions.size()) positions.resize(static_cast<size_t>(slot) + 1);
        positions[slot] = {epoch, p};
        return p;
    }
    bool sizes(int slot) {
        if (static_cast<size_t>(slot) < sized.size() && sized[slot].stamp == epoch)
            return sized[slot].value;
        const int above = parent(slot);
        const double zoom = above >= 0 ? geometryDoubles(above)[kZoomScale] : 0;
        const auto* i = geometryInts(slot);
        const auto* d = geometryDoubles(slot);
        bool result = (i[kFlags] & kTransformUnbounded) || hasFlexPose(slot) ||
            peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor;
        for (int op = 0; !result && op < i[kOpCount]; ++op) {
            const double* value = d + kTransformOps + op * kTransformOpStride;
            result = value[0] != kOpTranslate &&
                !(value[0] == kOpScale && value[1] == 1 && value[2] == 1);
        }
        result = result || (above >= 0 && ((zoom != 0 && zoom != 1) || sizes(above)));
        if (static_cast<size_t>(slot) >= sized.size()) sized.resize(static_cast<size_t>(slot) + 1);
        sized[slot] = {epoch, result};
        return result;
    }
    ScreenPoint absolute(int slot, bool ignoreSelf) const {
        ScreenPoint p;
        absolutePosition(slot, !ignoreSelf, p.x, p.y, false, stickyTranslate);
        return p;
    }

public:
    void reset() {
        if (++epoch == 0) {
            epoch = 1;
            for (auto& e : positions) e.stamp = 0;
            for (auto& e : sized) e.stamp = 0;
            for (auto& e : plainQuads) e.stamp = 0;
        }
        if (!rareQuads.empty()) rareQuads.clear();
    }

    ScreenQuad quad(int slot, bool ignoreSelf = false, bool unit = false) {
        if (!ignoreSelf && !unit) {
            if (static_cast<size_t>(slot) < plainQuads.size() && plainQuads[slot].stamp == epoch)
                return plainQuads[slot].value;
            const double* d = geometryDoubles(slot);
            const auto out = localQuad(slot, d[kWidth], d[kHeight], false);
            if (static_cast<size_t>(slot) >= plainQuads.size())
                plainQuads.resize(static_cast<size_t>(slot) + 1);
            plainQuads[slot] = {epoch, out};
            return out;
        }
        const int key = slot * 4 + (ignoreSelf ? 1 : 0) + (unit ? 2 : 0);
        const auto found = rareQuads.find(key);
        if (found != rareQuads.end()) return found->second;
        const double* d = geometryDoubles(slot);
        const double w = unit ? 1 : d[kWidth], h = unit ? 1 : d[kHeight];
        const auto out = localQuad(slot, w, h, ignoreSelf);
        rareQuads.emplace(key, out);
        return out;
    }

    ScreenQuad localQuad(int slot, double w, double h, bool ignoreSelf = false) {
        const bool sized = sizes(slot);
        const auto origin = sized ? position(slot) : absolute(slot, ignoreSelf);
        ScreenQuad out{{origin, {origin.x + w, origin.y}, {origin.x, origin.y + h},
            {origin.x + w, origin.y + h}}};
        if (sized) {
            for (int at = slot; at >= 0; at = parent(at)) {
                if (at == slot && ignoreSelf) continue;
                const double* d = geometryDoubles(at);
                const double zoom = at != slot ? d[kZoomScale] : 0;
                const bool zoomed = zoom != 0 && zoom != 1;
                const int flags = geometryInts(at)[kFlags];
                const bool flex = hasFlexPose(at);
                const bool anchor = peach_paint::nodeFacts(at).noteScale == peach_paint::CanvasNoteScale::anchor;
                if (!zoomed && !flex && !anchor && !(flags & kTransformStyle)) continue;
                const auto p = position(at);
                if (zoomed) {
                    const double x = p.x - d[kScrollX], y = p.y - d[kScrollY];
                    for (auto& point : out) {
                        point.x = x + (point.x - x) * zoom;
                        point.y = y + (point.y - y) * zoom;
                    }
                }
                double m[9];
                if (anchor) {
                    double local[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
                    if (!flex && (flags & kTransformStyle) && !(flags & kTransformUnbounded)) {
                        resolveAuthoredMatrix(at, 0, 0, d[kWidth], d[kHeight], local, true);
                    } else if (flex || (flags & kTransformStyle)) {
                        double resolved[16];
                        peach_style_store::resolveTransform(at, 0, 0, d[kWidth], d[kHeight], resolved);
                        if (resolved[peach_style_store::kTResValid]) {
                            std::copy(resolved + peach_style_store::kTResMatrix,
                                      resolved + peach_style_store::kTResMatrix + 9, local);
                        }
                    }
                    const double* l = canvasNoteMatrix(at, local, local);
                    const double m0 = l[0] + p.x * l[6];
                    const double m1 = l[1] + p.x * l[7];
                    const double m3 = l[3] + p.y * l[6];
                    const double m4 = l[4] + p.y * l[7];
                    m[0] = m0;
                    m[1] = m1;
                    m[2] = l[2] + p.x * l[8] - m0 * p.x - m1 * p.y;
                    m[3] = m3;
                    m[4] = m4;
                    m[5] = l[5] + p.y * l[8] - m3 * p.x - m4 * p.y;
                    m[6] = l[6];
                    m[7] = l[7];
                    m[8] = l[8] - l[6] * p.x - l[7] * p.y;
                } else if (!flex && (flags & kTransformStyle) && !(flags & kTransformUnbounded))
                    resolveAuthoredMatrix(at, p.x, p.y, d[kWidth], d[kHeight], m, true);
                else {
                    double resolved[16];
                    peach_style_store::resolveTransform(at, p.x, p.y, d[kWidth], d[kHeight], resolved);
                    if (!resolved[peach_style_store::kTResValid]) continue;
                    std::copy(resolved + peach_style_store::kTResMatrix,
                              resolved + peach_style_store::kTResMatrix + 9, m);
                }
                for (auto& point : out) {
                    const double x = point.x, y = point.y;
                    if (!projectPoint(m, x, y, point)) point = {NAN, NAN};
                }
            }
            for (const auto& point : out) if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
                const auto p = absolute(slot, ignoreSelf);
                out = {{p, {p.x + w, p.y}, {p.x, p.y + h}, {p.x + w, p.y + h}}};
                break;
            }
        }
        return out;
    }
};

}  // namespace peach_scene
#endif
