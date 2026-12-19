#ifndef PEACH_PAINT_CONTINUOUS_SHAPE_H_
#define PEACH_PAINT_CONTINUOUS_SHAPE_H_

#include "include/core/SkM44.h"
#include "include/effects/SkRuntimeEffect.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace peach_uikit_glass {
inline float toHalf(float v) {
    const float a = std::fabs(v);
    if (a < 6.1e-5f) return 0.0f;
    uint32_t bits;
    std::memcpy(&bits, &a, sizeof(bits));
    bits = (bits + 0x00001000u) & 0xFFFFE000u;
    float r;
    std::memcpy(&r, &bits, sizeof(r));
    return v < 0.0f ? -r : r;
}

// the continuous-corner distance, its corner profile rounded to half
// precision as core animation's shader stores it
constexpr const char* kContinuousSdf = R"(
float toHalf(float v) {
  float a = abs(v);
  if (a < 6.1e-5) return 0;
  float e = floor(log2(a));
  if (exp2(e) > a) e -= 1;
  if (exp2(e + 1) <= a) e += 1;
  float s = exp2(10 - e);
  return sign(v) * floor(a * s + 0.5) / s;
}
)"
// how far each axis's corner blends toward a circular arc: zero while the
// side holds the full 1.528-radius run, one once the radius reaches half of it
R"(
float2 continuousCornerS(float2 halfSize, float radius) {
  return radius > 0 ? clamp(1.891557216644287 *
      (float2(1.5286649465560913) - halfSize / radius), 0, 1) : float2(1);
}
float3 continuousProfile(float2 p, float2 halfSize, float radius, float2 cornerS) {
  float2 ap = abs(p);
  float2 sg = float2(p.x < 0 ? -1 : 1, p.y < 0 ? -1 : 1);
  if (radius <= 0) {
    float2 dd = ap - halfSize;
    float2 n = dd.x > dd.y ? float2(1, 0) : float2(0, 1);
    return float3(max(dd.x, dd.y), n * sg);
  }
  float rs = radius * 1.5286649465560913;
  float rm = rs + (radius - rs) * max(cornerS.x, cornerS.y);
  float2 q = ap - halfSize + rm;
  float2 u = max(float2(0), (ap - halfSize + rs) / rs);
  float L = length(u);
  float mx = max(u.x, u.y);
  float t = mx == 0 ? 0 : clamp(min(u.x, u.y) / mx, 0, 1);
  float poly = (((-0.9260540008544922 * t + 3.1560099124908447) * t - 3.6412200927734375) * t + 1.268030047416687) * t + 0.2685309946537018;
  float f = (L + 1) - 1 / (1 - t * t * clamp(L, 0, 1) * poly);
  float g = length(max(float2(0), u * 1.5286649 - 0.528665)) * 0.6541655659675598 + 0.3458344340324402;
  float a = f + (g - f) * cornerS.x;
  float b = f + (g - f) * cornerS.y;
  float sgn = u.y > u.x ? 1 : -1;
  float w = clamp(0.5 - sgn + sgn * t, 0, 1);
  float d = min(max(q.x, q.y), 0) + rs * toHalf(a + (b - a) * w - 1);
  float2 mq = max(q, float2(0));
  float ln = length(mq);
  float2 n = ln > 0 ? mq / ln : (q.x > q.y ? float2(1, 0) : float2(0, 1));
  return float3(d, n * sg);
}
float3 continuousShapeSdf(float2 p, float2 halfSize, float radius) {
  return continuousProfile(p, halfSize, radius, continuousCornerS(halfSize, radius));
}
)";

