#ifndef PEACH_PAINT_BOX_GEOMETRY_H_
#define PEACH_PAINT_BOX_GEOMETRY_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

class SkCanvas;
class SkPath;
struct SkRect;

namespace peach_box {

// a box with iOS continuous corners
SkPath continuousRect(const SkRect& box, double radius);
SkPath continuousRect(const SkRect& box, const std::array<double, 4>& radii);
void clipContinuousDifference(SkCanvas* canvas, double x, double y, double w, double h,
                              const std::array<double, 4>& radii);
bool strokeContains(double x, double y, double w, double h, const double* radii, double squircle,
                    double width, double outset, bool ellipse);

inline double doubleStripeWidth(double width) {
    return width < 3 ? width : std::round(width / 3);
}

inline double spreadRadius(double radius, double outset) {
    if (radius < outset) {
        const double ratio = radius / outset - 1;
        outset *= 1 + ratio * ratio * ratio;
    }
    return std::max(0.0, radius + outset);
}

inline double cssSpreadRadius(double radius, double outset, double coverage) {
    if (radius < outset && coverage < 1) {
        const double ratio = 1 - radius / outset;
        outset *= 1 - ratio * ratio * ratio * (1 - coverage * coverage * coverage);
    }
    return std::max(0.0, radius + outset);
}

// react native's circularity decision after the four edge overlap scales.
inline bool radiiCircular(const double* r, double width, double height) {
    if (r[0] == r[1] && r[1] == r[2] && r[2] == r[3]) return true;
    const auto edge = [](double sum, double length) {
        return sum > 0 ? std::min(length / sum, 1.0) : 0.0;
    };
    const double top = edge(r[0] + r[1], width);
    const double right = edge(r[1] + r[2], height);
    const double bottom = edge(r[3] + r[2], width);
    const double left = edge(r[0] + r[3], height);
    const double used = r[0] * std::min(top, left);
    return r[1] * std::min(top, right) == used &&
           r[2] * std::min(bottom, right) == used &&
           r[3] * std::min(bottom, left) == used;
}

// masked corners split each edge at its midpoint before applying the mask.
inline constexpr double kMaskedContinuous = 2;

// pure uncut uniform continuous corner max deviation from circular arc is 0.01713 * radius;
// shared across live fill/clip/shadow and retained picture playback so transitions match
inline constexpr double kSquircleDeviation = 0.01713;
inline constexpr double kAnalyticSquircleMaxDevPx = 0.25;
extern bool gForceAnalyticSquircle;
extern bool gMotionClipActive;
extern bool gTrackRecordedSquircle;
extern double gRecordingBaseScale;
extern double gRecordedMaxSquircleRadius;

// a settling spring rests on one pixel size for a few frames before it reaches the next
inline constexpr int kSettledFrames = 8;

struct ClipEntry {
    double cx, cy, dw, dh, dtl, dtr, dbr, dbl, squircle;

    int still = 0;

    bool sameSize(const ClipEntry& b) const;
    bool stationary(const ClipEntry& b) const;
};

struct ClipHistory {
    std::vector<ClipEntry> previous, current;
    bool sorted = false;

    void begin() {
        previous.swap(current);
        current.clear();
        sorted = false;
    }

    bool record(ClipEntry entry, bool motion);
};

struct ClipFrame {
    inline static thread_local const ClipFrame* active = nullptr;
    const ClipFrame* saved = active;
    ClipHistory* history;
    int damageId;
    double dpr;
    ClipFrame(int damageId, double dpr);
    ~ClipFrame() { active = saved; }
};

inline bool squircleFitsAnalyticScale(double radius, double scale) {
    return radius > 0 && std::isfinite(radius) && scale > 0 && std::isfinite(scale) &&
           kSquircleDeviation * radius * scale < kAnalyticSquircleMaxDevPx;
}

}  // namespace peach_box

#endif
