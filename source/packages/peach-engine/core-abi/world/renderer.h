#pragma once

#include "uploads.h"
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

struct Mesh {
  uint32_t id;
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
  wgpu::RenderPipeline scene, reflection, motion, display;
  wgpu::ComputePipeline particles;
  std::array<wgpu::RenderPipeline, 5> shadowVariants;
  wgpu::Buffer uniform;
  wgpu::BindGroupLayout layout;
  std::vector<Map> maps;
  wgpu::BindGroup batchGroup, shadowGroup;
  struct Skin {
    wgpu::RenderPipeline scene, reflection, motion, display;
    std::array<wgpu::RenderPipeline, 5> shadows;
    wgpu::BindGroupLayout layout;
    wgpu::BindGroup group;
  };
  std::unique_ptr<Skin> skin;
};

struct FullscreenPass {
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroup bindings;
  wgpu::TextureView target;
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
  wgpu::Buffer uniforms;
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

struct RenderTargets {
  wgpu::TextureView color, depth, scene;
  wgpu::Texture hdr;
  std::array<FullscreenPass, 3> bloom;
  std::vector<FullscreenPass> mips;
  mutable wgpu::BindGroup aoBindings, fogBindings, sceneRestore;
  mutable std::unique_ptr<EffectTargets> effectTargets;
  mutable std::unique_ptr<LayerTargets> motionTargets, displayTargets;
  mutable std::unique_ptr<RestoreTarget> restoreTarget;
  mutable std::unique_ptr<LiquidTarget> liquidTarget;
  bool depthRetained = true;
  bool linear = false;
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
  wgpu::Buffer uniform;
  bool resolved = false;
};

struct EffectAsset {
  uint32_t id;
  bool display, depth;
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroupLayout layout;
  wgpu::BindGroup assets;
  std::vector<Material::Map> maps;
};

// a kernel (pipeline) or a buffer an Instances count reads (buffer)
struct ComputeAsset {
  uint32_t id;
  std::array<uint32_t, 3> workgroup;
  wgpu::ComputePipeline pipeline;
  wgpu::BindGroup bindings;
  wgpu::Buffer buffer;
};

struct EffectPost {
  wgpu::BindGroupLayout input, motionVertices;
  wgpu::RenderPipeline grade, canvas, ldr, depthOfField, motionBlur;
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
};

struct RenderAssets {
  std::vector<Mesh> meshes;
  std::vector<Material> materials;
  std::vector<RenderOutput> outputs;
  OceanResources ocean;
  std::vector<ColorLut> luts;
  DepthOverlay ao, volumetricFog;
  std::vector<EffectAsset> effects;
  std::vector<ComputeAsset> computes;
  EffectPost effectPost;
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
  uint32_t frameStride = 1024;
  uint32_t lightsPerCluster = 32;
  uint32_t maxCascades = 4;
  uint32_t atlasSize = 2048;
  bool sunShadow16 = false;
  wgpu::TextureFormat hdrFormat = wgpu::TextureFormat::RGBA16Float;
};

class Renderer {
 public:
  Renderer(RenderResources resources, RenderSchema schema, wgpu::StringView visibilityShader);
  ~Renderer();
  void updateResources(RenderAssets next);
  void updateOutputs(std::vector<RenderOutput> outputs);
  std::vector<uint32_t> takeAssetRequests();
  std::optional<FrameStats> draw(const Ticks& ticks, const SceneSettings& settings,
      const RenderTargets& targets, const wgpu::Texture& target,
      std::chrono::steady_clock::time_point time, Interaction& interaction);

 private:
  struct View {
    uint32_t entity, row;
    uint32_t target = 0;
    int32_t order = 0;
    uint32_t layers = UINT32_MAX, volumes = UINT32_MAX, every = 1, shadowsFrom = 0;
    uint32_t clear = 0;
    wgpu::Color clearColor{0, 0, 0, 1};
    std::array<float, 4> viewport{0, 0, 1, 1};
    uint32_t probe = 0;
  };

