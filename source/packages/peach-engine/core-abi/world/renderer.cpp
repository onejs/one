#include "renderer.h"
#include "interaction.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace peach::world {
namespace {
constexpr uint32_t kFrameFloatCount = 196;
constexpr uint32_t kClusterCount = 16 * 9 * 24;
constexpr uint64_t kOcclusionTriangles = 1'000'000;

void submit(const wgpu::Queue& queue, const wgpu::CommandEncoder& encoder) {
  const auto command = encoder.Finish();
  queue.Submit(1, &command);
}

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

bool entityVisible(const Column* mask, const RenderSchema& schema, uint32_t component, uint32_t row,
    bool needTransform = true) {
  return present(mask, component, row) && (!needTransform || present(mask, schema.transform, row)) &&
      !present(mask, schema.hidden, row) && !present(mask, schema.inheritedHidden, row);
}

core::Pose readInterpolatedPose(const Ticks& ticks, const RenderSchema& schema, uint32_t index,
    float alpha) {
  const auto& now = *ticks.current;
  const auto& before = *ticks.previous;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const uint32_t comp = present(mask, schema.globalTransform, index) ? schema.globalTransform : schema.transform;
  const auto curPos = column(now, comp, 0);
  const auto curRot = column(now, comp, 1);
  const auto curScale = column(now, comp, 2);
  core::Pose pose{toCore(readVec3(curPos, index)), readQuat(curRot, index), toCore(readVec3(curScale, index))};
  const auto dirty = [&](const Column* col) { return col && index >= col->dirty.first && index < col->dirty.end; };
  if (alpha >= 1.f || &now == &before || (!dirty(curPos) && !dirty(curRot) && !dirty(curScale))) return pose;
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto prevIds = column(before, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto prevMask = column(before, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  if (word(ids, index) != word(prevIds, index) || !present(prevMask, comp, index)) return pose;
  const auto prevPos = column(before, comp, 0);
  const auto prevRot = column(before, comp, 1);
  const auto prevScale = column(before, comp, 2);
  pose.position = {
      std::lerp(scalar(prevPos, index, 0), pose.position.x, alpha),
      std::lerp(scalar(prevPos, index, 1), pose.position.y, alpha),
      std::lerp(scalar(prevPos, index, 2), pose.position.z, alpha),
  };
  core::Vec4 q0 = readQuat(prevRot, index);
  const auto& q1 = pose.rotation;
  if (q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w < 0.f) q0 = {-q0.x, -q0.y, -q0.z, -q0.w};
  const core::Vec4 q{
      std::lerp(q0.x, q1.x, alpha),
      std::lerp(q0.y, q1.y, alpha),
      std::lerp(q0.z, q1.z, alpha),
      std::lerp(q0.w, q1.w, alpha),
  };
  const float ql = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  pose.rotation = ql > 1e-6f ? core::Vec4{q.x / ql, q.y / ql, q.z / ql, q.w / ql} : core::Vec4{0, 0, 0, 1};
  pose.scale = {
      std::lerp(scalar(prevScale, index, 0), pose.scale.x, alpha),
      std::lerp(scalar(prevScale, index, 1), pose.scale.y, alpha),
      std::lerp(scalar(prevScale, index, 2), pose.scale.z, alpha),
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
  if (present(mask, schema.ssr, i)) {
    out.flags |= 16384u;
    out.values.ssr = {value(schema.ssr, 0), value(schema.ssr, 1), value(schema.ssr, 2), value(schema.ssr, 3)};
    out.values.ssrSteps = float(word(column(tick, schema.ssr, 4), i));
  }
  return out;
}

uint64_t hashFloat(uint64_t h, float v) {
  uint32_t bits = 0;
  std::memcpy(&bits, &v, sizeof(bits));
  return (h ^ bits) * 1099511628211ull;
}

[[gnu::noinline]] wgpu::Texture depthTexture(const wgpu::Device& device, uint32_t width, uint32_t height, uint32_t layers = 1,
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

constexpr std::array<const char*, size_t(PassKind::Count)> kPassNames{
    "world.cull",
    "world.clusters",
    "world.levels",
    "world.ocean",
    "world.particles",
    "world.compute",
    "world.probes",
    "world.env.mip",
    "world.occlusion.hide",
    "world.occlusion.capture",
    "world.shadow",
    "world.atlas",
    "world.reflect",
    "world.opaque",
    "world.survey",
    "world.liquid",
    "world.blended",
    "world.ao.half",
    "world.ao",
    "world.fog",
    "world.ao+fog",
    "world.effect.opaque",
    "world.restore",
    "world.ssr.capture",
    "world.ssr.mip",
    "world.motion",
    "world.motion.blur",
    "world.dof",
    "world.effect.hdr",
    "world.effect.display",
    "world.bloom.extract",
    "world.bloom.down",
    "world.bloom.up",
    "world.composite",
    "world.grade",
    "world.present",
    "world.mip",
    "world.display",
    "world.display.over",
    "world.taa.survey",
    "world.taa.resolve",
    "world.taa.present",
    "world.depth.resolve",
};

constexpr const char* passName(PassKind kind) {
  return kPassNames[size_t(kind)];
}

[[gnu::noinline]] wgpu::RenderPassEncoder beginColor(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& color,
    const wgpu::TextureView& resolved, const wgpu::TextureView& depth, AttachmentOps ops = {},
    wgpu::Color clear = {0, 0, 0, 1}, PassKind kind = PassKind::Opaque,
    const wgpu::PassTimestampWrites* timestamps = nullptr) {
  wgpu::RenderPassColorAttachment attachment;
  attachment.view = color;
  attachment.resolveTarget = resolved;
  attachment.loadOp = ops.loadColor ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
  attachment.storeOp = kind == PassKind::Survey || (!ops.keepColor && resolved)
      ? wgpu::StoreOp::Discard : wgpu::StoreOp::Store;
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
  descriptor.label = passName(kind);
  descriptor.colorAttachmentCount = 1;
  descriptor.colorAttachments = &attachment;
  descriptor.depthStencilAttachment = depth ? &depthAttachment : nullptr;
  descriptor.timestampWrites = timestamps;
  return encoder.BeginRenderPass(&descriptor);
}

[[gnu::noinline]] wgpu::RenderPassEncoder beginDepth(const wgpu::CommandEncoder& encoder,
    const wgpu::TextureView& depth, bool load, PassKind kind,
    const wgpu::PassTimestampWrites* timestamps = nullptr) {
  wgpu::RenderPassDepthStencilAttachment attachment;
  attachment.view = depth;
  attachment.depthClearValue = 1.f;
  attachment.depthLoadOp = load ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
  attachment.depthStoreOp = wgpu::StoreOp::Store;
  wgpu::RenderPassDescriptor descriptor{};
  descriptor.label = passName(kind);
  descriptor.depthStencilAttachment = &attachment;
  descriptor.timestampWrites = timestamps;
  return encoder.BeginRenderPass(&descriptor);
}
}

[[gnu::noinline]] const wgpu::PassTimestampWrites* Renderer::beginPass(PassKind kind, const uint32_t* draws) {
  if (!profiler_ || profiler_->currentCount >= PassProfiler::kMaxPasses) return nullptr;
  const uint32_t slot = profiler_->currentCount++;
  profiler_->current[slot] = {float(uint32_t(kind)), -1.f, 0.f, 0.f};
  profiler_->activeSlot = slot;
  profiler_->activeDraws = draws;
  profiler_->activeStartDraws = draws ? *draws : 0;
  profiler_->activeStart = std::chrono::steady_clock::now();
  if (!profiler_->hasTimestamps) return nullptr;
  const auto& ring = profiler_->slots[profiler_->cursor];
  if (ring.flag || ring.count || profiler_->cursor == profiler_->pendingResolve) return nullptr;
  const uint32_t base = profiler_->cursor * PassProfiler::kMaxPasses * 2 + slot * 2;
  profiler_->wroteTimestamps = true;
  profiler_->activeWrites = {
      .querySet = profiler_->queries,
      .beginningOfPassWriteIndex = base,
      .endOfPassWriteIndex = base + 1,
  };
  return &profiler_->activeWrites;
}

[[gnu::noinline]] void Renderer::endPass() {
  if (!profiler_ || profiler_->activeSlot >= profiler_->currentCount) return;
  auto& entry = profiler_->current[profiler_->activeSlot];
  entry.cpuMs = std::chrono::duration<float, std::milli>(
      std::chrono::steady_clock::now() - profiler_->activeStart).count();
  if (profiler_->activeDraws) entry.draws = float(*profiler_->activeDraws - profiler_->activeStartDraws);
  profiler_->activeSlot = UINT32_MAX;
}

void Renderer::setProfiling(bool enabled) {
  if (!enabled) {
    if (profiler_) {
      if (profiler_->queries) profiler_->queries.Destroy();
      if (profiler_->resolve) profiler_->resolve.Destroy();
#ifndef __EMSCRIPTEN__
      for (auto& slot : profiler_->slots) {
        if (slot.flag && (slot.flag->bits.fetch_or(1u, std::memory_order_acq_rel) & 2u)) delete slot.flag;
        if (slot.readback) slot.readback.Destroy();
      }
#else
      for (auto& slot : profiler_->slots) if (slot.readback) slot.readback.Destroy();
#endif
      profiler_.reset();
    }
    return;
  }
  if (profiler_) return;
  auto next = std::make_unique<PassProfiler>();
  next->hasTimestamps = resources_.device.HasFeature(wgpu::FeatureName::TimestampQuery);
  if (next->hasTimestamps) {
    const uint32_t queryCount = PassProfiler::kMaxPasses * 2;
    const uint64_t bytes = uint64_t(queryCount) * sizeof(uint64_t);
    wgpu::QuerySetDescriptor qd{};
    qd.type = wgpu::QueryType::Timestamp;
    qd.count = queryCount * uint32_t(next->slots.size());
    next->queries = resources_.device.CreateQuerySet(&qd);
    next->resolve = makeBuffer(resources_.device, bytes,
        wgpu::BufferUsage::QueryResolve | wgpu::BufferUsage::CopySrc);
    for (auto& slot : next->slots)
      slot.readback = makeBuffer(resources_.device, bytes,
          wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead);
  }
  profiler_ = std::move(next);
}

std::span<const PassTiming> Renderer::profile() const {
  return profiler_ ? std::span<const PassTiming>(profiler_->last.data(), profiler_->lastCount)
                   : std::span<const PassTiming>{};
}

[[gnu::noinline]] wgpu::ComputePassEncoder Renderer::beginCompute(
    const wgpu::CommandEncoder& encoder, PassKind kind) {
  wgpu::ComputePassDescriptor desc{};
  desc.label = passName(kind);
  desc.timestampWrites = beginPass(kind);
  return encoder.BeginComputePass(&desc);
}

static void applyPassTimestamps(PassTiming* pending, const uint64_t* stamps, uint32_t count) {
  // tile-based GPUs begin vertex work for later passes while earlier fragment passes still drain;
  // clamping each pass start to the prior completion avoids charging earlier passes to later ones.
  uint64_t highWater = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint64_t t0 = stamps[i * 2], t1 = stamps[i * 2 + 1];
    if (t1 >= t0) {
      const uint64_t start = std::max(t0, highWater);
      pending[i].gpuMs = t1 > start ? float(double(t1 - start) * 1e-6) : 0.f;
      if (t1 > highWater) highWater = t1;
    }
  }
}

[[gnu::noinline]] void Renderer::completeProfileSlot(uint32_t idx, bool ok) {
  if (!profiler_ || idx >= profiler_->slots.size()) return;
  auto& slot = profiler_->slots[idx];
  if (ok) {
    applyPassTimestamps(slot.pending.data(), slot.stamps.data(), slot.count);
    profiler_->last = slot.pending;
    profiler_->lastCount = slot.count;
  }
  slot.count = 0;
}

[[gnu::noinline]] void Renderer::pollProfile() {
  if (!profiler_) return;
#ifndef __EMSCRIPTEN__
  for (const auto& slot : profiler_->slots) {
    if (slot.flag && !(slot.flag->bits.load(std::memory_order_acquire) & 2u)) {
      resources_.device.Tick();
      break;
    }
  }
  for (auto& slot : profiler_->slots) {
    if (!slot.flag) continue;
    const uint32_t bits = slot.flag->bits.load(std::memory_order_acquire);
    if (!(bits & 2u)) continue;
    if (bits & 4u) {
      const auto* stamps = static_cast<const uint64_t*>(
          slot.readback.GetConstMappedRange(0, uint64_t(slot.count) * 16));
      if (stamps) applyPassTimestamps(slot.pending.data(), stamps, slot.count);
      slot.readback.Unmap();
      profiler_->last = slot.pending;
      profiler_->lastCount = slot.count;
    }
    delete slot.flag;
    slot.flag = nullptr;
    slot.count = 0;
  }
#endif
  profiler_->currentCount = 0;
  profiler_->pendingSlot = UINT32_MAX;
  profiler_->wroteTimestamps = false;
}

[[gnu::noinline]] void Renderer::finishProfile(const wgpu::CommandEncoder& encoder) {
  if (!profiler_) return;
  if (!profiler_->hasTimestamps) {
    if (profiler_->currentCount) {
      profiler_->last = profiler_->current;
      profiler_->lastCount = profiler_->currentCount;
    }
    return;
  }
  // resolve the prior frame's settled query slice at the end of this frame's command buffer
  // so trailing Metal fragment passes finish without MTLSharedEvent serialization stalls.
  if (profiler_->pendingResolve != UINT32_MAX) {
    const uint32_t r = std::exchange(profiler_->pendingResolve, UINT32_MAX);
    auto& rSlot = profiler_->slots[r];
    encoder.ResolveQuerySet(profiler_->queries, r * PassProfiler::kMaxPasses * 2, rSlot.count * 2,
        profiler_->resolve, 0);
    encoder.CopyBufferToBuffer(profiler_->resolve, 0, rSlot.readback, 0, uint64_t(rSlot.count) * 16);
    profiler_->pendingSlot = r;
  }
  if (profiler_->wroteTimestamps && profiler_->currentCount) {
    const uint32_t w = profiler_->cursor;
    auto& wSlot = profiler_->slots[w];
    wSlot.pending = profiler_->current;
    wSlot.count = profiler_->currentCount;
    profiler_->pendingResolve = w;
    profiler_->cursor = (w + 1u) % uint32_t(profiler_->slots.size());
    profiler_->wroteTimestamps = false;
  }
}

[[gnu::noinline]] void Renderer::submitProfile() {
  if (!profiler_ || profiler_->pendingSlot == UINT32_MAX) return;
  const uint32_t idx = std::exchange(profiler_->pendingSlot, UINT32_MAX);
  auto& slot = profiler_->slots[idx];
  const uint32_t count = slot.count;
  if (resources_.readTimestamps) {
    resources_.readTimestamps(slot.readback.Get(), count * 16, slot.stamps.data(),
        resources_.timestampContext, idx);
  }
#ifndef __EMSCRIPTEN__
  else {
    auto* flag = (slot.flag = new PassProfiler::MapFlag{});
    slot.readback.MapAsync(wgpu::MapMode::Read, 0, uint64_t(count) * 16, wgpu::CallbackMode::AllowSpontaneous,
        [flag](wgpu::MapAsyncStatus status, wgpu::StringView) {
          const uint32_t add = 2u | (status == wgpu::MapAsyncStatus::Success ? 4u : 0u);
          if (flag->bits.fetch_or(add, std::memory_order_acq_rel) & 1u) delete flag;
        });
  }
#endif
}

Renderer::Renderer(RenderResources resources, RenderSchema schema, wgpu::StringView shader)
    : resources_(std::move(resources)), schema_(schema), culler_(resources_.device, shader) {
#if defined(__APPLE__) && TARGET_OS_IOS
  resources_.adaptiveDirect = true;
#endif
  batches_.indirectFirstInstance = resources_.device.HasFeature(wgpu::FeatureName::IndirectFirstInstance);
  rebuildBatchAssets();
}

Renderer::~Renderer() {
  setProfiling(false);
  for (auto& map : sunMaps_) if (map.texture) map.texture.Destroy();
  if (atlasTexture_) atlasTexture_.Destroy();
  if (probeAtlas_) probeAtlas_.Destroy();
}

[[gnu::noinline]] static wgpu::RenderPipeline fullscreenCopyPipeline(const wgpu::Device& device,
    wgpu::BindGroupLayout& bgl, const char* code, wgpu::TextureFormat colorFormat,
    bool withDepth, bool depthWrite, uint32_t samples) {
  if (!bgl) {
    wgpu::BindGroupLayoutEntry entry;
    entry.binding = 0;
    entry.visibility = wgpu::ShaderStage::Fragment;
    entry.texture.sampleType = depthWrite ? wgpu::TextureSampleType::Depth : wgpu::TextureSampleType::Float;
    entry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
    entry.texture.multisampled = depthWrite;
    wgpu::BindGroupLayoutDescriptor bglDesc{.entryCount = 1, .entries = &entry};
    bgl = device.CreateBindGroupLayout(&bglDesc);
  }
  wgpu::PipelineLayoutDescriptor pld{.bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl};
  const auto layout = device.CreatePipelineLayout(&pld);
  wgpu::ShaderSourceWGSL wgsl;
  wgsl.code = code;
  wgpu::ShaderModuleDescriptor smd;
  smd.nextInChain = &wgsl;
  const auto module = device.CreateShaderModule(&smd);
  wgpu::ColorTargetState target{.format = colorFormat};
  wgpu::FragmentState frag{.module = module, .entryPoint = "f",
      .targetCount = depthWrite ? 0u : 1u, .targets = depthWrite ? nullptr : &target};
  wgpu::DepthStencilState depth{.format = wgpu::TextureFormat::Depth32Float,
      .depthWriteEnabled = depthWrite ? wgpu::OptionalBool::True : wgpu::OptionalBool::False,
      .depthCompare = wgpu::CompareFunction::Always};
  wgpu::RenderPipelineDescriptor desc;
  desc.layout = layout;
  desc.vertex.module = module;
  desc.vertex.entryPoint = "v";
  desc.fragment = &frag;
  desc.depthStencil = withDepth ? &depth : nullptr;
  desc.multisample.count = samples;
  return device.CreateRenderPipeline(&desc);
}

const wgpu::RenderPipeline& Renderer::ensureRestorePipeline(
    bool withDepth, wgpu::TextureFormat format) {
  const size_t idx = format == wgpu::TextureFormat::RG11B10Ufloat ? 1u : 0u;
  auto& slot = (withDepth ? restoreColor_ : restoreColorNoDepth_)[idx];
  if (slot) return slot;
  static constexpr const char kRestoreShader[] =
      "@group(0)@binding(0)var s:texture_2d<f32>;"
      "@vertex fn v(@builtin(vertex_index)i:u32)->@builtin(position)vec4f{"
      "return vec4f(f32((i<<1u)&2u)*2.-1.,f32(i&2u)*2.-1.,0.,1.);}"
      "@fragment fn f(@builtin(position)p:vec4f)->@location(0)vec4f{return textureLoad(s,vec2i(p.xy),0);}";
  slot = fullscreenCopyPipeline(resources_.device, restoreLayout_, kRestoreShader, format, withDepth, false, 4);
  return slot;
}

const wgpu::BindGroup& Renderer::restoreBindings(wgpu::BindGroup& group, const wgpu::TextureView& view) {
  if (!group) {
    const wgpu::BindGroupEntry entry{.binding = 0, .textureView = view};
    group = makeBindGroup(resources_.device, restoreLayout_, {&entry, 1});
  }
  return group;
}

RestoreTarget& Renderer::copyToRestoreScratch(
    const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
    const wgpu::Texture& source) {
  const uint32_t width = source.GetWidth();
  const uint32_t height = source.GetHeight();
  auto& slot = targets.restoreTarget;
  if (!slot || !slot->texture || slot->texture.GetWidth() != width ||
      slot->texture.GetHeight() != height) {
    targets.effectTargets.reset();
    slot = std::make_unique<RestoreTarget>();
    slot->texture = depthTexture(resources_.device, width, height, 1, source.GetFormat(),
        wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment);
    slot->view = slot->texture.CreateView();
  }
  const wgpu::TexelCopyTextureInfo src{.texture = source};
  const wgpu::TexelCopyTextureInfo dst{.texture = slot->texture};
  const wgpu::Extent3D size{width, height, 1};
  encoder.CopyTextureToTexture(&src, &dst, &size);
  return *slot;
}

[[gnu::noinline]] void Renderer::ensureDepthResolvePipeline() {
  if (depthResolvePipeline_) return;
  static constexpr const char kDepthResolveShader[] =
      "@group(0)@binding(0)var s:texture_depth_multisampled_2d;"
      "@vertex fn v(@builtin(vertex_index)i:u32)->@builtin(position)vec4f{"
      "return vec4f(f32((i<<1u)&2u)*2.-1.,f32(i&2u)*2.-1.,0.,1.);}"
      "@fragment fn f(@builtin(position)p:vec4f)->@builtin(frag_depth)f32{return textureLoad(s,vec2i(p.xy),0);}";
  depthResolvePipeline_ = fullscreenCopyPipeline(resources_.device, depthResolveLayout_,
      kDepthResolveShader, wgpu::TextureFormat::Undefined, true, true, 1);
}

[[gnu::noinline]] const wgpu::TextureView& Renderer::resolvedDepthView(const RenderTargets& targets) {
  if (!resources_.resolvedDepth || !targets.scene || !targets.hdr) return targets.depth;
  const uint32_t width = targets.hdr.GetWidth();
  const uint32_t height = targets.hdr.GetHeight();
  if (!targets.depthResolved || targets.depthResolved->width != width ||
      targets.depthResolved->height != height ||
      targets.depthResolved->source.Get() != targets.depth.Get()) {
    ensureDepthResolvePipeline();
    auto& dr = *(targets.depthResolved = std::make_unique<DepthResolveTarget>());
    dr.texture = depthTexture(resources_.device, width, height);
    dr.view = dr.texture.CreateView();
    dr.source = targets.depth;
    dr.width = width;
    dr.height = height;
    const wgpu::BindGroupEntry entry{.binding = 0, .textureView = targets.depth};
    dr.group = makeBindGroup(resources_.device, depthResolveLayout_, {&entry, 1});
    targets.aoBindings = nullptr;
    targets.fogBindings = nullptr;
    targets.aoTarget.reset();
    targets.ssrTarget.reset();
  }
  return targets.depthResolved->view;
}

[[gnu::noinline]] void Renderer::resolveDepth(const wgpu::CommandEncoder& encoder,
    const RenderTargets& targets, const std::array<uint32_t, 4>& viewport, bool load, FrameStats& stats) {
  if (!resources_.resolvedDepth || !targets.scene || !targets.hdr) return;
  resolvedDepthView(targets);
  const auto& dr = *targets.depthResolved;
  const auto pass = beginDepth(encoder, dr.view, load, PassKind::DepthResolve,
      beginPass(PassKind::DepthResolve, &stats.draws));
  pass.SetScissorRect(viewport[0], viewport[1], viewport[2], viewport[3]);
  pass.SetPipeline(depthResolvePipeline_);
  pass.SetBindGroup(0, dr.group);
  pass.Draw(3);
  ++stats.draws;
  pass.End();
  endPass();
}

void Renderer::releaseSkinBuffers() {
  skinBuffer_ = nullptr;
  std::vector<uint32_t>().swap(skinUpload_);
  std::vector<uint32_t>().swap(skinHashes_);
}

void Renderer::updateResources(RenderAssets next) {
  resources_.skinned = next.skinned;
  resources_.areaLights = next.areaLights;
  if (!next.skinned && skinBuffer_) releaseSkinBuffers();
  resources_.meshes = std::move(next.meshes);
  resources_.materials.swap(next.materials);
  resources_.outputs = std::move(next.outputs);
  resources_.luts = std::move(next.luts);
  if (next.ao.pipeline) resources_.ao = std::move(next.ao);
  if (next.volumetricFog.pipeline) resources_.volumetricFog = std::move(next.volumetricFog);
  if (next.ssr.layout) resources_.ssr = std::move(next.ssr);
  resources_.effects = std::move(next.effects);
  resources_.computes = std::move(next.computes);
  resources_.cameraMaterials = std::move(next.cameraMaterials);
  computeSlotsStale_ = true;
  if (next.effectPost.input) resources_.effectPost = std::move(next.effectPost);
  if (next.occlusion.hide) resources_.occlusion = std::move(next.occlusion);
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
  ++surfaceRevision_;
  rebuildBatchAssets(next.materials);
  lastTick_.reset();
  for (auto& map : sunMaps_) map.key = 0;
  previousTiles_.clear();
}

void Renderer::rebuildBatchAssets(std::span<const Material> previous) {
  meshBounds_.clear();
  materialFlags_.clear();
  hasParticles_ = false;
  for (const auto& mesh : resources_.meshes) meshBounds_.push_back(mesh.bounds);
  for (const auto& material : resources_.materials) {
    materialFlags_.push_back(material.flags);
    hasParticles_ |= bool(material.particles);
  }
  rebuildMaterialBindings(previous);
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
  map.bindings = makeBindGroup(resources_.device, resources_.shadowLayout, entries);
}

constexpr uint32_t kProbeColumns = 16, kMaxProbes = 1024, kGridSpan = 80, kGridPad = 8, kGridRest = 9;
// four volumes, the probes to relight and each volume's grid shape and offset
using ProbeFrame = std::array<core::Vec4, 17>;

struct Renderer::ProbeVolumes {
  struct Volume {
    uint32_t entity = 0, first = 0, count = 0, layers = 0, lit = 0;
    core::Vec3 counts{}, center{}, extent{};
    float blend = 0, intensity = 0;
    uint64_t key = 0, captured = 0;
    uint32_t start = 0, cells = 0, update = 0, rest = 0;
    core::Vec3 size{};
    float scale = 0;
    bool ready = false;
  };
  std::array<Volume, 4> list{};
  uint32_t total = 0, cursor = 0, relit = 0, axis = 0, active = 0;
  uint64_t capturing = 0;
  bool initialize = false;
  wgpu::TextureView irradianceView, distanceView, color;
  wgpu::Buffer field, scratch, grid, light, update;
  wgpu::BindGroup input, lightInput, output, capture, sky;
  wgpu::TextureView skyView;

  [[gnu::always_inline]] void frame(ProbeFrame& out, uint32_t layers, bool shown) const {
    out[12].w = float(kGridSpan);
    for (size_t i = 0; i < list.size(); ++i) {
      const auto& v = list[i];
      if (!v.ready || !(v.lit & layers)) continue;
      out[i * 3] = {v.center.x, v.center.y, v.center.z, float(v.first)};
      out[i * 3 + 1] = {v.extent.x, v.extent.y, v.extent.z, v.blend};
      // light bounces between probes at full strength, or a high intensity would feed itself
      out[i * 3 + 2] = {v.counts.x, v.counts.y, v.counts.z, shown ? v.intensity : 1.f};
      out[13 + i] = {v.size.x, v.size.y, v.size.z, float(v.start)};
      out[12].y = float(i + 1);
    }
  }
};

struct Renderer::EnvCache {
  std::array<core::Vec4, 17> env{};
  ProbeFrame volume{};
  bool hasEnv = false;
  bool hasVolume = false;
};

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
      const auto [sin, cos] = core::sinCos(angle);
      values[0] = {float(cos), float(sin), std::max(0.f, intensity), sky.weight};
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
  if (!envCache_) envCache_ = {new EnvCache(), [](EnvCache* p) { delete p; }};
  if (!environmentFrame_) {
    const wgpu::BufferDescriptor frame{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = sizeof(values)};
    environmentFrame_ = resources_.device.CreateBuffer(&frame);
    envCache_->hasEnv = false;
  }
  if (!envCache_->hasEnv || std::memcmp(envCache_->env.data(), values.data(), sizeof(values))) {
    envCache_->env = values;
    envCache_->hasEnv = true;
    resources_.device.GetQueue().WriteBuffer(environmentFrame_, 0, values.data(), sizeof(values));
  }
  auto irradiance = environment.emptyVolume, distance = environment.emptyVolume;
  if (environment.volumes) {
    ProbeFrame volumes{};
    if (volumes_) {
      irradiance = volumes_->irradianceView;
      distance = volumes_->distanceView;
      volumes_->frame(volumes, camera.layers, true);
    }
    if (!volumeFrame_) {
      const wgpu::BufferDescriptor frame{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
          .size = sizeof(volumes)};
      volumeFrame_ = resources_.device.CreateBuffer(&frame);
      envCache_->hasVolume = false;
    }
    if (!envCache_->hasVolume || std::memcmp(envCache_->volume.data(), volumes.data(), sizeof(volumes))) {
      envCache_->volume = volumes;
      envCache_->hasVolume = true;
      resources_.device.GetQueue().WriteBuffer(volumeFrame_, 0, volumes.data(), sizeof(volumes));
    }
  }
  if (boundSky_.Get() != skyView.Get() || boundProbes_.Get() != probeTexture.Get() ||
      boundVolume_.Get() != irradiance.Get() ||
      boundShadow_.Get() != shadow.bindings.Get()) {
    wgpu::BindGroupEntry entries[11] = {
      {.binding = 0, .textureView = shadow.view},
      {.binding = 1, .sampler = resources_.shadowSampler},
      {.binding = 2, .textureView = atlas_},
      {.binding = 3, .buffer = atlasTiles_},
      {.binding = 4, .buffer = environmentFrame_},
      {.binding = 5, .textureView = skyView},
      {.binding = 7, .sampler = environment.sampler},
    };
    size_t count = 7;
    if (environment.emptyProbe) entries[count++] = {.binding = 6, .textureView = probeTexture};
    if (environment.volumes) {
      entries[count++] = {.binding = 8, .buffer = volumeFrame_};
      entries[count++] = {.binding = 9, .textureView = irradiance};
      entries[count++] = {.binding = 10, .textureView = distance};
    }
    const wgpu::BindGroupDescriptor desc{.layout = environment.layout, .entryCount = count, .entries = entries};
    environmentGroup_ = resources_.device.CreateBindGroup(&desc);
    boundSky_ = skyView;
    boundProbes_ = probeTexture;
    boundVolume_ = irradiance;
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
  const auto storage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst;
  if (!lightCapacity_ || lightCount > lightCapacity_) {
    lightCapacity_ = std::max(64u, std::bit_ceil(lightCount));
    const bool rebound = bool(resources_.localLights);
    resources_.localLights = makeBuffer(device, uint64_t(lightCapacity_) * sizeof(core::GpuLight), storage);
    const wgpu::BindGroupEntry entries[] = {
      {.binding = 0, .buffer = resources_.clusterParams},
      {.binding = 1, .buffer = resources_.localLights},
      {.binding = 2, .buffer = resources_.clusterCounts},
      {.binding = 3, .buffer = resources_.clusterIndices},
    };
    clusterGroup_ = makeBindGroup(device, resources_.clusterPipeline.GetBindGroupLayout(0), entries);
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
    atlasTiles_ = makeBuffer(device, uint64_t(std::max(1u, tileCapacity_)) * sizeof(core::GpuAtlasTile), storage);
    for (auto& map : sunMaps_) rebuildShadowBindings(map);
    const wgpu::BindGroupEntry entry{.binding = 3, .buffer = atlasTiles_};
    atlasRead_ = makeBindGroup(device, resources_.atlasReadLayout, {&entry, 1});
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
    if (!entityVisible(mask, schema_, type, i) || !(word(masks, i) & layers)) continue;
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
  const auto format = targets.hdr ? targets.hdr.GetFormat() : resources_.hdrFormat;
  const auto baseUsage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
  if (rw != lt.reflectionWidth || rh != lt.reflectionHeight) {
    if (lt.reflectionColorTex) lt.reflectionColorTex.Destroy();
    if (lt.reflectionDepthTex) lt.reflectionDepthTex.Destroy();
    lt.reflectionColorTex = depthTexture(device, rw, rh, 1, format, baseUsage);
    lt.reflectionColor = lt.reflectionColorTex.CreateView();
    lt.reflectionDepthTex = depthTexture(device, rw, rh, 1, wgpu::TextureFormat::Depth32Float,
        wgpu::TextureUsage::RenderAttachment |
            (targets.transientColor ? wgpu::TextureUsage::TransientAttachment : wgpu::TextureUsage::None));
    lt.reflectionDepth = lt.reflectionDepthTex.CreateView();
    lt.reflectionWidth = rw;
    lt.reflectionHeight = rh;
    lt.opaqueDepth = nullptr;
  }
  if (!liquid) return;
  const auto& depthView = resolvedDepthView(targets);
  if (lt.opaqueDepth.Get() == depthView.Get() && lt.oceanEpoch == oceanEpoch_)
    return;
  if (!lt.liquid || lt.liquid.GetWidth() != width || lt.liquid.GetHeight() != height) {
    targets.effectTargets.reset();
    if (lt.liquid) lt.liquid.Destroy();
    lt.liquid = depthTexture(device, width, height, 1, format,
        baseUsage | wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::CopySrc);
    lt.liquidView = lt.liquid.CreateView();
    lt.restoreGroup = nullptr;
  }
  lt.opaqueDepth = depthView;
  lt.oceanEpoch = oceanEpoch_;
  const wgpu::BindGroupEntry entries[] = {
    {.binding = 0, .textureView = lt.reflectionColor},
    {.binding = 1, .sampler = resources_.reflectionSampler},
    {.binding = 2, .textureView = lt.liquidView},
    {.binding = 3, .textureView = depthView},
    {.binding = 4, .textureView = resources_.ocean.displacement},
    {.binding = 5, .textureView = resources_.ocean.differential},
    {.binding = 6, .sampler = resources_.ocean.sampler},
  };
  lt.liquidBindings = makeBindGroup(device, resources_.liquidLayout, {entries, 4});
  if (resources_.ocean.layout) lt.oceanBindings = makeBindGroup(device, resources_.ocean.layout, entries);
}

uint64_t Renderer::casterKey(const Ticks& ticks, uint32_t layers, float alpha, const Vec3& eye, bool surfaces) const {
  const auto& now = *ticks.current;
  const auto& old = *ticks.previous;
  const auto comp = column(now, schema_.globalTransform, 0) ? schema_.globalTransform : schema_.transform;
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto positions = column(now, comp, 0), rotations = column(now, comp, 1), scales = column(now, comp, 2);
  const auto oldPositions = column(old, comp, 0), oldRotations = column(old, comp, 1), oldScales = column(old, comp, 2);
  uint64_t key = 14695981039346656037ull;
  const auto mix = [&](uint32_t bits) { key = (key ^ bits) * 1099511628211ull; };
  bool billboard = false;
  const uint32_t alphaBits = std::bit_cast<uint32_t>(alpha);
  const auto mixTransform = [&](uint32_t entry, uint32_t mesh) {
    const auto row = entry & 0xfffff;
    mix(word(ids, row));
    mix(mesh);
    if (row < skinHashes_.size() && skinHashes_[row]) mix(skinHashes_[row]);
    billboard = billboard || (entry & 0x80000000u);
    const bool interp = alpha != 1.f && !(entry & kFresh);
    const auto field = [&](const Column* current, const Column* previous, uint32_t width) {
      for (uint32_t lane = 0; lane < width; ++lane) {
        const uint32_t bits = word(current, row, lane);
        mix(bits);
        if (interp) {
          const uint32_t prev = word(previous, row, lane);
          if (prev != bits) {
            mix(prev);
            mix(alphaBits);
          }
        }
      }
    };
    field(positions, oldPositions, 3);
    field(rotations, oldRotations, 4);
    field(scales, oldScales, 3);
  };
  // a color change can alter bounced light without moving a shadow caster.
  const auto pass = surfaces ? RenderPass::Reflection : RenderPass::Atlas;
  const auto tint = surfaces ? column(now, schema_.model, 2) : nullptr;
  const auto glow = surfaces ? column(now, schema_.model, 3) : nullptr;
  const auto custom = surfaces ? column(now, schema_.model, 4) : nullptr;
  if (surfaces) mix(surfaceRevision_);
  for (const auto& entry : batches_.candidates) {
    if (!(entry.layers & layers) || !(entry.passes & (1u << uint32_t(pass)))) continue;
    const auto& batch = batches_.groups[entry.batch];
    mixTransform(entry.instance, batch.mesh);
    if (surfaces) {
      const auto row = entry.instance & 0xfffff;
      mix(batch.material);
      mix(word(glow, row));
      for (unsigned lane = 0; lane < 4; ++lane) {
        mix(word(tint, row, lane));
        mix(word(custom, row, lane));
      }
    }
  }
  for (const auto& batch : batches_.groups) {
    if (!batch.direct || !((surfaces ? batch.layers : batch.shadowLayers) & layers)) continue;
    if (surfaces && !materialFlags_[batch.material].opaque) continue;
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

    sceneBindings_[i] = makeBindGroup(resources_.device, resources_.sceneLayout, entries);
  }
}

void Renderer::ensureBatchCapacity(size_t count) {
  if (count <= resources_.maxBatches) return;
  uint32_t next = std::max<uint32_t>(256, resources_.maxBatches);
  while (next < count) next *= 2;
  resources_.maxBatches = next;

  resources_.batch = makeBuffer(resources_.device, uint64_t(next) * resources_.batchStride,
      wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst);
  rebuildMaterialBindings();

  if (uploads_.capacity() > 0) {
    culler_.resize(uploads_.capacity(), resources_.maxBatches, uploads_.slot(0), uploads_.slot(1));
    rebuildSceneBindings();
  }
}

void Renderer::rebuildMaterialBindings(std::span<const Material> previous) {
  const auto same = [&](const auto& a, const auto& b) {
    return a.Get() == b.Get() || (a && b && resources_.sameBinding && resources_.sameBinding(a.Get(), b.Get()));
  };
  const auto sameMap = [&](const Material::Map& a, const Material::Map& b) {
    return !a.target && !b.target && same(a.buffer, b.buffer) && same(a.view, b.view) && same(a.sampler, b.sampler);
  };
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
    // a shader finishing inserts its material into the existing asset order.
    // batch resizes, output changes and joint uploads pass no previous bindings.
    if (!previous.empty() && previous.front().id == mat.id) {
      const auto& old = previous.front();
      previous = previous.subspan(1);
      if (!mat.skin && !mat.levels && same(old.uniform, mat.uniform) && same(old.layout, mat.layout) &&
          std::ranges::equal(old.maps, mat.maps, sameMap)) {
        mat.shadowGroup = old.shadowGroup;
        mat.batchGroup = old.batchGroup;
        continue;
      }
    }
    std::array<wgpu::BindGroupEntry, 35> entries{{
      {.binding = 0, .buffer = resources_.batch, .size = 16},
      {.binding = 1, .buffer = mat.uniform},
    }};
    size_t count = 2;
    mat.shadowGroup = makeBindGroup(resources_.device, resources_.batchLayout, {entries.data(), count});
    mat.batchGroup = mat.shadowGroup;
    if (mat.layout) {
      count = bindMaps(mat.maps, entries, 2, 2);
      mat.batchGroup = makeBindGroup(resources_.device, mat.layout, {entries.data(), count});
    }
    if (mat.levels && mat.levels->maps) {
      std::array<wgpu::BindGroupEntry, 32> maps{};
      mat.levels->group = makeBindGroup(resources_.device, mat.levels->maps,
          {maps.data(), bindMaps(mat.maps, maps, 0, 2)});
    }
    if (mat.skin && skinBuffer_) {
      entries[count++] = {.binding = 34, .buffer = skinBuffer_};
      mat.skin->group = makeBindGroup(resources_.device, mat.skin->layout, {entries.data(), count});
    }
  }
  for (auto& effect : resources_.effects) {
    if (!effect.layout) continue;
    std::array<wgpu::BindGroupEntry, 32> entries{};
    effect.assets = makeBindGroup(resources_.device, effect.layout,
        {entries.data(), bindMaps(effect.maps, entries, 0, 0)});
  }
}

// an opaque effect's frame, the longest: the one every effect has, then its camera's inverse and fog
constexpr uint32_t kEffectFrameBytes = 208;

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
  if (!scratch.filters[1] && targets.bloom.size() >= 2) {
    const auto filter = post.canvas.GetBindGroupLayout(0);
    const auto composite = post.grade.GetBindGroupLayout(0);
    scratch.filters[0] = targets.bloom.front().bindings;
    scratch.composites[0] = targets.bloom.back().bindings;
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
  const uint64_t bytes = std::max<uint64_t>(4096, (effectsScratch_.size() + 3) * 256);
  if (!effectUniforms_ || effectUniforms_.GetSize() < bytes) {
    wgpu::BufferDescriptor desc;
    desc.size = std::bit_ceil(bytes);
    desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    effectUniforms_ = device.CreateBuffer(&desc);
  }
  const auto& depthView = resolvedDepthView(targets);
  if (scratch.uniforms.Get() != effectUniforms_.Get() || scratch.depth.Get() != depthView.Get()) {
    scratch.uniforms = effectUniforms_;
    scratch.depth = depthView;
    const auto input = [&](const wgpu::TextureView& source) {
      return bind(post.input, {{.binding = 0, .textureView = source}, {.binding = 1, .textureView = depthView},
          {.binding = 2, .buffer = scratch.uniforms, .size = kEffectFrameBytes}});
    };
    for (size_t i = 0; i < sources; ++i) scratch.inputs[i] = input(scratch.sources[i]);
    // a new scratch drops these targets, so this one is always the current scratch
    if (targets.restoreTarget) scratch.opaque = input(targets.restoreTarget->view);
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
  if (!extent && !skinHashes_.empty()) releaseSkinBuffers();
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
  // perf: putting the model base in firstInstance saves a padded uniform per mesh
  // and the dynamic bind per draw. generated batches still need their own entity id.
  const bool compact = resources_.directDraws || batches_.indirectFirstInstance;
  uint32_t slots = compact && batches_.modelCount() ? 1 : 0;
  if (slots) batchOffsets_[0] = 0;
  for (auto& batch : batches_.groups) {
    if (compact && !batch.direct) continue;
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
  const auto compute = beginCompute(encoder, PassKind::Ocean);
  for (size_t i = 0; i < ocean.passes.size(); ++i) {
    const auto& pass = ocean.passes[i];
    compute.SetPipeline(pass.pipeline);
    compute.SetBindGroup(0, ocean.bindings[i == 2 ? i + foam_ : i]);
    compute.DispatchWorkgroups(pass.groups[0], pass.groups[1], pass.groups[2]);
  }
  compute.End();
  endPass();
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

[[gnu::noinline]] void Renderer::pruneComputes(const Tick& now) {
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto entities = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto kernels = column(now, schema_.compute, 0);
  const auto stages = column(now, schema_.compute, 5);
  const auto cameras = column(now, schema_.compute, 6);
  bool usesCamera = false;
  std::erase_if(computeSlots_, [&](const ComputeSlot& slot) {
    const uint32_t row = slot.entity & 0xfffff;
    if (word(entities, row) != slot.entity || !present(mask, schema_.compute, row) ||
        word(kernels, row) != slot.kernel ||
        (slot.camera && word(entities, slot.camera & 0xfffff) != slot.camera))
      return true;
    // a completed one-shot remembers its camera even while the camera is offscreen
    if (!slot.frame) return false;
    if (bool(word(stages, row)) != bool(slot.camera)) return true;
    if (!slot.camera) return false;
    const auto chosen = word(cameras, row);
    if ((chosen && chosen != slot.camera) ||
        std::ranges::find(cameras_, slot.camera, &View::entity) == cameras_.end()) return true;
    usesCamera = true;
    return false;
  });
  if (!usesCamera) computeCamera_ = nullptr;
  if (counts_.empty()) return;
  const auto buffers = column(now, schema_.instances, 3);
  std::erase_if(counts_, [&](const CountState& state) {
    const uint32_t row = state.entity & 0xfffff;
    return word(entities, row) != state.entity || !present(mask, schema_.instances, row) || !word(buffers, row);
  });
}

// a column can exist before the world has bound any compute assets or loaded the particles module.
void Renderer::requestKernels(const Tick& now, uint32_t camera) {
  const auto ids = column(now, schema_.compute, 0);
  if (!ids) return;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto stages = column(now, schema_.compute, 5);
  const auto cameras = column(now, schema_.compute, 6);
  for (uint32_t row = 0; row < now.extent; ++row) {
    if (!entityVisible(mask, schema_, schema_.compute, row, false) || bool(word(stages, row)) != bool(camera)) continue;
    const uint32_t id = word(ids, row), chosen = word(cameras, row);
    if (!id || (camera && chosen && chosen != camera)) continue;
    if (std::ranges::find(resources_.computes, id, &ComputeAsset::id) == resources_.computes.end())
      requestAsset(id);
  }
}

[[gnu::noinline]] void Renderer::runComputes(const Ticks& ticks, float alpha, float time) {
  const auto& now = *ticks.current;
  const bool advanced = time != computeTime_;
  computeDt_ = computeTime_ < 0.f ? 0.f : time - computeTime_;
  computeTime_ = time;
  // a web pipeline gets a new handle on every update, and a freed handle can name another pipeline
  if (computeSlotsStale_) for (auto& slot : computeSlots_) slot.pipeline = nullptr;
  computeSlotsStale_ = false;
  wgpu::CommandEncoder encoder;
  if (advanced) {
    if (collectKernels(now, 0, computeFrame_++)) {
      encoder = resources_.device.CreateCommandEncoder();
      encodeKernels(ticks, alpha, time, encoder, nullptr);
    }
  } else requestKernels(now, 0);
  // kernels first, so a count they wrote this frame is the one drawn
  bindCounts(now, &encoder);
  if (encoder) submit(resources_.device.GetQueue(), encoder);
}

void Renderer::bindCounts(const Tick& now, wgpu::CommandEncoder* encoder) {
  const auto buffers = column(now, schema_.instances, 3);
  if (!buffers && !hasCounts_) return;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto offsets = column(now, schema_.instances, 4);
  hasCounts_ = false;
  for (auto& batch : batches_.groups) {
    batch.countState = Batch::kNoCount;
    const uint32_t row = batch.offset & 0xfffff;
    if (!buffers || !batch.direct || !present(mask, schema_.instances, row)) continue;
    const uint32_t bufferId = word(buffers, row);
    if (!bufferId) continue;
    const auto source = std::ranges::find(resources_.computes, bufferId, &ComputeAsset::id);
    hasCounts_ = true;
    batch.countState = Batch::kMissingCount;
    if (source == resources_.computes.end()) requestAsset(bufferId);
    else if (source->buffer && encoder)
      syncCounts(batch, word(ids, row), *source, word(offsets, row), *encoder);
  }
}

[[gnu::noinline]] void Renderer::syncCounts(Batch& batch, uint32_t entity, const ComputeAsset& source,
    uint32_t offset, wgpu::CommandEncoder& encoder) {
  const uint32_t indexCount = resources_.meshes[batch.mesh].bounds.indexCount;
  auto found = std::ranges::find(counts_, entity, &CountState::entity);
  if (found == counts_.end()) {
    const wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Indirect | wgpu::BufferUsage::CopyDst,
        .size = sizeof(IndirectDraw)};
    found = counts_.insert(found, {entity, resources_.device.CreateBuffer(&desc), indexCount});
    const IndirectDraw draw{indexCount, 0};
    resources_.device.GetQueue().WriteBuffer(found->args, 0, &draw, sizeof(draw));
  } else if (found->indexCount != indexCount) {
    found->indexCount = indexCount;
    resources_.device.GetQueue().WriteBuffer(found->args, 0, &indexCount, sizeof(indexCount));
  }
  batch.countState = uint32_t(found - counts_.begin());
  if (!encoder) encoder = resources_.device.CreateCommandEncoder();
  encoder.CopyBufferToBuffer(source.buffer, uint64_t(offset) * 4, found->args, 4, 4);
}

[[gnu::noinline]] void Renderer::syncLevels(const Tick& now) {
  const auto ids = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto device = resources_.device;
  std::vector<LevelState> kept;
  for (size_t first = 0; first < batches_.groups.size(); ++first) {
    const auto& batch = batches_.groups[first];
    if (batch.level != 0) continue;
    const uint32_t entity = word(ids, batch.offset & 0xfffff);
    const auto& sort = *resources_.materials[batch.material].levels;
    const auto old = std::ranges::find(levels_, entity, &LevelState::entity);
    if (old != levels_.end() && old->count == batch.count) kept.push_back(std::move(*old));
    else {
      auto& state = kept.emplace_back(LevelState{entity, batch.count});
      const auto buffer = [&](uint64_t size, wgpu::BufferUsage usage) {
        const wgpu::BufferDescriptor desc{.usage = usage, .size = size};
        return device.CreateBuffer(&desc);
      };
      state.slots = buffer(uint64_t(kMaxLevels) * batch.count * sizeof(uint32_t),
          wgpu::BufferUsage::Storage | wgpu::BufferUsage::Vertex);
      state.args = buffer(kMaxLevels * sizeof(IndirectDraw),
          wgpu::BufferUsage::Storage | wgpu::BufferUsage::Indirect | wgpu::BufferUsage::CopyDst);
      state.frame = buffer(64, wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst);
    }
    auto& state = kept.back();
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = state.frame}, {.binding = 1, .buffer = state.slots}, {.binding = 2, .buffer = state.args}};
    const wgpu::BindGroupDescriptor desc{.layout = sort.input, .entryCount = std::size(entries), .entries = entries};
    state.group = device.CreateBindGroup(&desc);
    for (size_t i = first; i < batches_.groups.size() && batches_.groups[i].level == i - first; ++i)
      batches_.groups[i].levelState = uint32_t(kept.size() - 1);
  }
  levels_ = std::move(kept);
}

// every camera sorts the same lists again, and its own draws are submitted before the next one does
[[gnu::noinline]] void Renderer::encodeLevels(const wgpu::CommandEncoder& encoder) {
  const auto queue = resources_.device.GetQueue();
  const auto pass = beginCompute(encoder, PassKind::Levels);
  for (size_t first = 0; first < batches_.groups.size(); ++first) {
    const auto& batch = batches_.groups[first];
    if (batch.level != 0) continue;
    const auto& state = levels_[batch.levelState];
    const auto& sort = *resources_.materials[batch.material].levels;
    struct {
      std::array<float, 4> measure;
      uint32_t count, levels = 0;
      float radius;
      uint32_t unused = 0;
      std::array<uint32_t, kMaxLevels> below{};
    } frame{.measure = culler_.measured(), .count = batch.count,
        .radius = std::abs(resources_.meshes[batch.mesh].bounds.radius)};
    static_assert(sizeof(frame) == 64);
    std::array<IndirectDraw, kMaxLevels> draws{};
    for (size_t i = first; i < batches_.groups.size() && batches_.groups[i].level == i - first; ++i) {
      const auto& level = batches_.groups[i];
      draws[frame.levels].indices = resources_.meshes[level.mesh].bounds.indexCount;
      if (frame.levels) frame.below[frame.levels - 1] = level.below;
      ++frame.levels;
    }
    queue.WriteBuffer(state.frame, 0, &frame, sizeof(frame));
    queue.WriteBuffer(state.args, 0, draws.data(), sizeof(draws));
    pass.SetPipeline(sort.pipeline);
    pass.SetBindGroup(0, state.group);
    if (sort.group) pass.SetBindGroup(1, sort.group);
    const uint32_t groups = (batch.count + 63) / 64;
    pass.DispatchWorkgroups(std::min(groups, 65535u), (groups + 65534) / 65535);
  }
  pass.End();
  endPass();
}

// lists the kernels that run this frame before any camera, or inside `camera`, and what they read
[[gnu::noinline]] uint32_t Renderer::collectKernels(const Tick& now, uint32_t camera, uint64_t frame) {
  computesScratch_.clear();
  const auto field = [&](uint32_t index) { return column(now, schema_.compute, index); };
  const auto ids = field(0), orders = field(2), everies = field(3), stages = field(5), cameras = field(6);
  if (!ids) return 0;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto entities = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  uint32_t reads = 0;
  for (uint32_t row = 0; row < now.extent; ++row) {
    if (!entityVisible(mask, schema_, schema_.compute, row, false) || bool(word(stages, row)) != bool(camera)) continue;
    const uint32_t id = word(ids, row), every = word(everies, row), entity = word(entities, row);
    const uint32_t chosen = word(cameras, row);
    if (!id || (camera && chosen && chosen != camera)) continue;
    const auto asset = std::ranges::find(resources_.computes, id, &ComputeAsset::id);
    if (asset == resources_.computes.end()) {
      requestAsset(id);
      continue;
    }
    if (!asset->pipeline || (asset->camera && !camera)) continue;
    const auto found = std::ranges::find_if(computeSlots_, [&](const ComputeSlot& slot) {
      return slot.entity == entity && slot.camera == camera;
    });
    const auto slot = uint32_t(found - computeSlots_.begin());
    if (every ? frame % every != 0 : found != computeSlots_.end()) continue;
    if (found == computeSlots_.end()) computeSlots_.push_back({entity, camera, id});
    const auto order = std::bit_cast<int32_t>(word(orders, row));
    auto at = computesScratch_.end();
    while (at != computesScratch_.begin() && (at - 1)->order > order) --at;
    computesScratch_.insert(at, {&*asset, order, row, slot, !every});
    reads |= AnyKernel | (asset->depth ? KernelDepth : 0) | (asset->color ? KernelColor : 0) |
        (asset->lights ? KernelLights : 0);
  }
  return reads;
}

// inlined into both on-demand modules that need it, which keeps it out of the one every scene loads
[[gnu::always_inline]] static inline core::Mat4 invert(const Matrix& source) {
  double rows[4][8]{};
  for (int row = 0; row < 4; ++row) {
    for (int at = 0; at < 4; ++at) rows[row][at] = source[at * 4 + row];
    rows[row][row + 4] = 1;
  }
  for (int at = 0; at < 4; ++at) {
    int pivot = at;
    for (int row = at + 1; row < 4; ++row)
      if (std::abs(rows[row][at]) > std::abs(rows[pivot][at])) pivot = row;
    std::swap(rows[at], rows[pivot]);
    const double scale = rows[at][at] ? 1 / rows[at][at] : 0;
    for (double& value : rows[at]) value *= scale;
    for (int row = 0; row < 4; ++row) {
      const double factor = rows[row][at];
      if (row != at) for (int i = 0; i < 8; ++i) rows[row][i] -= factor * rows[at][i];
    }
  }
  core::Mat4 out;
  for (int i = 0; i < 16; ++i) out.m[i] = float(rows[i % 4][4 + i / 4]);
  return out;
}

// inlined into both on-demand modules that need it, as above
[[gnu::always_inline]] inline const wgpu::BindGroup& Renderer::bindLights(
    const ShadowMap& shadow, const auto& pipeline) {
  if (lightGroup_ && lightShadow_.Get() == shadow.view.Get() && lightAtlas_.Get() == atlas_.Get() &&
      lightBuffer_.Get() == resources_.localLights.Get() && lightTiles_.Get() == atlasTiles_.Get())
    return lightGroup_;
  const wgpu::BindGroupEntry entries[] = {
      {.binding = 0, .buffer = resources_.frame, .size = kFrameFloatCount * sizeof(float)},
      {.binding = 1, .buffer = resources_.localLights}, {.binding = 2, .textureView = shadow.view},
      {.binding = 3, .sampler = resources_.shadowSampler}, {.binding = 4, .textureView = atlas_},
      {.binding = 5, .buffer = atlasTiles_},
  };
  // perf: a layout lookup creates a GPU handle on every lit pass. skip it on a cache hit.
  const wgpu::BindGroupDescriptor desc{.layout = pipeline.GetBindGroupLayout(2),
      .entryCount = std::size(entries), .entries = entries};
  lightGroup_ = resources_.device.CreateBindGroup(&desc);
  lightShadow_ = shadow.view;
  lightAtlas_ = atlas_;
  lightBuffer_ = resources_.localLights;
  lightTiles_ = atlasTiles_;
  return lightGroup_;
}

[[gnu::noinline]] void Renderer::encodeKernels(const Ticks& ticks, float alpha, float time,
    const wgpu::CommandEncoder& encoder, const CameraStage* stage) {
  const auto& now = *ticks.current;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto counts = column(now, schema_.compute, 1);
  const auto params = column(now, schema_.compute, 4);
  const auto queue = resources_.device.GetQueue();
  if (stage) {
    const auto& [frame, matrix, targets, color, viewport, look, shadow, clock, exposure] = *stage;
    const struct {
      Matrix projection;
      core::Mat4 inverse;
      float eye[4], size[2], pad[2], origin[4], fogColor[4], fog[4];
    } data{frame.projection, invert(frame.projection), {frame.eye[0], frame.eye[1], frame.eye[2], 0.f},
        {float(viewport[2]), float(viewport[3])}, {}, {float(viewport[0]), float(viewport[1]), 0.f, 0.f},
        {look.fogColor.x * exposure, look.fogColor.y * exposure, look.fogColor.z * exposure, look.fogNear},
        {look.fogFar, look.fogDensity, look.fogHeight, look.fogFalloff}};
    if (!computeCamera_) {
      const wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
          .size = sizeof(data)};
      computeCamera_ = resources_.device.CreateBuffer(&desc);
    }
    // every camera submits its own commands, so each reads the values written just before them
    queue.WriteBuffer(computeCamera_, 0, &data, sizeof(data));
  }
  // one pass per use, so a later kernel reads what an earlier one wrote to the same buffer
  for (const auto& use : computesScratch_) {
    auto& slot = computeSlots_[use.slot];
    const auto& asset = *use.asset;
    if (!slot.frame) {
      const wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 96};
      slot.frame = resources_.device.CreateBuffer(&desc);
    }
    const auto depth = asset.depth ? resolvedDepthView(stage->targets) : wgpu::TextureView{};
    const auto color = asset.color ? stage->color : wgpu::TextureView{};
    if (slot.pipeline != asset.pipeline.Get() || slot.depth.Get() != depth.Get() || slot.color.Get() != color.Get()) {
      wgpu::BindGroupEntry entries[4]{{.binding = 0, .buffer = slot.frame}};
      size_t count = 1;
      if (asset.camera) entries[count++] = {.binding = 1, .buffer = computeCamera_};
      if (depth) entries[count++] = {.binding = 2, .textureView = depth};
      if (color) entries[count++] = {.binding = 3, .textureView = color};
      const wgpu::BindGroupDescriptor desc{
          .layout = asset.pipeline.GetBindGroupLayout(0), .entryCount = count, .entries = entries};
      slot.group = resources_.device.CreateBindGroup(&desc);
      slot.pipeline = asset.pipeline.Get();
      slot.depth = depth;
      slot.color = color;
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
    } data{{count[0], count[1], count[2], slot.entity}, {time, computeDt_, 0.f, 0.f},
        {scalar(params, use.row, 0), scalar(params, use.row, 1), scalar(params, use.row, 2), scalar(params, use.row, 3)},
        {pose.position.x, pose.position.y, pose.position.z, 0.f}, pose.rotation,
        {pose.scale.x, pose.scale.y, pose.scale.z, 0.f}};
    queue.WriteBuffer(slot.frame, 0, &data, sizeof(data));
    const auto pass = beginCompute(encoder, PassKind::Compute);
    pass.SetPipeline(asset.pipeline);
    pass.SetBindGroup(0, slot.group);
    if (asset.bindings) pass.SetBindGroup(1, asset.bindings);
    if (asset.lights) pass.SetBindGroup(2, bindLights(stage->shadow, asset.pipeline));
    const auto& group = asset.workgroup;
    pass.DispatchWorkgroups((count[0] + group[0] - 1) / group[0], (count[1] + group[1] - 1) / group[1],
        (count[2] + group[2] - 1) / group[2]);
    pass.End();
    endPass();
    if (use.once) slot = {slot.entity, slot.camera, slot.kernel};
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
      pass = beginCompute(encoder, PassKind::Particles);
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
  endPass();
  submit(queue, encoder);
}

void Renderer::drawBatch(BatchPass& state, uint32_t index, const wgpu::RenderPipeline& pipeline,
    bool materialShadow, const wgpu::BindGroup* group3) const {
  const auto& pass = state.encoder;
  const auto view = state.view;
  const auto& batch = batches_.groups[index];
  const bool direct = batch.direct || resources_.directDraws;
  const bool compact = (resources_.directDraws || batches_.indirectFirstInstance) && !batch.direct;
  const uint32_t count = direct && compact ? culler_.count(view, index) : batch.count;
  if (!count || batch.countState == Batch::kMissingCount) return;
  const auto& mesh = resources_.meshes[batch.mesh];
  const auto& mat = state.material ? *state.material : resources_.materials[batch.material];
  if (mat.particles) {
    if (batch.particleState == UINT32_MAX) return;
    pass.SetVertexBuffer(3, particles_[batch.particleState].slots);
  }
  if (state.pipeline != pipeline.Get()) {
    pass.SetPipeline(pipeline);
    state.pipeline = pipeline.Get();
  }
  // perf: the pass keeps its bindings across pipeline changes. reuse the
  // scene texture group when successive materials read the same view.
  if (group3 && *group3 && state.group3 != group3->Get()) {
    pass.SetBindGroup(3, *group3);
    state.group3 = group3->Get();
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
    if (skinned) pass.SetVertexBuffer(2, mesh.skin);
    pass.SetIndexBuffer(mesh.indices, mesh.indexFormat);
    state.mesh = &mesh;
  }
  // perf: omit slot 1 only for the shared position-only shadow pipelines.
  // published renderers and material variants can still require that slot.
  if ((material || !resources_.positionOnlyShadows) && state.attrs != mesh.attrs.Get()) {
    pass.SetVertexBuffer(1, mesh.attrs);
    state.attrs = mesh.attrs.Get();
  }
  if (batch.level != UINT32_MAX) {
    const auto& sorted = levels_[batch.levelState];
    const uint64_t size = uint64_t(sorted.count) * sizeof(uint32_t);
    pass.SetVertexBuffer(skinned ? 3 : 2, sorted.slots, batch.level * size, size);
    pass.DrawIndexedIndirect(sorted.args, batch.level * sizeof(IndirectDraw));
  } else if (batch.countState != Batch::kNoCount) pass.DrawIndexedIndirect(counts_[batch.countState].args, 0);
  else if (direct) pass.DrawIndexed(mesh.bounds.indexCount, count, 0, 0, compact ? batch.offset : 0);
  else pass.DrawIndexedIndirect(culler_.draws(view), index * sizeof(IndirectDraw));
  ++state.draws;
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
    if (!entityVisible(mask, schema_, schema_.reflectionProbe, row)) continue;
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
  const uint32_t layerCount = 6 * count;
  const uint32_t layersHeld = probeAtlas_ && probeAtlas_.GetWidth() == size
      ? probeAtlas_.GetDepthOrArrayLayers() : 0;
  if (layersHeld < layerCount) {
    wgpu::TextureDescriptor desc;
    desc.size = {size, size, layerCount};
    desc.format = resources_.hdrFormat;
    desc.mipLevelCount = std::bit_width(size);
    desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
        wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
    auto atlas = device.CreateTexture(&desc);
    // adding a neighbour must not recapture probes set to update once.
    if (layersHeld) {
      const auto encoder = device.CreateCommandEncoder();
      for (uint32_t mip = 0; mip < desc.mipLevelCount; ++mip) {
        const wgpu::TexelCopyTextureInfo from{.texture = probeAtlas_, .mipLevel = mip};
        const wgpu::TexelCopyTextureInfo to{.texture = atlas, .mipLevel = mip};
        const wgpu::Extent3D extent{size >> mip, size >> mip, layersHeld};
        encoder.CopyTextureToTexture(&from, &to, &extent);
      }
      submit(device.GetQueue(), encoder);
    } else {
      probes_ = {};
    }
    if (probeAtlas_) probeAtlas_.Destroy();
    probeAtlas_ = std::move(atlas);
    const wgpu::TextureViewDescriptor view{.dimension = wgpu::TextureViewDimension::e2DArray};
    probeView_ = probeAtlas_.CreateView(&view);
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
      submit(device.GetQueue(), drawCamera(ticks, settings, targets, output, probe.size, probe.size, view,
          alpha, time, true, true, 0, pose, 0, {}, stats));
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
        const auto pass = beginColor(encoder, output, {}, {}, {}, {0, 0, 0, 1}, PassKind::EnvMip,
            beginPass(PassKind::EnvMip, &stats.draws));
        pass.SetPipeline(environment.mip);
        pass.SetBindGroup(0, device.CreateBindGroup(&bindings));
        pass.Draw(3);
        pass.End();
        source = std::move(output);
        ++stats.draws;
        endPass();
      }
    }
    submit(device.GetQueue(), encoder);
  }
  for (uint32_t i = count; i < probes_.size(); ++i) probes_[i] = {};
}

