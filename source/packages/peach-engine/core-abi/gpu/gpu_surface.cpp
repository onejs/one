#include "gpu_surface.h"

#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <list>
#include <unordered_map>
#include <vector>

#include "../../native/composite/frame_program.h"
#include "../../native/composite/layer_tree.h"
#include "../../native/composite/webgpu_procs.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkSurface.h"
#include "include/gpu/graphite/BackendTexture.h"
#include "include/gpu/graphite/Context.h"
#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/GraphiteTypes.h"
#include "include/gpu/graphite/Image.h"
#include "include/gpu/graphite/ImageProvider.h"
#include "include/gpu/graphite/Recorder.h"
#include "include/gpu/graphite/Recording.h"
#include "include/gpu/graphite/Surface.h"
#include "include/gpu/graphite/dawn/DawnBackendContext.h"
#include "include/gpu/graphite/dawn/DawnGraphiteTypes.h"
#include "src/gpu/graphite/RasterPathUtils.h"
#include "src/gpu/graphite/RasterTileKey.h"
#if !defined(__EMSCRIPTEN__)
#include "frame_thread.h"
#include "pipeline_key_cache.h"
#endif
#if defined(__APPLE__)
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkExecutor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"
#include "include/gpu/graphite/PrecompileContext.h"
#endif

using namespace peach_composite;

namespace peach_core_gpu {
namespace {

class ImageProvider final : public skgpu::graphite::ImageProvider {
  struct Entry {
    skgpu::graphite::RasterTileKey key;
    bool mipmapped;
    sk_sp<SkImage> image;
  };
  std::list<Entry> images;
  size_t bytes = 0;
  const size_t maxBytes;

 public:
  explicit ImageProvider(size_t maxBytes) : maxBytes(maxBytes) {}
  sk_sp<SkImage> findOrCreate(skgpu::graphite::Recorder* recorder, const SkImage* image,
      SkImage::RequiredProperties properties) override {
    if (image->isTextureBacked()) return SkImages::TextureFromImage(recorder, image, properties);
    const skgpu::graphite::RasterTileKey key(image);
    for (auto it = images.begin(); it != images.end(); ++it) {
      if (it->key == key && it->mipmapped == properties.fMipmapped) {
        images.splice(images.begin(), images, it);
        return images.front().image;
      }
    }
    auto texture = SkImages::TextureFromImage(recorder, image, properties);
    if (!texture) return nullptr;
    constexpr size_t maxEntries = 256;
    const size_t size = texture->textureSize();
    if (size > maxBytes) return texture;
    while (!images.empty() && (images.size() >= maxEntries || bytes + size > maxBytes)) {
      bytes -= images.back().image->textureSize();
      images.pop_back();
    }
    images.push_front({key, properties.fMipmapped, texture});
    bytes += size;
    return texture;
  }
  void clear() {
    images.clear();
    bytes = 0;
  }
};

const WebGpuProcs kProcs;

constexpr uint32_t kFrameBacking = 1;

Surface* gSubmitting = nullptr;

}  // namespace

struct Backing {
  wgpu::Texture texture;
  wgpu::TextureView view;
  sk_sp<SkSurface> canvas;
  int width = 0, height = 0;
  uint32_t propsFlags = ~0u;
  uint64_t generation = 0, composedGeneration = 0;
  // the host that composes elsewhere holds this texture (takeTransaction)
  bool handed = false;
};

struct Surface {
  wgpu::Device device;
  wgpu::Queue queue;
  WGPUTextureFormat format;
#if !defined(__EMSCRIPTEN__)
  std::unique_ptr<SkExecutor> executor;
  // between a submit and its finish the context, the program and the composed rows are this thread's
  FrameThread* thread = nullptr;
#endif
  std::unique_ptr<skgpu::graphite::Context> context;
  std::unique_ptr<skgpu::graphite::Recorder> recorder;
  sk_sp<ImageProvider> imageProvider;
  std::unordered_map<uint32_t, Backing> backings;
  bool pendingPaint = false;
  std::atomic_bool lost = false;
  // the last compose drew a still tree; another draws the same pixels until
  // pending holds a transaction
  bool still = false;
  // ops the ui owner has published and the render owner has not applied
  std::vector<double> pending;
  // set once a host takes transactions: what applyPending applied and the backings dropped since,
  // held for that host's render owner
  bool forwarding = false;
  std::vector<double> applied;
  std::vector<uint32_t> dropped;
  bool sized = false, scrollLoops = false;
  LayerTree tree;
  std::unique_ptr<FrameProgram<WebGpuProcs>> program;
  std::vector<Layer> rows;
  std::vector<uint32_t> rowBackings;
  std::vector<WGPUTextureView> views;
};

static void finish([[maybe_unused]] const Surface& s) {
#if !defined(__EMSCRIPTEN__)
  if (s.thread) s.thread->finish();
#endif
}

#if defined(__EMSCRIPTEN__)
void retire(Surface* surface) {
  if (surface->context) surface->context->checkAsyncWorkCompletion();
  if (surface->context && surface->context->hasUnfinishedGpuWork()) {
    surface->queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous,
        [surface](wgpu::QueueWorkDoneStatus, wgpu::StringView) { retire(surface); });
  } else {
    delete surface;
  }
}
#endif

