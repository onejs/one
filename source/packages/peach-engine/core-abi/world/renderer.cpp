#include "renderer.h"
#include "interaction.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>

namespace peach::world {
namespace {
constexpr uint32_t kFrameFloatCount = 196;
constexpr uint32_t kClusterCount = 16 * 9 * 24;

Vec3 operator*(const Vec3& value, float scale) {
  return {value[0] * scale, value[1] * scale, value[2] * scale};
}

float dot3(const Vec3& a, const Vec3& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec3 normalize3(const Vec3& v) {
  const auto length = std::sqrt(dot3(v, v));
  return length > 1e-6f ? v * (1.f / length) : Vec3{0, 0, -1};
}

core::Vec3 toCore(const Vec3& v) {
  return {v[0], v[1], v[2]};
}

Vec3 fromCore(const core::Vec3& v) {
  return {v.x, v.y, v.z};
}

Matrix toMatrix(const core::Mat4& m) {
  Matrix out{};
  std::memcpy(out.data(), m.m, sizeof(m.m));
  return out;
}

core::Vec3 rotateByQuat(const core::Vec3& v, const core::Vec4& q) {
  const float tx = 2.f * (q.y * v.z - q.z * v.y);
  const float ty = 2.f * (q.z * v.x - q.x * v.z);
  const float tz = 2.f * (q.x * v.y - q.y * v.x);
  return {
      v.x + q.w * tx + (q.y * tz - q.z * ty),
      v.y + q.w * ty + (q.z * tx - q.x * tz),
      v.z + q.w * tz + (q.x * ty - q.y * tx),
  };
}

Vec3 readVec3(const Column* col, uint32_t i) {
  return {scalar(col, i, 0), scalar(col, i, 1), scalar(col, i, 2)};
}

core::Vec4 readQuat(const Column* col, uint32_t i) {
  const float x = scalar(col, i, 0);
  const float y = scalar(col, i, 1);
  const float z = scalar(col, i, 2);
  const float w = scalar(col, i, 3);
  const float len = std::sqrt(x * x + y * y + z * z + w * w);
  return len > 1e-6f ? core::Vec4{x / len, y / len, z / len, w / len} : core::Vec4{0, 0, 0, 1};
}

core::Pose readInterpolatedPose(const Ticks& ticks, const RenderSchema& schema, uint32_t index,
    float alpha) {
  const auto& now = *ticks.current;
  const auto& before = *ticks.previous;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto prevMask = column(before, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto prevIds = column(before, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);

  const uint32_t comp = present(mask, schema.globalTransform, index) ? schema.globalTransform : schema.transform;
  const auto curPos = column(now, comp, 0);
  const auto curRot = column(now, comp, 1);
  const auto curScale = column(now, comp, 2);
  const bool fresh = word(ids, index) != word(prevIds, index) || !present(prevMask, comp, index);
  const float blend = fresh ? 1.f : alpha;
  const auto prevPos = column(before, comp, 0);
  const auto prevRot = column(before, comp, 1);
  const auto prevScale = column(before, comp, 2);

  core::Pose pose{};
  pose.position = {
      std::lerp(scalar(prevPos, index, 0), scalar(curPos, index, 0), blend),
      std::lerp(scalar(prevPos, index, 1), scalar(curPos, index, 1), blend),
      std::lerp(scalar(prevPos, index, 2), scalar(curPos, index, 2), blend),
  };
  core::Vec4 q0 = readQuat(prevRot, index);
  core::Vec4 q1 = readQuat(curRot, index);
  if (q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w < 0.f) {
    q0 = {-q0.x, -q0.y, -q0.z, -q0.w};
  }
  const core::Vec4 q{
      std::lerp(q0.x, q1.x, blend),
      std::lerp(q0.y, q1.y, blend),
      std::lerp(q0.z, q1.z, blend),
      std::lerp(q0.w, q1.w, blend),
  };
  const float ql = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  pose.rotation = ql > 1e-6f ? core::Vec4{q.x / ql, q.y / ql, q.z / ql, q.w / ql} : core::Vec4{0, 0, 0, 1};
  pose.scale = {
      std::lerp(scalar(prevScale, index, 0), scalar(curScale, index, 0), blend),
      std::lerp(scalar(prevScale, index, 1), scalar(curScale, index, 1), blend),
      std::lerp(scalar(prevScale, index, 2), scalar(curScale, index, 2), blend),
  };
  return pose;
}

core::VolumeInput readLookComponents(const Tick& tick, const RenderSchema& schema,
    const Column* mask, uint32_t i) {
  core::VolumeInput out{};
  out.entity = i;
  out.weight = 1.f;
  out.layers = 0xffffffffu;
  if (present(mask, schema.volume, i)) {
    out.shape = word(column(tick, schema.volume, 0), i);
    out.extent = toCore(readVec3(column(tick, schema.volume, 1), i));
    out.blend = scalar(column(tick, schema.volume, 2), i);
    out.weight = scalar(column(tick, schema.volume, 3), i);
    out.priority = scalar(column(tick, schema.volume, 4), i);
    out.layers = word(column(tick, schema.volume, 5), i);
  }
  if (present(mask, schema.sky, i)) {
    out.flags |= 1u << 0;
    out.values.skyZenith = toCore(readVec3(column(tick, schema.sky, 0), i));
    out.values.skyHorizon = toCore(readVec3(column(tick, schema.sky, 1), i));
    out.values.skyGround = toCore(readVec3(column(tick, schema.sky, 2), i));
    out.values.skyClouds = scalar(column(tick, schema.sky, 3), i);
    const auto cs = column(tick, schema.sky, 4);
    out.values.skyCloudSpeed = {scalar(cs, i, 0), scalar(cs, i, 1)};
  }
  if (present(mask, schema.ambient, i)) {
    out.flags |= 1u << 1;
    out.values.ambientColor = toCore(readVec3(column(tick, schema.ambient, 0), i));
    out.values.ambientIntensity = scalar(column(tick, schema.ambient, 1), i);
    out.values.ambientHemisphere = word(column(tick, schema.ambient, 2), i) != 0 ? 1u : 0u;
  }
  if (present(mask, schema.fog, i)) {
    out.flags |= 1u << 2;
    out.values.fogColor = toCore(readVec3(column(tick, schema.fog, 0), i));
    out.values.fogNear = scalar(column(tick, schema.fog, 1), i);
    out.values.fogFar = scalar(column(tick, schema.fog, 2), i);
    out.values.fogDensity = scalar(column(tick, schema.fog, 3), i);
    out.values.fogHeight = scalar(column(tick, schema.fog, 4), i);
    out.values.fogFalloff = scalar(column(tick, schema.fog, 5), i);
    out.values.fogSunScatter = scalar(column(tick, schema.fog, 6), i);
  }
  if (present(mask, schema.exposure, i)) {
    out.flags |= 1u << 3;
    out.values.ev100 = scalar(column(tick, schema.exposure, 0), i);
    out.values.exposureCompensation = scalar(column(tick, schema.exposure, 1), i);
  }
  if (present(mask, schema.bloom, i)) {
    out.flags |= 1u << 4;
    out.values.bloomEnabled = 1u;
    out.values.bloomIntensity = scalar(column(tick, schema.bloom, 0), i);
    out.values.bloomThreshold = scalar(column(tick, schema.bloom, 1), i);
    out.values.bloomKnee = scalar(column(tick, schema.bloom, 2), i);
    out.values.bloomRadius = scalar(column(tick, schema.bloom, 3), i);
  }
  if (present(mask, schema.tonemap, i)) {
    out.flags |= 1u << 5;
    out.values.tonemapCurve = word(column(tick, schema.tonemap, 0), i);
  }
  if (present(mask, schema.environmentLight, i)) {
    out.flags |= 1u << 6;
    const float intensity = scalar(column(tick, schema.environmentLight, 2), i);
    out.values.environmentDiffuse = scalar(column(tick, schema.environmentLight, 0), i) * intensity;
    out.values.environmentSpecular = scalar(column(tick, schema.environmentLight, 1), i) * intensity;
  }
  const auto value = [&](uint32_t component, uint32_t field) { return scalar(column(tick, component, field), i); };
  const auto vector = [&](uint32_t component, uint32_t field) { return toCore(readVec3(column(tick, component, field), i)); };
  if (present(mask, schema.ao, i)) {
    out.flags |= 128u;
    out.values.ao = {value(schema.ao, 0), value(schema.ao, 1)};
  }
  if (present(mask, schema.grade, i)) {
    out.flags |= 256u;
    out.values.grade = {value(schema.grade, 0), value(schema.grade, 1), value(schema.grade, 2), value(schema.grade, 3)};
    out.values.lift = vector(schema.grade, 4);
    out.values.gamma = vector(schema.grade, 5);
    out.values.gain = vector(schema.grade, 6);
    out.values.lut = word(column(tick, schema.grade, 7), i);
  }
  if (present(mask, schema.vignette, i)) {
    out.flags |= 512u;
    out.values.vignette = {value(schema.vignette, 0), value(schema.vignette, 1)};
    out.values.vignetteColor = vector(schema.vignette, 2);
  }
  if (present(mask, schema.grain, i)) {
    out.flags |= 1024u;
    out.values.grain = {value(schema.grain, 0), value(schema.grain, 1)};
  }
  if (present(mask, schema.volumetricFog, i)) {
    out.flags |= 2048u;
    out.values.volumetricFog = {value(schema.volumetricFog, 0), value(schema.volumetricFog, 1),
        float(word(column(tick, schema.volumetricFog, 2), i))};
  }
  if (present(mask, schema.depthOfField, i)) {
    out.flags |= 4096u;
    out.values.depthOfField = {value(schema.depthOfField, 0), value(schema.depthOfField, 1)};
  }
  if (present(mask, schema.motionBlur, i)) {
    out.flags |= 8192u;
    out.values.motionBlur = value(schema.motionBlur, 0);
  }
  return out;
}

uint64_t hashFloat(uint64_t h, float v) {
  uint32_t bits = 0;
  std::memcpy(&bits, &v, sizeof(bits));
  return (h ^ bits) * 1099511628211ull;
}

wgpu::Texture depthTexture(const wgpu::Device& device, uint32_t width, uint32_t height, uint32_t layers = 1,
    wgpu::TextureFormat format = wgpu::TextureFormat::Depth32Float,
    wgpu::TextureUsage usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding) {
  wgpu::TextureDescriptor desc;
  desc.size = {width, height, layers};
  desc.format = format;
  desc.usage = usage;
  return device.CreateTexture(&desc);
}

struct AttachmentOps {
  bool loadColor = false, loadDepth = false;
  bool keepColor = false, keepDepth = false;
  bool readDepth = false;
};

wgpu::RenderPassEncoder beginColor(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& color,
    const wgpu::TextureView& resolved, const wgpu::TextureView& depth, AttachmentOps ops = {},
    wgpu::Color clear = {0, 0, 0, 1}) {
  wgpu::RenderPassColorAttachment attachment;
  attachment.view = color;
  attachment.resolveTarget = resolved;
  attachment.loadOp = ops.loadColor ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
  attachment.storeOp = ops.keepColor || !resolved ? wgpu::StoreOp::Store : wgpu::StoreOp::Discard;
  attachment.clearValue = clear;
  wgpu::RenderPassDepthStencilAttachment depthAttachment;
  depthAttachment.view = depth;
  if (ops.readDepth) depthAttachment.depthReadOnly = true;
  else {
    depthAttachment.depthClearValue = 1;
    depthAttachment.depthLoadOp = ops.loadDepth ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
    depthAttachment.depthStoreOp = ops.keepDepth ? wgpu::StoreOp::Store : wgpu::StoreOp::Discard;
  }
  wgpu::RenderPassDescriptor descriptor;
  descriptor.colorAttachmentCount = 1;
  descriptor.colorAttachments = &attachment;
  descriptor.depthStencilAttachment = depth ? &depthAttachment : nullptr;
  return encoder.BeginRenderPass(&descriptor);
}
}

Renderer::Renderer(RenderResources resources, RenderSchema schema, wgpu::StringView shader)
    : resources_(std::move(resources)), schema_(schema), culler_(resources_.device, shader) {
  rebuildBatchAssets();
}

Renderer::~Renderer() {
  for (auto& map : sunMaps_) if (map.texture) map.texture.Destroy();
  if (atlasTexture_) atlasTexture_.Destroy();
  if (probeAtlas_) probeAtlas_.Destroy();
}

const wgpu::RenderPipeline& Renderer::ensureRestorePipeline(
    bool withDepth, wgpu::TextureFormat format) {
  const size_t idx = format == wgpu::TextureFormat::RG11B10Ufloat ? 1u : 0u;
  auto& slot = (withDepth ? restoreColor_ : restoreColorNoDepth_)[idx];
  if (slot) return slot;
  if (!restoreLayout_) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = 0;
    entry.visibility = wgpu::ShaderStage::Fragment;
    entry.texture.sampleType = wgpu::TextureSampleType::Float;
    entry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
    wgpu::BindGroupLayoutDescriptor bgl;
    bgl.entryCount = 1;
    bgl.entries = &entry;
    restoreLayout_ = resources_.device.CreateBindGroupLayout(&bgl);
  }
  wgpu::PipelineLayoutDescriptor pld;
  pld.bindGroupLayoutCount = 1;
  pld.bindGroupLayouts = &restoreLayout_;
  const auto layout = resources_.device.CreatePipelineLayout(&pld);
  static constexpr const char kRestoreShader[] = R"(
@group(0) @binding(0) var restoreSource: texture_2d<f32>;
@vertex fn restoreVertex(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = array(vec2f(-1.0, -1.0), vec2f(3.0, -1.0), vec2f(-1.0, 3.0))[i];
  return vec4f(p, 0.0, 1.0);
}
@fragment fn restoreFragment(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  return textureLoad(restoreSource, vec2i(pos.xy), 0);
}
)";
  wgpu::ShaderSourceWGSL wgsl;
  wgsl.code = kRestoreShader;
  wgpu::ShaderModuleDescriptor smd;
  smd.nextInChain = &wgsl;
  const auto module = resources_.device.CreateShaderModule(&smd);
  wgpu::ColorTargetState target;
  target.format = format;
  wgpu::FragmentState frag;
  frag.module = module;
  frag.entryPoint = "restoreFragment";
  frag.targetCount = 1;
  frag.targets = &target;
  wgpu::DepthStencilState depth;
  depth.format = wgpu::TextureFormat::Depth32Float;
  depth.depthWriteEnabled = wgpu::OptionalBool::False;
  depth.depthCompare = wgpu::CompareFunction::Always;
  wgpu::RenderPipelineDescriptor desc;
  desc.layout = layout;
  desc.vertex.module = module;
  desc.vertex.entryPoint = "restoreVertex";
  desc.fragment = &frag;
  desc.depthStencil = withDepth ? &depth : nullptr;
  desc.multisample.count = 4;
  slot = resources_.device.CreateRenderPipeline(&desc);
  return slot;
}

const wgpu::BindGroup& Renderer::restoreBindings(wgpu::BindGroup& group, const wgpu::TextureView& view) {
  if (!group) {
    const wgpu::BindGroupEntry entry{.binding = 0, .textureView = view};
    const wgpu::BindGroupDescriptor desc{
        .layout = restoreLayout_, .entryCount = 1, .entries = &entry};
    group = resources_.device.CreateBindGroup(&desc);
  }
  return group;
}

const wgpu::BindGroup& Renderer::copyToRestoreScratch(
    const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
    const wgpu::Texture& source) {
  const uint32_t width = source.GetWidth();
  const uint32_t height = source.GetHeight();
  auto& slot = targets.restoreTarget;
  if (!slot || !slot->texture || slot->texture.GetWidth() != width ||
      slot->texture.GetHeight() != height) {
    targets.effectTargets.reset();
    slot = std::make_unique<RestoreTarget>();
    wgpu::TextureDescriptor desc;
    desc.size = {width, height, 1};
    desc.format = source.GetFormat();
    desc.usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding |
        wgpu::TextureUsage::RenderAttachment;
    slot->texture = resources_.device.CreateTexture(&desc);
    slot->view = slot->texture.CreateView();
  }
  const wgpu::TexelCopyTextureInfo src{.texture = source};
  const wgpu::TexelCopyTextureInfo dst{.texture = slot->texture};
  const wgpu::Extent3D size{width, height, 1};
  encoder.CopyTextureToTexture(&src, &dst, &size);
  return restoreBindings(slot->group, slot->view);
}

void Renderer::updateResources(RenderAssets next) {
  resources_.skinned = next.skinned;
  resources_.areaLights = next.areaLights;
  if (!next.skinned && skinBuffer_) {
    skinBuffer_ = nullptr;
    skinUpload_.clear();
    skinHashes_.clear();
  }
  resources_.meshes = std::move(next.meshes);
  resources_.materials = std::move(next.materials);
  resources_.outputs = std::move(next.outputs);
  resources_.luts = std::move(next.luts);
  if (next.ao.pipeline) resources_.ao = std::move(next.ao);
  if (next.volumetricFog.pipeline) resources_.volumetricFog = std::move(next.volumetricFog);
  resources_.effects = std::move(next.effects);
  resources_.computes = std::move(next.computes);
  computeSlotsStale_ = true;
  if (next.effectPost.input) resources_.effectPost = std::move(next.effectPost);
  resources_.displayLayer = std::move(next.displayLayer);
  if (next.reflectionSky) resources_.reflectionSky = std::move(next.reflectionSky);
  if (next.environment.layout) {
    resources_.environment = std::move(next.environment);
    for (auto& probe : probes_) probe.key = 0;
  }
  if (next.ocean.displacement) {
    if (next.ocean.displacement.Get() != resources_.ocean.displacement.Get()) ++oceanEpoch_;
    resources_.ocean = std::move(next.ocean);
  }
  rebuildBatchAssets();
  lastTick_.reset();
  for (auto& map : sunMaps_) map.key = 0;
  previousTiles_.clear();
}

void Renderer::rebuildBatchAssets() {
  meshBounds_.clear();
  materialFlags_.clear();
  hasParticles_ = false;
  for (const auto& mesh : resources_.meshes) meshBounds_.push_back(mesh.bounds);
  for (const auto& material : resources_.materials) {
    materialFlags_.push_back(material.flags);
    hasParticles_ |= bool(material.particles);
  }
  rebuildMaterialBindings();
}

void Renderer::updateOutputs(std::vector<RenderOutput> outputs) {
  if (outputs.empty() && resources_.outputs.empty()) return;
  resources_.outputs = std::move(outputs);
  rebuildMaterialBindings();
}

const RenderOutput* Renderer::findOutput(uint32_t id) const {
  const auto match = std::ranges::find(resources_.outputs, id, &RenderOutput::id);
  return match == resources_.outputs.end() ? nullptr : &*match;
}

void Renderer::requestAsset(uint32_t id) {
  if (std::ranges::find(batches_.missingAssets, id) == batches_.missingAssets.end())
    batches_.missingAssets.push_back(id);
}

std::vector<uint32_t> Renderer::takeAssetRequests() {
  const bool ocean = resources_.ocean.displacement && !resources_.ocean.clock && !oceanRequested_;
  if (!ocean && reportedMissingAssets_ == batches_.missingAssets) return {};
  reportedMissingAssets_ = batches_.missingAssets;
  if (ocean) {
    // zero requests the spectral wave compute resources after the first scene draw
    oceanRequested_ = true;
    auto requests = reportedMissingAssets_;
    requests.push_back(0);
    return requests;
  }
  return reportedMissingAssets_;
}

void Renderer::rebuildShadowBindings(ShadowMap& map) {
  const wgpu::BindGroupEntry entries[] = {
    {.binding = 0, .textureView = map.view},
    {.binding = 1, .sampler = resources_.shadowSampler},
    {.binding = 2, .textureView = atlas_},
    {.binding = 3, .buffer = atlasTiles_},
  };
  wgpu::BindGroupDescriptor desc;
  desc.layout = resources_.shadowLayout;
  desc.entryCount = std::size(entries);
  desc.entries = entries;
  map.bindings = resources_.device.CreateBindGroup(&desc);
}

[[gnu::noinline]] wgpu::BindGroup Renderer::bindEnvironment(
    const Tick& tick, const View& camera, const Vec3& eye, const ShadowMap& shadow) {
  const auto& environment = resources_.environment;
  const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  struct Look {
    uint32_t row = 0;
    float weight = 0.f, priority = 0.f;
  } sky, atmosphere;
  const auto choose = [&](Look& look, uint32_t component, uint32_t row, float weight, float priority) {
    if (!present(mask, component, row) || !(weight > 0.f)) return;
    if (!look.weight || priority > look.priority || (priority == look.priority && weight >= look.weight))
      look = {row, std::min(1.f, weight), priority};
  };
  for (const auto& volume : volumesScratch_) {
    if (!(volume.layers & camera.volumes)) continue;
    const float weight = core::volumeWeight(volume, toCore(eye));
    choose(sky, schema_.skybox, volume.entity, weight, volume.priority);
    choose(atmosphere, schema_.atmosphere, volume.entity, weight, volume.priority);
  }
  if (!camera.probe) {
    if (present(mask, schema_.skybox, camera.row)) sky = {camera.row, 1.f, 0.f};
    if (present(mask, schema_.atmosphere, camera.row)) atmosphere = {camera.row, 1.f, 0.f};
  }
  std::array<core::Vec4, 5 + 4 * 3> values{};
  auto skyView = environment.emptySky;
  if (sky.weight > 0.f) {
    const uint32_t id = word(column(tick, schema_.skybox, 0), sky.row);
    const auto cube = std::ranges::find(environment.cubes, id, &RenderEnvironment::Cube::id);
    if (cube == environment.cubes.end()) {
      if (id) requestAsset(id);
    } else {
      skyView = cube->view;
      const float intensity = scalar(column(tick, schema_.skybox, 1), sky.row);
      const float angle = scalar(column(tick, schema_.skybox, 2), sky.row);
      values[0] = {std::cos(angle), std::sin(angle), std::max(0.f, intensity), sky.weight};
    }
  }
  if (atmosphere.weight > 0.f) {
    const auto field = [&](uint32_t at) { return column(tick, schema_.atmosphere, at); };
    const auto row = atmosphere.row;
    const auto [r, g, b] = readVec3(field(0), row);
    const auto [or_, og, ob] = readVec3(field(3), row);
    const auto [gr, gg, gb] = readVec3(field(4), row);
    values[1] = {std::max(0.f, r), std::max(0.f, g), std::max(0.f, b), atmosphere.weight};
    values[2] = {std::max(0.f, scalar(field(1), row)), std::clamp(scalar(field(2), row), -.99f, .99f),
        std::max(1.f, scalar(field(5), row)), std::max(1.f, scalar(field(6), row))};
    values[3] = {std::max(0.f, or_), std::max(0.f, og), std::max(0.f, ob), 0};
    values[4] = {gr, gg, gb, 0};
  }
  const auto probeTexture = !camera.probe && probeView_ ? probeView_ : environment.emptyProbe;
  if (!camera.probe && probeView_) for (size_t i = 0; i < probes_.size(); ++i) {
    const auto& probe = probes_[i];
    if (!probe.key || !(probe.lit & camera.layers)) continue;
    values[5 + i * 3] = {probe.center.x, probe.center.y, probe.center.z, probe.intensity};
    values[6 + i * 3] = {probe.extent.x, probe.extent.y, probe.extent.z, probe.blend};
    values[7 + i * 3] = {float(probe.mip), float(std::bit_width(probe.size) - 1), probe.normalization, 0};
  }
  if (!environmentFrame_) {
    const wgpu::BufferDescriptor frame{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = sizeof(values)};
    environmentFrame_ = resources_.device.CreateBuffer(&frame);
  }
  resources_.device.GetQueue().WriteBuffer(environmentFrame_, 0, values.data(), sizeof(values));
  if (boundSky_.Get() != skyView.Get() || boundProbes_.Get() != probeTexture.Get() ||
      boundShadow_.Get() != shadow.bindings.Get()) {
    const wgpu::BindGroupEntry entries[] = {
      {.binding = 0, .textureView = shadow.view},
      {.binding = 1, .sampler = resources_.shadowSampler},
      {.binding = 2, .textureView = atlas_},
      {.binding = 3, .buffer = atlasTiles_},
      {.binding = 4, .buffer = environmentFrame_},
      {.binding = 5, .textureView = skyView},
      {.binding = 6, .textureView = probeTexture},
      {.binding = 7, .sampler = environment.sampler},
    };
    const wgpu::BindGroupDescriptor desc{.layout = environment.layout,
        .entryCount = std::size(entries), .entries = entries};
    environmentGroup_ = resources_.device.CreateBindGroup(&desc);
    boundSky_ = skyView;
    boundProbes_ = probeTexture;
    boundShadow_ = shadow.bindings;
  }
  return environmentGroup_;
}

void Renderer::ensureShadowMap(ShadowMap& map, uint32_t size, uint32_t layers) {
  if (size == map.size && layers <= map.cascades.size()) return;
  if (map.texture) map.texture.Destroy();
  map.cascades.resize(layers);
  map.texture = depthTexture(resources_.device, size, size, layers,
      resources_.sunShadow16 ? wgpu::TextureFormat::Depth16Unorm : wgpu::TextureFormat::Depth32Float);
  wgpu::TextureViewDescriptor view;
  view.dimension = wgpu::TextureViewDimension::e2DArray;
  map.view = map.texture.CreateView(&view);
  view.dimension = wgpu::TextureViewDimension::e2D;
  view.arrayLayerCount = 1;
  for (uint32_t i = 0; i < map.cascades.size(); ++i) {
    view.baseArrayLayer = i;
    map.cascades[i] = map.texture.CreateView(&view);
  }
  map.size = size;
  map.key = 0;
  map.light = 0;
  if (atlasTiles_) rebuildShadowBindings(map);
}

void Renderer::ensureLighting(uint32_t lightCount, uint32_t tileCount) {
  const auto& device = resources_.device;
  wgpu::BufferDescriptor buffer;
  buffer.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
  if (!lightCapacity_ || lightCount > lightCapacity_) {
    lightCapacity_ = std::max(64u, std::bit_ceil(lightCount));
    buffer.size = uint64_t(lightCapacity_) * sizeof(core::GpuLight);
    const bool rebound = bool(resources_.localLights);
    resources_.localLights = device.CreateBuffer(&buffer);
    const wgpu::BindGroupEntry entries[] = {
      {.binding = 0, .buffer = resources_.clusterParams},
      {.binding = 1, .buffer = resources_.localLights},
      {.binding = 2, .buffer = resources_.clusterCounts},
      {.binding = 3, .buffer = resources_.clusterIndices},
    };
    wgpu::BindGroupDescriptor desc;
    desc.layout = resources_.clusterPipeline.GetBindGroupLayout(0);
    desc.entryCount = std::size(entries);
    desc.entries = entries;
    clusterGroup_ = device.CreateBindGroup(&desc);
    if (rebound) rebuildSceneBindings();
  }
  if (!atlasTiles_ || tileCount > tileCapacity_) {
    // even without local shadows the lighting pipeline needs valid bindings.
    if (!tileCapacity_) {
      if (atlasTexture_) atlasTexture_.Destroy();
      const uint32_t size = tileCount ? resources_.atlasSize : 1;
      atlasTexture_ = depthTexture(device, size, size);
      atlas_ = atlasTexture_.CreateView();
    }
    tileCapacity_ = tileCount ? std::max(16u, std::bit_ceil(tileCount)) : 0;
    buffer.size = uint64_t(std::max(1u, tileCapacity_)) * sizeof(core::GpuAtlasTile);
    atlasTiles_ = device.CreateBuffer(&buffer);
    for (auto& map : sunMaps_) rebuildShadowBindings(map);
    const wgpu::BindGroupEntry entry{.binding = 3, .buffer = atlasTiles_};
    wgpu::BindGroupDescriptor desc;
    desc.layout = resources_.atlasReadLayout;
    desc.entryCount = 1;
    desc.entries = &entry;
    atlasRead_ = device.CreateBindGroup(&desc);
  }
}

[[gnu::noinline]] void Renderer::collectAreaLights(const Ticks& ticks, uint32_t layers, float alpha) {
  const auto& now = *ticks.current;
  const auto type = schema_.areaLight;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto colors = column(now, type, 0);
  const auto intensities = column(now, type, 1);
  const auto sizes = column(now, type, 2);
  const auto sides = column(now, type, 3);
  const auto masks = column(now, type, 4);
  for (uint32_t i = 0; i < now.extent; ++i) {
    if (!present(mask, type, i) || !present(mask, schema_.transform, i) ||
        present(mask, schema_.hidden, i) || present(mask, schema_.inheritedHidden, i) ||
        !(word(masks, i) & layers)) continue;
    const auto pose = readInterpolatedPose(ticks, schema_, i, alpha);
    const auto [x, y, z] = pose.position;
    const auto [qx, qy, qz, qw] = pose.rotation;
    const auto [r, g, b] = readVec3(colors, i);
    const float intensity = scalar(intensities, i);
    const float w = .5f * scalar(sizes, i) * std::abs(pose.scale.x);
    const float h = .5f * scalar(sizes, i, 1) * std::abs(pose.scale.y);
    if (!(w > 0.f && h > 0.f && intensity > 0.f)) continue;
    const bool twoSided = word(sides, i) != 0;
    const float range = std::sqrt(w * w + h * h) + std::sqrt(intensity / std::numbers::pi_v<float>);
    gpuLightsScratch_.push_back({{x, y, z, range}, {r, g, b, intensity}, {qx, qy, qz, qw},
        {std::bit_cast<uint32_t>(w), twoSided ? 3u : 2u, std::bit_cast<uint32_t>(h), word(masks, i)}});
  }
}

void Renderer::ensureReflection(const RenderTargets& targets, uint32_t width, uint32_t height,
    float scale, bool liquid) {
  if (!liquid && scale <= 0.f) return;
  if (!targets.liquidTarget) targets.liquidTarget = std::make_unique<LiquidTarget>();
  auto& lt = *targets.liquidTarget;
  const auto& device = resources_.device;
  const uint32_t rw = std::max(1u, uint32_t(std::ceil(width * scale)));
  const uint32_t rh = std::max(1u, uint32_t(std::ceil(height * scale)));
  wgpu::TextureDescriptor color;
  color.format = targets.hdr ? targets.hdr.GetFormat() : resources_.hdrFormat;
  color.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
  if (rw != lt.reflectionWidth || rh != lt.reflectionHeight) {
    if (lt.reflectionColorTex) lt.reflectionColorTex.Destroy();
    if (lt.reflectionDepthTex) lt.reflectionDepthTex.Destroy();
    color.size = {rw, rh, 1};
    lt.reflectionColorTex = device.CreateTexture(&color);
    lt.reflectionColor = lt.reflectionColorTex.CreateView();
    lt.reflectionDepthTex = depthTexture(device, rw, rh, 1, wgpu::TextureFormat::Depth32Float,
        wgpu::TextureUsage::RenderAttachment |
            (targets.transientColor ? wgpu::TextureUsage::TransientAttachment : wgpu::TextureUsage::None));
    lt.reflectionDepth = lt.reflectionDepthTex.CreateView();
    lt.reflectionWidth = rw;
    lt.reflectionHeight = rh;
    lt.opaqueDepth = nullptr;
  }
  if (!liquid || (lt.opaqueDepth.Get() == targets.depth.Get() && lt.oceanEpoch == oceanEpoch_))
    return;
  if (!lt.liquid || lt.liquid.GetWidth() != width || lt.liquid.GetHeight() != height) {
    targets.effectTargets.reset();
    if (lt.liquid) lt.liquid.Destroy();
    color.size = {width, height, 1};
    color.usage |= wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::CopySrc;
    lt.liquid = device.CreateTexture(&color);
    lt.liquidView = lt.liquid.CreateView();
    lt.restoreGroup = nullptr;
  }
  lt.opaqueDepth = targets.depth;
  lt.oceanEpoch = oceanEpoch_;
  const wgpu::BindGroupEntry entries[] = {
    {.binding = 0, .textureView = lt.reflectionColor},
    {.binding = 1, .sampler = resources_.reflectionSampler},
    {.binding = 2, .textureView = lt.liquidView},
    {.binding = 3, .textureView = targets.depth},
    {.binding = 4, .textureView = resources_.ocean.displacement},
    {.binding = 5, .textureView = resources_.ocean.differential},
    {.binding = 6, .sampler = resources_.ocean.sampler},
  };
  wgpu::BindGroupDescriptor desc;
  desc.layout = resources_.liquidLayout;
  desc.entryCount = 4;
  desc.entries = entries;
  lt.liquidBindings = device.CreateBindGroup(&desc);
  if (resources_.ocean.layout) {
    desc.layout = resources_.ocean.layout;
    desc.entryCount = std::size(entries);
    lt.oceanBindings = device.CreateBindGroup(&desc);
  }
}

uint64_t Renderer::casterKey(const Ticks& ticks, uint32_t layers, float alpha, const Vec3& eye) const {
  const auto& now = *ticks.current;
  const auto& old = *ticks.previous;
  const auto comp = column(now, schema_.globalTransform, 0) ? schema_.globalTransform : schema_.transform;
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto positions = column(now, comp, 0), rotations = column(now, comp, 1), scales = column(now, comp, 2);
  const auto oldPositions = column(old, comp, 0), oldRotations = column(old, comp, 1), oldScales = column(old, comp, 2);
  uint64_t key = 14695981039346656037ull;
  const auto mix = [&](uint32_t bits) { key = (key ^ bits) * 1099511628211ull; };
  bool billboard = false;
  const auto mixTransform = [&](uint32_t entry, uint32_t mesh) {
    const auto row = entry & 0xfffff;
    mix(word(ids, row));
    mix(mesh);
    if (row < skinHashes_.size() && skinHashes_[row]) mix(skinHashes_[row]);
    billboard = billboard || (entry & 0x80000000u);
    const auto field = [&](const Column* current, const Column* previous, uint32_t width) {
      for (uint32_t lane = 0; lane < width; ++lane) {
        const uint32_t bits = word(current, row, lane);
        mix(bits);
        if (alpha != 1.f && !(entry & kFresh)) {
          const uint32_t prev = word(previous, row, lane);
          if (prev != bits) {
            mix(prev);
            mix(std::bit_cast<uint32_t>(alpha));
          }
        }
      }
    };
    field(positions, oldPositions, 3);
    field(rotations, oldRotations, 4);
    field(scales, oldScales, 3);
  };
  for (const auto& entry : batches_.candidates) {
    if ((entry.layers & layers) && (entry.passes & (1u << uint32_t(RenderPass::Atlas))))
      mixTransform(entry.instance, batches_.groups[entry.batch].mesh);
  }
  for (const auto& batch : batches_.groups) if (batch.direct && (batch.shadowLayers & layers)) {
    mixTransform(batch.offset, batch.mesh);
    mix(batch.material);
    mix(batch.count);
    if (batch.particleState != UINT32_MAX) {
      mix(std::bit_cast<uint32_t>(particles_[batch.particleState].time));
      billboard = true;
    } else if (!resources_.computes.empty()) {
      // a kernel can move or face any generated batch, so its shadow follows compute time
      mix(std::bit_cast<uint32_t>(computeTime_));
      billboard = true;
    }
  }
  if (billboard) for (float axis : eye) key = hashFloat(key, axis);
  return key;
}

void Renderer::rebuildSceneBindings() {
  for (size_t i = 0; i < sceneBindings_.size(); ++i) {
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = resources_.frame, .size = kFrameFloatCount * sizeof(float)},
        {.binding = 1, .buffer = culler_.transforms()},
        {.binding = 3, .buffer = uploads_.tint()},
        {.binding = 4, .buffer = culler_.instances(RenderPass(i))},
        {.binding = 5, .buffer = resources_.localLights},
        {.binding = 6, .buffer = resources_.clusterCounts},
        {.binding = 7, .buffer = resources_.clusterIndices},
    };

