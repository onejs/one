#pragma once

#include "uploads.h"
#include <atomic>
#include <limits>
#include <memory>

namespace peach::world {

using Vec3 = std::array<float, 3>;

inline constexpr uint32_t kFrameSlots = 64;

class Interaction;

struct Camera {
  Vec3 position;
  std::array<float, 4> rotation;
  float fov, near, far;
  std::array<float, 2> viewOffset;
};

struct SceneSettings {
  std::array<uint32_t, kFrameSlots> cameras{};
  float tickSeconds = 1.f / 60.f;
  float speed = 1.f;
  float gameTime = 0.f;
  float shadowScale = 1.f;
  float logicalWidth = 1.f;
  float logicalHeight = 1.f;
};

struct CameraFrame {
  Matrix projection;
  Vec3 eye, forward, right, up;
  float fov, aspect, alpha;
  std::array<float, 2> viewOffset;
  float orthoHeight = 0.f;
  float near = .05f, far = 1000.f;
  std::array<float, 4> viewport{0, 0, 1, 1};
  std::array<float, 2> logicalSize{1.f, 1.f};
  uint32_t entity = 0;
};

struct FrameStats {
  uint32_t draws = 0, instances = 0, tilesUsed = 0, lightsDropped = 0, cachedSkips = 0;
  CameraFrame camera;
  Camera primaryPose;
  std::span<const CameraFrame> views;
};

enum class PassKind : uint32_t {
  Cull,
  Clusters,
  Levels,
  Ocean,
  Particles,
  Compute,
  Probes,
  EnvMip,
  OcclusionHide,
  OcclusionCapture,
  Shadow,
  Atlas,
  Reflect,
  Opaque,
  Survey,
  Liquid,
  Blended,
  AoHalf,
  Ao,
  Fog,
  AoFog,
  EffectOpaque,
  Restore,
  SsrCapture,
  SsrMip,
  Motion,
  MotionBlur,
  DepthOfField,
  EffectHdr,
  EffectDisplay,
  BloomExtract,
  BloomDown,
  BloomUp,
  Composite,
  Grade,
  Present,
  Mip,
  Display,
  DisplayOver,
  TaaSurvey,
  TaaResolve,
  TaaPresent,
  DepthResolve,
  Count,
};

struct PassTiming {
  float kind = 0.f;
  float gpuMs = -1.f;
  float cpuMs = 0.f;
  float draws = 0.f;
};

struct Mesh {
  uint32_t id;
  wgpu::IndexFormat indexFormat = wgpu::IndexFormat::Uint32;
  MeshBounds bounds;
  wgpu::Buffer vertices, attrs, indices, skin;
};

struct Material {
  struct Map {
    wgpu::TextureView view;
    wgpu::Sampler sampler;
    wgpu::Buffer buffer;
    uint32_t target = 0;
  };
  uint32_t id;
  MaterialFlags flags;
  wgpu::RenderPipeline scene, reflection, motion, display, survey;
  wgpu::ComputePipeline particles;
  std::array<wgpu::RenderPipeline, 5> shadowVariants;
  wgpu::Buffer uniform;
  wgpu::BindGroupLayout layout;
  std::vector<Map> maps;
  wgpu::BindGroup batchGroup, shadowGroup;
  struct Skin {
    wgpu::RenderPipeline scene, reflection, motion, display, survey;
    std::array<wgpu::RenderPipeline, 5> shadows;
    wgpu::BindGroupLayout layout;
    wgpu::BindGroup group;
  };
  std::unique_ptr<Skin> skin;
  // sorts a generated batch's instances into the levels of its mesh
  struct Levels {
    wgpu::ComputePipeline pipeline;
    wgpu::BindGroupLayout input, maps;
    wgpu::BindGroup group;
  };
  std::unique_ptr<Levels> levels;
};

struct FullscreenPass {
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroup bindings;
  wgpu::TextureView target;
  bool load = false;
};

struct PassTextures {
  std::array<wgpu::Texture, 2> textures;
  ~PassTextures() {
    for (const auto& texture : textures) if (texture) texture.Destroy();
  }
};

struct EffectTargets : PassTextures {
  std::array<wgpu::TextureView, 3> sources;
  std::array<wgpu::BindGroup, 3> inputs;
  std::array<wgpu::BindGroup, 3> filters, composites;
  // reads the restore scratch, where an opaque effect finds the frame it writes over
  wgpu::BindGroup opaque;
  wgpu::Buffer uniforms;
  wgpu::TextureView depth;
};

struct LayerTargets : PassTextures {
  wgpu::TextureView color, resolve;
  wgpu::BindGroup input;
};

struct RestoreTarget {
  wgpu::Texture texture;
  wgpu::TextureView view;
  wgpu::BindGroup group;
  ~RestoreTarget() {
    if (texture) texture.Destroy();
  }
};

struct DepthResolveTarget {
  wgpu::Texture texture;
  wgpu::TextureView view, source;
  wgpu::BindGroup group;
  uint32_t width = 0, height = 0;
  ~DepthResolveTarget() {
    if (texture) texture.Destroy();
  }
};

struct LiquidTarget {
  wgpu::Texture liquid, reflectionColorTex, reflectionDepthTex;
  wgpu::TextureView reflectionColor, reflectionDepth, liquidView, opaqueDepth;
  wgpu::BindGroup liquidBindings, oceanBindings, restoreGroup;
  uint32_t reflectionWidth = 0, reflectionHeight = 0;
  uint64_t oceanEpoch = 0;
  ~LiquidTarget() {
    if (liquid) liquid.Destroy();
    if (reflectionColorTex) reflectionColorTex.Destroy();
    if (reflectionDepthTex) reflectionDepthTex.Destroy();
  }
};

struct AoTarget {
  wgpu::Texture texture;
  wgpu::TextureView view;
  wgpu::BindGroup halfGroup;
  ~AoTarget() {
    if (texture) texture.Destroy();
  }
};

struct SsrTarget {
  wgpu::Texture color, depth;
  wgpu::TextureView colorView, depthView;
  std::array<wgpu::TextureView, 3> mipViews;
  std::array<wgpu::BindGroup, 2> mipGroups;
  wgpu::BindGroup captureGroup, readGroup;
  core::Mat4 prevViewProj{};
  core::Vec3 prevEye{};
  core::Vec3 prevForward{};
  core::Vec4 prevRegion{};
  float prevOrtho = 0.f;
  uint32_t cameraEntity = 0;
  uint32_t mipCount = 1;
  bool hasHistory = false;
  ~SsrTarget() {
    if (color) color.Destroy();
    if (depth) depth.Destroy();
  }
};

struct RenderTargets {
  wgpu::TextureView color, depth, scene;
  wgpu::Texture hdr;
  std::vector<FullscreenPass> bloom;
  std::vector<FullscreenPass> mips;
  mutable wgpu::BindGroup aoBindings, fogBindings, sceneRestore;
  mutable std::unique_ptr<AoTarget> aoTarget;
  mutable std::unique_ptr<SsrTarget> ssrTarget;
  mutable std::unique_ptr<EffectTargets> effectTargets;
  mutable std::unique_ptr<LayerTargets> motionTargets, displayTargets, surveyTargets;
  mutable std::unique_ptr<RestoreTarget> restoreTarget;
  mutable std::unique_ptr<DepthResolveTarget> depthResolved;
  mutable std::unique_ptr<LiquidTarget> liquidTarget;
  bool depthRetained = true;
  bool linear = false;
  // holds what a camera's own material writes, with no light, fog or post
  bool data = false;
  bool transientColor = false;
};

struct RenderOutput {
  uint32_t id, width, height;
  wgpu::TextureView output, sample;
  RenderTargets targets;
};

struct OceanPass {
  wgpu::ComputePipeline pipeline;
  std::array<uint32_t, 3> groups;
};

struct OceanResources {
  wgpu::BindGroupLayout layout;
  wgpu::Buffer clock;
  std::array<OceanPass, 3> passes;
  std::array<wgpu::BindGroup, 4> bindings;
  wgpu::TextureView displacement, differential;
  wgpu::Sampler sampler;
};

struct ColorLut {
  uint32_t id;
  wgpu::BindGroup group;
};

struct DepthOverlay {
  wgpu::RenderPipeline pipeline;
  wgpu::RenderPipeline halfPipeline;
  wgpu::Buffer uniform;
  bool resolved = false;
};

struct EffectAsset {
  uint32_t id;
  bool display, depth, opaque, lights;
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroupLayout layout;
  wgpu::BindGroup assets;
  std::vector<Material::Map> maps;
};

// a kernel (pipeline) or a buffer an Instances count reads (buffer)
struct ComputeAsset {
  uint32_t id;
  std::array<uint32_t, 3> workgroup;
  // which parts of the camera it runs in the kernel binds
  bool camera, depth, color, lights;
  wgpu::ComputePipeline pipeline;
  wgpu::BindGroup bindings;
  wgpu::Buffer buffer;
};

// what a camera with its own material draws a batch with: `place` is the batch's material when
// that material places its instances, and `target` a data target
struct CameraMaterial {
  uint32_t camera, target, place, material;
};

struct EffectPost {
  wgpu::BindGroupLayout input, motionVertices;
  wgpu::RenderPipeline grade, canvas, ldr, depthOfField, motionBlur;
  // antialias: 'taa'
  wgpu::BindGroupLayout temporalInput, temporalSurveyed;
  wgpu::RenderPipeline temporalSurvey, temporalResolve, temporalPresent;
  wgpu::Sampler temporalSampler;
};

struct LightProbePipelines {
  wgpu::BindGroupLayout input, output, capture;
  wgpu::ComputePipeline relight, light;
};

struct RenderEnvironment {
  struct Cube {
    uint32_t id;
    wgpu::TextureView view;
  };
  std::vector<Cube> cubes;
  wgpu::BindGroupLayout layout;
  wgpu::Sampler sampler;
  wgpu::TextureView emptySky, emptyProbe;
  wgpu::RenderPipeline sky, reflectionSky, mip;
  uint32_t samples = 1;
  // the layout has room for light probes, which a published bundle's may not
  bool volumes = false;
  wgpu::TextureView emptyVolume;
  LightProbePipelines probes;
};

struct SsrResources {
  wgpu::BindGroupLayout layout;
  wgpu::RenderPipeline capture, mip;
  wgpu::Sampler sampler;
  wgpu::BindGroup emptyGroup;
  wgpu::Buffer frameUniform, captureUniform;
};

struct RenderAssets {
  std::vector<Mesh> meshes;
  std::vector<Material> materials;
  std::vector<RenderOutput> outputs;
  OceanResources ocean;
  std::vector<ColorLut> luts;
  DepthOverlay ao, volumetricFog;
  SsrResources ssr;
  std::vector<EffectAsset> effects;
  std::vector<ComputeAsset> computes;
  std::vector<CameraMaterial> cameraMaterials;
  EffectPost effectPost;
  struct {
    wgpu::ComputePipeline cells, gather, hide;
  } occlusion;
  wgpu::RenderPipeline displayLayer;
  wgpu::RenderPipeline reflectionSky;
  RenderEnvironment environment;
  bool skinned = false;
  bool areaLights = false;
};

struct RenderResources : RenderAssets {
  wgpu::Device device;
  wgpu::Buffer frame, batch;
  wgpu::BindGroupLayout sceneLayout, batchLayout;
  wgpu::BindGroupLayout shadowLayout, atlasReadLayout;
  wgpu::BindGroupLayout liquidLayout;
  wgpu::Sampler reflectionSampler;
  wgpu::Sampler shadowSampler;
  wgpu::RenderPipeline atlasShadow, atlasClear;
  wgpu::RenderPipeline sky;
  std::array<wgpu::RenderPipeline, 2> clear;
  std::array<wgpu::RenderPipeline, 4> shadows;
  wgpu::ComputePipeline clusterPipeline;
  wgpu::Buffer clusterParams, clusterCounts, clusterIndices, localLights, postUniform;
  wgpu::BindGroup neutralLut;
  uint32_t batchStride = 256;
  uint32_t maxBatches = 256;
  bool directDraws = false;
  bool adaptiveDirect = false;
  uint32_t frameStride = 1024;
  uint32_t lightsPerCluster = 32;
  uint32_t maxCascades = 4;
  uint32_t atlasSize = 2048;
  bool sunShadow16 = false;
  bool positionOnlyShadows = false;
  bool resolvedDepth = false;
  wgpu::TextureFormat hdrFormat = wgpu::TextureFormat::RGBA16Float;
  bool (*sameBinding)(const void*, const void*) = nullptr;
  void (*readTimestamps)(WGPUBuffer, uint32_t bytes, uint64_t* out, void* ctx, uint32_t slot) = nullptr;
  void* timestampContext = nullptr;
};

class Renderer {
 public:
  Renderer(RenderResources resources, RenderSchema schema, wgpu::StringView visibilityShader);
  ~Renderer();
  void updateResources(RenderAssets next);
  void updateOutputs(std::vector<RenderOutput> outputs);
  std::vector<uint32_t> takeAssetRequests();
  // the scene changed, so 'taa' needs more frames after this one to finish its image. light
  // probes that are still settling keep theirs.
  void wake() {
    if (resources_.effectPost.temporalResolve) settling_ = 32;
  }
  bool settling() const { return settling_; }
  void setProfiling(bool enabled);
  void completeProfileSlot(uint32_t slot, bool ok);
  std::span<const PassTiming> profile() const;
  std::optional<FrameStats> draw(const Ticks& ticks, const SceneSettings& settings,
      const RenderTargets& targets, const wgpu::Texture& target,
      std::chrono::steady_clock::time_point time, Interaction& interaction);