void SurfaceDelete::operator()(Surface* surface) const {
  if (gSubmitting == surface) gSubmitting = nullptr;
#if defined(__EMSCRIPTEN__)
  retire(surface);
#else
  finish(*surface);
  delete surface;
#endif
}

static void makeDrawingContext(const wgpu::Device& device,
    std::unique_ptr<skgpu::graphite::Context>& context,
    std::unique_ptr<skgpu::graphite::Recorder>& recorder, size_t imageBytes,
    bool tessellatePaths, skgpu::graphite::ContextOptions options = {},
    sk_sp<ImageProvider>* imageProviderOut = nullptr) {
  skgpu::graphite::DawnBackendContext backend;
#if !defined(__EMSCRIPTEN__)
  backend.fInstance = device.GetAdapter().GetInstance();
#endif
  backend.fDevice = device;
  backend.fQueue = device.GetQueue();
  options.fRequireOrderedRecordings = true;
  // the browser binding's choice (canvaskit_bindings.cpp): one sample selects the
  // raster path atlas, so paths and clip masks draw with analytic coverage. a path
  // that moves or scales every frame re-rasterizes on the cpu each time, so a renderer
  // that replays such pictures tessellates large paths with msaa instead.
  options.fInternalMultisampleCount =
      tessellatePaths ? skgpu::graphite::SampleCount::k4 : skgpu::graphite::SampleCount::k1;
  if (tessellatePaths) options.fMinimumPathSizeForMSAA = 64;
  context = skgpu::graphite::ContextFactory::MakeDawn(backend, options);
  if (!context) return;
  skgpu::graphite::RecorderOptions recorderOptions;
  recorderOptions.fRequireOrderedRecordings = true;
  auto provider = sk_make_sp<ImageProvider>(imageBytes);
  recorderOptions.fImageProvider = provider;
  if (imageProviderOut) *imageProviderOut = std::move(provider);
  recorder = context->makeRecorder(recorderOptions);
}

SurfacePtr make(WGPUDevice device, WGPUTextureFormat format, [[maybe_unused]] PipelineKeyCache* pipelineKeys,
                [[maybe_unused]] FrameThread* thread) {
  if (!device || (format != WGPUTextureFormat_BGRA8Unorm && format != WGPUTextureFormat_RGBA8Unorm))
    return nullptr;
  SurfacePtr surface(new Surface);
  surface->device = wgpu::Device(device);
  surface->queue = surface->device.GetQueue();
  surface->format = format;
  skgpu::graphite::ContextOptions options;
#if !defined(__EMSCRIPTEN__)
  surface->thread = thread;
  if (pipelineKeys) {
    surface->executor = enablePipelineExecutor(options);
    pipelineKeys->observe(options);
  }
#endif
#if defined(__ANDROID__)
  constexpr size_t imageCacheBytes = 16 << 20;
  constexpr size_t budgetBytes = 32 << 20;
#else
  constexpr size_t imageCacheBytes = kImageCacheBytes;
#endif
  makeDrawingContext(surface->device, surface->context, surface->recorder, imageCacheBytes, false, options,
                     &surface->imageProvider);
  if (!surface->recorder) return nullptr;
#if defined(__ANDROID__)
  surface->context->setMaxBudgetedBytes(budgetBytes);
  surface->recorder->setMaxBudgetedBytes(budgetBytes);
#endif
#if !defined(__EMSCRIPTEN__)
  if (pipelineKeys) pipelineKeys->queue(*surface->context);
#endif
  surface->program = std::make_unique<FrameProgram<WebGpuProcs>>(kProcs, device, format);
  return surface;
}