[[gnu::noinline]] void Renderer::updateLightProbes(
    const Ticks& ticks, const SceneSettings& settings, float alpha, float time, FrameStats& stats) {
  const auto& tick = *ticks.current;
  const auto& pipelines = resources_.environment.probes;
  const auto device = resources_.device;
  const auto queue = device.GetQueue();
  const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  const auto field = [&](uint32_t index) { return column(tick, schema_.lightProbes, index); };
  const auto entityLayers = column(tick, schema_.layers, 0);
  std::array<ProbeVolumes::Volume, 4> found{};
  uint32_t count = 0, total = 0;
  for (uint32_t row = 0; row < tick.extent && count < found.size(); ++row) {
    if (!present(mask, schema_.lightProbes, row) || !present(mask, schema_.transform, row) ||
        present(mask, schema_.hidden, row) || present(mask, schema_.inheritedHidden, row)) continue;
    auto volume = ProbeVolumes::Volume{.entity = word(ids, row), .first = total};
    const auto [cx, cy, cz] = readVec3(field(0), row);
    const auto whole = [](float n) { return std::clamp(std::round(n), 1.f, float(kMaxProbes)); };
    volume.counts = {whole(cx), whole(cy), whole(cz)};
    const float probes = volume.counts.x * volume.counts.y * volume.counts.z;
    volume.intensity = scalar(field(3), row);
    volume.layers = word(field(5), row);
    if (!(volume.intensity > 0.f) || !volume.layers || float(total) + probes > float(kMaxProbes)) continue;
    volume.count = uint32_t(probes);
    volume.center = readInterpolatedPose(ticks, schema_, row, alpha).position;
    const auto [x, y, z] = readVec3(field(1), row);
    volume.extent = {std::max(.001f, x), std::max(.001f, y), std::max(.001f, z)};
    volume.blend = std::max(0.f, scalar(field(2), row));
    volume.lit = present(mask, schema_.layers, row) ? word(entityLayers, row) : 1u;
    volume.update = word(field(4), row);
    total += volume.count;
    found[count++] = volume;
  }
  if (!count) {
    volumes_ = nullptr;
    return;
  }
  if (!pipelines.relight) {
    requestAsset(9);
    return;
  }
  // trace through every layer of the scene, including surfaces hidden from a camera.
  // the volume owns a compact grid. all volumes share the projection scratch space.
  uint32_t cells = 0, largest = 0;
  for (auto& volume : found) {
    if (!volume.count) continue;
    const auto [x, y, z] = volume.extent;
    volume.scale = (.5f * kGridSpan) / std::max({x, y, z});
    const auto width = [&](float radius) {
      return std::min(float(kGridSpan), std::ceil(2 * radius * volume.scale)) + kGridPad;
    };
    volume.size = {width(x), width(y), width(z)};
    volume.start = cells;
    // append a 4x4x4 64-bit occupancy bitmask tail for hierarchical probe ray traversal
    const auto bricks = [](float n) { return (uint32_t(n) + 3u) >> 2u; };
    volume.cells = uint32_t(volume.size.x * volume.size.y * volume.size.z) +
        bricks(volume.size.x) * bricks(volume.size.y) * bricks(volume.size.z) * 2u;
    cells += volume.cells;
    largest = std::max(largest, volume.cells);
  }
  constexpr uint32_t pixels = 2 * (kGridSpan + kGridPad);
  if (!volumes_ || volumes_->total != total || volumes_->field.GetSize() < 4u * cells ||
      volumes_->scratch.GetSize() < 4u * largest) {
    volumes_ = {new ProbeVolumes, [](ProbeVolumes* old) { delete old; }};
    auto& p = *volumes_;
    p.total = total;
    const uint32_t rows = (total + kProbeColumns - 1) / kProbeColumns;
    const auto view = [&](uint32_t width, uint32_t height, wgpu::TextureFormat format, wgpu::TextureUsage usage) {
      const wgpu::TextureDescriptor desc{.usage = usage, .size = {width, height, 1}, .format = format};
      return device.CreateTexture(&desc).CreateView();
    };
    using Usage = wgpu::TextureUsage;
    using Format = wgpu::TextureFormat;
    const auto sampled = Usage::TextureBinding | Usage::StorageBinding;
    p.irradianceView = view(kProbeColumns * 8, rows * 8, Format::RGBA16Float, sampled);
    p.distanceView = view(kProbeColumns * 32, rows * 16, Format::RGBA16Float, sampled);
    p.color = view(pixels, pixels, Format::R8Uint, Usage::RenderAttachment);
    const auto buffer = [&](uint64_t size, wgpu::BufferUsage usage) {
      const wgpu::BufferDescriptor desc{.usage = usage, .size = size};
      return device.CreateBuffer(&desc);
    };
    using Access = wgpu::BufferUsage;
    p.field = buffer(cells * 4u, Access::Storage | Access::CopyDst);
    p.scratch = buffer(largest * 4u, Access::Storage | Access::CopyDst | Access::CopySrc);
    p.grid = buffer(2 * sizeof(core::Vec4), Access::Uniform | Access::CopyDst);
    // nine spherical harmonics and 16 x 16 packed radiance and hit distances per probe
    p.light = buffer(total * (9 * sizeof(core::Vec4) + 256 * sizeof(uint64_t)), Access::Storage);
    p.update = buffer(sizeof(ProbeFrame), Access::Uniform | Access::CopyDst);
    const auto group = [&](const wgpu::BindGroupLayout& layout, std::initializer_list<wgpu::BindGroupEntry> entries) {
      const wgpu::BindGroupDescriptor desc{.layout = layout, .entryCount = entries.size(), .entries = entries.begin()};
      return device.CreateBindGroup(&desc);
    };
    p.capture = group(pipelines.capture, {{.binding = 0, .buffer = p.grid}, {.binding = 1, .buffer = p.scratch}});
    const auto input = [&](bool resolve) {
      const auto& empty = resources_.environment.emptyVolume;
      return group(pipelines.input, {
          {.binding = 0, .buffer = p.update}, {.binding = 1, .buffer = p.field},
          {.binding = 2, .textureView = resolve ? empty : p.irradianceView},
          {.binding = 3, .textureView = resolve ? empty : p.distanceView},
          {.binding = 4, .sampler = resources_.environment.sampler}, {.binding = 5, .buffer = p.light},
      });
    };
    p.input = input(false);
    p.lightInput = input(true);
    p.output = group(pipelines.output, {{.binding = 0, .textureView = p.irradianceView},
        {.binding = 1, .textureView = p.distanceView}});
  }
  auto& p = *volumes_;
  const auto same = [](const core::Vec3& a, const core::Vec3& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
  };
  for (uint32_t i = 0; i < found.size(); ++i) {
    auto& volume = found[i];
    const auto& old = p.list[i];
    if (volume.count && old.entity == volume.entity && old.first == volume.first && old.start == volume.start &&
        old.layers == volume.layers && same(old.counts, volume.counts) && same(old.center, volume.center) &&
        same(old.extent, volume.extent)) {
      volume.captured = old.captured;
      volume.ready = old.ready;
      volume.rest = old.rest ? old.rest - 1 : 0;
    } else if (i == p.active) {
      p.axis = 0;
    }
  }
  p.list = found;
  if (!p.axis) {
    for (uint32_t i = 0; i < count; ++i) {
      p.active %= count;
      auto& volume = p.list[p.active];
      if (!volume.rest) {
        volume.key = volume.update == 1
            ? casterKey(ticks, volume.layers, alpha, fromCore(volume.center), true) : volume.update + 1;
        if (!volume.ready || volume.captured != volume.key || !volume.update) break;
      }
      if (i + 1 == count) return;
      ++p.active;
    }
  }
  auto& volume = p.list[p.active];
  // an idle view keeps drawing until the light has spread. a volume that always updates never settles.
  if (volume.update) settling_ = 32;
  // one orthographic projection per update. never expose a partially rebuilt grid.
  if (!p.axis) p.capturing = volume.key;
  const auto center = fromCore(volume.center);
  const std::array<core::Vec4, 2> grid{{
      {center[0], center[1], center[2], volume.scale},
      {volume.size.x, volume.size.y, volume.size.z, float(p.axis)},
  }};
  queue.WriteBuffer(p.grid, 0, grid.data(), sizeof(grid));
  constexpr float half = .70710678118f;
  constexpr std::array<std::array<float, 4>, 3> orientations{{
      {0, half, 0, half}, {-half, 0, 0, half}, {0, 0, 0, 1},
  }};
  const std::array<float, 3> dims{volume.size.x, volume.size.y, volume.size.z};
  const uint32_t vw = std::clamp(uint32_t(2.f * dims[p.axis == 0 ? 2 : 0]), 1u, pixels);
  const uint32_t vh = std::clamp(uint32_t(2.f * dims[p.axis == 1 ? 2 : 1]), 1u, pixels);
  const float orthoH = float(vh) / (2.f * volume.scale);
  const float depthSpan = dims[p.axis] / volume.scale;
  Vec3 eye = center;
  eye[p.axis] -= .5f * depthSpan;
  const Camera pose{eye, orientations[p.axis], 0.f, 0.f, depthSpan, {}};
  auto view = View{volume.entity, volume.entity & 0xfffff, 1};
  view.layers = volume.layers;
  view.clear = 1;
  view.survey = true;
  RenderTargets targets;
  targets.color = p.color;
  targets.linear = targets.data = true;
  targets.depthRetained = false;
  submit(resources_.device.GetQueue(), drawCamera(ticks, settings, targets, p.color, vw, vh, view,
      alpha, time, true, true, 1, pose, orthoH, {}, stats));
  if (++p.axis < 3) return;
  p.initialize |= !volume.ready;
  volume.ready = true;
  volume.captured = p.capturing;
  // surfaces in motion are drawn into the grid a few times a second. light on them follows every frame.
  if (volume.update == 1) volume.rest = kGridRest;
  p.axis = 0;
  p.active = (p.active + 1) % count;
}