// a popover card joined to its arrow: the continuous body and uikit's arrow
// path. arrowAt holds the arrow's base centre from the body centre and its
// outward direction; arrowShape its depth and, in w, the pinned corner.
// compile the same outline for software pixels and SkSL. the segment loops
// would otherwise run in the raster pipeline interpreter for every sample.
struct PopoverShape {
    using float2 = SkV2;
    using float4 = SkV4;
    struct float3 {
        float x, y, z;
        float3() = default;
        float3(float d, float nx, float ny) : x(d), y(nx), z(ny) {}
        float3(float d, float2 n) : float3(d, n.x, n.y) {}
    };
    static float dot(float2 a, float2 b) { return a.dot(b); }
    static float length(float2 v) { return v.length(); }
    static float abs(float a) { return std::abs(a); }
    static float2 abs(float2 v) { return {abs(v.x), abs(v.y)}; }
    static float min(float a, float b) { return std::min(a, b); }
    static float max(float a, float b) { return std::max(a, b); }
    static float2 max(float2 a, float2 b) { return {max(a.x, b.x), max(a.y, b.y)}; }
    static float clamp(float v, float lo, float hi) { return std::clamp(v, lo, hi); }
    static float mix(float a, float b, float t) { return a + (b - a) * t; }

#define PEACH_POPOVER_SDF(...) static constexpr const char* source = #__VA_ARGS__; __VA_ARGS__
PEACH_POPOVER_SDF(
float2 popoverSegment(float2 p, float2 a, float2 b) {
  float2 edge = b - a;
  return a + edge * clamp(dot(p - a, edge) / dot(edge, edge), 0.0, 1.0);
}
// half of uikit's 26pt popover arrow base, which the adjacent corners measure
// their gaps and pinned cubics from

const float kPopoverArrowHalfBase = 13.0;
// the margin uikit keeps between the arrow's base and the card's corner span:
// the base start sits at least this far inside the edge, and the adjacent
// corners' influence half-span is half the base plus half this

const float kPopoverArrowMargin = 6.0;
// the flank cubic's foot, 5.5pt outside the base point on the card edge

const float kPopoverArrowFoot = 18.5;
// points of the arrow outline's half, from the tip's peak outward: the tip
// cubic (both controls at the peak, endpoints peak plus (2,1)) from its middle
// to its end, then the flank, which meets the base point's cubic (both controls
// there) at the midpoint of the base point and the tip's end, down to the foot

float2 popoverArrowPoint(int i, float depth) {
  float2 peak = float2(0, depth);
  if (i <= 4) {
    float t = 0.5 + 0.125 * float(i);
    float s = 1 - t;
    return float2(-2, depth - 1) * (s * s * s) + peak * (3 * s * t) + float2(2, depth - 1) * (t * t * t);
  }
  float2 base = float2(kPopoverArrowHalfBase, 0);
  float s = float(i - 5) * 0.1;
  float r = 1 - s;
  return float2((kPopoverArrowHalfBase + 2) * 0.5, (depth - 1) * 0.5) * (r * r * r) + base * (3 * r * s) +
      float2(kPopoverArrowFoot, 0) * (s * s * s);
}
// uikit's pinned corner: one cubic from the arrow's base point, a along the
// arrow's edge, to b down the side, both controls at the corner. q measures
// inward from the corner along the edge and the side; body is the square
// body there, and the result's normal is in q's axes.

float3 popoverPinnedCorner(float2 q, float a, float b, float3 body, float2 bodyNormal) {
  if (a <= 0 || b <= 0) return float3(body.x, bodyNormal);
  float cu = pow(clamp(q.x / a, 0, 1), 1.0 / 3.0);
  float cv = pow(clamp(q.y / b, 0, 1), 1.0 / 3.0);
  float t = cu + cv > 0 ? cv / (cu + cv) : 0.5;
  for (int i = 0; i < 4; i++) {
    float s = 1 - t;
    float2 r = float2(a * s * s * s, b * t * t * t) - q;
    float2 d1 = float2(-3 * a * s * s, 3 * b * t * t);
    float2 d2 = float2(6 * a * s, 6 * b * t);
    t = clamp(t - dot(r, d1) / max(dot(d1, d1) + dot(r, d2), 1e-4), 0, 1);
  }
  float2 curve = float2(a * pow(1 - t, 3), b * t * t * t);
  float distance = length(q - curve);
  float2 normal = (q - curve) / max(distance, 1e-6);
  float2 edgePoint = max(q, float2(0, 0));
  bool insideBox = q.x >= 0 && q.y >= 0;
  // outside the curve but inside the square, or nearest the square's cut span

  if ((insideBox && q.x < a && q.y < b && cu + cv < 1) ||
      (!insideBox && edgePoint.x < a && edgePoint.y < b)) {
    return float3(distance, normal);
  }
  if (insideBox && distance < -body.x) return float3(-distance, -normal);
  return float3(body.x, bodyNormal);
}

// uikit's popover chrome is a CAShapeLayer path, not the layer shader above, so
// its corners are the path's cubics: one corner of radius r is a cubic into the
// arc's start, the arc as one cubic, and a cubic out to the run of 1.528665 r.
// s runs inward along the side the path arrives on, t along the side it leaves
// by, both from the corner; the arriving cubic starts d0 out on its side.
// RAN in the mounted iPhone 16 / iOS 27 dumps (docs/ios-continuous-corners.md).

float2 popoverCornerPoint(int i, float r, float d0) {
  if (i <= 8) {
    float t = float(i) / 8.0;
    float s = 1 - t;
    return float2(d0, 0) * (s * s * s) + float2(1.088492957618529 * r, 0) * (3 * s * s * t) +
        float2(0.8684069440630023 * r, 0) * (3 * s * t * t) + float2(0.6314937928309926, 0.07491138784701586) * r * (t * t * t);
  }
  if (i <= 14) {
    float t = float(i - 8) / 6.0;
    float s = 1 - t;
    return float2(0.6314937928309926, 0.07491138784701586) * r * (s * s * s) +
        float2(0.3728238266257469, 0.16905955604436976) * r * (3 * s * s * t) +
        float2(0.16905955604436976, 0.3728238266257469) * r * (3 * s * t * t) +
        float2(0.07491138784701586, 0.6314937928309926) * r * (t * t * t);
  }
  float t = float(i - 14) / 8.0;
  float s = 1 - t;
  return float2(0.07491138784701586, 0.6314937928309926) * r * (s * s * s) +
      float2(0, 0.8684069440630023) * r * (3 * s * s * t) + float2(0, 1.088492957618529) * r * (3 * s * t * t) +
      float2(0, 1.5286649847295826) * r * (t * t * t);
}
// signed distance and outward normal in (s, t) to the corner's outline and the
// straight sides beyond its two ends

float3 popoverCornerSdf(float2 st, float r, float d0) {
  float run = 1.5286649847295826 * r;
  if (st.x >= d0 && st.y >= run) return float3(-min(st.x, st.y), st.x < st.y ? float2(-1, 0) : float2(0, -1));
  if (st.x >= d0 && st.y <= st.x - 3) return float3(-st.y, 0, -1);
  if (st.y >= run && st.x <= st.y - 3) return float3(-st.x, -1, 0);
  float distance = 1e9;
  float2 closest = float2(0, 0);
  float side = 1;
  float2 previous = float2(1e4, 0);
  for (int i = 0; i < 24; i++) {
    float2 point = i == 23 ? float2(0, 1e4) : popoverCornerPoint(i, r, d0);
    float2 edge = point - previous;
    float2 onSegment = previous + edge * clamp(dot(st - previous, edge) / dot(edge, edge), 0.0, 1.0);
    float segmentDistance = length(st - onSegment);
    if (segmentDistance < distance) {
      distance = segmentDistance;
      closest = onSegment;
    }
    if (previous.y <= st.y && point.y > st.y) {
      float crossing = mix(previous.x, point.x, (st.y - previous.y) / (point.y - previous.y));
      side = st.x >= crossing ? -1.0 : 1.0;
    }
    previous = point;
  }
  return float3(side * distance, side * (st - closest) / max(distance, 1e-6));
}

float3 popoverShapeSdf(float2 p, float2 bodyHalf, float bodyRadius, float4 arrowAt,
                       float4 arrowShape) {
  float2 basePoint = float2(arrowAt.x, arrowAt.y);
  float2 outward = float2(arrowAt.z, arrowAt.w);
  // arrowShape.w names the corner uikit pins on the arrow's edge: 0 neither,
  // above zero its start (left or top) corner, below zero its end corner, with
  // abs(w) - 1 the arrow centre's distance from that corner before the tip
  // clamps inward, floored at zero.

  bool vertical = abs(outward.x) < 0.5;
  float2 alongAxis = vertical ? float2(1, 0) : float2(0, 1);
  float along = dot(p, alongAxis);
  float edgeHalf = dot(bodyHalf, alongAxis);
  float tipAlong = dot(basePoint, alongAxis);
  float cornerToTip = along < 0 ? edgeHalf + tipAlong : edgeHalf - tipAlong;
  bool pinned = along < 0 ? arrowShape.w > 0.5 : arrowShape.w < -0.5;
  float centreToCorner = abs(arrowShape.w) - 1;
  bool arrowSide = dot(p, outward) > 0;
  // uikit fits every corner's run to half the chrome's short side, arrow included,
  // by scaling the whole corner down; RAN in the mounted left, right, down and up dumps

  bodyRadius = min(bodyRadius, min(edgeHalf, dot(bodyHalf, abs(outward)) + arrowShape.x * 0.5) / 1.5286649847295826);
  // each corner beside the arrow caps its radius at its gap to the arrow's
  // influence span, half the base plus half the margin, over the continuous run per point

  float capped = clamp((cornerToTip - kPopoverArrowHalfBase - kPopoverArrowMargin * 0.5) / 1.5286649465560913, 0, bodyRadius);
  float cornerRadius = arrowSide ? (pinned ? 0.0 : capped) : bodyRadius;
  float3 body;
  // the path runs counter-clockwise: each corner arrives along the edge before
  // it and leaves along the next, so the top-left and bottom-right corners
  // arrive along a horizontal edge and the others down a vertical one. the one
  // arriving from the arrow's own edge starts at the arrow's foot. every other
  // corner starts a body radius out, and the top-left one a further arrow base
  // plus margin, the 26pt base and 6pt base-start margin of uikit's arrow

  float2 arriveAxis = p.x * p.y > 0 ? float2(1, 0) : float2(0, 1);
  bool fromArrow = arrowSide && dot(arriveAxis, alongAxis) > 0.5;
  float cornerStart = bodyRadius + (p.x < 0 && p.y < 0 ? 2.0 * kPopoverArrowHalfBase + kPopoverArrowMargin : 0.0);
  if (cornerRadius > 0) {
    float2 inner = bodyHalf - abs(p);
    float2 leaveAxis = float2(arriveAxis.y, arriveAxis.x);
    float2 inward = -float2(p.x < 0 ? -1 : 1, p.y < 0 ? -1 : 1);
    float3 corner = popoverCornerSdf(float2(dot(inner, arriveAxis), dot(inner, leaveAxis)), cornerRadius,
        fromArrow ? cornerToTip - kPopoverArrowFoot : cornerStart);
    body = float3(corner.x, (arriveAxis * corner.y + leaveAxis * corner.z) * inward);
  } else {
    float2 delta = abs(p) - bodyHalf;
    body = delta.x > delta.y ? float3(delta.x, p.x < 0 ? -1 : 1, 0)
                             : float3(delta.y, 0, p.y < 0 ? -1 : 1);
  }
  if (arrowSide && pinned) {
    // a pinned corner's side run starts where the unpinned corner would. the
    // one arriving from the arrow's edge runs its radius capped from the
    // unclamped centre

    float startSign = along < 0 ? -1.0 : 1.0;
    float2 q = float2(edgeHalf - abs(along), dot(bodyHalf, abs(outward)) - dot(p, outward));
    float2 uAxis = -startSign * alongAxis;
    float arrivalRun = clamp((centreToCorner - kPopoverArrowHalfBase - kPopoverArrowMargin * 0.5) / 1.5286649465560913, 0, bodyRadius);
    float3 corner = popoverPinnedCorner(q, cornerToTip - kPopoverArrowHalfBase, fromArrow ? arrivalRun : cornerStart,
        body, float2(dot(float2(body.y, body.z), uAxis), dot(float2(body.y, body.z), -outward)));
    body = float3(corner.x, uAxis * corner.y - outward * corner.z);
  }

  float2 tangent = float2(outward.y, -outward.x);
  float2 relative = p - basePoint;
  float u = dot(relative, tangent);
  float2 q = float2(abs(u), dot(relative, outward));
  float depth = arrowShape.x;

  // the card edge between the feet is internal to the joined surface.

  float2 bodyNormal = float2(body.y, body.z);
  float2 bodyClosest = p - body.x * bodyNormal;
  bool internalEdge = dot(bodyNormal, outward) > 0.9999 &&
      abs(dot(bodyClosest - basePoint, tangent)) < kPopoverArrowFoot;
  float lowerBound = max(max(q.x - kPopoverArrowFoot, q.y - depth), -q.y);
  if (!internalEdge && abs(body.x) <= lowerBound) return body;

  // uikit's outline, one half: the tip cubic from its peak, the line to the
  // flank's join and the flank cubic out to the foot. the outline falls
  // monotonically in q.x, so the segment holding q.x also gives the boundary.

  float distance = 1e9;
  float2 closest = float2(0, 0);
  float boundary = 0;
  float2 previous = popoverArrowPoint(0, depth);
  for (int i = 1; i < 16; i++) {
    float2 point = popoverArrowPoint(i, depth);
    float2 onSegment = popoverSegment(q, previous, point);
    float segmentDistance = length(q - onSegment);
    if (segmentDistance < distance) {
      closest = onSegment;
      distance = segmentDistance;
    }
    if (q.x >= previous.x && q.x <= point.x)
      boundary = mix(previous.y, point.y, (q.x - previous.x) / max(point.x - previous.x, 1e-6));
    previous = point;
  }
  if (!internalEdge && abs(body.x) <= distance) return body;

  bool inside = body.x <= 0 || (q.x < kPopoverArrowFoot && q.y >= 0 && q.y <= boundary);
  float side = inside ? -1.0 : 1.0;
  float2 normal = side * (q - closest) / max(distance, 1e-6);
  normal.x *= u < 0 ? -1.0 : 1.0;
  return float3(side * distance, tangent * normal.x + outward * normal.y);
}
)
#undef PEACH_POPOVER_SDF
};
constexpr const char* kPopoverShapeSdf = PopoverShape::source;