 private:
  struct View {
    uint32_t entity, row;
    uint32_t target = 0;
    int32_t order = 0;
    uint32_t layers = UINT32_MAX, volumes = UINT32_MAX, every = 1, shadowsFrom = 0;
    uint32_t clear = 0, material = 0;
    wgpu::Color clearColor{0, 0, 0, 1};
    std::array<float, 4> viewport{0, 0, 1, 1};
    uint32_t probe = 0;
    bool survey = false;
  };

  wgpu::CommandEncoder drawCamera(const Ticks& ticks, const SceneSettings& settings, const RenderTargets& targets,
      const wgpu::TextureView& output, uint32_t width, uint32_t height, const View& view,
      float alpha, float gameTime, bool first, bool last, uint32_t firstClear, Camera pose, float orthoHeight,
      const core::Vec4& clip, FrameStats& stats);
  const RenderOutput* findOutput(uint32_t id) const;
  void requestAsset(uint32_t id);
  EffectTargets& ensureEffectTargets(const RenderTargets& targets);
  enum EffectUses : uint32_t { EffectDepth = 1, EffectDisplay = 2, EffectOpaque = 4, EffectLights = 8 };
  uint32_t collectEffects(const Tick& tick, const View& camera, const Vec3& eye, bool linear);
  struct ShadowMap;
  // which of the effect targets holds the graded image, when 'taa' still has to draw it
  uint32_t drawEffects(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const wgpu::TextureView& output, const std::array<uint32_t, 4>& viewport,
      bool load, bool offscreen, bool temporal, bool bloom, bool display, float time,
      const CameraFrame& frame, const core::Mat4& projection, core::Vec2 depthOfField,
      float motionBlur, const wgpu::BindGroup& motion,
      const wgpu::BindGroup& lut, const ShadowMap& shadow, FrameStats& stats);
  const LayerTargets& displayTargets(const RenderTargets& targets);
  void drawDisplayLayer(const wgpu::CommandEncoder& encoder, const View& camera, const RenderTargets& targets,
      const wgpu::TextureView& output, const std::array<uint32_t, 4>& viewport, bool retain,
      const wgpu::BindGroup& lighting, FrameStats& stats);
  void drawReflection(const wgpu::CommandEncoder& encoder, std::span<float> frame, const RenderTargets& targets,
      uint32_t layers, const wgpu::BindGroup& lighting, FrameStats& stats);
  wgpu::BindGroup encodeMotion(const wgpu::CommandEncoder& encoder, const Ticks& ticks,
      const RenderTargets& targets, const View& view, const std::array<uint32_t, 4>& viewport,
      const CameraFrame& frame, core::Vec2 jitter, FrameStats& stats);
  void ensureBatchCapacity(size_t count);
  void rebuildBatchAssets(std::span<const Material> previous = {});
  void rebuildMaterialBindings(std::span<const Material> previous = {});
  void uploadSkins(const Tick& tick);
  void ensureLighting(uint32_t lightCount, uint32_t tileCount);
  void collectAreaLights(const Ticks& ticks, uint32_t layers, float alpha);
  void drawDepthOverlays(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const wgpu::TextureView& resolve, const wgpu::Texture& source,
      const std::array<uint32_t, 4>& viewport, bool keep, bool ao, bool fog, bool resolved,
      const CameraFrame& camera, const core::Mat4& projection, const core::ResolvedLook& look,
      float time, float exposure, core::Vec4 sun, const wgpu::BindGroup& shadows, FrameStats& stats);
  wgpu::BindGroup prepareSsr(const RenderTargets& targets, const View& camera,
      const core::ResolvedLook& look, bool enabled);
  void captureSsr(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const View& camera, const std::array<uint32_t, 4>& viewport, const CameraFrame& frame,
      const core::Mat4& projection, const core::Mat4& viewProj, FrameStats& stats);
  const wgpu::RenderPipeline& ensureRestorePipeline(bool withDepth, wgpu::TextureFormat format);
  const wgpu::BindGroup& restoreBindings(wgpu::BindGroup& group, const wgpu::TextureView& view);
  RestoreTarget& copyToRestoreScratch(
      const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const wgpu::Texture& source);
  void ensureDepthResolvePipeline();
  const wgpu::TextureView& resolvedDepthView(const RenderTargets& targets);
  void resolveDepth(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const std::array<uint32_t, 4>& viewport, bool load, FrameStats& stats);
  struct ShadowMap {
    uint32_t owner = 0;
    wgpu::Texture texture;
    wgpu::TextureView view;
    std::vector<wgpu::TextureView> cascades;
    wgpu::BindGroup bindings;
    std::array<float, 68> projection{};
    uint32_t size = 0, light = 0, cascadeCount = 0;
    uint64_t key = 0;
  };
  void rebuildShadowBindings(ShadowMap& map);
  wgpu::BindGroup bindEnvironment(const Tick& tick, const View& camera, const Vec3& eye, const ShadowMap& map);
  struct ProbeVolumes;
  // deleted by the on-demand module that made it
  std::unique_ptr<ProbeVolumes, void (*)(ProbeVolumes*)> volumes_{nullptr, nullptr};
  wgpu::Buffer volumeFrame_;
  wgpu::TextureView boundVolume_;
  void updateLightProbes(const Ticks& ticks, const SceneSettings& settings, float alpha, float time, FrameStats& stats);
  void relightProbes(const wgpu::CommandEncoder& encoder, const ShadowMap& shadow, float inverseExposure);
  void captureProbes(const Ticks& ticks, const SceneSettings& settings, float alpha, float time, FrameStats& stats);
  void ensureShadowMap(ShadowMap& map, uint32_t size, uint32_t layers);
  void ensureReflection(const RenderTargets& targets, uint32_t width, uint32_t height,
      float scale, bool liquid);
  uint64_t casterKey(const Ticks&, uint32_t layers, float alpha, const Vec3& eye, bool surfaces = false) const;
  void rebuildSceneBindings();
  void updateBatchOffsets();
  void encodeOcean(const wgpu::CommandEncoder& commands, float time);
  void syncParticles(const Tick& tick);
  void simulateParticles(const Ticks& ticks, float alpha, float time);
  void pruneComputes(const Tick& now);
  void requestKernels(const Tick& tick, uint32_t camera);
  void runComputes(const Ticks& ticks, float alpha, float time);
  // what a kernel or an opaque effect sees of its camera, once the opaque surfaces are lit
  struct CameraStage {
    const CameraFrame& frame;
    const core::Mat4& projection;
    const RenderTargets& targets;
    const wgpu::TextureView& color;
    const std::array<uint32_t, 4>& viewport;
    const core::ResolvedLook& look;
    const ShadowMap& shadow;
    float time, exposure;
  };
  void drawOpaqueEffects(const wgpu::CommandEncoder& encoder, const CameraStage& stage, FrameStats& stats);
  enum KernelReads : uint32_t { AnyKernel = 1, KernelDepth = 2, KernelColor = 4, KernelLights = 8 };
  uint32_t collectKernels(const Tick& tick, uint32_t camera, uint64_t frame);
  void encodeKernels(const Ticks& ticks, float alpha, float time, const wgpu::CommandEncoder& encoder,
      const CameraStage* stage);
  void bindCounts(const Tick& tick, wgpu::CommandEncoder* encoder);
  void syncCounts(Batch& batch, uint32_t entity, const ComputeAsset& source, uint32_t offset, wgpu::CommandEncoder& encoder);
  struct BatchPass {
    const wgpu::RenderPassEncoder& encoder;
    RenderPass view;
    uint32_t& draws;
    WGPURenderPipeline pipeline = nullptr;
    const Mesh* mesh = nullptr;
    WGPUBuffer attrs = nullptr;
    WGPUBindGroup group = nullptr;
    WGPUBindGroup group3 = nullptr;
    const Material* material = nullptr;
  };
  void drawCameraMaterial(const wgpu::RenderPassEncoder& pass, const View& camera, bool data, FrameStats& stats);
  void drawBatch(BatchPass& pass, uint32_t index, const wgpu::RenderPipeline& pipeline, bool materialShadow = false,
      const wgpu::BindGroup* group3 = nullptr) const;

