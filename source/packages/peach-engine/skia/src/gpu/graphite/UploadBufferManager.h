/*
 * Copyright 2022 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_UploadBufferManager_DEFINED
#define skgpu_graphite_UploadBufferManager_DEFINED

#include "include/core/SkRefCnt.h"
#include "src/gpu/BufferWriter.h"
#include "src/gpu/graphite/DrawTypes.h"
#include "src/gpu/graphite/ResourceTypes.h"

#include <string_view>
#include <tuple>
#include <vector>

namespace skgpu::graphite {

class Buffer;
class Caps;
class CommandBuffer;
class Recorder;
class Recording;
class ResourceProvider;

class UploadBufferManager {
public:
    UploadBufferManager(ResourceProvider*, const Caps*);
    ~UploadBufferManager();

    std::tuple<TextureUploadWriter, BindBufferInfo> getTextureUploadWriter(
            size_t requiredBytes, size_t requiredAlignment);

    // Unmaps a written texture upload that has a buffer to itself, so its bytes reach the GPU
    // now instead of staying mapped until the Recording snaps.
    void finishTextureUpload(const BindBufferInfo&);

    // Finalizes all buffers and transfers ownership of them to a Recording.
    void transferToRecording(Recording*);
    void transferToCommandBuffer(CommandBuffer*);

private:
    friend class DrawBufferManager; // to access makeBindInfo
    friend class BufferSubAllocator; // to access trimBindInfo
    friend class StaticBufferManager; // to access makeBindInfo

    std::tuple<void* /*mappedPtr*/, BindBufferInfo> makeBindInfo(size_t requiredBytes,
                                                                 size_t requiredAlignment,
                                                                 std::string_view label);

    // Shrinks a range makeBindInfo() returned to its first `writtenBytes` when nothing was
    // allocated after it, so the rest is neither uploaded nor withheld from later allocations.
    void trimBindInfo(const BindBufferInfo& reserved, uint32_t writtenBytes);

    ResourceProvider* fResourceProvider;

    sk_sp<Buffer> fReusedBuffer;
    const uint32_t fMinAlignment;
    uint32_t fReusedBufferOffset = 0;

    // each with the end of the bytes written to it
    std::vector<std::pair<sk_sp<Buffer>, uint32_t>> fUsedBuffers;
};

}  // namespace skgpu::graphite

#endif  // skgpu_graphite_UploadBufferManager_DEFINED