void retain(Surface& s, uint32_t id) {
  if (s.backings.contains(id)) return;
  finish(s);
  s.backings.try_emplace(id);
  if (id != kFrameBacking)
    s.pending.insert(s.pending.end(), {kOpCreate, double(id), kBackingLayer, kOpParent, double(id), kRootLayer, -1});
}

SkSurface* begin(Surface& s, uint32_t id, int width, int height, const SkSurfaceProps& props) {
  retain(s, id);
  auto& b = s.backings.at(id);
  if (s.lost || width <= 0 || height <= 0) return nullptr;
  if (!b.canvas || width != b.width || height != b.height || props.flags() != b.propsFlags) {
    wgpu::TextureDescriptor descriptor;
    descriptor.size = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
    descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
    descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                       wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
    b.texture = s.device.CreateTexture(&descriptor);
    if (!b.texture) return nullptr;
    if (s.program && b.view) s.program->forget(b.view.Get());
    b.view = b.texture.CreateView();
    b.handed = false;
    b.canvas = SkSurfaces::WrapBackendTexture(
        s.recorder.get(), skgpu::graphite::BackendTextures::MakeDawn(b.texture.Get()),
        SkColorSpace::MakeSRGB(), &props);
    if (!b.canvas) return nullptr;
    b.width = width;
    b.height = height;
    b.propsFlags = props.flags();
    if (id == kFrameBacking) s.sized = false;
  }
  gSubmitting = &s;
  return b.canvas.get();
}

void publish(Surface& s, uint32_t id, bool painted) {
  if (gSubmitting == &s) gSubmitting = nullptr;
  if (!painted) return;
  s.pendingPaint = true;
  auto& b = s.backings.at(id);
  ++b.composedGeneration;
  const double w = b.width, h = b.height;
  if (id == kFrameBacking && !s.sized) {
    s.pending.insert(s.pending.end(), {kOpSurface, w, h, 0, kOpSetRange, kFrameLayer, kWidth, 2, w, h});
    s.sized = true;
  }
  s.pending.insert(s.pending.end(), {kOpSetRange, double(id), kWidth, 2, w, h,
      kOpContents, double(id), double(id), static_cast<double>(++b.generation), 0, 0, w, h});
}

void drop(Surface& s, uint32_t id) {
  const auto found = s.backings.find(id);
  if (found == s.backings.end()) return;
  finish(s);
  if (found->second.view) s.program->forget(found->second.view.Get());
  s.backings.erase(found);
  s.pending.insert(s.pending.end(), {kOpDestroy, double(id)});
  if (s.forwarding) s.dropped.push_back(id);
}

bool commit(Surface& s, const double* ops, size_t count) {
  if (!LayerTree::wellFormed(ops, count, kScrollViewport)) return false;
  s.pending.insert(s.pending.end(), ops, ops + count);
  return true;
}

void scrollViewport(Surface& s, uint32_t parent, double x, double y, double width, double height, bool create) {
  const double viewport = kScrollViewport, backing = kScrollBacking;
  if (create) s.pending.insert(s.pending.end(), {kOpCreate, viewport, kGroupLayer,
      kOpParent, viewport, double(parent), -1, kOpParent, backing, viewport, -1});
  if (create && s.scrollLoops) s.pending.insert(s.pending.end(), {kOpParent, double(kScrollWrap), viewport, -1});
  s.pending.insert(s.pending.end(), {
      kOpSetRange, viewport, kWidth, 2, width, height,
      kOpSetRange, viewport, kMatrix + 12, 2, x, y});
}

void moveScrollBacking(Surface& s, uint32_t parent, double x, double y) {
  s.pending.insert(s.pending.end(), {kOpSetRange, double(kScrollBacking), kMatrix + 12, 2, x, y});
  ++s.backings.at(parent).composedGeneration;
}