  RenderResources resources_;
  RenderSchema schema_;
  Culler culler_;
  SceneUploads uploads_;
  SceneBatches batches_;
  std::array<wgpu::BindGroup, size_t(RenderPass::Count)> sceneBindings_;
  std::vector<MeshBounds> meshBounds_;
  std::vector<MaterialFlags> materialFlags_;
  wgpu::Buffer skinBuffer_;
  uint64_t skinRevision_ = 0;
  std::vector<uint32_t> skinUpload_, skinHashes_;
  void releaseSkinBuffers();
  std::vector<uint32_t> batchOffsets_;
  std::vector<uint32_t> reportedMissingAssets_;
  std::optional<uint64_t> lastTick_;
  uint64_t frameIndex_ = 0;
  std::vector<View> cameras_;
  std::vector<CameraFrame> cameraFrames_;
  std::vector<ShadowMap> sunMaps_;
  std::vector<uint32_t> shadowSources_;
  struct ProbeState {
    // layers and volumes are what the probe captures; lit is which cameras it lights, from its entity's Layers
    uint32_t entity = 0, layers = 0, volumes = 0, lit = 1, size = 0, mip = 0;
    core::Vec3 center{}, extent{};
    float blend = 0.f, intensity = 0.f, normalization = 1.f;
    uint64_t key = 0;
  };
  std::array<ProbeState, 4> probes_{};
  wgpu::Texture probeAtlas_;
  wgpu::TextureView probeView_, boundSky_, boundProbes_;
  wgpu::Buffer environmentFrame_;
  wgpu::BindGroup environmentGroup_, boundShadow_;
  bool environmentRequested_ = false;
  uint32_t surfaceRevision_ = 0;
  bool reflectionRequested_ = false;
  wgpu::Texture atlasTexture_;
  wgpu::TextureView atlas_;
  wgpu::Buffer atlasTiles_;
  wgpu::BindGroup atlasRead_, clusterGroup_;
  uint32_t lightCapacity_ = 0, tileCapacity_ = 0;
  std::vector<core::AtlasTileDesc> previousTiles_;
  std::vector<core::GpuAtlasTile> previousGpuTiles_;
  std::vector<std::pair<uint32_t, uint64_t>> tileCasters_;
  wgpu::BindGroupLayout restoreLayout_;
  std::array<wgpu::RenderPipeline, 2> restoreColor_{}, restoreColorNoDepth_{};
  wgpu::BindGroupLayout depthResolveLayout_;
  wgpu::RenderPipeline depthResolvePipeline_;
  uint64_t oceanEpoch_ = 0;
  float oceanTime_ = -1;
  bool oceanRequested_ = false;
  uint32_t foam_ = 0;
  struct ParticleState {
    uint32_t entity, material;
    wgpu::Buffer slots, frame;
    wgpu::BindGroup bindings;
    wgpu::ComputePipeline pipeline;
    float time = -1.f;
  };
  std::vector<ParticleState> particles_;
  bool hasParticles_ = false;
  float computeTime_ = -1.f, computeDt_ = 0.f;
  uint64_t computeFrame_ = 0;
  struct ComputeUse {
    const ComputeAsset* asset;
    int32_t order;
    uint32_t row, slot;
    bool once;
  };
  std::vector<ComputeUse> computesScratch_;
  // one per compute entity and the camera it runs in, or no camera
  struct ComputeSlot {
    uint32_t entity, camera, kernel;
    wgpu::Buffer frame;
    wgpu::BindGroup group;
    WGPUComputePipeline pipeline = nullptr;
    wgpu::TextureView depth, color;
  };
  std::vector<ComputeSlot> computeSlots_;
  wgpu::Buffer computeCamera_;
  // the lights and shadows of the camera being drawn, for kernels and effects
  wgpu::BindGroup lightGroup_;
  wgpu::TextureView lightShadow_, lightAtlas_;
  wgpu::Buffer lightBuffer_, lightTiles_;
  const wgpu::BindGroup& bindLights(const ShadowMap& shadow, const wgpu::BindGroupLayout& layout);
  bool computeSlotsStale_ = false;
  struct CountState {
    uint32_t entity;
    wgpu::Buffer args;
    uint32_t indexCount = 0;
  };
  std::vector<CountState> counts_;
  bool hasCounts_ = false;
  struct LevelState {
    uint32_t entity, count;
    wgpu::Buffer slots, args, frame;
    wgpu::BindGroup group;
  };
  std::vector<LevelState> levels_;
  // the farthest depth of each part of the last image, and the camera that saw it
  struct Occluders {
    uint32_t entity = 0, layers = 0;
    uint64_t frame = 0;
    Matrix projection{};
    core::Vec3 eye{};
    std::array<uint32_t, 4> region{};
    std::array<uint32_t, 2> cells{};
    wgpu::Buffer frames, farthest;
    wgpu::BindGroup capture;
    wgpu::TextureView depth;
  };
  std::unique_ptr<Occluders> occluders_;
  bool occlusionRequested_ = false;
  void hideOccluded(const wgpu::CommandEncoder& encoder, const View& view, const core::Vec3& eye, float focal);
  void captureOccluders(const wgpu::CommandEncoder& encoder, const RenderTargets& targets, const View& view,
      const std::array<uint32_t, 4>& region, const Matrix& projection, const core::Vec3& eye);
  void syncLevels(const Tick& tick);
  void encodeLevels(const wgpu::CommandEncoder& encoder);

