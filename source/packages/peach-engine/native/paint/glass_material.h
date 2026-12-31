#ifndef PEACH_PAINT_GLASS_MATERIAL_H_
#define PEACH_PAINT_GLASS_MATERIAL_H_

// the iOS 27 liquid glass material as core animation draws it
// (docs/ios-liquid-glass-pipeline.md): the backdrop capture on the texel grid,
// the variable-blur pyramid, the glassBackground fragment, and the tint and
// key-fill highlight layers composited through vibrantColorMatrix.
//
// javascript (src/engine/glass-material.ts) owns uikit's inputs for the shape
// and packs every uniform; this draws them. the capture's texel rect, the
// level rects, pyramid depth and motion quality selection are decided here.

#include "continuous_shape.h"
#include "../composite/glass_input.h"
#include "glass_motion.h"
#include "glass_cache_policy.h"
#include "glass.h"
#include "../scene_table.h"
#include "../fatal.h"

#include "include/core/SkBlender.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTileMode.h"
#include "include/effects/SkRuntimeEffect.h"

#include "surface_snapshot.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "raster_results.h"
#include "glass_material_raster.h"
#include "sdf_field.h"

namespace peach_uikit_glass {

// the packed input and its pyramid depth are shared with the render thread's glass program
using namespace peach_glass_input;

constexpr const char* kShapeUniforms = R"(
uniform float2 center;
uniform float2 halfSize;
uniform float radius;
uniform float px;
)";

// each member receives the same ordered field in canvas points. folded
// elements contribute to the outline but never claim a fragment.
constexpr const char* kGroupUniforms = R"(
uniform float groupCount;
uniform float groupSpacing;
uniform float groupOwner;
uniform float4 groupRect[9];
uniform float2 groupInfo[9];
)";
constexpr const char* kGroupSdf = R"(
const float sdfSlope = 1e6;
struct GroupSample { float3 sdf; bool owned; float tintEdge; };
GroupSample groupField(float2 p, bool tint) {
  float distance = 0;
  float2 gradient = float2(0);
  float nearest = 1e30;
  float owner = -1;
  bool localTint = false;
  for (int i = 0; i < 9; i++) {
    if (float(i) >= groupCount) break;
    float3 member = continuousShapeSdf(p - groupRect[i].xy, groupRect[i].zw,
                                      groupInfo[i].x);
    localTint = localTint || groupInfo[i].y < 0;
    if ((tint ? groupInfo[i].y == 0 : groupInfo[i].y <= 0) && member.x < nearest) {
      nearest = member.x;
      owner = float(i);
    }
    if (i == 0) {
      distance = member.x;
      gradient = member.yz;
    } else {
      float2 normal = gradient / max(length(gradient), 0.0001);
      float blend = groupSpacing * (1 - dot(normal, member.yz)) * 0.5;
      float t = clamp(0.5 + 0.5 * (member.x - distance) / max(blend, 0.0001), 0, 1);
      distance = mix(member.x, distance, t) - blend * t * (1 - t);
      gradient = mix(member.yz, gradient, t);
    }
  }
  float magnitude = max(length(gradient), 0.05);
  float3 sdf = float3(distance, gradient) / magnitude;
  GroupSample joint = GroupSample(sdf, owner == groupOwner, localTint ? nearest : sdf.x);
  return joint;
}
float3 shapeSdf(float2 p) {
  return groupField(p + center, false).sdf;
}
)";

constexpr const char* kPopoverUniforms = R"(
uniform float4 arrowBase;
uniform float4 arrowProfile;
)";


constexpr const char* kShapeSdf = R"(
const float sdfSlope = 2;
float3 shapeSdf(float2 p) {
  return continuousShapeSdf(p, halfSize, radius);
}
)";

// a card whose corners differ (a sheet's uikit corner configuration): each quadrant
// takes its own radius, and the field is the same along both axes whichever it takes
constexpr const char* kCornerUniforms = "uniform float4 cornerRadii;\n";
constexpr const char* kCornerSdf = R"(
const float sdfSlope = 2;
float3 shapeSdf(float2 p) {
  float2 pair = p.y < 0 ? cornerRadii.xy : cornerRadii.wz;
  return continuousShapeSdf(p, halfSize, p.x < 0 ? pair.x : pair.y);
}
)";

constexpr const char* kPopoverSdf = R"(
const float sdfSlope = 1e6;
float3 shapeSdf(float2 p) {
  return popoverShapeSdf(p, halfSize, radius, arrowBase, arrowProfile);
}
)";

// native casdfglassdisplacementeffect followed by displacement_map_lpf;
// ios 27 quartzcore metallib 5d59e4e26569, installed map 680648af8771.
// the source map stores signed rg and coverage b in rgba16float.
constexpr const char* kOuterWarpUniforms = R"(
uniform shader src;
uniform float2x2 toPoints;
uniform float2 toPointsB;
uniform float2x2 toDevice;
uniform float2 toDeviceB;
uniform float4 warp;
uniform float4 warpRotation;
)";
// background refraction preserves the captured backdrop outside the map.
// content displacement instead uses field coverage as its output mask.
constexpr const char* kBackdropWarpComposition = R"(
half4 compositeWarp(float2 p, float2 source, float coverage) {
  return mix(src.eval(p), src.eval(source), coverage);
}
)";
constexpr const char* kContentWarpComposition = R"(
half4 compositeWarp(float2 p, float2 source, float coverage) {
  return src.eval(source) * coverage;
}
)";

constexpr const char* kOuterWarpBody = R"(
half4 main(float2 p) {
  float2 point = toPoints * p + toPointsB;
  float2 q = point - center;
  float3 sdf = shapeSdf(q);
)"
  // native map 2de7b4d9da61, observer d89aa4835b11: fwidth is the
  // distance difference across the source map's 2x2 pixel quad.
R"(
  float2 extent = abs(toDevice[0]) * halfSize.x + abs(toDevice[1]) * halfSize.y;
  float2 mapOrigin = floor(toDevice * center + toDeviceB - extent);
  float2 pixel = p - mapOrigin;
  float2 quad = floor(pixel * 0.5) * 2;
  float2 lane = floor(pixel) - quad;
  float2 q00 = toPoints * (mapOrigin + quad + 0.5) + toPointsB - center;
  float2 stepX = toPoints * float2(1, 0);
  float2 stepY = toPoints * float2(0, 1);
  float d00 = shapeSdf(q00).x;
  float d10 = shapeSdf(q00 + stepX).x;
  float d01 = shapeSdf(q00 + stepY).x;
  float d11 = shapeSdf(q00 + stepX + stepY).x;
  float fw = max(abs(mix(d10 - d00, d11 - d01, lane.y)) +
                 abs(mix(d01 - d00, d11 - d10, lane.x)), 1e-4);
  float2 oval = float2(q.x, halfSize.x * q.y / halfSize.y);
  oval /= max(length(oval), 1e-6);
  float2 n = mix(sdf.yz, oval, warpRotation.z);
  n /= max(length(n), 1e-6);
  float e = sdf.x + warp.z;
  float inward = -e;
  float maskIn = inward - warp.w;
  float coverage = maskIn < -5 ? 0 : clamp(maskIn / fw + 0.5, 0, 1);
  if (coverage < 1.0 / 255.0) return compositeWarp(p, p, 0);
  float h = clamp(inward / warp.x, 0, 1);
  float flatProfile = h < 1 ? 0.7071067981719971 : 1;
  float fall = mix(flatProfile, sqrt(max(0, 1 - (1 - h) * (1 - h))), warp.y);
  float2 rotated = float2(n.x * warpRotation.x - n.y * warpRotation.y,
                          n.x * warpRotation.y + n.y * warpRotation.x);
  float2 field = rotated * (1 - fall) * clamp((e + warp.x) / fw + 0.5, 0, 1);
  field = float2(toHalf(field.x), toHalf(field.y));
  float2 source = toDevice * (point + warpRotation.w * field) + toDeviceB;
  return compositeWarp(p, source, toHalf(coverage));
}
)";

const std::string kOuterWarp = std::string(kOuterWarpUniforms) + kBackdropWarpComposition + kOuterWarpBody;

// a menu lens unions the source and destination morphs before filtering
// distance and normals. the gaussian pass runs on floating-point pixels.
inline sk_sp<SkRuntimeEffect> sampledSdfWarpEffect() {
    static const auto effect = SkRuntimeEffect::MakeForShader(SkString(
        (std::string(kShapeUniforms) + kContinuousSdf + kOuterWarpUniforms + kContentWarpComposition + R"(
uniform shader field;
float3 shapeSdf(float2 p) {
  half4 value = field.eval(toDevice * (p + center) + toDeviceB);
  if (value.a < 0.5) return float3(10000, 1, 0);
  float2 normal = float2(value.g, value.b);
  normal /= max(length(normal), 1e-6);
  return float3(value.r / value.a, normal);
}
)" + kOuterWarpBody).c_str())).effect;
    return effect;
}

// device pixels to the first texel level: four bilinear taps at plus and
// minus o device pixels around each texel centre
constexpr const char* kCapture = R"(
uniform shader src;
uniform float2 origin;
uniform float f;
uniform float o;
half4 main(float2 p) {
  float2 c = origin + p * f;
  return 0.25 * (src.eval(c + float2(-o, -o)) + src.eval(c + float2(o, -o)) + src.eval(c + float2(-o, o)) + src.eval(c + float2(o, o)));
}
)";

// variable_blur_downsample: one level from the one before it, 13 bilinear taps
// at source-texel offsets
constexpr const char* kDownsample = R"(
uniform shader src;
uniform float2 srcSize;
uniform float2 dstSize;
half4 main(float2 p) {
  float2 c = p / dstSize * srcSize;
  const float a = 1.9601;
  const float b = 3.9207;
  half4 s = 0.1055 * src.eval(c);
  s += 0.0902 * (src.eval(c + float2(a, 0)) + src.eval(c - float2(a, 0)) + src.eval(c + float2(0, a)) + src.eval(c - float2(0, a)));
  s += 0.0771 * (src.eval(c + float2(a, a)) + src.eval(c + float2(-a, a)) + src.eval(c + float2(a, -a)) + src.eval(c - float2(a, a)));
  s += 0.0564 * (src.eval(c + float2(b, 0)) + src.eval(c - float2(b, 0)) + src.eval(c + float2(0, b)) + src.eval(c - float2(0, b)));
  return s / 1.0003;
}
)";

// the glassBackground fragment. level0 is the captured backdrop at the
// filter's scale; the atlas holds the pyramid's further levels side by side,
// each sampled with its own clamp. lv[] is sized by kMaxLevels.
constexpr const char* kMaterialHead = R"(
uniform shader level0;
uniform shader atlas;
uniform float4 lv[12];
uniform float levels;
uniform float2x2 uvA;
uniform float2 uvB;
)";

constexpr const char* kMaterialUniforms = R"(
uniform float4 refr;
uniform float2 refrT;
uniform float refrOpacity;
uniform float4 blurAlpha;
uniform float4 blurDist;
uniform float blurRadius;
uniform float4 fill;
uniform float fillOn;
uniform float3 bleed;
uniform float3 bleedMix;
uniform float2 bleedDark;
uniform float3x3 faceM;
uniform float3 faceB;
uniform float faceOpacity;
uniform float maxLumaC;
uniform float3x3 bleedM;
uniform float3 bleedB;
uniform float4 shadow;
uniform float4 shadowCol;
uniform float4 ring;
uniform float ringMask;
uniform float4 kfh;
uniform float4 kfh2;
uniform float2 kfhFlags;
)";

constexpr const char* kScrimUniform = "uniform float4 scrim;\n";
constexpr const char* kApplyScrim = R"(
float4 applyScrim(float4 c) {
  return scrim.a > 0 ? scrim + c * (1 - scrim.a) : c;
}
)";
constexpr const char* kNoScrim = R"(
float4 applyScrim(float4 c) { return c; }
)";

constexpr const char* kPyramidSampling = R"(
float4 lvl(float i, float2 uv) {
  if (i < 0.5) return applyScrim(float4(level0.eval(uv * lv[0].zw)));
)"
  // sksl refuses a computed uniform index; a loop over the levels cost a tenth of the pass
R"(
  float4 r = i < 4 ? (i < 2 ? lv[1] : i < 3 ? lv[2] : lv[3])
           : i < 8 ? (i < 6 ? (i < 5 ? lv[4] : lv[5]) : (i < 7 ? lv[6] : lv[7]))
                   : (i < 10 ? (i < 9 ? lv[8] : lv[9]) : (i < 11 ? lv[10] : lv[11]));
  float2 c = uv * r.zw;
  float2 cov = normalizeEdges
      ? clamp(c + 0.5, 0, 1) * clamp(r.zw + 0.5 - c, 0, 1) : float2(1);
  return applyScrim(float4(atlas.eval(clamp(c, float2(0.5), r.zw - float2(0.5)) + r.xy))) * cov.x * cov.y;
}
float4 mip(float2 uv, float lod) {
  lod = clamp(lod, 0, levels - 1);
  float l0 = floor(lod);
  float f = lod - l0;
  float4 a = lvl(l0, uv);
  if (f <= 0) return a;
  return mix(a, lvl(min(l0 + 1, levels - 1), uv), f);
}
float lodOf(float r) { return max(0, log2(r < 2 ? r * 0.5 + 1 : r)); }
)";

constexpr const char* kMaterialBody = R"(
float3 straight(float4 c) { return c.rgb / max(c.a, 1e-6); }
float G(float x) {
  float t = clamp(x * 0.70710678 * 0.25 + 0.5, 0, 1) * 4 - 2;
  float t2 = t * t;
  float p = ((0.0029544830322265625 * t2 - 0.034454345703125) * t2 + 0.168212890625) * t2 - 0.560546875;
  return p * t + 0.5;
}
float disp(float amt, float invH, float d) {
  float s = clamp(-d * invH, 0, 1);
  return amt - clamp(sqrt(max((2 - s) * s, 0)), 0, 1) * amt;
}
float blurAt(float dd) {
  float acc = 0;
  for (int i = 0; i < 3; i++) {
    float den = blurDist[i + 1] - blurDist[i];
    float w = den != 0 ? clamp((dd - blurDist[i]) / den, 0, 1) : 0;
    acc += blurAlpha[i + 1] * w;
  }
  return (blurAlpha[0] - acc) * blurRadius;
}
float3 faceMatrix(float3 c) {
  if (maxLumaC > 0) {
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    float q = clamp(1 - l * maxLumaC, 0, 1);
    c = q * l + (q * c - q * l) * (1 + 0.3 * (1 - q));
  }
  return faceM * c + faceB;
}
half4 main(float2 p) {
  float3 s = shapeSdf(p - center);
  float d = s.x;
  float2 n = s.yz;
  float fw = (abs(n.x) + abs(n.y)) * px;
  float cov = clamp(0.5 - d / max(fw, 1e-4), 0, 1);
  float2 uv = uvA * p + uvB;
  float2 g = uvA * n;

  float hl = 0;
  if (kfh.z > 0) {
    float e = kfh2.y + d;
    float nd = -e;
    float hw = fw * 0.5;
    bool skip = kfhFlags.x > 0.5 ? e >= hw || cov >= 1 : e >= hw || kfh.z + hw <= nd;
    if (!skip) {
      float m;
      float k2;
      if (kfhFlags.x > 0.5) {
        m = 1;
        k2 = 1 - cov;
      } else {
        float ss = clamp(nd / kfh.z, 0, 1);
        m = (1 - ss != 0 ? 1 : 0) * 0.25 + 0.75 * (1 - ss);
        k2 = clamp((e + kfh.z) / fw + 0.5, 0, 1);
      }
      float w = m * k2 * clamp(nd / fw + 0.5, 0, 1);
      float invSp = 1 / max(1 - kfh.w, 1e-6);
      float t = dot(kfh.xy, n);
      float v1 = clamp((t - kfh.w) * invSp, 0, 1) * w;
      float v2 = clamp((-t - kfh.w) * invSp, 0, 1) * w;
      hl = v1 / max(kfh2.x * (1 - v1) + 1, 1e-6) + v2 / max(kfh2.x * (1 - v2) + 1, 1e-6);
    }
  }
)"
  // core animation offsets both shadows' lookups in y-up space, so in these
  // y-down points they sit below the shape
