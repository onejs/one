#pragma once
#include <cstdint>
#include <string>
#include <string_view>

#include "../core/peach_core.h"
#include "image_frames.h"
#include "include/core/SkImage.h"

namespace peach_image {
int cache_node_id(int slot, int tag);
std::string imageRequestUri(int slot, RemoteImageHeaders* headers = nullptr);
void queue_node(int slot);
bool hasIndependentImageLifetime(const std::string& key);
void* bind_imported_live_frame(int cacheId, std::string_view uri);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
bool bindRemoteSceneImage(int slot, int id);
bool bindRemoteSceneImageKey(int id, const std::string& key);
// the installed shared scene raster a remote picture names, restored when evicted
sk_sp<SkImage> sharedSceneRaster(const std::string& scope, std::string_view uri);
// 0 when refused, 2 when a shared raster took the texture another scope's decode made,
// else 1. `width` and `height` with `packedRaster` are pixels decoded for its encoded bytes
int installRemoteSceneImage(const std::string& key, const uint8_t* bytes, uint32_t length,
                            uint32_t width, uint32_t height, bool opaque, bool packedRaster,
                            bool recorded, bool deferDecode = false);
void dropRemoteSceneImages(const std::string& scope);
#endif
void clear_node_pixels(int id, int slot);
void release_node(int id, std::string_view replacement_key = {});
bool own_screen_detached(int slot);
bool in_detached_screen(int slot);
void set_screen_attached(peach_node root, bool attached);
void set_subtree_attached(peach_node root, bool attached, bool releasePixels);
}