void placeScrollLoop(Surface& s, uint32_t parent, bool vertical, int start, double x, double y) {
  if (!std::exchange(s.scrollLoops, true)) s.pending.insert(s.pending.end(), {
      kOpCreate, double(kScrollWrap), kBackingLayer, kOpParent, double(kScrollWrap), kRootLayer, -1});
  const auto& b = s.backings.at(kScrollBacking);
  const double rest = (vertical ? b.height : b.width) - start;
  const auto place = [&](uint32_t id, double from, double length, double after) {
    const double width = vertical ? b.width : length, height = vertical ? length : b.height;
    s.pending.insert(s.pending.end(), {kOpSetRange, double(id), kWidth, 2, width, height,
        kOpContents, double(id), length > 0 ? double(kScrollBacking) : 0, double(b.generation),
        vertical ? 0 : from, vertical ? from : 0, width, height,
        kOpSetRange, double(id), kMatrix + 12, 2, x + (vertical ? 0 : after), y + (vertical ? after : 0)});
  };
  place(kScrollBacking, start, rest, 0);
  place(kScrollWrap, 0, start, rest);
  ++s.backings.at(parent).composedGeneration;
}

void dropScrollBacking(Surface& s, uint32_t parent) {
  drop(s, kScrollBacking);
  if (std::exchange(s.scrollLoops, false)) s.pending.insert(s.pending.end(), {kOpDestroy, double(kScrollWrap)});
  s.pending.insert(s.pending.end(), {kOpDestroy, double(kScrollViewport)});
  if (const auto found = s.backings.find(parent); found != s.backings.end())
    ++found->second.composedGeneration;
}

// the one consumer of pending: every compose path applies through it, so a forwarding host
// receives each op its tree applied exactly once
static bool applyPending(Surface& s) {
  if (s.pending.empty()) return true;
  if (!s.tree.apply(s.pending.data(), s.pending.size())) return false;
  if (s.forwarding) s.applied.insert(s.applied.end(), s.pending.begin(), s.pending.end());
  s.pending.clear();
  s.still = false;
  return true;
}

static void submitCoreFrame(Surface& s, WGPUTexture target, uint32_t width, uint32_t height) {
  s.views.clear();
  WGPUTexture single = nullptr;
  for (uint32_t id : s.rowBackings) {
    const auto found = s.backings.find(id);
    if (found != s.backings.end()) single = found->second.texture.Get();
    s.views.push_back(found == s.backings.end() ? nullptr : found->second.view.Get());
  }
  const auto encoder = s.device.CreateCommandEncoder();
  s.program->encode(encoder.Get(), target, width, height, s.rows, s.views, s.tree.materials(),
                    s.tree.content(), single);
  const auto commands = encoder.Finish();
  s.queue.Submit(1, &commands);
  s.program->afterSubmit();
}

bool compose(Surface& s, WGPUTexture target, double timeMs) {
  if (s.lost || !target) return false;
  if (!applyPending(s)) return false;
  const uint32_t w = s.tree.width(), h = s.tree.height();
  if (!w || wgpuTextureGetWidth(target) != w || wgpuTextureGetHeight(target) != h ||
      wgpuTextureGetFormat(target) != s.format)
    return false;
  const bool moving = s.tree.flatten(timeMs, s.rows, s.rowBackings);
  submitCoreFrame(s, target, w, h);
  s.still = !moving;
  return true;
}

// a forwarding host's render owner samples the tree's motion itself, so only new ops are due
bool composeDue(const Surface& s) {
  return !s.lost && (!s.pending.empty() || (!s.forwarding && !s.still));
}

bool takeTransaction(Surface& s, Transaction& out, bool full) {
  if (s.lost) return false;
  s.forwarding = true;
  if (!applyPending(s)) return false;
  out.ops.swap(s.applied);
  s.applied.clear();
  out.dropped.swap(s.dropped);
  s.dropped.clear();
  if (full) {
    out.ops.clear();
    out.dropped.clear();
    s.tree.snapshot(out.ops);
  }
  out.backings.clear();
  for (auto& [id, b] : s.backings) {
    if (!b.texture || (b.handed && !full)) continue;
    b.handed = true;
    out.backings.push_back({id, b.texture.Get()});
  }
  return true;
}