R"(
  float rg = 0;
  if (ring.w > 0 && d + sdfSlope * abs(ring.x) + max(ring.y, 0) > -2.83 * ring.z) {
    float inv = 1 / max(ring.z, 1e-6);
    float a1 = shapeSdf(p - center - float2(0, ring.x)).x * inv;
    float band = clamp(G(a1) - G(a1 + ring.y * inv), 0, 1);
    rg = ring.w * band * (1 + (cov - 1) * ringMask);
    rg = (cov > 0 || ringMask < 1) ? rg : 0;
  }
)"
  // the drop shadow is a gaussian of sigma ShadowRadius / sqrt 2; the ring keeps sigma R
R"(
  float sh = cov < 1 ? shadow.w * G(shapeSdf(p - center + float2(shadow.x, -shadow.y)).x * shadow.z * 1.41421356) : 0;
  if (cov <= 0 && sh < 1e-6 && hl < 1e-6 && rg < 1e-6) return half4(0);

  float3 face = float3(0);
  if (cov > 0) {
    float di = disp(refr.x, refr.y, d);
    face = straight(mip(uv + di * g, lodOf(blurAt(di + d))));
    if (fillOn > 0) {
      float lod = lodOf(fill.x);
      float2 o = lod * 0.25 / lv[0].zw;
      float3 bf = straight(0.5 * (mip(uv + o, lod) + mip(uv - o, lod)));
      float3 mixd = fill.y * max(face, bf) + fill.z * min(face, bf) + (1 - fill.y - fill.z) * face;
      face = mixd + (bf - mixd) * fill.w;
    }
    float wr = clamp((d - refrT.x) / (refrT.y - refrT.x), 0, 1) * refrOpacity;
    if (wr > 0) {
      float dout = disp(refr.z, refr.w, d);
      float3 s2 = mip(uv + dout * g, lodOf(blurAt(dout + d))).rgb;
      face = face + (s2 - face) * wr;
    }
    if (faceOpacity > 0) face = face + (faceMatrix(face) - face) * faceOpacity;
    if (bleedMix.z != 0) {
      float bden = bleedMix.y - bleedMix.x;
      float wb = bden != 0 ? clamp((d - bleedMix.x) / bden, 0, 1) : 0;
      float lum = clamp(dot(face, float3(0.2125, 0.7154, 0.0721)), 0, 1);
      float q = bleedDark.x * lum + bleedDark.y;
      q = q * q * wb;
      q = q * q * bleedMix.z;
      if (q != 0) {
        float db = disp(bleed.x, bleed.y, d);
        float3 bc = bleedM * straight(mip(uv + db * g, lodOf(bleed.z))) + bleedB;
        face = face + (bc - face) * q;
      }
    }
  }

  float4 shc = shadowCol * sh;
  float4 o = shc + (float4(face, 1) - shc) * cov;
  o = o * (1 - rg);
  o.a += rg;
  if (hl > 1e-6) {
    float a = o.a;
    float3 s0 = straight(lvl(0, uv));
    float3 s1 = s0;
    if (faceOpacity > 0) {
      float3 f2 = faceMatrix(s0);
      if (kfhFlags.y > 0.5) f2 = kfh2.z < 0 ? min(f2, s0) : max(f2, s0);
      s1 = s0 + (f2 - s0) * (faceOpacity * hl);
    }
    float inv = 1 - a;
    bool full = a >= 1;
    float3 c = full ? o.rgb : s1 * inv + o.rgb;
    float3 basec = full ? float3(0) : s0;
    float bias = kfh2.z * hl;
    float3 c2 = (bias * (3 - 2 * c) + 1) * c;
    float na = inv * hl * kfh2.w + a;
    o = float4(c2 - (1 - na) * basec, na);
  }
  return half4(o);
}
)";

// the tint layer's coverage: the gradient effect's alpha over distance (1 up
// to the edge, then a cubic-bezier ease to 0 at 10pt) inside the shape
// dilated by the fill offset
inline std::string tintShader(bool group = false) {
    std::string shader = R"(
uniform float fillOffset;
float bezier(float x) {
)"
  // cubic-bezier (0.60938, 0.00663) (0.47124, 0.99115): solve x(t), return y(t)
R"(
  float t = x;
  for (int i = 0; i < 8; i++) {
    float mt = 1 - t;
    float xt = 3 * mt * mt * t * 0.60938 + 3 * mt * t * t * 0.47124 + t * t * t;
    float dx = 3 * mt * mt * 0.60938 + 6 * mt * t * (0.47124 - 0.60938) + 3 * t * t * (1 - 0.47124);
    t = clamp(t - (xt - x) / max(dx, 1e-4), 0, 1);
  }
  float mt = 1 - t;
  return 3 * mt * mt * t * 0.00663 + 3 * mt * t * t * 0.99115 + t * t * t;
}
half4 main(float2 p) {
)";
    // only a change of tint introduces an inner edge.
    shader += group ? R"(
  GroupSample field = groupField(p, true);
  if (!field.owned) return half4(0);
  float3 s = field.sdf;
  float d = field.tintEdge;
)" : R"(
  float3 s = shapeSdf(p - center);
  float d = s.x;
)";
    return shader + R"(
  float fw = (abs(s.y) + abs(s.z)) * px;
  float ga = d <= 0 ? 1 : (d >= 10 ? 0 : 1 - bezier(d / 10));
  float k = ga * clamp(0.5 - (s.x + fillOffset) / max(fw, 1e-4), 0, 1);
)"
  // keep coverage below skia's source-alpha clamp; the blender restores it.
R"(
  return half4(k * 0.25);
}
)";
}

// sdf_diffuse_kf_highlight: key and fill bands with their diffuse copies
constexpr const char* kHighlight = R"(
uniform float2 dir;
uniform float4 heights;
uniform float4 spreads;
uniform float4 amounts;
uniform float curvature;
float band(float e, float fw, float h, float sc, float dd, float curv, float lin) {
  float s = clamp(e / h, 0, 1);
  float step = s < 1 ? 1 : 0;
  float prof = lin > 0.5 ? 1 - s : step + ((1 - s) - step) * curv;
  float aa = clamp(e / fw + 0.5, 0, 1) * clamp((h - e) / fw + 0.5, 0, 1);
  return prof * aa * clamp((dd - sc) / max(1 - sc, 1e-6), 0, 1);
}
float sch(float x, float b) { return x / max(1 + b - b * x, 1e-6); }
half4 main(float2 p) {
  float3 s = shapeSdf(p - center);
  float fw = (abs(s.y) + abs(s.z)) * px;
  float e = -s.x;
  if (e < -5 || e > max(max(heights.x, heights.y), max(heights.z, heights.w)) + fw * 0.5) return half4(0);
  float t = dot(dir, s.yz);
  float h = sch(band(e, fw, heights.x, spreads.x, t, curvature, 0), amounts.x)
    + sch(band(e, fw, heights.z, spreads.z, t, 0, 1), amounts.y)
    + sch(band(e, fw, heights.y, spreads.y, -t, curvature, 0), amounts.z)
    + sch(band(e, fw, heights.w, spreads.w, -t, 0, 1), amounts.w);
)"
  // four bands can sum above one. preserve ca's intensity through skia's
  // source-alpha clamp by encoding it at quarter scale for the blender.
R"(
  return half4(max(h, 0) * 0.25);
}
)";

// vibrantColorMatrix composited source-over, with the layer's alpha as src.a
constexpr const char* kVibrant = R"(
uniform float3x3 m;
uniform float3 bias;
uniform float4 alphaRow;
uniform float alphaBias;
uniform float clampRgb;
half4 main(half4 src, half4 dst) {
  float4 dd = float4(dst);
  float3 u = dd.a > 0 ? dd.rgb / dd.a : float3(0);
  float3 v = m * u + bias;
  v = mix(v, clamp(v, 0, 1), clampRgb);
  float va = clamp(dot(alphaRow, float4(u, dd.a)) + alphaBias, 0, 1);
  float4 vv = float4(v * va, va) * (4 * float(src.a));
  return half4(vv + (1 - vv.a) * dd);
}
)";

constexpr const char* kFusedUniforms = R"(
uniform float3 bgMap;
uniform float4 matRect;
uniform float4 layerRect;
uniform float tintOn;
uniform float tintFillOffset;
uniform float3x3 tintM;
uniform float3 tintBias;
uniform float4 tintAlphaRow;
uniform float tintAlphaBias;
uniform float tintClampRgb;
uniform float hlOn;
uniform float2 hlDir;
uniform float4 hlHeights;
uniform float4 hlSpreads;
uniform float4 hlAmounts;
uniform float hlCurvature;
uniform float3x3 hlM;
uniform float3 hlBias;
uniform float4 hlAlphaRow;
uniform float hlAlphaBias;
uniform float hlClampRgb;
uniform float4 scrim;
uniform float2 bgMax;
)";

// glassBackground fused with its tint and key-fill highlight vibrant layers.
// samples `backdrop` only where the glass face is not opaque (aa rim and
// light-mode dilated tint), avoiding destination-read copies in graphite.
constexpr const char* kFusedMaterialBody = R"(
uniform shader backdrop;
float3 straight(float4 c) { return c.rgb / max(c.a, 1e-6); }
float G(float x) {
  float t = clamp(x * 0.70710678 * 0.25 + 0.5, 0, 1) * 4 - 2;
  float t2 = t * t;
  float p = ((0.0029544830322265625 * t2 - 0.034454345703125) * t2 + 0.168212890625) * t2 - 0.560546875;
  return p * t + 0.5;
}
float disp(float amt, float invH, float d) {
  float s = clamp(-d * invH, 0, 1);
  return amt - clamp(sqrt(max((2 - s) * s, 0)), 0, 1) * amt;
}
float blurAt(float dd) {
  float acc = 0;
  for (int i = 0; i < 3; i++) {
    float den = blurDist[i + 1] - blurDist[i];
    float w = den != 0 ? clamp((dd - blurDist[i]) / den, 0, 1) : 0;
    acc += blurAlpha[i + 1] * w;
  }
  return (blurAlpha[0] - acc) * blurRadius;
}
float3 faceMatrix(float3 c) {
  if (maxLumaC > 0) {
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    float q = clamp(1 - l * maxLumaC, 0, 1);
    c = q * l + (q * c - q * l) * (1 + 0.3 * (1 - q));
  }
  return faceM * c + faceB;
}
float tintBezier(float x) {
  float t = x;
  for (int i = 0; i < 8; i++) {
    float mt = 1 - t;
    float xt = 3 * mt * mt * t * 0.60938 + 3 * mt * t * t * 0.47124 + t * t * t;
    float dx = 3 * mt * mt * 0.60938 + 6 * mt * t * (0.47124 - 0.60938) + 3 * t * t * (1 - 0.47124);
    t = clamp(t - (xt - x) / max(dx, 1e-4), 0, 1);
  }
  float mt = 1 - t;
  return 3 * mt * mt * t * 0.00663 + 3 * mt * t * t * 0.99115 + t * t * t;
}
float hlBand(float e, float fw, float h, float sc, float dd, float curv, float lin) {
  float s = clamp(e / h, 0, 1);
  float step = s < 1 ? 1 : 0;
  float prof = lin > 0.5 ? 1 - s : step + ((1 - s) - step) * curv;
  float aa = clamp(e / fw + 0.5, 0, 1) * clamp((h - e) / fw + 0.5, 0, 1);
  return prof * aa * clamp((dd - sc) / max(1 - sc, 1e-6), 0, 1);
}
float hlSch(float x, float b) { return x / max(1 + b - b * x, 1e-6); }
float4 vibrantColor(float4 dd, float k, float3x3 m, float3 bias, float4 alphaRow, float alphaBias, float clampRgb) {
  float3 u = dd.a > 0 ? dd.rgb / dd.a : float3(0);
  float3 v = m * u + bias;
  v = mix(v, clamp(v, 0, 1), clampRgb);
  float va = clamp(dot(alphaRow, float4(u, dd.a)) + alphaBias, 0, 1);
  return float4(v * va, va) * k;
}
half4 main(float2 p) {
  float3 s = shapeSdf(p - center);
  float d = s.x;
  float2 n = s.yz;
  float fw = (abs(n.x) + abs(n.y)) * px;
  float2 uv = uvA * p + uvB;
  bool inMat = p.x >= matRect.x && p.y >= matRect.y && p.x <= matRect.z && p.y <= matRect.w;
  bool inLayer = p.x >= layerRect.x && p.y >= layerRect.y && p.x <= layerRect.z && p.y <= layerRect.w;
  float kt = 0;
  if (tintOn > 0.5 && inLayer) {
    float ga = d <= 0 ? 1 : (d >= 10 ? 0 : 1 - tintBezier(d / 10));
    kt = ga * clamp(0.5 - (d + tintFillOffset) / max(fw, 1e-4), 0, 1);
  }
  float kh = 0;
  if (hlOn > 0.5 && inLayer) {
    float e = -d;
    if (e >= -5 && e <= max(max(hlHeights.x, hlHeights.y), max(hlHeights.z, hlHeights.w)) + fw * 0.5) {
      float t = dot(hlDir, n);
      float h = hlSch(hlBand(e, fw, hlHeights.x, hlSpreads.x, t, hlCurvature, 0), hlAmounts.x)
        + hlSch(hlBand(e, fw, hlHeights.z, hlSpreads.z, t, 0, 1), hlAmounts.y)
        + hlSch(hlBand(e, fw, hlHeights.y, hlSpreads.y, -t, hlCurvature, 0), hlAmounts.z)
        + hlSch(hlBand(e, fw, hlHeights.w, hlSpreads.w, -t, 0, 1), hlAmounts.w);
      kh = min(max(h, 0), 4);
    }
  }
  float4 o = float4(0);
  if (inMat) {
    float cov = clamp(0.5 - d / max(fw, 1e-4), 0, 1);
    float2 g = uvA * n;
    float hl = 0;
    if (kfh.z > 0) {
      float e = kfh2.y + d;
      float nd = -e;
      float hw = fw * 0.5;
      bool skip = kfhFlags.x > 0.5 ? e >= hw || cov >= 1 : e >= hw || kfh.z + hw <= nd;
      if (!skip) {
        float m;
        float k2;
        if (kfhFlags.x > 0.5) {
          m = 1;
          k2 = 1 - cov;
        } else {
          float ss = clamp(nd / kfh.z, 0, 1);
          m = (1 - ss != 0 ? 1 : 0) * 0.25 + 0.75 * (1 - ss);
          k2 = clamp((e + kfh.z) / fw + 0.5, 0, 1);
        }
        float w = m * k2 * clamp(nd / fw + 0.5, 0, 1);
        float invSp = 1 / max(1 - kfh.w, 1e-6);
        float t = dot(kfh.xy, n);
        float v1 = clamp((t - kfh.w) * invSp, 0, 1) * w;
        float v2 = clamp((-t - kfh.w) * invSp, 0, 1) * w;
        hl = v1 / max(kfh2.x * (1 - v1) + 1, 1e-6) + v2 / max(kfh2.x * (1 - v2) + 1, 1e-6);
      }
    }
    float rg = 0;
    if (ring.w > 0 && d + sdfSlope * abs(ring.x) + max(ring.y, 0) > -2.83 * ring.z) {
      float inv = 1 / max(ring.z, 1e-6);
      float a1 = shapeSdf(p - center - float2(0, ring.x)).x * inv;
      float band = clamp(G(a1) - G(a1 + ring.y * inv), 0, 1);
      rg = ring.w * band * (1 + (cov - 1) * ringMask);
      rg = (cov > 0 || ringMask < 1) ? rg : 0;
    }
    float sh = cov < 1 ? shadow.w * G(shapeSdf(p - center + float2(shadow.x, -shadow.y)).x * shadow.z * 1.41421356) : 0;
    if (cov <= 0 && sh < 1e-6 && hl < 1e-6 && rg < 1e-6 && kt <= 0 && kh <= 0) return half4(0);
    if (cov > 0 || sh >= 1e-6 || hl >= 1e-6 || rg >= 1e-6) {
      float3 face = float3(0);
      if (cov > 0) {
        float di = disp(refr.x, refr.y, d);
        face = straight(mip(uv + di * g, lodOf(blurAt(di + d))));
        if (fillOn > 0) {
          float lod = lodOf(fill.x);
          float2 offs = lod * 0.25 / lv[0].zw;
          float3 bf = straight(0.5 * (mip(uv + offs, lod) + mip(uv - offs, lod)));
          float3 mixd = fill.y * max(face, bf) + fill.z * min(face, bf) + (1 - fill.y - fill.z) * face;
          face = mixd + (bf - mixd) * fill.w;
        }
        float wr = clamp((d - refrT.x) / (refrT.y - refrT.x), 0, 1) * refrOpacity;
        if (wr > 0) {
          float dout = disp(refr.z, refr.w, d);
          float3 s2 = mip(uv + dout * g, lodOf(blurAt(dout + d))).rgb;
          face = face + (s2 - face) * wr;
        }
        if (faceOpacity > 0) face = face + (faceMatrix(face) - face) * faceOpacity;
        if (bleedMix.z != 0) {
          float bden = bleedMix.y - bleedMix.x;
          float wb = bden != 0 ? clamp((d - bleedMix.x) / bden, 0, 1) : 0;
          float lum = clamp(dot(face, float3(0.2125, 0.7154, 0.0721)), 0, 1);
          float q = bleedDark.x * lum + bleedDark.y;
          q = q * q * wb;
          q = q * q * bleedMix.z;
          if (q != 0) {
            float db = disp(bleed.x, bleed.y, d);
            float3 bc = bleedM * straight(mip(uv + db * g, lodOf(bleed.z))) + bleedB;
            face = face + (bc - face) * q;
          }
        }
      }
      float4 shc = shadowCol * sh;
      o = shc + (float4(face, 1) - shc) * cov;
      o = o * (1 - rg);
      o.a += rg;
      if (hl > 1e-6) {
        float a = o.a;
        float3 s0 = straight(lvl(0, uv));
        float3 s1 = s0;
        if (faceOpacity > 0) {
          float3 f2 = faceMatrix(s0);
          if (kfhFlags.y > 0.5) f2 = kfh2.z < 0 ? min(f2, s0) : max(f2, s0);
          s1 = s0 + (f2 - s0) * (faceOpacity * hl);
        }
        float inv = 1 - a;
        bool full = a >= 1;
        float3 c = full ? o.rgb : s1 * inv + o.rgb;
        float3 basec = full ? float3(0) : s0;
        float bias = kfh2.z * hl;
        float3 c2 = (bias * (3 - 2 * c) + 1) * c;
        float na = inv * hl * kfh2.w + a;
        o = float4(c2 - (1 - na) * basec, na);
      }
    }
  } else if (kt <= 0 && kh <= 0) {
    return half4(0);
  }
  if (kt > 0 || kh > 0) {
    // preserve the rgba8 material layer before the fused vibrant passes.
    o = floor(clamp(o, 0, 1) * 255 + 0.5) / 255;
    float2 bgCoord = clamp(uv * lv[0].zw * bgMap.z + bgMap.xy, float2(0.5), bgMax);
    float4 bg = o.a < 1 ? applyScrim(float4(backdrop.eval(bgCoord))) : float4(0);
    float4 dst = o.a < 1 ? clamp(o + (1 - o.a) * bg, 0, 1) : o;
    if (kt > 0) {
      float4 vt = vibrantColor(dst, kt, tintM, tintBias, tintAlphaRow, tintAlphaBias, tintClampRgb);
      dst = clamp(vt + (1 - vt.a) * dst, 0, 1);
      o = o.a >= 1 ? dst : vt + (1 - vt.a) * o;
    }
    if (kh > 0) {
      float4 vh = vibrantColor(dst, kh, hlM, hlBias, hlAlphaRow, hlAlphaBias, hlClampRgb);
      o = o.a >= 1 ? vh + (1 - vh.a) * dst : vh + (1 - vh.a) * o;
    }
  }
  return half4(o);
}
)";

