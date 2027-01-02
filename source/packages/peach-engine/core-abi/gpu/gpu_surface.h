#ifndef PEACH_CORE_GPU_SURFACE_H_
#define PEACH_CORE_GPU_SURFACE_H_

#include "../peach_core_gpu.h"

#include <memory>
#include <functional>
#include <cstdint>
#include <cstddef>
#include <utility>
#include <vector>

#include "../../native/core/peach_core.h"

class SkImage;
class SkImageInfo;
class SkMatrix;
class SkSurface;
class SkSurfaceProps;
struct SkRect;
template <typename T> class sk_sp;

// a core surface's gpu half (peach_core_gpu.h): graphite records each frame
// into the surface's backing, the frame publishes a layer_tree.h transaction,
// and compose draws the retained tree with frame_program.h into the host's
// target. the ui owner publishes painted backings and submits their shared
// recording at the end of the frame. the render owner calls compose.
namespace peach_core_gpu {

struct Surface;
class FrameThread;
class PipelineKeyCache;
peach_status attach(peach_core* core, peach_surface surface, WGPUDevice device,
    WGPUTextureFormat format, PipelineKeyCache* pipelineKeys, bool contentOnly = false,
    bool compositedHostScroll = false, FrameThread* thread = nullptr);
void trim(peach_core* core, peach_surface surface, bool full);
struct SurfaceDelete {
  void operator()(Surface* surface) const;
};
using SurfacePtr = std::unique_ptr<Surface, SurfaceDelete>;

// the texture bytes a recorder keeps for raster images it has uploaded, reused while the same image draws again
inline constexpr size_t kImageCacheBytes = 64 << 20;

// null when the device cannot host graphite
// with a thread, frames are submitted there, and its owner finishes it before the next frame paints
SurfacePtr make(WGPUDevice device, WGPUTextureFormat format, PipelineKeyCache* pipelineKeys, FrameThread* thread);
// the canvas surface the frame paints, width by height pixels; null on failure
SkSurface* begin(Surface& surface, uint32_t backing, int width, int height, const SkSurfaceProps& props);
// the painted frame becomes the frame layer's contents in the next transaction
void publish(Surface& surface, uint32_t backing, bool painted);
bool submitFrame(Surface& surface);
void trim(Surface& surface, bool full);
void retain(Surface& surface, uint32_t backing);
void drop(Surface& surface, uint32_t backing);
bool commit(Surface& surface, const double* ops, size_t count);
void scrollViewport(Surface& surface, uint32_t parent, double x, double y, double width, double height, bool create);
void moveScrollBacking(Surface& surface, uint32_t parent, double x, double y);
// shows the scroll backing as a loop that begins at start px, there at x and y
void placeScrollLoop(Surface& surface, uint32_t parent, bool vertical, int start, double x, double y);
void dropScrollBacking(Surface& surface, uint32_t parent);
inline constexpr uint32_t kScrollBacking = UINT32_MAX - 1;
inline constexpr uint32_t kScrollViewport = kScrollBacking - 1;
// what a looping backing shows from its start again, below the painter's scroll foreground
inline constexpr uint32_t kScrollWrap = kScrollViewport - 2;
// true when a compose would draw something the last one did not: published
// transactions, motion still running at the last compose, or no compose yet. once a host takes
// transactions, only published ones: its render owner runs the motion
bool composeDue(const Surface& surface);
// false when the device is lost or the target does not match the surface
bool compose(Surface& surface, WGPUTexture target, double timeMs);
// what compose would apply, for a host whose render owner composes elsewhere: the ops, each
// backing whose texture it has not seen (borrowed, valid until that backing drops or resizes)
// and the backings dropped since. false when the device is lost or the ops are malformed
struct Transaction {
  std::vector<double> ops;
  std::vector<std::pair<uint32_t, WGPUTexture>> backings;
  std::vector<uint32_t> dropped;
};
// full: the whole tree and every backing, for a render owner that starts its tree over
bool takeTransaction(Surface& surface, Transaction& out, bool full);
bool composeContent(Surface& surface, uint32_t backing, WGPUTexture target, double timeMs);
// composeContent on the surface's thread, into the target asked for there. presented runs once it has drawn
bool presentContent(peach_core* core, peach_surface surface, uint32_t backing,
    std::function<WGPUTexture()> target, std::function<void()> presented);
bool presentContent(Surface& surface, uint32_t backing, double timeMs,
    std::function<WGPUTexture()> target, std::function<void()> presented);
// gives the backing room around its box for the box's own shadow. returns the room on each side, in points
int fitContentShadow(peach_core* core, peach_surface surface, uint32_t backing);
// moves each time the backing publishes a painted frame; zero before the first
uint64_t contentGeneration(const Surface& surface, uint32_t backing);

// an image node's gpu layer (peach_gpu_layer_acquire): two textures on the
// surface's device, so frames sample the presented one while the client draws
// the other
struct ClientLayer;
struct ClientLayerDelete {
  void operator()(ClientLayer* layer) const;
};
using ClientLayerPtr = std::unique_ptr<ClientLayer, ClientLayerDelete>;

// the texture the client draws next, width by height pixels in the surface's
// format, making the layer when it is null; null when the device is lost
WGPUTexture acquire(Surface& surface, ClientLayerPtr& layer, uint32_t width, uint32_t height, bool opaque);
// the texture acquired last becomes the one frames draw; false when nothing
// was acquired since the last present
bool present(ClientLayer& layer);
// the presented texture as a graphite image, null before the first present
SkImage* front(const ClientLayer& layer);

#if defined(__APPLE__)
struct CssEffectRenderer;
struct CssEffectRendererDelete {
  void operator()(CssEffectRenderer* renderer) const;
};
using CssEffectRendererPtr = std::unique_ptr<CssEffectRenderer, CssEffectRendererDelete>;
struct CssPipelineKey {
  const void* bytes;
  size_t size;
};
using CssPipelineLearn = void (*)(CssPipelineKey);
// what a css effect renderer keeps between frames and how it draws paths
struct CssRendererOptions {
  size_t imageBytes = kImageCacheBytes;
  // graphite's cache limit, enforced after foreground batches so idle effects hold little memory;
  // textures and buffers reused from frame to frame stay only while the cache fits in it
  size_t budgetBytes = 32 << 20;
  // large paths tessellate with msaa instead of rasterizing into the cpu path atlas
  bool tessellatePaths = false;
};
CssEffectRendererPtr makeCssEffectRenderer(WGPUDevice device, const CssPipelineKey* keys,
                                          size_t count, CssPipelineLearn learn,
                                          const CssRendererOptions& options);
bool drawCssTarget(CssEffectRenderer& renderer, WGPUTexture texture, void* user,
                   void (*draw)(void*, SkSurface*));
void warmCssForeground(CssEffectRenderer& renderer);
using CssForegroundResult = std::function<void(sk_sp<SkImage>)>;
bool queueCssForeground(CssEffectRenderer& renderer, const SkImageInfo& info, void* user,
                        void (*draw)(void*, SkSurface*), CssForegroundResult complete);
bool hasCssForegrounds(const CssEffectRenderer& renderer);
bool renderCssForegrounds(CssEffectRenderer& renderer);
void finishCssForegrounds(CssEffectRenderer& renderer);
#endif

}  // namespace peach_core_gpu

#endif
