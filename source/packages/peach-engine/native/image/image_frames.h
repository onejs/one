#ifndef PEACH_IMAGE_FRAMES_H_
#define PEACH_IMAGE_FRAMES_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

template <typename T> class sk_sp;
class SkImage;
namespace peach_pixel_surface { class Pin; }

namespace peach_image {

using RemoteImageHeaders = std::vector<std::pair<std::string, std::string>>;
std::string sourceIdentity(std::string_view uri, std::string_view headers);
std::string sourceIdentity(std::string_view uri, RemoteImageHeaders headers);
std::string requestIdentity(std::string_view uri, std::string_view sourceKey);

const std::vector<uint8_t>* readEncodedBytes(const std::string& key);
const std::vector<uint8_t>* peekEncodedBytes(const std::string& key);
void replaceEncodedBytes(const std::string& key, const uint8_t* data, size_t size);
void eraseEncoded(const std::string& key);

void recordEncodedBytes(const std::string& key, const uint8_t* data, size_t size);
const std::vector<uint8_t>* recordedEncodedBytes(const std::string& key);
void recordRasterImage(const std::string& key, sk_sp<SkImage> image);
sk_sp<SkImage> recordedRasterImage(const std::string& key);
void forgetRecordedBytes(std::string_view prefix);

bool readMediaType(const std::string& key, std::string& out, bool& isNull);
void writeMediaType(const std::string& key, bool isNull, std::string_view type);
void dropMediaType(const std::string& key);

std::string createAssetScope(std::string_view id);
std::string scopeAssetUri(const std::string& scopeId, std::string_view original);
std::vector<std::string> disposeAssetScope(const std::string& scopeId);
bool isRemoteImageUri(std::string_view uri);
std::string remoteImageKey(const std::string& scope, std::string_view uri, RemoteImageHeaders headers);
bool remoteImageKeyMatches(std::string_view key, std::string_view scope, std::string_view uri);
bool assetScopeContains(std::string_view scope, std::string_view uri);
bool isScopedAssetUri(std::string_view uri);
std::string scopeIdForUri(std::string_view uri);
std::string originalAssetUri(std::string_view uri);

bool readWebViewFrame(int slot, SkImage** outImage, double* outWidth, double* outHeight);
void pushWebViewFrameOwner(uint32_t surfaceAtom, int generation);
void popWebViewFrameOwner();
bool publishWebViewPixelSurface(uint32_t surfaceAtom, std::string_view surfaceId,
                                int generation, std::string_view instance,
                                const peach_pixel_surface::Pin* pixels,
                                double contentWidth, double contentHeight);
void clearWebViewFrame(uint32_t surfaceAtom, std::string_view surfaceId,
                       int generation, std::string_view instance);
uint8_t* webviewPixelSlotAcquire(size_t bytes, int* outSlot);
uint8_t* webviewPixelSlotData(int slot, size_t* outSize);
void webviewPixelSlotRelease(int slot);
bool publishWebViewPixelSlot(int slot, uint32_t surfaceAtom, std::string_view surfaceId,
                             int generation, std::string_view instance,
                             int width, int croppedHeight,
                             double contentWidth, double contentHeight);
bool isAuditActive();

}  // namespace peach_image

#endif  // PEACH_IMAGE_FRAMES_H_