constexpr const char* kVariableBlurUniforms = R"(
uniform float2 maskOriginHeight;
uniform float radius;
uniform float fillRadius;
uniform float3 fillOpacity;
uniform float plateOpacity;
uniform float3 plateColor;
uniform float cm[20];
uniform shader maskImage;
)";

constexpr const char* kVariableBlurBody = R"(
float4 blur(float2 uv, float r) {
  float lod = lodOf(r);
  float2 o = lod * 0.25 / lv[0].zw;
  return 0.25 * (mip(uv + o, lod) + mip(uv - o, lod) +
                 mip(uv + float2(o.x, -o.y), lod) + mip(uv + float2(-o.x, o.y), lod));
}
half4 main(float2 p) {
  float j = clamp((p.y - maskOriginHeight.x) / maskOriginHeight.y * 384 - 0.5, 0, 383);
  float2 m = maskImage.eval(float2(0.5, j + 0.5)).rg;
  float r = radius * m.x;
  float2 uv = uvA * p + uvB;
  float4 base = blur(uv, r);
  float3 c = base.rgb / max(base.a, 1e-6);
  float lod = lodOf(fillRadius);
  float2 o = lod * 0.25 / lv[0].zw;
  float4 filled = 0.5 * (mip(uv + o, lod) + mip(uv - o, lod));
  float3 f = filled.rgb / max(filled.a, 1e-6);
  float3 fo = fillOpacity * m.y;
  float3 mixed = fo.x * min(c, f) + fo.y * max(c, f) +
                 (1 - fo.x - fo.y) * c;
  c = mix(mixed, f, fo.z);
  c = mix(c, plateColor, plateOpacity);
  float4 v = float4(c, 1);
  return half4(clamp(float4(dot(v, float4(cm[0], cm[1], cm[2], cm[3])) + cm[4],
                           dot(v, float4(cm[5], cm[6], cm[7], cm[8])) + cm[9],
                           dot(v, float4(cm[10], cm[11], cm[12], cm[13])) + cm[14],
                           dot(v, float4(cm[15], cm[16], cm[17], cm[18])) + cm[19]), 0, 1));
}
)";

// flat interior of a large rounded or four-corner glass card, deep enough
// inside that coverage is 1 and refraction, bleed, ring, shadow and edge
// highlights are all zero. skips continuousShapeSdf, toHalf, backdrop read
// and all rim branches while keeping exact box distance for blurAt(d).
constexpr const char* kFlatInteriorUniforms = R"(
uniform float2 center;
uniform float2 halfSize;
uniform float4 blurAlpha;
uniform float4 blurDist;
uniform float blurRadius;
uniform float4 fill;
uniform float fillOn;
uniform float4 fillR0;
uniform float4 fillR1;
uniform float4 fillParams;
uniform float3x3 faceM;
uniform float3 faceB;
uniform float faceOpacity;
uniform float maxLumaC;
uniform float tintOn;
uniform float3x3 tintM;
uniform float3 tintBias;
uniform float4 tintAlphaRow;
uniform float tintAlphaBias;
uniform float tintClampRgb;
uniform float4 scrim;
)";

constexpr const char* kFlatInteriorBody = R"(
float3 straight(float4 c) { return c.rgb / max(c.a, 1e-6); }
float blurAt(float dd) {
  float acc = 0;
  for (int i = 0; i < 3; i++) {
    float den = blurDist[i + 1] - blurDist[i];
    float w = den != 0 ? clamp((dd - blurDist[i]) / den, 0, 1) : 0;
    acc += blurAlpha[i + 1] * w;
  }
  return (blurAlpha[0] - acc) * blurRadius;
}
float4 fillRectSample(float4 r, float isZero, float2 uv) {
  if (isZero > 0.5) return applyScrim(float4(level0.eval(uv * r.zw)));
  float2 c = uv * r.zw;
  return applyScrim(float4(atlas.eval(clamp(c, float2(0.5), r.zw - float2(0.5)) + r.xy)));
}
float4 fillMip(float2 uv) {
  float4 a = fillRectSample(fillR0, fillParams.x, uv);
  if (fillParams.y <= 0) return a;
  return mix(a, fillRectSample(fillR1, 0, uv), fillParams.y);
}
float3 faceMatrix(float3 c) {
  if (maxLumaC > 0) {
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    float q = clamp(1 - l * maxLumaC, 0, 1);
    c = q * l + (q * c - q * l) * (1 + 0.3 * (1 - q));
  }
  return faceM * c + faceB;
}
float4 vibrantColor(float4 dd, float3x3 m, float3 bias, float4 alphaRow, float alphaBias, float clampRgb) {
  float3 u = dd.rgb;
  float3 v = m * u + bias;
  v = mix(v, clamp(v, 0, 1), clampRgb);
  float va = clamp(dot(alphaRow, float4(u, 1)) + alphaBias, 0, 1);
  return float4(v * va, va);
}
half4 main(float2 p) {
  float2 ap = abs(p - center);
  float d = max(ap.x - halfSize.x, ap.y - halfSize.y);
  float2 uv = uvA * p + uvB;
  float3 face = straight(mip(uv, lodOf(blurAt(d))));
  if (fillOn > 0) {
    float2 offs = fillParams.zw;
    float3 bf = straight(0.5 * (fillMip(uv + offs) + fillMip(uv - offs)));
    float3 mixd = fill.y * max(face, bf) + fill.z * min(face, bf) + (1 - fill.y - fill.z) * face;
    face = mixd + (bf - mixd) * fill.w;
  }
  if (faceOpacity > 0) face = face + (faceMatrix(face) - face) * faceOpacity;
  float4 o = float4(face, 1);
  if (tintOn > 0.5) {
    o = floor(clamp(o, 0, 1) * 255 + 0.5) / 255;
    float4 vt = vibrantColor(o, tintM, tintBias, tintAlphaRow, tintAlphaBias, tintClampRgb);
    o = clamp(vt + (1 - vt.a) * o, 0, 1);
  }
  return half4(o);
}
)";

// the flex interaction's big glow composites over the whole platter.
constexpr const char* kInteractionGlow = R"(
uniform float opacity;
half4 main(float2 p) {
  float3 s = shapeSdf(p - center);
  float fw = max((abs(s.y) + abs(s.z)) * px, 1e-4);
  float coverage = clamp(0.5 - s.x / fw, 0, 1);
  return half4(coverage * opacity * 0.25);
}
)";

struct MaterialOffsets {
    int uvA = -1, uvB = -1, center = -1, halfSize = -1, radius = -1, px = -1, cornerRadii = -1;
    int blurAlpha = -1, blurDist = -1, blurRadius = -1;
    int refr = -1, refrT = -1, refrOpacity = -1;
    int fillOn = -1, fill = -1, bleed = -1, bleedMix = -1;
    int faceM = -1, faceB = -1, faceOpacity = -1, maxLumaC = -1;
    int shadow = -1, ring = -1, kfh = -1, kfh2 = -1, kfhFlags = -1;
    int groupCount = -1, groupSpacing = -1, groupRect = -1, groupInfo = -1;
#if PEACH_CPU_GLASS_RASTER
    raster_eval::MaterialLayout raster;
#endif
};

struct Effects {
    sk_sp<SkRuntimeEffect> capture;
    sk_sp<SkRuntimeEffect> outerWarp;
    sk_sp<SkRuntimeEffect> downsample;
    sk_sp<SkRuntimeEffect> material;
    sk_sp<SkRuntimeEffect> tint;
    sk_sp<SkRuntimeEffect> highlight;
    sk_sp<SkRuntimeEffect> vibrant;
    sk_sp<SkRuntimeEffect> variableBlur;
    sk_sp<SkRuntimeEffect> interactionGlow;
    sk_sp<SkRuntimeEffect> fusedMaterial;
    MaterialOffsets offsets;
};

inline MaterialOffsets buildMaterialOffsets(const SkRuntimeEffect* material) {
    MaterialOffsets o;
    if (!material) return o;
    const auto off = [&](const char* name) {
        const auto* u = material->findUniform(name);
        return u ? static_cast<int>(u->offset / sizeof(float)) : -1;
    };
    o.uvA = off("uvA");
    o.uvB = off("uvB");
    o.center = off("center");
    o.halfSize = off("halfSize");
    o.radius = off("radius");
    o.px = off("px");
    o.cornerRadii = off("cornerRadii");
    o.blurAlpha = off("blurAlpha");
    o.blurDist = off("blurDist");
    o.blurRadius = off("blurRadius");
    o.refr = off("refr");
    o.refrT = off("refrT");
    o.refrOpacity = off("refrOpacity");
    o.fillOn = off("fillOn");
    o.fill = off("fill");
    o.bleed = off("bleed");
    o.bleedMix = off("bleedMix");
    o.faceM = off("faceM");
    o.faceB = off("faceB");
    o.faceOpacity = off("faceOpacity");
    o.maxLumaC = off("maxLumaC");
    o.shadow = off("shadow");
    o.ring = off("ring");
    o.kfh = off("kfh");
    o.kfh2 = off("kfh2");
    o.kfhFlags = off("kfhFlags");
    o.groupCount = off("groupCount");
    o.groupSpacing = off("groupSpacing");
    o.groupRect = off("groupRect");
    o.groupInfo = off("groupInfo");
#if PEACH_CPU_GLASS_RASTER
    o.raster.uvA = o.uvA;
    o.raster.uvB = o.uvB;
    o.raster.center = o.center;
    o.raster.halfSize = o.halfSize;
    o.raster.radius = o.radius;
    o.raster.px = o.px;
    o.raster.arrowBase = off("arrowBase");
    o.raster.arrowProfile = off("arrowProfile");
    o.raster.cornerRadii = o.cornerRadii;
    o.raster.groupCount = o.groupCount;
    o.raster.groupSpacing = o.groupSpacing;
    o.raster.groupOwner = off("groupOwner");
    o.raster.groupRect = o.groupRect;
    o.raster.groupInfo = o.groupInfo;
    o.raster.refr = o.refr;
    o.raster.refrT = o.refrT;
    o.raster.refrOpacity = o.refrOpacity;
    o.raster.blurAlpha = o.blurAlpha;
    o.raster.blurDist = o.blurDist;
    o.raster.blurRadius = o.blurRadius;
    o.raster.fill = o.fill;
    o.raster.fillOn = o.fillOn;
    o.raster.bleed = o.bleed;
    o.raster.bleedMix = o.bleedMix;
    o.raster.bleedDark = off("bleedDark");
    o.raster.faceM = o.faceM;
    o.raster.faceB = o.faceB;
    o.raster.faceOpacity = o.faceOpacity;
    o.raster.maxLumaC = o.maxLumaC;
    o.raster.bleedM = off("bleedM");
    o.raster.bleedB = off("bleedB");
    o.raster.shadow = o.shadow;
    o.raster.shadowCol = off("shadowCol");
    o.raster.ring = o.ring;
    o.raster.ringMask = off("ringMask");
    o.raster.kfh = o.kfh;
    o.raster.kfh2 = o.kfh2;
    o.raster.kfhFlags = o.kfhFlags;
#endif
    return o;
}