[[gnu::noinline]] void Renderer::relightProbes(
    const wgpu::CommandEncoder& encoder, const ShadowMap& shadow, float inverseExposure) {
  auto& p = *volumes_;
  const auto& pipelines = resources_.environment.probes;
  if (p.relit == frameIndex_ || !pipelines.relight) return;
  p.relit = frameIndex_;
  if (p.skyView.Get() != boundSky_.Get()) {
    const wgpu::BindGroupEntry entries[] = {
      {.binding = 0, .buffer = environmentFrame_}, {.binding = 1, .textureView = boundSky_},
    };
    const wgpu::BindGroupDescriptor desc{.layout = pipelines.relight.GetBindGroupLayout(1),
        .entryCount = std::size(entries), .entries = entries};
    p.sky = resources_.device.CreateBindGroup(&desc);
    p.skyView = boundSky_;
  }
  const uint32_t first = p.initialize ? 0u : p.cursor;
  const uint32_t count = p.initialize ? p.total : std::min(std::max(16u, (p.total + 3) / 4), p.total - first);
  p.initialize = false;
  p.cursor = (first + count) % p.total;
  ProbeFrame values{};
  p.frame(values, UINT32_MAX, false);
  values[12].x = float(first);
  values[12].z = inverseExposure;
  resources_.device.GetQueue().WriteBuffer(p.update, 0, values.data(), sizeof(values));
  const auto pass = beginCompute(encoder, PassKind::Probes);
  pass.SetPipeline(pipelines.relight);
  pass.SetBindGroup(0, p.input);
  pass.SetBindGroup(1, p.sky);
  pass.SetBindGroup(2, bindLights(shadow, pipelines.relight));
  pass.DispatchWorkgroups(count);
  pass.SetPipeline(pipelines.light);
  pass.SetBindGroup(0, p.lightInput);
  pass.SetBindGroup(1, p.output);
  pass.DispatchWorkgroups(count);
  pass.End();
  endPass();
}

