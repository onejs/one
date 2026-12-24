#ifndef PEACH_GUEST

#include "one_layer_shader.h"
#if defined(PEACH_STANDALONE_CORE) && !defined(SK_GRAPHITE)
namespace peach::one_layer_shader {
bool hasAny() { return false; }
bool hasShader(int) { return false; }
SkSurface* beginContentCapture(int, double, double, double, int&) { return nullptr; }
void endContentCapture(int, const SkMatrix&, const SkRect&) {}
bool paint(SkCanvas*, int, double, double, double, double, const double[4], double, double,
           const std::function<sk_sp<SkShader>(const SkRect&)>&) {
  return false;
}
}  // namespace peach::one_layer_shader
#else
#include "../core/scene_record_types.h"
#include "surface_frame.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkSurface.h"

#if defined(SK_GRAPHITE)
#include "../composite/shader_pass.h"
#include <webgpu/webgpu.h>
#endif

namespace peach::one_layer_shader {

#if defined(SK_GRAPHITE)
extern "C" __attribute__((weak)) WGPUDevice peach_graphite_device() { return nullptr; }
extern "C" __attribute__((weak)) int peach_graphite_submit_detail(int*, int*) { return -1; }
extern "C" __attribute__((weak)) SkSurface* peach_graphite_make_texture_surface(
    WGPUTexture, int, int) {
  return nullptr;
}
extern "C" __attribute__((weak)) SkImage* peach_graphite_make_texture_image(
    WGPUTexture, int, int, int, int, void (*releaseProc)(void*), void* releaseCtx) {
  if (releaseProc) releaseProc(releaseCtx);
  return nullptr;
}
#endif

namespace {

constexpr bool validUniformSize(size_t size) {
  return size >= 32 && size <= 65536 && (size % 16) == 0;
}

struct ShaderBinding {
  uint32_t offset = 0;
  uint32_t components = 1;
  uint64_t value = 0;
  ShaderBinding* next = nullptr;
};

#if defined(SK_GRAPHITE)
constexpr int kMaxShaderTexDim = 4096;

void releaseWrappedTexture(void* ctx) {
  if (ctx) wgpuTextureRelease(static_cast<WGPUTexture>(ctx));
}

wgpu::Device acquireGraphiteDevice(WGPUDevice* outRaw = nullptr) {
  WGPUDevice raw = peach_graphite_device();
  if (outRaw) *outRaw = raw;
  if (!raw) return nullptr;
  wgpuDeviceAddRef(raw);
  return wgpu::Device::Acquire(raw);
}

struct GpuTarget {
  wgpu::Texture texture;
  sk_sp<SkSurface> surface;
  sk_sp<SkImage> image;
  int w = 0;
  int h = 0;

  void reset() {
    image.reset();
    surface.reset();
    texture = nullptr;
    w = h = 0;
  }
};

struct CachedPipeline {
  Sampling sampling = Sampling::None;
  size_t byteLength = 0;
  std::string wgsl;
  wgpu::RenderPipeline pipeline;
  wgpu::BindGroupLayout layout;
  CachedPipeline* next = nullptr;
};
#endif

struct ShaderEntry {
  void* core = nullptr;
  uint64_t surface = 0;
  uint64_t node = 0;
  int slot = -1;
  std::string wgsl;
  Sampling sampling = Sampling::None;
  size_t byteLength = 0;
  bool animated = false;
  double animationStartMs = -1.0;
  double lastFrameMs = 0.0;

  std::vector<float> uniforms;
  bool hasUniforms = false;
  ShaderBinding* bindings = nullptr;

  uint64_t contentNode = 0;
  int contentSlot = -1;
  bool effectActive = false;
  uint64_t effectActiveValue = 0;
  bool lastEffectActive = false;
  ShaderEntry* next = nullptr;

#if defined(SK_GRAPHITE)
  WGPUDevice boundDevice = nullptr;
  bool passReady = false;
  peach::gpu::ShaderPass pass;
  bool hasCapturedContent = false;
  SkMatrix contentToDevice;
  SkRect contentLocalRect = SkRect::MakeEmpty();