uint64_t contentGeneration(const Surface& s, uint32_t id) {
  const auto found = s.backings.find(id);
  return found == s.backings.end() ? 0 : found->second.composedGeneration;
}

static bool flattenContent(Surface& s, uint32_t id, double timeMs) {
  const auto found = s.backings.find(id);
  if (s.lost || found == s.backings.end() || !found->second.generation || !applyPending(s)) return false;
  s.tree.flatten(timeMs, s.rows, s.rowBackings, id);
  return true;
}

static bool drawContent(Surface& s, WGPUTexture target) {
  if (s.lost || !target) return false;
  const uint32_t width = wgpuTextureGetWidth(target), height = wgpuTextureGetHeight(target);
  if (wgpuTextureGetFormat(target) != s.format || !width || !height) return false;
  submitCoreFrame(s, target, width, height);
  return true;
}

bool composeContent(Surface& s, uint32_t id, WGPUTexture target, double timeMs) {
  return target && flattenContent(s, id, timeMs) && drawContent(s, target);
}

#if !defined(__EMSCRIPTEN__)
bool presentContent(Surface& s, uint32_t id, double timeMs, std::function<WGPUTexture()> target,
                    std::function<void()> presented) {
  if (!flattenContent(s, id, timeMs)) return false;
  s.thread->run([&s, target = std::move(target), presented = std::move(presented)] {
    if (drawContent(s, target())) presented();
  });
  return true;
}
#endif

struct ClientLayer {
  wgpu::Texture textures[2];
  sk_sp<SkImage> images[2];
  int shown = -1, acquired = -1;
};

void ClientLayerDelete::operator()(ClientLayer* layer) const { delete layer; }

WGPUTexture acquire(Surface& s, ClientLayerPtr& layer, uint32_t width, uint32_t height, bool opaque) {
  if (s.lost || !width || !height) return nullptr;
  if (!layer) layer.reset(new ClientLayer);
  auto& l = *layer;
  const int next = l.shown == 0 ? 1 : 0;
  auto& texture = l.textures[next];
  auto& image = l.images[next];
  if (!texture || texture.GetWidth() != width || texture.GetHeight() != height) {
    wgpu::TextureDescriptor descriptor;
    descriptor.size = {width, height, 1};
    descriptor.format = static_cast<wgpu::TextureFormat>(s.format);
    descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                       wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
    texture = s.device.CreateTexture(&descriptor);
    image.reset();
    if (!texture) return nullptr;
  }
  const SkAlphaType alpha = opaque ? kOpaque_SkAlphaType : kPremul_SkAlphaType;
  if (!image || image->alphaType() != alpha) {
    image = SkImages::WrapTexture(s.recorder.get(), skgpu::graphite::BackendTextures::MakeDawn(texture.Get()),
        s.format == WGPUTextureFormat_BGRA8Unorm ? kBGRA_8888_SkColorType : kRGBA_8888_SkColorType, alpha,
        SkColorSpace::MakeSRGB());
    if (!image) return nullptr;
  }
  l.acquired = next;
  return texture.Get();
}

bool present(ClientLayer& layer) {
  if (layer.acquired < 0) return false;
  layer.shown = layer.acquired;
  layer.acquired = -1;
  return true;
}

SkImage* front(const ClientLayer& layer) { return layer.shown < 0 ? nullptr : layer.images[layer.shown].get(); }

#if defined(__APPLE__)
using CssEffectRead = std::unique_ptr<const SkImage::AsyncReadResult>;

struct CssEffectRenderer {
  CssPipelineLearn learn = nullptr;
  std::unique_ptr<SkExecutor> executor;
  std::unique_ptr<skgpu::graphite::Context> context;
  std::unique_ptr<skgpu::graphite::Recorder> recorder;
  struct Pending {
    sk_sp<SkSurface> target;
    CssForegroundResult complete;
    std::shared_ptr<sk_sp<SkImage>> image;
  };
  std::vector<Pending> pending;
  size_t pendingBytes = 0;
  size_t budgetBytes = 0;
};

void CssEffectRendererDelete::operator()(CssEffectRenderer* renderer) const { delete renderer; }