inline sk_sp<SkRuntimeEffect> compile(const std::string& sksl, bool blender) {
    auto [made, error] = blender ? SkRuntimeEffect::MakeForBlender(SkString(sksl.c_str()))
                                 : SkRuntimeEffect::MakeForShader(SkString(sksl.c_str()));
    if (!made) SkDebugf("peach: a glass material effect did not compile: %s\n", error.c_str());
    return made;
}

inline sk_sp<SkRuntimeEffect> flatInteriorEffect() {
    static const sk_sp<SkRuntimeEffect> compiled = compile(
            std::string(kMaterialHead) + kFlatInteriorUniforms +
                    "const bool normalizeEdges = false;\n" + kApplyScrim + kPyramidSampling +
                    kFlatInteriorBody,
            false);
    return compiled;
}

inline const Effects& effects() {
    static const Effects compiled = [] {
        const std::string shape =
                std::string(kShapeUniforms) + kCornerUniforms + kContinuousSdf + kCornerSdf;
        Effects fx{
                compile(kCapture, false),
                compile(shape + kOuterWarp, false),
                compile(kDownsample, false),
                compile(std::string(kMaterialHead) + kShapeUniforms + kCornerUniforms +
                                kMaterialUniforms + kScrimUniform + kContinuousSdf + kCornerSdf +
                                "const bool normalizeEdges = false;\n" + kApplyScrim +
                                kPyramidSampling + kMaterialBody,
                        false),
                compile(shape + tintShader(), false),
                compile(shape + kHighlight, false),
                compile(kVibrant, true),
                compile(std::string(kMaterialHead) + kVariableBlurUniforms +
                                "const bool normalizeEdges = true;\n" + kNoScrim +
                                kPyramidSampling + kVariableBlurBody,
                        false),
                compile(shape + kInteractionGlow, false),
                compile(std::string(kMaterialHead) + kShapeUniforms + kCornerUniforms +
                                kMaterialUniforms + kFusedUniforms + kContinuousSdf + kCornerSdf +
                                "const bool normalizeEdges = false;\n" + kApplyScrim +
                                kPyramidSampling + kFusedMaterialBody,
                        false),
                {},
        };
        fx.offsets = buildMaterialOffsets(fx.material.get());
        return fx;
    }();
    return compiled;
}


inline const Effects& popoverEffects() {
    static const Effects compiled = [] {
        const Effects& base = effects();
        const std::string shape = std::string(kShapeUniforms) + kPopoverUniforms + kContinuousSdf + kPopoverShapeSdf + kPopoverSdf;
        Effects fx{
                base.capture,
                compile(shape + kOuterWarp, false),
                base.downsample,
                compile(std::string(kMaterialHead) + kShapeUniforms + kPopoverUniforms + kMaterialUniforms +
                                kScrimUniform + kContinuousSdf + kPopoverShapeSdf + kPopoverSdf +
                                "const bool normalizeEdges = false;\n" + kApplyScrim +
                                kPyramidSampling + kMaterialBody, false),
                compile(shape + tintShader(), false),
                compile(shape + kHighlight, false),
                base.vibrant,
                base.variableBlur,
                compile(shape + kInteractionGlow, false),
                compile(std::string(kMaterialHead) + kShapeUniforms + kPopoverUniforms + kMaterialUniforms +
                                kFusedUniforms + kContinuousSdf + kPopoverShapeSdf + kPopoverSdf +
                                "const bool normalizeEdges = false;\n" + kApplyScrim +
                                kPyramidSampling + kFusedMaterialBody, false),
                {},
        };
        fx.offsets = buildMaterialOffsets(fx.material.get());
        return fx;
    }();
    return compiled;
}


// retired duplicate single-shape slot family; kept distinct in uniformSize so
// ShaderCodeDictionary preserves every subsequent known-effect slot index.
inline const Effects& cornerEffects() {
    static const Effects compiled = [] {
        const Effects& base = effects();
        const std::string shape = std::string(kShapeUniforms) + kContinuousSdf + kShapeSdf;
        Effects fx{
                base.capture,
                compile(shape + kOuterWarp, false),
                base.downsample,
                compile(std::string(kMaterialHead) + kShapeUniforms + kMaterialUniforms +
                                kScrimUniform + kContinuousSdf + kShapeSdf +
                                "const bool normalizeEdges = false;\n" + kApplyScrim +
                                kPyramidSampling + kMaterialBody, false),
                compile(shape + tintShader(), false),
                compile(shape + kHighlight, false),
                base.vibrant,
                base.variableBlur,
                compile(shape + kInteractionGlow, false),
                compile(std::string(kMaterialHead) + kShapeUniforms + kMaterialUniforms +
                                kFusedUniforms + kContinuousSdf + kShapeSdf +
                                "const bool normalizeEdges = false;\n" + kApplyScrim +
                                kPyramidSampling + kFusedMaterialBody, false),
                {},
        };
        fx.offsets = buildMaterialOffsets(fx.material.get());
        return fx;
    }();
    return compiled;
}


// append these effects in graphite's registry. existing serialized effects
// retain their original source and slot.
inline Effects makeGroupEffects(bool sampledField) {
    const Effects& base = effects();
    std::string sampled = kGroupSdf;
    const std::string result = "return joint;";
    const auto at = sampled.find(result);
    if (at == std::string::npos) peach_fatal("sampled material has no field result");
    if (sampledField) sampled.replace(at, result.size(), R"(
  if (groupSpacing > 0) return joint;
  half4 value = bodyField.eval(p);
  if (value.a < 0.5) return GroupSample(float3(10000, 1, 0), joint.owned, 10000);
  float2 normal = float2(value.g, value.b);
  normal /= max(length(normal), 1e-6);
  return GroupSample(float3(value.r / value.a, normal), joint.owned, value.r / value.a);
)");
    const std::string shape = std::string(kShapeUniforms) + kGroupUniforms +
                              kContinuousSdf + (sampledField ? "uniform shader bodyField;\n" : "") + sampled;
    const auto owned = [](std::string body) {
        const std::string old = "float3 s = shapeSdf(p - center);";
        const auto at = body.find(old);
        if (at == std::string::npos) peach_fatal("group material body has no shape sample");
        body.replace(at, old.size(),
                "GroupSample field = groupField(p, false); if (!field.owned) return half4(0); "
                "float3 s = field.sdf;");
        return body;
    };
    Effects fx{
            base.capture,
            sampledField ? nullptr : compile(shape + kOuterWarp, false),
            base.downsample,
            compile(std::string(kMaterialHead) + kShapeUniforms + kGroupUniforms +
                            kMaterialUniforms + kScrimUniform + kContinuousSdf + (sampledField ? "uniform shader bodyField;\n" : "") + sampled +
                            "const bool normalizeEdges = false;\n" + kApplyScrim + kPyramidSampling +
                            owned(kMaterialBody), false),
            compile(shape + tintShader(true), false),
            compile(shape + owned(kHighlight), false),
            base.vibrant,
            base.variableBlur,
            compile(shape + owned(kInteractionGlow), false),
            compile(std::string(kMaterialHead) + kShapeUniforms + kGroupUniforms +
                            kMaterialUniforms + kFusedUniforms + kContinuousSdf +
                            (sampledField ? "uniform shader bodyField;\n" : "") + sampled +
                            "const bool normalizeEdges = false;\n" + kApplyScrim + kPyramidSampling +
                            owned(kFusedMaterialBody), false),
            {},
    };
    fx.offsets = buildMaterialOffsets(fx.material.get());
    return fx;
}

inline const Effects& groupEffects() {
    static const Effects compiled = makeGroupEffects(false);
    return compiled;
}

inline const Effects& fieldEffects() {
    static const Effects compiled = makeGroupEffects(true);
    return compiled;
}

inline sk_sp<SkShader> clampLinear(const sk_sp<SkImage>& image) {
    return image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                             SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone));
}

inline sk_sp<SkData> floats(const double* values, int count) {
    sk_sp<SkData> data = SkData::MakeUninitialized(count * sizeof(float));
    float* out = static_cast<float*>(data->writable_data());
    for (int i = 0; i < count; i++) out[i] = static_cast<float>(values[i]);
    return data;
}

inline SkColorType glassTargetColorType(SkSurface* parent) {
#ifdef SK_GRAPHITE
    if (parent && parent->recorder()) {
        const SkColorType ct = parent->imageInfo().colorType();
        if (ct == kBGRA_8888_SkColorType || ct == kRGBA_8888_SkColorType) return ct;
    }
#else
    (void)parent;
#endif
    return kRGBA_8888_SkColorType;
}

// a sibling of the frame's surface holding `shader` across width x height
inline sk_sp<SkImage> drawInto(SkSurface* parent, int width, int height, sk_sp<SkShader> shader) {
    if (!shader) return nullptr;
    const SkImageInfo info = SkImageInfo::Make(width, height, glassTargetColorType(parent),
                                               kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    sk_sp<SkSurface> surface = parent->makeSurface(info);
    if (!surface) return nullptr;
    SkPaint paint;
    paint.setShader(std::move(shader));
    paint.setBlendMode(SkBlendMode::kSrc);
    surface->getCanvas()->drawRect(SkRect::MakeIWH(width, height), paint);
    return peach_surface_snapshot::take(std::move(surface));
}

inline SkRect rectAt(const double* in) {
    return SkRect::MakeXYWH(static_cast<float>(in[0]), static_cast<float>(in[1]),
                            static_cast<float>(in[2]), static_cast<float>(in[3]));
}

inline bool vibrantPaint(SkPaint& paint, const Effects& fx, sk_sp<SkShader> shader,
                         const double* blender, int blenderCount) {
    if (!shader) return false;
    sk_sp<SkBlender> blend = fx.vibrant->makeBlender(floats(blender, blenderCount));
    if (!blend) return false;
    paint.setShader(std::move(shader));
    paint.setBlender(std::move(blend));
    return true;
}

inline bool vibrantLayer(SkCanvas* canvas, const Effects& fx, sk_sp<SkShader> shader,
                         const double* blender, int blenderCount, const SkRect& rect) {
    SkPaint paint;
    if (!vibrantPaint(paint, fx, std::move(shader), blender, blenderCount)) return false;
    canvas->drawRect(rect, paint);
    return true;
}

using Pyramid = peach_glass::GlassPyramid;

inline Pyramid capturePyramid(SkSurface* parent, sk_sp<SkShader> source, const double* capture,
                          int w0, int h0, int sampledDepth,
                          SkTileMode tileMode = SkTileMode::kClamp) {
    const Effects& fx = effects();
    // four taps average a block of at most four pixels a side, so a wider texel takes two passes
    // (progressiveblur, ios 27: a texel holds the mean of its eight by eight block)
    const double halved[] = {0, 0, 2, 0};
    if (capture[2] > 4) {
        const double wide[] = {capture[0], capture[1], capture[2] / 2, 1};
        SkRuntimeEffect::ChildPtr wideChild[] = {source};
        sk_sp<SkImage> twice =
                drawInto(parent, 2 * w0, 2 * h0, fx.capture->makeShader(floats(wide, 4), wideChild));
        if (!twice) return {};
        source = twice->makeShader(tileMode, tileMode,
                                   SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone));
        capture = halved;
    }
    SkRuntimeEffect::ChildPtr captureChild[] = {source};
    sk_sp<SkShader> first;
#if PEACH_CPU_GLASS_RASTER
    // the decal source is a linear image. for a grid-aligned 2x2 block the four
    // taps land at pixel centers, so one bilinear read gives their exact mean.
    if (source && tileMode == SkTileMode::kDecal && capture[0] == 0 && capture[1] == 0 &&
        capture[2] == 2 && capture[3] == 0.5) {
        SkMatrix local;
        const auto* image = source->isAImage(&local, nullptr);
        if (image && local.isIdentity() && image->colorType() == kRGBA_F16_SkColorType &&
            image->alphaType() == kPremul_SkAlphaType &&
            (!image->colorSpace() || image->colorSpace()->isSRGB()))
            first = source->makeWithLocalMatrix(SkMatrix::Scale(0.5f, 0.5f));
    }
#endif
    if (!first) first = fx.capture->makeShader(floats(capture, 4), captureChild);
    sk_sp<SkImage> level0 = drawInto(parent, w0, h0, std::move(first));
    if (!level0) return {};

    // retain the full pyramid's rects, atlas size and lod clamp. only tail
    // levels that no material lookup can reach omit their targets and copies.
    double rects[kMaxLevels * 4] = {0, 0, static_cast<double>(w0), static_cast<double>(h0)};
    int depth = 1;
    int width = w0;
    int height = h0;
    int atlasW = 0;
    int atlasH = 1;
    while (depth < kMaxLevels && (width > 1 || height > 1)) {
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
        rects[depth * 4] = atlasW;
        rects[depth * 4 + 2] = width;
        rects[depth * 4 + 3] = height;
        atlasW += width;
        atlasH = std::max(atlasH, height);
        depth++;
    }
    for (int i = depth; i < kMaxLevels; i++) {
        rects[i * 4 + 2] = 1;
        rects[i * 4 + 3] = 1;
    }

    const int generatedDepth = std::min(depth, sampledDepth);
    if (generatedDepth <= 1) {
        return {level0, level0, std::vector<double>(rects, rects + kMaxLevels * 4), depth};
    }
    if (generatedDepth == 2) {
        const int w = static_cast<int>(rects[4 + 2]);
        const int h = static_cast<int>(rects[4 + 3]);
        const double sizes[4] = {static_cast<double>(level0->width()),
                                 static_cast<double>(level0->height()),
                                 static_cast<double>(w), static_cast<double>(h)};
        SkRuntimeEffect::ChildPtr child[] = {level0->makeShader(tileMode, tileMode,
                SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone))};
        sk_sp<SkShader> shader = fx.downsample->makeShader(floats(sizes, 4), child);
        sk_sp<SkImage> atlas = drawInto(parent, w, h, std::move(shader));
        if (!atlas) return {};
        return {level0, std::move(atlas), std::vector<double>(rects, rects + kMaxLevels * 4), depth};
    }

    int generatedAtlasW = 0;
    for (int i = 1; i < generatedDepth; i++) generatedAtlasW += static_cast<int>(rects[i * 4 + 2]);
    const SkImageInfo atlasInfo =
            SkImageInfo::Make(std::max(1, generatedAtlasW), atlasH, glassTargetColorType(parent),
                              kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    sk_sp<SkSurface> atlasSurface = parent->makeSurface(atlasInfo);
    if (!atlasSurface) return {};
    SkCanvas* atlasCanvas = atlasSurface->getCanvas();
    atlasCanvas->clear(SK_ColorTRANSPARENT);
    sk_sp<SkImage> prev = level0;
    for (int i = 1; i < generatedDepth; i++) {
        const int x = static_cast<int>(rects[i * 4]);
        const int w = static_cast<int>(rects[i * 4 + 2]);
        const int h = static_cast<int>(rects[i * 4 + 3]);
        const double sizes[4] = {static_cast<double>(prev->width()),
                                 static_cast<double>(prev->height()),
                                 static_cast<double>(w), static_cast<double>(h)};
        SkRuntimeEffect::ChildPtr child[] = {prev->makeShader(tileMode, tileMode,
                SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone))};
        sk_sp<SkShader> shader = fx.downsample->makeShader(floats(sizes, 4), child);
        if (!shader) return {};
        SkPaint paint;
        paint.setBlendMode(SkBlendMode::kSrc);
        if (i + 1 == generatedDepth) {
            paint.setShader(std::move(shader));
            atlasCanvas->save();
            atlasCanvas->translate(static_cast<float>(x), 0);
            atlasCanvas->drawRect(SkRect::MakeIWH(w, h), paint);
            atlasCanvas->restore();
            break;
        }
        // a level the next step reads renders alone, so its own image bounds
        // preserve clamp/decal taps, then lands in the atlas as an exact copy.
        prev = drawInto(parent, w, h, std::move(shader));
        if (!prev) return {};
        atlasCanvas->drawImage(prev, static_cast<float>(x), 0, SkSamplingOptions(), &paint);
    }
    sk_sp<SkImage> atlas = peach_surface_snapshot::take(std::move(atlasSurface));

    return {level0, atlas, std::vector<double>(rects, rects + kMaxLevels * 4), depth};
}

