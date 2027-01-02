#ifndef PEACH_IMAGE_IMAGE_PAINT_HOST_H_
#define PEACH_IMAGE_IMAGE_PAINT_HOST_H_

#include "../core/peach_core.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSize.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class SkCanvas;
class SkImage;
class SkSurface;

// Native C++ boundary for image paint, cache lifecycle, GPU bridge resolution,
// embedded SVG/guest image binding, live video/WebView frames, and cold decode
// request handoff. Replaces per-frame TypeScript in engine/image-host.ts,
// engine/native-image-pipeline.ts, and engine/native-image-module.ts.
namespace peach_image {

struct PendingDecodeRequest {
  int nodeId = 0;
  int slot = -1;
  double token = 0.0;
  double width = 0.0;
  double height = 0.0;
  double requestScale = 1.0;
  int decodeWidth = 0, decodeHeight = 0;
  std::string uri;
  std::string sourceKey;
  std::string requestKey;
  // the producer that published the node (0 for this realm's own), which fetches
  // its bytes with the source's headers
  uint64_t publisher = 0;
  std::vector<std::pair<std::string, std::string>> headers;
  // encoded picture image bytes waiting in the native encoded store under requestKey
  bool encoded = false;
};

struct LeafPaintArgs {
  int slot = -1;
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
  int kind = 0;
  double dpr = 1.0;
  bool recording = false;
  int flattenRoot = -1;
  SkSurface* recordingTarget = nullptr;
};

// Frame paint lifecycle (replaces image-host.ts beginImagePaint/resumeImagePaint/endImagePaint).
void beginPaint(int owner, bool full);
void resumePaint(bool full);
bool inPaint();
void endPaint();
void setRenderScale(double dpr);
double renderScale();

// Direct native image leaf paint and embedded SVG guest image binding.
int paintImageLeaf(SkCanvas* canvas, SkSurface* surface, const LeafPaintArgs& args);
bool bindEmbeddedImage(int slot);
void finishEmbeddedImage(int slot, int result);

// Native image queue drainage (replaces per-frame native-image-pipeline.ts queue kicks).
void drainPaintedImages(int count);
void queueImages(bool sliced);
void queueRootImages(int root, bool sliced);
int imageQueuedCount();
int imageQueuedCountForRoot(int root);

// Cold async decode ingress -> native cache & Graphite shared-image bridge.
// Cold browser fetch / createImageBitmap pushes decoded bytes or bitmaps down once;
// per-frame paint reads purely from native/image/image_cache.h and graphite_backend.h.
uintptr_t registerDecodedPixels(std::string_view sourceKey, const uint8_t* rgba,
                                uint32_t byteLength, uint32_t width, uint32_t height,
                                bool opaque, double scale, bool retain);
uintptr_t registerLiveBitmap(std::string_view sourceKey, int revision, void* externRef,
                             const uint8_t* pixels, uint32_t byteLength,
                             uint32_t width, uint32_t height, bool bgra, bool holdUpload);
void releaseLiveBitmap(std::string_view sourceKey);
void holdDecodedImage(int nodeId, const std::string& key, SkImage* image);

// App snapshot & WebView / live-frame native registration.
int queueAppSnapshotCopy(std::string_view appId, uint32_t srcTargetId,
                         uint32_t width, uint32_t height);
uintptr_t resolveAppSnapshot(std::string_view appId);
void releaseAppSnapshot(std::string_view appId);
int trimAppSnapshots(double keepFraction);

void setWebViewFrame(int slot, std::string_view surfaceId, int generation, uintptr_t imagePtr);
void clearWebViewFrame(int slot);
bool presentLiveFrameImage(std::string_view channel, uintptr_t imagePtr, uint64_t revision);
void clearLiveFrame(std::string_view channel);

// Cold-path decode request queue drained asynchronously outside the frame path.
bool enqueueDecodeRequest(const PendingDecodeRequest& req);
std::vector<PendingDecodeRequest> takePendingDecodeRequests();
int pendingDecodeRequestCount();
uint64_t pageDecodeChecks();
int visiblePendingDecodeCount(std::string_view surface = {});
// a node for each picture whose encoded bytes are already here, so each ends without the network
std::vector<peach_node> visiblePendingEncodedNodes(std::string_view surface = {});
// a picture file's decode at `size`: `read` runs only to start one
sk_sp<SkImage> offThreadDecodedImage(uint64_t hash, size_t length, SkISize size, int waitingSlot,
                                     bool& pending, const std::function<const uint8_t*()>& read);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
bool canDecodeEncodedOffThread();
sk_sp<SkImage> offThreadDecodedImage(const uint8_t* bytes, size_t length, SkISize size,
                                     int waitingSlot, bool& pending);
#endif
uint64_t completedImageDecodeCount();
void cancelNodeDecode(int nodeId);
bool hasPendingDecodeForKey(std::string_view key);
int kickQueuedNodeDecode(int nodeId);

}  // namespace peach_image

extern "C" {
void peach_image_queue(int sliced);
void peach_image_queue_root(int root, int sliced);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
int peach_image_queue_pending();
#endif
int peach_image_queued_count();
int peach_image_queued_count_for_root(int root);
void peach_image_queue_begin_budget();
void peach_image_queue_end_budget();
int peach_image_paint_leaf_native(int slot, double x, double y, double w, double h, int kind,
                                  double dpr, int recording, int flattenRoot,
                                  uintptr_t recordingTarget);
int peach_image_bind_embedded_native(int slot);
void peach_image_finish_embedded_native(int slot, int result);
int peach_image_pending_decode_count();
const uint8_t* peach_image_take_pending_decodes();
int peach_image_complete_decoded_pixels(const char* key, int keyLen, const uint8_t* rgba,
                                        uint32_t byteLength, uint32_t width, uint32_t height,
                                        double scale, int opaque, int delivery, int intrinsicWidth);
void peach_image_fail_decoded_key(const char* key, int keyLen);
int peach_image_complete_encoded(const char* key, int keyLen, const uint8_t* bytes, uint32_t length,
                                 double scale, int targetWidth, int targetHeight);
}  // extern "C"

#endif  // PEACH_IMAGE_IMAGE_PAINT_HOST_H_