  std::vector<core::VolumeInput> volumesScratch_;
  struct EffectUse {
    const EffectAsset* asset;
    int32_t order;
    float weight;
    core::Vec4 params;
  };
  std::vector<EffectUse> effectsScratch_;
  static void effectFrame(core::Vec4 (&out)[7], const EffectUse& effect, const std::array<uint32_t, 4>& viewport,
      const CameraFrame& frame, const core::Mat4& projection, float time);
  wgpu::Buffer effectUniforms_;
  struct MotionHistory {
    struct Camera {
      uint32_t entity = 0, target = 0;
      uint64_t frame = 0;
      std::array<float, 4> viewport;
      Matrix projection;
    };
    std::array<Camera, kFrameSlots> cameras{};
    std::vector<uint8_t> stationary, moving;
    std::vector<uint32_t> visibleIds;
    wgpu::Buffer previous, ids, projection;
    wgpu::BindGroup vertices;
    uint64_t seen = 0;
    std::optional<uint64_t> tick;
  };
  std::unique_ptr<MotionHistory> motion_;
  // the image at display size, and how many samples each of its pixels holds and how it drifts
  struct TemporalHistory {
    std::array<std::array<wgpu::TextureView, 2>, 2> views;
    std::array<wgpu::BindGroup, 2> inputs;
    wgpu::Buffer uniform;
    uint32_t width, height, at = 0;
    uint64_t born, frame = 0;
  };
  std::unique_ptr<TemporalHistory> temporal_;
  std::array<uint32_t, 2> display_{};
  uint32_t settling_ = 0;
  core::Vec2 jitterProjection(core::Mat4& projection, uint32_t width, uint32_t height, float scale) const;
  void drawTemporal(const wgpu::CommandEncoder& encoder, const RenderTargets& targets, const View& view,
      uint32_t source, const wgpu::TextureView& output, const std::array<uint32_t, 4>& viewport,
      const CameraFrame& frame, const core::Mat4& projection, core::Vec2 jitter, const core::Vec4& grain,
      bool fresh, bool load, FrameStats& stats);
  std::vector<core::LocalLightInput> lightsScratch_;
  std::vector<core::GpuLight> gpuLightsScratch_;
  std::vector<core::GpuAtlasTile> gpuTilesScratch_;
  std::vector<core::AtlasTileDesc> tileDescsScratch_;
  std::vector<uint32_t> sortScratch_;