// the scene under each presentation level, as the damage base step retains it
// (damage.h `bases`), and one blur pyramid per capture density built from it.
// a glass whose backdrop is that scene samples the level's pyramid at its own
// region instead of capturing and reducing its own; glass over glass is one
// more level, whose base already holds the glass under it. the texel grid is
// anchored at the surface origin and every level halves exactly, so a moving
// glass samples a fixed grid. a changed base rebuilds only what it reaches.
class LevelBackdrops {
public:
    struct Shared {
        double factor = 0, tap = 0;
        int width = 0, height = 0, depth = 0;
        Pyramid pyramid;
        // each level the next one reads, kept for a partial rebuild
        std::vector<sk_sp<SkImage>> levels;
#ifdef SK_GRAPHITE
        // persistent graphite render targets updated in-place on partial base damage
        sk_sp<SkSurface> level0Target;
        sk_sp<SkSurface> atlasTarget;
        std::vector<sk_sp<SkSurface>> levelTargets;
#endif
        // device pixels the base changed in since the pyramid was built
        SkIRect dirty = SkIRect::MakeEmpty();
    };
    struct Level {
        uintptr_t surface = 0;
        int level = 0;
        sk_sp<SkImage> base;
        uint32_t generation = 0;
        SkColor4f scrim = {0, 0, 0, 0};
        uint32_t baseId = 0;
        SkISize size = SkISize::MakeEmpty();
        std::vector<Shared> pyramids;
        // refraction blurs of the whole base, by radii, scales and appearance
        std::vector<std::pair<std::array<double, 5>, sk_sp<SkImage>>> blurs;
    };

    void frame() {
        // perf: only the active level needs the full-screen image. its id and size
        // suffice to reuse the blurs and pyramids between frames.
        if (active_ >= 0) levels_[active_].base.reset();
        active_ = -1;
    }
    void clear() {
        levels_.clear();
        active_ = -1;
    }
    void dispose(uintptr_t surface) {
        const uintptr_t activeSurface = active_ >= 0 ? levels_[active_].surface : 0;
        const int activeLevel = active_ >= 0 ? levels_[active_].level : 0;
        std::erase_if(levels_, [surface](const Level& entry) { return entry.surface == surface; });
        active_ = -1;
        if (activeSurface && activeSurface != surface)
            for (size_t index = 0; index < levels_.size(); index++)
                if (levels_[index].surface == activeSurface && levels_[index].level == activeLevel)
                    active_ = static_cast<int>(index);
    }

    // the base step's result for `level` of `surface`: `changed` bounds what
    // differs from the base it replaces, null when all of it may. a level
    // without a base drops its pyramids. what draws on `surface` before its
    // generation moves sits over exactly this base
    void base(SkSurface* surface, int level, sk_sp<SkImage> image, const SkIRect* changed,
              bool repainted) {
        this->frame();
        const uintptr_t id = reinterpret_cast<uintptr_t>(surface);
        auto found = std::find_if(levels_.begin(), levels_.end(), [&](const Level& entry) {
            return entry.surface == id && entry.level == level;
        });
        if (!image) {
            if (found != levels_.end()) levels_.erase(found);
            return;
        }
        if (found == levels_.end()) {
            levels_.push_back({id, level, nullptr, 0, {}});
            found = std::prev(levels_.end());
        }
        if (found->size != image->dimensions()) {
            found->pyramids.clear();
            found->size = image->dimensions();
        }
        if (repainted || found->baseId != image->uniqueID()) {
            found->baseId = image->uniqueID();
            found->blurs.clear();
            for (Shared& shared : found->pyramids) {
                if (changed) shared.dirty.join(*changed);
                else shared.dirty = SkIRect::MakeWH(image->width(), image->height());
            }
        }
        found->base = std::move(image);
        found->generation = surface->generationID();
        found->scrim = {0, 0, 0, 0};
        active_ = static_cast<int>(found - levels_.begin());
    }

    // record a uniform full-surface src-over scrim drawn immediately after the
    // level base so glass on this level keeps sampling the cached pyramid.
    void noteScrim(SkSurface* surface, const SkColor4f& color) {
        if (active_ < 0 || !surface) return;
        Level& level = levels_[active_];
        if (level.surface != reinterpret_cast<uintptr_t>(surface)) return;
        const float sa = std::clamp(color.fA, 0.0f, 1.0f);
        if (sa > 0.0f) {
            const float da = level.scrim.fA;
            const float oa = sa + da * (1.0f - sa);
            if (oa > 0.0f) {
                level.scrim.fR = (color.fR * sa + level.scrim.fR * da * (1.0f - sa)) / oa;
                level.scrim.fG = (color.fG * sa + level.scrim.fG * da * (1.0f - sa)) / oa;
                level.scrim.fB = (color.fB * sa + level.scrim.fB * da * (1.0f - sa)) / oa;
                level.scrim.fA = oa;
            }
        }
        level.generation = surface->generationID();
    }

    // the level painting on `surface` when nothing has drawn there since its
    // base step, so the base is exactly the backdrop a capture would read
    Level* current(SkSurface* surface) {
        if (active_ < 0) return nullptr;
        Level& level = levels_[active_];
        if (level.surface != reinterpret_cast<uintptr_t>(surface) ||
            level.generation != surface->generationID()) {
            return nullptr;
        }
        return &level;
    }
    // the level painting on `surface`, however much has drawn since its base
    Level* painting(SkSurface* surface) {
        if (active_ < 0) return nullptr;
        Level& level = levels_[active_];
        return level.surface == reinterpret_cast<uintptr_t>(surface) ? &level : nullptr;
    }

    // `level`'s pyramid at `factor` device pixels per texel and capture tap
    // `tap`, current with its base through `depth` levels. when `allowFiner` is
    // set (a morphing material transition whose capture factor changes every
    // frame), reuse an existing finer pyramid on this level instead of evicting
    // and rebuilding a full-surface pyramid on every frame.
    static const Shared* pyramid(Level& level, SkSurface* parent, double factor, double tap,
                                 int depth, bool allowFiner = false, double radiusBound = 0) {
        const Effects& fx = effects();
        auto found = std::find_if(level.pyramids.begin(), level.pyramids.end(),
                                  [&](const Shared& entry) {
                                      return entry.factor == factor && entry.tap == tap;
                                  });
        if (found == level.pyramids.end() && allowFiner) {
            for (auto it = level.pyramids.begin(); it != level.pyramids.end(); ++it) {
                if (it->factor <= factor && factor <= it->factor * 2.5 &&
                    (found == level.pyramids.end() || it->factor > found->factor)) {
                    found = it;
                }
            }
            if (found != level.pyramids.end()) {
                depth = std::max(depth, sampledDepthFor(radiusBound * (factor / found->factor)));
            }
        }
        if (found != level.pyramids.end() && found->depth < depth) {
            const int needUnit = 1 << (depth - 1);
            if (depth <= kMaxLevels && (found->width & (needUnit - 1)) == 0 &&
                (found->height & (needUnit - 1)) == 0) {
                found->depth = depth;
                found->dirty = SkIRect::MakeWH(level.base->width(), level.base->height());
            } else {
                level.pyramids.erase(found);
                found = level.pyramids.end();
            }
        }
        if (found == level.pyramids.end()) {
            // sizes halve exactly through six reductions, so a deeper lookup
            // later rarely rebuilds
            const int targetDepth = allowFiner ? std::max(depth, 7) : depth;
            const int unit = 1 << (std::max(targetDepth, 7) - 1);
            Shared made;
            made.factor = factor;
            made.tap = tap;
            made.depth = targetDepth;
            made.width = (static_cast<int>(std::ceil(level.base->width() / factor)) + unit - 1) & ~(unit - 1);
            made.height = (static_cast<int>(std::ceil(level.base->height() / factor)) + unit - 1) & ~(unit - 1);
            made.dirty = SkIRect::MakeWH(level.base->width(), level.base->height());
            if (level.pyramids.size() >= 4) level.pyramids.erase(level.pyramids.begin());
            level.pyramids.push_back(std::move(made));
            found = std::prev(level.pyramids.end());
        }
        Shared& shared = *found;
        if (shared.dirty.isEmpty()) return &shared;
        // refresh a reused finer pyramid at its own scale and tap, not the caller's.
        factor = shared.factor;
        tap = shared.tap;
#if PEACH_CPU_GLASS_RASTER
        {
            Pyramid builtPyr;
            std::vector<sk_sp<SkImage>> builtLevels;
            if (raster_eval::buildLevelPyramidRaster(parent, level.base.get(), factor, tap,
                                                     shared.width, shared.height, shared.depth,
                                                     shared.dirty, shared.pyramid, shared.levels,
                                                     builtPyr, builtLevels)) {
                shared.pyramid = std::move(builtPyr);
                shared.levels = std::move(builtLevels);
                shared.dirty = SkIRect::MakeEmpty();
                return &shared;
            }
        }
#endif
        const bool whole = !shared.pyramid.level0 ||
                           shared.dirty.contains(SkIRect::MakeWH(level.base->width(), level.base->height()));
        // texels a changed device pixel reaches: the capture's taps stay
        // within a texel; each reduction's taps within five source texels
        SkIRect region = SkIRect::MakeLTRB(
                static_cast<int>(std::floor(shared.dirty.left() / factor)) - 1,
                static_cast<int>(std::floor(shared.dirty.top() / factor)) - 1,
                static_cast<int>(std::ceil(shared.dirty.right() / factor)) + 1,
                static_cast<int>(std::ceil(shared.dirty.bottom() / factor)) + 1);
        const auto into = [&](const sk_sp<SkImage>& old, int width, int height,
                              const SkIRect& area, sk_sp<SkShader> shader
#ifdef SK_GRAPHITE
                              , sk_sp<SkSurface>* persistent = nullptr
#endif
                              ) -> sk_sp<SkImage> {
            if (!shader) return nullptr;
            const SkImageInfo info = SkImageInfo::Make(width, height, glassTargetColorType(parent),
                                                       kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
#ifdef SK_GRAPHITE
            if (persistent && parent->recorder()) {
                bool created = false;
                if (!*persistent || (*persistent)->width() != width ||
                    (*persistent)->height() != height) {
                    *persistent = parent->makeSurface(info);
                    if (!*persistent) return nullptr;
                    created = true;
                }
                SkCanvas* canvas = (*persistent)->getCanvas();
                SkPaint paint;
                paint.setBlendMode(SkBlendMode::kSrc);
                if (created && !whole && old) canvas->drawImage(old, 0, 0, SkSamplingOptions(), &paint);
                paint.setShader(std::move(shader));
                canvas->drawIRect(area, paint);
                return SkSurfaces::AsImage(*persistent);
            }
#endif
            sk_sp<SkSurface> surface = parent->makeSurface(info);
            if (!surface) return nullptr;
            SkCanvas* canvas = surface->getCanvas();
            SkPaint paint;
            paint.setBlendMode(SkBlendMode::kSrc);
            if (!whole) canvas->drawImage(old, 0, 0, SkSamplingOptions(), &paint);
            paint.setShader(std::move(shader));
            canvas->drawIRect(area, paint);
            return peach_surface_snapshot::take(std::move(surface));
        };
        const auto bounded = [](SkIRect area, int width, int height) {
            return area.intersect(SkIRect::MakeWH(width, height)) ? area : SkIRect::MakeEmpty();
        };

        double rects[kMaxLevels * 4] = {0, 0, static_cast<double>(shared.width),
                                        static_cast<double>(shared.height)};
        int atlasW = 0;
        for (int i = 1; i < kMaxLevels; i++) {
            const bool generated = i < shared.depth;
            rects[i * 4] = generated ? atlasW : 0;
            rects[i * 4 + 1] = 0;
            rects[i * 4 + 2] = generated ? shared.width >> i : 1;
            rects[i * 4 + 3] = generated ? shared.height >> i : 1;
            if (generated) atlasW += shared.width >> i;
        }
        const int atlasH = shared.height >> 1;

        SkRuntimeEffect::ChildPtr captureChild[] = {level.base->makeShader(
                SkTileMode::kClamp, SkTileMode::kClamp,
                SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone))};
        const double capture[4] = {0, 0, factor, tap};
        SkIRect area = whole ? SkIRect::MakeWH(shared.width, shared.height)
                             : bounded(region, shared.width, shared.height);
        sk_sp<SkImage> level0 = into(shared.pyramid.level0, shared.width, shared.height, area,
                                     fx.capture->makeShader(floats(capture, 4), captureChild)
#ifdef SK_GRAPHITE
                                     , &shared.level0Target
#endif
        );
        if (!level0) return nullptr;

        const SkImageInfo atlasInfo = SkImageInfo::Make(atlasW, atlasH, glassTargetColorType(parent),
                                                        kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
        SkSurface* atlasRaw = nullptr;
        sk_sp<SkSurface> atlasOwned;
        bool atlasCreated = false;
#ifdef SK_GRAPHITE
        if (parent->recorder()) {
            if (!shared.atlasTarget || shared.atlasTarget->width() != atlasW ||
                shared.atlasTarget->height() != atlasH) {
                shared.atlasTarget = parent->makeSurface(atlasInfo);
                atlasCreated = true;
            }
            atlasRaw = shared.atlasTarget.get();
            if (shared.levelTargets.size() != static_cast<size_t>(shared.depth))
                shared.levelTargets.resize(shared.depth);
        } else
#endif
        {
            atlasOwned = parent->makeSurface(atlasInfo);
            atlasRaw = atlasOwned.get();
            atlasCreated = true;
        }
        if (!atlasRaw) return nullptr;
        SkCanvas* atlasCanvas = atlasRaw->getCanvas();
        SkPaint copy;
        copy.setBlendMode(SkBlendMode::kSrc);
        if (whole) atlasCanvas->clear(SK_ColorTRANSPARENT);
        else if (atlasCreated && shared.pyramid.atlas)
            atlasCanvas->drawImage(shared.pyramid.atlas, 0, 0, SkSamplingOptions(), &copy);
        std::vector<sk_sp<SkImage>> levels(shared.depth);
        sk_sp<SkImage> prev = level0;
        for (int i = 1; i < shared.depth; i++) {
            const int x = static_cast<int>(rects[i * 4]);
            const int w = shared.width >> i, h = shared.height >> i;
            region = SkIRect::MakeLTRB(region.left() / 2 - 3, region.top() / 2 - 3,
                                       (region.right() + 1) / 2 + 3, (region.bottom() + 1) / 2 + 3);
            area = whole ? SkIRect::MakeWH(w, h) : bounded(region, w, h);
            if (area.isEmpty()) {
                if (i < static_cast<int>(shared.levels.size()) && shared.levels[i])
                    prev = levels[i] = shared.levels[i];
                continue;
            }
            const double sizes[4] = {static_cast<double>(prev->width()),
                                     static_cast<double>(prev->height()),
                                     static_cast<double>(w), static_cast<double>(h)};
            SkRuntimeEffect::ChildPtr child[] = {prev->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                    SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone))};
            sk_sp<SkShader> shader = fx.downsample->makeShader(floats(sizes, 4), child);
            atlasCanvas->save();
            atlasCanvas->translate(static_cast<float>(x), 0);
            atlasCanvas->clipIRect(area);
            if (i + 1 == shared.depth) {
                // the deepest level only lands in the atlas
                if (!shader) return nullptr;
                SkPaint paint;
                paint.setBlendMode(SkBlendMode::kSrc);
                paint.setShader(std::move(shader));
                atlasCanvas->drawIRect(area, paint);
            } else {
                levels[i] = into(i < static_cast<int>(shared.levels.size()) ? shared.levels[i] : nullptr,
                                 w, h, area, std::move(shader)
#ifdef SK_GRAPHITE
                                 , parent->recorder() ? &shared.levelTargets[i] : nullptr
#endif
                );
                if (!levels[i]) return nullptr;
                atlasCanvas->drawImage(levels[i], 0, 0, SkSamplingOptions(), &copy);
                prev = levels[i];
            }
            atlasCanvas->restore();
        }
        sk_sp<SkImage> atlasImage;
#ifdef SK_GRAPHITE
        if (parent->recorder()) atlasImage = SkSurfaces::AsImage(shared.atlasTarget);
        else
#endif
            atlasImage = peach_surface_snapshot::take(std::move(atlasOwned));
        shared.pyramid = {level0, std::move(atlasImage),
                          std::vector<double>(rects, rects + kMaxLevels * 4), shared.depth};
        shared.levels = std::move(levels);
        shared.dirty = SkIRect::MakeEmpty();
        return &shared;
    }