std::optional<FrameStats> Renderer::draw(const Ticks& ticks, const SceneSettings& settings,
    const RenderTargets& targets, const wgpu::Texture& target,
    std::chrono::steady_clock::time_point time, Interaction& interaction) {
  if (!ticks.current || !target) return {};
  pollProfile();
  display_ = {target.GetWidth(), target.GetHeight()};
  const auto& now = *ticks.current;
  const auto queue = resources_.device.GetQueue();

  if (!lightCapacity_) {
    ensureShadowMap(sunMaps_.emplace_back(), 1, 1);
    ensureLighting(0, 0);
  }

  if (uploads_.resize(resources_.device, now.capacity)) {
    culler_.resize(now.capacity, resources_.maxBatches, uploads_.slot(0), uploads_.slot(1));
    rebuildSceneBindings();
  }
  if (now.number != lastTick_) {
    if (batches_.update(ticks, lastTick_, schema_, meshBounds_, materialFlags_)) {
      if (batches_.uncovered && occluders_) occluders_->entity = 0;
      if (hasParticles_ || !particles_.empty()) syncParticles(now);
      if (batches_.levels || !levels_.empty()) syncLevels(now);
      ensureBatchCapacity(batches_.groups.size());
      if (batches_.candidates.size() > culler_.slots()) {
        culler_.resize(now.capacity, resources_.maxBatches, uploads_.slot(0), uploads_.slot(1),
            uint32_t(std::bit_ceil(batches_.candidates.size())));
        rebuildSceneBindings();
      }
      // perf: clipping a short list on the cpu avoids empty metal draws and
      // halved the draw calls sent through the iOS preview. keep depth culling on the gpu.
      if (resources_.adaptiveDirect)
        resources_.directDraws = batches_.candidates.size() <= 4096 && batches_.hideable < kOcclusionTriangles;
      culler_.upload(batches_.candidates);
      updateBatchOffsets();
    } else if (batches_.freshPatch.first < batches_.freshPatch.end) {
      culler_.patchCandidates(batches_.candidates, batches_.freshPatch.first, batches_.freshPatch.end);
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
      view.material = word(field(10), row);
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
  if (!computeSlots_.empty() || !counts_.empty()) pruneComputes(now);
  std::erase_if(cameras_, [frame](const View& view) { return frame % view.every != 0; });
  if (cameras_.empty()) return {};
  if (resources_.directDraws) culler_.prepareDirect(ticks, schema_, batches_.candidates, alpha);
  if (hasParticles_) simulateParticles(ticks, alpha, gameTime);
  if (!resources_.computes.empty()) runComputes(ticks, alpha, gameTime);
  else {
    requestKernels(now, 0);
    bindCounts(now, nullptr);
  }

  volumesScratch_.clear();
  if (mask && column(now, schema_.volume, 0)) {
    for (uint32_t row = 0; row < now.extent; ++row) {
      if (entityVisible(mask, schema_, schema_.volume, row, false)) {
        auto volume = readLookComponents(now, schema_, mask, row);
        if (volume.shape) volume.pose = readInterpolatedPose(ticks, schema_, row, alpha);
        volumesScratch_.push_back(volume);
      }
    }
  }

  FrameStats stats{};
  cameraFrames_.clear();
  if (resources_.environment.layout) {
    captureProbes(ticks, settings, alpha, gameTime, stats);
    if (volumes_ || column(now, schema_.lightProbes, 0)) updateLightProbes(ticks, settings, alpha, gameTime, stats);
  } else if (!environmentRequested_ &&
      (column(now, schema_.skybox, 0) || column(now, schema_.atmosphere, 0) || column(now, schema_.reflectionProbe, 0) ||
          column(now, schema_.lightProbes, 0))) {
    requestAsset(2);
    environmentRequested_ = true;
  }
  const auto output = target.CreateView();
  wgpu::CommandEncoder pending;
  for (size_t i = 0; i < cameras_.size(); ++i) {
    const auto& camera = cameras_[i];
    const auto* offscreen = camera.target ? findOutput(camera.target) : nullptr;
    if (camera.target && !offscreen) {
      requestAsset(camera.target);
      continue;
    }
    if (camera.material && std::ranges::find(resources_.cameraMaterials, camera.material, &CameraMaterial::camera) ==
        resources_.cameraMaterials.end()) {
      requestAsset(camera.material);
      requestAsset(8);
      continue;
    }
    if (offscreen && offscreen->targets.data && !camera.material) continue;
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
    // submit before the next camera rewrites the shared frame uniforms.
    if (pending) submit(queue, pending);
    pending = drawCamera(ticks, settings, offscreen ? offscreen->targets : targets,
        offscreen ? offscreen->output : output, offscreen ? offscreen->width : targets.hdr.GetWidth(),
        offscreen ? offscreen->height : targets.hdr.GetHeight(), camera,
        alpha, gameTime, first == here, last, first->clear, projection, orthoHeight, clip, stats);
  }
  if (pending) {
    // every camera reads the same previous pose. save this frame's pose with the last camera.
    if (motion_ && motion_->seen == frameIndex_) {
      const auto& poses = culler_.transforms();
      const auto bytes = poses.GetSize();
      pending.CopyBufferToBuffer(poses, 0, motion_->previous, 0, bytes);
      pending.CopyBufferToBuffer(motion_->ids, 0, motion_->previous, bytes, motion_->ids.GetSize());
    }
    finishProfile(pending);
    submit(queue, pending);
    submitProfile();
  }
  if (settling_) --settling_;
  stats.views = cameraFrames_;
  return stats;
}

[[gnu::noinline]] uint32_t Renderer::collectEffects(const Tick& now, const View& camera,
    const Vec3& eye, bool linear) {
  uint32_t uses = 0;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto effectIds = column(now, schema_.effect, 0);
  if (effectIds) {
    const auto cameras = column(now, schema_.effect, 1);
    const auto orders = column(now, schema_.effect, 2);
    const auto weights = column(now, schema_.effect, 3);
    const auto params = column(now, schema_.effect, 4);
    for (uint32_t row = 0; row < now.extent; ++row) {
      if (!entityVisible(mask, schema_, schema_.effect, row, false)) continue;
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
      uses |= (asset->depth ? EffectDepth : 0) | (asset->display ? EffectDisplay : 0) |
          (asset->opaque ? EffectOpaque : 0) | (asset->lights ? EffectLights : 0);
    }
  }
  return uses;
}

[[gnu::noinline]] void Renderer::drawFullscreen(const wgpu::CommandEncoder& encoder,
    const FullscreenPass& effect, const wgpu::TextureView& output, FrameStats& stats, PassKind kind,
    const wgpu::BindGroup& extra, const std::array<uint32_t, 4>* scissor) {
  if (!effect.pipeline) return;
  const auto pass = beginColor(encoder, effect.target ? effect.target : output, {}, {},
      {.loadColor = effect.load || scissor != nullptr}, {0, 0, 0, 1}, kind, beginPass(kind, &stats.draws));
  pass.SetPipeline(effect.pipeline);
  pass.SetBindGroup(0, effect.bindings);
  if (extra) pass.SetBindGroup(1, extra);
  if (scissor) pass.SetScissorRect((*scissor)[0], (*scissor)[1], (*scissor)[2], (*scissor)[3]);
  pass.Draw(3);
  ++stats.draws;
  pass.End();
  endPass();
}

[[gnu::noinline]] void Renderer::drawDepthOverlays(const wgpu::CommandEncoder& encoder,
    const RenderTargets& targets, const wgpu::TextureView& resolve, const wgpu::Texture& source,
    const std::array<uint32_t, 4>& viewport, bool keep, bool ao, bool fog, bool resolved,
    const CameraFrame& camera, const core::Mat4& projection, const core::ResolvedLook& look,
    float time, float exposure, core::Vec4 sun, const wgpu::BindGroup& shadows, FrameStats& stats) {
  const auto [x, y, width, height] = viewport;
  const auto& depthView = resolvedDepthView(targets);
  const core::Vec4 xy{projection.m[0], projection.m[5], projection.m[8], projection.m[9]};
  const core::Vec4 z{projection.m[2], projection.m[6], projection.m[10], projection.m[14]};
  const auto prepareOverlay = [&](const DepthOverlay& overlay, const auto& uniforms,
      wgpu::BindGroup& group, uint32_t slot) {
    if (!group) {
      const wgpu::BindGroupEntry entries[] = {
          {.binding = 0, .textureView = depthView}, {.binding = 1, .buffer = overlay.uniform},
      };
      const wgpu::BindGroupDescriptor desc{
          .layout = overlay.pipeline.GetBindGroupLayout(slot), .entryCount = std::size(entries), .entries = entries,
      };
      group = resources_.device.CreateBindGroup(&desc);
    }
    // the pipeline owns the length of its uniform block. sun direction follows fog.
    resources_.device.GetQueue().WriteBuffer(overlay.uniform, 0, uniforms,
        std::min<uint64_t>(sizeof(uniforms), overlay.uniform.GetSize()));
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
        {look.fogFar, look.fogDensity, look.fogHeight, look.fogFalloff}, sun,
    };
    if (resources_.ao.halfPipeline) {
      if (!targets.aoTarget) {
        auto& half = *(targets.aoTarget = std::make_unique<AoTarget>());
        const uint32_t halfW = std::max(1u, (targets.hdr.GetWidth() + 1u) / 2u);
        const uint32_t halfH = std::max(1u, (targets.hdr.GetHeight() + 1u) / 2u);
        wgpu::TextureDescriptor desc;
        desc.size = {halfW, halfH, 1};
        desc.format = wgpu::TextureFormat::RG16Float;
        desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
        half.texture = resources_.device.CreateTexture(&desc);
        half.view = half.texture.CreateView();
        const wgpu::BindGroupEntry halfEntries[] = {
            {.binding = 0, .textureView = depthView}, {.binding = 1, .buffer = resources_.ao.uniform},
        };
        const wgpu::BindGroupDescriptor halfDesc{
            .layout = resources_.ao.halfPipeline.GetBindGroupLayout(0),
            .entryCount = std::size(halfEntries),
            .entries = halfEntries,
        };
        half.halfGroup = resources_.device.CreateBindGroup(&halfDesc);
        const wgpu::BindGroupEntry fullEntries[] = {
            {.binding = 0, .textureView = depthView},
            {.binding = 1, .buffer = resources_.ao.uniform},
            {.binding = 2, .textureView = half.view},
        };
        const wgpu::BindGroupDescriptor fullDesc{
            .layout = resources_.ao.pipeline.GetBindGroupLayout(0),
            .entryCount = std::size(fullEntries),
            .entries = fullEntries,
        };
        targets.aoBindings = resources_.device.CreateBindGroup(&fullDesc);
      }
      resources_.device.GetQueue().WriteBuffer(resources_.ao.uniform, 0, uniforms,
          std::min<uint64_t>(sizeof(uniforms), resources_.ao.uniform.GetSize()));
      const uint32_t hx = x / 2u;
      const uint32_t hy = y / 2u;
      const uint32_t hw = std::max(1u, (x + width + 1u) / 2u - hx);
      const uint32_t hh = std::max(1u, (y + height + 1u) / 2u - hy);
      const auto halfPass = beginColor(encoder, targets.aoTarget->view, {}, {},
          {.loadColor = false, .keepColor = true}, {0, 0, 0, 1}, PassKind::AoHalf,
          beginPass(PassKind::AoHalf, &stats.draws));
      halfPass.SetScissorRect(hx, hy, hw, hh);
      halfPass.SetPipeline(resources_.ao.halfPipeline);
      halfPass.SetBindGroup(0, targets.aoTarget->halfGroup);
      halfPass.Draw(3);
      ++stats.draws;
      halfPass.End();
      endPass();
    } else {
      prepareOverlay(resources_.ao, uniforms, targets.aoBindings, 0);
    }
  }
  if (fog) {
    const auto [density, anisotropy, steps] = look.volumetricFog;
    const core::Vec4 uniforms[]{xy, z,
        {density, std::clamp(anisotropy, -.95f, .95f), std::clamp(std::round(steps), 1.f, 64.f), 0.f}};
    prepareOverlay(resources_.volumetricFog, uniforms, targets.fogBindings, 3);
  }
  const PassKind overlayKind = ao && fog ? PassKind::AoFog : ao ? PassKind::Ao : PassKind::Fog;
  if (resolved) {
    const auto pass = beginColor(encoder, resolve, {}, {}, {.loadColor = true, .keepColor = true},
        {0, 0, 0, 1}, overlayKind, beginPass(overlayKind, &stats.draws));
    if (ao) drawOverlay(pass, resources_.ao, targets.aoBindings, 0);
    if (fog) drawOverlay(pass, resources_.volumetricFog, targets.fogBindings, 3);
    pass.End();
    endPass();
    return;
  }
  if (targets.transientColor && targets.scene) {
    const auto& pipeline = ensureRestorePipeline(false, source.GetFormat());
    auto& scratch = copyToRestoreScratch(encoder, targets, source);
    const auto& group = restoreBindings(scratch.group, scratch.view);
    const auto pass = beginColor(encoder, targets.color, resolve, {},
        {.loadColor = false, .keepColor = false}, {0, 0, 0, 1}, overlayKind,
        beginPass(overlayKind, &stats.draws));
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, group);
    pass.Draw(3);
    ++stats.draws;
    if (ao) drawOverlay(pass, resources_.ao, targets.aoBindings, 0);
    if (fog) drawOverlay(pass, resources_.volumetricFog, targets.fogBindings, 3);
    pass.End();
    endPass();
    return;
  }
  if (ao) {
    const auto pass = beginColor(encoder, targets.color, fog ? wgpu::TextureView{} : resolve, {},
        {.loadColor = true, .keepColor = keep}, {0, 0, 0, 1}, PassKind::Ao,
        beginPass(PassKind::Ao, &stats.draws));
    drawOverlay(pass, resources_.ao, targets.aoBindings, 0);
    pass.End();
    endPass();
  }
  if (fog) {
    const auto pass = beginColor(encoder, targets.color, resolve, {},
        {.loadColor = true, .keepColor = keep}, {0, 0, 0, 1}, PassKind::Fog,
        beginPass(PassKind::Fog, &stats.draws));
    drawOverlay(pass, resources_.volumetricFog, targets.fogBindings, 3);
    pass.End();
    endPass();
  }
}