    wgpu::BindGroupDescriptor descriptor;
    descriptor.layout = resources_.sceneLayout;
    descriptor.entryCount = std::size(entries);
    descriptor.entries = entries;
    sceneBindings_[i] = resources_.device.CreateBindGroup(&descriptor);
  }
}

void Renderer::ensureBatchCapacity(size_t count) {
  if (count <= resources_.maxBatches) return;
  uint32_t next = std::max<uint32_t>(256, resources_.maxBatches);
  while (next < count) next *= 2;
  resources_.maxBatches = next;

  wgpu::BufferDescriptor desc;
  desc.size = uint64_t(next) * resources_.batchStride;
  desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
  resources_.batch = resources_.device.CreateBuffer(&desc);
  rebuildMaterialBindings();

  if (uploads_.capacity() > 0) {
    culler_.resize(uploads_.capacity(), resources_.maxBatches, uploads_.current(), uploads_.previous());
    rebuildSceneBindings();
  }
}

void Renderer::rebuildMaterialBindings() {
  const auto bindMaps = [&](std::span<const Material::Map> maps, std::span<wgpu::BindGroupEntry> entries,
      size_t index, uint32_t start) {
    for (const auto& map : maps) {
      if (map.buffer) {
        entries[index++] = {.binding = start++, .buffer = map.buffer};
        continue;
      }
      const auto* output = map.target ? findOutput(map.target) : nullptr;
      entries[index++] = {.binding = start++, .textureView = output ? output->sample : map.view};
      entries[index++] = {.binding = start++, .sampler = map.sampler};
    }
    return index;
  };
  for (auto& mat : resources_.materials) {
    std::array<wgpu::BindGroupEntry, 35> entries{{
      {.binding = 0, .buffer = resources_.batch, .size = 16},
      {.binding = 1, .buffer = mat.uniform},
    }};
    wgpu::BindGroupDescriptor bg{.layout = resources_.batchLayout, .entryCount = 2, .entries = entries.data()};
    mat.shadowGroup = resources_.device.CreateBindGroup(&bg);
    mat.batchGroup = mat.shadowGroup;
    if (mat.layout) {
      bg.entryCount = bindMaps(mat.maps, entries, 2, 2);
      bg.layout = mat.layout;
      mat.batchGroup = resources_.device.CreateBindGroup(&bg);
    }
    if (mat.skin && skinBuffer_) {
      bg.layout = mat.skin->layout;
      entries[bg.entryCount++] = {.binding = 34, .buffer = skinBuffer_};
      mat.skin->group = resources_.device.CreateBindGroup(&bg);
    }
  }
  for (auto& effect : resources_.effects) {
    if (!effect.layout) continue;
    std::array<wgpu::BindGroupEntry, 32> entries{};
    const wgpu::BindGroupDescriptor desc{.layout = effect.layout,
        .entryCount = bindMaps(effect.maps, entries, 0, 0), .entries = entries.data()};
    effect.assets = resources_.device.CreateBindGroup(&desc);
  }
}

