/*
 * Copyright 2021 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_GraphicsPipeline_DEFINED
#define skgpu_graphite_GraphicsPipeline_DEFINED

#include "src/gpu/graphite/Caps.h"
#include "src/gpu/graphite/DescriptorData.h"
#include "src/gpu/graphite/Resource.h"
#include "src/gpu/graphite/UniquePaintParamsID.h"

#include <optional>
#include <string>

namespace skgpu::graphite {

class ShaderInfo;
class RenderStep;

enum class PipelineCreationFlags : uint8_t {
    kNone             = 0b000,
    // For Dawn, this flag overrides the DawnCaps::fUseAsyncPipelineCreation
    // parameter and forces Synchronous Pipeline creation.
    kForPrecompilation = 0b001,
    // fork: synchronous rebuild of a precompile record whose async creation is
    // still pending. wasm cannot block for it, so a draw that finds the pending
    // entry evicts it and recreates it with this flag: always synchronous, and
    // still from-precompile so the capture callback does not mistake it for a
    // pipeline the corpus lacks.
    kSyncFallback = 0b010,
    // fork: a draw whose target waits for its pipelines (PipelineManager.h): asynchronous like
    // a precompile, yet captured as a pipeline the corpus lacks.
    kDeferredDraw = 0b100,
};

/**
 * GraphicsPipeline corresponds to a backend specific pipeline used for rendering (vs. compute),
 * e.g. MTLRenderPipelineState (Metal),
 *      CreateRenderPipeline (Dawn),
 *      CreateGraphicsPipelineState (D3D12),
 *   or VkGraphicsPipelineCreateInfo (Vulkan).
 *
 * A GraphicsPipeline is created from the combination of a GraphicsPipelineDesc (representing draw
 * specific configuration) and a RenderPassDesc (representing the target of the draw).
 */
class GraphicsPipeline : public Resource {
public:
    ~GraphicsPipeline() override;

    const char* getResourceType() const override { return "Graphics Pipeline"; }

    DstReadStrategy dstReadStrategy() const { return fPipelineInfo.fDstReadStrategy; }

    int  numFragTexturesAndSamplers() const { return fPipelineInfo.fNumFragTexturesAndSamplers; }
    bool hasCombinedUniforms()        const { return fPipelineInfo.fHasCombinedUniforms;        }
    bool usesStorageBuffer()          const { return fPipelineInfo.usesStorageBuffer();         }
    bool vsUsesStorage()              const { return fPipelineInfo.vsUsesStorage();             }
    bool fsUsesStorage()              const { return fPipelineInfo.fsUsesStorage();             }
    SkEnumBitMask<PipelineStageFlags> storageBufferStages() const {
        return fPipelineInfo.fStorageBufferStages;
    }

    struct PipelineInfo {
        PipelineInfo() = default;

        // NOTE: Subclasses must manually fill in native shader code in GPU_TEST_UTILS builds.
        PipelineInfo(const ShaderInfo&, SkEnumBitMask<PipelineCreationFlags>,
                     uint32_t uniqueKeyHash, uint32_t compilationID);
        bool usesStorageBuffer() const { return SkToBool(fStorageBufferStages); }
        bool vsUsesStorage() const {
            return SkToBool(fStorageBufferStages & PipelineStageFlags::kVertexShader);
        }
        bool fsUsesStorage() const {
            return SkToBool(fStorageBufferStages & PipelineStageFlags::kFragmentShader);
        }
        SkEnumBitMask<PipelineStageFlags> storageBufferStages() const {
            return fStorageBufferStages;
        }

        DstReadStrategy fDstReadStrategy = DstReadStrategy::kNoneRequired;
        int  fNumFragTexturesAndSamplers = 0;
        bool fHasCombinedUniforms = false;
        SkEnumBitMask<PipelineStageFlags> fStorageBufferStages = {};

        // In test-enabled builds, we preserve the generated shader code to display in the viewer
        // slide UI. This is not quite enough information to fully recreate the pipeline, as the
        // RenderPassDesc used to make the pipeline is not preserved.
#if defined(GPU_TEST_UTILS)
        std::string fSkSLVertexShader;
        std::string fSkSLFragmentShader;
        std::string fNativeVertexShader;
        std::string fNativeFragmentShader;
#endif
        const uint32_t fUniqueKeyHash = 0;
        // The compilation ID is used to distinguish between different compilations/instantiations
        // of the same unique key. If, for example, two versions were created due to threading.
        const uint32_t fCompilationID = 0;
        const bool fFromPrecompile = false;
        bool fWasUsed = false;
        uint16_t fEpoch = 0;   // the last epoch in which this Pipeline was touched
    };

    const PipelineInfo& getPipelineInfo() const { return fPipelineInfo; }
    bool fromPrecompile() const { return fPipelineInfo.fFromPrecompile; }

    void markUsed() { fPipelineInfo.fWasUsed = true; }
    bool wasUsed() const { return fPipelineInfo.fWasUsed; }

    void markEpoch(uint16_t epoch) { fPipelineInfo.fEpoch = epoch; }
    uint16_t epoch() const { return fPipelineInfo.fEpoch; }

    // GraphicsPipeline compiles can take a while. If the underlying compilation is performed
    // asynchronously, we may create a GraphicsPipeline object that later "fails".
    // If the compilation failed, this will return an error message.
    virtual std::optional<std::string> didAsyncCompilationFail() const { return std::nullopt; }

    // fork: whether an async creation is still in flight for this pipeline.
    // only the dawn backend answers true. wasm cannot block for it, so the
    // emscripten lookup path treats a pending entry as a miss and rebuilds it
    // synchronously instead of letting a draw reach it.
    virtual bool isAsyncCompilationPending() const { return false; }

protected:
    // GraphicsPipeline labels are often provided to the description of what needs to be compiled,
    // so it is required before the actual pipeline has been successfully created. Instead of adding
    // it to PipelineInfo, just use Resource's label field.
    GraphicsPipeline(const SharedContext*, const PipelineInfo&, std::string_view label);

private:
    PipelineInfo fPipelineInfo;
};

}  // namespace skgpu::graphite

#endif // skgpu_graphite_GraphicsPipeline_DEFINED