[[gnu::noinline]] wgpu::BindGroup Renderer::prepareSsr(const RenderTargets& targets,
    const View& camera, const core::ResolvedLook& look, bool enabled) {
  if (!enabled || !targets.ssrTarget || !targets.ssrTarget->hasHistory ||
      targets.ssrTarget->cameraEntity != camera.entity) {
    return resources_.ssr.emptyGroup;
  }
  const auto& ssr = *targets.ssrTarget;
  struct SsrUniform {
    core::Mat4 prevViewProj;
    core::Vec4 prevForward;
    core::Vec4 prevEye;
    core::Vec4 params;
    core::Vec4 meta;
    core::Vec4 region;
  } data{
      ssr.prevViewProj,
      {ssr.prevForward.x, ssr.prevForward.y, ssr.prevForward.z, ssr.prevOrtho},
      {ssr.prevEye.x, ssr.prevEye.y, ssr.prevEye.z, 1.f},
      {std::clamp(look.ssr.x, 0.f, 1.f), std::max(0.5f, look.ssr.y),
          std::max(0.02f, look.ssr.z), std::clamp(look.ssr.w, 0.05f, 1.f)},
      {std::clamp(look.ssrSteps, 4.f, 32.f), float(ssr.mipCount > 1 ? ssr.mipCount - 1 : 0), 0.f, 0.f},
      ssr.prevRegion,
  };
  resources_.device.GetQueue().WriteBuffer(resources_.ssr.frameUniform, 0, &data, sizeof(data));
  return ssr.readGroup;
}