[[gnu::noinline]] EffectTargets& Renderer::ensureEffectTargets(const RenderTargets& targets) {
  const auto device = resources_.device;
  const auto& post = resources_.effectPost;
  // later cameras load the multisample attachment, so effects can reuse its resolve.
  const size_t sources = targets.scene ? 2 : 3;
  if (!targets.effectTargets) {
    targets.effectTargets = std::make_unique<EffectTargets>();
    auto& scratch = *targets.effectTargets;
    scratch.sources[0] = targets.hdr.CreateView();
    const auto w = targets.hdr.GetWidth(), h = targets.hdr.GetHeight();
    const auto fmt = targets.hdr.GetFormat();
    // liquid refraction and transient-MSAA restore both finish before post effects
    // run, so either full-res HDR scratch texture can double as sources[1].
    wgpu::TextureView sharedScratch;
    if (targets.liquidTarget && targets.liquidTarget->liquid &&
        targets.liquidTarget->liquid.GetWidth() == w &&
        targets.liquidTarget->liquid.GetHeight() == h &&
        targets.liquidTarget->liquid.GetFormat() == fmt) {
      sharedScratch = targets.liquidTarget->liquidView;
    } else if (targets.restoreTarget && targets.restoreTarget->texture &&
        targets.restoreTarget->texture.GetWidth() == w &&
        targets.restoreTarget->texture.GetHeight() == h &&
        targets.restoreTarget->texture.GetFormat() == fmt) {
      sharedScratch = targets.restoreTarget->view;
    }
    wgpu::TextureDescriptor desc;
    desc.size = {w, h, 1};
    desc.format = fmt;
    desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment;
    for (size_t i = 0; i + 1 < sources; ++i) {
      if (i == 0 && sharedScratch) {
        scratch.sources[1] = sharedScratch;
      } else {
        scratch.textures[i] = device.CreateTexture(&desc);
        scratch.sources[i + 1] = scratch.textures[i].CreateView();
      }
    }
  }
  auto& scratch = *targets.effectTargets;
  const auto bind = [&](const wgpu::BindGroupLayout& layout, std::initializer_list<wgpu::BindGroupEntry> entries) {
    const wgpu::BindGroupDescriptor desc{.layout = layout, .entryCount = entries.size(), .entries = entries.begin()};
    return device.CreateBindGroup(&desc);
  };
  if (!scratch.filters[1]) {
    const auto filter = post.canvas.GetBindGroupLayout(0);
    const auto composite = post.grade.GetBindGroupLayout(0);
    scratch.filters[0] = targets.bloom[0].bindings;
    scratch.composites[0] = targets.bloom[2].bindings;
    for (size_t i = 1; i < sources; ++i) {
      const wgpu::BindGroupEntry source{.binding = 0, .textureView = scratch.sources[i]};
      const wgpu::BindGroupEntry sampler{.binding = 1, .sampler = resources_.reflectionSampler};
      const wgpu::BindGroupEntry uniform{.binding = 4, .buffer = resources_.postUniform};
      scratch.filters[i] = bind(filter, {source, sampler, uniform});
      scratch.composites[i] = bind(composite, {source, sampler,
          {.binding = 2, .textureView = targets.bloom[0].target},
          {.binding = 3, .textureView = targets.bloom[1].target}, uniform});
    }
  }
  const uint64_t bytes = std::max<uint64_t>(4096, (effectsScratch_.size() + 2) * 256);
  if (!effectUniforms_ || effectUniforms_.GetSize() < bytes) {
    wgpu::BufferDescriptor desc;
    desc.size = std::bit_ceil(bytes);
    desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    effectUniforms_ = device.CreateBuffer(&desc);
  }
  if (scratch.uniforms.Get() != effectUniforms_.Get()) {
    scratch.uniforms = effectUniforms_;
    for (size_t i = 0; i < sources; ++i) {
      scratch.inputs[i] = bind(post.input, {{.binding = 0, .textureView = scratch.sources[i]},
          {.binding = 1, .textureView = targets.depth}, {.binding = 2, .buffer = scratch.uniforms, .size = 112}});
    }
  }
  return scratch;
}

[[gnu::noinline]] void Renderer::uploadSkins(const Tick& tick) {
  const auto& frame = tick.animation;
  const auto ids = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  if (skinBuffer_ && skinRevision_ == frame.revision &&
      (frame.palettes.empty() || !ids || ids->dirty.first >= ids->dirty.end)) return;
  uint32_t extent = 0;
  for (const auto& palette : frame.palettes) {
    const uint32_t row = palette.entity & 0xfffff;
    if (row < tick.extent && word(ids, row) == palette.entity) extent = std::max(extent, row + 1);
  }

  // one vec4 header, two (matrix offset, joint count) pairs per vec4, then column-major matrices.
  const size_t table = 1 + size_t(extent + 1) / 2;
  const size_t words = table * 4;
  skinUpload_.resize(words + (extent ? frame.joints.size() * 16 : 0));
  std::fill_n(skinUpload_.begin(), words, 0);
  skinHashes_.assign(extent, 0);
  skinUpload_[0] = extent;
  if (extent) {
    for (const auto& palette : frame.palettes) {
      const uint32_t row = palette.entity & 0xfffff;
      if (row >= extent || word(ids, row) != palette.entity) continue;
      skinUpload_[4 + row * 2] = uint32_t(table + size_t(palette.offset) * 4);
      skinUpload_[5 + row * 2] = palette.count;
      skinHashes_[row] = palette.hash;
    }
    std::memcpy(skinUpload_.data() + words, frame.joints.data(), frame.joints.size() * sizeof(core::Mat4));
  }
  const uint64_t size = skinUpload_.size() * sizeof(uint32_t);
  if (!skinBuffer_ || skinBuffer_.GetSize() < size) {
    wgpu::BufferDescriptor desc;
    desc.size = size;
    desc.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
    skinBuffer_ = resources_.device.CreateBuffer(&desc);
    rebuildMaterialBindings();
  }
  resources_.device.GetQueue().WriteBuffer(skinBuffer_, 0, skinUpload_.data(), size);
  skinRevision_ = frame.revision;
}

void Renderer::updateBatchOffsets() {
  const auto stride = resources_.batchStride / sizeof(uint32_t);
  batchOffsets_.resize(batches_.groups.size() * stride);
  // compact draws use firstInstance for the entire offset and share a zero uniform.
  // generated batches still need the entity id, and indirect draws need their own base.
  uint32_t slots = resources_.directDraws && batches_.modelCount() ? 1 : 0;
  if (slots) batchOffsets_[0] = 0;
  for (auto& batch : batches_.groups) {
    if (resources_.directDraws && !batch.direct) continue;
    batch.uniformOffset = slots * resources_.batchStride;
    batchOffsets_[slots++ * stride] = batch.offset;
  }
  if (slots) {
    resources_.device.GetQueue().WriteBuffer(resources_.batch, 0, batchOffsets_.data(),
        slots * resources_.batchStride);
  }
}

[[gnu::noinline]] void Renderer::encodeOcean(const wgpu::CommandEncoder& encoder, float time) {
  const auto& ocean = resources_.ocean;
  if (time == oceanTime_) return;
  const float dt = oceanTime_ < 0 ? 1.f / 60.f : std::clamp(time - oceanTime_, 0.f, .15f);
  const float clock[4] = {time, dt, 0, 0};
  resources_.device.GetQueue().WriteBuffer(ocean.clock, 0, clock, sizeof(clock));
  const auto compute = encoder.BeginComputePass();
  for (size_t i = 0; i < ocean.passes.size(); ++i) {
    const auto& pass = ocean.passes[i];
    compute.SetPipeline(pass.pipeline);
    compute.SetBindGroup(0, ocean.bindings[i == 2 ? i + foam_ : i]);
    compute.DispatchWorkgroups(pass.groups[0], pass.groups[1], pass.groups[2]);
  }
  compute.End();
  oceanTime_ = time;
  foam_ ^= 1;
}

[[gnu::noinline]] void Renderer::syncParticles(const Tick& tick) {
  const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto materials = column(tick, schema_.particles, 1);
  std::erase_if(particles_, [&](const ParticleState& state) {
    const uint32_t row = state.entity & 0xfffff;
    return word(ids, row) != state.entity || !present(mask, schema_.particles, row) ||
        word(materials, row) != state.material;
  });
  if (!hasParticles_) return;
  for (auto& batch : batches_.groups) {
    const auto& material = resources_.materials[batch.material];
    if (!batch.direct || !material.particles) continue;
    const uint32_t entity = word(ids, batch.offset & 0xfffff);
    const auto found = std::ranges::find(particles_, entity, &ParticleState::entity);
    batch.particleState = uint32_t(found - particles_.begin());
    auto& state = found == particles_.end() ?
        particles_.emplace_back(ParticleState{entity, material.id}) : *found;
    const uint64_t bytes = uint64_t(batch.count) * 64;
    if (state.slots && state.slots.GetSize() == bytes && state.pipeline.Get() == material.particles.Get())
      continue;
    if (!state.frame) {
      const wgpu::BufferDescriptor frame{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 48};
      state.frame = resources_.device.CreateBuffer(&frame);
    }
    if (!state.slots || state.slots.GetSize() != bytes) {
      const wgpu::BufferDescriptor slots{.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::Storage, .size = bytes};
      state.slots = resources_.device.CreateBuffer(&slots);
      state.time = -1.f;
    }
    state.pipeline = material.particles;
    const auto layout = state.pipeline.GetBindGroupLayout(0);
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = state.slots}, {.binding = 1, .buffer = state.frame},
    };
    const wgpu::BindGroupDescriptor desc{.layout = layout, .entryCount = 2, .entries = entries};
    state.bindings = resources_.device.CreateBindGroup(&desc);
  }
}

[[gnu::noinline]] void Renderer::runComputes(const Ticks& ticks, float alpha, float time) {
  const auto& now = *ticks.current;
  const bool advanced = time != computeTime_;
  const float dt = computeTime_ < 0.f ? 0.f : time - computeTime_;
  computeTime_ = time;
  const auto encoder = resources_.device.CreateCommandEncoder();
  if (advanced) runKernels(ticks, alpha, time, dt, encoder);
  // kernels first, so a count they wrote this frame is the one drawn
  syncCounts(now, advanced ? encoder : wgpu::CommandEncoder{});
  const auto command = encoder.Finish();
  resources_.device.GetQueue().Submit(1, &command);
}

