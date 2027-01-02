#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace peach_pixel_surface { class Pin; }
class SkImage;
template <typename T> class sk_sp;

namespace peach_image {

void retireCachedBitmap(const std::string& key, const SkImage* image);
SkImage* sharedPixelImage(const peach_pixel_surface::Pin& pixels);
sk_sp<SkImage> sharedPixelRaster(const peach_pixel_surface::Pin& pixels);
// an encoded surface's picture, at least `width` pixels wide. while the browser decodes it for
// the waiting slot, a smaller one the surface already has, or null.
sk_sp<SkImage> encodedSurfaceImage(const peach_pixel_surface::Pin& pixels, int waitingSlot, int width);
bool publishNativeLiveImage(std::string_view channel, SkImage* image,
                            void (*damage)(void*, int slot), void* context, uint32_t imagePort = 0);
bool retireImagePort(uint32_t imagePort, void (*damage)(void*, int slot), void* context);
SkImage* findNativeLiveImage(std::string_view channel);
// `slot` is the node showing the channel, or -1 when several do
void visitNativeLiveFrames(int root, void* context,
                           void (*visit)(void*, std::string_view, SkImage*, int slot));
// the nodes showing a Metal layer's channel, or every Metal layer's when it is empty
void visitNativeLayerSlots(std::string_view channel, void* context, void (*visit)(void*, int slot));
std::string gpuStreamScope(uint32_t receiver);
std::string scopedLiveFrameChannel(std::string_view scope, std::string_view channel);
bool installNativeLiveFrame(std::string_view channel, const uint8_t* bytes, uint32_t length,
                            uint32_t width, uint32_t height, bool opaque,
                            void (*damage)(void*, int slot), void* context);
// an opaque image of a decoded video frame the browser copied into a texture.
// takes the imported texture handle's reference whether or not it returns an image
sk_sp<SkImage> liveTextureImage(void* texture, uint32_t width, uint32_t height);

// publishes or clears (pixels == nullptr) a live frame directly from a retained
// native pixel surface pin, invalidating native reader nodes and notifying the
// optional damage callback for each affected scene slot.
bool publishNativeLiveFrame(std::string_view channel,
                            const peach_pixel_surface::Pin* pixels,
                            void (*damage)(void*, int slot) = nullptr,
                            void* context = nullptr);

}  // namespace peach_image
