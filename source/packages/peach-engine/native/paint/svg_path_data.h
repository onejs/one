#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace peach_svg::path_data {
struct PathSegment {
    char cmd = 0;
    std::vector<double> params;
};

constexpr double kTau = M_PI * 2;

// ------------------------------------------------ svgpath's path_parse

inline bool jsSpace(uint32_t ch) {
    return ch == 0x0A || ch == 0x0D || ch == 0x2028 || ch == 0x2029 || ch == 0x20 || ch == 0x09 ||
           ch == 0x0B || ch == 0x0C || ch == 0xA0 ||
           (ch >= 0x1680 && (ch == 0x1680 || ch == 0x180E || (ch >= 0x2000 && ch <= 0x200A) ||
                             ch == 0x202F || ch == 0x205F || ch == 0x3000 || ch == 0xFEFF));
}

inline uint32_t codePointAt(const std::string& s, size_t i, size_t& length) {
    const unsigned char c = s[i];
    const int n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    length = n;
    if (n == 1) return c;
    if (i + n > s.size()) {
        length = 1;
        return 0xFFFD;
    }
    uint32_t cp = n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
    for (int k = 1; k < n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    return cp;
}

inline int paramCount(char lower) {
    switch (lower) {
        case 'a': return 7;
        case 'c': return 6;
        case 'h': case 'v': return 1;
        case 'l': case 'm': case 't': return 2;
        case 'r': case 'q': case 's': return 4;
        default: return 0;
    }
}

inline bool isCommand(int code) {
    switch (code | 0x20) {
        case 'm': case 'z': case 'l': case 'h': case 'v': case 'c':
        case 's': case 'q': case 't': case 'a': case 'r': return true;
        default: return false;
    }
}

inline bool isDigit(int code) { return code >= '0' && code <= '9'; }
inline bool isDigitStart(int code) { return isDigit(code) || code == '+' || code == '-' || code == '.'; }

struct Parse {
    const std::string& path;
    size_t index = 0;
    size_t max = 0;
    std::vector<PathSegment> result;
    double param = 0;
    bool err = false;
    size_t segmentStart = 0;
    std::vector<double> data;

    int at(size_t i) const { return i < max ? static_cast<unsigned char>(path[i]) : 0; }
    void skipSpaces() {
        while (index < max) {
            size_t length = 1;
            if (!jsSpace(codePointAt(path, index, length))) break;
            index += length;
        }
    }
};

inline void scanFlag(Parse& s) {
    const int ch = s.at(s.index);
    if (ch == '0' || ch == '1') {
        s.param = ch - '0';
        s.index++;
        return;
    }
    s.err = true;
}

inline void scanParam(Parse& s) {
    const size_t start = s.index;
    size_t index = start;
    bool hasCeiling = false, hasDecimal = false, hasDot = false;
    if (index >= s.max) {
        s.err = true;
        return;
    }
    int ch = s.at(index);
    if (ch == '+' || ch == '-') ch = s.at(++index);
    if (!isDigit(ch) && ch != '.') {
        s.err = true;
        return;
    }
    if (ch != '.') {
        const bool zeroFirst = ch == '0';
        ch = s.at(++index);
        if (zeroFirst && index < s.max && isDigit(ch)) {
            s.err = true;
            return;
        }
        while (index < s.max && isDigit(s.at(index))) {
            index++;
            hasCeiling = true;
        }
        ch = s.at(index);
    }
    if (ch == '.') {
        hasDot = true;
        index++;
        while (isDigit(s.at(index))) {
            index++;
            hasDecimal = true;
        }
        ch = s.at(index);
    }
    if (ch == 'e' || ch == 'E') {
        if (hasDot && !hasCeiling && !hasDecimal) {
            s.err = true;
            return;
        }
        ch = s.at(++index);
        if (ch == '+' || ch == '-') index++;
        if (index < s.max && isDigit(s.at(index))) {
            while (index < s.max && isDigit(s.at(index))) index++;
        } else {
            s.err = true;
            return;
        }
    }
    s.index = index;
    s.param = std::strtod(s.path.substr(start, index - start).c_str(), nullptr);
}

inline void finalizeSegment(Parse& s) {
    char cmd = s.path[s.segmentStart];
    char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(cmd)));
    std::vector<double> params = s.data;
    if (lower == 'm' && params.size() > 2) {
        s.result.push_back({cmd, {params[0], params[1]}});
        params.erase(params.begin(), params.begin() + 2);
        lower = 'l';
        cmd = cmd == 'm' ? 'l' : 'L';
    }
    if (lower == 'r') {
        s.result.push_back({cmd, params});
        return;
    }
    const size_t count = paramCount(lower);
    size_t at = 0;
    while (params.size() - at >= count) {
        s.result.push_back({cmd, std::vector<double>(params.begin() + at, params.begin() + at + count)});
        at += count;
        if (!count) break;
    }
}