[[gnu::noinline]] void Renderer::syncCounts(const Tick& now, const wgpu::CommandEncoder& encoder) {
  const auto buffers = column(now, schema_.instances, 3);
  if (!buffers) return;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto offsets = column(now, schema_.instances, 4);
  std::erase_if(counts_, [&](const CountState& state) {
    const uint32_t row = state.entity & 0xfffff;
    return word(ids, row) != state.entity || !present(mask, schema_.instances, row) || !word(buffers, row);
  });
  for (auto& batch : batches_.groups) {
    batch.countState = UINT32_MAX;
    const uint32_t row = batch.offset & 0xfffff;
    if (!batch.direct || !present(mask, schema_.instances, row) || !word(buffers, row)) continue;
    const auto source = std::ranges::find(resources_.computes, word(buffers, row), &ComputeAsset::id);
    if (source == resources_.computes.end() || !source->buffer) continue;
    const uint32_t entity = word(ids, row);
    auto found = std::ranges::find(counts_, entity, &CountState::entity);
    if (found == counts_.end()) {
      const wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Indirect | wgpu::BufferUsage::CopyDst,
          .size = sizeof(IndirectDraw)};
      found = counts_.insert(found, {entity, resources_.device.CreateBuffer(&desc)});
      const IndirectDraw draw{resources_.meshes[batch.mesh].bounds.indexCount, 0};
      resources_.device.GetQueue().WriteBuffer(found->args, 0, &draw, sizeof(draw));
    }
    batch.countState = uint32_t(found - counts_.begin());
    if (encoder) encoder.CopyBufferToBuffer(source->buffer, uint64_t(word(offsets, row)) * 4, found->args, 4, 4);
  }
}

[[gnu::noinline]] void Renderer::runKernels(const Ticks& ticks, float alpha, float time, float dt,
    const wgpu::CommandEncoder& encoder) {
  const auto& now = *ticks.current;
  const uint64_t frame = computeFrame_++;
  const auto ids = column(now, schema_.compute, 0);
  if (!ids) return;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto entities = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto counts = column(now, schema_.compute, 1);
  const auto orders = column(now, schema_.compute, 2);
  const auto everies = column(now, schema_.compute, 3);
  const auto params = column(now, schema_.compute, 4);
  std::erase_if(computeOnce_, [&](uint32_t entity) {
    const uint32_t row = entity & 0xfffff;
    return word(entities, row) != entity || !present(mask, schema_.compute, row);
  });
  computesScratch_.clear();
  for (uint32_t row = 0; row < now.extent; ++row) {
    if (!present(mask, schema_.compute, row) || present(mask, schema_.hidden, row) ||
        present(mask, schema_.inheritedHidden, row)) continue;
    const uint32_t id = word(ids, row), every = word(everies, row);
    if (!id) continue;
    const auto asset = std::ranges::find(resources_.computes, id, &ComputeAsset::id);
    if (asset == resources_.computes.end() || !asset->pipeline) continue;
    const uint32_t entity = word(entities, row);
    if (every == 0) {
      if (std::ranges::find(computeOnce_, entity) != computeOnce_.end()) continue;
      computeOnce_.push_back(entity);
    } else if (frame % every != 0) continue;
    const auto order = std::bit_cast<int32_t>(word(orders, row));
    auto at = computesScratch_.end();
    while (at != computesScratch_.begin() && (at - 1)->order > order) --at;
    computesScratch_.insert(at, {&*asset, order, row});
  }
  if (computesScratch_.empty()) return;
  const auto queue = resources_.device.GetQueue();
  // a web pipeline gets a new handle on every update, and a freed handle can name another pipeline
  if (computeSlotsStale_) computeSlots_.clear();
  computeSlotsStale_ = false;
  if (computeSlots_.size() < computesScratch_.size()) computeSlots_.resize(computesScratch_.size());
  // one pass per use, so a later kernel reads what an earlier one wrote to the same buffer
  for (size_t i = 0; i < computesScratch_.size(); ++i) {
    const auto& use = computesScratch_[i];
    auto& slot = computeSlots_[i];
    if (!slot.frame) {
      const wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 96};
      slot.frame = resources_.device.CreateBuffer(&desc);
    }
    if (slot.pipeline != use.asset->pipeline.Get()) {
      const wgpu::BindGroupEntry entry{.binding = 0, .buffer = slot.frame};
      const wgpu::BindGroupDescriptor desc{
          .layout = use.asset->pipeline.GetBindGroupLayout(0), .entryCount = 1, .entries = &entry};
      slot.group = resources_.device.CreateBindGroup(&desc);
      slot.pipeline = use.asset->pipeline.Get();
    }
    const uint32_t count[3] = {uint32_t(scalar(counts, use.row, 0)), uint32_t(scalar(counts, use.row, 1)),
        uint32_t(scalar(counts, use.row, 2))};
    // the entity's own pose follows the public fields, for kernels that emit from it
    const auto pose = present(mask, schema_.transform, use.row)
        ? readInterpolatedPose(ticks, schema_, use.row, alpha)
        : core::Pose{{}, {0.f, 0.f, 0.f, 1.f}, {1.f, 1.f, 1.f}};
    const struct {
      uint32_t count[4];
      float timeDt[4], params[4], position[4];
      core::Vec4 rotation;
      float scale[4];
    } data{{count[0], count[1], count[2], word(entities, use.row)}, {time, dt, 0.f, 0.f},
        {scalar(params, use.row, 0), scalar(params, use.row, 1), scalar(params, use.row, 2), scalar(params, use.row, 3)},
        {pose.position.x, pose.position.y, pose.position.z, 0.f}, pose.rotation,
        {pose.scale.x, pose.scale.y, pose.scale.z, 0.f}};
    queue.WriteBuffer(slot.frame, 0, &data, sizeof(data));
    const auto pass = encoder.BeginComputePass();
    pass.SetPipeline(use.asset->pipeline);
    pass.SetBindGroup(0, slot.group);
    if (use.asset->bindings) pass.SetBindGroup(1, use.asset->bindings);
    const auto& group = use.asset->workgroup;
    pass.DispatchWorkgroups((count[0] + group[0] - 1) / group[0], (count[1] + group[1] - 1) / group[1],
        (count[2] + group[2] - 1) / group[2]);
    pass.End();
  }
}

[[gnu::noinline]] void Renderer::simulateParticles(const Ticks& ticks, float alpha, float time) {
  const auto queue = resources_.device.GetQueue();
  wgpu::CommandEncoder encoder;
  wgpu::ComputePassEncoder pass;
  for (const auto& batch : batches_.groups) {
    if (batch.particleState == UINT32_MAX) continue;
    auto& state = particles_[batch.particleState];
    if (time == state.time) continue;
    if (!encoder) {
      encoder = resources_.device.CreateCommandEncoder();
      pass = encoder.BeginComputePass();
    }
    const auto pose = readInterpolatedPose(ticks, schema_, state.entity & 0xfffff, alpha);
    const struct {
      core::Vec4 positionTime, rotation;
      core::Vec3 scale;
      uint32_t seed;
    } frame{{pose.position.x, pose.position.y, pose.position.z, time}, pose.rotation, pose.scale, state.entity};
    queue.WriteBuffer(state.frame, 0, &frame, sizeof(frame));
    pass.SetPipeline(state.pipeline);
    pass.SetBindGroup(0, state.bindings);
    pass.DispatchWorkgroups((batch.count + 63) / 64);
    state.time = time;
  }
  if (!encoder) return;
  pass.End();
  const auto command = encoder.Finish();
  queue.Submit(1, &command);
}

void Renderer::drawBatch(BatchPass& state, uint32_t index, const wgpu::RenderPipeline& pipeline, bool materialShadow) const {
  const auto& pass = state.encoder;
  const auto view = state.view;
  const auto& batch = batches_.groups[index];
  const bool direct = batch.direct || resources_.directDraws;
  const bool compact = resources_.directDraws && !batch.direct;
  const uint32_t count = compact ? culler_.count(view, index) : batch.count;
  if (!count) return;
  const auto& mesh = resources_.meshes[batch.mesh];
  const auto& mat = resources_.materials[batch.material];
  if (mat.particles) {
    if (batch.particleState == UINT32_MAX) return;
    pass.SetVertexBuffer(3, particles_[batch.particleState].slots);
  }
  if (state.pipeline != pipeline.Get()) {
    pass.SetPipeline(pipeline);
    state.pipeline = pipeline.Get();
  }
  const bool skinned = bool(mesh.skin);
  const bool material = materialShadow || view == RenderPass::Main || view == RenderPass::Reflection;
  const auto& group = skinned ? mat.skin->group : material ? mat.batchGroup
      : compact ? resources_.materials.front().shadowGroup : mat.shadowGroup;
  if (!compact || state.group != group.Get()) {
    pass.SetBindGroup(1, group, 1, &batch.uniformOffset);
    state.group = compact ? group.Get() : nullptr;
  }
  if (state.mesh != &mesh) {
    pass.SetVertexBuffer(0, mesh.vertices);
    if (!state.mesh || state.mesh->attrs.Get() != mesh.attrs.Get()) pass.SetVertexBuffer(1, mesh.attrs);
    if (skinned) pass.SetVertexBuffer(2, mesh.skin);
    pass.SetIndexBuffer(mesh.indices, wgpu::IndexFormat::Uint32);
    state.mesh = &mesh;
  }
  if (batch.countState != UINT32_MAX) pass.DrawIndexedIndirect(counts_[batch.countState].args, 0);
  else if (direct) pass.DrawIndexed(mesh.bounds.indexCount, count, 0, 0, compact ? batch.offset : 0);
  else pass.DrawIndexedIndirect(culler_.draws(view), index * sizeof(IndirectDraw));
}

[[gnu::noinline]] void Renderer::captureProbes(
    const Ticks& ticks, const SceneSettings& settings, float alpha, float time, FrameStats& stats) {
  const auto& tick = *ticks.current;
  const auto centers = column(tick, schema_.reflectionProbe, 0);
  if (!centers) {
    probeView_ = nullptr;
    probeAtlas_ = nullptr;
    probes_ = {};
    return;
  }
  const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto field = [&](uint32_t index) { return column(tick, schema_.reflectionProbe, index); };
  const auto blends = field(1), intensities = field(2), sizes = field(3), modes = field(4), layers = field(5), volumes = field(6);
  const auto entityLayers = column(tick, schema_.layers, 0);
  const auto& environment = resources_.environment;
  auto device = resources_.device;
  std::array<ProbeState, 4> visible{};
  uint32_t count = 0, size = 0;
  for (uint32_t row = 0; row < tick.extent && count < visible.size(); ++row) {
    if (!present(mask, schema_.reflectionProbe, row) || !present(mask, schema_.transform, row) ||
        present(mask, schema_.hidden, row) || present(mask, schema_.inheritedHidden, row)) continue;
    const float intensity = scalar(intensities, row);
    const uint32_t visibleLayers = word(layers, row);
    if (!(intensity > 0.f) || !visibleLayers) continue;
    auto& probe = visible[count++];
    probe.entity = word(ids, row);
    probe.layers = visibleLayers;
    probe.volumes = word(volumes, row);
    probe.lit = present(mask, schema_.layers, row) ? word(entityLayers, row) : 1u;
    probe.size = std::clamp(std::bit_floor(word(sizes, row)), 32u, 512u);
    probe.center = readInterpolatedPose(ticks, schema_, row, alpha).position;
    const auto [x, y, z] = readVec3(centers, row);
    probe.extent = {std::max(.001f, x), std::max(.001f, y), std::max(.001f, z)};
    probe.blend = std::max(0.f, scalar(blends, row));
    probe.intensity = intensity;
    const auto mode = word(modes, row);
    probe.key = (uint64_t(probe.entity) << 32) | probe.size;
    if (mode == 0) probe.key ^= (frameIndex_ << 1);
    if (mode == 1) {
      probe.key ^= casterKey(ticks, visibleLayers, alpha, fromCore(probe.center));
      probe.key = hashFloat(hashFloat(hashFloat(probe.key, probe.center.x), probe.center.y), probe.center.z);
    }
    if (!probe.key) probe.key = 1;
    size = std::max(size, probe.size);
  }
  if (!count) {
    probeView_ = nullptr;
    if (probeAtlas_) probeAtlas_.Destroy();
    probeAtlas_ = nullptr;
    probes_ = {};
    return;
  }
  constexpr uint32_t layerCount = 6 * 4;
  if (!probeAtlas_ || probeAtlas_.GetWidth() != size) {
    if (probeAtlas_) probeAtlas_.Destroy();
    wgpu::TextureDescriptor desc;
    desc.size = {size, size, layerCount};
    desc.format = resources_.hdrFormat;
    desc.mipLevelCount = std::bit_width(size);
    desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    probeAtlas_ = device.CreateTexture(&desc);
    const wgpu::TextureViewDescriptor view{.dimension = wgpu::TextureViewDimension::e2DArray};
    probeView_ = probeAtlas_.CreateView(&view);
    probes_ = {};
  }

  constexpr float half = .70710678118f;
  constexpr std::array<std::array<float, 4>, 6> orientations{{
      {0, half, 0, half}, {0, -half, 0, half}, {-half, 0, 0, half}, {half, 0, 0, half},
      {0, 0, 0, 1}, {0, 1, 0, 0},
  }};
  const auto viewAt = [&](uint32_t layer, uint32_t mip) {
    const wgpu::TextureViewDescriptor view{.dimension = wgpu::TextureViewDimension::e2D,
        .baseMipLevel = mip, .mipLevelCount = 1, .baseArrayLayer = layer, .arrayLayerCount = 1};
    return probeAtlas_.CreateView(&view);
  };
  for (uint32_t i = 0; i < count; ++i) {
    auto& probe = visible[i];
    probe.mip = std::bit_width(size) - std::bit_width(probe.size);
    const auto previous = probes_[i];
    probes_[i] = probe;
    if (probe.key == previous.key) {
      probes_[i].normalization = previous.normalization;
      continue;
    }

    wgpu::TextureDescriptor desc;
    desc.size = {probe.size, probe.size, 1};
    desc.format = wgpu::TextureFormat::Depth32Float;
    desc.usage = wgpu::TextureUsage::RenderAttachment;
    desc.sampleCount = environment.samples;
    RenderTargets targets;
    auto probeDepthTex = device.CreateTexture(&desc);
    targets.depth = probeDepthTex.CreateView();
    targets.linear = true;
    wgpu::Texture probeColorTex;
    if (desc.sampleCount > 1) {
      desc.format = resources_.hdrFormat;
      probeColorTex = device.CreateTexture(&desc);
      targets.color = probeColorTex.CreateView();
    }
    auto view = View{probe.entity, probe.entity & 0xfffff, 1};
    view.layers = probe.layers;
    view.volumes = probe.volumes;
    view.probe = i + 1;
    const float far = std::max(75.f, 4.f * std::max({probe.extent.x, probe.extent.y, probe.extent.z}));
    for (uint32_t face = 0; face < 6; ++face) {
      auto output = viewAt(i * 6 + face, probe.mip);
      if (environment.samples > 1) targets.scene = output;
      else targets.color = output;
      const Camera pose{fromCore(probe.center), orientations[face], std::numbers::pi_v<float> * .5f, .05f, far, {}};
      drawCamera(ticks, settings, targets, output, probe.size, probe.size, view,
          alpha, time, true, true, 0, pose, 0, {}, stats);
    }
    if (probeColorTex) probeColorTex.Destroy();
    if (probeDepthTex) probeDepthTex.Destroy();
    const auto encoder = device.CreateCommandEncoder();
    const auto layout = environment.mip.GetBindGroupLayout(0);
    for (uint32_t face = 0; face < 6; ++face) {
      const auto layer = i * 6 + face;
      auto source = viewAt(layer, probe.mip);
      for (uint32_t mip = probe.mip + 1; mip < std::bit_width(size); ++mip) {
        const wgpu::BindGroupEntry entries[] = {
          {.binding = 0, .textureView = source}, {.binding = 1, .sampler = environment.sampler},
        };
        const wgpu::BindGroupDescriptor bindings{.layout = layout, .entryCount = 2, .entries = entries};
        auto output = viewAt(layer, mip);
        const auto pass = beginColor(encoder, output, {}, {});
        pass.SetPipeline(environment.mip);
        pass.SetBindGroup(0, device.CreateBindGroup(&bindings));
        pass.Draw(3);
        pass.End();
        source = std::move(output);
        ++stats.draws;
      }
    }
    const auto command = encoder.Finish();
    device.GetQueue().Submit(1, &command);
  }
  for (uint32_t i = count; i < probes_.size(); ++i) probes_[i] = {};
}