CssEffectRendererPtr makeCssEffectRenderer(WGPUDevice device, const CssPipelineKey* keys,
                                          size_t count, CssPipelineLearn learn,
                                          const CssRendererOptions& rendererOptions) {
  if (!device) return nullptr;
  CssEffectRendererPtr renderer(new CssEffectRenderer);
  renderer->budgetBytes = rendererOptions.budgetBytes;
  skgpu::graphite::ContextOptions options;
  if (count) {
    // graphite promotes pipelines needed by a draw ahead of queued precompiles.
    renderer->executor = SkExecutor::MakeMultiListFIFOThreadPool(2, 3, false);
    options.fExecutor = renderer->executor.get();
  }
  renderer->learn = learn;
  options.fPipelineCallbackContext = renderer.get();
  // fPipelineCallback fires only on new serializable pipelines without allocating a label string on cache hits.
  options.fPipelineCallback = [](void* context, sk_sp<SkData> key) {
    if (key && key->size())
      static_cast<CssEffectRenderer*>(context)->learn({key->data(), key->size()});
  };
  makeDrawingContext(wgpu::Device(device), renderer->context, renderer->recorder,
      rendererOptions.imageBytes, rendererOptions.tessellatePaths, options);
  if (!renderer->recorder) return nullptr;
  renderer->context->setMaxBudgetedBytes(renderer->budgetBytes);
  renderer->recorder->setMaxBudgetedBytes(renderer->budgetBytes);
  if (count) {
    if (auto compiler = renderer->context->makePrecompileContext()) {
      for (size_t i = 0; i < count; ++i)
        compiler->precompile(SkData::MakeWithCopy(keys[i].bytes, keys[i].size));
    }
  }
  return renderer;
}

bool drawCssTarget(CssEffectRenderer& r, WGPUTexture texture, void* user,
                   void (*draw)(void*, SkSurface*)) {
  if (r.context->isDeviceLost()) return false;
  const auto target = SkSurfaces::WrapBackendTexture(
      r.recorder.get(), skgpu::graphite::BackendTextures::MakeDawn(texture),
      SkColorSpace::MakeSRGB(), nullptr);
  if (!target) return false;
  draw(user, target.get());
  auto recording = r.recorder->snap();
  return recording && r.context->insertRecording({recording.get()}) &&
      r.context->submit(skgpu::graphite::SyncToCpu::kNo);
}

static sk_sp<SkImage> copyCssEffect(const SkImageInfo& info, const CssEffectRead& result) {
  // skia's copying image factories abort the process when the allocation fails.
  SkBitmap pixels;
  if (!result || !pixels.tryAllocPixels(info) ||
      !SkPixmap(info, result->data(0), result->rowBytes(0)).readPixels(pixels.pixmap()))
    return nullptr;
  pixels.setImmutable();
  return pixels.asImage();
}

void warmCssForeground(CssEffectRenderer& r) {
  auto info = SkImageInfo::Make(192, 192, kRGBA_8888_SkColorType, kPremul_SkAlphaType,
                                SkColorSpace::MakeSRGB());
  auto target = SkSurfaces::RenderTarget(r.recorder.get(), info);
  if (!target) return;
  auto* canvas = target->getCanvas();
  canvas->clear(SK_ColorTRANSPARENT);
  SkPaint paint;
  paint.setAntiAlias(true);
  const SkPoint points[] = {{64, 64}, {128, 128}};
  const SkColor4f colors[] = {SkColors::kBlue, SkColors::kRed};
  const SkGradient gradient({{colors, 2}, {}, SkTileMode::kClamp, nullptr}, {});
  paint.setShader(SkShaders::LinearGradient(points, gradient, nullptr));
  for (float sigma : {2.f, 8.f, 32.f}) {
    paint.setImageFilter(SkImageFilters::Blur(sigma, sigma, nullptr));
    canvas->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(64, 64, 64, 64), 8, 8), paint);
  }
  paint.setImageFilter(SkImageFilters::DropShadow(2, 2, 4, 4, SK_ColorBLACK, nullptr));
  canvas->drawRect(SkRect::MakeXYWH(64, 64, 64, 64), paint);
  if (auto recording = r.recorder->snap(); recording && r.context->insertRecording({recording.get()}))
    r.context->submit(skgpu::graphite::SyncToCpu::kNo);
}

