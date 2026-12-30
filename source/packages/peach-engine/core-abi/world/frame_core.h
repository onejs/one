#pragma once

#include <cstddef>
#include <cstdint>

namespace peach::world::core {

// Freestanding C++ Frame Core shared between Peach Native (Dawn) and Web (standalone Wasm).
// Zero STL allocations on the hot path; operates directly on flat caller-owned buffers.

static constexpr uint32_t kMaxDirectionals = 4;
static constexpr uint32_t kMaxCascades = 4;
static constexpr uint32_t kMaskWords = 8;

struct Vec2 {
  float x, y;
};

struct Vec3 {
  float x, y, z;
};

struct Vec4 {
  float x, y, z, w;
};

struct Mat4 {
  float m[16];
};

struct Pose {
  Vec3 position;
  Vec4 rotation;
  Vec3 scale;
};

struct ResolvedLook {
  Vec3 skyZenith;
  Vec3 skyHorizon;
  Vec3 skyGround;
  float skyClouds;
  Vec2 skyCloudSpeed;
  Vec3 ambientColor;
  float ambientIntensity;
  uint32_t ambientHemisphere;
  float environmentDiffuse;
  float environmentSpecular;
  Vec3 fogColor;
  float fogNear;
  float fogFar;
  float fogDensity;
  float fogHeight;
  float fogFalloff;
  float fogSunScatter;
  float ev100;
  float exposureCompensation;
  uint32_t bloomEnabled;
  float bloomIntensity;
  float bloomThreshold;
  float bloomKnee;
  float bloomRadius;
  uint32_t tonemapCurve; // 0 aces, 1 agx, 2 khronos, 3 reinhard, 4 none
  Vec2 ao;
  Vec4 grade;
  Vec3 lift, gamma, gain;
  uint32_t lut;
  float lutWeight;
  Vec3 vignetteColor;
  Vec2 vignette, grain;
  Vec3 volumetricFog;
  Vec2 depthOfField;
  float motionBlur;
  Vec4 ssr;
  float ssrSteps;
};

struct VolumeInput {
  uint32_t entity;
  uint32_t shape; // 0 global, 1 box, 2 sphere
  float priority;
  float weight;
  uint32_t layers;
  uint32_t flags;
  Vec3 extent;
  float blend;
  Pose pose;
  ResolvedLook values;
};

struct GpuLight {
  float posRange[4];
  float colorIntensity[4];
  float dirInner[4];
  uint32_t outerKindShadowLayers[4];
};

struct GpuAtlasTile {
  float viewProj[16];
  float rectBias[4];     // x, y, size (atlas UV 0..1), depthBias
  float filterParams[4]; // normalBias, softness, filterKind, cube face border (0 for a spot)
};

struct AtlasTileDesc {
  uint32_t lightEntity;
  uint32_t lightIndex;
  uint32_t face;
  uint16_t x;
  uint16_t y;
  uint16_t size;
  uint16_t cached;
  uint32_t casters;
  uint64_t cacheHash;
};

struct LocalLightInput {
  uint32_t entity;
  uint32_t kind; // 0 point, 1 spot
  Vec3 position;
  Vec3 direction;
  Vec3 color;
  float intensity;
  float range;
  float innerCos;
  float outerCos;
  float outerAngle;
  uint32_t layers;
  uint32_t hasShadow;
  uint32_t shadowSize;
  float shadowPriority;
  float shadowBias;
  float shadowNormalBias;
  float shadowSoftness;
  uint32_t shadowFilter;
  uint32_t shadowCasters;
  uint32_t shadowUpdate; // 0 always, 1 moved, 2 once
};

struct AtlasPackResult {
  uint32_t tilesUsed;
  uint32_t lightsDropped;
};

uint32_t quantizeShadowSize(float size, uint32_t maximum);

// Propagates interpolated local Transform + Parent -> world-space Pose buffer.
// `parentIndices[i]` holds the parent's entity slot index, or UINT32_MAX for roots.
void propagateInterpolatedHierarchy(uint32_t extent, const uint8_t* active,
    const uint32_t* parentSlot, const float* prevPos, const float* curPos, const float* prevRot,
    const float* curRot, const float* prevScale, const float* curScale, float alpha,
    float* outPos, float* outRot, float* outScale, uint8_t* visitedScratch);

// Camera view & projection matrices (WebGPU [0, 1] depth, local +z forward).
void makeViewFromPose(const Pose& pose, Mat4* outView, Vec3* outRight, Vec3* outUp,
    Vec3* outForward);
void makePerspective(float fov, float aspect, float nearPlane, float farPlane, Vec2 viewOffset,
    const Vec4* clipPlane, Mat4* outProj);
struct SinCos {
  double sin, cos;
};
// the standard library's sin and cos carry 3% of the web module to reduce angles in the millions
SinCos sinCos(double angle);
inline double tangent(double angle) {
  const auto [sin, cos] = sinCos(angle);
  return sin / cos;
}
void makeOrtho(float height, float aspect, float nearPlane, float farPlane, Mat4* outProj);
void mat4Mul(const Mat4& a, const Mat4& b, Mat4* out);

// Shadow cascades & stable ShadowBounds projection (texel-snapped to eliminate swimming).
void fitSphereLightMatrix(Vec3 toLight, Vec3 center, float radius, uint32_t shadowSize,
    Mat4* outViewProj);
void fitDirectionalCascades(Vec3 eye, Vec3 forward, float fov, float orthoHeight, float aspect,
    float nearPlane, float maxDistance, float splitLambda, uint32_t cascadeCount,
    uint32_t shadowSize, Vec3 toLight, Mat4* outMatrices, float* outSplits);

void resolveLookVolumes(const VolumeInput* volumes, uint32_t count, uint32_t cameraVolumeMask,
    Vec3 eye, const VolumeInput* cameraOverride, ResolvedLook* outLook);
float volumeWeight(const VolumeInput& volume, Vec3 eye);

// Packs local lights into `outLights` and allocates shadow atlas tiles by priority + coverage.
AtlasPackResult packLightsAndAtlas(const LocalLightInput* inputs, uint32_t count, Vec3 cameraEye,
    uint32_t atlasSize, float shadowScale, GpuLight* outLights, GpuAtlasTile* outGpuTiles,
    AtlasTileDesc* outTileDescs, uint32_t maxTiles, uint32_t* sortScratch);

} // namespace peach::world::core