std::optional<FrameStats> Renderer::draw(const Ticks& ticks, const SceneSettings& settings,
    const RenderTargets& targets, const wgpu::Texture& target,
    std::chrono::steady_clock::time_point time, Interaction& interaction) {
  if (!ticks.current || !target) return {};
  const auto& now = *ticks.current;
  const auto queue = resources_.device.GetQueue();

  if (!lightCapacity_) {
    ensureShadowMap(sunMaps_.emplace_back(), 1, 1);
    ensureLighting(0, 0);
  }

  if (uploads_.resize(resources_.device, now.capacity)) {
    culler_.resize(now.capacity, resources_.maxBatches, uploads_.current(), uploads_.previous());
    rebuildSceneBindings();
  }
  if (now.number != lastTick_) {
    if (batches_.update(ticks, lastTick_, schema_, meshBounds_, materialFlags_)) {
      if (hasParticles_ || !particles_.empty()) syncParticles(now);
      ensureBatchCapacity(batches_.groups.size());
      culler_.upload(batches_.candidates);
      updateBatchOffsets();
    }
    uploads_.write(queue, ticks, schema_);
    if (resources_.skinned) uploadSkins(now);
    lastTick_ = now.number;
  }

  const float elapsed = std::chrono::duration<float>(time - now.committed).count();
  const float alpha = settings.speed > 0
      ? std::clamp(elapsed * settings.speed / settings.tickSeconds, 0.f, 1.f) : 1.f;
  const float gameTime = settings.gameTime + alpha * settings.tickSeconds;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  cameras_.clear();
  shadowSources_.clear();
  for (const uint32_t entity : settings.cameras) {
    if (!entity) break;
    const uint32_t row = entity & 0xfffff;
    if (word(ids, row) != entity || !present(mask, schema_.transform, row) ||
        !(present(mask, schema_.perspectiveCamera, row) || present(mask, schema_.orthographicCamera, row)))
      continue;
    View view{entity, row};
    if (present(mask, schema_.camera, row)) {
      const auto field = [&](uint32_t index) { return column(now, schema_.camera, index); };
      view.order = std::bit_cast<int32_t>(word(field(0), row));
      view.target = word(field(1), row);
      const auto rect = field(2);
      for (uint32_t lane = 0; lane < view.viewport.size(); ++lane) {
        const float value = scalar(rect, row, lane);
        if (std::isfinite(value)) view.viewport[lane] = value;
      }
      view.layers = word(field(4), row);
      view.volumes = word(field(5), row);
      view.clear = word(field(6), row);
      const auto color = field(7);
      view.clearColor = {scalar(color, row), scalar(color, row, 1), scalar(color, row, 2), scalar(color, row, 3)};
      view.every = std::max(1u, word(field(8), row));
      view.shadowsFrom = word(field(9), row);
    }
    if (view.shadowsFrom) shadowSources_.push_back(view.shadowsFrom);
    const auto at = std::lower_bound(cameras_.begin(), cameras_.end(), view,
        [](const View& a, const View& b) {
          return std::pair{a.order, a.entity} < std::pair{b.order, b.entity};
        });
    cameras_.insert(at, view);
  }
  if (sunMaps_.size() > 1) std::erase_if(sunMaps_, [&](auto& stored) {
    const bool drop = stored.owner &&
        std::ranges::find(shadowSources_, stored.owner) == shadowSources_.end();
    if (drop && stored.texture) stored.texture.Destroy();
    return drop;
  });
  const uint64_t frame = frameIndex_++;
  std::erase_if(cameras_, [frame](const View& view) { return frame % view.every != 0; });
  if (cameras_.empty()) return {};
  if (resources_.directDraws) culler_.prepareDirect(ticks, schema_, batches_.candidates, alpha);
  if (hasParticles_) simulateParticles(ticks, alpha, gameTime);
  if (!resources_.computes.empty()) runComputes(ticks, alpha, gameTime);

  volumesScratch_.clear();
  for (uint32_t row = 0; row < now.extent; ++row) {
    if (present(mask, schema_.volume, row) && !present(mask, schema_.hidden, row) &&
        !present(mask, schema_.inheritedHidden, row)) {
      auto volume = readLookComponents(now, schema_, mask, row);
      if (volume.shape) volume.pose = readInterpolatedPose(ticks, schema_, row, alpha);
      volumesScratch_.push_back(volume);
    }
  }

  FrameStats stats{};
  cameraFrames_.clear();
  if (resources_.environment.layout) {
    captureProbes(ticks, settings, alpha, gameTime, stats);
  } else if (!environmentRequested_ &&
      (column(now, schema_.skybox, 0) || column(now, schema_.atmosphere, 0) || column(now, schema_.reflectionProbe, 0))) {
    requestAsset(2);
    environmentRequested_ = true;
  }
  const auto output = target.CreateView();
  for (size_t i = 0; i < cameras_.size(); ++i) {
    const auto& camera = cameras_[i];
    const auto* offscreen = camera.target ? findOutput(camera.target) : nullptr;
    if (camera.target && !offscreen) {
      requestAsset(camera.target);
      continue;
    }
    const auto sameTarget = [&](const View& view) { return view.target == camera.target; };
    const auto here = cameras_.begin() + i;
    const auto first = std::find_if(cameras_.begin(), here, sameTarget);
    const bool last = std::none_of(here + 1, cameras_.end(), sameTarget);
    const auto pose = readInterpolatedPose(ticks, schema_, camera.row, alpha);
    Camera projection{fromCore(pose.position),
        {pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w}, 0.f, 0.f, 0.f, {}};
    float orthoHeight = 0;
    core::Vec4 clip{};
    if (present(mask, schema_.perspectiveCamera, camera.row)) {
      const auto field = [&](uint32_t index) { return column(now, schema_.perspectiveCamera, index); };
      projection.fov = scalar(field(0), camera.row);
      projection.near = scalar(field(1), camera.row);
      projection.far = scalar(field(2), camera.row);
      const auto offset = field(3);
      projection.viewOffset = {scalar(offset, camera.row), scalar(offset, camera.row, 1)};
      const auto plane = field(4);
      clip = {scalar(plane, camera.row), scalar(plane, camera.row, 1), scalar(plane, camera.row, 2),
          scalar(plane, camera.row, 3)};
    } else {
      orthoHeight = scalar(column(now, schema_.orthographicCamera, 0), camera.row);
      projection.near = scalar(column(now, schema_.orthographicCamera, 1), camera.row);
      projection.far = scalar(column(now, schema_.orthographicCamera, 2), camera.row);
    }
    if (!camera.target && cameraFrames_.empty())
      projection = interaction.predict(ticks, projection, camera.entity, settings.speed, time);
    drawCamera(ticks, settings, offscreen ? offscreen->targets : targets,
        offscreen ? offscreen->output : output, offscreen ? offscreen->width : target.GetWidth(),
        offscreen ? offscreen->height : target.GetHeight(), camera,
        alpha, gameTime, first == here, last, first->clear, projection, orthoHeight, clip, stats);
  }
  if (motion_ && motion_->seen == frameIndex_) captureMotion();
  stats.views = cameraFrames_;
  return stats;
}

[[gnu::noinline]] void Renderer::collectEffects(const Tick& now, const View& camera,
    const Vec3& eye, bool linear, bool& effectDepth, bool& displayEffect) {
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto effectIds = column(now, schema_.effect, 0);
  if (effectIds) {
    const auto cameras = column(now, schema_.effect, 1);
    const auto orders = column(now, schema_.effect, 2);
    const auto weights = column(now, schema_.effect, 3);
    const auto params = column(now, schema_.effect, 4);
    for (uint32_t row = 0; row < now.extent; ++row) {
      if (!present(mask, schema_.effect, row) || present(mask, schema_.hidden, row) ||
          present(mask, schema_.inheritedHidden, row)) continue;
      const uint32_t id = word(effectIds, row), chosenCamera = word(cameras, row);
      if (!id || (chosenCamera && chosenCamera != camera.entity)) continue;
      if (!chosenCamera && row != camera.row && (present(mask, schema_.perspectiveCamera, row) ||
          present(mask, schema_.orthographicCamera, row))) continue;
      float weight = scalar(weights, row);
      if (present(mask, schema_.volume, row)) {
        const auto volume = std::ranges::find(volumesScratch_, row, &core::VolumeInput::entity);
        if (volume == volumesScratch_.end() || !(volume->layers & camera.volumes)) continue;
        weight *= core::volumeWeight(*volume, toCore(eye));
      }
      if (!(weight > 0.f)) continue;
      const auto asset = std::ranges::find(resources_.effects, id, &EffectAsset::id);
      if (asset == resources_.effects.end()) {
        requestAsset(id);
        continue;
      }
      if (asset->display && linear) continue;
      const auto order = std::bit_cast<int32_t>(word(orders, row));
      auto at = effectsScratch_.end();
      while (at != effectsScratch_.begin() && (at - 1)->order > order) --at;
      effectsScratch_.insert(at, {&*asset, order, std::min(weight, 1.f),
          {scalar(params, row, 0), scalar(params, row, 1), scalar(params, row, 2), scalar(params, row, 3)}});
      effectDepth |= asset->depth;
      displayEffect |= asset->display;
    }
  }

}

[[gnu::noinline]] static void drawFullscreen(const wgpu::CommandEncoder& encoder,
    const FullscreenPass& effect, const wgpu::TextureView& output, FrameStats& stats,
    const wgpu::BindGroup& extra = {}, const std::array<uint32_t, 4>* scissor = nullptr) {
  if (!effect.pipeline) return;
  const auto pass = beginColor(encoder, effect.target ? effect.target : output, {}, {}, {.loadColor = scissor != nullptr});
  pass.SetPipeline(effect.pipeline);
  pass.SetBindGroup(0, effect.bindings);
  if (extra) pass.SetBindGroup(1, extra);
  if (scissor) pass.SetScissorRect((*scissor)[0], (*scissor)[1], (*scissor)[2], (*scissor)[3]);
  pass.Draw(3);
  ++stats.draws;
  pass.End();
}

[[gnu::noinline]] void Renderer::drawDepthOverlays(const wgpu::CommandEncoder& encoder,
    const RenderTargets& targets, const wgpu::TextureView& resolve, const wgpu::Texture& source,
    const std::array<uint32_t, 4>& viewport, bool keep, bool ao, bool fog, bool resolved,
    const CameraFrame& camera, const core::Mat4& projection, const core::ResolvedLook& look,
    float time, float exposure, const wgpu::BindGroup& shadows, FrameStats& stats) {
  const auto [x, y, width, height] = viewport;
  const core::Vec4 xy{projection.m[0], projection.m[5], projection.m[8], projection.m[9]};
  const core::Vec4 z{projection.m[2], projection.m[6], projection.m[10], projection.m[14]};
  const auto prepareOverlay = [&](const DepthOverlay& overlay, const auto& uniforms,
      wgpu::BindGroup& group, uint32_t slot) {
    if (!group) {
      const wgpu::BindGroupEntry entries[] = {
          {.binding = 0, .textureView = targets.depth}, {.binding = 1, .buffer = overlay.uniform},
      };
      const wgpu::BindGroupDescriptor desc{
          .layout = overlay.pipeline.GetBindGroupLayout(slot), .entryCount = std::size(entries), .entries = entries,
      };
      group = resources_.device.CreateBindGroup(&desc);
    }
    resources_.device.GetQueue().WriteBuffer(overlay.uniform, 0, uniforms, sizeof(uniforms));
  };
  const auto drawOverlay = [&](const wgpu::RenderPassEncoder& pass, const DepthOverlay& overlay,
      const wgpu::BindGroup& group, uint32_t slot) {
    pass.SetScissorRect(x, y, width, height);
    pass.SetPipeline(overlay.pipeline);
    if (slot) {
      const uint32_t offset = 0;
      pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &offset);
      pass.SetBindGroup(2, shadows);
    }
    pass.SetBindGroup(slot, group);
    pass.Draw(3);
    ++stats.draws;
  };
  if (ao) {
    const auto [ex, ey, ez] = camera.eye;
    const auto [rx, ry, rz] = camera.right;
    const auto [ux, uy, uz] = camera.up;
    const auto [fx, fy, fz] = camera.forward;
    const core::Vec4 uniforms[] = {
        {float(x), float(y), float(width), float(height)}, xy, z,
        {ex, ey, ez, time}, {rx, ry, rz, look.ao.x}, {ux, uy, uz, look.ao.y},
        {fx, fy, fz, camera.orthoHeight},
        {look.fogColor.x * exposure, look.fogColor.y * exposure, look.fogColor.z * exposure, look.fogNear},
        {look.fogFar, look.fogDensity, look.fogHeight, look.fogFalloff},
    };
    prepareOverlay(resources_.ao, uniforms, targets.aoBindings, 0);
  }
  if (fog) {
    const auto [density, anisotropy, steps] = look.volumetricFog;
    const core::Vec4 uniforms[]{xy, z,
        {density, std::clamp(anisotropy, -.95f, .95f), std::clamp(std::round(steps), 1.f, 64.f), 0.f}};
    prepareOverlay(resources_.volumetricFog, uniforms, targets.fogBindings, 3);
  }
  if (resolved) {
    const auto pass = beginColor(encoder, resolve, {}, {}, {.loadColor = true, .keepColor = true});
    if (ao) drawOverlay(pass, resources_.ao, targets.aoBindings, 0);
    if (fog) drawOverlay(pass, resources_.volumetricFog, targets.fogBindings, 3);
    pass.End();
    return;
  }
  if (targets.transientColor && targets.scene) {
    const auto& pipeline = ensureRestorePipeline(false, source.GetFormat());
    const auto& group = copyToRestoreScratch(encoder, targets, source);
    const auto pass = beginColor(encoder, targets.color, resolve, {},
        {.loadColor = false, .keepColor = false});
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, group);
    pass.Draw(3);
    ++stats.draws;
    if (ao) drawOverlay(pass, resources_.ao, targets.aoBindings, 0);
    if (fog) drawOverlay(pass, resources_.volumetricFog, targets.fogBindings, 3);
    pass.End();
    return;
  }
  if (ao) {
    const auto pass = beginColor(encoder, targets.color, fog ? wgpu::TextureView{} : resolve, {},
        {.loadColor = true, .keepColor = keep});
    drawOverlay(pass, resources_.ao, targets.aoBindings, 0);
    pass.End();
  }
  if (fog) {
    const auto pass = beginColor(encoder, targets.color, resolve, {},
        {.loadColor = true, .keepColor = keep});
    drawOverlay(pass, resources_.volumetricFog, targets.fogBindings, 3);
    pass.End();
  }
}

static wgpu::TextureView createLayer(const wgpu::Device& device, const RenderTargets& targets,
    wgpu::TextureFormat format, LayerTargets& layer) {
  wgpu::TextureDescriptor desc;
  desc.size = {targets.hdr.GetWidth(), targets.hdr.GetHeight(), 1};
  desc.format = format;
  desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
  layer.textures[0] = device.CreateTexture(&desc);
  const auto sample = layer.textures[0].CreateView();
  layer.color = sample;
  if (targets.scene) {
    desc.sampleCount = 4;
    desc.usage = wgpu::TextureUsage::RenderAttachment |
        (targets.transientColor ? wgpu::TextureUsage::TransientAttachment : wgpu::TextureUsage::None);
    layer.textures[1] = device.CreateTexture(&desc);
    layer.color = layer.textures[1].CreateView();
    layer.resolve = sample;
  }
  return sample;
}