  struct PassProfiler {
    static constexpr uint32_t kMaxPasses = 48;
    struct MapFlag {
      // bit 0: owner detached, bit 1: callback completed, bit 2: mapped ok
      std::atomic<uint32_t> bits{0};
    };
    struct RingSlot {
      wgpu::Buffer readback;
      MapFlag* flag = nullptr;
      std::array<PassTiming, kMaxPasses> pending;
      std::array<uint64_t, kMaxPasses * 2> stamps;
      uint32_t count = 0;
    };
    wgpu::QuerySet queries;
    wgpu::Buffer resolve;
    std::array<RingSlot, 4> slots;
    std::array<PassTiming, kMaxPasses> current;
    std::array<PassTiming, kMaxPasses> last;
    uint32_t currentCount = 0;
    uint32_t lastCount = 0;
    uint32_t cursor = 0;
    uint32_t pendingResolve = UINT32_MAX;
    uint32_t pendingSlot = UINT32_MAX;
    uint32_t activeSlot = UINT32_MAX;
    const uint32_t* activeDraws = nullptr;
    uint32_t activeStartDraws = 0;
    std::chrono::steady_clock::time_point activeStart{};
    wgpu::PassTimestampWrites activeWrites{};
    bool hasTimestamps = false;
    bool wroteTimestamps = false;
  };
  std::unique_ptr<PassProfiler> profiler_;
  struct EnvCache;
  std::unique_ptr<EnvCache, void (*)(EnvCache*)> envCache_{nullptr, nullptr};
  [[gnu::noinline]] const wgpu::PassTimestampWrites* beginPass(PassKind kind, const uint32_t* draws = nullptr);
  [[gnu::noinline]] void endPass();
  [[gnu::noinline]] wgpu::ComputePassEncoder beginCompute(const wgpu::CommandEncoder& encoder, PassKind kind);
  void drawFullscreen(const wgpu::CommandEncoder& encoder, const FullscreenPass& effect,
      const wgpu::TextureView& output, FrameStats& stats, PassKind kind,
      const wgpu::BindGroup& extra = {}, const std::array<uint32_t, 4>* scissor = nullptr);
  [[gnu::noinline]] void pollProfile();
  [[gnu::noinline]] void finishProfile(const wgpu::CommandEncoder& encoder);
  [[gnu::noinline]] void submitProfile();
};

}