  GpuTarget output;
  GpuTarget content;
  GpuTarget backdrop;
#endif

  ~ShaderEntry() {
    for (ShaderBinding* b = bindings; b;) {
      ShaderBinding* nextBinding = b->next;
      delete b;
      b = nextBinding;
    }
  }
};

HostCallbacks g_host{};
ShaderEntry* g_shaders = nullptr;
#if defined(SK_GRAPHITE)
WGPUDevice g_cachedDevice = nullptr;
CachedPipeline* g_pipelineCache = nullptr;
int g_capturingContentSlot = -1;
#endif

int resolveSlot(uint64_t node) { return g_host.resolveSlot ? g_host.resolveSlot(node) : -1; }

ShaderEntry* findBySlot(int slot) {
  for (auto* e = g_shaders; e; e = e->next)
    if (e->slot == slot) return e;
  return nullptr;
}

ShaderEntry* findByNode(uint64_t node) {
  if (!node) return nullptr;
  for (auto* e = g_shaders; e; e = e->next)
    if (e->node == node) return e;
  return nullptr;
}

ShaderEntry* findByContentSlot(int contentSlot) {
  if (contentSlot < 0) return nullptr;
  for (auto* e = g_shaders; e; e = e->next)
    if (e->contentSlot == contentSlot) return e;
  return nullptr;
}

void invalidate(int slot, uint64_t surface) {
  if (slot >= 0 && g_host.invalidateSlot) g_host.invalidateSlot(slot);
  if (surface && g_host.requestFrame) g_host.requestFrame(surface);
}

bool isEffectActive(const ShaderEntry& entry) {
  if (entry.sampling != Sampling::Content || entry.contentSlot < 0) return false;
  if (entry.effectActiveValue != 0) {
    if (!g_host.readValue || !entry.core) return false;
    double vals[4]{};
    return g_host.readValue(entry.core, entry.effectActiveValue, vals) && vals[0] != 0.0;
  }
  return entry.effectActive;
}

bool patchBindings(ShaderEntry& entry) {
  if (!entry.bindings || !g_host.readValue || !entry.core) return false;
  bool changed = false;
  for (const auto* b = entry.bindings; b; b = b->next) {
    if (b->components > 4 || b->offset > entry.uniforms.size() ||
        b->components > entry.uniforms.size() - b->offset)
      continue;
    double vals[4]{};
    if (!g_host.readValue(entry.core, b->value, vals)) continue;
    for (uint32_t c = 0; c < b->components; ++c) {
      const float next = static_cast<float>(vals[c]);
      if (entry.uniforms[b->offset + c] != next) {
        entry.uniforms[b->offset + c] = next;
        changed = true;
      }
    }
  }
  return changed;
}

void detachContentTarget(ShaderEntry& entry) {
  const int prev = entry.contentSlot;
  entry.contentNode = 0;
  entry.contentSlot = -1;
#if defined(SK_GRAPHITE)
  entry.hasCapturedContent = false;
#endif
  if (prev >= 0 && !findByContentSlot(prev)) {
    peach_paint::setLayerShaderFrame(prev, findBySlot(prev) != nullptr);
  }
}

#if defined(SK_GRAPHITE)
void bindDevice(ShaderEntry& entry, WGPUDevice rawDev) {
  if (entry.boundDevice == rawDev) return;
  entry.output.reset();
  entry.content.reset();
  entry.backdrop.reset();
  entry.hasCapturedContent = false;
  entry.passReady = false;
  entry.boundDevice = rawDev;
}

sk_sp<SkImage> wrapTextureImage(const wgpu::Texture& texture, int w, int h) {
  if (!texture) return nullptr;
  WGPUTexture raw = texture.Get();
  wgpuTextureAddRef(raw);
  return sk_sp<SkImage>(peach_graphite_make_texture_image(
      raw, static_cast<int>(WGPUTextureFormat_RGBA8Unorm), w, h, 0, releaseWrappedTexture, raw));
}

bool ensureTarget(ShaderEntry& entry, GpuTarget& target, const wgpu::Device& device,
                  WGPUDevice rawDev, int w, int h, wgpu::TextureUsage usage, bool wantSurface,
                  bool wantImage) {
  if (w <= 0 || h <= 0 || w > kMaxShaderTexDim || h > kMaxShaderTexDim) return false;
  bindDevice(entry, rawDev);
  if (target.texture && target.w == w && target.h == h && (!wantSurface || target.surface) &&
      (!wantImage || target.image)) {
    return true;
  }
  target.reset();
  wgpu::TextureDescriptor desc;
  desc.dimension = wgpu::TextureDimension::e2D;
  desc.size = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
  desc.format = wgpu::TextureFormat::RGBA8Unorm;
  desc.mipLevelCount = 1;
  desc.sampleCount = 1;
  desc.usage = usage;
  target.texture = device.CreateTexture(&desc);
  if (!target.texture) return false;
  if (wantSurface) {
    target.surface = sk_sp<SkSurface>(peach_graphite_make_texture_surface(target.texture.Get(), w, h));
    if (!target.surface) {
      target.reset();
      return false;
    }
  }
  if (wantImage) {
    target.image = wrapTextureImage(target.texture, w, h);
    if (!target.image) {
      target.reset();
      return false;
    }
  }
  target.w = w;
  target.h = h;
  return true;
}

const CachedPipeline* compileOrFindPipeline(const wgpu::Device& device, WGPUDevice rawDev,
                                            std::string_view wgsl, Sampling sampling,
                                            size_t byteLength) {
  if (g_cachedDevice != rawDev) {
    for (CachedPipeline* c = g_pipelineCache; c;) {
      CachedPipeline* next = c->next;
      delete c;
      c = next;
    }
    g_pipelineCache = nullptr;
    g_cachedDevice = rawDev;
  }
  for (const auto* cached = g_pipelineCache; cached; cached = cached->next) {
    if (cached->sampling == sampling && cached->byteLength == byteLength && cached->wgsl == wgsl) {
      return cached;
    }
  }
  std::string code(wgsl);
  peach::gpu::ShaderPass compiled;
  compiled.configure(device, code.c_str(), sampling != Sampling::None, byteLength,
                     wgpu::TextureFormat::RGBA8Unorm, false, nullptr,
                     sampling == Sampling::Content);
  if (!compiled.pipeline || !compiled.layout) return nullptr;
  auto* item = new CachedPipeline{sampling, byteLength, std::move(code),
                                  std::move(compiled.pipeline), std::move(compiled.layout),
                                  g_pipelineCache};
  g_pipelineCache = item;
  return item;
}

bool ensurePass(ShaderEntry& entry, const wgpu::Device& device, WGPUDevice rawDev) {
  if (entry.wgsl.empty() || !validUniformSize(entry.byteLength)) return false;
  bindDevice(entry, rawDev);
  if (entry.passReady && entry.pass.pipeline && entry.pass.uniforms) return true;
  const CachedPipeline* cached =
      compileOrFindPipeline(device, rawDev, entry.wgsl, entry.sampling, entry.byteLength);
  if (!cached) return false;
  entry.pass.configureWithPipeline(device, cached->pipeline, cached->layout, entry.byteLength,
                                   entry.sampling != Sampling::None, false,
                                   entry.sampling == Sampling::Content);
  if (!entry.pass.pipeline || !entry.pass.uniforms) return false;
  entry.passReady = true;
  return true;
}
#endif

}  // namespace

void setHostCallbacks(const HostCallbacks& callbacks) { g_host = callbacks; }

bool configure(void* core, uint64_t surface, uint64_t node, std::string_view wgsl,
               Sampling sampling, size_t byteLength, bool animated) {
  if (wgsl.empty() || !validUniformSize(byteLength)) return false;
  if (node == 0) {
#if defined(SK_GRAPHITE)
    WGPUDevice rawDev = nullptr;
    if (const wgpu::Device device = acquireGraphiteDevice(&rawDev)) {
      return compileOrFindPipeline(device, rawDev, wgsl, sampling, byteLength) != nullptr;
    }
#endif
    return true;
  }

  const int slot = resolveSlot(node);
  if (slot < 0) return false;

  retireSlot(slot);
  auto* entry = new ShaderEntry();
  entry->core = core;
  entry->surface = surface;
  entry->node = node;
  entry->slot = slot;
  entry->wgsl.assign(wgsl.data(), wgsl.size());
  entry->sampling = sampling;
  entry->byteLength = byteLength;
  entry->animated = animated;
  entry->uniforms.assign(byteLength / sizeof(float), 0.0f);
  if (entry->uniforms.size() >= 4) entry->uniforms[2] = entry->uniforms[3] = -1.0f;
  entry->next = g_shaders;
  g_shaders = entry;

  peach_paint::setLayerShaderFrame(slot, true);
  invalidate(slot, surface);
  return true;
}

void setAnimated(uint64_t node, bool active) {
  auto* entry = findByNode(node);
  if (!entry || entry->animated == active) return;
  entry->animated = active;
  if (active) entry->animationStartMs = -1.0;
  invalidate(entry->slot, entry->surface);
}

bool writeUniforms(uint64_t node, const void* bytes, size_t size) {
  auto* entry = findByNode(node);
  if (!entry || !bytes || size != entry->byteLength) return false;
  const size_t count = size / sizeof(float);
  if (!entry->hasUniforms || entry->uniforms.size() != count ||
      std::memcmp(entry->uniforms.data(), bytes, size) != 0) {
    entry->uniforms.resize(count);
    std::memcpy(entry->uniforms.data(), bytes, size);
    entry->hasUniforms = true;
    patchBindings(*entry);
    invalidate(entry->slot, entry->surface);
  }
  return true;
}

bool bindValue(uint64_t node, uint32_t offset, uint64_t value, uint32_t components) {
  auto* entry = findByNode(node);
  if (!entry || components < 1 || components > 4 ||
      static_cast<uint64_t>(offset) + components > entry->uniforms.size()) {
    return false;
  }
  for (ShaderBinding** link = &entry->bindings; *link;) {
    if ((*link)->offset == offset) {
      ShaderBinding* dead = *link;
      *link = dead->next;
      delete dead;
    } else {
      link = &(*link)->next;
    }
  }
  if (value != 0) {
    entry->bindings = new ShaderBinding{offset, components, value, entry->bindings};
    if (patchBindings(*entry)) invalidate(entry->slot, entry->surface);
  }
  return true;
}

bool setEffect(uint64_t node, uint64_t contentNode, bool /*prepare*/, bool active,
               uint64_t activeValue, bool /*automatic*/) {
  auto* entry = findByNode(node);
  if (!entry || entry->sampling != Sampling::Content || !contentNode) return false;
  const int contentSlot = resolveSlot(contentNode);
  if (contentSlot < 0) return false;

  if (entry->contentSlot != contentSlot) {
    detachContentTarget(*entry);
    entry->contentNode = contentNode;
    entry->contentSlot = contentSlot;
  }
  entry->effectActive = active;
  entry->effectActiveValue = activeValue;
  entry->lastEffectActive = isEffectActive(*entry);
  peach_paint::setLayerShaderFrame(contentSlot,
                                   entry->lastEffectActive || findBySlot(contentSlot) != nullptr);
  invalidate(contentSlot, entry->surface);
  invalidate(entry->slot, entry->surface);
  return true;
}

std::vector<uint8_t> pack(int slot) {
  auto* entry = findBySlot(slot);
  if (!entry || entry->wgsl.empty() || !validUniformSize(entry->byteLength)) return {};

  patchBindings(*entry);
  peach_scene_layer_shader_record header{};
  header.contentNode = entry->sampling == Sampling::Content ? entry->contentNode : 0;
  header.sampling = static_cast<uint32_t>(entry->sampling);
  header.flags = (entry->animated ? 1u : 0u) | (isEffectActive(*entry) ? 2u : 0u);
  header.wgslBytes = static_cast<uint32_t>(entry->wgsl.size());
  header.uniformBytes = static_cast<uint32_t>(entry->byteLength);

  std::vector<uint8_t> out(sizeof(header) + entry->wgsl.size() + entry->byteLength);
  std::memcpy(out.data(), &header, sizeof(header));
  std::memcpy(out.data() + sizeof(header), entry->wgsl.data(), entry->wgsl.size());
  if (entry->uniforms.size() * sizeof(float) >= entry->byteLength) {
    std::memcpy(out.data() + sizeof(header) + entry->wgsl.size(), entry->uniforms.data(),
                entry->byteLength);
  }
  return out;
}

void receive(int slot, const uint8_t* bytes, size_t length, int (*resolveNode)(uint64_t),
             int& outOldContentSlot, int& outNewContentSlot) {
  outOldContentSlot = outNewContentSlot = -1;
  if (slot < 0) return;
  if (!bytes || length == 0) {
    if (auto* existing = findBySlot(slot)) outOldContentSlot = existing->contentSlot;
    retireSlot(slot);
    return;
  }
  if (length < sizeof(peach_scene_layer_shader_record)) return;
  peach_scene_layer_shader_record header{};
  std::memcpy(&header, bytes, sizeof(header));
  if (header.sampling > 2 || !header.wgslBytes || !validUniformSize(header.uniformBytes) ||
      size_t(header.wgslBytes) > length - sizeof(header) ||
      size_t(header.uniformBytes) > length - sizeof(header) - size_t(header.wgslBytes)) {
    return;
  }

  const std::string_view wgsl(reinterpret_cast<const char*>(bytes + sizeof(header)),
                              header.wgslBytes);
  const uint8_t* uniformBytes = bytes + sizeof(header) + header.wgslBytes;
  const Sampling sampling = static_cast<Sampling>(header.sampling);

  ShaderEntry* existing = findBySlot(slot);
  if (!existing) {
    existing = new ShaderEntry();
    existing->slot = slot;
    existing->next = g_shaders;
    g_shaders = existing;
  }
  auto& entry = *existing;
  outOldContentSlot = entry.contentSlot;
  if (entry.wgsl != wgsl || entry.sampling != sampling || entry.byteLength != header.uniformBytes) {
    entry.wgsl.assign(wgsl.data(), wgsl.size());
    entry.sampling = sampling;
    entry.byteLength = header.uniformBytes;
#if defined(SK_GRAPHITE)
    entry.passReady = false;
    entry.pass = {};
#endif
  }

  const bool wasAnimated = entry.animated;
  entry.animated = (header.flags & 1u) != 0;
  if (entry.animated && !wasAnimated) entry.animationStartMs = -1.0;
  entry.effectActive = (header.flags & 2u) != 0;
  entry.effectActiveValue = 0;

  entry.uniforms.resize(header.uniformBytes / sizeof(float));
  std::memcpy(entry.uniforms.data(), uniformBytes, header.uniformBytes);
  entry.hasUniforms = true;

  const int newContentSlot = (sampling == Sampling::Content && header.contentNode && resolveNode)
                                 ? resolveNode(header.contentNode)
                                 : -1;
  if (entry.contentSlot != newContentSlot) {
    detachContentTarget(entry);
    if (newContentSlot >= 0) {
      entry.contentNode = header.contentNode;
      entry.contentSlot = newContentSlot;
    }
  }
  outNewContentSlot = entry.contentSlot;
  peach_paint::setLayerShaderFrame(slot, true);
  if (entry.contentSlot >= 0) {
    peach_paint::setLayerShaderFrame(entry.contentSlot,
                                     entry.effectActive || findBySlot(entry.contentSlot) != nullptr);
  }
}

void onFrame(uint64_t surface, double timeMs) {
  for (auto* ptr = g_shaders; ptr; ptr = ptr->next) {
    auto& entry = *ptr;
    if (entry.surface != surface) continue;
    entry.lastFrameMs = timeMs;
    bool dirty = patchBindings(entry);
    if (entry.sampling == Sampling::Content && entry.contentSlot >= 0) {
      const bool nowActive = isEffectActive(entry);
      if (nowActive != entry.lastEffectActive) {
        entry.lastEffectActive = nowActive;
        peach_paint::setLayerShaderFrame(entry.contentSlot,
                                         nowActive || findBySlot(entry.contentSlot) != nullptr);
        invalidate(entry.contentSlot, entry.surface);
        dirty = true;
      } else if (nowActive && dirty) {
        invalidate(entry.contentSlot, entry.surface);
      }
    }
    if (dirty && g_host.invalidateSlot) g_host.invalidateSlot(entry.slot);
  }
}

bool hasAnimated(uint64_t surface) {
  for (const auto* ptr = g_shaders; ptr; ptr = ptr->next) {
    if (ptr->surface == surface && (ptr->bindings || ptr->effectActiveValue != 0)) return true;
  }
  return false;
}

void retireNode(uint64_t node) {
  if (auto* entry = findByNode(node)) retireSlot(entry->slot);
}

void retireSlot(int slot) {
  if (slot < 0) return;
  for (auto* ptr = g_shaders; ptr; ptr = ptr->next) {
    if (ptr->contentSlot == slot) {
      ptr->contentSlot = -1;
      ptr->contentNode = 0;
#if defined(SK_GRAPHITE)
      ptr->hasCapturedContent = false;
#endif
    }
  }
  for (ShaderEntry** link = &g_shaders; *link; link = &(*link)->next) {
    if ((*link)->slot != slot) continue;
    ShaderEntry* dead = *link;
    *link = dead->next;
    detachContentTarget(*dead);
    delete dead;
    break;
  }
  peach_paint::setLayerShaderFrame(slot, false);
}

void destroySurface(uint64_t surface) {
  for (ShaderEntry** link = &g_shaders; *link;) {
    if ((*link)->surface == surface) {
      if ((*link)->slot >= 0) {
        retireSlot((*link)->slot);
      } else {
        ShaderEntry* dead = *link;
        *link = dead->next;
        detachContentTarget(*dead);
        delete dead;
      }
    } else {
      link = &(*link)->next;
    }
  }
}

void reset() {
  for (ShaderEntry* e = g_shaders; e;) {
    ShaderEntry* next = e->next;
    delete e;
    e = next;
  }
  g_shaders = nullptr;
#if defined(SK_GRAPHITE)
  g_capturingContentSlot = -1;
#endif
  peach_paint::clearLayerShaderFrames();
}

bool hasAny() { return g_shaders != nullptr; }

bool hasShader(int slot) { return findBySlot(slot) != nullptr; }

#if defined(SK_GRAPHITE)

SkSurface* beginContentCapture(int contentSlot, double w, double h, double dpr,
                               int& outShaderSlot) {
  if (g_capturingContentSlot == contentSlot || !std::isfinite(w) || !std::isfinite(h) ||
      w <= 0 || h <= 0)
    return nullptr;
  auto* entry = findByContentSlot(contentSlot);
  if (!entry || !isEffectActive(*entry)) return nullptr;
  const double scale = std::isfinite(dpr) && dpr > 0.0 ? dpr : 1.0;
  const double scaledW = std::ceil(w * scale);
  const double scaledH = std::ceil(h * scale);
  if (!std::isfinite(scaledW) || !std::isfinite(scaledH) || scaledW > kMaxShaderTexDim ||
      scaledH > kMaxShaderTexDim)
    return nullptr;
  const int pw = std::max(1, static_cast<int>(scaledW));
  const int ph = std::max(1, static_cast<int>(scaledH));

  WGPUDevice rawDev = nullptr;
  const wgpu::Device device = acquireGraphiteDevice(&rawDev);
  const auto usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                     wgpu::TextureUsage::CopySrc;
  if (!device || !ensureTarget(*entry, entry->content, device, rawDev, pw, ph, usage, true, false)) {
    return nullptr;
  }
  g_capturingContentSlot = contentSlot;
  outShaderSlot = entry->slot;
  return entry->content.surface.get();
}

void endContentCapture(int shaderSlot, const SkMatrix& contentToDevice,
                       const SkRect& contentLocalRect) {
  g_capturingContentSlot = -1;
  if (auto* entry = findBySlot(shaderSlot)) {
    entry->contentToDevice = contentToDevice;
    entry->contentLocalRect = contentLocalRect;
    entry->hasCapturedContent = true;
    peach_graphite_submit_detail(nullptr, nullptr);
  }
}

bool paint(SkCanvas* canvas, int slot, double x, double y, double w, double h,
           const double radii[4], double dpr, double frameMs,
           const std::function<sk_sp<SkShader>(const SkRect&)>& captureBackdrop) {
  auto* entry = findBySlot(slot);
  if (!entry || !canvas || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
      !std::isfinite(h) || w <= 0 || h <= 0)
    return false;
  if (entry->sampling == Sampling::Content && !isEffectActive(*entry)) return false;

  WGPUDevice rawDev = nullptr;
  const wgpu::Device device = acquireGraphiteDevice(&rawDev);
  if (!device || !ensurePass(*entry, device, rawDev)) return false;

  const double scaleD = std::isfinite(dpr) && dpr > 0.0 ? dpr : 1.0;
  const double scaledW = std::round(w * scaleD);
  const double scaledH = std::round(h * scaleD);
  if (!std::isfinite(scaledW) || !std::isfinite(scaledH) || scaledW > kMaxShaderTexDim ||
      scaledH > kMaxShaderTexDim)
    return false;
  const float scale = static_cast<float>(scaleD);
  const int pw = std::max(1, static_cast<int>(scaledW));
  const int ph = std::max(1, static_cast<int>(scaledH));
  const auto outUsage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                        wgpu::TextureUsage::CopySrc;
  if (!ensureTarget(*entry, entry->output, device, rawDev, pw, ph, outUsage, false, true)) {
    return false;
  }

  patchBindings(*entry);
  if (entry->animated) {
    const double nowMs = std::isfinite(frameMs) && frameMs > 0.0 ? frameMs : entry->lastFrameMs;
    if (entry->animationStartMs < 0.0) entry->animationStartMs = nowMs;
    if (entry->uniforms.size() > 4) {
      entry->uniforms[4] = static_cast<float>((nowMs - entry->animationStartMs) * 0.001);
    }
  }
  if (entry->uniforms.size() >= 2) {
    entry->uniforms[0] = static_cast<float>(pw);
    entry->uniforms[1] = static_cast<float>(ph);
  }

  const SkRect boxRect = SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                                          static_cast<float>(w), static_cast<float>(h));
  SkRect inTarget = boxRect;
  if (entry->sampling == Sampling::Content && !entry->contentLocalRect.isEmpty()) {
    float contentUv[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    SkMatrix deviceToShader;
    if (canvas->getTotalMatrix().invert(&deviceToShader)) {
      inTarget = SkMatrix::Concat(deviceToShader, entry->contentToDevice).mapRect(entry->contentLocalRect);
      contentUv[0] = static_cast<float>((inTarget.x() - x) / w);
      contentUv[1] = static_cast<float>((inTarget.y() - y) / h);
      contentUv[2] = static_cast<float>(inTarget.width() / w);
      contentUv[3] = static_cast<float>(inTarget.height() / h);
    }
    if (entry->uniforms.size() >= 12) std::memcpy(&entry->uniforms[8], contentUv, sizeof(contentUv));
  }

  wgpu::TextureView inputView;
  const bool needBackdrop = entry->sampling == Sampling::Backdrop;
  bool needReblit = false;
  if (entry->sampling == Sampling::Content) {
    if (!entry->hasCapturedContent || !entry->content.texture) return false;
    const bool directMatch = entry->content.w == pw && entry->content.h == ph &&
                             std::abs(inTarget.x() - static_cast<float>(x)) < 0.5f &&
                             std::abs(inTarget.y() - static_cast<float>(y)) < 0.5f &&
                             std::abs(inTarget.width() - static_cast<float>(w)) < 0.5f &&
                             std::abs(inTarget.height() - static_cast<float>(h)) < 0.5f;
    if (directMatch) inputView = entry->content.texture.CreateView();
    else needReblit = true;
  }
  if (needBackdrop || needReblit) {
    const auto bgUsage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                         wgpu::TextureUsage::CopyDst;
    if (!ensureTarget(*entry, entry->backdrop, device, rawDev, pw, ph, bgUsage, true, false)) {
      return false;
    }
    SkCanvas* bgCanvas = entry->backdrop.surface->getCanvas();
    bgCanvas->clear(SK_ColorTRANSPARENT);
    if (needBackdrop && captureBackdrop) {
      if (auto backdropShader = captureBackdrop(boxRect)) {
        bgCanvas->save();
        bgCanvas->scale(scale, scale);
        bgCanvas->translate(static_cast<float>(-x), static_cast<float>(-y));
        SkPaint bgPaint;
        bgPaint.setShader(std::move(backdropShader));
        bgCanvas->drawRect(boxRect, bgPaint);
        bgCanvas->restore();
      }
    } else if (needReblit) {
      if (!entry->content.image) {
        entry->content.image =
            wrapTextureImage(entry->content.texture, entry->content.w, entry->content.h);
      }
      if (entry->content.image) {
        const SkRect dst = SkRect::MakeXYWH((inTarget.x() - static_cast<float>(x)) * scale,
                                            (inTarget.y() - static_cast<float>(y)) * scale,
                                            inTarget.width() * scale, inTarget.height() * scale);
        bgCanvas->drawImageRect(entry->content.image, dst, SkSamplingOptions(SkFilterMode::kLinear));
      }
    }
    peach_graphite_submit_detail(nullptr, nullptr);
    inputView = entry->backdrop.texture.CreateView();
  }

  entry->pass.write(device, entry->uniforms.data(), entry->byteLength);
  entry->pass.render(device, entry->output.texture, inputView);

  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setBlendMode(SkBlendMode::kSrcOver);
  const auto safeRadius = [](double r) { return std::isfinite(r) && r > 0 ? static_cast<float>(r) : 0.0f; };
  const float r0 = radii ? safeRadius(radii[0]) : 0.0f;
  const float r1 = radii ? safeRadius(radii[1]) : 0.0f;
  const float r2 = radii ? safeRadius(radii[2]) : 0.0f;
  const float r3 = radii ? safeRadius(radii[3]) : 0.0f;
  const bool clipped = r0 > 0 || r1 > 0 || r2 > 0 || r3 > 0;
  if (clipped) {
    canvas->save();
    const SkVector corners[4] = {{r0, r0}, {r1, r1}, {r2, r2}, {r3, r3}};
    SkRRect rrect;
    rrect.setRectRadii(boxRect, corners);
    canvas->clipRRect(rrect, true);
  }
  canvas->drawImageRect(entry->output.image, boxRect, SkSamplingOptions(SkFilterMode::kLinear),
                        &paint);
  if (clipped) canvas->restore();
  return entry->animated;
}

#else  // !SK_GRAPHITE

SkSurface* beginContentCapture(int, double, double, double, int&) { return nullptr; }
void endContentCapture(int, const SkMatrix&, const SkRect&) {}
bool paint(SkCanvas*, int, double, double, double, double, const double[4], double, double,
           const std::function<sk_sp<SkShader>(const SkRect&)>&) {
  return false;
}

#endif  // SK_GRAPHITE

}  // namespace peach::one_layer_shader

#endif  // PEACH_STANDALONE_CORE && !SK_GRAPHITE
#endif  // PEACH_GUEST