inline void scanSegment(Parse& s) {
    s.segmentStart = s.index;
    const int code = s.at(s.index);
    const bool arc = (code | 0x20) == 'a';
    if (!isCommand(code)) {
        s.err = true;
        return;
    }
    const int need = paramCount(static_cast<char>(code | 0x20));
    s.index++;
    s.skipSpaces();
    s.data.clear();
    if (!need) {
        finalizeSegment(s);
        return;
    }
    bool comma = false;
    for (;;) {
        for (int i = need; i > 0; i--) {
            if (arc && (i == 3 || i == 4)) scanFlag(s);
            else scanParam(s);
            if (s.err) {
                finalizeSegment(s);
                return;
            }
            s.data.push_back(s.param);
            s.skipSpaces();
            comma = false;
            if (s.index < s.max && s.at(s.index) == ',') {
                s.index++;
                s.skipSpaces();
                comma = true;
            }
        }
        if (comma) continue;
        if (s.index >= s.max) break;
        if (!isDigitStart(s.at(s.index))) break;
    }
    finalizeSegment(s);
}

// segments of a path, or nothing when svgpath reports an error
inline std::optional<std::vector<PathSegment>> parsePath(const std::string& path, bool keepPrefix = false) {
    Parse s{path};
    s.max = path.size();
    s.skipSpaces();
    while (s.index < s.max && !s.err) scanSegment(s);
    if (s.err && !keepPrefix) return std::nullopt;
    if (!s.result.empty()) {
        if (s.result[0].cmd != 'm' && s.result[0].cmd != 'M') return std::nullopt;
        s.result[0].cmd = 'M';
    }
    return std::move(s.result);
}

// ------------------------------------------------ svgpath's iterate, abs, unshort, unarc

// the current point after a segment, as svgpath's iterate tracks it
inline void advance(const PathSegment& s, double& lastX, double& lastY, double& startX, double& startY) {
    const bool relative = std::islower(static_cast<unsigned char>(s.cmd));
    const auto param = [&](int i) { return i >= 0 && i < static_cast<int>(s.params.size()) ? s.params[i] : NAN; };
    switch (std::toupper(static_cast<unsigned char>(s.cmd))) {
        case 'M':
            lastX = param(0) + (relative ? lastX : 0);
            lastY = param(1) + (relative ? lastY : 0);
            startX = lastX;
            startY = lastY;
            return;
        case 'H': lastX = param(0) + (relative ? lastX : 0); return;
        case 'V': lastY = param(0) + (relative ? lastY : 0); return;
        case 'Z':
            lastX = startX;
            lastY = startY;
            return;
        default: {
            const int n = static_cast<int>(s.params.size());
            lastX = param(n - 2) + (relative ? lastX : 0);
            lastY = param(n - 1) + (relative ? lastY : 0);
        }
    }
}

inline void absolute(std::vector<PathSegment>& segments) {
    double x = 0, y = 0, sx = 0, sy = 0;
    for (auto& s : segments) {
        const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(s.cmd)));
        if (s.cmd != upper) {
            const char name = s.cmd;
            s.cmd = upper;
            if (name == 'v') s.params[0] += y;
            else if (name == 'a') {
                s.params[5] += x;
                s.params[6] += y;
            } else
                for (size_t i = 0; i < s.params.size(); ++i) s.params[i] += i % 2 ? y : x;
        }
        advance(s, x, y, sx, sy);
    }
}

inline void unshort(std::vector<PathSegment>& segments) {
    double x = 0, y = 0, sx = 0, sy = 0;
    for (size_t i = 0; i < segments.size(); ++i) {
        const PathSegment s = segments[i];
        if (i) {
            const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(s.cmd)));
            if (upper == 'T' || upper == 'S') {
                const bool relative = s.cmd != upper;
                const PathSegment& prev = segments[i - 1];
                const bool quad = upper == 'T';
                const char abs = quad ? 'Q' : 'C', rel = quad ? 'q' : 'c';
                const int cx = quad ? 0 : 2;
                double px = 0, py = 0;
                if (prev.cmd == abs) {
                    px = prev.params[cx] - x;
                    py = prev.params[cx + 1] - y;
                } else if (prev.cmd == rel) {
                    px = prev.params[cx] - prev.params[cx + 2];
                    py = prev.params[cx + 1] - prev.params[cx + 3];
                }
                double ccx = -px, ccy = -py;
                if (!relative) {
                    ccx += x;
                    ccy += y;
                }
                PathSegment next{relative ? rel : abs, {ccx, ccy}};
                next.params.insert(next.params.end(), s.params.begin(), s.params.end());
                segments[i] = next;
            }
        }
        advance(s, x, y, sx, sy);
    }
}

