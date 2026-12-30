#include "frame_core.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace peach::world::core {
namespace {

inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

inline float lerpf(float a, float b, float t) {
  return a + (b - a) * t;
}

inline Vec3 lerpVec3(Vec3 a, Vec3 b, float t) {
  return {lerpf(a.x, b.x, t), lerpf(a.y, b.y, t), lerpf(a.z, b.z, t)};
}

inline Vec3 normalize3(Vec3 v) {
  const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  return len > 1e-8f ? Vec3{v.x / len, v.y / len, v.z / len} : Vec3{0, 0, 1};
}

inline Vec3 cross3(Vec3 a, Vec3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float dot3(Vec3 a, Vec3 b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 quatRotate(Vec4 q, Vec3 v) {
  const float tx = 2.f * (q.y * v.z - q.z * v.y);
  const float ty = 2.f * (q.z * v.x - q.x * v.z);
  const float tz = 2.f * (q.x * v.y - q.y * v.x);
  return {
      v.x + q.w * tx + (q.y * tz - q.z * ty),
      v.y + q.w * ty + (q.z * tx - q.x * tz),
      v.z + q.w * tz + (q.x * ty - q.y * tx),
  };
}

inline Vec4 quatMul(Vec4 a, Vec4 b) {
  return {
      a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
      a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
      a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
      a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
  };
}

inline Vec4 quatNlerp(Vec4 a, Vec4 b, float t) {
  const float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  const float s = d < 0.f ? -1.f : 1.f;
  Vec4 r{
      lerpf(a.x * s, b.x, t),
      lerpf(a.y * s, b.y, t),
      lerpf(a.z * s, b.z, t),
      lerpf(a.w * s, b.w, t),
  };
  const float len = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
  if (len > 1e-8f) {
    r.x /= len;
    r.y /= len;
    r.z /= len;
    r.w /= len;
  } else {
    r = {0, 0, 0, 1};
  }
  return r;
}

inline uint32_t floatBits(float v) {
  uint32_t out = 0;
  std::memcpy(&out, &v, sizeof(out));
  return out;
}

inline uint32_t quantizePow2(uint32_t size, uint32_t maxSize) {
  uint32_t s = 256;
  while (s * 2 <= size && s * 2 <= maxSize) s *= 2;
  return s > maxSize ? maxSize : s;
}

inline Mat4 lookAtMat(Vec3 eye, Vec3 target, Vec3 upHint) {
  const Vec3 z = normalize3({eye.x - target.x, eye.y - target.y, eye.z - target.z});
  Vec3 up = upHint;
  if (std::fabs(dot3(z, up)) > 0.999f) up = {0, 0, 1};
  const Vec3 x = normalize3(cross3(up, z));
  const Vec3 y = cross3(z, x);
  Mat4 out{};
  out.m[0] = x.x;  out.m[1] = y.x;  out.m[2] = z.x;  out.m[3] = 0;
  out.m[4] = x.y;  out.m[5] = y.y;  out.m[6] = z.y;  out.m[7] = 0;
  out.m[8] = x.z;  out.m[9] = y.z;  out.m[10] = z.z; out.m[11] = 0;
  out.m[12] = -dot3(x, eye);
  out.m[13] = -dot3(y, eye);
  out.m[14] = -dot3(z, eye);
  out.m[15] = 1;
  return out;
}

inline Mat4 orthoBounds(float l, float r, float b, float t, float n, float f) {
  Mat4 out{};
  out.m[0] = 2.f / (r - l);
  out.m[5] = 2.f / (t - b);
  out.m[10] = 1.f / (n - f);
  out.m[12] = -(r + l) / (r - l);
  out.m[13] = -(t + b) / (t - b);
  out.m[14] = n / (n - f);
  out.m[15] = 1.f;
  return out;
}

inline void resolveNode(uint32_t idx, uint32_t extent, const uint8_t* active,
    const uint32_t* parentSlot, const float* prevPos, const float* curPos, const float* prevRot,
    const float* curRot, const float* prevScale, const float* curScale, float alpha,
    float* outPos, float* outRot, float* outScale, uint8_t* visited) {
  if (visited[idx]) return;
  visited[idx] = 1;
  const uint32_t p3 = idx * 3;
  const uint32_t r4 = idx * 4;
  const Vec3 lp = lerpVec3({prevPos[p3], prevPos[p3 + 1], prevPos[p3 + 2]},
      {curPos[p3], curPos[p3 + 1], curPos[p3 + 2]}, alpha);
  const Vec4 lr = quatNlerp({prevRot[r4], prevRot[r4 + 1], prevRot[r4 + 2], prevRot[r4 + 3]},
      {curRot[r4], curRot[r4 + 1], curRot[r4 + 2], curRot[r4 + 3]}, alpha);
  const Vec3 ls = lerpVec3({prevScale[p3], prevScale[p3 + 1], prevScale[p3 + 2]},
      {curScale[p3], curScale[p3 + 1], curScale[p3 + 2]}, alpha);

  const uint32_t parent = parentSlot ? parentSlot[idx] : UINT32_MAX;
  if (parent >= extent || !active[parent] || parent == idx) {
    outPos[p3] = lp.x;  outPos[p3 + 1] = lp.y;  outPos[p3 + 2] = lp.z;
    outRot[r4] = lr.x;  outRot[r4 + 1] = lr.y;  outRot[r4 + 2] = lr.z;  outRot[r4 + 3] = lr.w;
    outScale[p3] = ls.x; outScale[p3 + 1] = ls.y; outScale[p3 + 2] = ls.z;
    return;
  }
  if (!visited[parent]) {
    resolveNode(parent, extent, active, parentSlot, prevPos, curPos, prevRot, curRot, prevScale,
        curScale, alpha, outPos, outRot, outScale, visited);
  }
  const uint32_t pp3 = parent * 3;
  const uint32_t pr4 = parent * 4;
  const Vec3 ps{outScale[pp3], outScale[pp3 + 1], outScale[pp3 + 2]};
  const Vec4 pr{outRot[pr4], outRot[pr4 + 1], outRot[pr4 + 2], outRot[pr4 + 3]};
  const Vec3 rotated = quatRotate(pr, {lp.x * ps.x, lp.y * ps.y, lp.z * ps.z});
  outPos[p3] = outPos[pp3] + rotated.x;
  outPos[p3 + 1] = outPos[pp3 + 1] + rotated.y;
  outPos[p3 + 2] = outPos[pp3 + 2] + rotated.z;
  const Vec4 wr = quatMul(pr, lr);
  outRot[r4] = wr.x; outRot[r4 + 1] = wr.y; outRot[r4 + 2] = wr.z; outRot[r4 + 3] = wr.w;
  outScale[p3] = ps.x * ls.x;
  outScale[p3 + 1] = ps.y * ls.y;
  outScale[p3 + 2] = ps.z * ls.z;
}

inline void blendLook(const VolumeInput& v, float w, ResolvedLook& out) {
  if (w <= 0.f) return;
  const auto& s = v.values;
  if (v.flags & 1u) {
    out.skyZenith = lerpVec3(out.skyZenith, s.skyZenith, w);
    out.skyHorizon = lerpVec3(out.skyHorizon, s.skyHorizon, w);
    out.skyGround = lerpVec3(out.skyGround, s.skyGround, w);
    out.skyClouds = lerpf(out.skyClouds, s.skyClouds, w);
    out.skyCloudSpeed.x = lerpf(out.skyCloudSpeed.x, s.skyCloudSpeed.x, w);
    out.skyCloudSpeed.y = lerpf(out.skyCloudSpeed.y, s.skyCloudSpeed.y, w);
  }
  if (v.flags & 2u) {
    out.ambientColor = lerpVec3(out.ambientColor, s.ambientColor, w);
    out.ambientIntensity = lerpf(out.ambientIntensity, s.ambientIntensity, w);
    if (w >= 0.5f) out.ambientHemisphere = s.ambientHemisphere;
  }
  if (v.flags & 64u) {
    out.environmentDiffuse = lerpf(out.environmentDiffuse, s.environmentDiffuse, w);
    out.environmentSpecular = lerpf(out.environmentSpecular, s.environmentSpecular, w);
  }
  if (v.flags & 4u) {
    out.fogColor = lerpVec3(out.fogColor, s.fogColor, w);
    out.fogNear = lerpf(out.fogNear, s.fogNear, w);
    out.fogFar = lerpf(out.fogFar, s.fogFar, w);
    out.fogDensity = lerpf(out.fogDensity, s.fogDensity, w);
    out.fogHeight = lerpf(out.fogHeight, s.fogHeight, w);
    out.fogFalloff = lerpf(out.fogFalloff, s.fogFalloff, w);
    out.fogSunScatter = lerpf(out.fogSunScatter, s.fogSunScatter, w);
  }
  if (v.flags & 8u) {
    out.ev100 = lerpf(out.ev100, s.ev100, w);
    out.exposureCompensation = lerpf(out.exposureCompensation, s.exposureCompensation, w);
  }
  if (v.flags & 16u) {
    out.bloomEnabled = 1;
    out.bloomIntensity = lerpf(out.bloomIntensity, s.bloomIntensity, w);
    out.bloomThreshold = lerpf(out.bloomThreshold, s.bloomThreshold, w);
    out.bloomKnee = lerpf(out.bloomKnee, s.bloomKnee, w);
    out.bloomRadius = lerpf(out.bloomRadius, s.bloomRadius, w);
  }
  if ((v.flags & 32u) && w >= 0.5f) {
    out.tonemapCurve = s.tonemapCurve;
  }
  if (v.flags & 128u) {
    out.ao = {lerpf(out.ao.x, s.ao.x, w), lerpf(out.ao.y, s.ao.y, w)};
  }
  if (v.flags & 2048u) out.volumetricFog = lerpVec3(out.volumetricFog, s.volumetricFog, w);
  if (v.flags & 4096u) {
    out.depthOfField.x = out.depthOfField.y > 0.f
        ? lerpf(out.depthOfField.x, s.depthOfField.x, w) : s.depthOfField.x;
    out.depthOfField.y = lerpf(out.depthOfField.y, s.depthOfField.y, w);
  }
  if (v.flags & 8192u) out.motionBlur = lerpf(out.motionBlur, s.motionBlur, w);
  if (v.flags & 16384u) {
    out.ssr = {lerpf(out.ssr.x, s.ssr.x, w), lerpf(out.ssr.y, s.ssr.y, w),
        lerpf(out.ssr.z, s.ssr.z, w), lerpf(out.ssr.w, s.ssr.w, w)};
    out.ssrSteps = lerpf(out.ssrSteps, s.ssrSteps, w);
  }
  if (v.flags & 256u) {
    out.grade = {lerpf(out.grade.x, s.grade.x, w), lerpf(out.grade.y, s.grade.y, w),
        lerpf(out.grade.z, s.grade.z, w), lerpf(out.grade.w, s.grade.w, w)};
    out.lift = lerpVec3(out.lift, s.lift, w);
    out.gamma = lerpVec3(out.gamma, s.gamma, w);
    out.gain = lerpVec3(out.gain, s.gain, w);
    out.lutWeight *= 1.f - w;
    if (s.lut && (s.lut == out.lut || w >= out.lutWeight)) {
      out.lutWeight = w + (s.lut == out.lut ? out.lutWeight : 0.f);
      out.lut = s.lut;
    }
  }
  if (v.flags & 512u) {
    out.vignetteColor = lerpVec3(out.vignetteColor, s.vignetteColor, w);
    out.vignette = {lerpf(out.vignette.x, s.vignette.x, w), lerpf(out.vignette.y, s.vignette.y, w)};
  }
  if (v.flags & 1024u) {
    out.grain = {lerpf(out.grain.x, s.grain.x, w), lerpf(out.grain.y, s.grain.y, w)};
  }
}

} // namespace

float volumeWeight(const VolumeInput& volume, Vec3 eye) {
  if (!volume.shape) return volume.weight;
  const auto& pose = volume.pose;
  const auto& q = pose.rotation;
  const auto local = quatRotate({-q.x, -q.y, -q.z, q.w},
      {eye.x - pose.position.x, eye.y - pose.position.y, eye.z - pose.position.z});
  const Vec3 extent{std::max(1e-5f, std::abs(volume.extent.x * pose.scale.x)),
      std::max(1e-5f, std::abs(volume.extent.y * pose.scale.y)),
      std::max(1e-5f, std::abs(volume.extent.z * pose.scale.z))};
  const Vec3 outside{std::max(0.f, std::abs(local.x) - extent.x),
      std::max(0.f, std::abs(local.y) - extent.y), std::max(0.f, std::abs(local.z) - extent.z)};
  float distance = std::sqrt(dot3(outside, outside));
  if (volume.shape == 2) {
    const Vec3 scaled{local.x / extent.x, local.y / extent.y, local.z / extent.z};
    distance = std::max(0.f, std::sqrt(dot3(scaled, scaled)) - 1.f) * std::min({extent.x, extent.y, extent.z});
  }
  return volume.weight * (distance <= 0.f ? 1.f : volume.blend > 0.f ?
      1.f - clampf(distance / volume.blend, 0.f, 1.f) : 0.f);
}

namespace {
struct ShelfPacker {
  uint32_t atlasSize = 0;
  uint32_t x = 0;
  uint32_t y = 0;
  uint32_t rowH = 0;

  bool alloc(uint32_t size, uint16_t* outX, uint16_t* outY) {
    if (size > atlasSize) return false;
    if (x + size > atlasSize) {
      x = 0;
      y += rowH;
      rowH = 0;
    }
    if (y + size > atlasSize) return false;
    *outX = uint16_t(x);
    *outY = uint16_t(y);
    x += size;
    if (size > rowH) rowH = size;
    return true;
  }
};

} // namespace

void propagateInterpolatedHierarchy(uint32_t extent, const uint8_t* active,
    const uint32_t* parentSlot, const float* prevPos, const float* curPos, const float* prevRot,
    const float* curRot, const float* prevScale, const float* curScale, float alpha,
    float* outPos, float* outRot, float* outScale, uint8_t* visitedScratch) {
  std::memset(visitedScratch, 0, extent);
  for (uint32_t i = 0; i < extent; ++i) {
    if (!active[i]) continue;
    resolveNode(i, extent, active, parentSlot, prevPos, curPos, prevRot, curRot, prevScale,
        curScale, alpha, outPos, outRot, outScale, visitedScratch);
  }
}

void mat4Mul(const Mat4& a, const Mat4& b, Mat4* out) {
  Mat4 r{};
  for (uint32_t col = 0; col < 16; col += 4) {
    const float b0 = b.m[col], b1 = b.m[col + 1], b2 = b.m[col + 2], b3 = b.m[col + 3];
    r.m[col]     = a.m[0] * b0 + a.m[4] * b1 + a.m[8]  * b2 + a.m[12] * b3;
    r.m[col + 1] = a.m[1] * b0 + a.m[5] * b1 + a.m[9]  * b2 + a.m[13] * b3;
    r.m[col + 2] = a.m[2] * b0 + a.m[6] * b1 + a.m[10] * b2 + a.m[14] * b3;
    r.m[col + 3] = a.m[3] * b0 + a.m[7] * b1 + a.m[11] * b2 + a.m[15] * b3;
  }
  *out = r;
}

void makeViewFromPose(const Pose& pose, Mat4* outView, Vec3* outRight, Vec3* outUp,
    Vec3* outForward) {
  const Vec3 localRight = quatRotate(pose.rotation, {1, 0, 0});
  const Vec3 up = quatRotate(pose.rotation, {0, 1, 0});
  const Vec3 forward = quatRotate(pose.rotation, {0, 0, 1});
  const Vec3 right{-localRight.x, -localRight.y, -localRight.z};
  const Vec3 z{-forward.x, -forward.y, -forward.z};
  Mat4 v{};
  v.m[0] = right.x; v.m[1] = up.x; v.m[2] = z.x; v.m[3] = 0;
  v.m[4] = right.y; v.m[5] = up.y; v.m[6] = z.y; v.m[7] = 0;
  v.m[8] = right.z; v.m[9] = up.z; v.m[10] = z.z; v.m[11] = 0;
  v.m[12] = -dot3(right, pose.position);
  v.m[13] = -dot3(up, pose.position);
  v.m[14] = -dot3(z, pose.position);
  v.m[15] = 1;
  *outView = v;
  if (outRight) *outRight = right;
  if (outUp) *outUp = up;
  if (outForward) *outForward = forward;
}

void makePerspective(float fov, float aspect, float nearPlane, float farPlane, Vec2 viewOffset,
    const Vec4* clipPlane, Mat4* outProj) {
  Mat4 p{};
  const float f = float(1 / tangent(fov * 0.5f));
  p.m[0] = f / (aspect > 1e-5f ? aspect : 1e-5f);
  p.m[5] = f;
  p.m[8] = -viewOffset.x * 2.f;
  p.m[9] = viewOffset.y * 2.f;
  p.m[10] = farPlane / (nearPlane - farPlane);
  p.m[11] = -1.f;
  p.m[14] = (nearPlane * farPlane) / (nearPlane - farPlane);
  if (clipPlane && (clipPlane->x != 0.f || clipPlane->y != 0.f || clipPlane->z != 0.f || clipPlane->w != 0.f)) {
    const float sx = clipPlane->x > 0 ? 1.f : (clipPlane->x < 0 ? -1.f : 0.f);
    const float sy = clipPlane->y > 0 ? 1.f : (clipPlane->y < 0 ? -1.f : 0.f);
    const float qx = (sx + p.m[8]) / p.m[0];
    const float qy = (sy + p.m[9]) / p.m[5];
    const float qz = -1.f;
    const float qw = (1.f + p.m[10]) / p.m[14];
    const float d = clipPlane->x * qx + clipPlane->y * qy + clipPlane->z * qz + clipPlane->w * qw;
    if (std::fabs(d) >= 1e-6f) {
      const float scale = -1.f / d;
      p.m[2] = clipPlane->x * scale;
      p.m[6] = clipPlane->y * scale;
      p.m[10] = clipPlane->z * scale;
      p.m[14] = clipPlane->w * scale;
    }
  }
  *outProj = p;
}

[[gnu::noinline]] SinCos sinCos(double angle) {
  if (!(std::abs(angle) < 1e6)) return {0, 1};
  const double turns = std::floor(angle * .63661977236758134308 + .5);
  // pi / 2 in two parts, so the remainder keeps its low bits
  const double x = (angle - turns * 1.57079632673412561417) - turns * 6.07710050650619224932e-11, z = x * x;
  double sin = x * (1 + z * (-1. / 6 + z * (1. / 120 + z * (-1. / 5040 + z * (1. / 362880 +
      z * (-1. / 39916800 + z * (1. / 6227020800.)))))));
  double cos = 1 + z * (-1. / 2 + z * (1. / 24 + z * (-1. / 720 + z * (1. / 40320 +
      z * (-1. / 3628800 + z * (1. / 479001600 + z * (-1. / 87178291200.)))))));
  const int quarter = int(turns) & 3;
  if (quarter & 1) std::swap(sin, cos);
  return {quarter & 2 ? -sin : sin, (quarter == 1 || quarter == 2) ? -cos : cos};
}

void makeOrtho(float height, float aspect, float nearPlane, float farPlane, Mat4* outProj) {
  Mat4 p{};
  const float hh = height * 0.5f > 1e-5f ? height * 0.5f : 1e-5f;
  const float hw = hh * (aspect > 1e-5f ? aspect : 1e-5f);
  p.m[0] = 1.f / hw;
  p.m[5] = 1.f / hh;
  p.m[10] = 1.f / (nearPlane - farPlane);
  p.m[14] = nearPlane / (nearPlane - farPlane);
  p.m[15] = 1.f;
  *outProj = p;
}

void fitSphereLightMatrix(Vec3 toLight, Vec3 center, float radius, uint32_t shadowSize,
    Mat4* outViewProj) {
  const Vec3 eye{
      center.x + toLight.x * radius * 2.5f,
      center.y + toLight.y * radius * 2.5f,
      center.z + toLight.z * radius * 2.5f,
  };
  Mat4 view = lookAtMat(eye, center, {0, 1, 0});
  const float texel = (radius * 2.f) / float(shadowSize > 0 ? shadowSize : 1);
  view.m[12] = std::floor(view.m[12] / texel) * texel;
  view.m[13] = std::floor(view.m[13] / texel) * texel;
  const Mat4 proj = orthoBounds(-radius, radius, -radius, radius, 0.1f, radius * 5.f);
  mat4Mul(proj, view, outViewProj);
}

void fitDirectionalCascades(Vec3 eye, Vec3 forward, float fov, float orthoHeight, float aspect,
    float nearPlane, float maxDistance, float splitLambda, uint32_t cascadeCount,
    uint32_t shadowSize, Vec3 toLight, Mat4* outMatrices, float* outSplits) {
  const float near = nearPlane > 0.05f ? nearPlane : 0.05f;
  const float dist = maxDistance > near + 1.f ? maxDistance : near + 1.f;
  const uint32_t count = cascadeCount > kMaxCascades ? kMaxCascades : (cascadeCount ? cascadeCount : 1);
  float prev = near;
  for (uint32_t i = 0; i < count; ++i) {
    const float p = float(i + 1) / float(count);
    const float logSplit = near * std::pow(dist / near, p);
    const float uniSplit = near + (dist - near) * p;
    const float splitFar = lerpf(uniSplit, logSplit, clampf(splitLambda, 0.f, 1.f));
    const float centerDist = 0.5f * (prev + splitFar);
    const Vec3 center{
        eye.x + forward.x * centerDist,
        eye.y + forward.y * centerDist,
        eye.z + forward.z * centerDist,
    };
    const float hh = fov > 0.f ? float(tangent(fov * 0.5f)) * splitFar : orthoHeight * 0.5f;
    const float hw = hh * aspect;
    const float hd = 0.5f * (splitFar - prev);
    const float radius = std::sqrt(hw * hw + hh * hh + hd * hd) * 1.05f;
    fitSphereLightMatrix(toLight, center, radius > 1.f ? radius : 1.f, shadowSize, &outMatrices[i]);
    outSplits[i] = splitFar;
    prev = splitFar;
  }
}

void resolveLookVolumes(const VolumeInput* volumes, uint32_t count, uint32_t cameraVolumeMask,
    Vec3 eye, const VolumeInput* cameraOverride, ResolvedLook* outLook) {
  ResolvedLook out{};
  out.skyZenith = {0.18f, 0.35f, 0.7f};
  out.skyHorizon = {0.95f, 0.75f, 0.55f};
  out.skyGround = {0.25f, 0.2f, 0.15f};
  out.skyClouds = 0.5f;
  out.skyCloudSpeed = {0.007f, 0.004f};
  out.ambientColor = {1, 1, 1};
  out.ambientIntensity = 1000.f;
  out.ambientHemisphere = 1;
  out.fogColor = {0.7f, 0.8f, 0.9f};
  out.fogNear = 1000.f;
  out.fogFar = 2000.f;
  out.fogDensity = 0.f;
  out.fogHeight = 0.f;
  out.fogFalloff = 0.25f;
  out.fogSunScatter = 0.15f;
  out.ev100 = 9.7f;
  out.exposureCompensation = 0.f;
  out.bloomEnabled = 0;
  out.bloomIntensity = 0.f;
  out.bloomThreshold = 1.f;
  out.bloomKnee = 0.5f;
  out.bloomRadius = 1.f;
  out.tonemapCurve = 0;
  out.ao = {.75f, 0.f};
  out.grade = {0.f, 0.f, 1.f, 1.f};
  out.gamma = out.gain = {1.f, 1.f, 1.f};
  out.vignette = {0.f, .5f};
  out.grain = {0.f, 1.f};
  out.volumetricFog.z = 16.f;
  out.ssr = {0.f, 16.f, 0.35f, 0.55f};
  out.ssrSteps = 16.f;

  if (cameraVolumeMask != 0 && volumes && count > 0) {
    // Volumes arrive pre-sorted or small count: simple insertion-order pass by priority
    float lastPriority = -1e30f;
    uint32_t lastEntity = 0;
    for (uint32_t step = 0; step < count; ++step) {
      int32_t best = -1;
      for (uint32_t i = 0; i < count; ++i) {
        const auto& v = volumes[i];
        if ((v.layers & cameraVolumeMask) == 0) continue;
        if (v.priority < lastPriority || (v.priority == lastPriority && v.entity <= lastEntity)) continue;
        if (best < 0 || v.priority < volumes[best].priority ||
            (v.priority == volumes[best].priority && v.entity < volumes[best].entity)) {
          best = int32_t(i);
        }
      }
      if (best < 0) break;
      blendLook(volumes[best], clampf(volumeWeight(volumes[best], eye), 0.f, 1.f), out);
      lastPriority = volumes[best].priority;
      lastEntity = volumes[best].entity;
    }
  }
  if (cameraOverride) blendLook(*cameraOverride, 1.f, out);
  *outLook = out;
}

uint32_t quantizeShadowSize(float size, uint32_t maximum) {
  return quantizePow2(uint32_t(std::clamp(std::round(size), 256.f, float(maximum))), maximum);
}

AtlasPackResult packLightsAndAtlas(const LocalLightInput* inputs, uint32_t count, Vec3 cameraEye,
    uint32_t atlasSize, float shadowScale, GpuLight* outLights, GpuAtlasTile* outGpuTiles,
    AtlasTileDesc* outTileDescs, uint32_t maxTiles, uint32_t* sortScratch) {
  static const Vec3 cubeDirs[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
  static const Vec3 cubeUps[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};

  uint32_t shadowedCount = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const auto& l = inputs[i];
    auto& g = outLights[i];
    g.posRange[0] = l.position.x;
    g.posRange[1] = l.position.y;
    g.posRange[2] = l.position.z;
    g.posRange[3] = l.range;
    g.colorIntensity[0] = l.color.x;
    g.colorIntensity[1] = l.color.y;
    g.colorIntensity[2] = l.color.z;
    g.colorIntensity[3] = l.intensity;
    g.dirInner[0] = l.direction.x;
    g.dirInner[1] = l.direction.y;
    g.dirInner[2] = l.direction.z;
    g.dirInner[3] = l.innerCos;
    g.outerKindShadowLayers[0] = floatBits(l.outerCos);
    g.outerKindShadowLayers[1] = l.kind;
    g.outerKindShadowLayers[2] = 0;
    g.outerKindShadowLayers[3] = l.layers;
    if (l.hasShadow && sortScratch) sortScratch[shadowedCount++] = i;
  }

  const auto coverage = [cameraEye](const LocalLightInput& light) {
    const float x = light.position.x - cameraEye.x, y = light.position.y - cameraEye.y;
    const float z = light.position.z - cameraEye.z;
    return light.range / std::max(.5f, std::sqrt(x * x + y * y + z * z));
  };
  const auto before = [&](uint32_t a, uint32_t b) {
    if (inputs[a].shadowPriority != inputs[b].shadowPriority)
      return inputs[a].shadowPriority > inputs[b].shadowPriority;
    const float ca = coverage(inputs[a]), cb = coverage(inputs[b]);
    if (ca != cb) return ca > cb;
    return inputs[a].entity < inputs[b].entity;
  };
  // std::sort's code would be 3% of the module every scene loads
  std::make_heap(sortScratch, sortScratch + shadowedCount, before);
  std::sort_heap(sortScratch, sortScratch + shadowedCount, before);

  ShelfPacker packer{atlasSize, 0, 0, 0};
  const float invAtlas = 1.f / float(atlasSize > 0 ? atlasSize : 1);
  uint32_t tilesUsed = 0;
  uint32_t lightsDropped = 0;

  for (uint32_t s = 0; s < shadowedCount; ++s) {
    const uint32_t li = sortScratch[s];
    const auto& l = inputs[li];
    const uint32_t faces = l.kind == 1 ? 1u : 6u;
    if (tilesUsed + faces > maxTiles) {
      ++lightsDropped;
      continue;
    }
    uint32_t tileSize = quantizeShadowSize(float(l.shadowSize) * shadowScale, atlasSize / 2);
    uint16_t xs[6], ys[6];
    bool ok = false;
    while (tileSize >= 256) {
      ShelfPacker trial = packer;
      ok = true;
      for (uint32_t f = 0; f < faces; ++f) {
        if (!trial.alloc(tileSize, &xs[f], &ys[f])) {
          ok = false;
          break;
        }
      }
      if (ok) {
        packer = trial;
        break;
      }
      tileSize >>= 1;
    }
    if (!ok) {
      ++lightsDropped;
      continue;
    }
    outLights[li].outerKindShadowLayers[2] = tilesUsed + 1; // 1-based
    // a cube face draws past its 90 degrees by the reach of the filter, so a sample at its edge stays in its tile
    const float border = l.kind == 1 ? 0.f
        : std::min(.25f, ((l.shadowFilter ? l.shadowSoftness : 0.f) + .5f) / float(tileSize));
    for (uint32_t f = 0; f < faces; ++f) {
      Mat4 view{}, proj{}, vp{};
      if (l.kind == 1) {
        const Vec3 target{l.position.x + l.direction.x, l.position.y + l.direction.y,
            l.position.z + l.direction.z};
        view = lookAtMat(l.position, target, {0, 1, 0});
        makePerspective(l.outerAngle * 2.f, 1.f, std::min(.1f, l.range * .5f), l.range, {0, 0}, nullptr, &proj);
      } else {
        const Vec3 d = cubeDirs[f];
        const Vec3 target{l.position.x + d.x, l.position.y + d.y, l.position.z + d.z};
        view = lookAtMat(l.position, target, cubeUps[f]);
        makePerspective(1.5707963f, 1.f, std::min(.1f, l.range * .5f), l.range, {0, 0}, nullptr, &proj);
        proj.m[0] *= 1.f - 2.f * border;
        proj.m[5] *= 1.f - 2.f * border;
      }
      mat4Mul(proj, view, &vp);
      auto& gt = outGpuTiles[tilesUsed];
      std::memcpy(gt.viewProj, vp.m, sizeof(vp.m));
      gt.rectBias[0] = float(xs[f]) * invAtlas;
      gt.rectBias[1] = float(ys[f]) * invAtlas;
      gt.rectBias[2] = float(tileSize) * invAtlas;
      gt.rectBias[3] = l.shadowBias / float(tileSize);
      gt.filterParams[0] = l.shadowNormalBias / float(tileSize);
      gt.filterParams[1] = l.shadowSoftness / float(tileSize);
      gt.filterParams[2] = float(l.shadowFilter);
      gt.filterParams[3] = border;

      auto& td = outTileDescs[tilesUsed];
      td.lightEntity = l.entity;
      td.lightIndex = li;
      td.face = f;
      td.x = xs[f];
      td.y = ys[f];
      td.size = uint16_t(tileSize);
      td.cached = 0;
      td.casters = l.shadowCasters;
      td.cacheHash = 0;
      ++tilesUsed;
    }
  }

  return {tilesUsed, lightsDropped};
}

} // namespace peach::world::core