[[gnu::noinline]] void Renderer::captureSsr(const wgpu::CommandEncoder& encoder,
    const RenderTargets& targets, const View& camera, const std::array<uint32_t, 4>& viewport,
    const CameraFrame& frame, const core::Mat4& projection, const core::Mat4& viewProj,
    FrameStats& stats) {
  const uint32_t fullW = targets.hdr.GetWidth();
  const uint32_t fullH = targets.hdr.GetHeight();
  const uint32_t halfW = std::max(1u, (fullW + 1u) / 2u);
  const uint32_t halfH = std::max(1u, (fullH + 1u) / 2u);
  if (!targets.ssrTarget) {
    auto& ssr = *(targets.ssrTarget = std::make_unique<SsrTarget>());
    uint32_t mips = 1;
    uint32_t dim = std::min(halfW, halfH);
    while (mips < 3 && dim >= 4) { dim >>= 1; ++mips; }
    ssr.mipCount = mips;
    wgpu::TextureDescriptor colorDesc;
    colorDesc.size = {halfW, halfH, 1};
    colorDesc.mipLevelCount = mips;
    colorDesc.format = targets.hdr.GetFormat();
    colorDesc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    ssr.color = resources_.device.CreateTexture(&colorDesc);
    ssr.colorView = ssr.color.CreateView();
    for (uint32_t m = 0; m < mips; ++m) {
      wgpu::TextureViewDescriptor vd;
      vd.baseMipLevel = m;
      vd.mipLevelCount = 1;
      ssr.mipViews[m] = ssr.color.CreateView(&vd);
    }
    wgpu::TextureDescriptor depthDesc;
    depthDesc.size = {halfW, halfH, 1};
    depthDesc.format = wgpu::TextureFormat::R16Float;
    depthDesc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    ssr.depth = resources_.device.CreateTexture(&depthDesc);
    ssr.depthView = ssr.depth.CreateView();
    const wgpu::TextureView& hdrView = targets.scene ? targets.scene : targets.color;
    const wgpu::BindGroupEntry capEntries[] = {
        {.binding = 0, .textureView = hdrView},
        {.binding = 1, .textureView = resolvedDepthView(targets)},
        {.binding = 2, .buffer = resources_.ssr.captureUniform},
    };
    const wgpu::BindGroupDescriptor capDesc{
        .layout = resources_.ssr.capture.GetBindGroupLayout(0),
        .entryCount = std::size(capEntries),
        .entries = capEntries,
    };
    ssr.captureGroup = resources_.device.CreateBindGroup(&capDesc);
    for (uint32_t m = 0; m + 1 < mips; ++m) {
      const wgpu::BindGroupEntry mipEntries[] = {
          {.binding = 0, .textureView = ssr.mipViews[m]},
          {.binding = 1, .sampler = resources_.ssr.sampler},
      };
      const wgpu::BindGroupDescriptor mipDesc{
          .layout = resources_.ssr.mip.GetBindGroupLayout(0),
          .entryCount = std::size(mipEntries),
          .entries = mipEntries,
      };
      ssr.mipGroups[m] = resources_.device.CreateBindGroup(&mipDesc);
    }
    const wgpu::BindGroupEntry readEntries[] = {
        {.binding = 2, .textureView = ssr.colorView},
        {.binding = 3, .textureView = ssr.depthView},
        {.binding = 4, .sampler = resources_.ssr.sampler},
        {.binding = 5, .buffer = resources_.ssr.frameUniform},
    };
    const wgpu::BindGroupDescriptor readDesc{
        .layout = resources_.ssr.layout,
        .entryCount = std::size(readEntries),
        .entries = readEntries,
    };
    ssr.readGroup = resources_.device.CreateBindGroup(&readDesc);
  }
  auto& ssr = *targets.ssrTarget;
  const auto [vx, vy, vw, vh] = viewport;
  const core::Vec4 capUniforms[] = {
      {float(vx), float(vy), float(vw), float(vh)},
      {projection.m[0], projection.m[5], projection.m[8], projection.m[9]},
      {projection.m[2], projection.m[6], projection.m[10], projection.m[14]},
      {frame.orthoHeight, 0.f, 0.f, 0.f},
  };
  resources_.device.GetQueue().WriteBuffer(
      resources_.ssr.captureUniform, 0, capUniforms, sizeof(capUniforms));
  const uint32_t hx = vx / 2u;
  const uint32_t hy = vy / 2u;
  const uint32_t hw = std::max(1u, (vx + vw + 1u) / 2u - hx);
  const uint32_t hh = std::max(1u, (vy + vh + 1u) / 2u - hy);
  std::array<wgpu::RenderPassColorAttachment, 2> colors{};
  colors[0].view = ssr.mipViews[0];
  colors[0].loadOp = wgpu::LoadOp::Clear;
  colors[0].storeOp = wgpu::StoreOp::Store;
  colors[1].view = ssr.depthView;
  colors[1].loadOp = wgpu::LoadOp::Clear;
  colors[1].storeOp = wgpu::StoreOp::Store;
  wgpu::RenderPassDescriptor rp{};
  rp.label = passName(PassKind::SsrCapture);
  rp.colorAttachmentCount = 2;
  rp.colorAttachments = colors.data();
  rp.timestampWrites = beginPass(PassKind::SsrCapture, &stats.draws);
  const auto pass = encoder.BeginRenderPass(&rp);
  pass.SetScissorRect(hx, hy, hw, hh);
  pass.SetPipeline(resources_.ssr.capture);
  pass.SetBindGroup(0, ssr.captureGroup);
  pass.Draw(3);
  ++stats.draws;
  pass.End();
  endPass();
  for (uint32_t m = 0; m + 1 < ssr.mipCount; ++m) {
    const auto mipPass = beginColor(encoder, ssr.mipViews[m + 1], {}, {},
        {.loadColor = false, .keepColor = true}, {0, 0, 0, 1}, PassKind::SsrMip,
        beginPass(PassKind::SsrMip, &stats.draws));
    mipPass.SetPipeline(resources_.ssr.mip);
    mipPass.SetBindGroup(0, ssr.mipGroups[m]);
    mipPass.Draw(3);
    ++stats.draws;
    mipPass.End();
    endPass();
  }
  ssr.prevViewProj = viewProj;
  ssr.prevEye = toCore(frame.eye);
  ssr.prevForward = toCore(frame.forward);
  ssr.prevOrtho = frame.orthoHeight;
  ssr.prevRegion = {float(vx) / fullW, float(vy) / fullH, float(vw) / fullW, float(vh) / fullH};
  ssr.cameraEntity = camera.entity;
  ssr.hasHistory = true;
}

// inlined into each on-demand module that draws a layer
[[gnu::always_inline]] static inline wgpu::TextureView createLayer(const wgpu::Device& device, const RenderTargets& targets,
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
    const Ticks& ticks, const RenderTargets& targets, const View& view, const std::array<uint32_t, 4>& viewport,
    const CameraFrame& frame, core::Vec2 jitter, FrameStats& stats) {
  const auto& tick = *ticks.current;
  const auto& device = resources_.device;
  const auto& post = resources_.effectPost;
  struct MotionFrame {
    std::array<float, 16> previous;
    core::Vec4 jitter;
  };
  if (!motion_) {
    motion_ = std::make_unique<MotionHistory>();
    const wgpu::BufferDescriptor desc{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = sizeof(MotionFrame)};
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
  if (history.seen != frameIndex_) {
    // a stationary surface gets the camera's velocity from depth. both interpolated
    // poses must be stationary, including the last step after a model stops.
    const auto& old = *ticks.previous;
    const bool adjacent = history.tick == old.number || history.tick == tick.number;
    history.stationary.resize(tick.extent);
    for (auto& bits : history.stationary) bits = adjacent ? (bits & 1u) << 1u : 0;
    history.moving.assign(batches_.groups.size(), 0);
    const auto component = column(tick, schema_.globalTransform, 0) ? schema_.globalTransform : schema_.transform;
    struct MotionCol {
      const uint8_t* a = nullptr;
      const uint8_t* b = nullptr;
      size_t stride = 0, limit = 0;
      uint32_t d0 = 0, d1 = 0;
      bool dirtySafe = false;
      static MotionCol from(const Column* cur, const Column* prev) {
        if (!cur || !prev || cur->layout.stride != prev->layout.stride) return {};
        return {cur->bytes.data(), prev->bytes.data(), cur->layout.stride,
            std::min(cur->bytes.size(), prev->bytes.size()), cur->dirty.first, cur->dirty.end,
            cur == prev || cur->bytes.size() == prev->bytes.size()};
      }
      bool same(uint32_t row) const {
        if (!a) return false;
        const size_t start = size_t(row) * stride;
        if (start + stride > limit) return false;
        if (dirtySafe && (row < d0 || row >= d1)) return true;
        if ((stride & 3) == 0) {
          for (size_t off = 0; off < stride; off += 4) {
            uint32_t wa, wb;
            std::memcpy(&wa, a + start + off, 4);
            std::memcpy(&wb, b + start + off, 4);
            if (wa != wb) return false;
          }
          return true;
        }
        return !std::memcmp(a + start, b + start, stride);
      }
    };
    const auto p = MotionCol::from(column(tick, component, 0), column(old, component, 0));
    const auto r = MotionCol::from(column(tick, component, 1), column(old, component, 1));
    const auto s = MotionCol::from(column(tick, component, 2), column(old, component, 2));
    for (const auto& item : batches_.candidates) {
      const uint32_t row = item.instance & 0xfffff;
      auto& bits = history.stationary[row];
      if (!(item.instance & kFresh) && p.same(row) && r.same(row) && s.same(row)) bits |= 1;
      if (item.passes && bits != 3) history.moving[item.batch] = 1;
    }
  }
  if (history.tick != tick.number) {
    if (const auto ids = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID)) {
      const size_t count = std::min<size_t>(ids->bytes.size(), size_t(idBytes)) / sizeof(uint32_t);
      const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
      size_t first = 0, end = count;
      if (history.tick == ticks.previous->number && history.visibleIds.size() == count) {
        Range dirty = ids->dirty;
        if (mask) dirty.merge(mask->dirty);
        first = std::min<size_t>(dirty.first, count);
        end = std::min<size_t>(dirty.end, count);
      } else {
        history.visibleIds.resize(count);
      }
      if (first < end) {
        std::memcpy(history.visibleIds.data() + first, ids->bytes.data() + first * sizeof(uint32_t),
            (end - first) * sizeof(uint32_t));
        if (mask) {
          for (size_t row = first; row < end; ++row) {
            if (present(mask, schema_.hidden, uint32_t(row)) ||
                present(mask, schema_.inheritedHidden, uint32_t(row)))
              history.visibleIds[row] = 0;
          }
        }
        queue.WriteBuffer(history.ids, uint64_t(first) * sizeof(uint32_t),
            history.visibleIds.data() + first, (end - first) * sizeof(uint32_t));
      }
    }
    history.tick = tick.number;
  }
  history.seen = frameIndex_;
  auto current = std::ranges::find(history.cameras, view.entity, &MotionHistory::Camera::entity);
  if (current == history.cameras.end()) current = std::ranges::min_element(history.cameras, {}, &MotionHistory::Camera::frame);
  const auto previous = *current;
  *current = {view.entity, view.target, frameIndex_, view.viewport, frame.projection};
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
  if (previous.entity != view.entity || previous.target != view.target || previous.viewport != view.viewport ||
      previous.frame + view.every != frameIndex_) return {};
  MotionFrame motionFrame{.jitter = {2.f * jitter.x / viewport[2], -2.f * jitter.y / viewport[3], 0, 0}};
  static_assert(sizeof(motionFrame.previous) == sizeof(previous.projection));
  std::memcpy(motionFrame.previous.data(), previous.projection.data(), sizeof(previous.projection));
  queue.WriteBuffer(history.projection, 0, &motionFrame, sizeof(motionFrame));
  const auto& target = *targets.motionTargets;
  const auto pass = beginColor(encoder, target.color, target.resolve, targets.depth, {.readDepth = true},
      {0, 0, 0, 1}, PassKind::Motion, beginPass(PassKind::Motion, &stats.draws));
  const auto [x, y, width, height] = viewport;
  pass.SetViewport(x, y, width, height, 0, 1);
  pass.SetScissorRect(x, y, width, height);
  const uint32_t offset = 0;
  pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &offset);
  pass.SetBindGroup(3, history.vertices);
  BatchPass motion{pass, RenderPass::Main, stats.draws};
  for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
    const auto& batch = batches_.groups[index];
    if (!(batch.layers & view.layers)) continue;
    if (frame.orthoHeight <= 0.f &&
        (batch.direct ? history.stationary[batch.offset & 0xfffff] == 3 : !history.moving[index])) continue;
    const auto& material = resources_.materials[batch.material];
    const auto& pipeline = resources_.meshes[batch.mesh].skin ? material.skin->motion : material.motion;
    if (!pipeline) continue;
    drawBatch(motion, index, pipeline);
  }
  pass.End();
  endPass();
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

[[gnu::noinline]] void Renderer::effectFrame(core::Vec4 (&out)[7], const EffectUse& effect,
    const std::array<uint32_t, 4>& viewport, const CameraFrame& frame, const core::Mat4& projection, float time) {
  const auto [ex, ey, ez] = frame.eye;
  const auto [rx, ry, rz] = frame.right;
  const auto [ux, uy, uz] = frame.up;
  const auto [fx, fy, fz] = frame.forward;
  const float inverseX = frame.orthoHeight > 0.f ? 0.f : 1.f / projection.m[0];
  const float inverseY = frame.orthoHeight > 0.f ? 0.f : 1.f / projection.m[5];
  out[0] = effect.params;
  out[1] = {float(viewport[0]), float(viewport[1]), float(viewport[2]), float(viewport[3])};
  out[2] = {time, effect.weight, 0, 0};
  out[3] = {ex, ey, ez, 0};
  out[4] = {rx * inverseX, ry * inverseX, rz * inverseX, projection.m[8]};
  out[5] = {ux * inverseY, uy * inverseY, uz * inverseY, projection.m[9]};
  out[6] = {fx, fy, fz, 0};
}

// each effect reads a copy of the lit frame and writes over it, so what follows draws on the result
[[gnu::noinline]] void Renderer::drawOpaqueEffects(const wgpu::CommandEncoder& encoder,
    const CameraStage& stage, FrameStats& stats) {
  const auto& [frame, projection, targets, color, viewport, look, shadow, time, exposure] = stage;
  const auto queue = resources_.device.GetQueue();
  struct {
    core::Vec4 values[7];
    core::Mat4 inverse;
    core::Vec4 fogColorNear, fog;
  } data{{}, invert(frame.projection),
      {look.fogColor.x * exposure, look.fogColor.y * exposure, look.fogColor.z * exposure, look.fogNear},
      {look.fogFar, look.fogDensity, look.fogHeight, look.fogFalloff}};
  static_assert(sizeof(data) == kEffectFrameBytes);
  for (uint32_t i = 0; i < effectsScratch_.size(); ++i) {
    const auto& effect = effectsScratch_[i];
    if (!effect.asset->opaque) continue;
    copyToRestoreScratch(encoder, targets, targets.hdr);
    const auto& scratch = ensureEffectTargets(targets);
    const uint32_t offset = (i + 2) * 256;
    effectFrame(data.values, effect, viewport, frame, projection, time);
    queue.WriteBuffer(effectUniforms_, offset, &data, sizeof(data));
    const auto pass = beginColor(encoder, color, {}, {}, {}, {0, 0, 0, 1}, PassKind::EffectOpaque,
        beginPass(PassKind::EffectOpaque, &stats.draws));
    pass.SetPipeline(effect.asset->pipeline);
    pass.SetBindGroup(0, scratch.opaque, 1, &offset);
    if (effect.asset->assets) pass.SetBindGroup(1, effect.asset->assets);
    if (effect.asset->lights)
      pass.SetBindGroup(2, bindLights(shadow, effect.asset->pipeline));
    pass.Draw(3);
    pass.End();
    ++stats.draws;
    endPass();
  }
}

// the pixels of a camera's share of an image
static std::array<uint32_t, 4> pixelsOf(const std::array<float, 4>& viewport, uint32_t width, uint32_t height) {
  const auto [x, y, w, h] = viewport;
  const auto start = [](float at, uint32_t size) {
    return std::min(uint32_t(std::clamp(at, 0.f, 1.f) * size), size - 1);
  };
  const uint32_t left = start(x, width), top = start(y, height);
  return {left, top, std::clamp(uint32_t(std::clamp(w, 0.f, 1.f) * width), 1u, width - left),
      std::clamp(uint32_t(std::clamp(h, 0.f, 1.f) * height), 1u, height - top)};
}

struct OcclusionFrame {
  std::array<float, 16> projection;
  core::Vec3 eye;
  float drift = 0;
  core::Vec4 region;
  std::array<uint32_t, 2> cells;
  uint32_t count = 0, capacity = 0, enabled = 0, padding[3]{};
};
static_assert(sizeof(OcclusionFrame) == 128);
// one for hiding by the last image, one for capturing this one
constexpr uint64_t kCaptureFrame = 256;

// runs for every camera, because the one before it may have taken candidates out
[[gnu::noinline]] void Renderer::hideOccluded(const wgpu::CommandEncoder& encoder, const View& view,
    const core::Vec3& eye, float focal) {
  if (!occluders_ || !culler_.candidateCount()) return;
  const auto& last = *occluders_;
  OcclusionFrame frame{.eye = last.eye,
      .region = {float(last.region[0]), float(last.region[1]), float(last.region[2]), float(last.region[3])},
      .cells = last.cells, .count = culler_.candidateCount(), .capacity = uploads_.capacity(),
      .enabled = last.entity == view.entity && last.layers == view.layers && last.frame + view.every == frameIndex_};
  std::memcpy(frame.projection.data(), last.projection.data(), sizeof(frame.projection));
  frame.drift = std::hypot(eye.x - last.eye.x, eye.y - last.eye.y, eye.z - last.eye.z) * focal;
  resources_.device.GetQueue().WriteBuffer(last.frames, 0, &frame, sizeof(frame));
  const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = last.frames, .size = sizeof(frame)},
      {.binding = 1, .buffer = culler_.candidates()}, {.binding = 2, .buffer = uploads_.current()},
      {.binding = 3, .buffer = uploads_.previous()}, {.binding = 4, .buffer = last.farthest}};
  const auto& pipeline = resources_.occlusion.hide;
  const wgpu::BindGroupDescriptor desc{.layout = pipeline.GetBindGroupLayout(0),
      .entryCount = std::size(entries), .entries = entries};
  const auto pass = beginCompute(encoder, PassKind::OcclusionHide);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, resources_.device.CreateBindGroup(&desc));
  pass.DispatchWorkgroups((culler_.candidateCount() + 63) / 64);
  pass.End();
  endPass();
}

[[gnu::noinline]] void Renderer::captureOccluders(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
    const View& view, const std::array<uint32_t, 4>& region, const Matrix& projection, const core::Vec3& eye) {
  // one camera keeps an image, the first of the frame
  if (occluders_ && occluders_->frame == frameIndex_) return;
  if (!occluders_) occluders_ = std::make_unique<Occluders>();
  auto& next = *occluders_;
  const auto& device = resources_.device;
  const auto across = [](uint32_t size, uint32_t by) { return (size + by - 1) / by; };
  const std::array<uint32_t, 2> cells{across(region[2], 16), across(region[3], 16)};
  const uint64_t size = (uint64_t(cells[0]) * cells[1] + uint64_t(across(cells[0], 8)) * across(cells[1], 8)) * sizeof(float);
  const auto buffer = [&](uint64_t bytes, wgpu::BufferUsage usage) {
    const wgpu::BufferDescriptor desc{.usage = usage, .size = bytes};
    return device.CreateBuffer(&desc);
  };
  if (!next.frames) next.frames = buffer(512, wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst);
  const bool resized = !next.farthest || next.farthest.GetSize() != size;
  if (resized) next.farthest = buffer(size, wgpu::BufferUsage::Storage);
  const auto& depthView = resolvedDepthView(targets);
  if (resized || next.depth.Get() != depthView.Get()) {
    next.depth = depthView;
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = next.frames, .offset = kCaptureFrame, .size = sizeof(OcclusionFrame)},
        {.binding = 1, .textureView = depthView}, {.binding = 2, .buffer = next.farthest}};
    const wgpu::BindGroupDescriptor desc{.layout = resources_.occlusion.cells.GetBindGroupLayout(0),
        .entryCount = std::size(entries), .entries = entries};
    next.capture = device.CreateBindGroup(&desc);
  }
  next.entity = view.entity;
  next.layers = view.layers;
  next.frame = frameIndex_;
  next.projection = projection;
  next.eye = eye;
  next.region = region;
  next.cells = cells;
  const OcclusionFrame frame{
      .region = {float(region[0]), float(region[1]), float(region[2]), float(region[3])}, .cells = cells};
  device.GetQueue().WriteBuffer(next.frames, kCaptureFrame, &frame, sizeof(frame));
  const auto pass = beginCompute(encoder, PassKind::OcclusionCapture);
  pass.SetBindGroup(0, next.capture);
  pass.SetPipeline(resources_.occlusion.cells);
  pass.DispatchWorkgroups(across(cells[0], 8), across(cells[1], 8));
  pass.SetPipeline(resources_.occlusion.gather);
  pass.DispatchWorkgroups(across(cells[0], 64), across(cells[1], 64));
  pass.End();
  endPass();
}

// what an effect needs to turn depth back into world positions
static void lensFrame(core::Vec4 (&out)[7], const core::Vec4& params, const std::array<uint32_t, 4>& viewport,
    const CameraFrame& frame, const core::Mat4& projection) {
  const auto& p = projection.m;
  const auto [ex, ey, ez] = frame.eye;
  const auto [rx, ry, rz] = frame.right;
  const auto [ux, uy, uz] = frame.up;
  const auto [fx, fy, fz] = frame.forward;
  out[0] = params;
  out[1] = {float(viewport[0]), float(viewport[1]), float(viewport[2]), float(viewport[3])};
  out[2] = {p[0], p[5], p[8], p[9]};
  out[3] = {ex, ey, ez, p[2]};
  out[4] = {rx, ry, rz, p[6]};
  out[5] = {ux, uy, uz, p[10]};
  out[6] = {fx, fy, fz, p[14]};
}