inline double unitVectorAngle(double ux, double uy, double vx, double vy) {
    const double sign = ux * vy - uy * vx < 0 ? -1 : 1;
    double dot = ux * vx + uy * vy;
    if (dot > 1.0) dot = 1.0;
    if (dot < -1.0) dot = -1.0;
    return sign * std::acos(dot);
}

// svgpath's a2c: an arc as cubic curves, each [x1 y1 c1x c1y c2x c2y x2 y2]
inline std::vector<std::array<double, 8>> arcToCubics(double x1, double y1, double x2, double y2, double fa,
                                               double fs, double rx, double ry, double phi) {
    const double sinPhi = std::sin(phi * kTau / 360), cosPhi = std::cos(phi * kTau / 360);
    const double x1p = cosPhi * (x1 - x2) / 2 + sinPhi * (y1 - y2) / 2;
    const double y1p = -sinPhi * (x1 - x2) / 2 + cosPhi * (y1 - y2) / 2;
    if (x1p == 0 && y1p == 0) return {};
    if (rx == 0 || ry == 0) return {};
    rx = std::abs(rx);
    ry = std::abs(ry);
    const double lambda = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry);
    if (lambda > 1) {
        rx *= std::sqrt(lambda);
        ry *= std::sqrt(lambda);
    }
    const double rxSq = rx * rx, rySq = ry * ry, x1pSq = x1p * x1p, y1pSq = y1p * y1p;
    double radicant = rxSq * rySq - rxSq * y1pSq - rySq * x1pSq;
    if (radicant < 0) radicant = 0;
    radicant /= rxSq * y1pSq + rySq * x1pSq;
    radicant = std::sqrt(radicant) * (fa == fs ? -1 : 1);
    const double cxp = radicant * rx / ry * y1p;
    const double cyp = radicant * -ry / rx * x1p;
    const double cx = cosPhi * cxp - sinPhi * cyp + (x1 + x2) / 2;
    const double cy = sinPhi * cxp + cosPhi * cyp + (y1 + y2) / 2;
    const double v1x = (x1p - cxp) / rx, v1y = (y1p - cyp) / ry;
    const double v2x = (-x1p - cxp) / rx, v2y = (-y1p - cyp) / ry;
    double theta1 = unitVectorAngle(1, 0, v1x, v1y);
    double delta = unitVectorAngle(v1x, v1y, v2x, v2y);
    if (fs == 0 && delta > 0) delta -= kTau;
    if (fs == 1 && delta < 0) delta += kTau;
    const double count = std::max(std::ceil(std::abs(delta) / (kTau / 4)), 1.0);
    delta /= count;
    std::vector<std::array<double, 8>> result;
    for (int i = 0; i < count; i++) {
        const double alpha = 4.0 / 3 * std::tan(delta / 4);
        const double ax = std::cos(theta1), ay = std::sin(theta1);
        const double bx = std::cos(theta1 + delta), by = std::sin(theta1 + delta);
        std::array<double, 8> curve{ax, ay, ax - ay * alpha, ay + ax * alpha, bx + by * alpha, by - bx * alpha, bx, by};
        for (int k = 0; k < 8; k += 2) {
            const double x = curve[k] * rx, y = curve[k + 1] * ry;
            curve[k] = cosPhi * x - sinPhi * y + cx;
            curve[k + 1] = sinPhi * x + cosPhi * y + cy;
        }
        result.push_back(curve);
        theta1 += delta;
    }
    return result;
}

inline void unarc(std::vector<PathSegment>& segments) {
    std::vector<PathSegment> out;
    double x = 0, y = 0, sx = 0, sy = 0;
    for (const auto& s : segments) {
        if (s.cmd == 'A' || s.cmd == 'a') {
            const double nextX = s.cmd == 'a' ? x + s.params[5] : s.params[5];
            const double nextY = s.cmd == 'a' ? y + s.params[6] : s.params[6];
            const auto curves = arcToCubics(x, y, nextX, nextY, s.params[3], s.params[4], s.params[0],
                                            s.params[1], s.params[2]);
            if (curves.empty()) out.push_back({s.cmd == 'a' ? 'l' : 'L', {s.params[5], s.params[6]}});
            for (const auto& c : curves) out.push_back({'C', {c[2], c[3], c[4], c[5], c[6], c[7]}});
        } else out.push_back(s);
        advance(s, x, y, sx, sy);
    }
    segments = std::move(out);
}
}
