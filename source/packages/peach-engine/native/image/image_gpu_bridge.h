#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace peach_pixel_surface { class Pin; }
class SkImage;
template <typename T> class sk_sp;

namespace peach_image {

SkImage* sharedPixelImage(const peach_pixel_surface::Pin& pixels);
sk_sp<SkImage> sharedPixelRaster(const peach_pixel_surface::Pin& pixels);
bool publishNativeLiveImage(std::string_view channel, SkImage* image,
                            void (*damage)(void*, int slot), void* context);
SkImage* findNativeLiveImage(std::string_view channel);
void visitNativeLiveFrames(int root, void* context,
                           void (*visit)(void*, std::string_view, SkImage*));
std::string scopedLiveFrameChannel(std::string_view scope, std::string_view channel);
bool installNativeLiveFrame(std::string_view channel, const uint8_t* bytes, uint32_t length,
                            uint32_t width = 0, uint32_t height = 0, bool opaque = false);

// publishes or clears (pixels == nullptr) a live frame directly from a retained
// native pixel surface pin, invalidating native reader nodes and notifying the
// optional damage callback for each affected scene slot.
bool publishNativeLiveFrame(std::string_view channel,
                            const peach_pixel_surface::Pin* pixels,
                            void (*damage)(void*, int slot) = nullptr,
                            void* context = nullptr);

}  // namespace peach_image