// layer fills take the profile of the nearer edge. coverage uses the
// distance differences between neighbouring lanes of a 2x2 pixel quad.
inline sk_sp<SkRuntimeEffect> continuousFillEffect() {
    static const auto effect = SkRuntimeEffect::MakeForShader(SkString(
        (std::string(R"(
uniform shader source;
uniform float2 center;
uniform float2 halfSize;
uniform float radius;
uniform float px;
)") + peach_uikit_glass::kContinuousSdf + R"(
float layerDistance(float2 q, float2 corners) {
    float2 inset = halfSize - abs(q);
    float weight = inset.x < inset.y ? corners.y : corners.x;
    return continuousProfile(q, halfSize, abs(radius), float2(weight)).x;
}
half4 main(float2 p) {
    float2 q = p - center;
    float2 edge = halfSize - abs(q);
    if (min(edge.x, edge.y) > abs(radius) * 0.5 + px) return source.eval(p);
    float2 corners = continuousCornerS(halfSize, abs(radius));
    float d = layerDistance(q, corners);
    float coverage = d < 0 ? 1 : 0;
    if (abs(d) < px) {
        float2 stepPx = (1 - 2 * mod(floor(p / px), 2)) * px;
        if (radius < 0) stepPx = clamp(q + stepPx, -halfSize, halfSize) - q;
        float dx = layerDistance(q + float2(stepPx.x, 0), corners) - d;
        float dy = layerDistance(q + float2(0, stepPx.y), corners) - d;
        coverage = clamp(0.5 - d / max(abs(dx) + abs(dy), 1e-4), 0, 1);
    }
    return source.eval(p) * coverage;
}
)").c_str())).effect;
    return effect;
}
}

#endif