private:
    std::vector<Level> levels_;
    int active_ = -1;
};

class VariableBlur {
public:
    double* input() { return in_; }
    void dispose(SkSurface* parent) {
        std::erase_if(pyramids_, [parent](const CachedPyramid& entry) {
            return entry.parent == parent;
        });
    }
    void clear() {
        pyramids_.clear();
    }
    bool draw(SkCanvas* canvas, SkSurface* parent, SkImage* backdrop, const sk_sp<SkShader>& mask,
              int minDepth = 0, int minMaxW = 0, int minMaxH = 0, float alpha = 1.0f,
              const SkImage* maskImage = nullptr) {
        const Effects& fx = effects();
        if (!parent || !backdrop || !fx.variableBlur) return false;
        const int w0 = static_cast<int>(in_[4]);
        const int h0 = static_cast<int>(in_[5]);
        if (w0 <= 0 || h0 <= 0 || !(in_[2] > 0)) return false;
        // in_[18] and in_[19] are the radius and fill radius uniforms;
        // in_[20..22] are fillDarken, fillLighten, fillNormal.
        // a pure normal-fill replay layer (fillOpacity = (0, 0, 1)) uses ios's
        // 0.25 backdrop scale (factor 4).
        const bool fillOn = std::fabs(in_[20]) + std::fabs(in_[21]) + std::fabs(in_[22]) > 0;
        const bool baseOn = in_[22] < 1.0;
        const double divisor = (!baseOn && fillOn && in_[2] == 2) ? 2.0 : 1.0;
        const double factor = in_[2] * divisor;
        const double radius = in_[18] / divisor;
        const double fillRadius = in_[19] / divisor;
        const double radiusBound = (baseOn && fillOn)
                                           ? std::max(std::fabs(radius), std::fabs(fillRadius))
                                   : fillOn ? std::fabs(fillRadius)
                                            : std::fabs(radius);
        const int sampledDepth = sampledDepthFor(radiusBound);
        const int step = 1 << std::max(0, sampledDepth - 1);
        const int pad = 4 * (step - 1);
        const int maxW = std::max(1, static_cast<int>(std::ceil(w0 / divisor)));
        const int maxH = std::max(1, static_cast<int>(std::ceil(h0 / divisor)));
        const int needW = static_cast<int>(std::ceil((backdrop->width() - in_[0]) / factor)) + pad;
        const int needH = static_cast<int>(std::ceil((backdrop->height() - in_[1]) / factor)) + pad;
        const int w = std::min(maxW, std::max(step, (needW + step - 1) & ~(step - 1)));
        const int h = std::min(maxH, std::max(step, (needH + step - 1) & ~(step - 1)));
        const std::array<double, 4> capture = {
                in_[0], in_[1], factor,
                divisor > 1 ? std::sqrt(std::max(0.0, std::min(2 - 4 / factor, 1.0))) : in_[3]};
        const uint32_t imageId = backdrop->uniqueID();
        auto found = std::find_if(pyramids_.begin(), pyramids_.end(),
                                  [&](const CachedPyramid& entry) {
                                      return entry.parent == parent && entry.image == imageId &&
                                             entry.capture == capture && entry.width >= w &&
                                             entry.height >= h && entry.sampledDepth >= sampledDepth;
                                  });
        if (found == pyramids_.end()) {
            const int buildDepth = std::max(sampledDepth, minDepth);
            const int buildStep = 1 << std::max(0, buildDepth - 1);
            const int buildPad = 4 * (buildStep - 1);
            const int buildMaxW = std::max(maxW, minMaxW);
            const int buildMaxH = std::max(maxH, minMaxH);
            const int buildNeedW = static_cast<int>(std::ceil(backdrop->width() / factor)) + buildPad;
            const int buildNeedH = static_cast<int>(std::ceil(backdrop->height() / factor)) + buildPad;
            const int bw = std::min(buildMaxW,
                                    std::max(buildStep, (buildNeedW + buildStep - 1) & ~(buildStep - 1)));
            const int bh = std::min(buildMaxH,
                                    std::max(buildStep, (buildNeedH + buildStep - 1) & ~(buildStep - 1)));
            CachedPyramid next{parent, imageId, capture, bw, bh, buildDepth, {}};
            auto& built = next.pyramid;
#if PEACH_CPU_GLASS_RASTER
            // a newly snapped image has a fresh id even when every sampled byte
            // is unchanged. retain the original id-based history for siblings.
            SkPixmap pixels;
            if (backdrop->peekPixels(&pixels) &&
                pixels.info().computeMinByteSize() <= raster_eval::BlurRaster::kImageBytes) {
                for (auto it = pyramids_.rbegin(); it != pyramids_.rend(); ++it) {
                    if (it->parent != parent || it->width != bw || it->height != bh ||
                        it->sampledDepth != buildDepth || it->capture != capture ||
                        !it->raster.matches(pixels)) continue;
                    built = it->pyramid;
                    next.raster = std::move(it->raster);
                    break;
                }
                if (!next.raster.source)
                    next.raster.source = SkImages::RasterFromPixmapCopy(pixels);
            }
            if (pyramids_.size() >= raster_eval::BlurRaster::kHistory)
                pyramids_[pyramids_.size() - raster_eval::BlurRaster::kHistory].raster = {};
            const bool rasterBuilt = built.level0 || raster_eval::capturePyramidRaster(
                    parent, backdrop, capture.data(), bw, bh, buildDepth, SkTileMode::kDecal, built);
#else
            constexpr bool rasterBuilt = false;
#endif
            if (!rasterBuilt) {
                built = capturePyramid(
                        parent,
                        backdrop->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                             SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone)),
                        capture.data(), bw, bh, buildDepth, SkTileMode::kDecal);
            }
            if (!built.level0 || !built.atlas) return false;
            if (pyramids_.size() >= 16) pyramids_.erase(pyramids_.begin());
            pyramids_.push_back(std::move(next));
            found = std::prev(pyramids_.end());
        }
        const Pyramid& pyramid = found->pyramid;
        constexpr size_t kBaseUniforms = kMaxLevels * 4 + 1;
        constexpr size_t kTotalUniforms = kBaseUniforms + 37;
        double uniforms[kTotalUniforms];
        const size_t rectCount = std::min(pyramid.rects.size(), static_cast<size_t>(kMaxLevels * 4));
        std::copy_n(pyramid.rects.data(), rectCount, uniforms);
        for (size_t i = rectCount; i < kMaxLevels * 4; ++i) uniforms[i] = 0;
        uniforms[kMaxLevels * 4] = pyramid.depth;
        const double sx = static_cast<double>(w0) / (found->width * divisor);
        const double sy = static_cast<double>(h0) / (found->height * divisor);
        std::copy(in_ + 10, in_ + 47, uniforms + kBaseUniforms);
        uniforms[kBaseUniforms + 0] *= sx;
        uniforms[kBaseUniforms + 1] *= sy;
        uniforms[kBaseUniforms + 2] *= sx;
        uniforms[kBaseUniforms + 3] *= sy;
        uniforms[kBaseUniforms + 4] *= sx;
        uniforms[kBaseUniforms + 5] *= sy;
        uniforms[kBaseUniforms + 8] = radius;
        uniforms[kBaseUniforms + 9] = fillRadius;
#if PEACH_CPU_GLASS_RASTER
        if (maskImage &&
            raster_eval::drawVariableBlurRaster(canvas, parent, pyramid, maskImage, uniforms,
                                                rectAt(in_ + 6), alpha, found->raster)) {
            return true;
        }
#endif
        SkRuntimeEffect::ChildPtr children[] = {
                pyramid.level0->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                        SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone)),
                clampLinear(pyramid.atlas), mask};
        auto shader = fx.variableBlur->makeShader(floats(uniforms, static_cast<int>(kTotalUniforms)), children);
        if (!shader) return false;
        SkPaint paint;
        paint.setShader(std::move(shader));
        if (alpha < 1.0f) paint.setAlphaf(alpha);
        canvas->drawRect(rectAt(in_ + 6), paint);
        return true;
    }
private:
    struct CachedPyramid {
        SkSurface* parent;
        uint32_t image;
        std::array<double, 4> capture;
        int width, height, sampledDepth;
        Pyramid pyramid;
#if PEACH_CPU_GLASS_RASTER
        raster_eval::BlurRaster raster{};
#endif
    };
    double in_[47] = {};
    std::vector<CachedPyramid> pyramids_;
};

struct HighlightLayer {
    SkRect bounds;
    SkPaint paint;
};

class GlassMaterial {
public:
    double* input() { return in_; }
    // CR-a69de09a. draw the popover's key light over its content, leaving
    // the arrow and the backdrop underneath. split before either cache lookup.
    std::unique_ptr<HighlightLayer> takePopoverHighlight() {
        double* counts = in_ + kInCounts;
        if (!in_[kInShapeArrow] || in_[kInGrouped] || !counts[3]) return {};
        const Effects& fx = popoverEffects();
        const int size = static_cast<int>(counts[3]);
        double* values = in_ + kInValues + static_cast<int>(counts[0] + counts[1] + counts[2]);
        auto layer = std::make_unique<HighlightLayer>();
        layer->bounds = rectAt(in_ + kInLayerRect);
        if (!fx.highlight || !fx.vibrant ||
            !vibrantPaint(layer->paint, fx, fx.highlight->makeShader(floats(values, size), nullptr, 0),
                          values + size, static_cast<int>(counts[4]))) return {};
        const int glow = static_cast<int>(in_[kInGlowCount]);
        const int tail = static_cast<int>(in_[kInOuterCount]) + (glow ? glow + 18 : 0);
        if (tail) std::memmove(values, values + size + static_cast<int>(counts[4]), tail * sizeof(double));
        counts[3] = counts[4] = 0;
        return layer;
    }
    bool moving() const { return moving_; }
    double lastLocalReachPt() const { return lastLocalReachPt_; }
    void frame() {
        pyramids_.clear();
        levels_.frame();
    }
    LevelBackdrops& levels() { return levels_; }
#if !defined(SK_GRAPHITE)
    RasterResults& rasterResults() { return raster_; }
#endif
    GlassMaterial() {
        constexpr size_t entries = peach_glass::kBackdropSurfaces * peach_glass::kBackdropEntries;
        motion_.configure(entries);
#if !defined(SK_GRAPHITE)
        raster_.configure(entries, peach_glass::kBackdropBytes);
#endif
    }
    void clear() {
        frame();
        fields_.clear();
        levels_.clear();
        motion_.clear();
#if !defined(SK_GRAPHITE)
        raster_.clear();
#endif
    }
    void dispose(uintptr_t parent) {
        std::erase_if(pyramids_, [parent](const FramePyramid& entry) {
            return reinterpret_cast<uintptr_t>(entry.parent) == parent;
        });
        fields_.dispose(parent);
        levels_.dispose(parent);
        motion_.dispose(parent);
    }