[[gnu::noinline]] wgpu::BindGroup Renderer::encodeMotion(const wgpu::CommandEncoder& encoder,
    const Tick& tick, const RenderTargets& targets, const View& view, const std::array<uint32_t, 4>& viewport,
    const Matrix& projection, FrameStats& stats) {
  const auto& device = resources_.device;
  const auto& post = resources_.effectPost;
  if (!motion_) {
    motion_ = std::make_unique<MotionHistory>();
    const wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = sizeof(Matrix)};
    motion_->projection = device.CreateBuffer(&desc);
  }
  auto& history = *motion_;
  const auto poseBytes = culler_.transforms().GetSize();
  const auto idBytes = uint64_t(tick.capacity) * sizeof(uint32_t);
  if (!history.previous || history.previous.GetSize() != poseBytes + idBytes) {
    wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst,
        .size = poseBytes + idBytes};
    history.previous = device.CreateBuffer(&desc);
    desc.usage |= wgpu::BufferUsage::CopySrc;
    desc.size = idBytes;
    history.ids = device.CreateBuffer(&desc);
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = history.projection}, {.binding = 1, .buffer = history.previous},
        {.binding = 2, .buffer = history.ids},
    };
    const wgpu::BindGroupDescriptor bindings{.layout = post.motionVertices,
        .entryCount = std::size(entries), .entries = entries};
    history.vertices = device.CreateBindGroup(&bindings);
    history.cameras = {};
    history.tick.reset();
  }
  const auto queue = device.GetQueue();
  if (history.tick != tick.number) {
    if (const auto ids = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID))
      queue.WriteBuffer(history.ids, 0, ids->bytes.data(), std::min<uint64_t>(ids->bytes.size(), idBytes));
    history.tick = tick.number;
  }
  history.seen = frameIndex_;
  auto current = std::ranges::find(history.cameras, view.entity, &MotionHistory::Camera::entity);
  if (current == history.cameras.end()) current = std::ranges::min_element(history.cameras, {}, &MotionHistory::Camera::frame);
  const auto previous = *current;
  *current = {view.entity, view.target, frameIndex_, viewport, projection};
  if (previous.entity != view.entity || previous.target != view.target || previous.viewport != viewport ||
      previous.frame + view.every != frameIndex_) return {};
  queue.WriteBuffer(history.projection, 0, previous.projection.data(), sizeof(previous.projection));

  if (!targets.motionTargets) {
    auto& target = *(targets.motionTargets = std::make_unique<LayerTargets>());
    const auto sample = createLayer(device, targets, wgpu::TextureFormat::RGBA16Float, target);
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = history.projection}, {.binding = 1, .textureView = sample},
    };
    const wgpu::BindGroupDescriptor input{.layout = post.motionBlur.GetBindGroupLayout(1),
        .entryCount = std::size(entries), .entries = entries};
    target.input = device.CreateBindGroup(&input);
  }
  const auto& target = *targets.motionTargets;
  const auto pass = beginColor(encoder, target.color, target.resolve, targets.depth, {.readDepth = true});
  const auto [x, y, width, height] = viewport;
  pass.SetViewport(x, y, width, height, 0, 1);
  pass.SetScissorRect(x, y, width, height);
  const uint32_t offset = 0;
  pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &offset);
  pass.SetBindGroup(3, history.vertices);
  BatchPass motion{pass, RenderPass::Main};
  for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
    const auto& batch = batches_.groups[index];
    if (!(batch.layers & view.layers)) continue;
    const auto& material = resources_.materials[batch.material];
    const auto& pipeline = resources_.meshes[batch.mesh].skin ? material.skin->motion : material.motion;
    if (!pipeline) continue;
    drawBatch(motion, index, pipeline);
    ++stats.draws;
  }
  pass.End();
  return target.input;
}

const LayerTargets& Renderer::displayTargets(const RenderTargets& targets) {
  if (targets.displayTargets) return *targets.displayTargets;
  auto& target = *(targets.displayTargets = std::make_unique<LayerTargets>());
  const auto& device = resources_.device;
  const auto sample = createLayer(device, targets, wgpu::TextureFormat::RGBA8Unorm, target);
  const wgpu::BindGroupEntry entry{.binding = 0, .textureView = sample};
  const wgpu::BindGroupDescriptor input{.layout = resources_.displayLayer.GetBindGroupLayout(0),
      .entryCount = 1, .entries = &entry};
  target.input = device.CreateBindGroup(&input);
  return target;
}

[[gnu::noinline]] void Renderer::captureMotion() {
  const auto& poses = culler_.transforms();
  const auto poseBytes = poses.GetSize();
  const auto& history = *motion_;
  const auto encoder = resources_.device.CreateCommandEncoder();
  encoder.CopyBufferToBuffer(poses, 0, history.previous, 0, poseBytes);
  encoder.CopyBufferToBuffer(history.ids, 0, history.previous, poseBytes, history.ids.GetSize());
  const auto command = encoder.Finish();
  resources_.device.GetQueue().Submit(1, &command);
}

[[gnu::noinline]] void Renderer::drawEffects(const wgpu::CommandEncoder& encoder,
    const RenderTargets& targets, const wgpu::TextureView& output,
    const std::array<uint32_t, 4>& viewport, bool load, bool offscreen,
    bool bloom, bool displayEffect, float gameTime, const CameraFrame& frame,
    const core::Mat4& projection, core::Vec2 depthOfField, float motionBlur, const wgpu::BindGroup& motion,
    const wgpu::BindGroup& lut, FrameStats& stats) {
  auto& effectTargets = ensureEffectTargets(targets);
  const auto [vx, vy, viewportW, viewportH] = viewport;
  const auto queue = resources_.device.GetQueue();
  const auto fullscreen = [&](const FullscreenPass& effect, bool final = false, const wgpu::BindGroup& extra = {}) {
    drawFullscreen(encoder, effect, output, stats, extra, final && load ? &viewport : nullptr);
  };
  uint32_t source = 0;
  const auto alternate = [&] { return source == 1 ? (targets.scene ? 0u : 2u) : 1u; };
  const auto [ex, ey, ez] = frame.eye;
  const auto [rx, ry, rz] = frame.right;
  const auto [ux, uy, uz] = frame.up;
  const auto [fx, fy, fz] = frame.forward;
  const core::Vec4 region{float(vx), float(vy), float(viewportW), float(viewportH)};
  const auto drawEffect = [&](const wgpu::RenderPipeline& pipeline, uint32_t offset,
      const core::Vec4 (&values)[7], const wgpu::BindGroup& assets = {}) {
    queue.WriteBuffer(effectUniforms_, offset, values, sizeof(values));
    const uint32_t next = alternate();
    const auto pass = beginColor(encoder, effectTargets.sources[next], {}, {});
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, effectTargets.inputs[source], 1, &offset);
    if (assets) pass.SetBindGroup(1, assets);
    pass.Draw(3);
    pass.End();
    source = next;
    ++stats.draws;
  };
  if (depthOfField.y > 0.f || motion) {
    const auto& p = projection.m;
    const core::Vec4 values[] = {{depthOfField.x, depthOfField.y, frame.orthoHeight, motionBlur}, region,
        {p[0], p[5], p[8], p[9]}, {ex, ey, ez, p[2]}, {rx, ry, rz, p[6]}, {ux, uy, uz, p[10]}, {fx, fy, fz, p[14]}};
    if (motion) drawEffect(resources_.effectPost.motionBlur, 0, values, motion);
    if (depthOfField.y > 0.f) drawEffect(resources_.effectPost.depthOfField, 256, values);
  }
  const float inverseX = frame.orthoHeight > 0.f ? 0.f : 1.f / projection.m[0];
  const float inverseY = frame.orthoHeight > 0.f ? 0.f : 1.f / projection.m[5];
  const auto applyEffects = [&](bool display) {
    for (uint32_t i = 0; i < effectsScratch_.size(); ++i) {
      const auto& effect = effectsScratch_[i];
      if (effect.asset->display != display) continue;
      const core::Vec4 values[] = {effect.params, region,
          {gameTime, effect.weight, 0, 0}, {ex, ey, ez, 0},
          {rx * inverseX, ry * inverseX, rz * inverseX, projection.m[8]},
          {ux * inverseY, uy * inverseY, uz * inverseY, projection.m[9]}, {fx, fy, fz, 0}};
      drawEffect(effect.asset->pipeline, (i + 2) * 256, values, effect.asset->assets);
    }
  };
  applyEffects(false);
  if (bloom) {
    auto extract = targets.bloom[0];
    if (source) extract.bindings = effectTargets.filters[source];
    fullscreen(extract);
    fullscreen(targets.bloom[1]);
  }
  auto composite = targets.bloom[2];
  if (source) composite.bindings = effectTargets.composites[source];
  if (displayEffect) {
    const auto& post = resources_.effectPost;
    source = alternate();
    composite.target = effectTargets.sources[source];
    composite.pipeline = post.grade;
    fullscreen(composite, false, lut);
    applyEffects(true);
    fullscreen({offscreen ? post.ldr : post.canvas, effectTargets.filters[source], {}}, true);
  } else {
    fullscreen(composite, true, lut);
  }
}

