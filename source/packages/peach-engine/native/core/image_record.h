#ifndef PEACH_CORE_IMAGE_RECORD_H_
#define PEACH_CORE_IMAGE_RECORD_H_

#include "leaf_record.h"
#include "pixel_surface.h"
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// an image leaf's authored paint as a portable record: the native image
// paint's lanes as its last draw read them (paint/image_paint.h), with every
// pointer lane zero. the first lane holds the cache key length or the negative
// byte length of an inline raster. a guest bitmap can name a shared surface after the key.
namespace peach_image_record {

constexpr size_t kKeyLength = 0;
constexpr size_t kPatches = 1;
constexpr size_t kSampling = 37;
constexpr size_t kMode = 48;
constexpr size_t kNode = 75;
constexpr size_t kLanes = 77;
constexpr size_t kLaneBytes = kLanes * sizeof(double);
constexpr std::string_view kGuestBitmapPrefix = "peach-guest-bitmap:";
constexpr std::string_view kSharedRasterPrefix = "peach-raster:";
constexpr std::string_view kPresentedPanel = "peach-presented-panel:";
constexpr std::string_view kPresentedTop = "peach-presented-panel:top";
// the same with the shell's keyboard on it, which is above the app and not in its surface
constexpr std::string_view kShellKeyboard = "peach-presented-panel:shell-keyboard";
constexpr std::string_view kAppKeyboard = "peach-presented-panel:app-keyboard";

struct View : peach_leaf_record::View {
  const double* lanes() const { return reinterpret_cast<const double*>(bytes); }
  std::string_view key() const {
    if (lanes()[kKeyLength] < 0) return {};
    return {reinterpret_cast<const char*>(bytes) + kLaneBytes,
            static_cast<size_t>(lanes()[kKeyLength])};
  }
  std::string_view loadUri() const {
    if (!length) return {};
    const auto uri = key();
    // guest surfaces and compositor snapshots bind pixels locally.
    if (uri.starts_with(kPresentedPanel) || uri.starts_with(kGuestBitmapPrefix) || surface()) return {};
    return uri;
  }
  std::span<const uint8_t> raster() const {
    if (lanes()[kKeyLength] > 0) return {};
    return {bytes + kLaneBytes, static_cast<size_t>(-lanes()[kKeyLength])};
  }
  std::span<const uint8_t> surfaceTrailer() const;
  std::optional<peach_pixel_surface::Reference> surface() const;
};

// the unpadded record size, or zero for invalid data
size_t measure(const uint8_t* bytes, size_t length);
// the slot's record from its author or a packet; an empty one clears it.
// false when the bytes are not a record
bool adopt(int slot, const uint8_t* bytes, size_t length);
void storeRaster(int slot, const double* lanes, std::span<const uint8_t> raster);
void storeUri(int slot, const double* lanes, std::string_view uri);
// a react native image record that decodes `uri` contained in its box; a
// `tint` rgba in 0 to 1 draws it as a template
std::vector<uint8_t> containedUri(std::string_view uri, const double* tint = nullptr);
// a live or snapshot image record resolved from the shared native image cache
std::vector<uint8_t> liveUri(std::string_view uri, int mode, double alpha = 1.0);
std::vector<uint8_t> coveredUri(std::string_view uri);
View read(int slot);
// slots whose surface is a picture's file
std::vector<int>& fileSlots();

}  // namespace peach_image_record

#endif