// shifts the image by part of a pixel, along a halton sequence long enough to reach every display pixel
[[gnu::noinline]] core::Vec2 Renderer::jitterProjection(core::Mat4& projection, uint32_t width, uint32_t height,
    float scale) const {
  const uint32_t length = uint32_t(std::ceil(8.f * scale * scale));
  const auto halton = [&](uint32_t base) {
    float result = 0.f, part = 1.f;
    for (uint32_t i = uint32_t(frameIndex_ % length) + 1; i; i /= base) {
      part /= base;
      result += part * (i % base);
    }
    return result - 0.5f;
  };
  const core::Vec2 jitter{halton(2), halton(3)};
  for (uint32_t column = 0; column < 4; ++column) {
    projection.m[column * 4] += 2.f * jitter.x / width * projection.m[column * 4 + 3];
    projection.m[column * 4 + 1] -= 2.f * jitter.y / height * projection.m[column * 4 + 3];
  }
  return jitter;
}

[[gnu::noinline]] void Renderer::drawTemporal(const wgpu::CommandEncoder& encoder, const RenderTargets& targets,
    const View& view, uint32_t source, const wgpu::TextureView& output, const std::array<uint32_t, 4>& viewport,
    const CameraFrame& frame, const core::Mat4& projection, core::Vec2 jitter, const core::Vec4& grain,
    bool fresh, bool load, FrameStats& stats) {
  const auto& device = resources_.device;
  const auto& post = resources_.effectPost;
  const auto queue = device.GetQueue();
  const auto [width, height] = display_;
  struct TemporalFrame {
    core::Vec4 size, region, grain;
    core::Vec2 jitter;
    float fresh, unused = 0;
  };
  if (!temporal_ || temporal_->width != width || temporal_->height != height) {
    temporal_ = std::make_unique<TemporalHistory>();
    temporal_->width = width;
    temporal_->height = height;
    temporal_->born = frameIndex_;
    const wgpu::BufferDescriptor uniform{.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = sizeof(TemporalFrame)};
    temporal_->uniform = device.CreateBuffer(&uniform);
    for (size_t i = 0; i < 2; ++i) {
      auto& views = temporal_->views[i];
      for (size_t j = 0; j < 2; ++j) {
        wgpu::TextureDescriptor desc;
        desc.size = {width, height, 1};
        desc.format = j ? wgpu::TextureFormat::RG16Float : wgpu::TextureFormat::RGBA16Float;
        desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
        views[j] = device.CreateTexture(&desc).CreateView();
      }
      const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = temporal_->uniform},
          {.binding = 1, .textureView = views[0]}, {.binding = 2, .textureView = views[1]},
          {.binding = 3, .sampler = post.temporalSampler}};
      const wgpu::BindGroupDescriptor desc{.layout = post.temporalInput,
          .entryCount = std::size(entries), .entries = entries};
      temporal_->inputs[i] = device.CreateBindGroup(&desc);
    }
  }
  auto& history = *temporal_;
  // cameras that share the display write their parts of one image
  if (history.frame != frameIndex_) {
    history.at ^= 1;
    history.frame = frameIndex_;
  }
  const auto region = pixelsOf(view.viewport, width, height);
  const TemporalFrame values{
      {float(targets.hdr.GetWidth()), float(targets.hdr.GetHeight()), float(width), float(height)},
      {float(region[0]), float(region[1]), float(region[2]), float(region[3])}, grain, jitter,
      fresh || history.born == frameIndex_ ? 1.f : 0.f};
  queue.WriteBuffer(history.uniform, 0, &values, sizeof(values));
  const uint32_t offset = uint32_t(effectsScratch_.size() + 2) * 256;
  core::Vec4 lens[7];
  lensFrame(lens, {0, 0, frame.orthoHeight, 0}, viewport, frame, projection);
  queue.WriteBuffer(effectUniforms_, offset, lens, sizeof(lens));

  if (!targets.surveyTargets) {
    auto& survey = *(targets.surveyTargets = std::make_unique<LayerTargets>());
    wgpu::TextureDescriptor desc;
    desc.size = {targets.hdr.GetWidth(), targets.hdr.GetHeight(), 1};
    desc.format = wgpu::TextureFormat::RGBA16Float;
    desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    for (auto& texture : survey.textures) texture = device.CreateTexture(&desc);
    survey.color = survey.textures[0].CreateView();
    survey.resolve = survey.textures[1].CreateView();
    const wgpu::BindGroupEntry entries[] = {{.binding = 0, .textureView = survey.color},
        {.binding = 1, .textureView = survey.resolve}};
    const wgpu::BindGroupDescriptor input{.layout = post.temporalSurveyed,
        .entryCount = std::size(entries), .entries = entries};
    survey.input = device.CreateBindGroup(&input);
  }
  const auto& survey = *targets.surveyTargets;
  const bool full = view.viewport == std::array<float, 4>{0, 0, 1, 1};
  const auto draw = [&](PassKind kind, const wgpu::RenderPipeline& pipeline,
      const std::array<wgpu::TextureView, 2>& views,
      const wgpu::BindGroup& first, const wgpu::BindGroup& second, const std::array<uint32_t, 4>& area) {
    std::array<wgpu::RenderPassColorAttachment, 2> colors;
    for (size_t i = 0; i < 2; ++i) {
      colors[i].view = views[i];
      colors[i].loadOp = full ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
      colors[i].storeOp = wgpu::StoreOp::Store;
    }
    wgpu::RenderPassDescriptor descriptor;
    descriptor.label = passName(kind);
    descriptor.colorAttachmentCount = colors.size();
    descriptor.colorAttachments = colors.data();
    descriptor.timestampWrites = beginPass(kind, &stats.draws);
    const auto pass = encoder.BeginRenderPass(&descriptor);
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, targets.effectTargets->inputs[source], 1, &offset);
    pass.SetBindGroup(1, first);
    pass.SetBindGroup(2, second);
    if (!full) pass.SetScissorRect(area[0], area[1], area[2], area[3]);
    pass.Draw(3);
    pass.End();
    ++stats.draws;
    endPass();
  };
  const auto& before = history.inputs[history.at ^ 1];
  draw(PassKind::TaaSurvey, post.temporalSurvey, {survey.color, survey.resolve}, targets.motionTargets->input, before, viewport);
  draw(PassKind::TaaResolve, post.temporalResolve, history.views[history.at], before, survey.input, region);
  drawFullscreen(encoder, {post.temporalPresent, history.inputs[history.at], {}}, output, stats,
      PassKind::TaaPresent, {}, load ? &region : nullptr);
}

[[gnu::noinline]] uint32_t Renderer::drawEffects(const wgpu::CommandEncoder& encoder,
    const RenderTargets& targets, const wgpu::TextureView& output,
    const std::array<uint32_t, 4>& viewport, bool load, bool offscreen, bool temporal,
    bool bloom, bool displayEffect, float gameTime, const CameraFrame& frame,
    const core::Mat4& projection, core::Vec2 depthOfField, float motionBlur, const wgpu::BindGroup& motion,
    const wgpu::BindGroup& lut, const ShadowMap& shadow, FrameStats& stats) {
  auto& effectTargets = ensureEffectTargets(targets);
  const auto queue = resources_.device.GetQueue();
  const auto fullscreen = [&](PassKind kind, const FullscreenPass& effect, bool final = false,
      const wgpu::BindGroup& extra = {}) {
    drawFullscreen(encoder, effect, output, stats, kind, extra, final && load ? &viewport : nullptr);
  };
  uint32_t source = 0;
  const auto alternate = [&] { return source == 1 ? (targets.scene ? 0u : 2u) : 1u; };
  const auto drawEffect = [&](PassKind kind, const wgpu::RenderPipeline& pipeline, uint32_t offset,
      const core::Vec4 (&values)[7], const wgpu::BindGroup& assets = {}, bool lights = false) {
    queue.WriteBuffer(effectUniforms_, offset, values, sizeof(values));
    const uint32_t next = alternate();
    const auto pass = beginColor(encoder, effectTargets.sources[next], {}, {}, {}, {0, 0, 0, 1},
        kind, beginPass(kind, &stats.draws));
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, effectTargets.inputs[source], 1, &offset);
    if (assets) pass.SetBindGroup(1, assets);
    if (lights) pass.SetBindGroup(2, bindLights(shadow, pipeline));
    pass.Draw(3);
    pass.End();
    source = next;
    ++stats.draws;
    endPass();
  };
  if (depthOfField.y > 0.f || motionBlur > 0.f) {
    core::Vec4 values[7];
    lensFrame(values, {depthOfField.x, depthOfField.y, frame.orthoHeight, motionBlur}, viewport, frame, projection);
    if (motion && motionBlur > 0.f) drawEffect(PassKind::MotionBlur, resources_.effectPost.motionBlur, 0, values, motion);
    if (depthOfField.y > 0.f) drawEffect(PassKind::DepthOfField, resources_.effectPost.depthOfField, 256, values);
  }
  const auto applyEffects = [&](bool display) {
    for (uint32_t i = 0; i < effectsScratch_.size(); ++i) {
      const auto& effect = effectsScratch_[i];
      if (effect.asset->opaque || effect.asset->display != display) continue;
      core::Vec4 values[7];
      effectFrame(values, effect, viewport, frame, projection, gameTime);
      drawEffect(display ? PassKind::EffectDisplay : PassKind::EffectHdr, effect.asset->pipeline,
          (i + 2) * 256, values, effect.asset->assets, effect.asset->lights);
    }
  };
  applyEffects(false);
  if (bloom && targets.bloom.size() >= 2) {
    auto extract = targets.bloom.front();
    if (source) extract.bindings = effectTargets.filters[source];
    fullscreen(PassKind::BloomExtract, extract);
    const size_t chain = targets.bloom.size() - 1;
    const size_t downEnd = chain / 2;
    for (size_t i = 1; i < chain; ++i)
      fullscreen(i <= downEnd ? PassKind::BloomDown : PassKind::BloomUp, targets.bloom[i]);
  }
  if (targets.bloom.empty()) return source;
  auto composite = targets.bloom.back();
  if (source) composite.bindings = effectTargets.composites[source];
  if (displayEffect || temporal) {
    const auto& post = resources_.effectPost;
    source = alternate();
    composite.target = effectTargets.sources[source];
    composite.pipeline = post.grade;
    fullscreen(PassKind::Grade, composite, false, lut);
    applyEffects(true);
    if (temporal) return source;
    fullscreen(PassKind::Present, {offscreen ? post.ldr : post.canvas, effectTargets.filters[source], {}}, true);
  } else {
    fullscreen(PassKind::Composite, composite, true, lut);
  }
  return source;
}

// tonemapped: false materials over the finished image, depth-tested against the scene, opaque
// before blended in batch order
void Renderer::drawDisplayLayer(const wgpu::CommandEncoder& encoder, const View& camera,
    const RenderTargets& targets, const wgpu::TextureView& output, const std::array<uint32_t, 4>& viewport,
    bool retain, const wgpu::BindGroup& lighting, FrameStats& stats) {
  const auto [x, y, width, height] = viewport;
  const uint32_t offset = 0;
  const auto& layer = displayTargets(targets);
  const auto pass = beginColor(encoder, layer.color, layer.resolve, targets.depth,
      {.loadDepth = true, .keepDepth = retain}, {0, 0, 0, 0}, PassKind::Display,
      beginPass(PassKind::Display, &stats.draws));
  pass.SetViewport(x, y, width, height, 0, 1);
  pass.SetScissorRect(x, y, width, height);
  pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &offset);
  pass.SetBindGroup(2, lighting);
  BatchPass layerPass{pass, RenderPass::Main, stats.draws};
  for (const bool opaque : {true, false}) {
    for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
      const auto& batch = batches_.groups[index];
      const auto& material = resources_.materials[batch.material];
      if (!material.flags.display || material.flags.opaque != opaque || !(batch.layers & camera.layers)) continue;
      drawBatch(layerPass, index, resources_.meshes[batch.mesh].skin ? material.skin->display : material.display);
      if (batch.direct) stats.instances += batch.drawn();
    }
  }
  pass.End();
  endPass();
  const auto over = beginColor(encoder, output, {}, {}, {.loadColor = true}, {0, 0, 0, 1},
      PassKind::DisplayOver, beginPass(PassKind::DisplayOver, &stats.draws));
  over.SetViewport(x, y, width, height, 0, 1);
  over.SetScissorRect(x, y, width, height);
  over.SetPipeline(resources_.displayLayer);
  over.SetBindGroup(0, layer.input);
  over.Draw(3);
  ++stats.draws;
  over.End();
  endPass();
}

void Renderer::drawReflection(const wgpu::CommandEncoder& encoder, std::span<float> f,
    const RenderTargets& targets, uint32_t layers, const wgpu::BindGroup& lighting, FrameStats& stats) {
  const auto& environment = resources_.environment;
  const auto& lt = *targets.liquidTarget;
  f[67] = float(lt.reflectionWidth);
  f[68] = float(lt.reflectionHeight);
  f[192] = f[193] = 0;
  const uint32_t reflectionFrame = resources_.frameStride * (kFrameSlots - 1);
  resources_.device.GetQueue().WriteBuffer(resources_.frame, reflectionFrame, f.data(), f.size_bytes());
  const auto pass = beginColor(encoder, lt.reflectionColor, {}, lt.reflectionDepth, {}, {0, 0, 0, 1},
      PassKind::Reflect, beginPass(PassKind::Reflect, &stats.draws));
  pass.SetPipeline(environment.layout ? environment.reflectionSky : resources_.reflectionSky);
  pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Reflection)], 1, &reflectionFrame);
  if (environment.layout) pass.SetBindGroup(2, lighting);
  pass.Draw(3);
  ++stats.draws;
  pass.SetBindGroup(2, lighting);
  BatchPass reflected{pass, RenderPass::Reflection, stats.draws};
  for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
    const auto& batch = batches_.groups[index];
    const auto& material = resources_.materials[batch.material];
    const auto& pipeline = resources_.meshes[batch.mesh].skin ? material.skin->reflection : material.reflection;
    if (!pipeline || !(batch.layers & layers)) continue;
    drawBatch(reflected, index, pipeline);
  }
  pass.End();
  endPass();
}

// everything a camera with its own material sees, in one pass
[[gnu::noinline]] void Renderer::drawCameraMaterial(
    const wgpu::RenderPassEncoder& pass, const View& camera, bool data, FrameStats& stats) {
  BatchPass scene{pass, RenderPass::Main, stats.draws};
  for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
    const auto& batch = batches_.groups[index];
    if (!(batch.layers & camera.layers)) continue;
    const uint32_t place = batch.direct ? resources_.materials[batch.material].id : 0;
    const auto use = std::ranges::find_if(resources_.cameraMaterials, [&](const CameraMaterial& item) {
      return item.camera == camera.material && item.place == place && item.target == (data ? camera.target : 0);
    });
    if (use == resources_.cameraMaterials.end()) continue;
    const auto material = std::ranges::find(resources_.materials, use->material, &Material::id);
    const bool skinned = bool(resources_.meshes[batch.mesh].skin);
    if (material == resources_.materials.end() || (skinned && !material->skin)) continue;
    scene.material = &*material;
    drawBatch(scene, index, skinned ? material->skin->scene : material->scene);
    if (batch.direct) stats.instances += batch.drawn();
  }
}