void Renderer::drawCamera(const Ticks& ticks, const SceneSettings& settings, const RenderTargets& targets,
    const wgpu::TextureView& output, uint32_t width, uint32_t height, const View& camera,
    float alpha, float gameTime, bool first, bool last, uint32_t firstClear, Camera pose, float orthoHeight,
    const core::Vec4& clip, FrameStats& stats) {
  const auto& now = *ticks.current;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto queue = resources_.device.GetQueue();
  const auto [x, y, w, h] = camera.viewport;
  const auto start = [](float at, uint32_t size) {
    return std::min(uint32_t(std::clamp(at, 0.f, 1.f) * size), size - 1);
  };
  const uint32_t vx = start(x, width), vy = start(y, height);
  const uint32_t viewportW = std::clamp(uint32_t(std::clamp(w, 0.f, 1.f) * width), 1u, width - vx);
  const uint32_t viewportH = std::clamp(uint32_t(std::clamp(h, 0.f, 1.f) * height), 1u, height - vy);
  const float aspect = camera.target ? float(viewportW) / float(viewportH) :
      std::max(1.f, settings.logicalWidth * w) / std::max(1.f, settings.logicalHeight * h);
  const float camNear = pose.near, camFar = pose.far, camFov = pose.fov;

  core::Pose camPose{
      toCore(pose.position),
      {pose.rotation[0], pose.rotation[1], pose.rotation[2], pose.rotation[3]},
      {1, 1, 1},
  };
  core::Mat4 viewMat{};
  core::Mat4 projMat{};
  core::Mat4 viewProjMat{};
  core::Vec3 cRight{}, cUp{}, cForward{};
  core::makeViewFromPose(camPose, &viewMat, &cRight, &cUp, &cForward);
  const Vec3 eye = pose.position;
  const Vec3 right = fromCore(cRight);
  const Vec3 up = fromCore(cUp);
  const Vec3 forward = fromCore(cForward);
  if (orthoHeight > 0.f) {
    core::makeOrtho(orthoHeight, aspect, camNear, camFar, &projMat);
  } else {
    core::makePerspective(camFov, aspect, camNear, camFar,
        {pose.viewOffset[0], pose.viewOffset[1]}, &clip, &projMat);
  }
  core::mat4Mul(projMat, viewMat, &viewProjMat);

  const CameraFrame cameraFrame{toMatrix(viewProjMat), eye, forward, right, up, camFov, aspect, alpha,
      pose.viewOffset, orthoHeight, camNear, camFar, camera.viewport,
      {settings.logicalWidth, settings.logicalHeight}, camera.entity};
  if (!camera.probe && cameraFrames_.empty() && (!camera.target || !stats.camera.entity)) {
    stats.camera = cameraFrame;
    stats.primaryPose = pose;
  }
  if (!camera.target) cameraFrames_.push_back(cameraFrame);

  // 2. Resolve look volumes + camera overrides via freestanding Frame Core
  const auto camOverride = readLookComponents(now, schema_, mask, camera.row);
  float reflectionHeight = 0.f;
  float reflectionScale = 0.f;
  uint32_t reflectionLayers = 0;
  if (mask && !camera.probe) {
    for (uint32_t i = 0; i < now.extent; ++i) {
      if (present(mask, schema_.planarReflection, i) &&
          present(mask, schema_.transform, i) && !present(mask, schema_.hidden, i) &&
          !present(mask, schema_.inheritedHidden, i)) {
        const auto p = readInterpolatedPose(ticks, schema_, i, alpha);
        reflectionHeight = p.position.y;
        reflectionScale = scalar(column(now, schema_.planarReflection, 0), i);
        reflectionScale = reflectionScale > 0.f ? std::min(1.f, reflectionScale) : 0.f;
        reflectionLayers = camera.layers & word(column(now, schema_.planarReflection, 1), i);
        break;
      }
    }
  }
  core::ResolvedLook look{};
  core::resolveLookVolumes(volumesScratch_.data(), uint32_t(volumesScratch_.size()),
      camera.volumes, toCore(eye), &camOverride, &look);
  const bool wantsAo = !camera.probe && look.ao.x > 0.f && look.ao.y > 0.f;
  const bool ao = wantsAo && resources_.ao.pipeline;
  if (wantsAo && !ao) requestAsset(1);
  const bool wantsVolumetricFog = !camera.probe && look.volumetricFog.x > 0.f;
  const bool fog = wantsVolumetricFog && resources_.volumetricFog.pipeline;
  if (wantsVolumetricFog && !fog) requestAsset(4);
  effectsScratch_.clear();
  bool effectDepth = false, displayEffect = false;
  if (!camera.probe && resources_.effectPost.input) {
    collectEffects(now, camera, eye, targets.linear, effectDepth, displayEffect);
  } else if (const auto ids = camera.probe ? nullptr : column(now, schema_.effect, 0)) {
    for (uint32_t row = 0; row < now.extent; ++row)
      if (present(mask, schema_.effect, row) && !present(mask, schema_.hidden, row) &&
          !present(mask, schema_.inheritedHidden, row))
        requestAsset(word(ids, row));
  }
  core::Vec2 depthOfField{};
  if (!camera.probe && look.depthOfField.x > 0.f && look.depthOfField.y > 0.f) {
    if (resources_.effectPost.depthOfField) depthOfField = look.depthOfField;
    else requestAsset(5);
  }
  const bool wantsMotion = !camera.probe && look.motionBlur > 0.f;
  const bool motionReady = wantsMotion && resources_.effectPost.motionBlur;
  if (wantsMotion && !motionReady) requestAsset(6);
  effectDepth |= depthOfField.y > 0.f || motionReady;
  // tonemapped: false materials on a camera that draws to the View go to the display layer
  const bool display = !camera.probe && !camera.target && resources_.displayLayer &&
      std::ranges::any_of(batches_.groups, [&](const auto& batch) {
        return materialFlags_[batch.material].display && (batch.layers & camera.layers);
      });
  effectDepth |= display;
  bool liquid = false, blended = false, blendedDepthWrites = false;
  if (!camera.probe) for (const auto& batch : batches_.groups) {
    const auto& material = materialFlags_[batch.material];
    if (material.opaque || (display && material.display) || !(batch.layers & camera.layers)) continue;
    blended = true;
    liquid |= material.liquid;
    blendedDepthWrites |= material.depthWrite;
  }
  const auto& reflectionSkyPipeline = resources_.environment.layout
      ? resources_.environment.reflectionSky
      : resources_.reflectionSky;
  if (reflectionScale > 0.f && !reflectionSkyPipeline) {
    if (!reflectionRequested_) {
      requestAsset(7);
      reflectionRequested_ = true;
    }
    reflectionScale = 0.f;
  }
  ensureReflection(targets, width, height, reflectionScale, liquid);

  // 3. Collect directional lights + cascades / ShadowBounds caching
  struct DirLightPacked {
    uint32_t id;
    Vec3 toLight;
    float illuminance;
    Vec3 color;
    float angularSize;
    bool castsShadow;
    uint32_t cascadeCount;
    float bias;
    float normalBias;
    float softness;
    uint32_t filterKind;
    float cascadeBlend;
    uint32_t shadowSize;
    uint32_t casters;
    uint32_t updateMode; // 0 always, 1 moved, 2 once
    bool hasBounds;
    Vec3 boundsCenter;
    float boundsRadius;
    std::array<core::Mat4, 4> cascadeMats{};
    std::array<float, 4> cascadeSplits{camFar, camFar, camFar, camFar};
  };
  std::array<DirLightPacked, core::kMaxDirectionals> dirLights{};
  uint32_t dirCount = 0;
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  if (mask) {
    for (uint32_t i = 0; i < now.extent && dirCount < core::kMaxDirectionals; ++i) {
      if (!present(mask, schema_.directionalLight, i) || !present(mask, schema_.transform, i) ||
          present(mask, schema_.hidden, i) || present(mask, schema_.inheritedHidden, i)) continue;
      if (!(word(column(now, schema_.directionalLight, 3), i) & camera.layers)) continue;
      auto& dl = dirLights[dirCount++];
      dl.id = word(ids, i);
      const auto pose = readInterpolatedPose(ticks, schema_, i, alpha);
      const auto forwardDir = rotateByQuat({0, 0, 1}, pose.rotation);
      dl.toLight = normalize3({-forwardDir.x, -forwardDir.y, -forwardDir.z});
      dl.color = readVec3(column(now, schema_.directionalLight, 0), i);
      dl.illuminance = scalar(column(now, schema_.directionalLight, 1), i);
      dl.angularSize = scalar(column(now, schema_.directionalLight, 2), i);
      dl.castsShadow = dirCount == 1 && present(mask, schema_.shadow, i);
      if (dl.castsShadow) {
        dl.shadowSize = core::quantizeShadowSize(
            float(word(column(now, schema_.shadow, 0), i)) * settings.shadowScale, 4096u);
        dl.bias = scalar(column(now, schema_.shadow, 1), i);
        dl.normalBias = scalar(column(now, schema_.shadow, 2), i);
        dl.softness = scalar(column(now, schema_.shadow, 3), i);
        dl.filterKind = word(column(now, schema_.shadow, 4), i);
        dl.casters = word(column(now, schema_.shadow, 5), i);
        dl.updateMode = word(column(now, schema_.shadow, 6), i);
        if (present(mask, schema_.shadowBounds, i)) {
          dl.hasBounds = true;
          dl.boundsCenter = readVec3(column(now, schema_.shadowBounds, 0), i);
          dl.boundsRadius = std::max(0.5f, scalar(column(now, schema_.shadowBounds, 1), i));
          dl.cascadeCount = std::min(3u, resources_.maxCascades);
          dl.cascadeBlend = .1f;
          constexpr float factors[3][3] = {{1.f, 0, 0}, {.45f, 1.f, 0}, {.38f, .65f, 1.f}};
          for (uint32_t cascade = 0; cascade < dl.cascadeCount; ++cascade) {
            const float radius = dl.boundsRadius * factors[dl.cascadeCount - 1][cascade];
            core::fitSphereLightMatrix(toCore(dl.toLight), toCore(dl.boundsCenter), radius,
                dl.shadowSize, &dl.cascadeMats[cascade]);
            dl.cascadeSplits[cascade] = 2.f * radius;
          }
        } else {
          dl.cascadeCount = present(mask, schema_.cascades, i)
              ? std::clamp<uint32_t>(word(column(now, schema_.cascades, 0), i), 1u, 4u)
              : 3u;
          dl.cascadeCount = std::min(dl.cascadeCount, resources_.maxCascades);
          const float maxDist = present(mask, schema_.cascades, i)
              ? scalar(column(now, schema_.cascades, 1), i) : 60.f;
          const float lambda = present(mask, schema_.cascades, i)
              ? scalar(column(now, schema_.cascades, 2), i) : 0.6f;
          dl.cascadeBlend = present(mask, schema_.cascades, i)
              ? std::clamp(scalar(column(now, schema_.cascades, 3), i), 0.f, .5f) : .1f;
          core::fitDirectionalCascades(toCore(eye), toCore(forward), camFov, orthoHeight, aspect,
              camNear, std::min(camFar, maxDist), lambda, dl.cascadeCount, dl.shadowSize,
              toCore(dl.toLight), dl.cascadeMats.data(), dl.cascadeSplits.data());
        }
      }
    }
  }

  lightsScratch_.clear();
  const auto addLocal = [&](uint32_t i, uint32_t type, bool spot) {
    const float range = scalar(column(now, type, 2), i);
    const float intensity = scalar(column(now, type, 1), i);
    const uint32_t layers = word(column(now, type, spot ? 6 : 4), i);
    if (!(range > 0.f && intensity > 0.f && (layers & camera.layers))) return;
    const auto pose = readInterpolatedPose(ticks, schema_, i, alpha);
    core::LocalLightInput light{};
    light.entity = word(ids, i);
    light.kind = spot;
    light.position = pose.position;
    light.direction = spot ? rotateByQuat({0, 0, 1}, pose.rotation) : core::Vec3{0, -1, 0};
    light.color = toCore(readVec3(column(now, type, 0), i));
    light.intensity = intensity;
    light.range = range;
    light.layers = layers;
    if (spot) {
      light.outerAngle = std::clamp(scalar(column(now, type, 5), i), .01f, 1.53938f);
      light.outerCos = std::cos(light.outerAngle);
      light.innerCos = std::cos(std::clamp(scalar(column(now, type, 4), i), 0.f, light.outerAngle - .001f));
    }
    if (present(mask, schema_.shadow, i)) {
      const auto field = [&](uint32_t index) { return column(now, schema_.shadow, index); };
      light.hasShadow = true;
      light.shadowSize = word(field(0), i);
      light.shadowBias = scalar(field(1), i);
      light.shadowNormalBias = scalar(field(2), i);
      light.shadowSoftness = scalar(field(3), i);
      light.shadowFilter = word(field(4), i);
      light.shadowCasters = word(field(5), i);
      light.shadowUpdate = word(field(6), i);
      light.shadowPriority = scalar(field(7), i);
    }
    lightsScratch_.push_back(light);
  };
  for (uint32_t i = 0; i < now.extent; ++i) {
    if (!present(mask, schema_.transform, i) || present(mask, schema_.hidden, i) ||
        present(mask, schema_.inheritedHidden, i)) continue;
    if (present(mask, schema_.pointLight, i)) addLocal(i, schema_.pointLight, false);
    if (present(mask, schema_.spotLight, i)) addLocal(i, schema_.spotLight, true);
  }
  gpuLightsScratch_.resize(lightsScratch_.size());
  core::AtlasPackResult atlas{};
  if (!lightsScratch_.empty()) {
    gpuTilesScratch_.resize(kFrameSlots - 2);
    tileDescsScratch_.resize(gpuTilesScratch_.size());
    sortScratch_.resize(lightsScratch_.size());
    atlas = core::packLightsAndAtlas(lightsScratch_.data(), uint32_t(lightsScratch_.size()), toCore(eye),
        resources_.atlasSize, settings.shadowScale, gpuLightsScratch_.data(),
        gpuTilesScratch_.data(), tileDescsScratch_.data(), uint32_t(gpuTilesScratch_.size()),
        sortScratch_.data());
  }
  if (column(now, schema_.areaLight, 0)) {
    if (resources_.areaLights) collectAreaLights(ticks, camera.layers, alpha);
    else requestAsset(3);
  }
  const uint32_t localLightCount = uint32_t(gpuLightsScratch_.size());
  ensureLighting(localLightCount, atlas.tilesUsed);
  if (localLightCount)
    queue.WriteBuffer(resources_.localLights, 0, gpuLightsScratch_.data(), localLightCount * sizeof(core::GpuLight));

  const auto tiles = std::span(tileDescsScratch_).first(atlas.tilesUsed);
  stats.tilesUsed = std::max(stats.tilesUsed, atlas.tilesUsed);
  stats.lightsDropped += atlas.lightsDropped;
  uint32_t dirtyTiles = 0;
  tileCasters_.clear();
  for (auto& tile : tiles) {
    const auto& light = lightsScratch_[tile.lightIndex];
    auto& gpu = gpuTilesScratch_[&tile - tiles.data()];
    const uint32_t layers = tile.casters & camera.layers;
    if (light.shadowUpdate == 0) {
      ++dirtyTiles;
      continue;
    }
    auto key = (uint64_t(layers) << 32) | light.kind;
    if (light.shadowUpdate == 1) {
      auto found = std::find_if(tileCasters_.begin(), tileCasters_.end(),
          [&](const auto& row) { return row.first == layers; });
      if (found == tileCasters_.end()) {
        tileCasters_.emplace_back(layers, casterKey(ticks, layers, alpha, eye));
        found = std::prev(tileCasters_.end());
      }
      key ^= found->second;
      for (float v : gpu.viewProj) key = hashFloat(key, v);
    }
    tile.cacheHash = key;
    const auto previous = std::ranges::find_if(previousTiles_, [&](const auto& prior) {
      return prior.lightEntity == tile.lightEntity && prior.face == tile.face &&
          prior.x == tile.x && prior.y == tile.y && prior.size == tile.size && prior.cacheHash == key;
    });
    if (previous == previousTiles_.end()) ++dirtyTiles;
    else {
      tile.cached = true;
      std::ranges::copy(previousGpuTiles_[previous - previousTiles_.begin()].viewProj, gpu.viewProj);
    }
  }
  stats.cachedSkips += atlas.tilesUsed - dirtyTiles;
  if (!tiles.empty()) {
    queue.WriteBuffer(atlasTiles_, 0, gpuTilesScratch_.data(), atlas.tilesUsed * sizeof(core::GpuAtlasTile));
    previousTiles_.assign(tiles.begin(), tiles.end());
    previousGpuTiles_.assign(gpuTilesScratch_.begin(), gpuTilesScratch_.begin() + atlas.tilesUsed);
  }

  // 5. Write Frame uniform (slot 0 = main camera) + ClusterParams + PostUniform
  std::array<float, kFrameFloatCount> f{};
  std::memcpy(&f[0], viewProjMat.m, 64);
  std::memcpy(&f[16], viewMat.m, 64);
  f[32] = eye[0]; f[33] = eye[1]; f[34] = eye[2]; f[35] = gameTime;
  f[36] = look.skyZenith.x; f[37] = look.skyZenith.y; f[38] = look.skyZenith.z; f[39] = look.skyClouds;
  f[40] = look.skyHorizon.x; f[41] = look.skyHorizon.y; f[42] = look.skyHorizon.z; f[43] = resources_.ocean.clock ? 1.f : 0.f;
  f[44] = look.skyGround.x; f[45] = look.skyGround.y; f[46] = look.skyGround.z; f[47] = reflectionHeight;
  f[48] = look.ambientColor.x; f[49] = look.ambientColor.y; f[50] = look.ambientColor.z; f[51] = look.ambientIntensity;
  f[52] = look.fogColor.x; f[53] = look.fogColor.y; f[54] = look.fogColor.z; f[55] = look.fogNear;
  f[56] = look.fogFar; f[57] = look.fogDensity; f[58] = look.fogHeight; f[59] = look.fogFalloff;
  f[61] = float(now.capacity); f[62] = float(dirCount); f[63] = float(localLightCount);
  f[64] = camNear; f[65] = camFar; f[66] = float(resources_.lightsPerCluster); f[67] = viewportW;
  f[68] = viewportH; f[69] = look.skyCloudSpeed.x; f[70] = look.skyCloudSpeed.y; f[71] = float(look.ambientHemisphere);

  const DirLightPacked* sun = (dirCount > 0 && dirLights[0].castsShadow) ? &dirLights[0] : nullptr;
  bool renderSunShadows = false;
  ShadowMap* shadow = &sunMaps_.front();
  if (sun && camera.shadowsFrom) {
    const auto source = std::ranges::find(sunMaps_, camera.shadowsFrom, &ShadowMap::owner);
    if (source != sunMaps_.end() && source->light == sun->id) shadow = &*source;
    else sun = nullptr;
  }
  if (sun && !camera.shadowsFrom) {
    if (std::ranges::find(shadowSources_, camera.entity) != shadowSources_.end()) {
      const auto saved = std::ranges::find(sunMaps_, camera.entity, &ShadowMap::owner);
      shadow = saved == sunMaps_.end() ? &sunMaps_.emplace_back() : &*saved;
      shadow->owner = camera.entity;
    }
    ensureShadowMap(*shadow, sun->shadowSize, sun->cascadeCount);
    uint64_t key = 0;
    if (sun->hasBounds && sun->updateMode) {
      key = (uint64_t(sun->id) << 32) | (camera.layers & sun->casters);
      key = (key ^ sun->cascadeCount) * 1099511628211ull;
      key = (key ^ sun->shadowSize) * 1099511628211ull;
      if (sun->updateMode == 1) {
        key ^= casterKey(ticks, camera.layers & sun->casters, alpha, eye);
        for (float v : sun->toLight) key = hashFloat(key, v);
        for (float v : sun->boundsCenter) key = hashFloat(key, v);
        key = hashFloat(key, sun->boundsRadius);
      }
    }
    renderSunShadows = !key || key != shadow->key;
    if (!renderSunShadows) ++stats.cachedSkips;
    shadow->key = key;
    shadow->light = sun->id;
  }
  if (sun) {
    if (renderSunShadows) {
      shadow->cascadeCount = sun->cascadeCount;
      std::ranges::copy(sun->cascadeSplits, shadow->projection.begin());
      std::memcpy(shadow->projection.data() + 4, sun->cascadeMats.data(), sizeof(sun->cascadeMats));
    }
    f[72] = float(shadow->cascadeCount);
    f[73] = sun->bias;
    f[74] = sun->normalBias;
    f[75] = sun->softness;
    f[76] = float(shadow->size);
    f[77] = float(sun->filterKind);
    f[78] = sun->cascadeBlend;
    f[79] = look.fogSunScatter;
    std::ranges::copy(shadow->projection, f.begin() + 80);
  }
  f[79] = look.fogSunScatter;
  for (uint32_t i = 0; i < dirCount; ++i) {
    const auto& dl = dirLights[i];
    const uint32_t base = 148 + i * 8;
    f[base + 0] = dl.toLight[0]; f[base + 1] = dl.toLight[1]; f[base + 2] = dl.toLight[2]; f[base + 3] = dl.illuminance;
    f[base + 4] = dl.color[0]; f[base + 5] = dl.color[1]; f[base + 6] = dl.color[2]; f[base + 7] = dl.angularSize;
  }
  f[180] = float(resources_.atlasSize);
  f[181] = look.fogSunScatter;
  f[182] = orthoHeight;
  f[183] = 0.f;
  f[184] = 1.2f * std::pow(2.f, look.ev100 - look.exposureCompensation);
  f[185] = look.environmentDiffuse; f[186] = look.environmentSpecular;
  if (camera.probe) probes_[camera.probe - 1].normalization = 1.f / f[184];
  f[188] = camera.clearColor.r; f[189] = camera.clearColor.g;
  f[190] = camera.clearColor.b; f[191] = camera.clearColor.a;
  f[192] = float(vx); f[193] = float(vy);
  f[195] = reflectionScale > 0.f;
  queue.WriteBuffer(resources_.frame, 0, f.data(), f.size() * sizeof(float));

  if (localLightCount) {
    struct alignas(16) ClusterParams {
      float view[16];
      float nearPlane, farPlane, tanHalfFov, aspect;
      uint32_t lightCount, maxPerCluster;
      float orthoHeight, pad;
      float projectionOffset[2];
    } cp{};
    std::memcpy(cp.view, viewMat.m, 64);
    cp.nearPlane = camNear;
    cp.farPlane = camFar;
    cp.tanHalfFov = std::tan(camFov * 0.5f);
    cp.aspect = aspect;
    cp.lightCount = localLightCount;
    cp.maxPerCluster = resources_.lightsPerCluster;
    cp.orthoHeight = orthoHeight;
    cp.projectionOffset[0] = projMat.m[8];
    cp.projectionOffset[1] = projMat.m[9];
    queue.WriteBuffer(resources_.clusterParams, 0, &cp, sizeof(cp));
  }

  auto lut = resources_.neutralLut;
  {
    float lutWeight = 0;
    if (look.lut && look.lutWeight > 0.f) {
      const auto found = std::ranges::find(resources_.luts, look.lut, &ColorLut::id);
      if (found == resources_.luts.end()) requestAsset(look.lut);
      else {
        lut = found->group;
        lutWeight = look.lutWeight;
      }
    }
    struct PostUniform {
      float threshold, knee, bloomIntensity, bloomRadius, exposure;
      uint32_t tonemapCurve, bloomEnabled, pad;
      core::Vec4 grade, lift, gamma, gain, vignette, grain, region;
    } pu{};
    pu.threshold = look.bloomThreshold;
    pu.knee = look.bloomKnee;
    pu.bloomIntensity = look.bloomIntensity;
    pu.bloomRadius = look.bloomRadius;
    pu.exposure = 1.f / f[184];
    pu.tonemapCurve = look.tonemapCurve;
    pu.bloomEnabled = look.bloomEnabled;
    pu.grade = look.grade;
    pu.lift = {look.lift.x, look.lift.y, look.lift.z, lutWeight};
    pu.gamma = {look.gamma.x, look.gamma.y, look.gamma.z, 0};
    pu.gain = {look.gain.x, look.gain.y, look.gain.z, 0};
    pu.vignette = {look.vignetteColor.x, look.vignetteColor.y, look.vignetteColor.z, look.vignette.x};
    pu.grain = {look.vignette.y, look.grain.x, look.grain.y, gameTime};
    pu.region = {float(vx) / width, float(vy) / height, float(viewportW) / width, float(viewportH) / height};
    queue.WriteBuffer(resources_.postUniform, 0, &pu, sizeof(pu));
  }

  const auto encoder = resources_.device.CreateCommandEncoder();

  // GPU frustum light clustering compute pass
  if (localLightCount) {
    const auto compute = encoder.BeginComputePass();
    compute.SetPipeline(resources_.clusterPipeline);
    compute.SetBindGroup(0, clusterGroup_);
    compute.DispatchWorkgroups((kClusterCount + 63) / 64);
    compute.End();
  }

  const auto beginCull = [&](RenderPass view, const Matrix& matrix, uint32_t layers) {
    culler_.beginFrame(view, matrix, batches_.draws[size_t(view)], alpha, reflectionHeight, layers);
  };
  if (camera.layers == UINT32_MAX) {
    beginCull(RenderPass::Main, cameraFrame.projection, camera.layers);
    stats.instances += uint32_t(batches_.modelCount());
  } else {
    const auto& batches = batches_.forLayers(camera.layers);
    if (!resources_.directDraws) culler_.order(batches.order);
    culler_.beginFrame(RenderPass::Main, cameraFrame.projection, batches.draws, alpha, reflectionHeight, camera.layers);
    stats.instances += batches.instances;
  }
  const bool reflection = reflectionScale > 0.f;
  if (reflection) beginCull(RenderPass::Reflection, cameraFrame.projection, reflectionLayers);
  if (renderSunShadows && sun) {
    for (uint32_t cascade = 0; cascade < sun->cascadeCount; ++cascade) {
      beginCull(RenderPass(size_t(RenderPass::NearShadow) + cascade), toMatrix(sun->cascadeMats[cascade]),
          camera.layers & sun->casters);
    }
  }
  if (dirtyTiles) beginCull(RenderPass::Atlas, Matrix{}, camera.layers);
  culler_.encode(encoder);
  if (resources_.ocean.clock) encodeOcean(encoder, gameTime);
  const uint32_t mainFrameOffset = 0;

  const auto drawShadows = [&](const wgpu::RenderPassEncoder& pass, RenderPass view,
      uint32_t layers, uint32_t slot, const wgpu::RenderPipeline& fallback) {
    BatchPass shadows{pass, view};
    for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
      const auto& batch = batches_.groups[index];
      if (!(batch.shadowLayers & layers)) continue;
      const auto& material = resources_.materials[batch.material];
      const bool skinned = bool(resources_.meshes[batch.mesh].skin);
      const auto& variant = skinned ? material.skin->shadows[slot] : material.shadowVariants[slot];
      drawBatch(shadows, index, variant ? variant : fallback, bool(variant));
      ++stats.draws;
    }
  };

  // 7. Directional shadow cascade passes (skipped when ShadowBounds cache is warm)
  if (renderSunShadows && sun) {
    for (uint32_t cascade = 0; cascade < sun->cascadeCount; ++cascade) {
      if (!resources_.shadows[cascade] || !shadow->cascades[cascade]) continue;
      const auto view = RenderPass(size_t(RenderPass::NearShadow) + cascade);
      wgpu::RenderPassDepthStencilAttachment depth;
      depth.view = shadow->cascades[cascade];
      depth.depthClearValue = 1;
      depth.depthLoadOp = wgpu::LoadOp::Clear;
      depth.depthStoreOp = wgpu::StoreOp::Store;
      wgpu::RenderPassDescriptor descriptor{};
      descriptor.depthStencilAttachment = &depth;
      const auto pass = encoder.BeginRenderPass(&descriptor);
      pass.SetBindGroup(0, sceneBindings_[size_t(view)], 1, &mainFrameOffset);
      drawShadows(pass, view, camera.layers & sun->casters, cascade, resources_.shadows[cascade]);
      pass.End();
    }
  }

  if (dirtyTiles) {
    const bool clear = dirtyTiles == tiles.size();
    wgpu::RenderPassDepthStencilAttachment depth;
    depth.view = atlas_;
    depth.depthClearValue = 1;
    depth.depthLoadOp = clear ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
    depth.depthStoreOp = wgpu::StoreOp::Store;
    wgpu::RenderPassDescriptor descriptor{};
    descriptor.depthStencilAttachment = &depth;
    const auto pass = encoder.BeginRenderPass(&descriptor);
    for (uint32_t i = 0; i < tiles.size(); ++i) {
      const auto& tile = tiles[i];
      if (tile.cached) continue;
      const uint32_t offset = resources_.frameStride * (i + 1);
      f[183] = float(i);
      f[194] = std::bit_cast<float>(tile.casters);
      queue.WriteBuffer(resources_.frame, offset, f.data(), sizeof(f));
      pass.SetViewport(tile.x, tile.y, tile.size, tile.size, 0, 1);
      pass.SetScissorRect(tile.x, tile.y, tile.size, tile.size);
      if (!clear) {
        pass.SetPipeline(resources_.atlasClear);
        pass.Draw(3);
        ++stats.draws;
      }
      pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Atlas)], 1, &offset);
      pass.SetBindGroup(2, atlasRead_);
      drawShadows(pass, RenderPass::Atlas, camera.layers & tile.casters, 4, resources_.atlasShadow);
    }
    pass.End();
  }

  const auto& environment = resources_.environment;
  const auto lighting = environment.layout ? bindEnvironment(now, camera, eye, *shadow) : shadow->bindings;

  // 8. Planar reflection pass
  if (reflection) {
    const auto& lt = *targets.liquidTarget;
    f[67] = float(lt.reflectionWidth);
    f[68] = float(lt.reflectionHeight);
    f[192] = f[193] = 0;
    const uint32_t reflectionFrame = resources_.frameStride * (kFrameSlots - 1);
    queue.WriteBuffer(resources_.frame, reflectionFrame, f.data(), sizeof(f));
    const auto pass = beginColor(encoder, lt.reflectionColor, {}, lt.reflectionDepth);
    pass.SetPipeline(environment.layout ? environment.reflectionSky : resources_.reflectionSky);
    pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Reflection)], 1, &reflectionFrame);
    if (environment.layout) pass.SetBindGroup(2, lighting);
    pass.Draw(3);
    ++stats.draws;
    pass.SetBindGroup(2, lighting);
    BatchPass reflected{pass, RenderPass::Reflection};
    for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
      const auto& batch = batches_.groups[index];
      const auto& material = resources_.materials[batch.material];
      const auto& pipeline = resources_.meshes[batch.mesh].skin ? material.skin->reflection : material.reflection;
      if (!pipeline || !(batch.layers & reflectionLayers)) continue;
      drawBatch(reflected, index, pipeline);
      ++stats.draws;
    }
    pass.End();
  }

  // 9. Main HDR scene pass (opaque -> liquid -> transparent)
  enum class ScenePass { Opaque, Blended, Liquid, AfterLiquid };
  const bool retain = !last || (targets.depthRetained && (camera.target || firstClear >= 2));
  // keep MSAA attachments on-tile unless an intervening pass samples color or depth.
  const bool overlay = ao || fog;
  const bool separateBlending = blended && (liquid || overlay);
  const auto drawScene = [&](BatchPass& scene, ScenePass mode) {
    for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
      const auto& batch = batches_.groups[index];
      if (!(batch.layers & camera.layers)) continue;
      const auto& material = resources_.materials[batch.material];
      if (material.flags.opaque != (mode == ScenePass::Opaque) || (display && material.flags.display) ||
          (mode == ScenePass::Liquid && !material.flags.liquid) ||
          (mode == ScenePass::AfterLiquid && material.flags.liquid)) continue;
      if (material.flags.liquid) {
        const auto& lt = *targets.liquidTarget;
        scene.encoder.SetBindGroup(3, material.flags.ocean ? lt.oceanBindings : lt.liquidBindings);
      }
      drawBatch(scene, index, resources_.meshes[batch.mesh].skin ? material.skin->scene : material.scene);
      if (batch.direct) stats.instances += batch.count;
      ++stats.draws;
    }
  };
  const bool transientMsaa = targets.transientColor && bool(targets.scene);
  const bool resolvedOverlay = overlay && (!ao || resources_.ao.resolved) &&
      (!fog || resources_.volumetricFog.resolved);
  auto* lt = targets.liquidTarget.get();
  const auto scenePass = [&](ScenePass mode, const wgpu::TextureView& resolve, bool keep,
      bool restoreFromLiquid = false) {
    const bool transparent = mode != ScenePass::Opaque;
    const bool readDepth = mode == ScenePass::Liquid || (transparent && !blendedDepthWrites);
    const bool full = !vx && !vy && viewportW == width && viewportH == height;
    const bool wantLoadColor = transparent || !first || camera.clear >= 2;
    const bool restore = wantLoadColor &&
        (transientMsaa || (transparent && resolvedOverlay && bool(targets.scene)));
    wgpu::RenderPipeline restorePipeline;
    wgpu::BindGroup restoreGroup;
    if (restore) {
      restorePipeline = ensureRestorePipeline(true, targets.hdr.GetFormat());
      restoreGroup = restoreFromLiquid && lt
          ? restoreBindings(lt->restoreGroup, lt->liquidView)
          : copyToRestoreScratch(encoder, targets, targets.hdr);
    }
    // depth effects sample the resolved scene without reloading its multisample color.
    const auto pass = beginColor(encoder, targets.color,
        transientMsaa ? (resolve ? resolve : targets.scene) : resolve, targets.depth, {
        .loadColor = !restore && wantLoadColor,
        .loadDepth = transparent || (targets.depthRetained && (camera.clear == 3 || (!first && !full))),
        .keepColor = !transientMsaa && (keep || retain) && (transparent || !resolvedOverlay),
        .keepDepth = keep || retain || effectDepth,
        .readDepth = readDepth}, camera.clearColor);
    if (restore) {
      pass.SetPipeline(restorePipeline);
      pass.SetBindGroup(0, restoreGroup);
      pass.Draw(3);
      ++stats.draws;
    }
    pass.SetViewport(vx, vy, viewportW, viewportH, 0, 1);
    pass.SetScissorRect(vx, vy, viewportW, viewportH);
    if (!transparent && !first && camera.clear != 3) {
      pass.SetPipeline(resources_.clear[camera.clear == 1]);
      pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &mainFrameOffset);
      pass.Draw(3);
      ++stats.draws;
    }
    if (!transparent && camera.clear == 0) {
      pass.SetPipeline(environment.layout ? environment.sky : resources_.sky);
      pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &mainFrameOffset);
      if (environment.layout) pass.SetBindGroup(2, lighting);
      pass.Draw(3);
      ++stats.draws;
    }
    pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &mainFrameOffset);
    pass.SetBindGroup(2, lighting);
    BatchPass scene{pass, RenderPass::Main};
    drawScene(scene, mode);
    if (!transparent && blended && !separateBlending) drawScene(scene, ScenePass::Blended);
    pass.End();
  };
  const bool splitBlending = liquid && blendedDepthWrites;
  const std::array<uint32_t, 4> viewport{vx, vy, viewportW, viewportH};
  const auto opaqueResolve = liquid && targets.scene ? lt->liquidView :
      (separateBlending && !transientMsaa && !resolvedOverlay) ? wgpu::TextureView{} : targets.scene;
  scenePass(ScenePass::Opaque,
      (overlay && !transientMsaa && !resolvedOverlay) ? wgpu::TextureView{} : opaqueResolve,
      liquid || overlay);
  if (camera.probe) {
    const auto command = encoder.Finish();
    queue.Submit(1, &command);
    return;
  }
  if (overlay) drawDepthOverlays(encoder, targets,
      resolvedOverlay ? (opaqueResolve ? opaqueResolve : targets.color) : opaqueResolve,
      liquid ? lt->liquid : targets.hdr,
      viewport, blended || retain, ao, fog, resolvedOverlay, cameraFrame, projMat, look, gameTime, f[184],
      shadow->bindings, stats);
  if (liquid && !targets.scene) {
    const wgpu::TexelCopyTextureInfo source{.texture = targets.hdr};
    const wgpu::TexelCopyTextureInfo destination{.texture = lt->liquid};
    const wgpu::Extent3D size{width, height, 1};
    encoder.CopyTextureToTexture(&source, &destination, &size);
  }
  const bool restoreLiquid = transientMsaa || resolvedOverlay;
  if (splitBlending) {
    scenePass(ScenePass::Liquid, restoreLiquid ? targets.scene : wgpu::TextureView{}, true,
        restoreLiquid);
    if (restoreLiquid) {
      const wgpu::TexelCopyTextureInfo source{.texture = targets.hdr};
      const wgpu::TexelCopyTextureInfo destination{.texture = lt->liquid};
      const wgpu::Extent3D size{width, height, 1};
      encoder.CopyTextureToTexture(&source, &destination, &size);
    }
  }
  if (separateBlending) scenePass(splitBlending ? ScenePass::AfterLiquid : ScenePass::Blended,
      targets.scene, false, restoreLiquid && liquid);

  // without a blending pass the overlay exists only in the resolve. a later camera loads MSAA color.
  if (resolvedOverlay && !separateBlending && retain && targets.scene && !transientMsaa) {
    const auto& pipeline = ensureRestorePipeline(false, targets.hdr.GetFormat());
    const auto pass = beginColor(encoder, targets.color, {}, {});
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, restoreBindings(targets.sceneRestore, targets.scene));
    pass.Draw(3);
    pass.End();
    ++stats.draws;
  }

  const auto motion = motionReady ? encodeMotion(encoder, now, targets, camera, viewport, cameraFrame.projection, stats) : wgpu::BindGroup{};
  const bool bloom = look.bloomEnabled && look.bloomIntensity > 0.f;
  if (effectsScratch_.empty() && depthOfField.y <= 0.f && !motion) {
    if (bloom) {
      drawFullscreen(encoder, targets.bloom[0], output, stats);
      drawFullscreen(encoder, targets.bloom[1], output, stats);
    }
    drawFullscreen(encoder, targets.bloom[2], output, stats, lut, first ? nullptr : &viewport);
  } else {
    drawEffects(encoder, targets, output, viewport, !first, camera.target != 0,
        bloom, displayEffect, gameTime, cameraFrame, projMat, depthOfField, look.motionBlur, motion, lut, stats);
  }
  for (const auto& mip : targets.mips) drawFullscreen(encoder, mip, output, stats);
  if (display) {
    // 10. Display layer: tonemapped: false materials over the finished image, depth-tested
    // against the scene, opaque before blended in batch order
    const auto& layer = displayTargets(targets);
    const auto pass = beginColor(encoder, layer.color, layer.resolve, targets.depth,
        {.loadDepth = true, .keepDepth = retain}, {0, 0, 0, 0});
    pass.SetViewport(vx, vy, viewportW, viewportH, 0, 1);
    pass.SetScissorRect(vx, vy, viewportW, viewportH);
    pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &mainFrameOffset);
    pass.SetBindGroup(2, lighting);
    BatchPass layerPass{pass, RenderPass::Main};
    for (const bool opaque : {true, false}) {
      for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
        const auto& batch = batches_.groups[index];
        const auto& material = resources_.materials[batch.material];
        if (!material.flags.display || material.flags.opaque != opaque || !(batch.layers & camera.layers)) continue;
        drawBatch(layerPass, index, resources_.meshes[batch.mesh].skin ? material.skin->display : material.display);
        if (batch.direct) stats.instances += batch.count;
        ++stats.draws;
      }
    }
    pass.End();
    const auto over = beginColor(encoder, output, {}, {}, {.loadColor = true});
    over.SetViewport(vx, vy, viewportW, viewportH, 0, 1);
    over.SetScissorRect(vx, vy, viewportW, viewportH);
    over.SetPipeline(resources_.displayLayer);
    over.SetBindGroup(0, layer.input);
    over.Draw(3);
    ++stats.draws;
    over.End();
  }

  const auto command = encoder.Finish();
  queue.Submit(1, &command);
}

}
