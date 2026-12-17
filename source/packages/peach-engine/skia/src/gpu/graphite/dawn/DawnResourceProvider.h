/*
 * Copyright 2022 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_DawnResourceProvider_DEFINED
#define skgpu_graphite_DawnResourceProvider_DEFINED

#include "include/core/SkSpan.h"
#include "include/gpu/graphite/dawn/DawnGraphiteTypes.h"
#include "src/core/SkChecksum.h"
#include "src/core/SkLRUCache.h"
#include "src/core/SkTHash.h"
#include "src/gpu/graphite/PipelineData.h"
#include "src/gpu/graphite/ResourceProvider.h"

#include <array>
#include <memory>
#include <vector>

class SkData;

namespace skgpu::graphite {

class DawnGraphicsPipeline;
class DawnSampler;
class DawnSharedContext;
class DawnTexture;
class DawnBuffer;
class DawnCommandBuffer;

class DawnResourceProvider final : public ResourceProvider {
public:
    template <size_t NumEntries>
    using BindGroupKey = FixedSizeKey<2 * NumEntries>;

    static constexpr size_t kNumUniformEntries = 3;

    class BlitWithDrawEncoder {
    public:
        BlitWithDrawEncoder(wgpu::RenderPipeline pipeline,
                            bool srcIsMSAA);

        operator bool() const { return fPipeline != nullptr; }

        void EncodeBlit(const wgpu::Device& device,
                        const wgpu::RenderPassEncoder& encoder,
                        const wgpu::TextureView& srcTextureView,
                        const SkIPoint& srcOffset,
                        const SkIRect& dstBounds);

    private:
        wgpu::RenderPipeline fPipeline;
        const bool fSrcIsMSAA;
    };

    DawnResourceProvider(SharedContext* sharedContext,
                         SingleOwner*,
                         uint32_t recorderID,
                         size_t resourceBudget);
    ~DawnResourceProvider() override;

    sk_sp<DawnTexture> findOrCreateDiscardableMSAALoadTexture(SkISize dimensions,
                                                              const TextureInfo& msaaInfo);

    BlitWithDrawEncoder findOrCreateBlitWithDrawEncoder(const RenderPassDesc& renderPassDesc,
                                                        SampleCount srcSampleCount);
    void precompileResolveBlitPipelines(const SkData* serializedPipelineKey);

    sk_sp<DawnBuffer> findOrCreateDawnBuffer(size_t size,
                                             BufferType type,
                                             AccessPattern,
                                             std::string_view label);

    wgpu::BindGroup createBindGroup(SkSpan<wgpu::BindGroupEntry>, const wgpu::BindGroupLayout);

    // Find or create a bind group containing the given buffer.
    wgpu::BindGroup findOrCreateSingleUniformBindGroup(const BindBufferInfo&);

    // Find or create the uniform-buffers bind group (intrinsic, combined, storage). Without push
    // constants every draw binds all three with dynamic offsets, and the same few
    // (layout, buffer, size) combinations repeat across draws and frames, so a per-draw
    // CreateBindGroup is pure overhead.
    // bufferUniqueIDs are the graphite Resource ids of the bound buffers (0 for the null buffer);
    // they are never reused, unlike a wgpu handle address, which malloc hands out again once the
    // buffer is destroyed and released.
    wgpu::BindGroup findOrCreateUniformBuffersBindGroup(
            SkSpan<const wgpu::BindGroupEntry> entries,
            SkSpan<const uint32_t> bufferUniqueIDs,
            const wgpu::BindGroupLayout& layout);

    // resource ids follow binding order and cannot be recycled after a texture is destroyed
    wgpu::BindGroup findOrCreateTextureSamplerBindGroup(
            SkSpan<wgpu::BindGroupEntry> entries,
            SkSpan<const uint32_t> resourceUniqueIDs,
            const wgpu::BindGroupLayout& layout);

    // Find or create a bind group containing the given sampler & texture.
    wgpu::BindGroup findOrCreateSingleTextureSamplerBindGroup(const DawnSampler*,
                                                              const DawnTexture*);

    // Find the cached bind buffer info, or create a new one for the given intrinsic values.
    BindBufferInfo findOrCreateIntrinsicBindBufferInfo(DawnCommandBuffer* cb,
                                                       UniformDataBlock intrinsicValues);

    void releasePendingIntrinsicBuffers();

    // For BindGroupEntries, using this method to get a null buffer pointer rather than simply using
    // nullptr allows for assigning a label (when enabled in Caps) for more clear debugging.
    const wgpu::Buffer& getOrCreateNullBuffer();

private:
#if defined(__EMSCRIPTEN__)
    struct AsyncBlitOwner;
    struct PendingBlitPipeline;

    void precompileBlitWithDrawPipeline(const RenderPassDesc&, SampleCount srcSampleCount);
#endif

    sk_sp<ComputePipeline> createComputePipeline(const ComputePipelineDesc&) override;

    sk_sp<Texture> createTexture(SkISize, const TextureInfo&, std::string_view label) override;
    sk_sp<Buffer> createBuffer(size_t, BufferType, AccessPattern, std::string_view label) override;

    sk_sp<Texture> onCreateWrappedTexture(const BackendTexture&, std::string_view label) override;

    sk_sp<Sampler> createSampler(const SamplerDesc&) override;

    BackendTexture onCreateBackendTexture(SkISize dimensions, const TextureInfo&) override;
    void onDeleteBackendTexture(const BackendTexture&) override;

    DawnSharedContext* dawnSharedContext() const;

    void onFreeGpuResources() override;
    void onPurgeResourcesNotUsedSince(
            StdSteadyClock::time_point purgeTime,
            std::optional<StdSteadyClock::time_point> quitPurgingTime) override;

    skia_private::THashMap<uint32_t, wgpu::RenderPipeline> fBlitWithDrawPipelines;
#if defined(__EMSCRIPTEN__)
    std::shared_ptr<AsyncBlitOwner> fAsyncBlitOwner;
    skia_private::THashSet<uint32_t> fPendingBlitWithDrawPipelines;
#endif

    wgpu::Buffer fNullBuffer;

    struct UniformBindGroupKey {
        // layout (owned by the shared context for its whole life), then
        // (buffer unique id, binding size) per entry
        std::array<uintptr_t, 1 + 2 * kNumUniformEntries> fValues;

        bool operator==(const UniformBindGroupKey& other) const {
            return fValues == other.fValues;
        }
        struct Hash {
            uint32_t operator()(const UniformBindGroupKey& key) const {
                return SkChecksum::Hash32(key.fValues.data(), sizeof(key.fValues));
            }
        };
    };
    SkLRUCache<UniformBindGroupKey, wgpu::BindGroup, UniformBindGroupKey::Hash>
            fUniformBindGroups{1024};

    struct TextureBindGroupKey {
        std::vector<uintptr_t> fValues;

        bool operator==(const TextureBindGroupKey& other) const {
            return fValues == other.fValues;
        }
        struct Hash {
            uint32_t operator()(const TextureBindGroupKey& key) const {
                return SkChecksum::Hash32(key.fValues.data(),
                                          key.fValues.size() * sizeof(uintptr_t));
            }
        };
    };
    struct TextureBindGroup {
        // retaining the layout prevents its native handle being recycled while it is a key
        wgpu::BindGroupLayout fLayout;
        wgpu::BindGroup fGroup;
    };
    SkLRUCache<TextureBindGroupKey, TextureBindGroup, TextureBindGroupKey::Hash> fTextureBindGroups;

    class IntrinsicBuffer;
    class IntrinsicConstantsManager;
    std::unique_ptr<IntrinsicConstantsManager> fIntrinsicConstantsManager;

    SingleOwner* fSingleOwner = nullptr;
};

}  // namespace skgpu::graphite

#endif  // skgpu_graphite_DawnResourceProvider_DEFINED
