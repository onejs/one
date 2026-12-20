/*
 * Copyright 2022 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_DawnSharedContext_DEFINED
#define skgpu_graphite_DawnSharedContext_DEFINED

#include "src/gpu/graphite/SharedContext.h"

#include "webgpu/webgpu_cpp.h"  // NO_G3_REWRITE

#include "include/gpu/graphite/dawn/DawnBackendContext.h"
#include "include/private/SkLog.h"
#include "include/private/SkMutex.h"
#include "src/gpu/graphite/ThreadSafeResourceProvider.h"
#include "src/gpu/graphite/dawn/DawnCaps.h"

#include <unordered_map>

namespace skgpu::graphite {

struct ContextOptions;
struct DawnBackendContext;

class DawnThreadSafeResourceProvider final : public ThreadSafeResourceProvider {
public:
    DawnThreadSafeResourceProvider(std::unique_ptr<ResourceProvider>);
};

class DawnSharedContext final : public SharedContext {
public:
    static sk_sp<SharedContext> Make(const DawnBackendContext&, const ContextOptions&);
    ~DawnSharedContext() override;

    DawnThreadSafeResourceProvider* threadSafeResourceProvider() const;

    std::unique_ptr<ResourceProvider> makeResourceProvider(SingleOwner*,
                                                           uint32_t recorderID,
                                                           size_t resourceBudget) override;

    const DawnCaps* dawnCaps() const { return static_cast<const DawnCaps*>(this->caps()); }
    const wgpu::Device& device() const { return fDevice; }
    const wgpu::Queue& queue() const { return fQueue; }
    int textureBindGroupCacheCapacity() const { return fTextureBindGroupCacheCapacity; }
    const wgpu::Instance& instance() const { return fInstance; }
    const wgpu::ShaderModule& noopFragment() const { return fNoopFragment; }

    // paints share their render step's vertex program, so each distinct vertex
    // program converts to wgsl and compiles once per context
    struct VertexKey {
        uint64_t hash;
        uint64_t size;
        bool highPrecision;
        bool operator==(const VertexKey& that) const {
            return hash == that.hash && size == that.size && highPrecision == that.highPrecision;
        }
    };
    wgpu::ShaderModule findVertexModule(const VertexKey& key) const {
        SkAutoMutexExclusive hold(fVertexModulesLock);
        auto it = fVertexModules.find(key);
        return it == fVertexModules.end() ? wgpu::ShaderModule() : it->second;
    }
    void addVertexModule(const VertexKey& key, const wgpu::ShaderModule& module) const {
        SkAutoMutexExclusive hold(fVertexModulesLock);
        fVertexModules.emplace(key, module);
    }

    void recordInstrumentation(DawnInstrumentationEvent event,
                               uint64_t cpuMicros = 0,
                               uint64_t count = 1) const {
        if (fInstrumentationCallback) {
            fInstrumentationCallback(fInstrumentationContext, event, cpuMicros, count);
        }
    }

    // replay subphase timers run per draw batch, so they stay off unless a measurement build
    // asks for them. when off the only cost at each site is this bool load.
    bool replayInstrumentationEnabled() const { return fReplayInstrumentation; }
    void setReplayInstrumentationEnabled(bool enabled) const { fReplayInstrumentation = enabled; }

    // per-submission cpu timers (insert phases, command buffer finish, queue submit, gpu
    // completion and retire lag) read the clock only while the client has a measurement open.
    // when off, each site pays this bool load and no clock read.
    bool cpuTimingEnabled() const { return fCpuTiming; }
    void setCpuTimingEnabled(bool enabled) const { fCpuTiming = enabled; }

    bool hasTick() const { return fTick; }

    void tick() const {
        SkASSERT(this->hasTick());
        fTick(fInstance);
    }

    void deviceTick(Context*) override;

    const wgpu::BindGroupLayout& getUniformBuffersBindGroupLayout(
            wgpu::ShaderStage storageVisibility) const {
        uint32_t index = static_cast<uint32_t>(storageVisibility);
        // Cast each stage to uint32_t individually before ORing. Otherwise,
        // static_cast<uint32_t>(Vertex | Fragment) converts Dawn's BoolConvertible wrapper via
        // operator bool(), erroneously evaluating to 1 if true.
        constexpr uint32_t kMaxValid = static_cast<uint32_t>(wgpu::ShaderStage::Vertex)   |
                                       static_cast<uint32_t>(wgpu::ShaderStage::Fragment) |
                                       static_cast<uint32_t>(wgpu::ShaderStage::Compute);
        if (index > kMaxValid) SK_UNLIKELY {
            index = static_cast<uint32_t>(wgpu::ShaderStage::None);
        }
        return fUniformBuffersBindGroupLayouts[index];
    }

    const wgpu::BindGroupLayout& getSingleTextureSamplerBindGroupLayout() const {
        return fSingleTextureSamplerBindGroupLayout;
    }

private:
    DawnSharedContext(const DawnBackendContext&,
                      std::unique_ptr<const DawnCaps>,
                      wgpu::ShaderModule noopFragment,
                      SkExecutor*,
                      SkSpan<sk_sp<SkRuntimeEffect>> userDefinedKnownRuntimeEffects);

    void createUniformBuffersBindGroupLayout();
    void createSingleTextureSamplerBindGroupLayout();

    sk_sp<GraphicsPipeline> createGraphicsPipeline(const RuntimeEffectDictionary*,
                                                   const UniqueKey&,
                                                   const GraphicsPipelineDesc&,
                                                   const RenderPassDesc&,
                                                   SkEnumBitMask<PipelineCreationFlags>,
                                                   uint32_t compilationID) override;

    wgpu::Instance     fInstance;
    wgpu::Device       fDevice;
    wgpu::Queue        fQueue;
    DawnTickFunction*  fTick;
    const int fTextureBindGroupCacheCapacity;
    void* fInstrumentationContext;
    DawnInstrumentationCallback fInstrumentationCallback;
    mutable bool fReplayInstrumentation = false;
    mutable bool fCpuTiming = false;
    // A noop fragment shader, it is used to workaround dawn a validation error(dawn doesn't allow
    // a pipeline with a color attachment but without a fragment shader).
    wgpu::ShaderModule fNoopFragment;

    struct VertexKeyHash {
        size_t operator()(const VertexKey& key) const { return key.hash; }
    };
    mutable SkMutex fVertexModulesLock;
    mutable std::unordered_map<VertexKey, wgpu::ShaderModule, VertexKeyHash> fVertexModules;

    std::array<wgpu::BindGroupLayout, 4> fUniformBuffersBindGroupLayouts;
    wgpu::BindGroupLayout fSingleTextureSamplerBindGroupLayout;
};

} // namespace skgpu::graphite

#endif // skgpu_graphite_DawnSharedContext_DEFINED