wgpu::CommandEncoder Renderer::drawCamera(const Ticks& ticks, const SceneSettings& settings, const RenderTargets& targets,
    const wgpu::TextureView& output, uint32_t width, uint32_t height, const View& camera,
    float alpha, float gameTime, bool first, bool last, uint32_t firstClear, Camera pose, float orthoHeight,
    const core::Vec4& clip, FrameStats& stats) {
  const auto& now = *ticks.current;
  const auto mask = column(now, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto queue = resources_.device.GetQueue();
  const bool data = targets.data;
  // draws opaque surfaces only, with no look, effects or post
  const bool plain = camera.probe || data;
  const auto [vx, vy, viewportW, viewportH] = pixelsOf(camera.viewport, width, height);
  const float w = camera.viewport[2], h = camera.viewport[3];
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
  // only what is drawn shifts, so culling, picking and labels stay put
  const bool temporal = !plain && !camera.target && resources_.effectPost.temporalResolve;
  const core::Mat4 steadyProj = projMat;
  core::Vec2 jitter{};
  if (temporal) {
    jitter = jitterProjection(projMat, viewportW, viewportH, std::max(1.f, float(display_[0]) / float(width)));
    core::mat4Mul(projMat, viewMat, &viewProjMat);
  }

  // 2. Resolve look volumes + camera overrides via freestanding Frame Core
  const auto camOverride = readLookComponents(now, schema_, mask, camera.row);
  float reflectionHeight = 0.f;
  float reflectionScale = 0.f;
  uint32_t reflectionLayers = 0;
  if (mask && !plain && !camera.material && column(now, schema_.planarReflection, 0)) {
    for (uint32_t i = 0; i < now.extent; ++i) {
      if (entityVisible(mask, schema_, schema_.planarReflection, i)) {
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
  const bool wantsAo = !plain && look.ao.x > 0.f && look.ao.y > 0.f;
  const bool ao = wantsAo && resources_.ao.pipeline;
  if (wantsAo && !ao) requestAsset(1);
  const bool wantsVolumetricFog = !plain && look.volumetricFog.x > 0.f;
  const bool fog = wantsVolumetricFog && resources_.volumetricFog.pipeline;
  if (wantsVolumetricFog && !fog) requestAsset(4);
  const bool wantsSsr = !plain && !camera.material && look.ssr.x > 0.f;
  const bool ssr = wantsSsr && resources_.ssr.layout;
  if (wantsSsr && !ssr) requestAsset(11);
  effectsScratch_.clear();
  uint32_t effects = 0;
  if (!plain && resources_.effectPost.input) {
    effects = collectEffects(now, camera, eye, targets.linear);
  } else if (const auto ids = plain ? nullptr : column(now, schema_.effect, 0)) {
    for (uint32_t row = 0; row < now.extent; ++row)
      if (entityVisible(mask, schema_, schema_.effect, row, false))
        requestAsset(word(ids, row));
  }
  // kernels that run between this camera's opaque and blended surfaces
  uint32_t kernels = 0;
  if (!plain) {
    if (resources_.computes.empty()) requestKernels(now, camera.entity);
    else kernels = collectKernels(now, camera.entity, frameIndex_ - 1);
  }
  const bool opaqueEffects = effects & EffectOpaque;
  bool effectDepth = (effects & EffectDepth) || (kernels & KernelDepth);
  core::Vec2 depthOfField{};
  if (!plain && look.depthOfField.x > 0.f && look.depthOfField.y > 0.f) {
    if (resources_.effectPost.depthOfField) depthOfField = look.depthOfField;
    else requestAsset(5);
  }
  const bool wantsMotion = !plain && look.motionBlur > 0.f;
  const bool motionReady = temporal || (wantsMotion && resources_.effectPost.motionBlur);
  if (wantsMotion && !motionReady) requestAsset(6);
  effectDepth |= depthOfField.y > 0.f || motionReady || ssr;
  // tonemapped: false materials on a camera that draws to the View go to the display layer
  const bool display = !plain && !camera.material && !camera.target && resources_.displayLayer &&
      std::ranges::any_of(batches_.groups, [&](const auto& batch) {
        return materialFlags_[batch.material].display && (batch.layers & camera.layers);
      });
  effectDepth |= display;
  // the test costs about as much as drawing 275k triangles, so it is for scenes with far more
  const bool occlude = batches_.hideable >= kOcclusionTriangles && !resources_.directDraws;
  // once, because a bundle from before this never answers and a missing asset rebuilds the batches
  if (occlude && !std::exchange(occlusionRequested_, true)) requestAsset(10);
  const bool occludes = occlude && resources_.occlusion.hide && !plain && !camera.target && !camera.material &&
      orthoHeight <= 0.f;
  effectDepth |= occludes;
  bool liquid = false, blended = false, blendedDepthWrites = false;
  uint32_t lastReader = 0;
  if (!plain && !camera.material) for (const auto& batch : batches_.groups) {
    const auto& material = materialFlags_[batch.material];
    if (material.opaque || (display && material.display) || !(batch.layers & camera.layers)) continue;
    blended = true;
    liquid |= material.liquid;
    if (material.liquid) lastReader = std::max<uint32_t>(lastReader, batch.material);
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
  if (mask && !data && column(now, schema_.directionalLight, 0)) {
    for (uint32_t i = 0; i < now.extent && dirCount < core::kMaxDirectionals; ++i) {
      if (!entityVisible(mask, schema_, schema_.directionalLight, i)) continue;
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
      light.outerCos = float(core::sinCos(light.outerAngle).cos);
      light.innerCos = float(core::sinCos(std::clamp(scalar(column(now, type, 4), i), 0.f, light.outerAngle - .001f)).cos);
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
  const bool hasPoint = !data && column(now, schema_.pointLight, 0) != nullptr;
  const bool hasSpot = !data && column(now, schema_.spotLight, 0) != nullptr;
  if (mask && (hasPoint || hasSpot)) for (uint32_t i = 0; i < now.extent; ++i) {
    if (hasPoint && entityVisible(mask, schema_, schema_.pointLight, i)) addLocal(i, schema_.pointLight, false);
    if (hasSpot && entityVisible(mask, schema_, schema_.spotLight, i)) addLocal(i, schema_.spotLight, true);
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
  if (!data && column(now, schema_.areaLight, 0)) {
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
  f[60] = temporal ? std::min(0.f, std::log2(float(width) / float(display_[0]))) : 0.f;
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
  if (data) {
    // the material's own values: no exposure to undo, and fog that starts past everything
    f[184] = 1.f;
    f[55] = 1e30f; f[56] = 2e30f; f[57] = 0.f;
  }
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
    cp.tanHalfFov = float(core::tangent(camFov * 0.5f));
    cp.aspect = aspect;
    cp.lightCount = localLightCount;
    cp.maxPerCluster = resources_.lightsPerCluster;
    cp.orthoHeight = orthoHeight;
    cp.projectionOffset[0] = projMat.m[8];
    cp.projectionOffset[1] = projMat.m[9];
    queue.WriteBuffer(resources_.clusterParams, 0, &cp, sizeof(cp));
  }

  auto lut = resources_.neutralLut;
  if (!plain) {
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
    // gathered frames would average the grain away, so it goes on afterwards
    pu.grain = {look.vignette.y, temporal ? 0.f : look.grain.x, look.grain.y, gameTime};
    pu.region = {float(vx) / width, float(vy) / height, float(viewportW) / width, float(viewportH) / height};
    queue.WriteBuffer(resources_.postUniform, 0, &pu, sizeof(pu));
  }

  auto encoder = resources_.device.CreateCommandEncoder();

  // GPU frustum light clustering compute pass
  if (localLightCount) {
    const auto compute = beginCompute(encoder, PassKind::Clusters);
    compute.SetPipeline(resources_.clusterPipeline);
    compute.SetBindGroup(0, clusterGroup_);
    compute.DispatchWorkgroups((kClusterCount + 63) / 64);
    compute.End();
    endPass();
  }

  culler_.measure(eye, orthoHeight > 0.f ? -2.f / std::max(orthoHeight, orthoHeight * aspect) : std::abs(projMat.m[5]));
  const auto beginCull = [&](RenderPass view, const Matrix& matrix, uint32_t layers,
                             const ShadowReceivers* receivers = nullptr) {
    culler_.beginFrame(view, matrix, batches_.draws[size_t(view)], alpha, reflectionHeight,
        layers, receivers);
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
  if (batches_.levels) encodeLevels(encoder);
  const bool reflection = reflectionScale > 0.f;
  if (reflection) beginCull(RenderPass::Reflection, cameraFrame.projection, reflectionLayers);
  if (renderSunShadows && sun) {
    // cached maps and offscreen light readers can sample outside this camera.
    std::optional<ShadowReceivers> receivers;
    if (resources_.directDraws && !reflection && !fog && !sun->hasBounds && !shadow->owner &&
        !(kernels & KernelLights) && !(effects & EffectLights)) {
      // PCF samples the diagonal at 1.5 times softness. allow for bilinear taps and rounding.
      constexpr float reach = 1.5f * std::numbers::sqrt2_v<float>;
      const float margin = (std::abs(sun->bias) + std::abs(sun->normalBias) +
          reach * std::abs(sun->softness) + 3) / sun->shadowSize;
      receivers.emplace(toMatrix(viewProjMat), margin);
    }
    for (uint32_t cascade = 0; cascade < sun->cascadeCount; ++cascade) {
      beginCull(RenderPass(size_t(RenderPass::NearShadow) + cascade), toMatrix(sun->cascadeMats[cascade]),
          camera.layers & sun->casters, receivers ? &*receivers : nullptr);
    }
  }
  if (dirtyTiles) beginCull(RenderPass::Atlas, Matrix{}, camera.layers);
  if (occlude && !plain && resources_.occlusion.hide)
    hideOccluded(encoder, camera, toCore(eye), std::abs(projMat.m[5]) * viewportH / 2);
  if (culler_.candidateCount()) {
    culler_.encode(encoder, uploads_.parity(), beginPass(PassKind::Cull));
    endPass();
  }
  if (resources_.ocean.clock && !camera.survey) encodeOcean(encoder, gameTime);
  const uint32_t mainFrameOffset = 0;

  const auto drawShadows = [&](const wgpu::RenderPassEncoder& pass, RenderPass view,
      uint32_t layers, uint32_t slot, const wgpu::RenderPipeline& fallback) {
    BatchPass shadows{pass, view, stats.draws};
    for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
      const auto& batch = batches_.groups[index];
      if (!(batch.shadowLayers & layers)) continue;
      const auto& material = resources_.materials[batch.material];
      const bool skinned = bool(resources_.meshes[batch.mesh].skin);
      const auto& variant = skinned ? material.skin->shadows[slot] : material.shadowVariants[slot];
      drawBatch(shadows, index, variant ? variant : fallback, bool(variant));
    }
  };

  // 7. Directional shadow cascade passes (skipped when ShadowBounds cache is warm)
  if (renderSunShadows && sun) {
    for (uint32_t cascade = 0; cascade < sun->cascadeCount; ++cascade) {
      if (!resources_.shadows[cascade] || !shadow->cascades[cascade]) continue;
      const auto view = RenderPass(size_t(RenderPass::NearShadow) + cascade);
      const auto pass = beginDepth(encoder, shadow->cascades[cascade], false, PassKind::Shadow,
          beginPass(PassKind::Shadow, &stats.draws));
      pass.SetBindGroup(0, sceneBindings_[size_t(view)], 1, &mainFrameOffset);
      drawShadows(pass, view, camera.layers & sun->casters, cascade, resources_.shadows[cascade]);
      pass.End();
      endPass();
    }
  }

  if (dirtyTiles) {
    const bool clear = dirtyTiles == tiles.size();
    const auto pass = beginDepth(encoder, atlas_, !clear, PassKind::Atlas,
        beginPass(PassKind::Atlas, &stats.draws));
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
    endPass();
  }

  const auto& environment = resources_.environment;
  const auto lighting = environment.layout
      ? (camera.survey && environmentGroup_ && boundShadow_.Get() == shadow->bindings.Get() &&
            (!environment.volumes || boundVolume_.Get() == volumes_->irradianceView.Get())
          ? environmentGroup_
          : bindEnvironment(now, camera, eye, *shadow))
      : shadow->bindings;

  if (volumes_ && !plain) relightProbes(encoder, *shadow, f[184]);

  // 8. Planar reflection pass
  if (reflection) drawReflection(encoder, f, targets, reflectionLayers, lighting, stats);

  // 9. Main HDR scene pass (opaque -> liquid -> transparent)
  enum class ScenePass { Opaque, Blended, Liquid, AfterLiquid };
  const bool retain = !last || (targets.depthRetained && (camera.target || firstClear >= 2));
  // keep MSAA attachments on-tile unless an intervening pass samples color or depth.
  const bool overlay = ao || fog;
  const bool separateBlending = blended && (liquid || overlay || kernels || opaqueEffects);
  const wgpu::BindGroup ssrGroup = !camera.survey && resources_.ssr.layout
      ? prepareSsr(targets, camera, look, ssr)
      : wgpu::BindGroup{};
  // where a blended material writes depth, what reads the scene draws in a pass before it, with
  // everything that sorts below the last reader.
  const auto readsDepth = [&](uint32_t material) {
    const auto& flags = materialFlags_[material];
    return flags.liquid || (!flags.depthWrite && material < lastReader);
  };
  const auto drawScene = [&](BatchPass& scene, ScenePass mode) {
    for (uint32_t index = 0; index < batches_.groups.size(); ++index) {
      const auto& batch = batches_.groups[index];
      if (!(batch.layers & camera.layers)) continue;
      const auto& material = resources_.materials[batch.material];
      if (material.flags.opaque != (mode == ScenePass::Opaque) || (display && material.flags.display) ||
          (mode == ScenePass::Liquid && !readsDepth(batch.material)) ||
          (mode == ScenePass::AfterLiquid && readsDepth(batch.material))) continue;
      const bool skinned = bool(resources_.meshes[batch.mesh].skin);
      const auto& pipeline = camera.survey ? (skinned ? material.skin->survey : material.survey)
                                           : (skinned ? material.skin->scene : material.scene);
      if (!pipeline) continue;
      const wgpu::BindGroup* group3 = nullptr;
      if (material.flags.liquid) {
        const auto& lt = *targets.liquidTarget;
        group3 = &(material.flags.ocean ? lt.oceanBindings : lt.liquidBindings);
      } else if (material.flags.ssr && ssrGroup) {
        group3 = &ssrGroup;
      }
      drawBatch(scene, index, pipeline, false, group3);
      if (batch.direct) stats.instances += batch.drawn();
    }
  };
  const bool transientMsaa = targets.transientColor && bool(targets.scene);
  // the opaque frame is finished in its resolve, and later passes restore from that
  const bool resolvedOverlay = opaqueEffects || overlay && (!ao || resources_.ao.resolved) &&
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
      if (restoreFromLiquid && lt) restoreGroup = restoreBindings(lt->restoreGroup, lt->liquidView);
      else {
        auto& scratch = copyToRestoreScratch(encoder, targets, targets.hdr);
        restoreGroup = restoreBindings(scratch.group, scratch.view);
      }
    }
    const PassKind passKind = camera.survey ? PassKind::Survey
        : mode == ScenePass::Opaque ? PassKind::Opaque
        : mode == ScenePass::Liquid ? PassKind::Liquid
        : PassKind::Blended;
    // depth effects sample the resolved scene without reloading its multisample color.
    const auto pass = beginColor(encoder, targets.color,
        transientMsaa ? (resolve ? resolve : targets.scene) : resolve, targets.depth, {
        .loadColor = !restore && wantLoadColor,
        .loadDepth = transparent || (targets.depthRetained && (camera.clear == 3 || (!first && !full))),
        .keepColor = !transientMsaa && (keep || retain) && (transparent || !resolvedOverlay),
        .keepDepth = keep || retain || effectDepth,
        .readDepth = readDepth}, camera.clearColor, passKind, beginPass(passKind, &stats.draws));
    if (restore) {
      pass.SetPipeline(restorePipeline);
      pass.SetBindGroup(0, restoreGroup);
      pass.Draw(3);
      ++stats.draws;
    }
    pass.SetViewport(vx, vy, viewportW, viewportH, 0, 1);
    pass.SetScissorRect(vx, vy, viewportW, viewportH);
    if (!transparent && !data && !first && camera.clear != 3) {
      pass.SetPipeline(resources_.clear[camera.clear == 1]);
      pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &mainFrameOffset);
      pass.Draw(3);
      ++stats.draws;
    }
    if (!transparent && !data && camera.clear == 0) {
      pass.SetPipeline(environment.layout ? environment.sky : resources_.sky);
      pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &mainFrameOffset);
      if (environment.layout) pass.SetBindGroup(2, lighting);
      pass.Draw(3);
      ++stats.draws;
    }
    pass.SetBindGroup(0, sceneBindings_[size_t(RenderPass::Main)], 1, &mainFrameOffset);
    pass.SetBindGroup(2, lighting);
    BatchPass scene{pass, RenderPass::Main, stats.draws};
    if (camera.survey) {
      pass.SetBindGroup(3, volumes_->capture);
      drawScene(scene, ScenePass::Opaque);
    } else if (camera.material) {
      drawCameraMaterial(pass, camera, data, stats);
    } else {
      drawScene(scene, mode);
      if (!transparent && blended && !separateBlending) drawScene(scene, ScenePass::Blended);
    }
    pass.End();
    endPass();
  };
  const bool splitBlending = liquid && blendedDepthWrites;
  const std::array<uint32_t, 4> viewport{vx, vy, viewportW, viewportH};
  const auto opaqueResolve = liquid && targets.scene && !opaqueEffects ? lt->liquidView :
      (separateBlending && !transientMsaa && !resolvedOverlay && !(kernels & KernelColor))
          ? wgpu::TextureView{} : targets.scene;
  if (camera.survey && !volumes_->axis) {
    const auto& p = *volumes_;
    encoder.ClearBuffer(p.scratch, 0, p.list[p.active].cells * 4u);
  }
  scenePass(ScenePass::Opaque,
      (overlay && !transientMsaa && !resolvedOverlay) ? wgpu::TextureView{} : opaqueResolve,
      separateBlending || overlay);
  // resolve sample-0 MSAA depth once into a 1x depth texture for AO, fog, SSR, liquid, occlusion, kernels and effects
  if (resources_.resolvedDepth && targets.scene && !plain &&
      (occludes || ao || fog || (kernels & KernelDepth) || liquid || ssr || opaqueEffects ||
          (effects & EffectDepth) || depthOfField.y > 0.f || motionReady))
    resolveDepth(encoder, targets, viewport, !first, stats);
  // a see-through surface in the depth image would hide what is behind it
  if (occludes && (separateBlending || !blendedDepthWrites))
    captureOccluders(encoder, targets, camera, viewport, cameraFrame.projection, toCore(eye));
  if (plain) {
    if (camera.survey && volumes_->axis == 2) {
      const auto& p = *volumes_;
      const auto& volume = p.list[p.active];
      encoder.CopyBufferToBuffer(p.scratch, 0, p.field, volume.start * 4u, volume.cells * 4u);
    }
    for (const auto& mip : targets.mips) drawFullscreen(encoder, mip, output, stats, PassKind::Mip);
    return encoder;
  }
  const auto& opaqueColor = opaqueResolve ? opaqueResolve : targets.color;
  const auto drawOverlays = [&](bool ao, bool fog) {
    if (ao || fog) drawDepthOverlays(encoder, targets, resolvedOverlay ? opaqueColor : opaqueResolve,
        liquid ? lt->liquid : targets.hdr,
        viewport, blended || retain, ao, fog, resolvedOverlay, cameraFrame, projMat, look, gameTime, f[184],
        {f[148], f[149], f[150], sun ? .62f * f[151] / std::max(f[151] + f[51], .001f) : 0.f},
        shadow->bindings, stats);
  };
  const bool staged = kernels || opaqueEffects;
  if (staged) {
    drawOverlays(ao, false);
    const CameraStage stage{cameraFrame, projMat, targets, opaqueColor, viewport, look, *shadow, gameTime, f[184]};
    if (kernels) encodeKernels(ticks, alpha, gameTime, encoder, &stage);
    if (opaqueEffects) drawOpaqueEffects(encoder, stage, stats);
  }
  drawOverlays(ao && !staged, fog);
  if (liquid && (!targets.scene || opaqueEffects)) {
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
    const auto pass = beginColor(encoder, targets.color, {}, {}, {}, {0, 0, 0, 1},
        PassKind::Restore, beginPass(PassKind::Restore, &stats.draws));
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, restoreBindings(targets.sceneRestore, targets.scene));
    pass.Draw(3);
    pass.End();
    ++stats.draws;
    endPass();
  }

  if (resources_.resolvedDepth && targets.scene && separateBlending && blendedDepthWrites &&
      (ssr || (effects & EffectDepth) || depthOfField.y > 0.f || motionReady))
    resolveDepth(encoder, targets, viewport, !first, stats);
  if (ssr) {
    captureSsr(encoder, targets, camera, viewport, cameraFrame, projMat, viewProjMat, stats);
  }
  const auto motion = motionReady ? encodeMotion(encoder, ticks, targets, camera, viewport, cameraFrame, jitter, stats) : wgpu::BindGroup{};
  const bool bloom = look.bloomEnabled && look.bloomIntensity > 0.f;
  if (!temporal && effectsScratch_.empty() && depthOfField.y <= 0.f && !motion) {
    if (bloom && targets.bloom.size() >= 2) {
      const size_t chain = targets.bloom.size() - 1;
      const size_t downEnd = chain / 2;
      for (size_t i = 0; i < chain; ++i)
        drawFullscreen(encoder, targets.bloom[i], output, stats,
            i == 0 ? PassKind::BloomExtract : i <= downEnd ? PassKind::BloomDown : PassKind::BloomUp);
    }
    if (!targets.bloom.empty())
      drawFullscreen(encoder, targets.bloom.back(), output, stats, PassKind::Composite, lut,
          first ? nullptr : &viewport);
  } else {
    const uint32_t graded = drawEffects(encoder, targets, output, viewport, !first, camera.target != 0, temporal,
        bloom, effects & EffectDisplay, gameTime, cameraFrame, projMat, depthOfField, look.motionBlur, motion, lut, *shadow, stats);
    if (temporal) {
      if (display) drawDisplayLayer(encoder, camera, targets, targets.effectTargets->sources[graded], viewport, retain, lighting, stats);
      drawTemporal(encoder, targets, camera, graded, output, viewport, cameraFrame, steadyProj, jitter,
          {0, look.grain.x, look.grain.y, gameTime}, !motion, !first, stats);
    }
  }
  for (const auto& mip : targets.mips) drawFullscreen(encoder, mip, output, stats, PassKind::Mip);
  if (display && !temporal) drawDisplayLayer(encoder, camera, targets, output, viewport, retain, lighting, stats);

  return encoder;
}

}