  void drawCamera(const Ticks& ticks, const SceneSettings& settings, const RenderTargets& targets,
      const wgpu::TextureView& output, uint32_t width, uint32_t height, const View& view,
      float alpha, float gameTime, bool first, bool last, uint32_t firstClear, Camera pose, float orthoHeight,
      const core::Vec4& clip, FrameStats& stats);
  const RenderOutput* findOutput(uint32_t id) const;
  void requestAsset(uint32_t id);
  EffectTargets& ensureEffectTargets(const RenderTargets& targets);
  void collectEffects(const Tick& tick, const View& camera, const Vec3& eye,
      bool linear, bool& depth, bool& display);
  void drawEffects(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const wgpu::TextureView& output, const std::array<uint32_t, 4>& viewport,
      bool load, bool offscreen, bool bloom, bool display, float time,
      const CameraFrame& frame, const core::Mat4& projection, core::Vec2 depthOfField,
      float motionBlur, const wgpu::BindGroup& motion,
      const wgpu::BindGroup& lut, FrameStats& stats);
  const LayerTargets& displayTargets(const RenderTargets& targets);
  wgpu::BindGroup encodeMotion(const wgpu::CommandEncoder& encoder, const Tick& tick,
      const RenderTargets& targets, const View& view, const std::array<uint32_t, 4>& viewport,
      const Matrix& projection, FrameStats& stats);
  void captureMotion();
  void ensureBatchCapacity(size_t count);
  void rebuildBatchAssets();
  void rebuildMaterialBindings();
  void uploadSkins(const Tick& tick);
  void ensureLighting(uint32_t lightCount, uint32_t tileCount);
  void collectAreaLights(const Ticks& ticks, uint32_t layers, float alpha);
  void drawDepthOverlays(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const wgpu::TextureView& resolve, const wgpu::Texture& source,
      const std::array<uint32_t, 4>& viewport, bool keep, bool ao, bool fog, bool resolved,
      const CameraFrame& camera, const core::Mat4& projection, const core::ResolvedLook& look,
      float time, float exposure, const wgpu::BindGroup& shadows, FrameStats& stats);
  const wgpu::RenderPipeline& ensureRestorePipeline(bool withDepth, wgpu::TextureFormat format);
  const wgpu::BindGroup& restoreBindings(wgpu::BindGroup& group, const wgpu::TextureView& view);
  const wgpu::BindGroup& copyToRestoreScratch(
      const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
      const wgpu::Texture& source);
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
  void captureProbes(const Ticks& ticks, const SceneSettings& settings, float alpha, float time, FrameStats& stats);
  void ensureShadowMap(ShadowMap& map, uint32_t size, uint32_t layers);
  void ensureReflection(const RenderTargets& targets, uint32_t width, uint32_t height,
      float scale, bool liquid);
  uint64_t casterKey(const Ticks&, uint32_t layers, float alpha, const Vec3& eye) const;
  void rebuildSceneBindings();
  void updateBatchOffsets();
  void encodeOcean(const wgpu::CommandEncoder& commands, float time);
  void syncParticles(const Tick& tick);
  void simulateParticles(const Ticks& ticks, float alpha, float time);
  void runComputes(const Ticks& ticks, float alpha, float time);
  void runKernels(const Ticks& ticks, float alpha, float time, float dt, const wgpu::CommandEncoder& encoder);
  void syncCounts(const Tick& tick, const wgpu::CommandEncoder& encoder);
  struct BatchPass {
    const wgpu::RenderPassEncoder& encoder;
    RenderPass view;
    WGPURenderPipeline pipeline = nullptr;
    const Mesh* mesh = nullptr;
    WGPUBindGroup group = nullptr;
  };
  void drawBatch(BatchPass& pass, uint32_t index, const wgpu::RenderPipeline& pipeline, bool materialShadow = false) const;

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
  float computeTime_ = -1.f;
  uint64_t computeFrame_ = 0;
  struct ComputeUse {
    const ComputeAsset* asset;
    int32_t order;
    uint32_t row;
  };
  std::vector<ComputeUse> computesScratch_;
  struct ComputeSlot {
    wgpu::Buffer frame;
    wgpu::BindGroup group;
    WGPUComputePipeline pipeline = nullptr;
  };
  std::vector<ComputeSlot> computeSlots_;
  std::vector<uint32_t> computeOnce_;
  bool computeSlotsStale_ = false;
  struct CountState {
    uint32_t entity;
    wgpu::Buffer args;
  };
  std::vector<CountState> counts_;

  std::vector<core::VolumeInput> volumesScratch_;
  struct EffectUse {
    const EffectAsset* asset;
    int32_t order;
    float weight;
    core::Vec4 params;
  };
  std::vector<EffectUse> effectsScratch_;
  wgpu::Buffer effectUniforms_;
  struct MotionHistory {
    struct Camera {
      uint32_t entity = 0, target = 0;
      uint64_t frame = 0;
      std::array<uint32_t, 4> viewport;
      Matrix projection;
    };
    std::array<Camera, kFrameSlots> cameras{};
    wgpu::Buffer previous, ids, projection;
    wgpu::BindGroup vertices;
    uint64_t seen = 0;
    std::optional<uint64_t> tick;
  };
  std::unique_ptr<MotionHistory> motion_;
  std::vector<core::LocalLightInput> lightsScratch_;
  std::vector<core::GpuLight> gpuLightsScratch_;
  std::vector<core::GpuAtlasTile> gpuTilesScratch_;
  std::vector<core::AtlasTileDesc> tileDescsScratch_;
  std::vector<uint32_t> sortScratch_;
};

}