    // draws the glass in the input onto `canvas`, whose frame surface is
    // `parent`, from `backdrop`: false when an effect, surface or shader could
    // not be made. without a backdrop the damage clip excludes the glass, which
    // keeps its motion sample and draws nothing. with `level`, the backdrop is
    // that level's base and the glass samples the level's shared pyramid.
    bool draw(SkCanvas* canvas, SkSurface* parent, SkImage* backdrop, SkISize crop,
              LevelBackdrops::Level* level = nullptr,
              std::shared_ptr<const peach_glass::GlassBackdropCache::UIKitPyramid>* retained = nullptr,
              bool backdropIsDst = false) {
        lastLocalReachPt_ = INFINITY;
        const bool sampledField = in_[kInGrouped] == 2;
        const Effects& fx = sampledField ? fieldEffects() : in_[kInGrouped] != 0 ? groupEffects()
                            : in_[kInShapeArrow] != 0 ? popoverEffects() : effects();
        if (!fx.capture || !fx.downsample || !fx.material || !fx.tint || !fx.highlight ||
            !fx.vibrant || !parent) {
            return false;
        }
        const double* in = in_;
        int w0 = static_cast<int>(in[kInLevel0Size]);
        int h0 = static_cast<int>(in[kInLevel0Size + 1]);
        if (w0 <= 0 || h0 <= 0) return false;

        const int counts[5] = {static_cast<int>(in[kInCounts]), static_cast<int>(in[kInCounts + 1]),
                               static_cast<int>(in[kInCounts + 2]),
                               static_cast<int>(in[kInCounts + 3]),
                               static_cast<int>(in[kInCounts + 4])};
        int total = 0;
        for (int count : counts) total += count;
        const int outerCount = static_cast<int>(in[kInOuterCount]);
        const int glowCount = static_cast<int>(in[kInGlowCount]);
        const int glowSize = glowCount == 0 ? 0 : glowCount + 18;
        if (total + outerCount + glowSize > kInGlowCount - kInValues) return false;
        const double* values = in + kInValues;
        if (outerCount != 0 && !fx.outerWarp) return false;
        constexpr int kHead = kMaxLevels * 4 + 1;
        const MaterialOffsets& off = fx.offsets;
        const auto paramAt = [&](int offset, int component = 0) {
            return static_cast<double>(static_cast<float>(values[offset - kHead + component]));
        };
        const int slot = static_cast<int>(in[kInMotionSlot]);
        sk_sp<SkShader> bodyField;
        if (sampledField) {
            if (paramAt(off.groupCount) != 2 || paramAt(off.groupSpacing) != 0)
                peach_fatal("a sampled material field requires two union elements");
            const double dpr = in[kInRenderDpr];
            const double radius = in[kInFieldGaussian];
            // every shadow and ring lookup needs the distance field, including
            // beyond the union bounds. clamping a short field repeats its edge
            // distance across the remaining material draw rectangle.
            const double margin = 3 * radius * dpr + 2;
            const double* materialRect = in + kInMaterialRect;
            const double* layerRect = in + kInLayerRect;
            const double offsetX = std::fabs(paramAt(off.shadow, 0));
            const double offsetY = std::max(std::fabs(paramAt(off.shadow, 1)),
                    std::fabs(paramAt(off.ring, 0)));
            const double left = std::floor((std::min(materialRect[0], layerRect[0]) - offsetX) * dpr - margin);
            const double top = std::floor((std::min(materialRect[1], layerRect[1]) - offsetY) * dpr - margin);
            const double right = std::ceil((std::max(materialRect[0] + materialRect[2],
                    layerRect[0] + layerRect[2]) + offsetX) * dpr + margin);
            const double bottom = std::ceil((std::max(materialRect[1] + materialRect[3],
                    layerRect[1] + layerRect[3]) + offsetY) * dpr + margin);
            const int fieldW = static_cast<int>(right - left);
            const int fieldH = static_cast<int>(bottom - top);
            std::array<float, 18> generated = {};
            for (int i = 0; i < 2; i++) {
                for (int j = 0; j < 4; j++) generated[i * 8 + j] = paramAt(off.groupRect, i * 4 + j);
                generated[i * 8 + 4] = paramAt(off.groupInfo, i * 2);
                generated[i * 8 + 7] = 1 / dpr;
            }
            generated[16] = dpr;
            generated[17] = -1;
            const float sigma = static_cast<float>(radius * dpr);
            bodyField = fields_.get(parent, slot,
                    {static_cast<float>(left), static_cast<float>(top), fieldW, fieldH,
                     sigma, generated, dpr, SkTileMode::kDecal});
            if (!bodyField) return false;
        }
        double divisor = 1;
        const bool hasFullResRetained = backdrop && retained && *retained &&
                (*retained)->key.image == backdrop->uniqueID() &&
                (*retained)->key.width == w0 && (*retained)->key.height == h0 &&
                (*retained)->key.capture[0] == in[kInCapture] &&
                (*retained)->key.capture[1] == in[kInCapture + 1] &&
                (*retained)->key.capture[2] == in[kInCapture + 2] &&
                (*retained)->key.capture[3] == in[kInCapture + 3];
        // a changing union needs the native capture density: reducing each
        // member independently gives the shared field different blur samples.
        if (slot >= 0 && in[kInGrouped] == 0 && !hasFullResRetained) {
            const double* lanes = peach_scene::scene_doubles + slot * peach_scene::kF64Stride;
            const double cx = paramAt(off.center, 0), cy = paramAt(off.center, 1);
            const double hx = paramAt(off.halfSize, 0), hy = paramAt(off.halfSize, 1);
            SkPoint corners[4] = {{static_cast<float>(cx - hx), static_cast<float>(cy - hy)},
                                  {static_cast<float>(cx + hx), static_cast<float>(cy - hy)},
                                  {static_cast<float>(cx - hx), static_cast<float>(cy + hy)},
                                  {static_cast<float>(cx + hx), static_cast<float>(cy + hy)}};
            canvas->getTotalMatrix().mapPoints(corners);
            std::array<double, 8> points;
            for (int i = 0; i < 4; i++) {
                points[i * 2] = corners[i].x() / in[kInRenderDpr];
                points[i * 2 + 1] = corners[i].y() / in[kInRenderDpr];
            }
            divisor = motion_.sample(slot, in[kInMotionId], reinterpret_cast<uintptr_t>(parent),
                    in[kInMotionTime], points, lanes[peach_scene::kGlassMotionSpeed],
                    lanes[peach_scene::kGlassMotionHoldMs], lanes[peach_scene::kGlassMotionDivisor]);
            // glass still forming or dissolving shows part of its backdrop unblurred. below these
            // steps a reduced copy shows more error than it does under fully formed glass.
            const double formed = paramAt(off.fillOn);
            if (formed > 0 && formed < 0.9) divisor = std::min(divisor, formed < 0.7 ? 1.0 : 2.0);
        }
        moving_ = divisor > 1;
        if (!backdrop) return true;

#if !defined(SK_GRAPHITE) && !PEACH_CPU_GLASS_RASTER
        RasterResults::Pending pending;
        auto match = RasterResults::Match::fresh;
        if (!moving_) {
            SkRect area = rectAt(in + kInMaterialRect);
            area.join(rectAt(in + kInLayerRect));
            const size_t used = kInValues + total + outerCount + glowSize;
            match = raster_.begin(canvas, parent, area,
                                  {{in, used * sizeof(double)},
                                   {in + kInFieldGaussian, 4 * sizeof(double)},
                                   {in + kInRenderDpr, sizeof(double)}},
                                  {backdrop}, in[kInMotionId], pending);
            if (match == RasterResults::Match::hit) return true;
        }
#endif
        const auto raster = [&]() -> bool {
            const auto sample = [&](SkFilterMode filter) {
                return SkImageShader::MakeSubset(sk_ref_sp(backdrop),
                        SkRect::Make(level ? backdrop->dimensions() : crop),
                        SkTileMode::kClamp, SkTileMode::kClamp, SkSamplingOptions(filter), nullptr);
            };
            sk_sp<SkShader> source = sample(SkFilterMode::kLinear);
            if (outerCount != 0) {
                SkRuntimeEffect::ChildPtr child[] = {source};
                source = fx.outerWarp->makeShader(floats(values + total, outerCount), child);
                if (!source) return false;
            }
            double capture[4];
            std::copy(in + kInCapture, in + kInCapture + 4, capture);
            if (moving_) {
                reducedBuf_.assign(values, values + counts[0]);
                const auto scaleAt = [&](int offset, int component, double scale) {
                    reducedBuf_[offset - kHead + component] *= scale;
                };
                const int width = static_cast<int>(std::ceil(w0 / divisor));
                const int height = static_cast<int>(std::ceil(h0 / divisor));
                // preserve current-frame device-to-capture mapping after rounding
                // texture dimensions. radii stay in the new capture's texel units.
                const double sx = w0 / (width * divisor);
                const double sy = h0 / (height * divisor);
                scaleAt(off.uvA, 0, sx);
                scaleAt(off.uvA, 1, sy);
                scaleAt(off.uvA, 2, sx);
                scaleAt(off.uvA, 3, sy);
                scaleAt(off.uvB, 0, sx);
                scaleAt(off.uvB, 1, sy);
                scaleAt(off.blurRadius, 0, 1 / divisor);
                scaleAt(off.fill, 0, 1 / divisor);
                scaleAt(off.bleed, 2, 1 / divisor);
                values = reducedBuf_.data();
                capture[2] *= divisor;
                capture[3] = std::sqrt(std::max(0.0, std::min(2 - 4 / capture[2], 1.0)));
                w0 = width;
                h0 = height;
            }
            const double blurRadius = paramAt(off.blurRadius);
            const double d0 = paramAt(off.blurDist, 0), d1 = paramAt(off.blurDist, 1);
            const double d2 = paramAt(off.blurDist, 2), d3 = paramAt(off.blurDist, 3);
            double radiusBound = 0;
            if (d0 <= d1 && d1 <= d2 && d2 <= d3) {
                double cur = paramAt(off.blurAlpha, 0);
                radiusBound = std::max(0.0, cur * blurRadius);
                const double dists[4] = {d0, d1, d2, d3};
                for (int i = 0; i < 3; i++) {
                    if (dists[i + 1] != dists[i]) {
                        cur -= paramAt(off.blurAlpha, i + 1);
                        radiusBound = std::max(radiusBound, cur * blurRadius);
                    }
                }
            } else {
                double alphaMagnitude = 0;
                for (int i = 0; i < 4; i++) alphaMagnitude += std::fabs(paramAt(off.blurAlpha, i));
                radiusBound = alphaMagnitude * std::fabs(blurRadius);
            }
            if (paramAt(off.fillOn) > 0) radiusBound = std::max(radiusBound, paramAt(off.fill));
            if (paramAt(off.bleedMix, 2) != 0) radiusBound = std::max(radiusBound, paramAt(off.bleed, 2));
            const int sampledDepth = sampledDepthFor(radiusBound);
            if (level && outerCount == 0) {
                const double renderDpr = std::max(1.0, in[kInRenderDpr]);
                // 3.5-sigma Gaussian kernel reach in capture texels plus bilinear tap margin
                const double blurReach =
                        (3.5 * radiusBound + 4.0) * (capture[2] / renderDpr);
                const double dispReach = std::max({std::fabs(paramAt(off.refr, 0)),
                                                   std::fabs(paramAt(off.refr, 2)),
                                                   std::fabs(paramAt(off.bleed, 0))});
                lastLocalReachPt_ = blurReach + dispReach + 2.0;
            }
            const LevelBackdrops::Shared* shared =
                    level ? LevelBackdrops::pyramid(*level, parent, capture[2], capture[3],
                                                    sampledDepth, sampledField, radiusBound)
                          : nullptr;
            if (level && !shared) return false;
            // joined members already share their sharp capture. keep its
            // quantized pyramid too, independently of each member's shading.
            const uint32_t backdropId = backdrop->uniqueID();
            const SkRuntimeEffect* warpFx = outerCount ? fx.outerWarp.get() : nullptr;
            const double* outerVals = in + kInValues + total;
            const auto matchesKey = [&](const peach_glass::GlassPyramidKey& k) {
                return k.image == backdropId && k.width == w0 && k.height == h0 &&
                       k.sampledDepth == sampledDepth && k.outerWarpEffect == warpFx &&
                       k.capture[0] == capture[0] && k.capture[1] == capture[1] &&
                       k.capture[2] == capture[2] && k.capture[3] == capture[3] &&
                       k.outerWarp.size() == static_cast<size_t>(outerCount) &&
                       (outerCount == 0 ||
                        std::equal(k.outerWarp.begin(), k.outerWarp.end(), outerVals));
            };
            const Pyramid* pyramid = shared ? &shared->pyramid : nullptr;
            if (retained && *retained && matchesKey((*retained)->key))
                pyramid = &(*retained)->pyramid;
            if (!pyramid) {
                auto found = std::find_if(pyramids_.begin(), pyramids_.end(),
                        [&](const FramePyramid& entry) {
                            return entry.parent == parent && matchesKey(entry.key);
                        });
                if (found == pyramids_.end()) {
                    Pyramid built;
#if PEACH_CPU_GLASS_RASTER
                    const bool rasterBuilt =
                            outerCount == 0 &&
                            raster_eval::capturePyramidRaster(parent, backdrop, capture, w0, h0,
                                                              sampledDepth, SkTileMode::kClamp,
                                                              built);
#else
                    constexpr bool rasterBuilt = false;
#endif
                    if (!rasterBuilt) {
                        built = capturePyramid(parent, source, capture, w0, h0, sampledDepth);
                    }
                    if (!built.level0 || !built.atlas) return false;
                    peach_glass::GlassPyramidKey pyramidKey = {
                            backdropId, {capture[0], capture[1], capture[2], capture[3]},
                            w0, h0, sampledDepth, warpFx,
                            std::vector<double>(outerVals, outerVals + outerCount)};
                    if (pyramids_.size() >= 8) pyramids_.erase(pyramids_.begin());
                    pyramids_.push_back({parent, std::move(pyramidKey), std::move(built)});
                    found = std::prev(pyramids_.end());
                }
                pyramid = &found->pyramid;
                if (retained)
                    *retained = std::make_shared<const peach_glass::GlassBackdropCache::UIKitPyramid>(
                            peach_glass::GlassBackdropCache::UIKitPyramid{found->key, *pyramid});
            }
            const auto& rects = pyramid->rects;
            const auto& level0 = pyramid->level0;
            const auto& atlas = pyramid->atlas;

            const double* tintVals = in + kInValues + counts[0];
            const double* hlVals = tintVals + counts[1] + counts[2];
            const bool hasTint = in[kInTint] != 0 && counts[1] >= 1 && counts[2] == 18;
            const bool hasHl = counts[3] >= 15 && counts[4] == 18;
            bool localTint = false;
            if (hasTint && in[kInGrouped] == 1) {
                const int count = static_cast<int>(paramAt(off.groupCount));
                for (int i = 0; i < count; ++i)
                    localTint |= paramAt(off.groupInfo, i * 2 + 1) < 0;
            }
            const bool fuse = !localTint && backdropIsDst && (hasTint || hasHl) && fx.fusedMaterial;
            const SkPMColor4f scrim = level ? level->scrim.premul() : SkPMColor4f{0, 0, 0, 0};
            const size_t baseSize = static_cast<size_t>(kMaxLevels * 4 + 1 + counts[0]);
            materialBuf_.resize(fuse ? baseSize + 71 : baseSize + 4);
            std::copy(rects.begin(), rects.end(), materialBuf_.begin());
            materialBuf_[kMaxLevels * 4] = static_cast<double>(pyramid->depth);
            std::copy(values, values + counts[0], materialBuf_.begin() + kMaxLevels * 4 + 1);
            if (shared) {
                const double ratio = capture[2] / shared->factor;
                if (ratio != 1.0) {
                    materialBuf_[off.blurRadius] *= ratio;
                    materialBuf_[off.fill] *= ratio;
                    materialBuf_[off.bleed + 2] *= ratio;
                }
                // the lod clamp of the glass's own capture, whose chain halves
                // to a texel
                int chain = 1;
                for (int w = static_cast<int>(std::ceil(w0 * ratio)),
                         h = static_cast<int>(std::ceil(h0 * ratio));
                     chain < kMaxLevels && (w > 1 || h > 1); chain++) {
                    w = std::max(1, w / 2);
                    h = std::max(1, h / 2);
                }
                materialBuf_[kMaxLevels * 4] = chain;
                // uv spans the capture's w0 x h0 texels from its origin; the
                // shared level0 spans the padded surface from zero
                double* uvA = materialBuf_.data() + off.uvA;
                double* uvB = materialBuf_.data() + off.uvB;
                const double sx = static_cast<double>(w0) * ratio / shared->width;
                const double sy = static_cast<double>(h0) * ratio / shared->height;
                uvA[0] *= sx;
                uvA[1] *= sy;
                uvA[2] *= sx;
                uvA[3] *= sy;
                uvB[0] = uvB[0] * sx + capture[0] / (shared->width * shared->factor);
                uvB[1] = uvB[1] * sy + capture[1] / (shared->height * shared->factor);
            }
            const SkRect materialRect = rectAt(in + kInMaterialRect);
            const SkRect layers = rectAt(in + kInLayerRect);
            if (fuse) {
                double* extra = materialBuf_.data() + baseSize;
                std::fill_n(extra, 71, 0.0);
                extra[0] = shared ? 0.0 : capture[0];
                extra[1] = shared ? 0.0 : capture[1];
                extra[2] = shared ? shared->factor : capture[2];
                extra[3] = materialRect.left();
                extra[4] = materialRect.top();
                extra[5] = materialRect.right();
                extra[6] = materialRect.bottom();
                extra[7] = layers.left();
                extra[8] = layers.top();
                extra[9] = layers.right();
                extra[10] = layers.bottom();
                if (hasTint) {
                    extra[11] = 1.0;
                    extra[12] = tintVals[counts[1] - 1];
                    std::copy(tintVals + counts[1], tintVals + counts[1] + 18, extra + 13);
                }
                if (hasHl) {
                    extra[31] = 1.0;
                    std::copy(hlVals + counts[3] - 15, hlVals + counts[3], extra + 32);
                    std::copy(hlVals + counts[3], hlVals + counts[3] + 18, extra + 47);
                }
                extra[65] = scrim.fR;
                extra[66] = scrim.fG;
                extra[67] = scrim.fB;
                extra[68] = scrim.fA;
                extra[69] = static_cast<double>(level ? backdrop->width() : crop.width()) - 0.5;
                extra[70] = static_cast<double>(level ? backdrop->height() : crop.height()) - 0.5;
            } else {
                materialBuf_[baseSize + 0] = scrim.fR;
                materialBuf_[baseSize + 1] = scrim.fG;
                materialBuf_[baseSize + 2] = scrim.fB;
                materialBuf_[baseSize + 3] = scrim.fA;
            }
#if PEACH_CPU_GLASS_RASTER
            {
                const bool hasGlow = glowCount != 0;
                const double* glow = in + kInValues + total + outerCount;
                const raster_eval::GlassDrawArgs drawArgs{
                        off.raster,
                        level ? level->scrim.premul() : SkPMColor4f{0, 0, 0, 0},
                        bodyField.get(),
                        materialBuf_.data(),
                        materialBuf_.size(),
                        baseSize,
                        level0.get(),
                        atlas.get(),
                        backdrop,
                        materialRect,
                        layers,
                        in[kInGrouped] != 0,
                        in[kInShapeCorners] != 0,
                        fuse,
                        hasTint, localTint,
                        hasTint ? tintVals[counts[1] - 1] : 0.0,
                        hasTint ? tintVals + counts[1] : nullptr,
                        hasHl,
                        hasHl ? hlVals + counts[3] - 15 : nullptr,
                        hasHl ? hlVals + counts[3] : nullptr,
                        hasGlow,
                        hasGlow ? glow[glowCount - 1] : 0.0,
                        hasGlow ? glow + glowCount : nullptr,
                };
                if (raster_eval::drawGlassMaterialRaster(canvas, parent, drawArgs)) return true;
            }
#endif
            SkRuntimeEffect::ChildPtr materialChildren[4];
            size_t materialChildCount = 0;
            materialChildren[materialChildCount++] = clampLinear(level0);
            materialChildren[materialChildCount++] = clampLinear(atlas);
            if (sampledField) materialChildren[materialChildCount++] = bodyField;
            SkRuntimeEffect::ChildPtr shapeChildren[1];
            const size_t shapeChildCount = sampledField ? 1 : 0;
            if (sampledField) shapeChildren[0] = bodyField;
            const SkSpan<SkRuntimeEffect::ChildPtr> shapeSpan(shapeChildren, shapeChildCount);
            if (fuse) {
                // clamp to crop in sksl (bgMax) so bucketed backdrop snapshots always hit
                // kHWImageShader instead of splitting pipelines with kImageShaderClamp.
                materialChildren[materialChildCount++] = backdrop->makeShader(
                        SkTileMode::kClamp, SkTileMode::kClamp,
                        SkSamplingOptions(SkFilterMode::kNearest));
                sk_sp<SkShader> shader = fx.fusedMaterial->makeShader(
                        floats(materialBuf_.data(), static_cast<int>(materialBuf_.size())),
                        SkSpan<SkRuntimeEffect::ChildPtr>(materialChildren, materialChildCount));
                if (!shader) return false;
                SkPaint paint;
                paint.setShader(std::move(shader));
                SkRect drawBounds = materialRect;
                drawBounds.join(layers);
                bool drewSplit = false;
                const sk_sp<SkRuntimeEffect> flatFx = flatInteriorEffect();
                const SkMatrix& ctm = canvas->getTotalMatrix();
                if (flatFx && !sampledField && in[kInGrouped] == 0 && in[kInShapeArrow] == 0 &&
                    ctm.isScaleTranslate() && ctm.getScaleX() > 0 && ctm.getScaleY() > 0) {
                    const auto matVal = [&](int o, int c = 0) {
                        return o >= 0 ? materialBuf_[static_cast<size_t>(o + c)] : 0.0;
                    };
                    const double cx = matVal(off.center, 0), cy = matVal(off.center, 1);
                    const double hx = matVal(off.halfSize, 0), hy = matVal(off.halfSize, 1);
                    const double px = matVal(off.px);
                    double cr[4] = {};
                    if (in[kInShapeCorners] != 0 && off.cornerRadii >= 0) {
                        for (int i = 0; i < 4; i++) cr[i] = std::max(0.0, matVal(off.cornerRadii, i));
                    } else {
                        const double r = std::max(0.0, matVal(off.radius));
                        cr[0] = cr[1] = cr[2] = cr[3] = r;
                    }
                    const double maxR = std::max({cr[0], cr[1], cr[2], cr[3]});
                    bool canSplit = maxR <= 0.0 || (hx >= 1.528665 * maxR && hy >= 1.528665 * maxR);
                    double mEdge = 2.0 * px + 1.0;
                    if (canSplit && matVal(off.refr, 0) != 0.0) {
                        const double invH = matVal(off.refr, 1);
                        if (invH <= 0.0) canSplit = false;
                        else mEdge = std::max(mEdge, 1.0 / invH + 0.5);
                    }
                    if (canSplit && matVal(off.refrOpacity) > 0.0) {
                        const double rt0 = matVal(off.refrT, 0), rt1 = matVal(off.refrT, 1);
                        if (rt1 <= rt0) canSplit = false;
                        else mEdge = std::max(mEdge, -rt0 + 0.5);
                    }
                    if (canSplit && matVal(off.bleedMix, 2) != 0.0) {
                        const double bm0 = matVal(off.bleedMix, 0), bm1 = matVal(off.bleedMix, 1);
                        if (bm1 <= bm0) canSplit = false;
                        else mEdge = std::max(mEdge, -bm0 + 0.5);
                    }
                    double mRingX = 0.0, mRingY = 0.0;
                    if (canSplit && matVal(off.ring, 3) > 0.0) {
                        const double rBase = std::max(matVal(off.ring, 1), 0.0) +
                                             2.84 * std::max(matVal(off.ring, 2), 1e-6) + 0.5;
                        mRingX = rBase;
                        mRingY = std::fabs(matVal(off.ring, 0)) + rBase;
                    }
                    if (canSplit && matVal(off.kfh, 2) > 0.0 && matVal(off.kfhFlags, 0) <= 0.5) {
                        mEdge = std::max(mEdge, matVal(off.kfh, 2) + matVal(off.kfh2, 1) + 2.0 * px + 0.5);
                    }
                    if (canSplit && hasHl) {
                        const double* hl = hlVals + counts[3] - 15;
                        const double maxHl = std::max({hl[2], hl[3], hl[4], hl[5]});
                        mEdge = std::max(mEdge, maxHl + 2.0 * px + 0.5);
                    }
                    if (canSplit && hasTint) {
                        const double fillOff = tintVals[counts[1] - 1];
                        mEdge = std::max(mEdge, std::max(0.0, fillOff) + 2.0 * px + 0.5);
                    }
                    if (canSplit) {
                        const double rsTop = 1.528665 * std::max(cr[0], cr[1]);
                        const double rsBot = 1.528665 * std::max(cr[2], cr[3]);
                        const double rsLeft = 1.528665 * std::max(cr[0], cr[3]);
                        const double rsRight = 1.528665 * std::max(cr[1], cr[2]);
                        // inside |y| <= hy - rs, continuousShapeSdf differs from box distance only
                        // by rs * half-precision rounding on |x| > hx - rs; enforce side rs inset
                        // only when a steep blur gradient could amplify that into a visible step.
                        const double blurSpan = std::fabs(matVal(off.blurDist, 1) - matVal(off.blurDist, 0));
                        const double blurSlope = blurSpan > 1e-4
                                ? std::fabs(matVal(off.blurAlpha, 1) * matVal(off.blurRadius)) / blurSpan
                                : 0.0;
                        const bool needSideRs = std::max(rsLeft, rsRight) * 0.0005 * blurSlope >= 0.01;
                        const double insetL = std::max({mEdge, mRingX, needSideRs ? rsLeft : 0.0});
                        const double insetR = std::max({mEdge, mRingX, needSideRs ? rsRight : 0.0});
                        const double insetT = std::max({mEdge, mRingY, rsTop});
                        const double insetB = std::max({mEdge, mRingY, rsBot});
                        double x0 = std::max(cx - hx + insetL, static_cast<double>(materialRect.fLeft));
                        double y0 = std::max(cy - hy + insetT, static_cast<double>(materialRect.fTop));
                        double x1 = std::min(cx + hx - insetR, static_cast<double>(materialRect.fRight));
                        double y1 = std::min(cy + hy - insetB, static_cast<double>(materialRect.fBottom));
                        if (hasTint) {
                            x0 = std::max(x0, static_cast<double>(layers.fLeft));
                            y0 = std::max(y0, static_cast<double>(layers.fTop));
                            x1 = std::min(x1, static_cast<double>(layers.fRight));
                            y1 = std::min(y1, static_cast<double>(layers.fBottom));
                        }
                        const double sx = ctm.getScaleX(), tx = ctm.getTranslateX();
                        const double sy = ctm.getScaleY(), ty = ctm.getTranslateY();
                        x0 = (std::ceil(x0 * sx + tx) - tx) / sx;
                        y0 = (std::ceil(y0 * sy + ty) - ty) / sy;
                        x1 = (std::floor(x1 * sx + tx) - tx) / sx;
                        y1 = (std::floor(y1 * sy + ty) - ty) / sy;
                        x0 = std::max(x0, static_cast<double>(drawBounds.fLeft));
                        y0 = std::max(y0, static_cast<double>(drawBounds.fTop));
                        x1 = std::min(x1, static_cast<double>(drawBounds.fRight));
                        y1 = std::min(y1, static_cast<double>(drawBounds.fBottom));
                        const double iw = x1 - x0, ih = y1 - y0;
                        const double innerArea = iw > 0 && ih > 0 ? iw * ih : 0.0;
                        const double drawArea = static_cast<double>(drawBounds.width()) * drawBounds.height();
                        if (iw >= 48.0 && ih >= 48.0 &&
                            (innerArea >= 0.35 * drawArea || innerArea >= 20000.0)) {
                            flatBuf_.clear();
                            flatBuf_.reserve(122);
                            for (int i = 0; i < kMaxLevels * 4 + 1; i++)
                                flatBuf_.push_back(materialBuf_[static_cast<size_t>(i)]);
                            for (int i = 0; i < 4; i++) flatBuf_.push_back(matVal(off.uvA, i));
                            for (int i = 0; i < 2; i++) flatBuf_.push_back(matVal(off.uvB, i));
                            flatBuf_.push_back(cx);
                            flatBuf_.push_back(cy);
                            flatBuf_.push_back(hx);
                            flatBuf_.push_back(hy);
                            for (int i = 0; i < 4; i++) flatBuf_.push_back(matVal(off.blurAlpha, i));
                            for (int i = 0; i < 4; i++) flatBuf_.push_back(matVal(off.blurDist, i));
                            flatBuf_.push_back(matVal(off.blurRadius));
                            for (int i = 0; i < 4; i++) flatBuf_.push_back(matVal(off.fill, i));
                            flatBuf_.push_back(matVal(off.fillOn));
                            const double fillR = matVal(off.fill, 0);
                            const double rawFillLod = std::max(0.0, std::log2(fillR < 2.0 ? fillR * 0.5 + 1.0 : fillR));
                            const double maxLvl = std::max(0.0, materialBuf_[kMaxLevels * 4] - 1.0);
                            const double fillLod = std::clamp(rawFillLod, 0.0, maxLvl);
                            const int l0 = static_cast<int>(std::floor(fillLod));
                            const int l1 = std::min(l0 + 1, static_cast<int>(maxLvl));
                            for (int i = 0; i < 4; i++) flatBuf_.push_back(materialBuf_[static_cast<size_t>(l0 * 4 + i)]);
                            for (int i = 0; i < 4; i++) flatBuf_.push_back(materialBuf_[static_cast<size_t>(l1 * 4 + i)]);
                            flatBuf_.push_back(l0 == 0 ? 1.0 : 0.0);
                            flatBuf_.push_back(fillLod - static_cast<double>(l0));
                            flatBuf_.push_back(materialBuf_[2] > 0.0 ? rawFillLod * 0.25 / materialBuf_[2] : 0.0);
                            flatBuf_.push_back(materialBuf_[3] > 0.0 ? rawFillLod * 0.25 / materialBuf_[3] : 0.0);
                            for (int i = 0; i < 9; i++) flatBuf_.push_back(matVal(off.faceM, i));
                            for (int i = 0; i < 3; i++) flatBuf_.push_back(matVal(off.faceB, i));
                            flatBuf_.push_back(matVal(off.faceOpacity));
                            flatBuf_.push_back(matVal(off.maxLumaC));
                            flatBuf_.push_back(hasTint ? 1.0 : 0.0);
                            if (hasTint) {
                                const double* tm = tintVals + counts[1];
                                for (int i = 0; i < 18; i++) flatBuf_.push_back(tm[i]);
                            } else {
                                for (int i = 0; i < 18; i++) flatBuf_.push_back(0.0);
                            }
                            flatBuf_.push_back(scrim.fR);
                            flatBuf_.push_back(scrim.fG);
                            flatBuf_.push_back(scrim.fB);
                            flatBuf_.push_back(scrim.fA);
                            if (flatBuf_.size() * sizeof(float) == flatFx->uniformSize()) {
                                sk_sp<SkShader> flatShader = flatFx->makeShader(
                                        floats(flatBuf_.data(), static_cast<int>(flatBuf_.size())),
                                        SkSpan<SkRuntimeEffect::ChildPtr>(materialChildren, 2));
                                if (flatShader) {
                                    const float fx0 = static_cast<float>(x0), fy0 = static_cast<float>(y0);
                                    const float fx1 = static_cast<float>(x1), fy1 = static_cast<float>(y1);
                                    if (fy0 > drawBounds.fTop)
                                        canvas->drawRect(SkRect::MakeLTRB(drawBounds.fLeft, drawBounds.fTop, drawBounds.fRight, fy0), paint);
                                    if (fy1 < drawBounds.fBottom)
                                        canvas->drawRect(SkRect::MakeLTRB(drawBounds.fLeft, fy1, drawBounds.fRight, drawBounds.fBottom), paint);
                                    if (fx0 > drawBounds.fLeft)
                                        canvas->drawRect(SkRect::MakeLTRB(drawBounds.fLeft, fy0, fx0, fy1), paint);
                                    if (fx1 < drawBounds.fRight)
                                        canvas->drawRect(SkRect::MakeLTRB(fx1, fy0, drawBounds.fRight, fy1), paint);
                                    SkPaint flatPaint;
                                    flatPaint.setShader(std::move(flatShader));
                                    flatPaint.setBlendMode(SkBlendMode::kSrc);
                                    canvas->drawRect(SkRect::MakeLTRB(fx0, fy0, fx1, fy1), flatPaint);
                                    drewSplit = true;
                                }
                            }
                        }
                    }
                }
                if (!drewSplit) canvas->drawRect(drawBounds, paint);
            } else {
                sk_sp<SkShader> shader = fx.material->makeShader(
                        floats(materialBuf_.data(), static_cast<int>(materialBuf_.size())),
                        SkSpan<SkRuntimeEffect::ChildPtr>(materialChildren, materialChildCount));
                if (!shader) return false;
                SkPaint paint;
                paint.setShader(std::move(shader));
                canvas->drawRect(materialRect, paint);

                if (in[kInTint] != 0) {
                    if (!vibrantLayer(canvas, fx, fx.tint->makeShader(floats(tintVals, counts[1]), shapeSpan),
                                      tintVals + counts[1], counts[2], layers)) {
                        return false;
                    }
                }
                if (counts[3] != 0 &&
                    !vibrantLayer(canvas, fx, fx.highlight->makeShader(floats(hlVals, counts[3]), shapeSpan),
                                  hlVals + counts[3], counts[4], layers)) return false;
            }
            if (glowCount != 0) {
                if (!fx.interactionGlow) return false;
                const double* glow = in + kInValues + total + outerCount;
                return vibrantLayer(canvas, fx,
                        fx.interactionGlow->makeShader(floats(glow, glowCount), shapeSpan),
                        glow + glowCount, 18, layers);
            }
            return true;
        };
        const bool result = raster();
#if !defined(SK_GRAPHITE) && !PEACH_CPU_GLASS_RASTER
        if (result && match == RasterResults::Match::miss)
            raster_.store(canvas, std::move(pending));
#endif
        return result;
    }

private:
    struct FramePyramid {
        SkSurface* parent;
        peach_glass::GlassPyramidKey key;
        Pyramid pyramid;
    };
    std::vector<FramePyramid> pyramids_;
    SdfFieldCache fields_;
    std::vector<double> reducedBuf_;
    std::vector<double> materialBuf_;
    std::vector<double> flatBuf_;
    LevelBackdrops levels_;
#if !defined(SK_GRAPHITE)
    RasterResults raster_;
#endif
    GlassMotion motion_;
    bool moving_ = false;
    double lastLocalReachPt_ = INFINITY;
    double in_[kInCapacity] = {};
};

}  // namespace peach_uikit_glass

#endif  // PEACH_PAINT_GLASS_MATERIAL_H_