bool queueCssForeground(CssEffectRenderer& r, const SkImageInfo& info, void* user,
                        void (*draw)(void*, SkSurface*), CssForegroundResult complete) {
  constexpr size_t maxBatchBytes = 64 * (1 << 20);
  const size_t bytes = info.computeMinByteSize();
  if (bytes > maxBatchBytes - r.pendingBytes) return false;
  auto target = SkSurfaces::RenderTarget(r.recorder.get(), info);
  if (!target) return false;
  target->getCanvas()->clear(SK_ColorTRANSPARENT);
  draw(user, target.get());
  r.pending.push_back({std::move(target), std::move(complete), std::make_shared<sk_sp<SkImage>>()});
  r.pendingBytes += bytes;
  return true;
}

bool hasCssForegrounds(const CssEffectRenderer& r) { return !r.pending.empty(); }

bool renderCssForegrounds(CssEffectRenderer& r) {
  auto recording = r.recorder->snap();
  bool submitted = recording && r.context->insertRecording({recording.get()});
  if (submitted) {
    for (auto& pending : r.pending) {
      const SkImageInfo& info = pending.target->imageInfo();
      r.context->asyncRescaleAndReadPixels(pending.target.get(), info, info.bounds(),
          SkImage::RescaleGamma::kSrc, SkImage::RescaleMode::kNearest,
          [](void* owner, CssEffectRead result) {
            using Read = std::pair<SkImageInfo, std::shared_ptr<sk_sp<SkImage>>>;
            const std::unique_ptr<Read> read(static_cast<Read*>(owner));
            *read->second = copyCssEffect(read->first, result);
          }, new std::pair(info, pending.image));
    }
    // wait on the worker for the buffer maps as well as the metal command queue.
    submitted = r.context->submit(skgpu::graphite::SyncToCpu::kYes);
  }
  for (auto& pending : r.pending) pending.target.reset();
  // resetting the budget purges the released targets now instead of at the next batch.
  r.recorder->setMaxBudgetedBytes(r.budgetBytes);
  // a failed readback completes with no image and the renderer stays usable.
  return submitted && !r.context->isDeviceLost();
}

void finishCssForegrounds(CssEffectRenderer& r) {
  for (auto& pending : r.pending) {
    pending.complete(std::move(*pending.image));
  }
  r.pending.clear();
  r.pendingBytes = 0;
}
#endif

static void submitRecording(Surface& s, skgpu::graphite::Recording* recording) {
  if (s.context->isDeviceLost() || (recording && (!s.context->insertRecording({recording}) ||
      !s.context->submit(skgpu::graphite::SubmitInfo(skgpu::graphite::SyncToCpu::kNo)))))
    s.lost = true;
}

static int submit(Surface& s) {
  if (s.lost) return -1;
  std::shared_ptr<skgpu::graphite::Recording> recording = s.recorder->snap();
  const int approximate = skgpu::graphite::TakeApproximateWholeMaskDraws() > 0 ? 2 : 0;
#if !defined(__EMSCRIPTEN__)
  if (s.thread) s.thread->run([&s, recording] { submitRecording(s, recording.get()); });
  else
#endif
    submitRecording(s, recording.get());
  if (s.lost) return -1;
  s.pendingPaint = false;
  return 1 | approximate;
}

bool submitFrame(Surface& s) {
  return !s.pendingPaint || submit(s) >= 0;
}

void trim(Surface& s, bool full) {
  if (s.lost || !s.context || !s.recorder) return;
  finish(s);
  if (full) {
    if (s.imageProvider) s.imageProvider->clear();
    s.recorder->freeGpuResources();
    s.context->freeGpuResources();
  } else {
    s.context->performDeferredCleanup(std::chrono::seconds(1));
    s.recorder->performDeferredCleanup(std::chrono::seconds(1));
  }
}

}  // namespace peach_core_gpu

using peach_core_gpu::gSubmitting;

extern "C" int peach_frame_graphite_submit() {
  return gSubmitting ? peach_core_gpu::submit(*gSubmitting) : 0;
}

extern "C" int peach_frame_graphite_outstanding() {
  if (!gSubmitting) return 0;
  auto& s = *gSubmitting;
  peach_core_gpu::finish(s);
  s.context->checkAsyncWorkCompletion();
  if (s.context->isDeviceLost()) s.lost = true;
  return s.lost ? -1 : 0;
}
